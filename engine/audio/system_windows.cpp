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

module dnc.engine.audio;
import std;
import dnc.engine.core.type;

namespace engine::audio {
auto woo_gain(double rate) -> double {
  if (rate <= 0) return 0;
  if (rate >= 1) return 1;
  auto const db = 33.2 * std::log10(rate);
  return std::pow(10.0, db / 20.0);
}

namespace {
// DirectSound takes integer hundredths of a dB, truncated after combining the
// player and division levels. Express this step in rate units so the scalar
// and SIMD paths can both apply their existing 33.2 dB curve.
[[nodiscard]] auto direct_sound_rate(double combined) noexcept -> double {
  auto const rate = static_cast<float>(combined);
  if (!(rate > 0.F)) return 0.;
  if (rate >= 1.F) return 1.;
  auto const hundredths = static_cast<int>(33.2F * std::log10(rate) * 100.F);
  if (hundredths <= -10000) return 0.;
  return std::pow(10., static_cast<double>(hundredths) / 3320.);
}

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
[[nodiscard]] auto pcm_frame(StreamInfo const& stream, double time) noexcept -> std::uint64_t {
  if (!(time > 0.0) || stream.sample_rate == 0) return 0;
  auto const max_frame = static_cast<double>(
    std::ranges::min(stream.frames, static_cast<std::uint64_t>(std::numeric_limits<long long>::max()))
  );
  auto const scaled = time * static_cast<double>(stream.sample_rate);
  if (!(scaled < max_frame)) return stream.frames;
  return std::ranges::min(stream.frames, static_cast<std::uint64_t>(std::llround(scaled)));
}

[[nodiscard]] auto pcm_loop(StreamInfo const& stream, double loop_start, double loop_end) noexcept -> Loop {
  return {pcm_frame(stream, loop_start), pcm_frame(stream, loop_end)};
}

[[nodiscard]] auto pcm_loop(VoiceSnapshot const& state) noexcept -> Loop {
  if (!state.play.loop_enable) return {};
  return pcm_loop(state.stream, state.play.loop_start, state.play.loop_end);
}

[[nodiscard]] auto is_device_loss(HRESULT hr, Endpoint const& endpoint) noexcept -> bool {
  return hr == XAUDIO2_E_DEVICE_INVALIDATED
      || hr == static_cast<HRESULT>(0x88890004U)
      || FAILED(endpoint.events.failure.load());
}
}  // namespace

// Decoder lookahead is independent of the audible cursor. Keep the analysis grid
// fixed even when the best waveform match lies to either side of its nominal hop.
class PcmStream {
  std::vector<float> input_, tail_, ready_;
  std::size_t        channels_{}, hop_{}, radius_{};
  std::uint64_t      base_{}, synthesized_{}, length_{};
  double             cursor_{}, tempo_{1};
  Loop               loop_{};

  auto append(Decoder& decoder) -> status {
    auto const center = static_cast<std::uint64_t>(std::llround(static_cast<double>(synthesized_) * tempo_));
    auto const first =
      std::ranges::min(center > radius_ ? center - radius_ : 0, length_ > 2 * hop_ ? length_ - 2 * hop_ : 0);
    auto const end  = std::ranges::min(length_, center + radius_ + 2 * hop_);
    auto const drop = std::ranges::min(first - base_, input_.size() / channels_);
    input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>(drop * channels_));
    base_         += drop;
    auto const old = input_.size();
    input_.resize(static_cast<std::size_t>(end - base_) * channels_);
    if (input_.size() > old) {
      auto samples = std::span(input_).subspan(old);
      auto count   = decoder.read(samples, loop_);
      if (!count) return std::unexpected(count.error());
      if (*count != samples.size() / channels_) return std::unexpected(error::read_failed);
    }
    auto const available = input_.size() / channels_;
    if (!available) return std::unexpected(error::read_failed);
    auto const  limit = available > 2 * hop_ ? available - 2 * hop_ : 0;
    std::size_t best  = std::ranges::min(static_cast<std::size_t>(center - base_), limit);
    if (!tail_.empty()) {
      // Shared channel alignment preserves the stereo image. Coarse search then
      // refine in single samples, bounding the cost even on high-rate sources.
      double score    = -std::numeric_limits<double>::infinity();
      auto   consider = [&](std::size_t pos) {
        double     dot{}, power{};
        auto const stride = std::ranges::max(std::size_t{1}, hop_ / 64) * channels_;
        for (std::size_t i = 0; i < tail_.size(); i += stride) {
          for (std::size_t c = 0; c < channels_; ++c) {
            auto const x = input_[pos * channels_ + i + c];
            dot         += x * tail_[i + c];
            power       += x * x;
          }
        }
        auto const similarity = dot / std::sqrt(power + 1e-16);
        if (similarity > score) {
          best  = pos;
          score = similarity;
        }
      };
      consider(best);
      auto const step = std::ranges::max(std::size_t{1}, radius_ / 32);
      for (std::size_t i = 0; i <= limit; i += step) consider(i);
      auto const hi = std::ranges::min(limit, best + step);
      for (auto i = best > step ? best - step : 0; i <= hi; ++i) consider(i);
    }
    auto const offset = ready_.size();
    ready_.resize(offset + hop_ * channels_);
    for (std::size_t i = 0; i < hop_ * channels_; ++i) {
      auto const sample  = input_[best * channels_ + i];
      ready_[offset + i] = tail_.empty()
                           ? sample
                           : std::lerp(tail_[i], sample, static_cast<float>(i / channels_) / static_cast<float>(hop_));
    }
    tail_.resize(hop_ * channels_);
    for (std::size_t i = 0; i < tail_.size(); ++i) {
      auto const index = (best + hop_) * channels_ + i;
      tail_[i]         = index < input_.size() ? input_[index] : 0.f;
    }
    synthesized_ += hop_;
    return {};
  }

 public:
  auto reset(VoiceSnapshot const& s, std::uint64_t start) -> void {
    input_.clear();
    tail_.clear();
    ready_.clear();
    base_ = synthesized_ = 0;
    cursor_              = 0;
    channels_            = s.stream.channels;
    loop_                = pcm_loop(s);
    tempo_               = s.tempo;
    length_              = loop_.end ? std::numeric_limits<std::uint64_t>::max() : s.stream.frames - start;
    hop_                 = std::ranges::max(
      std::size_t{1},
      static_cast<std::size_t>(std::ranges::min(static_cast<std::uint64_t>(s.stream.sample_rate / 100), length_ / 4))
    );
    radius_ = hop_ / 2;
  }

  [[nodiscard]] auto done() const noexcept -> bool {
    return !loop_.end && cursor_ * tempo_ >= static_cast<double>(length_) - 1e-7;
  }

  auto read(Decoder& decoder, std::span<float> dest, double step = 1.) -> result<std::size_t> {
    if (tempo_ == 1. && step == 1. && ready_.empty()) {
      auto count = decoder.read(dest, loop_);
      if (count) {
        synthesized_ += *count;
        cursor_      += static_cast<double>(*count);
      }
      return count;
    }
    std::size_t n{};
    while (n < dest.size() / channels_ && !done()) {
      auto const frame = static_cast<std::uint64_t>(cursor_);
      while (synthesized_ <= frame + 1 && static_cast<double>(synthesized_) * tempo_ < static_cast<double>(length_)) {
        auto const buffered = ready_.size() / channels_;
        auto const drop     = std::ranges::min(frame - (synthesized_ - buffered), buffered);
        ready_.erase(ready_.begin(), ready_.begin() + static_cast<std::ptrdiff_t>(drop * channels_));
        if (tempo_ == 1.) {
          auto old = ready_.size();
          ready_.resize(old + hop_ * channels_);
          auto count = decoder.read(std::span(ready_).subspan(old), loop_);
          if (!count) return std::unexpected(count.error());
          if (!*count) return std::unexpected(error::read_failed);
          ready_.resize(old + *count * channels_);
          synthesized_ += *count;
        } else if (auto ok = append(decoder); !ok) return std::unexpected(ok.error());
      }
      auto const i        = ready_.size() - static_cast<std::size_t>(synthesized_ - frame) * channels_;
      auto const next     = i + channels_ < ready_.size() ? i + channels_ : i;
      auto const fraction = static_cast<float>(cursor_ - static_cast<double>(frame));
      for (std::size_t c = 0; c < channels_; ++c)
        dest[n * channels_ + c] = std::lerp(ready_[i + c], ready_[next + c], fraction);
      cursor_ += step;
      ++n;
    }
    return n;
  }
};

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

  struct Decode {
    VoiceHandle              handle;
    std::unique_ptr<Decoder> decoder;
  };

  struct Slot {
    std::shared_ptr<Decode>  decoding;
    StaticPcm                resident;
    std::uint32_t            generation{1};
    std::unique_ptr<Decoder> decoder;
    bool                     paused{}, mixing{};

    [[nodiscard]] auto occupied() const noexcept -> bool { return mixing || decoding || decoder != nullptr; }

    std::uint64_t              revision{};
    VoiceSnapshot              state;
    Clock                      playback, fade;
    std::unique_ptr<PcmStream> pcm;
    double                     initial_volume{};

    auto reset_fade() -> void {
      initial_volume = state.volume;
      fade           = {};
    }

    auto release() -> std::unique_ptr<Decoder> {
      ++generation;
      decoding.reset();
      resident.reset();
      mixing = false;
      pcm.reset();
      return std::move(decoder);
    }

    auto tick(double dt_sec, bool drained = false, bool hardware = false) -> std::unique_ptr<Decoder> {
      if (state.fade_rate != 0) {
        fade.tick(hardware ? dt_sec / state.frequency_ratio : dt_sec);
        state.volume = std::ranges::clamp(initial_volume + state.fade_rate * fade.seconds, 0.0, 100.0);
        if (state.fade_delete && state.volume == 0) { return release(); }
      }
      if (!state.playing) return {};
      playback.tick(dt_sec * state.tempo * (hardware ? 1. : state.frequency_ratio));
      auto&       position = playback.seconds;
      auto const& p        = state.play;
      if (p.loop_enable && position >= p.loop_end) {
        position = p.loop_start + std::fmod(position - p.loop_end, p.loop_end - p.loop_start);
        if (!(position < p.loop_end)) position = p.loop_start;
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

  std::mutex                        mutex;
  std::condition_variable           wake;
  bool                              pending{}, suspended{};
  bool                              retry_on_play{};
  OutputStatus                      output{};
  std::uint64_t                     revision{};
  simd::Plan const                  plan;
  bool const                        muted;
  bool const                        offline, realtime;
  std::uint32_t const               requested_rate;
  double const                      tempo;
  std::once_flag                    stopped;
  std::condition_variable           changed;
  std::deque<std::weak_ptr<Decode>> queue;
  bool                              closing{};
  std::array<std::jthread, 2>       decoders;
  std::jthread                      worker;  // Joined before slots or mutex are destroyed.

  Impl(audio_output_mode mode, simd::Plan selected, bool mute, std::uint32_t rate, double speed):
    plan(selected),
    muted(mute),
    offline(mode == audio_output_mode::offline_pcm),
    realtime(mode == audio_output_mode::auto_xaudio2),
    requested_rate(rate >= XAUDIO2_MIN_SAMPLE_RATE && rate <= XAUDIO2_MAX_SAMPLE_RATE ? rate : 0),
    tempo(std::isfinite(speed) ? std::ranges::clamp(speed, .25, 5.) : 1.) {
    output.sample_rate = requested_rate;
    if (offline) output.mode = mode;
    if (realtime) {
      output.ready = false;
      for (auto& thread: decoders) thread = std::jthread{[this] { decode(); }};
      worker = std::jthread([this](std::stop_token const& stop) { run(stop); });
    }
  }

  ~Impl() { quiesce(); }

  auto quiesce() -> void {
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

  auto decode() -> void {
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

  auto await_voice(VoiceHandle handle, std::unique_lock<std::mutex>& lock) -> Slot* {
    changed.wait(lock, [&] {
      auto const* slot = find(handle);
      return !slot || !slot->decoding;
    });
    return find(handle);
  }

  auto signal() -> void {
    pending = true;
    wake.notify_one();
  }

  auto wait(std::stop_token const& stop) -> void {
    std::unique_lock lock{mutex};
    wake.wait_for(lock, std::chrono::milliseconds(4), [&] { return pending || stop.stop_requested(); });
    pending = false;
  }

  auto snapshot(Slot const& slot, bool raw_rate = false) const -> VoiceSnapshot {
    auto state            = slot.state;
    state.position        = slot.playback.seconds;
    state.division_volume = divisions[std::to_underlying(state.division)];
    auto const rate       = state.volume / 100.0 * state.division_volume / 100.0;
    state.gain            = raw_rate ? rate : woo_gain(direct_sound_rate(rate));
    return state;
  }

  auto mix(std::stop_token const& stop) -> HRESULT {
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
      AudioSystem::Impl&                    impl;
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

      VoiceRack(AudioSystem::Impl& owner, Limits limits) noexcept:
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
      Impl&                  host;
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

  auto run(std::stop_token const& stop) -> void {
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

  auto advance(double dt) -> void {
    std::vector<std::unique_ptr<Decoder>> released;
    std::lock_guard                       guard{mutex};
    if (suspended) return;
    for (auto& slot: slots)
      if (slot.decoder) {
        slot.pcm.reset();
        if (auto decoder = slot.tick(dt)) released.push_back(std::move(decoder));
      }
  }

  auto find(VoiceHandle handle) -> Slot* {
    if (handle.index >= slots.size()) return nullptr;
    auto& slot = slots[handle.index];
    return slot.occupied() && slot.generation == handle.generation ? &slot : nullptr;
  }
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
  if (impl_->realtime && !hit) source.retain_view();
  auto decoder = hit ? Decoder::from_static(*cache) : Decoder::open(std::move(source), impl_->offline);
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
  if (!hit && impl_->realtime && slot.state.stream.uses_static_buffer(bytes)) {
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
  slot->state.frequency_ratio = std::ranges::clamp(
    static_cast<float>(ratio), static_cast<float>(XAUDIO2_MIN_FREQ_RATIO), static_cast<float>(XAUDIO2_MAX_FREQ_RATIO)
  );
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
  if (!std::isfinite(dt_sec) || dt_sec < 0 || impl_->realtime) return std::unexpected(error::invalid_argument);
  impl_->advance(dt_sec);
  return {};
}
}  // namespace engine::audio
