module;
#include <version>
#include <objbase.h>
#include <windows.h>
// The Windows SDK packs XAPO records at one byte. WinLibs omits that
// pragma, but XAudio2 passes 12-byte lock records on x64.
// clang-format off
#include <pshpack1.h>
#include <xapo.h>
#include <poppack.h>
// clang-format on
#include <xaudio2.h>

module dnc.engine.audio.mixer;
import std;
import dnc.engine.audio;

namespace engine::audio {
namespace {
// This is the Windows IXAPO ABI. Only the audio processor touches the envelope.
static_assert(sizeof(XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS) == sizeof(void*) + sizeof(UINT32));
static_assert(alignof(XAPO_PROCESS_BUFFER_PARAMETERS) == 1);

struct PeakLimiter {
  IXAPO     interface_{&table};
  IXAPOVtbl table{
    query,
    add_ref,
    release,
    properties,
    support,
    support,
    initialize,
    reset,
    lock,
    unlock,
    process,
    frames,
    frames
  };
  std::atomic<ULONG> references{1};
  UINT32             channels{};
  PeakLimiterDsp     dsp;

  static auto self(IXAPO* object) noexcept -> PeakLimiter& { return *reinterpret_cast<PeakLimiter*>(object); }

  static auto STDMETHODCALLTYPE query(IXAPO* object, REFIID id, void** out) noexcept -> HRESULT {
    if (!out) return E_POINTER;
    *out = nullptr;
    constexpr IID unknown{
      0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}
    };
    constexpr IID xapo{
      0xa410b984, 0x9839, 0x4819, {0xa0, 0xbe, 0x28, 0x56, 0xae, 0x6b, 0x3a, 0xdb}
    };
    if (id != unknown && id != xapo) return E_NOINTERFACE;
    *out = object;
    add_ref(object);
    return S_OK;
  }

  static auto STDMETHODCALLTYPE add_ref(IXAPO* object) noexcept -> ULONG {
    return self(object).references.fetch_add(1, std::memory_order_relaxed) + 1;
  }

  static auto STDMETHODCALLTYPE release(IXAPO* object) noexcept -> ULONG {
    auto&      limiter = self(object);
    auto const left    = limiter.references.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (!left) delete &limiter;
    return left;
  }

  static auto STDMETHODCALLTYPE properties(IXAPO*, XAPO_REGISTRATION_PROPERTIES** out) noexcept -> HRESULT {
    if (!out) return E_POINTER;
    *out = static_cast<XAPO_REGISTRATION_PROPERTIES*>(CoTaskMemAlloc(sizeof(XAPO_REGISTRATION_PROPERTIES)));
    if (!*out) return E_OUTOFMEMORY;
    **out = {
      {0x52500415, 0xaf9b, 0x44a6, {0x87, 0x6d, 0x97, 0x18, 0x2e, 0xfd, 0xb6, 0x03}},
      L"dnc Peak Limiter",
      L"dnc",
      1,
      0,
      0x3f,
      1,
      1,
      1,
      1
    };
    return S_OK;
  }

  static auto valid(WAVEFORMATEX const& wave) noexcept -> bool {
    if (
      wave.nChannels < 1
      || wave.nChannels > 8
      || wave.nSamplesPerSec < 1000
      || wave.nSamplesPerSec > 200000
      || wave.wBitsPerSample != 32
      || wave.nBlockAlign != 4 * wave.nChannels
      || wave.nAvgBytesPerSec != wave.nBlockAlign * wave.nSamplesPerSec
    )
      return false;
    if (wave.wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (wave.wFormatTag != WAVE_FORMAT_EXTENSIBLE || wave.cbSize < 22) return false;
    auto const&    ex = *reinterpret_cast<WAVEFORMATEXTENSIBLE const*>(&wave);
    constexpr GUID ieee_float{
      3, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}
    };
    GUID subtype{};
    std::ranges::copy(
      std::as_bytes(std::span(&ex.SubFormat, 1)), std::as_writable_bytes(std::span(&subtype, 1)).begin()
    );
    return subtype == ieee_float && ex.Samples.wValidBitsPerSample == 32;
  }

  static auto STDMETHODCALLTYPE
  support(IXAPO*, WAVEFORMATEX const* fixed, WAVEFORMATEX const* asked, WAVEFORMATEX** suggestion) noexcept -> HRESULT {
    if (suggestion) *suggestion = nullptr;
    if (!asked) return E_POINTER;
    if (
      valid(*asked)
      && (!fixed || (valid(*fixed) && fixed->nChannels == asked->nChannels && fixed->nSamplesPerSec == asked->nSamplesPerSec))
    )
      return S_OK;
    if (suggestion) {
      auto const& base  = fixed ? *fixed : *asked;
      auto const  count = std::ranges::clamp(base.nChannels, WORD{1}, WORD{8});
      auto const  rate  = base.nSamplesPerSec >= 1000 && base.nSamplesPerSec <= 200000 ? base.nSamplesPerSec : 48000UL;
      *suggestion       = static_cast<WAVEFORMATEX*>(CoTaskMemAlloc(sizeof(WAVEFORMATEX)));
      if (!*suggestion) return E_OUTOFMEMORY;
      **suggestion = {WAVE_FORMAT_IEEE_FLOAT, count, rate, rate * count * 4, static_cast<WORD>(count * 4), 32, 0};
    }
    // MinGW's xapo.h omits XAPO_E_FORMAT_UNSUPPORTED.
    return MAKE_HRESULT(SEVERITY_ERROR, 0x897, 1);
  }

  static auto STDMETHODCALLTYPE initialize(IXAPO*, void const*, UINT32 size) noexcept -> HRESULT {
    return size ? E_INVALIDARG : S_OK;
  }

  static auto STDMETHODCALLTYPE reset(IXAPO* object) noexcept -> void { self(object).dsp.reset(); }

  static auto STDMETHODCALLTYPE lock(
    IXAPO*                                       object,
    UINT32                                       inputs,
    XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS const* in,
    UINT32                                       outputs,
    XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS const* out
  ) noexcept -> HRESULT {
    if (inputs != 1 || outputs != 1 || !in || !out || !in->pFormat || !out->pFormat) return E_INVALIDARG;
    auto const hr = support(object, in->pFormat, out->pFormat, nullptr);
    if (FAILED(hr)) return hr;
    auto& state    = self(object);
    state.channels = in->pFormat->nChannels;
    state.dsp      = PeakLimiterDsp(in->pFormat->nSamplesPerSec);
    return S_OK;
  }

  static auto STDMETHODCALLTYPE unlock(IXAPO* object) noexcept -> void { reset(object); }

  static auto STDMETHODCALLTYPE frames(IXAPO*, UINT32 count) noexcept -> UINT32 { return count; }

  static auto STDMETHODCALLTYPE process(
    IXAPO*                                object,
    UINT32                                inputs,
    XAPO_PROCESS_BUFFER_PARAMETERS const* in,
    UINT32                                outputs,
    XAPO_PROCESS_BUFFER_PARAMETERS*       out,
    WINBOOL                               enabled
  ) noexcept -> void {
    if (inputs != 1 || outputs != 1 || !in || !out) return;
    auto&      state     = self(object);
    auto const count     = in->ValidFrameCount;
    out->ValidFrameCount = count;
    out->BufferFlags     = in->BufferFlags;
    if (!enabled) {
      state.dsp.reset();
      return;
    }
    if (in->BufferFlags == XAPO_BUFFER_SILENT) {
      state.dsp.silence(count);
      return;
    }
    state.dsp.process({static_cast<float*>(in->pBuffer), std::size_t{count} * state.channels}, state.channels);
  }
};

static_assert(std::is_standard_layout_v<PeakLimiter> && std::meta::offset_of(^^PeakLimiter::interface_).bytes == 0);
}  // namespace

// Expose only the native COM factory to the ABI test. The portable audio
// interface never imports SDK types. The caller releases its initial reference.
extern "C" auto dnc_create_peak_limiter() noexcept -> IXAPO* {
  auto* limiter = new (std::nothrow) PeakLimiter;
  return limiter ? &limiter->interface_ : nullptr;
}

// Owned exclusively by the worker. No XAudio2 call needs the control mutex.
struct Endpoint {
  struct Events {
    IXAudio2EngineCallback     callback{&table};
    IXAudio2EngineCallbackVtbl table{pass, pass, fail};
    std::atomic<HRESULT>       failure{S_OK};

    static auto STDMETHODCALLTYPE pass(IXAudio2EngineCallback*) -> void {}

    static auto STDMETHODCALLTYPE fail(IXAudio2EngineCallback* self, HRESULT hr) -> void {
      reinterpret_cast<Events*>(self)->failure.store(FAILED(hr) ? hr : E_FAIL);
    }
  } events;

  static_assert(std::is_standard_layout_v<Events>);

  HMODULE                             module{};
  IXAudio2*                           device{};
  IXAudio2MasteringVoice*             master{};
  IXAudio2SubmixVoice*                limiter_bus{};
  std::array<IXAudio2SubmixVoice*, 3> division_buses{};
  std::mutex&                         mutex;
  OutputStatus&                       output;
  UINT32                              operation_set{};
  bool                                dirty{}, registered{};
  std::uint64_t                       reroutes{};

  Endpoint(std::mutex& lock, OutputStatus& status): mutex(lock), output(status) {}

  auto operation() noexcept -> UINT32 {
    dirty = true;
    return operation_set;
  }

  auto commit() -> HRESULT {
    if (!std::exchange(dirty, false)) return S_OK;
    auto const hr = IXAudio2_CommitChanges(device, operation_set);
    if (SUCCEEDED(hr)) {
      std::lock_guard lock{mutex};
      ++output.commits;
      output.division_gains = previous;
      output.reroutes      += std::exchange(reroutes, 0);
    }
    return hr;
  }

  auto attach_limiter() -> HRESULT {
    auto effect = dnc_create_peak_limiter();
    if (!effect) return E_OUTOFMEMORY;
    XAUDIO2_EFFECT_DESCRIPTOR descriptor{reinterpret_cast<IUnknown*>(effect), TRUE, 2};
    XAUDIO2_EFFECT_CHAIN      chain{1, &descriptor};
    auto const                hr = IXAudio2SubmixVoice_SetEffectChain(limiter_bus, &chain);
    IXAPO_Release(effect);
    return hr;
  }

  std::array<float, 3> previous{1, 1, 1};

  auto set_groups(std::array<double, 3> const& rates) -> HRESULT {
    for (std::size_t i = 0; i < rates.size(); ++i) {
      auto const gain = static_cast<float>(woo_gain(rates[i] / 100.0));
      if (gain == previous[i]) continue;
      auto const hr = IXAudio2SubmixVoice_SetVolume(division_buses[i], gain, operation());
      if (FAILED(hr)) return hr;
      previous[i] = gain;
    }
    return S_OK;
  }

  auto bus(division group) const noexcept -> IXAudio2Voice* {
    return reinterpret_cast<IXAudio2Voice*>(division_buses[std::to_underlying(group)]);
  }

  HRESULT com{CoInitializeEx(nullptr, COINIT_MULTITHREADED)};

  auto open(bool mute, std::uint32_t requested_rate) -> HRESULT {
    if (FAILED(com)) return com;
    module = LoadLibraryExW(L"xaudio2_9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return HRESULT_FROM_WIN32(GetLastError());
    auto const entry = GetProcAddress(module, "XAudio2Create");
    if (!entry) return HRESULT_FROM_WIN32(GetLastError());
    auto const create = reinterpret_cast<decltype(&XAudio2Create)>(reinterpret_cast<void (*)()>(entry));
    auto       hr     = create(&device, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr)) return hr;
    hr = IXAudio2_RegisterForCallbacks(device, &events.callback);
    if (FAILED(hr)) return hr;
    registered       = true;
    auto open_master = [&](std::uint32_t rate) {
      return IXAudio2_CreateMasteringVoice(device, &master, 2, rate, 0, nullptr, nullptr, AudioCategory_GameEffects);
    };
    hr = open_master(requested_rate);
    if (FAILED(hr) && requested_rate) hr = open_master(XAUDIO2_DEFAULT_SAMPLERATE);
    if (FAILED(hr)) return hr;
    if (mute) {
      // The hidden desktop shares the endpoint. Silence this graph before any
      // source voice exists and fail closed if the driver cannot confirm it.
      hr = IXAudio2MasteringVoice_SetVolume(master, 0.0f, XAUDIO2_COMMIT_NOW);
      if (FAILED(hr)) return hr;
      float gain = 1;
      IXAudio2MasteringVoice_GetVolume(master, &gain);
      if (gain != 0) return E_FAIL;
      io::diagnostic("xaudio2 master=muted verified\n");
    }
    XAUDIO2_VOICE_DETAILS info{};
    IXAudio2MasteringVoice_GetVoiceDetails(master, &info);
    auto const make_bus = [&](IXAudio2SubmixVoice** voice, UINT32 stage, auto* target) {
      XAUDIO2_SEND_DESCRIPTOR dest{0, reinterpret_cast<IXAudio2Voice*>(target)};
      XAUDIO2_VOICE_SENDS     sends{1, &dest};
      auto const result = IXAudio2_CreateSubmixVoice(device, voice, 2, info.InputSampleRate, 0, stage, &sends, nullptr);
      if (SUCCEEDED(result)) {
        std::lock_guard lock{mutex};
        ++output.submix_voices_created;
      }
      return result;
    };
    hr = make_bus(&limiter_bus, 1, master);
    if (FAILED(hr)) return hr;
    auto const active = SUCCEEDED(attach_limiter());
    if (!active) io::diagnostic("xaudio2 peak limiter unavailable, using dry submix\n");
    for (auto& group: division_buses) {
      hr = make_bus(&group, 0, limiter_bus);
      if (FAILED(hr)) return hr;
    }
    std::lock_guard lock{mutex};
    output.sample_rate    = info.InputSampleRate;
    output.limiter_active = active;
    return S_OK;
  }

  ~Endpoint() {
    if (registered) IXAudio2_UnregisterForCallbacks(device, &events.callback);
    auto const destroy = [&](IXAudio2SubmixVoice* voice) {
      if (!voice) return;
      IXAudio2SubmixVoice_DestroyVoice(voice);
      std::lock_guard lock{mutex};
      ++output.submix_voices_destroyed;
    };
    for (auto* group: division_buses) destroy(group);
    destroy(limiter_bus);
    if (master) IXAudio2MasteringVoice_DestroyVoice(master);
    if (device) IXAudio2_Release(device);
    if (module) FreeLibrary(module);
    if (SUCCEEDED(com)) CoUninitialize();
  }
};

struct Playback {
  VoiceHandle              handle;
  std::uint64_t            revision;
  std::unique_ptr<Decoder> decoder;
  VoiceSnapshot            state;
};

namespace {
[[nodiscard]] auto is_device_loss(HRESULT hr, Endpoint const& endpoint) noexcept -> bool {
  return hr == XAUDIO2_E_DEVICE_INVALIDATED
      || hr == static_cast<HRESULT>(0x88890004U)
      || FAILED(endpoint.events.failure.load());
}
}  // namespace

struct Channel {
  PcmStream                         pcm;
  IXAudio2SourceVoice*              voice{};
  std::array<std::vector<float>, 3> buffers;
  std::size_t                       next{};
  std::uint64_t                     revision{}, played{}, sent{};
  VoiceHandle                       handle{};
  std::uint32_t                     rate{}, channels{};
  std::uint64_t                     baseline{};
  Loop                              loop{};
  float                             last_ratio{1};
  float                             last_volume{-1.0F}, last_left{-1.0F}, last_right{-1.0F};
  bool                              eof{}, started{}, drained{}, levels_dirty{true};

  division group{};

  ~Channel() {
    if (voice) IXAudio2SourceVoice_DestroyVoice(voice);
  }

  auto open(Endpoint& endpoint, Playback const& job) -> HRESULT {
    auto const& s = job.state;
    if (
      !endpoint.device
      || s.stream.sample_rate < XAUDIO2_MIN_SAMPLE_RATE
      || s.stream.sample_rate > XAUDIO2_MAX_SAMPLE_RATE
      || s.stream.channels == 0
      || s.stream.channels > XAUDIO2_MAX_AUDIO_CHANNELS
    )
      return E_INVALIDARG;
    auto const block_align = static_cast<std::uint64_t>(s.stream.channels) * sizeof(float);
    auto const avg_bytes   = static_cast<std::uint64_t>(s.stream.sample_rate) * block_align;
    if (block_align > std::numeric_limits<WORD>::max() || avg_bytes > std::numeric_limits<DWORD>::max())
      return E_INVALIDARG;
    WAVEFORMATEX format{
      WAVE_FORMAT_IEEE_FLOAT,
      static_cast<WORD>(s.stream.channels),
      s.stream.sample_rate,
      static_cast<DWORD>(avg_bytes),
      static_cast<WORD>(block_align),
      32,
      0
    };
    group = s.division;
    XAUDIO2_SEND_DESCRIPTOR dest{0, endpoint.bus(group)};
    XAUDIO2_VOICE_SENDS     sends{1, &dest};
    auto const              hr =
      IXAudio2_CreateSourceVoice(endpoint.device, &voice, &format, 0, XAUDIO2_MAX_FREQ_RATIO, nullptr, &sends, nullptr);
    if (FAILED(hr)) return hr;
    handle   = job.handle;
    rate     = s.stream.sample_rate;
    channels = s.stream.channels;
    return hr;
  }

  auto flush(Endpoint& endpoint) -> HRESULT {
    auto const hr = IXAudio2SourceVoice_Stop(voice, 0, endpoint.operation());
    started       = false;
    revision      = 0;
    handle        = {};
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
    levels_dirty  = true;
    handle        = job.handle;
    auto const& s = job.state;
    loop          = pcm_loop(s);
    pcm.reset(s, pcm_frame(s.stream, s.position));
    if (!job.decoder->seek(pcm_frame(s.stream, s.position))) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    revision = job.revision;
    for (auto& block: buffers)
      block.resize(std::ranges::max(std::size_t{1}, static_cast<std::size_t>(rate) / 50) * channels);
    return S_OK;
  }

  auto pump(Endpoint& endpoint, Playback const& job, std::uint64_t& submitted) -> HRESULT {
    auto const& s   = job.state;
    auto const  vol = static_cast<float>(s.gain);
    HRESULT     hr  = S_OK;
    if (last_ratio != s.frequency_ratio) {
      hr = IXAudio2SourceVoice_SetFrequencyRatio(voice, s.frequency_ratio, XAUDIO2_COMMIT_NOW);
      if (FAILED(hr)) return hr;
      last_ratio = s.frequency_ratio;
    }
    if (group != s.division) {
      XAUDIO2_SEND_DESCRIPTOR dest{0, endpoint.bus(s.division)};
      XAUDIO2_VOICE_SENDS     sends{1, &dest};
      hr = IXAudio2SourceVoice_SetOutputVoices(voice, &sends);
      if (FAILED(hr)) return hr;
      group        = s.division;
      levels_dirty = true;
      ++endpoint.reroutes;
    }
    // Source and submix levels together reproduce the DirectSound volume.
    if (levels_dirty || vol != last_volume) {
      hr = IXAudio2SourceVoice_SetVolume(voice, vol, endpoint.operation());
      if (FAILED(hr)) return hr;
      last_volume = vol;
    }
    if (channels <= 2 && (levels_dirty || s.left != last_left || s.right != last_right)) {
      std::array const matrix{s.left, channels == 1 ? s.right : 0.0F, 0.0F, s.right};
      hr = IXAudio2SourceVoice_SetOutputMatrix(
        voice, endpoint.bus(group), channels, 2, matrix.data(), endpoint.operation()
      );
      if (FAILED(hr)) return hr;
      last_left  = s.left;
      last_right = s.right;
    }
    levels_dirty = false;
    XAUDIO2_VOICE_STATE current{};
    IXAudio2SourceVoice_GetState(voice, &current, 0);
    drained = eof && !current.BuffersQueued;
    played  = drained ? sent : current.SamplesPlayed - baseline;
    for (auto queued = current.BuffersQueued; !eof && queued < buffers.size(); ++queued) {
      auto& block = buffers[next];
      auto  count = pcm.read(*job.decoder, block);
      if (!count || (loop.end && (!*count || *count != block.size() / channels)))
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
      eof = !loop.end && (*count < block.size() / channels || pcm.done());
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
    return IXAudio2SourceVoice_Start(voice, 0, endpoint.operation());
  }
};

struct Mixer::Device {};

Mixer::Mixer(audio_output_mode mode, simd::Plan selected, bool mute, std::uint32_t rate, double speed):
  plan(selected),
  muted(mute),
  offline(mode == audio_output_mode::offline_pcm),
  realtime(mode == audio_output_mode::auto_xaudio2),
  requested_rate(rate >= XAUDIO2_MIN_SAMPLE_RATE && rate <= XAUDIO2_MAX_SAMPLE_RATE ? rate : 0),
  tempo(std::isfinite(speed) ? std::ranges::clamp(speed, .25, 5.) : 1.) {
  output.sample_rate = requested_rate;
  if (offline) output.mode = mode;
  background_decode = realtime;
  if (realtime) {
    output.ready = false;
    for (auto& thread: decoders) thread = std::jthread{[this] { decode(); }};
    worker = std::jthread([this](std::stop_token const& stop) { run(stop); });
  }
}

Mixer::~Mixer() { quiesce(); }

auto Mixer::quiesce() -> void {
  std::call_once(stopped, [this] {
    if (!worker.joinable()) return;
    worker.request_stop();
    {
      std::lock_guard guard{mutex};
      closing = true;
      for (auto& slot: slots)
        if (slot.decoding) slot.release();
      changed.notify_all();
      signal();
    }
    for (auto& thread: decoders) thread.join();
    worker.join();
  });
}

auto Mixer::decode() -> void {
  std::unique_lock lock{mutex};
  while (!closing) {
    changed.wait(lock, [&] { return closing || !queue.empty(); });
    if (closing) return;
    auto job = queue.front().lock();
    queue.pop_front();
    if (!job) continue;
    lock.unlock();
    auto const ok = job->decoder->make_resident();
    lock.lock();
    if (auto* slot = find(job->handle); slot && slot->decoding == job) {
      if (ok) {
        slot->decoder      = std::move(job->decoder);
        slot->state.stream = slot->decoder->info();
        slot->resident     = slot->decoder->resident();
        slot->decoding.reset();
        ++output.static_decodes;
      } else slot->release();
      changed.notify_all();
    }
  }
}

auto Mixer::mix(std::stop_token const& stop) -> HRESULT {
  Endpoint endpoint{mutex, output};
  auto     hr = endpoint.open(muted, requested_rate);
  if (FAILED(hr)) return hr;
  {
    std::lock_guard guard{mutex};
    output.mode    = audio_output_mode::auto_xaudio2;
    output.hresult = S_OK;
    output.ready   = true;
  }

  struct Pair {
    std::unique_ptr<Channel> active, standby;
  };

  constexpr std::size_t max_idle_voices{32};
  constexpr std::size_t max_draining_voices{32};

  struct PoolKey {
    std::uint32_t channels{};
    std::uint32_t sample_rate{};
    auto          operator==(PoolKey const&) const -> bool = default;
  };

  struct VoicePool {
    std::vector<std::unique_ptr<Channel>> idle;

    auto acquire(PoolKey key) -> std::unique_ptr<Channel> {
      for (auto i = idle.size(); i != 0;) {
        --i;
        if (idle[i]->channels == key.channels && idle[i]->rate == key.sample_rate) {
          auto ch = std::move(idle[i]);
          idle[i] = std::move(idle.back());
          idle.pop_back();
          return ch;
        }
      }
      return {};
    }

    auto recycle(std::unique_ptr<Channel> ch, std::size_t cap) -> std::uint64_t {
      std::uint64_t count{};
      if (idle.size() >= cap) {
        idle.erase(idle.begin());
        ++count;
      }
      idle.push_back(std::move(ch));
      return count;
    }

    auto clear() -> std::uint64_t {
      auto const count = static_cast<std::uint64_t>(idle.size());
      idle.clear();
      return count;
    }
  };

  struct VoiceRack {
    Mixer&                                impl;
    std::size_t                           idle_cap{};
    std::size_t                           draining_cap{};
    std::vector<Pair>                     voices;
    std::vector<std::unique_ptr<Channel>> draining;
    std::vector<std::unique_ptr<Channel>> stopping;
    VoicePool                             pool;
    std::uint64_t                         destroyed{};

    struct Limits {
      std::size_t idle{}, draining{};
    };

    VoiceRack(Mixer& owner, Limits limits) noexcept:
      impl(owner), idle_cap(limits.idle), draining_cap(limits.draining) {}

    ~VoiceRack() {
      destroyed += pool.clear() + static_cast<std::uint64_t>(draining.size());
      draining.clear();
      destroyed += stopping.size();
      stopping.clear();
      for (auto& pair: voices) {
        if (pair.active) ++destroyed;
        if (pair.standby) ++destroyed;
      }
      voices.clear();
      if (destroyed) {
        std::lock_guard guard{impl.mutex};
        impl.output.source_voices_destroyed += destroyed;
      }
    }

    auto push_draining(std::unique_ptr<Channel> ch) -> void {
      if (draining.size() >= draining_cap) {
        draining.erase(draining.begin());
        ++destroyed;
      }
      draining.push_back(std::move(ch));
    }

    auto retire(Endpoint& endpoint, std::unique_ptr<Channel> ch) -> HRESULT {
      if (!ch) return S_OK;
      // The previous pump already committed Stop for an idle standby.
      // It can serve a replacement generation in this pump without a third voice.
      if (!ch->started && !ch->busy()) {
        destroyed += pool.recycle(std::move(ch), idle_cap);
        return S_OK;
      }
      auto const flush_hr = ch->flush(endpoint);
      if (FAILED(flush_hr)) {
        ++destroyed;
        return flush_hr;
      }
      stopping.push_back(std::move(ch));
      return S_OK;
    }

    // Deferred Stop still owns PCM until CommitChanges. Never recycle or evict
    // a voice while the current operation set references it.
    auto committed() -> HRESULT {
      // FlushSourceBuffers is immediate. Before CommitChanges the playing
      // buffer would survive the flush and strand a stopped standby voice.
      for (auto& pair: voices)
        if (pair.standby && pair.standby->busy()) {
          auto const hr = IXAudio2SourceVoice_FlushSourceBuffers(pair.standby->voice);
          if (FAILED(hr)) return hr;
        }
      for (auto& ch: stopping) {
        auto const hr = IXAudio2SourceVoice_FlushSourceBuffers(ch->voice);
        if (FAILED(hr)) return hr;
        if (ch->busy()) push_draining(std::move(ch));
        else destroyed += pool.recycle(std::move(ch), idle_cap);
      }
      stopping.clear();
      return S_OK;
    }

    auto drain() -> void {
      for (std::size_t i = 0; i < draining.size();) {
        if (draining[i]->busy()) static_cast<void>(IXAudio2SourceVoice_FlushSourceBuffers(draining[i]->voice));
        if (!draining[i]->busy()) {
          destroyed  += pool.recycle(std::move(draining[i]), idle_cap);
          draining[i] = std::move(draining.back());
          draining.pop_back();
        } else {
          ++i;
        }
      }
    }

    auto take_destroyed() noexcept -> std::uint64_t { return std::exchange(destroyed, 0); }
  };

  // Declared after endpoint so source voices always tear down before mastering voice/device.
  VoiceRack rack{
    *this, {max_idle_voices, max_draining_voices}
  };

  // The worker exclusively owns the decoders while pumping without the control
  // lock. On failure or normal completion only the original generation can
  // reclaim them. Reused slots and released voices leave destruction to work.
  struct ReturnDecoders {
    Mixer&                 host;
    std::vector<Playback>& batch;

    ~ReturnDecoders() {
      if (batch.empty()) return;
      std::lock_guard guard{host.mutex};
      for (auto& job: batch) {
        if (auto* slot = host.find(job.handle)) {
          slot->decoder = std::move(job.decoder);
          slot->mixing  = false;
        }
      }
    }
  };

  std::vector<Playback>                 work;
  std::vector<float>                    gains;
  std::vector<std::unique_ptr<Decoder>> retired;
  auto                                  last = std::chrono::steady_clock::now();
  while (!stop.stop_requested()) {
    hr = endpoint.events.failure.load();
    if (FAILED(hr)) return hr;
    work.clear();
    retired.clear();
    std::array<double, 3> rates{};
    auto const            now = std::chrono::steady_clock::now();
    auto const            dt  = std::chrono::duration<double>(now - last).count();
    last                      = now;
    {
      std::unique_lock guard{mutex};
      if (suspended) {
        guard.unlock();
        IXAudio2_StopEngine(endpoint.device);
        guard.lock();
        wake.wait(guard, [&] { return !suspended || stop.stop_requested(); });
        if (stop.stop_requested()) return S_OK;
        guard.unlock();
        hr = IXAudio2_StartEngine(endpoint.device);
        if (FAILED(hr)) return hr;
        last = std::chrono::steady_clock::now();
        continue;
      }
      rates = divisions;
      retired.reserve(slots.size());
      for (std::uint32_t i = 0; i < slots.size(); ++i) {
        auto& slot = slots[i];
        if (!slot.decoder) continue;
        if (!slot.state.playing) {
          if (auto decoder = slot.tick(dt)) retired.push_back(std::move(decoder));
          continue;
        }
        slot.mixing = true;
        work.push_back({
          {i, slot.generation},
          slot.revision, std::move(slot.decoder), snapshot(slot, true)
        });
      }
    }
    {
      ReturnDecoders restore{*this, work};
      // Batch Woo's gain curve after releasing the control lock. XAudio2 owns PCM mixing.
      gains.resize(work.size());
      for (std::size_t i = 0; i < work.size(); ++i)
        gains[i] = static_cast<float>(direct_sound_rate(work[i].state.gain));
      plan.gain(gains);

      if (++endpoint.operation_set == 0) ++endpoint.operation_set;
      hr = endpoint.set_groups(rates);
      if (FAILED(hr)) return hr;
      // Compensate for the level already applied on the division bus. Rounding
      // the two levels separately would lose another hundredth for some pairs.
      for (std::size_t i = 0; i < work.size(); ++i) {
        auto&      state = work[i].state;
        auto const group = endpoint.previous[std::to_underlying(state.division)];
        state.gain       = group > 0.F ? gains[i] / group : 0.F;
      }
      rack.drain();
      std::size_t w = 0;
      for (std::uint32_t i = 0; i < rack.voices.size(); ++i) {
        auto& pair = rack.voices[i];
        if (!pair.active && !pair.standby) continue;
        while (w < work.size() && work[w].handle.index < i) ++w;
        bool const keep = w < work.size()
                       && work[w].handle.index == i
                       && pair.active
                       && work[w].handle == pair.active->handle
                       && work[w].state.stream.sample_rate == pair.active->rate
                       && work[w].state.stream.channels == pair.active->channels;
        if (keep) continue;
        hr = rack.retire(endpoint, std::move(pair.active));
        if (FAILED(hr)) return hr;
        hr = rack.retire(endpoint, std::move(pair.standby));
        if (FAILED(hr)) return hr;
      }
      if (rack.destroyed) {
        std::lock_guard guard{mutex};
        output.source_voices_destroyed += rack.take_destroyed();
      }
      if (!work.empty() && work.back().handle.index >= rack.voices.size())
        rack.voices.resize(static_cast<std::size_t>(work.back().handle.index) + 1);
      for (auto const& job: work) {
        if (stop.stop_requested()) break;
        auto& pair = rack.voices[job.handle.index];
        // Stop is asynchronous. Keep queued PCM alive and start the next revision on the other voice.
        if (pair.active && pair.active->revision != job.revision) {
          if (pair.active->revision) {
            hr = pair.active->flush(endpoint);
            if (FAILED(hr)) return hr;
          }
          pair.active.swap(pair.standby);
          if (pair.active && pair.active->busy()) {
            hr = IXAudio2SourceVoice_FlushSourceBuffers(pair.active->voice);
            if (FAILED(hr)) return hr;
            if (pair.active->busy()) rack.stopping.push_back(std::move(pair.active));
          }
        }
        if (!pair.active) {
          pair.active = rack.pool.acquire({job.state.stream.channels, job.state.stream.sample_rate});
          if (pair.active) {
            pair.active->handle = job.handle;
          } else {
            auto candidate = std::make_unique<Channel>();
            hr             = candidate->open(endpoint, job);
            if (FAILED(hr)) {
              if (is_device_loss(hr, endpoint)) return hr;
              auto const open_hr = hr;
              if (pair.standby) {
                auto const rhr = rack.retire(endpoint, std::move(pair.standby));
                if (FAILED(rhr)) return rhr;
              }
              std::unique_ptr<Decoder> released;
              std::lock_guard          guard{mutex};
              output.source_voices_destroyed += rack.take_destroyed();
              auto* slot                      = find(job.handle);
              if (slot && slot->revision == job.revision && slot->state.playing) {
                slot->state.playing = false;
                output.hresult      = open_hr;
                if (slot->state.auto_delete) released = slot->release();
              }
              continue;
            }
            pair.active = std::move(candidate);
            std::lock_guard guard{mutex};
            ++output.source_voices_created;
          }
        }
        auto& channel          = *pair.active;
        hr                     = channel.prepare(job);
        auto const    starting = !channel.started;
        auto const    previous = channel.played;
        std::uint64_t submitted{};
        if (SUCCEEDED(hr)) hr = channel.pump(endpoint, job, submitted);
        if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_INVALID_DATA)) return hr;
        auto const               result = std::exchange(hr, S_OK);
        std::unique_ptr<Decoder> released;
        std::lock_guard          guard{mutex};
        output.buffers_submitted       += submitted;
        output.source_voices_destroyed += rack.take_destroyed();
        if (starting && SUCCEEDED(result)) ++output.source_starts;
        auto* slot = find(job.handle);
        if (!slot || slot->revision != job.revision || !slot->state.playing) continue;
        if (FAILED(result)) {
          slot->state.playing = false;
          output.hresult      = result;
          if (slot->state.auto_delete) released = slot->release();
          continue;
        }
        // A suspension can race the unlocked decoder pump. Account for its final samples on resume.
        if (suspended) {
          channel.played = previous;
          continue;
        }
        auto const frames     = channel.played - previous;
        output.frames_played += frames;
        released = slot->tick(static_cast<double>(frames) / job.state.stream.sample_rate, channel.drained, true);
      }
      hr = endpoint.commit();
      if (FAILED(hr)) return hr;
      hr = rack.committed();
      if (FAILED(hr)) return hr;
    }
    wait(stop);
  }
  return S_OK;
}

auto Mixer::run(std::stop_token const& stop) -> void {
  auto next_retry = std::chrono::steady_clock::time_point{};
  auto last_retry = std::chrono::steady_clock::time_point{};
  while (!stop.stop_requested()) {
    auto const now    = std::chrono::steady_clock::now();
    bool       do_try = (next_retry == std::chrono::steady_clock::time_point{}) || now >= next_retry;
    if (!do_try) {
      bool hint{};
      {
        std::lock_guard guard{mutex};
        hint = std::exchange(retry_on_play, false);
      }
      if (hint && now - last_retry >= std::chrono::milliseconds(200)) do_try = true;
    }
    if (do_try) {
      {
        std::lock_guard guard{mutex};
        retry_on_play = false;
      }
      last_retry    = std::chrono::steady_clock::now();
      auto const hr = mix(stop);
      if (SUCCEEDED(hr) || stop.stop_requested()) return;
      {
        std::lock_guard guard{mutex};
        if (output.mode != audio_output_mode::silent_virtual_clock || output.hresult != hr) {
          io::diagnostic(
            std::format("XAudio2 unavailable HRESULT=0x{:08X}, using silent clock\n", static_cast<unsigned long>(hr))
          );
        }
        output.mode    = audio_output_mode::silent_virtual_clock;
        output.hresult = hr;
        output.ready   = true;
      }
      next_retry = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    }
    {
      std::unique_lock guard{mutex};
      wake.wait(guard, [&] { return !suspended || stop.stop_requested(); });
      if (stop.stop_requested()) return;
    }
    auto const before = std::chrono::steady_clock::now();
    wait(stop);
    auto const after = std::chrono::steady_clock::now();
    advance(std::chrono::duration<double>(after - before).count());
  }
}
}  // namespace engine::audio
