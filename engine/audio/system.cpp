module;
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#include <windows.h>
#include <xaudio2.h>

module dnh.engine.audio;

namespace engine::audio {
auto woo_gain(double rate) -> double {
  if (rate <= 0) return 0;
  if (rate >= 1) return 1;
  auto const db = 33.2 * std::log10(rate);
  return std::pow(10.0, db / 20.0);
}

// Owned exclusively by the worker. No XAudio2 call needs the control mutex.
struct Endpoint {
  struct Events final: IXAudio2EngineCallback {
    std::atomic<HRESULT> error{S_OK};

    auto STDMETHODCALLTYPE OnProcessingPassStart() -> void override {}

    auto STDMETHODCALLTYPE OnProcessingPassEnd() -> void override {}

    auto STDMETHODCALLTYPE OnCriticalError(HRESULT hr) -> void override { error.store(hr); }
  } events;

  HMODULE                 module{};
  IXAudio2*               device{};
  IXAudio2MasteringVoice* master{};
  bool                    registered{};
  HRESULT                 com{CoInitializeEx(nullptr, COINIT_MULTITHREADED)};

  auto open() -> HRESULT {
    if (FAILED(com)) return com;
    module = LoadLibraryW(L"xaudio2_9.dll");
    if (!module) return HRESULT_FROM_WIN32(GetLastError());
    auto const entry = GetProcAddress(module, "XAudio2Create");
    if (!entry) return HRESULT_FROM_WIN32(GetLastError());
    auto const create = reinterpret_cast<decltype(&XAudio2Create)>(reinterpret_cast<void (*)()>(entry));
    auto       hr     = create(&device, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr)) return hr;
    hr = device->RegisterForCallbacks(&events);
    if (FAILED(hr)) return hr;
    registered = true;
    return device->CreateMasteringVoice(&master, 2);
  }

  ~Endpoint() {
    if (registered) device->UnregisterForCallbacks(&events);
    if (master) master->DestroyVoice();
    if (device) device->Release();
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

struct Channel {
  IXAudio2SourceVoice*              voice{};
  std::array<std::vector<float>, 3> buffers;
  std::size_t                       next{};
  std::uint64_t                     revision{}, played{}, sent{};
  Loop                              loop{};
  bool                              eof{}, started{}, drained{};

  ~Channel() {
    if (voice) voice->DestroyVoice();
  }

  auto open(Endpoint& endpoint, Playback const& job) -> HRESULT {
    auto const&  s        = job.state;
    auto const   rate     = s.stream.sample_rate;
    auto const   channels = s.stream.channels;
    WAVEFORMATEX format{
      WAVE_FORMAT_IEEE_FLOAT,
      static_cast<WORD>(channels),
      rate,
      rate * channels * 4,
      static_cast<WORD>(channels * 4),
      32,
      0
    };
    auto const hr = endpoint.device->CreateSourceVoice(&voice, &format, XAUDIO2_VOICE_NOPITCH, 1.0F);
    if (FAILED(hr)) return hr;
    auto const frame = [&](double time) {
      return std::min(s.stream.frames, static_cast<std::uint64_t>(std::llround(time * rate)));
    };
    if (s.play.loop_enable) loop = {frame(s.play.loop_start), frame(s.play.loop_end)};
    if (!job.decoder->seek(frame(s.position))) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    revision = job.revision;
    for (auto& block: buffers) block.resize((static_cast<std::size_t>(rate) / 50) * channels);
    return S_OK;
  }

  auto pump(Endpoint& endpoint, Playback const& job, std::uint64_t& submitted) -> HRESULT {
    auto const& s        = job.state;
    auto const  channels = s.stream.channels;
    auto        hr       = voice->SetVolume(static_cast<float>(s.gain));
    if (FAILED(hr)) return hr;
    auto const pan   = static_cast<float>(s.pan / 100.0);
    auto const left  = 1.0F - std::max(pan, 0.0F);
    auto const right = 1.0F + std::min(pan, 0.0F);
    if (channels <= 2) {
      std::array const matrix{left, channels == 1 ? right : 0.0F, 0.0F, right};
      hr = voice->SetOutputMatrix(endpoint.master, channels, 2, matrix.data());
      if (FAILED(hr)) return hr;
    }
    XAUDIO2_VOICE_STATE current{};
    voice->GetState(&current, 0);
    drained = eof && !current.BuffersQueued;
    played  = drained ? sent : current.SamplesPlayed;
    for (auto queued = current.BuffersQueued; !eof && queued < buffers.size(); ++queued) {
      auto& block = buffers[next];
      auto  count = job.decoder->read(block, loop);
      if (!count) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
      eof = !loop.end && job.decoder->tell() == s.stream.frames;
      if (!*count) break;
      XAUDIO2_BUFFER packet{};
      packet.pAudioData = reinterpret_cast<const BYTE*>(block.data());
      packet.AudioBytes = static_cast<UINT32>(*count * channels * sizeof(float));
      if (eof) packet.Flags = XAUDIO2_END_OF_STREAM;
      hr = voice->SubmitSourceBuffer(&packet);
      if (FAILED(hr)) return hr;
      sent += *count;
      ++submitted;
      next = (next + 1) % buffers.size();
    }
    if (started) return S_OK;
    started = true;
    return voice->Start();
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

  std::mutex    mutex;
  OutputStatus  status{};
  std::uint64_t revision{};
  std::jthread  worker;  // Joined before slots or mutex are destroyed.

  explicit Impl(AudioOutputMode mode) {
    if (mode == AudioOutputMode::auto_xaudio2) {
      status.ready = false;
      worker       = std::jthread([this](std::stop_token const& stop) { run(stop); });
    }
  }

  auto snapshot(Slot const& slot) const -> VoiceSnapshot {
    auto state            = slot.state;
    state.position        = slot.playback.seconds;
    state.division_volume = divisions[std::to_underlying(state.division)];
    state.gain            = woo_gain(state.volume * state.division_volume / 10000.0);
    return state;
  }

  auto mix(std::stop_token const& stop) -> HRESULT {
    Endpoint endpoint;
    auto     hr = endpoint.open();
    if (FAILED(hr)) return hr;
    {
      std::lock_guard guard(mutex);
      status.mode  = AudioOutputMode::auto_xaudio2;
      status.ready = true;
    }
    std::map<std::uint32_t, Channel>      voices;
    std::vector<Playback>                 work;
    std::vector<std::shared_ptr<Decoder>> retired;
    auto                                  last = std::chrono::steady_clock::now();
    while (!stop.stop_requested()) {
      hr = endpoint.events.error.load();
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
            if (auto decoder = slot.tick(dt)) retired.push_back(std::move(decoder));
          } else
            work.push_back({
              {i, slot.generation},
              slot.revision, slot.decoder, snapshot(slot)
            });
        }
      }
      std::erase_if(voices, [&](auto const& node) {
        return std::ranges::none_of(work, [&](auto const& job) { return job.revision == node.second.revision; });
      });
      for (auto const& job: work) {
        if (stop.stop_requested()) break;
        auto& channel = voices[job.handle.index];
        if (!channel.voice) hr = channel.open(endpoint, job);
        auto const    previous = channel.played;
        std::uint64_t submitted{};
        if (SUCCEEDED(hr)) hr = channel.pump(endpoint, job, submitted);
        if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_INVALID_DATA)) return hr;
        auto const               result = std::exchange(hr, S_OK);
        std::shared_ptr<Decoder> released;
        std::lock_guard          guard(mutex);
        status.buffers_submitted += submitted;
        auto* slot                = find(job.handle);
        if (!slot || slot->revision != job.revision || !slot->state.playing) continue;
        if (FAILED(result)) {
          slot->state.playing = false;
          status.hresult      = result;
          if (slot->state.auto_delete) released = slot->release();
          continue;
        }
        auto const frames     = channel.played - previous;
        status.frames_played += frames;
        released              = slot->tick(static_cast<double>(frames) / job.state.stream.sample_rate, channel.drained);
      }
      Sleep(4);
    }
    return S_OK;
  }

  auto run(std::stop_token const& stop) -> void {
    auto const hr = mix(stop);
    if (SUCCEEDED(hr)) return;
    {
      std::lock_guard guard(mutex);
      status.mode    = AudioOutputMode::silent_virtual_clock;
      status.hresult = hr;
      status.ready   = true;
    }
    std::fprintf(stderr, "XAudio2 unavailable HRESULT=0x%08lX, using silent clock\n", static_cast<unsigned long>(hr));
    auto last = std::chrono::steady_clock::now();
    while (!stop.stop_requested()) {
      Sleep(4);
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

AudioSystem::AudioSystem(AudioOutputMode mode): impl_(std::make_unique<Impl>(mode)) {}

AudioSystem::AudioSystem(AudioSystem&&) noexcept                    = default;
auto AudioSystem::operator=(AudioSystem&&) noexcept -> AudioSystem& = default;
AudioSystem::~AudioSystem()                                         = default;

auto AudioSystem::output_status() const -> OutputStatus {
  std::lock_guard guard(impl_->mutex);
  return impl_->status;
}

auto AudioSystem::output_mode() const -> AudioOutputMode { return output_status().mode; }

auto AudioSystem::create_voice(ByteSource source) -> Result<VoiceHandle> {
  auto decoder = Decoder::open(std::move(source));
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
  ++impl_->status.voices_created;
  return VoiceHandle{static_cast<std::uint32_t>(index), slot.generation};
}

auto AudioSystem::destroy_voice(VoiceHandle handle) -> Status {
  std::shared_ptr<Decoder> retired;
  std::lock_guard          guard(impl_->mutex);
  auto*                    slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  retired = slot->release();
  return {};
}

auto AudioSystem::clear() -> void {
  std::vector<std::shared_ptr<Decoder>> retired;
  std::lock_guard                       guard(impl_->mutex);
  retired.reserve(impl_->slots.size());
  for (auto& slot: impl_->slots)
    if (slot.decoder) retired.push_back(slot.release());
}

auto AudioSystem::play(VoiceHandle handle, PlayParams params) -> Status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  auto& state = slot->state;
  if (state.playing && !params.restart) return {};
  auto const duration = state.stream.duration();
  if (params.loop_end == 0 || (params.loop_enable && params.loop_end > duration && std::isfinite(params.loop_end)))
    params.loop_end = duration;
  if (slot->paused && !params.restart) params.start_time = slot->playback.seconds;
  if (!(params.start_time >= 0 && params.start_time < duration) ||
      (params.loop_enable && !(params.loop_start >= 0 && params.loop_start < params.loop_end &&
                               params.loop_end <= duration && params.start_time < params.loop_end)))
    return std::unexpected(Error::invalid_argument);
  slot->paused   = false;
  slot->revision = ++impl_->revision;
  slot->playback = {params.start_time};
  state.play     = params;
  ++impl_->status.voices_played;
  state.playing = true;
  if (state.fade_delete) state.volume = 100;
  state.fade_delete = false;
  state.fade_rate   = 0;
  return {};
}

auto AudioSystem::stop(VoiceHandle handle) -> Status {
  std::shared_ptr<Decoder> retired;
  std::lock_guard          guard(impl_->mutex);
  auto*                    slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (slot->state.playing) slot->paused = true;
  slot->state.playing = false;
  if (slot->state.auto_delete) retired = slot->release();
  return {};
}

auto AudioSystem::seek(VoiceHandle handle, double seconds) -> Status {
  std::shared_ptr<Decoder> retired;
  std::lock_guard          guard(impl_->mutex);
  auto*                    slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  auto& state = slot->state;
  if (!(seconds >= 0 && seconds <= state.stream.duration())) return std::unexpected(Error::invalid_argument);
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
  return {};
}

auto AudioSystem::is_playing(VoiceHandle handle) const -> bool {
  std::lock_guard guard(impl_->mutex);
  auto const*     slot = impl_->find(handle);
  return slot && slot->state.playing;
}

auto AudioSystem::set_volume(VoiceHandle handle, double percent) -> Status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (!std::isfinite(percent)) return std::unexpected(Error::invalid_argument);
  slot->state.volume = std::clamp(percent, 0.0, 100.0);
  slot->reset_fade();
  return {};
}

auto AudioSystem::set_pan(VoiceHandle handle, double pan) -> Status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (!std::isfinite(pan)) return std::unexpected(Error::invalid_argument);
  slot->state.pan = std::clamp(pan, -100.0, 100.0);
  return {};
}

auto AudioSystem::set_division(VoiceHandle handle, Division division) -> Status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (std::to_underlying(division) >= impl_->divisions.size()) return std::unexpected(Error::invalid_argument);
  slot->state.division = division;
  return {};
}

auto AudioSystem::set_division_volume(Division division, double percent) -> Status {
  std::lock_guard guard(impl_->mutex);
  auto const      index = std::to_underlying(division);
  if (index >= impl_->divisions.size() || !std::isfinite(percent)) return std::unexpected(Error::invalid_argument);
  impl_->divisions[index] = std::clamp(percent, 0.0, 100.0);
  return {};
}

auto AudioSystem::set_fade(VoiceHandle handle, double rate) -> Status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (!std::isfinite(rate)) return std::unexpected(Error::invalid_argument);
  slot->reset_fade();
  slot->state.fade_rate   = rate;
  slot->state.fade_delete = false;
  return {};
}

auto AudioSystem::set_fade_delete(VoiceHandle handle, double rate) -> Status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (rate == 0 || !std::isfinite(rate)) return std::unexpected(Error::invalid_argument);
  slot->reset_fade();
  slot->state.fade_rate   = -std::abs(rate);
  slot->state.fade_delete = true;
  return {};
}

auto AudioSystem::set_auto_delete(VoiceHandle handle, bool enabled) -> Status {
  std::lock_guard guard(impl_->mutex);
  auto*           slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  slot->state.auto_delete = enabled;
  return {};
}

auto AudioSystem::voice_snapshot(VoiceHandle handle) const -> Result<VoiceSnapshot> {
  std::lock_guard guard(impl_->mutex);
  auto const*     slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  return impl_->snapshot(*slot);
}

auto AudioSystem::volume(VoiceHandle handle) const -> Result<double> {
  return voice_snapshot(handle).transform([](auto const& s) { return s.volume; });
}

auto AudioSystem::fade_rate(VoiceHandle handle) const -> Result<double> {
  return voice_snapshot(handle).transform([](auto const& s) { return s.fade_rate; });
}

auto AudioSystem::sample_rate(VoiceHandle handle) const -> Result<std::uint32_t> {
  return voice_snapshot(handle).transform([](auto const& s) { return s.stream.sample_rate; });
}

auto AudioSystem::advance(double dt_sec) -> Status {
  if (!std::isfinite(dt_sec) || dt_sec < 0 || impl_->worker.joinable()) return std::unexpected(Error::invalid_argument);
  impl_->advance(dt_sec);
  return {};
}
}  // namespace engine::audio
