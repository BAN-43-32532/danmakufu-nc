module dnc.engine.audio;
import std;
import dnc.engine.core.type;
import dnc.engine.audio.mixer;

namespace engine::audio {
auto woo_gain(double rate) -> double {
  if (rate <= 0) return 0;
  if (rate >= 1) return 1;
  auto const db = 33.2 * std::log10(rate);
  return std::pow(10.0, db / 20.0);
}

struct AudioSystem::Impl: Mixer {
  using Mixer::Mixer;
};

AudioSystem::AudioSystem(audio_output_mode mode, simd::Plan plan, bool mute, std::uint32_t rate, double speed):
  impl_(std::make_unique<Impl>(mode, plan, mute, rate, speed)) {}

AudioSystem::AudioSystem(AudioSystem&&) noexcept                    = default;
auto AudioSystem::operator=(AudioSystem&&) noexcept -> AudioSystem& = default;
AudioSystem::~AudioSystem()                                         = default;

auto AudioSystem::output_status() const -> OutputStatus {
  std::lock_guard guard{impl_->mutex};
  return impl_->output;
}

auto AudioSystem::output_mode() const -> audio_output_mode { return output_status().mode; }

auto AudioSystem::create_voice(ByteSource source, StaticPcm* cache, bool classic) -> result<VoiceHandle> {
  // The silent clock advances from stream metadata and never requests a PCM buffer.
  bool const hit   = cache && *cache;
  auto const bytes = source.size();
  if (impl_->background_decode && !hit) source.retain_view();
  auto decoder = hit
                 ? Decoder::from_static(*cache)
                 : Decoder::open(std::move(source), impl_->offline || (impl_->realtime && !impl_->background_decode));
  if (!decoder) return std::unexpected(decoder.error());
  if (!classic && !decoder->info().supported_by_sx()) return std::unexpected{error::unsupported_format};
  auto            owned = std::make_unique<Decoder>(std::move(*decoder));
  std::lock_guard guard{impl_->mutex};
  if (impl_->closing) return std::unexpected(error::invalid_handle);
  auto&       slots = impl_->slots;
  std::size_t index{};
  while (index < slots.size() && (slots[index].occupied() || !slots[index].generation)) ++index;
  if (index == slots.size()) slots.emplace_back();
  auto& slot    = slots[index];
  slot.playback = {};
  slot.state    = {.stream = owned->info(), .tempo = impl_->tempo};
  if (!impl_->requested_rate && !impl_->realtime) impl_->output.sample_rate = slot.state.stream.sample_rate;
  slot.paused       = false;
  auto const handle = VoiceHandle{static_cast<std::uint32_t>(index), slot.generation};
  if (!hit && impl_->background_decode && slot.state.stream.uses_static_buffer(bytes)) {
    slot.decoding = std::make_unique<Impl::Decode>(Impl::Decode{.handle = handle, .decoder = std::move(owned)});
    impl_->queue.emplace_back(slot.decoding);
    impl_->changed.notify_all();
    ++impl_->output.voices_created;
    return handle;
  }
  slot.decoder = std::move(owned);
  if (!hit && slot.decoder->resident()) {
    ++impl_->output.static_decodes;
    if (cache) *cache = slot.decoder->resident();
  }
  ++impl_->output.voices_created;
  return handle;
}

auto AudioSystem::resident(VoiceHandle handle) const -> StaticPcm {
  std::scoped_lock lock{impl_->mutex};
  auto const*      slot = impl_->find(handle);
  return slot ? slot->resident : StaticPcm{};
}

auto AudioSystem::reset_idle_voice(VoiceHandle handle) -> bool {
  std::lock_guard guard{impl_->mutex};
  auto*           slot = impl_->find(handle);
  if (!slot || slot->state.playing || slot->state.auto_delete || slot->state.fade_delete) return false;
  slot->revision = ++impl_->revision;
  slot->state    = {.stream = slot->state.stream, .tempo = impl_->tempo};
  slot->paused   = false;
  slot->playback = {};
  slot->pcm.reset();
  slot->reset_fade();
  return true;
}

auto AudioSystem::destroy_voice(VoiceHandle handle) -> status {
  std::unique_ptr<Decoder> retired;
  std::lock_guard          guard{impl_->mutex};
  auto*                    slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  retired = slot->release();
  impl_->changed.notify_all();
  impl_->signal();
  return {};
}

auto AudioSystem::quiesce() -> void { impl_->quiesce(); }

auto AudioSystem::clear() -> void {
  std::vector<std::unique_ptr<Decoder>> retired;
  std::lock_guard                       guard{impl_->mutex};
  retired.reserve(impl_->slots.size());
  for (auto& slot: impl_->slots)
    if (slot.occupied()) retired.push_back(slot.release());
  impl_->queue.clear();
  impl_->changed.notify_all();
  impl_->signal();
}

auto AudioSystem::play(VoiceHandle handle, PlayParams params) -> status {
  std::unique_lock guard{impl_->mutex};
  auto*            slot = impl_->await_voice(handle, guard);
  if (!slot) return std::unexpected(error::invalid_handle);
  auto& state = slot->state;
  if (state.playing && !params.retrigger_if_playing) return {};
  auto const duration = state.stream.duration();
  if (params.loop_enable && (!std::isfinite(params.loop_start) || !std::isfinite(params.loop_end)))
    return std::unexpected{error::invalid_argument};
  if (params.loop_end == 0 || params.loop_end > duration) params.loop_end = duration;
  if (params.loop_enable) {
    params.loop_start  = std::ranges::max(0.0, params.loop_start);
    auto const loop    = pcm_loop(state.stream, params.loop_start, params.loop_end);
    params.loop_enable = params.loop_start < params.loop_end && loop.begin < loop.end;
  }
  auto const resume = !params.start_time && !state.playing && slot->paused && params.resume_from_pause;
  auto       start  = resume ? slot->playback.seconds : params.start_time.value_or(0.0);
  if (!std::isfinite(start)) return std::unexpected(error::invalid_argument);
  if (resume && params.loop_enable && start >= params.loop_end) {
    start = params.loop_start + std::fmod(start - params.loop_end, params.loop_end - params.loop_start);
    if (!(start < params.loop_end)) start = params.loop_start;
  } else if (resume && start >= duration) start = 0;
  // Do not round an out-of-range start straight back to EOF when the mixer converts to PCM.
  auto const end = params.loop_enable ? pcm_frame(state.stream, params.loop_end) : state.stream.frames;
  if (!end || !state.stream.sample_rate) return std::unexpected(error::invalid_stream);
  start             = std::ranges::clamp(start, 0.0, static_cast<double>(end - 1) / state.stream.sample_rate);
  params.start_time = start;
  slot->paused      = false;
  slot->pcm.reset();
  slot->revision = ++impl_->revision;
  slot->playback = {start};
  state.play     = params;
  ++impl_->output.voices_played;
  state.playing = true;
  if (state.fade_delete) state.volume = 100;
  state.fade_delete    = false;
  state.fade_rate      = 0;
  impl_->retry_on_play = true;
  impl_->signal();
  return {};
}

auto AudioSystem::stop(VoiceHandle handle) -> status {
  std::unique_ptr<Decoder> retired;
  std::lock_guard          guard{impl_->mutex};
  auto*                    slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (slot->state.playing) slot->paused = true;
  slot->state.playing = false;
  if (slot->state.auto_delete) retired = slot->release();
  impl_->signal();
  return {};
}

auto AudioSystem::seek(VoiceHandle handle, double seconds) -> status {
  std::unique_ptr<Decoder> retired;
  std::unique_lock         guard{impl_->mutex};
  auto*                    slot = impl_->await_voice(handle, guard);
  if (!slot) return std::unexpected(error::invalid_handle);
  auto& state = slot->state;
  if (!(seconds >= 0 && seconds <= state.stream.duration())) return std::unexpected(error::invalid_argument);
  if (state.playing && state.play.loop_enable && seconds >= state.play.loop_end)
    seconds =
      state.play.loop_start + std::fmod(seconds - state.play.loop_end, state.play.loop_end - state.play.loop_start);
  slot->playback = {seconds};
  slot->pcm.reset();
  slot->revision = ++impl_->revision;
  if (seconds == state.stream.duration()) {
    slot->paused  = false;
    state.playing = false;
    if (state.auto_delete) retired = slot->release();
  }
  impl_->signal();
  return {};
}

// Sample the manager's lifetime flags in one pass, without computing per-voice gains.
auto AudioSystem::read_activity(std::vector<VoiceActivity>& activity) const -> void {
  std::lock_guard guard{impl_->mutex};
  activity.resize(impl_->slots.size());
  for (std::size_t i = 0; i < activity.size(); ++i) {
    auto const& slot = impl_->slots[i];
    activity[i]      = {slot.occupied() ? slot.generation : 0, slot.state.playing, slot.state.auto_delete};
  }
}

auto AudioSystem::is_playing(VoiceHandle handle) const -> bool {
  std::lock_guard guard{impl_->mutex};
  auto const*     slot = impl_->find(handle);
  return slot && slot->state.playing;
}

auto AudioSystem::set_volume(VoiceHandle handle, double percent) -> status {
  std::lock_guard guard{impl_->mutex};
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (!std::isfinite(percent)) return std::unexpected(error::invalid_argument);
  slot->state.volume = std::ranges::clamp(percent, 0.0, 100.0);
  slot->reset_fade();
  impl_->signal();
  return {};
}

auto AudioSystem::set_frequency_ratio(VoiceHandle handle, float ratio) -> status {
  if (!std::isfinite(ratio)) return std::unexpected(error::invalid_argument);
  std::lock_guard guard{impl_->mutex};
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  slot->state.frequency_ratio =
    std::ranges::clamp(static_cast<float>(ratio), static_cast<float>(1.0 / 1024.0), static_cast<float>(1024.0));
  impl_->signal();
  return {};
}

auto AudioSystem::set_pan(VoiceHandle handle, double pan) -> status {
  std::lock_guard guard{impl_->mutex};
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (!std::isfinite(pan)) return std::unexpected(error::invalid_argument);
  // Woo computes DirectSound pan in hundredths of a decibel at SetPanRate time.
  auto& s                = slot->state;
  s.pan                  = std::ranges::clamp(pan, -100.0, 100.0);
  auto const rate        = s.volume / 100.0 * impl_->divisions[std::to_underlying(s.division)] / 100.0;
  auto const span        = static_cast<std::int32_t>(10000 * rate) / 2;
  auto const attenuation = static_cast<std::int32_t>(span * std::abs(s.pan) / 100.0);
  auto const gain        = static_cast<float>(std::pow(10.0, -attenuation / 2000.0));
  s.left                 = s.pan > 0 ? gain : 1.F;
  s.right                = s.pan < 0 ? gain : 1.F;
  impl_->signal();
  return {};
}

auto AudioSystem::set_division(VoiceHandle handle, division division) -> status {
  std::lock_guard guard{impl_->mutex};
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (std::to_underlying(division) >= impl_->divisions.size()) return std::unexpected(error::invalid_argument);
  slot->state.division = division;
  impl_->signal();
  return {};
}

auto AudioSystem::set_division_volume(division division, double percent) -> status {
  std::lock_guard guard{impl_->mutex};
  auto const      index = std::to_underlying(division);
  if (index >= impl_->divisions.size() || !std::isfinite(percent)) return std::unexpected(error::invalid_argument);
  impl_->divisions[index] = std::ranges::clamp(percent, 0.0, 100.0);
  impl_->signal();
  return {};
}

auto AudioSystem::set_fade(VoiceHandle handle, double rate) -> status {
  std::lock_guard guard{impl_->mutex};
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (!std::isfinite(rate)) return std::unexpected(error::invalid_argument);
  slot->reset_fade();
  slot->state.fade_rate = rate;
  impl_->signal();
  return {};
}

auto AudioSystem::set_fade_delete(VoiceHandle handle, double rate) -> status {
  std::lock_guard guard{impl_->mutex};
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (!std::isfinite(rate)) return std::unexpected(error::invalid_argument);
  slot->reset_fade();
  slot->state.fade_rate   = rate;
  slot->state.fade_delete = true;
  impl_->signal();
  return {};
}

auto AudioSystem::set_auto_delete(VoiceHandle handle, bool enabled) -> status {
  std::lock_guard guard{impl_->mutex};
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  slot->state.auto_delete = enabled;
  return {};
}

auto AudioSystem::voice_snapshot(VoiceHandle handle, bool compute_gain) const -> result<VoiceSnapshot> {
  std::lock_guard guard{impl_->mutex};
  auto const*     slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  return impl_->snapshot(*slot, !compute_gain);
}

auto AudioSystem::volume(VoiceHandle handle) const -> result<double> {
  return voice_snapshot(handle, false).transform([](auto const& s) { return s.volume; });
}

auto AudioSystem::fade_rate(VoiceHandle handle) const -> result<double> {
  return voice_snapshot(handle, false).transform([](auto const& s) { return s.fade_rate; });
}

auto AudioSystem::sample_rate(VoiceHandle handle) const -> result<std::uint32_t> {
  return voice_snapshot(handle, false).transform([](auto const& s) { return s.stream.sample_rate; });
}

auto AudioSystem::render_offline(VoiceHandle handle, std::span<float> samples) -> result<std::size_t> {
  std::unique_ptr<Decoder> retired;
  std::unique_lock         guard{impl_->mutex};
  auto* const              slot = impl_->await_voice(handle, guard);
  if (!impl_->offline) return std::unexpected(error::invalid_argument);
  if (!slot) return std::unexpected(error::invalid_handle);
  auto const& s = slot->state;
  if (samples.size() % s.stream.channels) return std::unexpected(error::invalid_argument);
  std::ranges::fill(samples, 0.F);
  if (impl_->suspended || !s.playing || samples.empty()) return 0;
  if (!slot->pcm) {
    auto const start = pcm_frame(s.stream, slot->playback.seconds);
    if (!slot->decoder->seek(start)) return std::unexpected(error::seek_failed);
    slot->pcm = std::make_unique<PcmStream>();
    slot->pcm->reset(s, start);
  }
  auto const   rate  = impl_->requested_rate ? impl_->requested_rate : s.stream.sample_rate;
  double const step  = static_cast<double>(s.stream.sample_rate) * s.frequency_ratio / rate;
  auto         count = slot->pcm->read(*slot->decoder, samples, step);
  if (!count) return std::unexpected(count.error());
  retired = slot->tick(static_cast<double>(*count) / rate, slot->pcm->done());
  return *count;
}

auto AudioSystem::set_suspended(bool suspended) -> void {
  std::lock_guard guard{impl_->mutex};
  if (std::exchange(impl_->suspended, suspended) == suspended) return;
  impl_->pending = true;
  impl_->wake.notify_all();
}

auto AudioSystem::suspended() const noexcept -> bool {
  std::lock_guard guard{impl_->mutex};
  return impl_->suspended;
}

auto AudioSystem::advance(double dt_sec) -> status {
  if (
    !std::isfinite(dt_sec)
    || dt_sec < 0
    || (impl_->realtime && (impl_->background_decode || output_mode() == audio_output_mode::auto_xaudio2))
  )
    return std::unexpected(error::invalid_argument);
  impl_->advance(dt_sec);
  return {};
}
}  // namespace engine::audio
