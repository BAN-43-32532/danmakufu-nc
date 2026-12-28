export module dnc.engine.core.config;
import std;
export import dnc.engine.core.directory;
import dnc.engine.core.record;
import dnc.engine.script.dialect;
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
  std::string name;
  bool        available{};
  bool        high_performance{}, integrated{};
};

[[nodiscard]] auto choices(bool inspect_gpus = false) -> std::vector<Choice>;

class Configuration {
  enum class Save : std::uint8_t { legacy_and_custom, editor, options };
  [[nodiscard]] bool                                    save(Save mode);
  static constexpr int                                  VERSION = 1;
  std::string                                          root_;
  std::array<input::VirtualKey, input::defaults.size()> keys_ = input::defaults;
  record::RecordBuffer                                  persisted_;
  int                                                   mode_screen_{1}, size_window_{}, fps_type_{}, pad_index_{};
  bool         b_log_window_{}, b_log_file_{true}, b_mouse_visible_{true}, invalid_config_{};
  std::string path_package_script_, window_title_;
  int          screen_width_{640}, screen_height_{480};
  int          standard_fps_{60}, skip_rate_{20};
  bool         unfocused_processing_{};
  bool         has_ph3sx_def_keys_{};
  bool         native_read_only_{};
  std::vector<presentation::WindowExtent> window_size_list_;
  script::DetectedEngine detected_engine_{script::DetectedEngine::classic};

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
  explicit Configuration(std::string root, std::string_view override_page = {});
  [[nodiscard]] bool load_config_file();

  [[nodiscard]] bool save_config_file(bool graphics_only = false) {
    return save(graphics_only ? Save::options : Save::legacy_and_custom);
  }

  [[nodiscard]] bool save_editor() { return save(Save::editor); }

  [[nodiscard]] auto keys() const noexcept -> auto const& { return keys_; }

  [[nodiscard]] auto key(int id) noexcept -> input::VirtualKey* {
    return id >= 0 && std::cmp_less(id, keys_.size()) ? &keys_[static_cast<unsigned>(id)] : nullptr;
  }

  [[nodiscard]] int get_screen_mode() const { return mode_screen_; }

  void set_screen_mode(int mode) { mode_screen_ = mode; }

  [[nodiscard]] int get_window_size() const { return size_window_; }

  void set_window_size(int size) { size_window_ = size; }

  [[nodiscard]] int get_fps_type() const { return fps_type_; }

  void set_fps_type(int type) { fps_type_ = type >= FPS_NORMAL && type <= FPS_AUTO ? type : 0; }

  [[nodiscard]] int get_pad_index() const { return pad_index_; }

  void set_pad_index(int index) noexcept {
    pad_index_ = std::max(0, index);
    for (auto& key: keys_) key.set_pad_index(pad_index_);
  }

  [[nodiscard]] bool is_log_window() const { return b_log_window_; }

  void set_log_window(bool b) { b_log_window_ = b; }

  [[nodiscard]] bool is_log_file() const { return b_log_file_; }

  void set_log_file(bool b) { b_log_file_ = b; }

  [[nodiscard]] bool is_mouse_visible() const { return b_mouse_visible_; }

  void set_mouse_visible(bool b) { b_mouse_visible_ = b; }

  [[nodiscard]] std::string get_package_script_path() const { return path_package_script_; }

  [[nodiscard]] std::string get_window_title() const { return window_title_; }

  [[nodiscard]] int get_screen_width() const { return screen_width_; }

  [[nodiscard]] int get_screen_height() const { return screen_height_; }
  [[nodiscard]] int get_standard_fps() const { return standard_fps_; }
  [[nodiscard]] int get_skip_rate() const { return skip_rate_; }
  [[nodiscard]] bool unfocused_processing() const { return unfocused_processing_; }
  [[nodiscard]] bool has_ph3sx_def_keys() const { return has_ph3sx_def_keys_; }
  [[nodiscard]] auto window_size_list() const -> auto const& { return window_size_list_; }
  [[nodiscard]] script::DetectedEngine detected_engine() const { return detected_engine_; }
};
}  // namespace engine::config

namespace engine::config {
struct FileTime {
  bool                         exists{};
  std::optional<std::uint64_t> modified;
};

[[nodiscard]] auto query_mtime(std::string_view path) -> FileTime;
}  // namespace engine::config
