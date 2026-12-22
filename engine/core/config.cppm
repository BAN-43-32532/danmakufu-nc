export module dnc.engine.core.config;
import std;
import dnc.engine.core.record;
export import dnc.engine.platform.input_map;
export import dnc.engine.session.presentation;

export namespace engine::config {
using Options = presentation::Options;
[[nodiscard]] bool valid(std::string_view key, std::string_view value);
[[nodiscard]] bool enabled(std::string_view value);
using presentation::is_flag;
using presentation::known_gpu;

[[nodiscard]] inline auto defaults() -> Options { return presentation::default_options(); }

struct Choice {
  std::wstring name;
  bool         available{};
};

[[nodiscard]] auto choices() -> std::vector<Choice>;

class Configuration {
  static constexpr int                                  VERSION = 1;
  std::wstring                                          root_;
  std::array<input::VirtualKey, input::defaults.size()> keys_ = input::defaults;
  record::RecordBuffer                                  persisted_;
  int                                                   modeScreen_{1}, sizeWindow_{}, fpsType_{}, padIndex_{};
  bool         bLogWindow_{}, bLogFile_{}, bMouseVisible_{true}, invalidConfig_{};
  std::wstring pathPackageScript_, windowTitle_;
  int          screenWidth_{640}, screenHeight_{480};

 public:
  enum : std::uint8_t {
    WINDOW_SIZE_640x480 = 0,
    WINDOW_SIZE_800x600,
    WINDOW_SIZE_960x720,
    WINDOW_SIZE_1280x960,
    WINDOW_SIZE_1600x1200,
    WINDOW_SIZE_1920x1200,
    FPS_NORMAL = 0,
    FPS_1_2,
    FPS_1_3,
    FPS_AUTO,
  };

  Options graphics;
  explicit Configuration(std::wstring root, std::string_view override_page = {});
  [[nodiscard]] bool LoadConfigFile();
  [[nodiscard]] bool SaveConfigFile(bool graphicsOnly = false);

  [[nodiscard]] auto key(int id) noexcept -> input::VirtualKey* {
    return id >= 0 && std::cmp_less(id, keys_.size()) ? &keys_[static_cast<unsigned>(id)] : nullptr;
  }

  [[nodiscard]] int GetScreenMode() const { return modeScreen_; }

  void SetScreenMode(int mode) { modeScreen_ = mode; }

  [[nodiscard]] int GetWindowSize() const { return sizeWindow_; }

  void SetWindowSize(int size) { sizeWindow_ = size; }

  [[nodiscard]] int GetFpsType() const { return fpsType_; }

  void SetFpsType(int type) { fpsType_ = type; }

  [[nodiscard]] int GetPadIndex() const { return padIndex_; }

  void SetPadIndex(int index) { padIndex_ = index; }

  [[nodiscard]] bool IsLogWindow() const { return bLogWindow_; }

  void SetLogWindow(bool b) { bLogWindow_ = b; }

  [[nodiscard]] bool IsLogFile() const { return bLogFile_; }

  void SetLogFile(bool b) { bLogFile_ = b; }

  [[nodiscard]] bool IsMouseVisible() const { return bMouseVisible_; }

  void SetMouseVisible(bool b) { bMouseVisible_ = b; }

  [[nodiscard]] std::wstring GetPackageScriptPath() const { return pathPackageScript_; }

  [[nodiscard]] std::wstring GetWindowTitle() const { return windowTitle_; }

  [[nodiscard]] int GetScreenWidth() const { return screenWidth_; }

  [[nodiscard]] int GetScreenHeight() const { return screenHeight_; }
};
}  // namespace engine::config
