module;
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

export module dnh.engine.audio;
export import dnh.engine.core.types;

export namespace engine::audio {
enum class Codec : std::uint8_t { wav, ogg, mp3 };

struct StreamInfo {
  Codec         codec{};
  std::uint32_t sample_rate{};
  std::uint32_t channels{};
  std::uint64_t frames{};

  auto duration() const -> double { return static_cast<double>(frames) / sample_rate; }
};

struct Loop {
  std::uint64_t begin{};
  std::uint64_t end{};  // Exclusive. Zero disables looping.
};

class Decoder {
 public:
  static auto open(ByteSource source) -> Result<Decoder>;
  Decoder(Decoder&&) noexcept;
  auto operator=(Decoder&&) noexcept -> Decoder&;
  ~Decoder();
  auto info() const -> StreamInfo;
  auto tell() const -> std::uint64_t;
  auto seek(std::uint64_t frame) -> Status;
  // Fill the interleaved buffer and return the number of complete PCM frames.
  auto read(std::span<float> samples, Loop loop = {}) -> Result<std::size_t>;

 private:
  struct Impl;
  explicit Decoder(ByteSource source);
  std::unique_ptr<Impl> impl_;
};

enum class AudioOutputMode : std::uint8_t { silent_virtual_clock, auto_xaudio2 };

struct OutputStatus {
  AudioOutputMode mode{AudioOutputMode::silent_virtual_clock};
  bool            ready{true};
  std::int32_t    hresult{};
  std::uint64_t   buffers_submitted{};
  std::uint64_t   frames_played{};
  std::uint64_t   voices_created{};
  std::uint64_t   voices_played{};
};
enum class Division : std::uint8_t { bgm, se, voice };

struct PlayParams {
  double start_time{};
  bool   loop_enable{};
  double loop_start{};
  double loop_end{};  // Zero selects the end of the stream.
  bool   restart{};   // Force replay even if already playing.
};

struct VoiceSnapshot {
  StreamInfo stream{};
  PlayParams play{};
  double     position{};  // Seconds
  double     volume{100};
  double     pan{};
  Division   division{Division::se};
  double     division_volume{100};
  double     gain{1};
  double     fade_rate{};  // Percentage points per second
  bool       playing{};
  bool       fade_delete{};
  bool       auto_delete{};
};

auto woo_gain(double rate) -> double;

class AudioSystem {
 public:
  explicit AudioSystem(AudioOutputMode mode = AudioOutputMode::silent_virtual_clock);
  AudioSystem(AudioSystem&&) noexcept;
  auto operator=(AudioSystem&&) noexcept -> AudioSystem&;
  ~AudioSystem();

  auto output_status() const -> OutputStatus;
  auto output_mode() const -> AudioOutputMode;
  auto create_voice(ByteSource source) -> Result<VoiceHandle>;
  auto destroy_voice(VoiceHandle handle) -> Status;
  auto play(VoiceHandle handle, PlayParams params = {}) -> Status;
  auto stop(VoiceHandle handle) -> Status;
  auto seek(VoiceHandle handle, double seconds) -> Status;
  auto is_playing(VoiceHandle handle) const -> bool;
  auto clear() -> void;
  auto set_volume(VoiceHandle handle, double percent) -> Status;
  auto volume(VoiceHandle handle) const -> Result<double>;
  auto set_pan(VoiceHandle handle, double pan) -> Status;
  auto set_division(VoiceHandle handle, Division division) -> Status;
  auto set_division_volume(Division division, double percent) -> Status;
  auto set_fade(VoiceHandle handle, double rate) -> Status;
  auto set_fade_delete(VoiceHandle handle, double rate) -> Status;
  auto set_auto_delete(VoiceHandle handle, bool enabled = true) -> Status;
  auto fade_rate(VoiceHandle handle) const -> Result<double>;
  auto sample_rate(VoiceHandle handle) const -> Result<std::uint32_t>;
  auto voice_snapshot(VoiceHandle handle) const -> Result<VoiceSnapshot>;
  auto advance(double dt_sec) -> Status;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace engine::audio
