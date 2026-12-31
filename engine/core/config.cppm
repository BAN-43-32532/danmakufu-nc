export module dnc.engine.core.config;
import std;
export import dnc.engine.core.directory;
import dnc.engine.core.record;
import dnc.engine.script.dialect;
export import dnc.engine.platform.input_map;
export import dnc.engine.session.presentation;

namespace ranges = std::ranges;

export namespace engine::config {
using Options = presentation::Options;
[[nodiscard]] auto valid(std::string_view key, std::string_view value) -> bool;
[[nodiscard]] auto enabled(std::string_view value) -> bool;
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
  [[nodiscard]] auto                                    save(Save mode) -> bool;
  static constexpr int                                  version = 1;
  std::string                                           root_;
  std::array<input::VirtualKey, input::defaults.size()> keys_ = input::defaults;
  record::RecordBuffer                                  persisted_;
  int                                                   mode_screen_{1}, size_window_{}, fps_type_{}, pad_index_{};
  bool                                    b_log_window_{}, b_log_file_{true}, b_mouse_visible_{true}, invalid_config_{};
  std::string                             path_package_script_, window_title_;
  presentation::WindowExtent              definition_{.width = 640, .height = 480};
  std::string                             definition_sizes_;
  presentation::WindowExtent              screen_{.width = 640, .height = 480};
  int                                     standard_fps_{60}, skip_rate_{20};
  bool                                    unfocused_processing_{};
  bool                                    has_ph3sx_def_keys_{};
  bool                                    has_standard_fps_def_key_{};
  bool                                    native_read_only_{};
  std::vector<presentation::WindowExtent> window_size_list_;
  script::DetectedEngine                  detected_engine_{script::DetectedEngine::ph3};
  std::string                             detected_codepage_{"cp932"};

 public:
  enum : std::uint8_t {
    window_size_640x480 = 0,
    window_size_800x600,
    window_size_960x720,
    window_size_1280x960,
    window_size_1600x1200,
    window_size_1920x1200,
    fps_normal = 0,
    fps_1_2,
    fps_1_3,
    fps_auto,
  };

  Options graphics;
  explicit Configuration(std::string root, std::string_view override_page = {});
  [[nodiscard]] auto load_config_file() -> bool;

  [[nodiscard]] auto save_config_file(bool graphics_only = false) -> bool {
    return save(graphics_only ? Save::options : Save::legacy_and_custom);
  }

  [[nodiscard]] auto save_editor() -> bool { return save(Save::editor); }

  [[nodiscard]] auto keys() const noexcept -> auto const& { return keys_; }

  [[nodiscard]] auto key(int id) noexcept -> input::VirtualKey* {
    return id >= 0 && std::cmp_less(id, keys_.size()) ? &keys_[static_cast<unsigned>(id)] : nullptr;
  }

  [[nodiscard]] auto get_screen_mode() const -> int { return mode_screen_; }

  auto set_screen_mode(int mode) -> void { mode_screen_ = mode; }

  [[nodiscard]] auto get_window_size() const -> int { return size_window_; }

  auto set_window_size(int size) -> void { size_window_ = size; }

  [[nodiscard]] auto get_fps_type() const -> int { return fps_type_; }

  auto set_fps_type(int type) -> void { fps_type_ = type >= fps_normal && type <= fps_auto ? type : 0; }

  [[nodiscard]] auto get_pad_index() const -> int { return pad_index_; }

  auto set_pad_index(int index) noexcept -> void {
    pad_index_ = ranges::max(0, index);
    for (auto& key: keys_) key.set_pad_index(pad_index_);
  }

  [[nodiscard]] auto is_log_window() const -> bool { return b_log_window_; }

  auto set_log_window(bool b) -> void { b_log_window_ = b; }

  [[nodiscard]] auto is_log_file() const -> bool { return b_log_file_; }

  auto set_log_file(bool b) -> void { b_log_file_ = b; }

  [[nodiscard]] auto is_mouse_visible() const -> bool { return b_mouse_visible_; }

  auto set_mouse_visible(bool b) -> void { b_mouse_visible_ = b; }

  [[nodiscard]] auto get_package_script_path() const -> std::string { return path_package_script_; }

  [[nodiscard]] auto get_window_title() const -> std::string { return window_title_; }

  auto apply_screen_mode(presentation::GameMode mode) -> void;

  [[nodiscard]] auto get_screen_width() const -> int { return screen_.width; }

  [[nodiscard]] auto get_screen_height() const -> int { return screen_.height; }

  [[nodiscard]] auto get_standard_fps() const -> int { return standard_fps_; }

  [[nodiscard]] auto get_skip_rate() const -> int { return skip_rate_; }

  [[nodiscard]] auto unfocused_processing() const -> bool { return unfocused_processing_; }

  [[nodiscard]] auto has_ph3sx_def_keys() const -> bool { return has_ph3sx_def_keys_; }

  [[nodiscard]] auto window_size_list() const -> auto const& { return window_size_list_; }

  [[nodiscard]] auto detected_engine() const -> script::DetectedEngine { return detected_engine_; }

  [[nodiscard]] auto detected_codepage() const -> std::string_view { return detected_codepage_; }
};
}  // namespace engine::config

namespace engine::config {
struct FileTime {
  bool                         exists{};
  std::optional<std::uint64_t> modified;
};

[[nodiscard]] auto query_mtime(std::string_view path) -> FileTime;
}  // namespace engine::config
