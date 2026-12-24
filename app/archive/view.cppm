export module dnc.archive.view;
import std;
export import dnc.archive.model;
export import dnc.archive.text;
import dnc.engine.platform.config_ui;

export namespace archive_app {
[[nodiscard]] auto display_size(std::uint64_t bytes) -> std::string;

struct View {
  Model                           model;
  engine::config_ui::ThemePalette palette{};
  float                           scale{1};
  std::size_t                     language{};
  labels::Id                      status{labels::ready};
  bool                            busy{}, dialog{}, advanced{};
  arc::Progress                   progress;
  std::array<char, 512>           query{};

  auto label(labels::Id id) const -> char const* { return labels::strings[id][language].data(); }

  auto draw() -> labels::Id;
  auto table(float height) -> void;
  auto settings() -> void;
};
}  // namespace archive_app
