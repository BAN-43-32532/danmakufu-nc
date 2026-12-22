export module dnc.engine.audio.sound;
import std;
import dnc.engine.audio;
import dnc.engine.core.callback;

export namespace engine::runtime {
struct SoundEvents {
  std::optional<Callback<void(bool)>>                     order;
  std::optional<Callback<void(std::wstring const&, int)>> failure;

  struct Trace {
    std::uint64_t frame{}, started{};
    bool          active{}, local{}, stop{};
  };

  std::optional<Callback<void(std::wstring const&, Trace)>> trace;
  bool                                                      lifetime{};
};

struct SoundInfo {
  std::wstring name_, title_;
  double       timeLoopStart_{}, timeLoopEnd_{};
};

struct SoundBus {
  audio::AudioSystem&               system;
  SoundEvents                       events;
  std::atomic_uint64_t              frame{1};
  std::mutex                        gate;
  std::map<std::wstring, SoundInfo> info;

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
  std::weak_ptr<SoundBus> bus_;
  VoiceHandle             handle_{};
  std::wstring            path_;
  std::uint64_t           bytes_{};
  std::atomic_bool        deleted_{}, reported_{};

 public:
  class PlayStyle {
   public:
    PlayStyle() = default;

    void SetLoopEnable(bool bLoop) { bLoop_ = bLoop; }

    bool IsLoopEnable() const { return bLoop_; }

    void SetLoopStartTime(double time) { timeLoopStart_ = time; }

    double GetLoopStartTime() const { return timeLoopStart_; }

    void SetLoopEndTime(double time) { timeLoopEnd_ = time; }

    double GetLoopEndTime() const { return timeLoopEnd_; }

    void SetStartTime(double time) { timeStart_ = time; }

    double GetStartTime() const { return timeStart_; }

    bool IsRestart() const { return bRestart_; }

    void SetRestart(bool b) { bRestart_ = b; }

   private:
    bool   bLoop_{};
    double timeLoopStart_{};
    double timeLoopEnd_{};
    double timeStart_{};
    bool   bRestart_{};
  };

  SoundPlayerState(std::shared_ptr<SoundBus> const& owner, VoiceHandle handle, std::wstring path, std::uint64_t bytes):
    bus_(owner), handle_(handle), path_(std::move(path)), bytes_(bytes) {}

  SoundPlayerState(SoundPlayerState const&)                    = delete;
  SoundPlayerState(SoundPlayerState&&)                         = delete;
  auto operator=(SoundPlayerState const&) -> SoundPlayerState& = delete;
  auto operator=(SoundPlayerState&&) -> SoundPlayerState&      = delete;
  ~SoundPlayerState();

  [[nodiscard]] auto GetPath() const noexcept -> std::wstring const& { return path_; }

  [[nodiscard]] auto sample_rate() const -> std::uint32_t;
  bool               Play(PlayStyle const&);

  bool Play() { return Play(PlayStyle{}); }

  bool   Stop();
  bool   IsPlaying() const;
  bool   Seek(double time);
  bool   SetVolumeRate(double rate);
  bool   SetPanRate(double rate);
  bool   SetSoundDivision(int index);
  bool   SetFade(double rate);
  bool   SetFadeDelete(double rate);
  bool   SetAutoDelete(bool enabled = true);
  double GetVolumeRate() const;
  double GetFadeVolumeRate() const;

  bool Delete() {
    deleted_.store(true);
    return Stop();
  }
};

using Player = std::shared_ptr<SoundPlayerState>;

class SoundCatalog {
  std::shared_ptr<SoundBus>                   bus_;
  std::map<std::wstring, std::vector<Player>> players_;
  std::vector<audio::VoiceActivity>           activity_;

 public:
  explicit SoundCatalog(audio::AudioSystem& device, SoundEvents events = {}):
    bus_(std::make_unique<SoundBus>(device, std::move(events))) {}

  [[nodiscard]] auto acquire(std::wstring const& path, bool unique, std::function_ref<result<ByteSource>()> open)
    -> result<Player>;
  [[nodiscard]] auto update(bool advance) -> status;
  [[nodiscard]] auto clear() -> bool;
  [[nodiscard]] auto fade_all() -> bool;
  [[nodiscard]] auto volume(audio::division group, double rate) -> status;
  [[nodiscard]] auto load_info(std::vector<char>& text, std::function_ref<void(SoundInfo const&)> notify)
    -> std::expected<void, std::pair<int, std::wstring>>;
};
}  // namespace engine::runtime
