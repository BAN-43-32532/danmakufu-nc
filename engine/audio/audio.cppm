export module dnc.engine.audio;
import std;
export import dnc.engine.audio.limiter;
export import dnc.engine.core.type;
export import dnc.engine.simd;

export namespace engine::audio {
enum class codec : std::uint8_t { wav, ogg, mp3, flac, opus };

inline constexpr std::uint32_t max_decoder_sample_rate = 384000;
inline constexpr std::uint32_t max_decoder_channels    = 64;
inline constexpr std::uint64_t max_static_buffer_bytes = 16ULL << 20u;

struct StreamInfo {
  audio::codec  codec{};
  std::uint32_t sample_rate{};
  std::uint32_t channels{};
  std::uint64_t frames{};
  std::uint32_t bits_per_sample{16}, block_align{};
  std::uint32_t wave_bytes{};
  bool          wave_extensible{};

  // ph3sx selects RIFF or Ogg by the container, before interpreting a WAV codec.
  [[nodiscard]] constexpr auto supported_by_sx() const noexcept -> bool {
    return !wave_extensible
        && (wave_bytes != 0 || codec == audio::codec::ogg || codec == audio::codec::flac || codec == audio::codec::opus);
  }

  [[nodiscard]] constexpr auto retrigger(std::uint64_t bytes, bool sx) const noexcept -> bool {
    if (sx && wave_bytes) return wave_bytes < (1u << 20u);
    return uses_static_buffer(bytes);
  }

  [[nodiscard]] constexpr auto decoded_bytes_within(std::uint64_t limit) const noexcept -> bool {
    if (sample_rate == 0 || sample_rate > max_decoder_sample_rate) return false;
    if (channels == 0 || channels > max_decoder_channels) return false;
    auto const frame_bytes = static_cast<std::uint64_t>(channels) * sizeof(float);
    return frames <= limit / frame_bytes;
  }

  [[nodiscard]] constexpr auto uses_static_buffer(std::uint64_t file_bytes) const noexcept -> bool {
    if (!decoded_bytes_within(max_static_buffer_bytes)) return false;
    if (codec == audio::codec::wav) return file_bytes < (1u << 20u);
    return frames <= 2ULL * sample_rate;
  }

  auto duration() const -> double { return sample_rate ? static_cast<double>(frames) / sample_rate : 0.0; }
};

struct Loop {
  std::uint64_t begin{};
  std::uint64_t end{};  // Exclusive. Zero disables looping.
};

// Only Decoder creates resident samples. Eviction releases the catalog reference,
// and the last active decoder releases the immutable sample storage.
class DecodedStaticPcm {
  friend class Decoder;
  StreamInfo         info_;
  std::vector<float> samples_;

 public:
  [[nodiscard]] auto bytes() const noexcept -> std::size_t { return samples_.capacity() * sizeof(float); }
};

using StaticPcm = std::shared_ptr<DecodedStaticPcm const>;

class Decoder {
  friend class AudioSystem;
  [[nodiscard]] static auto from_static(StaticPcm const& pcm) -> result<Decoder>;

 public:
  [[nodiscard]] auto resident() const -> StaticPcm;
  [[nodiscard]] auto make_resident() -> status;
  static auto        open(ByteSource source, bool cache_static = true) -> result<Decoder>;
  Decoder(Decoder&&) noexcept;
  auto operator=(Decoder&&) noexcept -> Decoder&;
  ~Decoder();
  auto info() const -> StreamInfo;
  auto tell() const -> std::uint64_t;
  auto seek(std::uint64_t frame) -> status;
  // Fill the interleaved buffer and return the number of complete PCM frames.
  auto read(std::span<float> samples, Loop loop = {}) -> result<std::size_t>;

 private:
  struct Impl;
  explicit Decoder(ByteSource source);
  std::unique_ptr<Impl> impl_;
};

enum class audio_output_mode : std::uint8_t { silent_virtual_clock, auto_xaudio2, offline_pcm };

struct OutputStatus {
  std::uint32_t        sample_rate{};
  audio_output_mode    mode{audio_output_mode::silent_virtual_clock};
  bool                 ready{true};
  std::int32_t         hresult{};
  std::uint64_t        buffers_submitted{};
  std::uint64_t        frames_played{};
  std::uint64_t        voices_created{}, static_decodes{};
  std::uint64_t        voices_played{};
  std::uint64_t        submix_voices_created{}, submix_voices_destroyed{}, commits{}, reroutes{};
  std::array<float, 3> division_gains{1, 1, 1};
  bool                 limiter_active{};
  std::uint64_t        source_voices_created{}, source_voices_destroyed{}, source_starts{};
};
enum class division : std::uint8_t { bgm, se, voice };

struct PlayParams {
  std::optional<double> start_time{};
  bool                  loop_enable{};
  double                loop_start{};
  double                loop_end{};  // Zero selects the end of the stream.
  bool                  resume_from_pause{};
  bool                  retrigger_if_playing{};
};

struct VoiceActivity {
  std::uint32_t generation{};
  bool          playing{}, auto_delete{};
};

struct VoiceSnapshot {
  StreamInfo      stream{};
  PlayParams      play{};
  double          position{};  // Seconds
  double          volume{100};
  double          pan{};
  float           left{1}, right{1};
  audio::division division{division::se};
  double          division_volume{100};
  double          gain{1};
  double          fade_rate{};  // Percentage points per second
  bool            playing{};
  bool            fade_delete{};
  bool            auto_delete{};
  float           frequency_ratio{1};
  double          tempo{1};
};

auto woo_gain(double rate) -> double;

class AudioSystem {
 public:
  explicit AudioSystem(
    audio_output_mode mode               = audio_output_mode::silent_virtual_clock,
    simd::Plan        plan               = {},
    bool              mute               = false,
    std::uint32_t     output_sample_rate = 0,
    double            tempo              = 1
  );
  AudioSystem(AudioSystem&&) noexcept;
  auto operator=(AudioSystem&&) noexcept -> AudioSystem&;
  ~AudioSystem();
  auto quiesce() -> void;

  auto               output_status() const -> OutputStatus;
  auto               output_mode() const -> audio_output_mode;
  [[nodiscard]] auto resident(VoiceHandle handle) const -> StaticPcm;
  auto create_voice(ByteSource source, StaticPcm* cache = nullptr, bool classic = true) -> result<VoiceHandle>;
  [[nodiscard]] auto reset_idle_voice(VoiceHandle handle) -> bool;
  auto               destroy_voice(VoiceHandle handle) -> status;
  auto               play(VoiceHandle handle, PlayParams params = {}) -> status;
  auto               stop(VoiceHandle handle) -> status;
  auto               seek(VoiceHandle handle, double seconds) -> status;
  auto               read_activity(std::vector<VoiceActivity>& activity) const -> void;
  auto               is_playing(VoiceHandle handle) const -> bool;
  auto               clear() -> void;
  auto               set_volume(VoiceHandle handle, double percent) -> status;
  auto               volume(VoiceHandle handle) const -> result<double>;
  auto               set_frequency_ratio(VoiceHandle handle, float ratio) -> status;
  auto               set_pan(VoiceHandle handle, double pan) -> status;
  auto               set_division(VoiceHandle handle, division division) -> status;
  auto               set_division_volume(division division, double percent) -> status;
  auto               set_fade(VoiceHandle handle, double rate) -> status;
  auto               set_fade_delete(VoiceHandle handle, double rate) -> status;
  auto               set_auto_delete(VoiceHandle handle, bool enabled = true) -> status;
  auto               fade_rate(VoiceHandle handle) const -> result<double>;
  auto               sample_rate(VoiceHandle handle) const -> result<std::uint32_t>;
  auto               voice_snapshot(VoiceHandle handle, bool compute_gain = true) const -> result<VoiceSnapshot>;
  auto               set_suspended(bool suspended) -> void;
  [[nodiscard]] auto suspended() const noexcept -> bool;
  auto               advance(double dt_sec) -> status;
  // Single-voice, interleaved float PCM before gain and pan, at the requested rate (automatic uses the source rate).
  [[nodiscard]] auto render_offline(VoiceHandle handle, std::span<float> samples) -> result<std::size_t>;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace engine::audio
