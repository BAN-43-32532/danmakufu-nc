export module dnc.engine.graphics.imgui_host;
import std;
import dnc.vendor.imgui;
import dnc.vendor.sdl;
export import dnc.engine.platform.config_ui;
import dnc.engine.core.type;
import dnc.engine.session.presentation;

export namespace engine::imgui {
[[nodiscard]] auto color(std::uint32_t rgb) noexcept -> ImVec4;
auto               apply_theme(config_ui::ThemeMode mode, float dpi) -> void;

struct Stats {
  std::uint64_t frames{}, uploads{};
  std::size_t   draws{}, filtered{}, passes{};
};

struct Display {
  int   width{}, height{};
  float density{1};
};

class Host {
  struct State;
  std::unique_ptr<State> state_;

 public:
  Host();
  ~Host();
  auto               activate() const noexcept -> void;
  auto               event(SDL_Event const& event) -> bool;
  auto               begin(Display display) -> void;
  [[nodiscard]] auto submit(
    presentation::Output&        output,
    Stats&                       stats,
    graphics::RenderTargetHandle target  = {},
    float                        ui_nits = 200,
    graphics::TextureHandle      encoded = {}
  ) -> status;
};
}  // namespace engine::imgui
