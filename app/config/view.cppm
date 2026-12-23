export module dnc.config.view;
import std;
import dnc.engine.platform.config_ui;
import dnc.engine.platform.config_text;
import dnc.engine.core.config;

export namespace desktop {
namespace model  = engine::config_ui;
namespace labels = engine::config_text;
using model::ConfigTab;
enum class Action { none, save, cancel, start, compile, clear, download, releases };

struct View {
  model::ConfigModel                  draft;
  std::vector<engine::config::Choice> backends;
  std::vector<std::string>            pads;
  ConfigTab                           tab{};
  std::optional<std::size_t>          capture{};
  labels::CacheResult                 result{};
  labels::Text const*                 error{};
  bool                                busy{}, popup_open{};
  float                               scale{1};
  model::ThemePalette                 palette{};
  std::string                         backend_preview{}, gpu_preview{};
  [[nodiscard]] auto                  language() const -> std::size_t;
  [[nodiscard]] auto                  title() const -> char const*;
  void                                style(model::ThemeMode mode, float dpi);
  [[nodiscard]] auto                  draw() -> Action;
  void                                advance() noexcept;

 private:
  auto label(labels::Text const& text) const -> char const*;
  void group(labels::Text const& heading) const;
  void end_group() const;
  void field(char const* text, char const* preview = nullptr) const;
  void choice(char const* id, std::span<labels::Text const> items, std::span<std::string_view const> values);
  void flag(labels::Text const& text, char const* key);
  void effect(labels::Text const& text, char const* key, char const* strength);
  void device();
  void graphics();
  void keys();
  auto options() -> Action;
  auto footer() -> Action;
};
}  // namespace desktop
