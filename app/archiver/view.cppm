export module dnc.archiver.view;
import std;
export import dnc.archiver.model;
export import dnc.archiver.text;
import dnc.engine.platform.config_ui;

export namespace archiver_app {
[[nodiscard]] auto display_size(std::uint64_t bytes) -> std::string;

auto describe_error(engine::error code, std::string_view path, std::size_t language) -> std::string;

struct View {
  Model                           model;
  engine::config_ui::ThemePalette palette{};
  float                           scale{1};
  std::size_t                     language{};
  labels::Id                      status{labels::ready};
  bool                            busy{}, dialog{}, advanced{};
  arc::Progress                   progress;
  std::array<char, 512>           query{};
  std::array<char, 256>           archive_key{};
  std::array<char, 512>           source_query{};
  bool                            show_key{}, expand_key{}, focus_filter{};
  std::string                     error_detail, output_path, output_directory;
  std::optional<std::size_t>      single_entry;
  std::string                     folder_request;
  labels::Id                      row_action{labels::ready};

  auto close_archive() -> void;
  auto loaded(bool success) -> void;

  auto error_message(engine::error code, std::string_view path) const -> std::string {
    return describe_error(code, path, language);
  }

  auto reset_status() -> void;
  auto clear_filter() -> void;
  auto filter_field() -> void;
  auto key_field() -> void;

  [[nodiscard]] auto job_options(bool packing) const -> arc::PackOptions {
    auto options = model.options;
    options.key  = !packing || options.format >= arc::Format::ph3sx ? archive_key.data() : "";
    if (packing && options.format < arc::Format::ph3sx) options.read_offset = 0;
    return options;
  }

  auto label(labels::Id id) const -> char const* { return labels::strings[id][language].data(); }

  auto draw() -> labels::Id;
  auto table(float height) -> void;
  auto settings() -> void;
};
}  // namespace archiver_app
