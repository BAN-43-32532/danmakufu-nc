module;
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <windows.h>
#include <xaudio2.h>

module dnh.engine.audio;
import std;

namespace engine::audio {
auto woo_gain(double rate) -> double {
  if (rate <= 0) return 0;
  if (rate >= 1) return 1;
  auto const db = 33.2 * std::log10(rate);
  return std::pow(10.0, db / 20.0);
}

// Owned exclusively by the worker. No XAudio2 call needs the control mutex.
struct Endpoint {
  struct Events {
    IXAudio2EngineCallback     callback{&table};
    IXAudio2EngineCallbackVtbl table{pass, pass, fail};
    std::atomic<HRESULT>       failure{S_OK};

    static auto STDMETHODCALLTYPE pass(IXAudio2EngineCallback*) -> void {}

    static auto STDMETHODCALLTYPE fail(IXAudio2EngineCallback* self, HRESULT hr) -> void {
      reinterpret_cast<Events*>(self)->failure.store(hr);
    }
  } events;

  static_assert(std::is_standard_layout_v<Events>);

  HMODULE                 module{};
  IXAudio2*               device{};
  IXAudio2MasteringVoice* master{};
  bool                    registered{};
  HRESULT                 com{CoInitializeEx(nullptr, COINIT_MULTITHREADED)};

  auto open(bool mute) -> HRESULT {
    if (FAILED(com)) return com;
    module = LoadLibraryW(L"xaudio2_9.dll");
    if (!module) return HRESULT_FROM_WIN32(GetLastError());
    auto const entry = GetProcAddress(module, "XAudio2Create");
    if (!entry) return HRESULT_FROM_WIN32(GetLastError());
    auto const create = reinterpret_cast<decltype(&XAudio2Create)>(reinterpret_cast<void (*)()>(entry));
    auto       hr     = create(&device, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr)) return hr;
    hr = IXAudio2_RegisterForCallbacks(device, &events.callback);
    if (FAILED(hr)) return hr;
    registered = true;
    hr         = IXAudio2_CreateMasteringVoice(device, &master, 2, 0, 0, nullptr, nullptr, AudioCategory_GameEffects);
    if (FAILED(hr) || !mute) return hr;
    // The hidden desktop shares the endpoint. Silence this graph before any
    // source voice exists and fail closed if the driver cannot confirm it.
    hr = IXAudio2MasteringVoice_SetVolume(master, 0.0f, XAUDIO2_COMMIT_NOW);
    if (FAILED(hr)) return hr;
    float gain = 1;
    IXAudio2MasteringVoice_GetVolume(master, &gain);
    if (gain != 0) return E_FAIL;
    std::fputs("xaudio2 master=muted verified\n", stderr);
    return S_OK;
  }

  ~Endpoint() {
    if (registered) IXAudio2_UnregisterForCallbacks(device, &events.callback);
    if (master) IXAudio2MasteringVoice_DestroyVoice(master);
    if (device) IXAudio2_Release(device);
    if (module) FreeLibrary(module);
    if (SUCCEEDED(com)) CoUninitialize();
  }
};

struct Playback {
  VoiceHandle              handle;
  std::uint64_t            revision;
  std::shared_ptr<Decoder> decoder;
  VoiceSnapshot            state;
};

namespace {
[[nodiscard]] auto pcm_frame(StreamInfo const& stream, double time) noexcept -> std::uint64_t {
  return std::min(stream.frames, static_cast<std::uint64_t>(std::llround(time * stream.sample_rate)));
}

[[nodiscard]] auto pcm_loop(VoiceSnapshot const& state) noexcept -> Loop {
  if (!state.play.loop_enable) return {};
  return {pcm_frame(state.stream, state.play.loop_start), pcm_frame(state.stream, state.play.loop_end)};
}
}  // namespace

struct Channel {
  IXAudio2SourceVoice*              voice{};
  std::array<std::vector<float>, 3> buffers;
  std::size_t                       next{};
  std::uint64_t                     revision{}, played{}, sent{};
  VoiceHandle                       handle{};
  std::uint32_t                     rate{}, channels{};
  std::uint64_t                     baseline{};
  Loop                              loop{};
  bool                              eof{}, started{}, drained{};

  ~Channel() {
    if (voice) IXAudio2SourceVoice_DestroyVoice(voice);
  }

  auto open(Endpoint& endpoint, Playback const& job) -> HRESULT {
    auto const& s = job.state;
    handle        = job.handle;
    rate          = s.stream.sample_rate;
    channels      = s.stream.channels;
    WAVEFORMATEX format{
      WAVE_FORMAT_IEEE_FLOAT,
      static_cast<WORD>(channels),
      rate,
      rate * channels * 4,
      static_cast<WORD>(channels * 4),
      32,
      0
    };
    auto const hr = IXAudio2_CreateSourceVoice(
      endpoint.device, &voice, &format, XAUDIO2_VOICE_NOPITCH, 1.0F, nullptr, nullptr, nullptr
    );
    return hr;
  }

  auto flush() -> HRESULT {
    auto hr = IXAudio2SourceVoice_Stop(voice, 0, 0);
    if (SUCCEEDED(hr)) hr = IXAudio2SourceVoice_FlushSourceBuffers(voice);
    started  = false;
    revision = 0;
    return hr;
  }

  auto busy() const -> bool {
    XAUDIO2_VOICE_STATE state{};
    IXAudio2SourceVoice_GetState(voice, &state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    return state.BuffersQueued != 0;
  }

  auto prepare(Playback const& job) -> HRESULT {
    if (revision == job.revision) return S_OK;
    XAUDIO2_VOICE_STATE current{};
    IXAudio2SourceVoice_GetState(voice, &current, 0);
    baseline = current.SamplesPlayed;
    played = sent = next = 0;
    eof = drained = false;
    auto const& s = job.state;
    loop          = pcm_loop(s);
    if (!job.decoder->seek(pcm_frame(s.stream, s.position))) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    revision = job.revision;
    for (auto& block: buffers) block.resize(std::max<std::size_t>(1, static_cast<std::size_t>(rate) / 50) * channels);
    return S_OK;
  }

  auto pump(Endpoint& endpoint, Playback const& job, std::uint64_t& submitted) -> HRESULT {
    auto const& s  = job.state;
    auto        hr = IXAudio2SourceVoice_SetVolume(voice, static_cast<float>(s.gain), 0);
    if (FAILED(hr)) return hr;
    if (channels <= 2) {
      std::array const matrix{s.left, channels == 1 ? s.right : 0.0F, 0.0F, s.right};
      hr = IXAudio2SourceVoice_SetOutputMatrix(
        voice, reinterpret_cast<IXAudio2Voice*>(endpoint.master), channels, 2, matrix.data(), 0
      );
      if (FAILED(hr)) return hr;
    }
    XAUDIO2_VOICE_STATE current{};
    IXAudio2SourceVoice_GetState(voice, &current, 0);
    drained = eof && !current.BuffersQueued;
    played  = drained ? sent : current.SamplesPlayed - baseline;
    for (auto queued = current.BuffersQueued; !eof && queued < buffers.size(); ++queued) {
      auto& block = buffers[next];
      auto  count = job.decoder->read(block, loop);
      if (!count) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
      eof = *count < block.size() / channels || (!loop.end && job.decoder->tell() == s.stream.frames);
      if (!*count) break;
      XAUDIO2_BUFFER packet{};
      packet.pAudioData = reinterpret_cast<const BYTE*>(block.data());
      packet.AudioBytes = static_cast<UINT32>(*count * channels * sizeof(float));
      // Keep SamplesPlayed cumulative across flushes. Queue exhaustion marks EOF.
      hr                = IXAudio2SourceVoice_SubmitSourceBuffer(voice, &packet, nullptr);
      if (FAILED(hr)) return hr;
      sent += *count;
      ++submitted;
      next = (next + 1) % buffers.size();
    }
    if (started) return S_OK;
    started = true;
    return IXAudio2SourceVoice_Start(voice, 0, 0);
  }
};

struct AudioSystem::Impl {
  // Kahan summation keeps split ticks aligned with end, loop and fade boundaries.
  struct Clock {
    double seconds{};
    double error{};

    auto tick(double dt) -> void {
      auto const delta = dt - error;
      auto const next  = seconds + delta;
      error            = (next - seconds) - delta;
      seconds          = next;
    }
  };

  struct Slot {
    std::uint32_t            generation{1};
    std::shared_ptr<Decoder> decoder;
    bool                     paused{};
    std::uint64_t            revision{};
    VoiceSnapshot            state;
    Clock                    playback, fade;
    double                   initial_volume{};

    auto reset_fade() -> void {
      initial_volume = state.volume;
      fade           = {};
    }

    auto release() -> std::shared_ptr<Decoder> {
      ++generation;
      return std::move(decoder);
    }

    auto tick(double dt_sec, bool drained = false) -> std::shared_ptr<Decoder> {
      if (state.fade_rate != 0) {
        fade.tick(dt_sec);
        state.volume = std::clamp(initial_volume + state.fade_rate * fade.seconds, 0.0, 100.0);
        if (state.fade_delete && state.volume == 0) { return release(); }
      }
      if (!state.playing) return {};
      playback.tick(dt_sec);
      auto&       position = playback.seconds;
      auto const& p        = state.play;
      if (p.loop_enable && position >= p.loop_end) {
        position = p.loop_start + std::fmod(position - p.loop_end, p.loop_end - p.loop_start);
      } else if (!p.loop_enable && (drained || position >= state.stream.duration())) {
        position      = state.stream.duration();
        state.playing = false;
        if (state.auto_delete) return release();
      }
      return {};
    }
  };

  std::vector<Slot>     slots;
  std::array<double, 3> divisions{100, 100, 100};

  std::mutex              mutex;
  std::condition_variable wake;
  bool                    pending{};
  OutputStatus            output{};
  std::uint64_t           revision{};
  simd::Plan const        plan;
  bool const              muted;
  bool const              offline;
  std::jthread            worker;  // Joined before slots or mutex are destroyed.

  Impl(audio_output_mode mode, simd::Plan selected, bool mute):
    plan(selected), muted(mute), offline(mode == audio_output_mode::offline_pcm) {
    if (offline) output.mode = mode;
    if (mode == audio_output_mode::auto_xaudio2) {
      output.ready = false;
      worker       = std::jthread([this](std::stop_token const& stop) { run(stop); });
    }
  }

  ~Impl() { quiesce(); }

  void quiesce() {
    if (worker.joinable()) {
      worker.request_stop();
      {
        std::lock_guard guard(mutex);
        signal();
      }
      worker.join();
    }
  }

  auto signal() -> void {
    pending = true;
    wake.notify_one();
  }

  auto wait(std::stop_token const& stop) -> void {
    std::unique_lock lock(mutex);
    wake.wait_for(lock, std::chrono::milliseconds(4), [&] { return pending || stop.stop_requested(); });
    pending = false;
  }

  auto snapshot(Slot const& slot, bool raw_rate = false) const -> VoiceSnapshot {
    auto state            = slot.state;
    state.position        = slot.playback.seconds;
    state.division_volume = divisions[std::to_underlying(state.division)];
    auto const rate       = state.volume * state.division_volume / 10000.0;
    state.gain            = raw_rate ? rate : woo_gain(rate);
    return state;
  }

  auto mix(std::stop_token const& stop) -> HRESULT {
    Endpoint endpoint;
    auto     hr = endpoint.open(muted);
    if (FAILED(hr)) return hr;
    {
      std::lock_guard guard(mutex);
      output.mode  = audio_output_mode::auto_xaudio2;
      output.ready = true;
    }

    struct Pair {
      std::unique_ptr<Channel> active, standby;
    };

    std::map<std::uint32_t, Pair>         voices;
    std::vector<Playback>                 work;
    std::vector<float>                    gains;
    std::vector<std::shared_ptr<Decoder>> retired;
    auto                                  last = std::chrono::steady_clock::now();
    while (!stop.stop_requested()) {
      hr = endpoint.events.failure.load();
      if (FAILED(hr)) return hr;
      work.clear();
      retired.clear();
      auto const now = std::chrono::steady_clock::now();
      auto const dt  = std::chrono::duration<double>(now - last).count();
      last           = now;
      {
        std::lock_guard guard(mutex);
        retired.reserve(slots.size());
        for (std::uint32_t i = 0; i < slots.size(); ++i) {
          auto& slot = slots[i];
          if (!slot.decoder) continue;
          if (!slot.state.playing) {
            if (auto decoder = slot.tick(dt)) {
              retired.push_back(std::move(decoder));
              continue;
            }
            if (!voices.contains(i)) continue;
          }
          work.push_back({
            {i, slot.generation},
            slot.revision, slot.decoder, snapshot(slot, true)
          });
        }
      }
      // Batch Woo's gain curve after releasing the control lock. XAudio2 owns PCM mixing.
      gains.resize(work.size());
      for (std::size_t i = 0; i < work.size(); ++i) gains[i] = static_cast<float>(work[i].state.gain);
      plan.gain(gains);
      for (std::size_t i = 0; i < work.size(); ++i) work[i].state.gain = gains[i];
      std::uint64_t destroyed{};
      std::erase_if(voices, [&](auto const& node) {
        auto const& channel = *node.second.active;
        // Jobs are collected in slot order. Avoid a full rescan per cached voice.
        auto const  job =
          std::ranges::lower_bound(work, node.first, {}, [](Playback const& item) { return item.handle.index; });
        if (
          job != work.end()
          && job->handle == channel.handle
          && job->state.stream.sample_rate == channel.rate
          && job->state.stream.channels == channel.channels
        )
          return false;
        destroyed += node.second.standby ? 2u : 1u;
        return true;
      });
      if (destroyed) {
        std::lock_guard guard(mutex);
        output.source_voices_destroyed += destroyed;
      }
      for (auto const& job: work) {
        if (stop.stop_requested()) break;
        if (!job.state.playing) {
          if (auto it = voices.find(job.handle.index); it != voices.end() && it->second.active->revision) {
            hr = it->second.active->flush();
            if (FAILED(hr)) return hr;
          }
          continue;
        }
        auto&                    pair = voices[job.handle.index];
        // Stop is asynchronous. Keep queued PCM alive and start the next revision on the other voice.
        std::unique_ptr<Channel> retiring;
        if (pair.active && pair.active->revision != job.revision) {
          if (pair.active->revision) {
            hr = pair.active->flush();
            if (FAILED(hr)) return hr;
          }
          pair.active.swap(pair.standby);
          if (pair.active && pair.active->busy()) {
            hr = pair.active->flush();
            if (FAILED(hr)) return hr;
            if (pair.active->busy()) retiring = std::move(pair.active);
          }
        }
        if (!pair.active) {
          pair.active = std::make_unique<Channel>();
          hr          = pair.active->open(endpoint, job);
          if (FAILED(hr)) return hr;
          std::lock_guard guard(mutex);
          ++output.source_voices_created;
        }
        auto& channel          = *pair.active;
        hr                     = channel.prepare(job);
        auto const    starting = !channel.started;
        auto const    previous = channel.played;
        std::uint64_t submitted{};
        if (SUCCEEDED(hr)) hr = channel.pump(endpoint, job, submitted);
        if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_INVALID_DATA)) return hr;
        auto const result   = std::exchange(hr, S_OK);
        bool const replaced = static_cast<bool>(retiring);
        retiring.reset();
        std::shared_ptr<Decoder> released;
        std::lock_guard          guard(mutex);
        output.buffers_submitted += submitted;
        if (replaced) ++output.source_voices_destroyed;
        if (starting && SUCCEEDED(result)) ++output.source_starts;
        auto* slot = find(job.handle);
        if (!slot || slot->revision != job.revision || !slot->state.playing) continue;
        if (FAILED(result)) {
          slot->state.playing = false;
          output.hresult      = result;
          if (slot->state.auto_delete) released = slot->release();
          continue;
        }
        auto const frames     = channel.played - previous;
        output.frames_played += frames;
        released              = slot->tick(static_cast<double>(frames) / job.state.stream.sample_rate, channel.drained);
      }
      wait(stop);
    }
    return S_OK;
  }

  auto run(std::stop_token const& stop) -> void {
    auto const hr = mix(stop);
    if (SUCCEEDED(hr)) return;
    {
      std::lock_guard guard(mutex);
      output.mode    = audio_output_mode::silent_virtual_clock;
      output.hresult = hr;
      output.ready   = true;
    }
    std::fprintf(stderr, "XAudio2 unavailable HRESULT=0x%08lX, using silent clock\n", static_cast<unsigned long>(hr));
    auto last = std::chrono::steady_clock::now();
    while (!stop.stop_requested()) {
      wait(stop);
      auto const now = std::chrono::steady_clock::now();
      advance(std::chrono::duration<double>(now - last).count());
      last = now;
    }
  }

  auto advance(double dt) -> void {
    std::vector<std::shared_ptr<Decoder>> released;
    std::lock_guard                       guard(mutex);
    released.reserve(slots.size());
    for (auto& slot: slots)
      if (slot.decoder) {
        if (auto decoder = slot.tick(dt)) released.push_back(std::move(decoder));
      }
  }

  auto find(VoiceHandle handle) -> Slot* {
    if (handle.index >= slots.size()) return nullptr;
    auto& slot = slots[handle.index];
    return slot.decoder && slot.generation == handle.generation ? &slot : nullptr;
  }
};

AudioSystem::AudioSystem(audio_output_mode mode, simd::Plan plan, bool mute):
  impl_(std::make_unique<Impl>(mode, plan, mute)) {}

AudioSystem::AudioSystem(AudioSystem&&) noexcept                    = default;
auto AudioSystem::operator=(AudioSystem&&) noexcept -> AudioSystem& = default;
AudioSystem::~AudioSystem()                                         = default;

auto AudioSystem::output_status() const -> OutputStatus {
  std::lock_guard guard(impl_->mutex);
  return impl_->output;
}

auto AudioSystem::output_mode() const -> audio_output_mode { return output_status().mode; }

auto AudioSystem::create_voice(ByteSource source) -> result<VoiceHandle> {
  // The silent clock advances from stream metadata and never requests a PCM buffer.
  auto decoder = Decoder::open(std::move(source), impl_->offline || impl_->worker.joinable());
  if (!decoder) return std::unexpected(decoder.error());
  auto            owned = std::make_shared<Decoder>(std::move(*decoder));
  std::lock_guard guard(impl_->mutex);
  auto&           slots = impl_->slots;
  std::size_t     index{};
  while (index < slots.size() && (slots[index].decoder || !slots[index].generation)) ++index;
  if (index == slots.size()) slots.emplace_back();
  auto& slot    = slots[index];
  slot.playback = {};
  slot.state    = {.stream = owned->info()};
  slot.paused   = false;
  slot.decoder  = std::move(owned);
  ++impl_->output.voices_created;
  return VoiceHandle{static_cast<std::uint32_t>(index), slot.generation};
}

auto AudioSystem::destroy_voice(VoiceHandle handle) -> status {
  std::shared_ptr<Decoder> retired;
  std::lock_guard          guard(impl_->mutex);
  auto*                    slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  retired = slot->release();
  impl_->signal();
  return {};
}

void AudioSystem::quiesce() { impl_->quiesce(); }

auto AudioSystem::clear() -> void {
  std::vector<std::shared_ptr<Decoder>> retired;
  std::lock_guard                       guard(impl_->mutex);
  retired.reserve(impl_->slots.size());
  for (auto& slot: impl_->slots)
    if (slot.decoder) retired.push_back(slot.release());
  impl_->signal();
}

auto AudioSystem::play(VoiceHandle handle, PlayParams params) -> status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  auto& state = slot->state;
  if (state.playing && !params.retrigger_if_playing) return {};
  auto const duration = state.stream.duration();
  if (params.loop_end == 0 || (params.loop_enable && params.loop_end > duration && std::isfinite(params.loop_end)))
    params.loop_end = duration;
  if (!state.playing && slot->paused && params.resume_from_pause) params.start_time = slot->playback.seconds;
  if (!(params.start_time >= 0 && params.start_time < duration) ||
      (params.loop_enable && !(params.loop_start >= 0 && params.loop_start < params.loop_end &&
                               params.loop_end <= duration && params.start_time < params.loop_end)))
    return std::unexpected(error::invalid_argument);
  slot->paused   = false;
  slot->revision = ++impl_->revision;
  slot->playback = {params.start_time};
  state.play     = params;
  ++impl_->output.voices_played;
  state.playing = true;
  if (state.fade_delete) state.volume = 100;
  state.fade_delete = false;
  state.fade_rate   = 0;
  impl_->signal();
  return {};
}

auto AudioSystem::stop(VoiceHandle handle) -> status {
  std::shared_ptr<Decoder> retired;
  std::lock_guard          guard(impl_->mutex);
  auto*                    slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (slot->state.playing) slot->paused = true;
  slot->state.playing = false;
  if (slot->state.auto_delete) retired = slot->release();
  impl_->signal();
  return {};
}

auto AudioSystem::seek(VoiceHandle handle, double seconds) -> status {
  std::shared_ptr<Decoder> retired;
  std::lock_guard          guard(impl_->mutex);
  auto*                    slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  auto& state = slot->state;
  if (!(seconds >= 0 && seconds <= state.stream.duration())) return std::unexpected(error::invalid_argument);
  if (state.playing && state.play.loop_enable && seconds >= state.play.loop_end)
    seconds =
      state.play.loop_start + std::fmod(seconds - state.play.loop_end, state.play.loop_end - state.play.loop_start);
  slot->playback = {seconds};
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
  std::lock_guard guard(impl_->mutex);
  activity.resize(impl_->slots.size());
  for (std::size_t i = 0; i < activity.size(); ++i) {
    auto const& slot = impl_->slots[i];
    activity[i]      = {slot.decoder ? slot.generation : 0, slot.state.playing, slot.state.auto_delete};
  }
}

auto AudioSystem::is_playing(VoiceHandle handle) const -> bool {
  std::lock_guard guard(impl_->mutex);
  auto const*     slot = impl_->find(handle);
  return slot && slot->state.playing;
}

auto AudioSystem::set_volume(VoiceHandle handle, double percent) -> status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (!std::isfinite(percent)) return std::unexpected(error::invalid_argument);
  slot->state.volume = std::clamp(percent, 0.0, 100.0);
  slot->reset_fade();
  return {};
}

auto AudioSystem::set_pan(VoiceHandle handle, double pan) -> status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (!std::isfinite(pan)) return std::unexpected(error::invalid_argument);
  // Woo computes DirectSound pan in hundredths of a decibel at SetPanRate time.
  auto& s                = slot->state;
  s.pan                  = std::clamp(pan, -100.0, 100.0);
  auto const rate        = s.volume / 100.0 * impl_->divisions[std::to_underlying(s.division)] / 100.0;
  auto const span        = static_cast<std::int32_t>(10000 * rate) / 2;
  auto const attenuation = static_cast<std::int32_t>(span * std::abs(s.pan) / 100.0);
  auto const gain        = static_cast<float>(std::pow(10.0, -attenuation / 2000.0));
  s.left                 = s.pan > 0 ? gain : 1.F;
  s.right                = s.pan < 0 ? gain : 1.F;
  return {};
}

auto AudioSystem::set_division(VoiceHandle handle, division division) -> status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (std::to_underlying(division) >= impl_->divisions.size()) return std::unexpected(error::invalid_argument);
  slot->state.division = division;
  return {};
}

auto AudioSystem::set_division_volume(division division, double percent) -> status {
  std::lock_guard guard(impl_->mutex);
  auto const      index = std::to_underlying(division);
  if (index >= impl_->divisions.size() || !std::isfinite(percent)) return std::unexpected(error::invalid_argument);
  impl_->divisions[index] = std::clamp(percent, 0.0, 100.0);
  return {};
}

auto AudioSystem::set_fade(VoiceHandle handle, double rate) -> status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (!std::isfinite(rate)) return std::unexpected(error::invalid_argument);
  slot->reset_fade();
  slot->state.fade_rate = rate;
  return {};
}

auto AudioSystem::set_fade_delete(VoiceHandle handle, double rate) -> status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  if (!std::isfinite(rate)) return std::unexpected(error::invalid_argument);
  slot->reset_fade();
  slot->state.fade_rate   = rate;
  slot->state.fade_delete = true;
  return {};
}

auto AudioSystem::set_auto_delete(VoiceHandle handle, bool enabled) -> status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  slot->state.auto_delete = enabled;
  return {};
}

auto AudioSystem::voice_snapshot(VoiceHandle handle) const -> result<VoiceSnapshot> {
  std::lock_guard guard(impl_->mutex);
  auto const*     slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  return impl_->snapshot(*slot);
}

auto AudioSystem::volume(VoiceHandle handle) const -> result<double> {
  return voice_snapshot(handle).transform([](auto const& s) { return s.volume; });
}

auto AudioSystem::fade_rate(VoiceHandle handle) const -> result<double> {
  return voice_snapshot(handle).transform([](auto const& s) { return s.fade_rate; });
}

auto AudioSystem::sample_rate(VoiceHandle handle) const -> result<std::uint32_t> {
  return voice_snapshot(handle).transform([](auto const& s) { return s.stream.sample_rate; });
}

auto AudioSystem::render_offline(VoiceHandle handle, std::span<float> samples) -> result<std::size_t> {
  if (!impl_->offline) return std::unexpected(error::invalid_argument);
  std::shared_ptr<Decoder> retired;
  std::lock_guard          guard(impl_->mutex);
  auto* const              slot = impl_->find(handle);
  if (!slot) return std::unexpected(error::invalid_handle);
  auto const& s = slot->state;
  if (samples.size() % s.stream.channels) return std::unexpected(error::invalid_argument);
  std::ranges::fill(samples, 0.F);
  if (!s.playing || samples.empty()) return 0;
  auto const start   = pcm_frame(s.stream, slot->playback.seconds);
  auto&      decoder = *slot->decoder;
  if (start != decoder.tell() && !decoder.seek(start)) return std::unexpected(error::seek_failed);
  auto const count = decoder.read(samples, pcm_loop(s));
  if (!count) return std::unexpected(count.error());
  retired = slot->tick(
    static_cast<double>(*count) / s.stream.sample_rate, !s.play.loop_enable && decoder.tell() == s.stream.frames
  );
  return *count;
}

auto AudioSystem::advance(double dt_sec) -> status {
  if (!std::isfinite(dt_sec) || dt_sec < 0 || impl_->worker.joinable()) return std::unexpected(error::invalid_argument);
  impl_->advance(dt_sec);
  return {};
}
}  // namespace engine::audio
