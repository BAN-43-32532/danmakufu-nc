export module dnc.engine.audio.sound;
import std;
import dnc.engine.audio;
import dnc.engine.core.callback;

export namespace engine::runtime {
struct SoundEvents {
  Callback<void(bool)>                    order;
  Callback<void(std::string const&, int)> failure;

  struct Trace {
    std::uint64_t frame{}, started{};
    bool          active{}, local{}, stop{};
  };

  Callback<void(std::string const&, Trace)> trace;
  bool                                      lifetime{};
};

struct SoundInfoError {
  int         line{};
  std::string message;
};

struct SoundInfo {
  std::string name, title;
  double      time_loop_start{}, time_loop_end{};
};

struct SoundBus {
  audio::AudioSystem&                           system;
  SoundEvents                                   events;
  std::atomic_uint64_t                          frame{1};
  std::mutex                                    gate;
  std::map<std::string, SoundInfo, std::less<>> info;

  // A script handle can outlive its catalog. Keep the device slots owned until the last bus operation exits.
  std::map<std::uint32_t, VoiceHandle> live;
  SoundBus(SoundBus const&)                    = delete;
  SoundBus(SoundBus&&)                         = delete;
  auto operator=(SoundBus const&) -> SoundBus& = delete;
  auto operator=(SoundBus&&) -> SoundBus&      = delete;
  ~SoundBus();

  explicit SoundBus(audio::AudioSystem& device, SoundEvents hooks): system(device), events(std::move(hooks)) {}
};

class SoundPlayerState {
  friend class SoundCatalog;
  std::weak_ptr<SoundBus>           bus_;
  VoiceHandle                       handle_{};
  std::string                       path_;
  std::shared_ptr<ByteSource const> source_;
  bool                              isolated_{};
  std::atomic_bool                  deleted_{}, reported_{};

 public:
  class PlayStyle {
   public:
    PlayStyle() = default;

    auto set_loop_enable(bool b_loop) -> void { b_loop_ = b_loop; }

    auto is_loop_enable() const -> bool { return b_loop_; }

    auto set_loop_start_time(double time) -> void { time_loop_start_ = time; }

    auto get_loop_start_time() const -> double { return time_loop_start_; }

    auto set_loop_end_time(double time) -> void { time_loop_end_ = time; }

    auto get_loop_end_time() const -> double { return time_loop_end_; }

    auto set_start_time(double time) -> void { time_start_ = time; }

    auto get_start_time() const -> std::optional<double> { return time_start_; }

    auto clear_start_time() -> void { time_start_.reset(); }

    auto is_restart() const -> bool { return b_restart_; }

    auto set_restart(bool b) -> void { b_restart_ = b; }

   private:
    bool                  b_loop_{};
    double                time_loop_start_{};
    double                time_loop_end_{};
    std::optional<double> time_start_;
    bool                  b_restart_{};
  };

  SoundPlayerState(
    std::shared_ptr<SoundBus> const&  owner,
    VoiceHandle                       handle,
    std::string                       path,
    std::shared_ptr<ByteSource const> source,
    bool                              isolated
  ):
    bus_(owner), handle_(handle), path_(std::move(path)), source_(std::move(source)), isolated_{isolated} {}

  [[nodiscard]] auto reservation_key() const noexcept -> std::string const& { return path_; }

  SoundPlayerState(SoundPlayerState const&)                    = delete;
  SoundPlayerState(SoundPlayerState&&)                         = delete;
  auto operator=(SoundPlayerState const&) -> SoundPlayerState& = delete;
  auto operator=(SoundPlayerState&&) -> SoundPlayerState&      = delete;
  ~SoundPlayerState();

  [[nodiscard]] auto get_path() const noexcept -> std::string const& { return path_; }

  [[nodiscard]] auto snapshot() const -> std::optional<audio::VoiceSnapshot>;
  [[nodiscard]] auto sample_rate() const -> std::uint32_t;
  auto               start_voice_playback(PlayStyle const&) -> bool;

  auto start_voice_playback() -> bool { return start_voice_playback(PlayStyle{}); }

  auto stop_voice_playback() -> bool;
  auto is_voice_playing() const -> bool;
  auto seek_position(double time) -> bool;
  auto set_volume_rate(double rate) -> bool;
  auto set_pan_rate(double rate) -> bool;
  auto set_sound_division(int index) -> bool;
  auto set_frequency_ratio(float ratio) -> bool;
  auto set_fade_state(double rate) -> bool;
  auto start_fade_delete(double rate) -> bool;
  auto set_automatic_deletion(bool enabled = true) -> bool;
  auto get_volume_rate() const -> double;
  auto get_fade_volume_rate() const -> double;

  auto mark_for_deletion() -> bool {
    // Retire from catalog reuse once. Other bindings can still play this voice.
    if (deleted_.exchange(true)) return true;
    return stop_voice_playback();
  }
};

using Player = std::shared_ptr<SoundPlayerState>;

// A script or decoder owns these immutable bytes. The index never extends their lifetime.
using SoundSource = std::shared_ptr<ByteSource const>;

struct StaticCacheStats {
  std::size_t   entries{}, bytes{};
  std::uint64_t hits{}, reuses{};
};

class SoundCatalog {
  struct Cached {
    audio::StaticPcm                  pcm;
    std::shared_ptr<ByteSource const> source;
    std::uint64_t                     touched{};
  };

  std::map<std::string, Cached, std::less<>>                          cache_;
  std::map<std::string, std::weak_ptr<ByteSource const>, std::less<>> sources_;
  StaticCacheStats                                                    stats_;
  std::uint64_t                                                       clock_{};
  auto remember(std::string const& path, Cached entry) -> void;

  std::shared_ptr<SoundBus>                               bus_;
  std::map<std::string, std::vector<Player>, std::less<>> players_;
  std::vector<audio::VoiceActivity>                       activity_;

 public:
  explicit SoundCatalog(audio::AudioSystem& device, SoundEvents events = {}):
    bus_(std::make_unique<SoundBus>(device, std::move(events))) {}

  auto               prime(std::string const& path, ByteSource source) -> void;
  [[nodiscard]] auto pin(std::string const& path, engine::FunctionRef<result<ByteSource>()> open)
    -> result<SoundSource>;
  [[nodiscard]] auto first_player(std::string_view path) const -> Player;
  [[nodiscard]] auto cache_stats() const -> StaticCacheStats;
  [[nodiscard]] auto
  acquire(std::string_view path, bool unique, engine::FunctionRef<result<ByteSource>()> open, bool isolated = false)
    -> result<Player>;
  [[nodiscard]] auto update(bool advance, double dt_sec = 1.0 / 60.0) -> status;
  [[nodiscard]] auto clear() -> bool;
  [[nodiscard]] auto fade_all() -> bool;
  [[nodiscard]] auto volume(audio::division group, double rate) -> status;
  [[nodiscard]] auto load_info(std::vector<char>& text, engine::FunctionRef<void(SoundInfo const&)> notify)
    -> std::expected<void, SoundInfoError>;
};
}  // namespace engine::runtime
