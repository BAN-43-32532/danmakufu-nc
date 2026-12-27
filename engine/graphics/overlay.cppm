export module dnc.engine.graphics.overlay;
import std;
export import dnc.engine.graphics.imgui_host;
import dnc.engine.core.pacing;
import dnc.vendor.sdl;
import dnc.engine.core.type;
import dnc.engine.core.log;
import dnc.engine.session.presentation;

export namespace engine::overlay {
struct Startup {
  bool              fullscreen{};
  int               width{}, height{}, window_width{}, window_height{}, fps{};
  bool              log_window{}, log_file{}, mouse{};
  int               pad{};
  std::string_view package, root;
  bool              mute{}, headless{}, offscreen{};
  std::string_view  codepage;
  presentation::GameMode effective_game_mode{};
};

void
startup(log::FileLog& file, std::string_view version, Startup const& settings, presentation::Options const& options);

struct Info {
  float         fps{};
  std::uint64_t fonts{}, tasks{}, objects{}, shots{}, enemies{}, items{}, intersections{}, pending{};
  int           seed{};
  float         logic_fps{};
  std::size_t   debt{}, waiting{}, cooling{};

  void retirements(std::uint64_t total, pacing::PacingTelemetry stats) {
    pending = total;
    debt    = stats.debt;
    waiting = stats.waiting_fence;
    cooling = stats.cooling;
  }
};

using Stats = imgui::Stats;
enum class Panel : std::uint8_t { events, info };

class Overlay {
  struct State;
  std::unique_ptr<State>     state_;
  std::shared_ptr<log::Ring> ring_;
  SDL_Window*                window_{};
  log::FileLog*              file_{};  // Owned by the enclosing engine context.
  log::SinkId                sink_id_{};
  std::string                version_;
  bool                       visible_{}, text_input_{}, info_{}, hide_cursor_{};
  Stats                      stats_;
  config_ui::ThemeMode       theme_{config_ui::ThemeMode::light};

 public:
  Overlay();
  ~Overlay();
  Info snapshot;
  void attach(log::FileLog& file, std::string version, bool show, bool hide_cursor, SDL_Window* window = nullptr);
  void show(bool open);
  void set_theme(config_ui::ThemeMode mode) noexcept;

  auto visible() const noexcept -> bool { return visible_; }

  [[nodiscard]] auto wants_text_input() const noexcept -> bool { return visible_ && text_input_; }

  auto wants_info() const noexcept -> bool { return visible_ && info_; }

  auto stats() const noexcept -> Stats { return stats_; }

  auto               event(SDL_Event const& event) -> bool;
  void               show_debug(bool enabled);
  [[nodiscard]] auto copy_text() const -> std::string;
  void               select(Panel panel, std::string_view filter = {});
  auto               render(
    presentation::Output&        output,
    int                          width,
    int                          height,
    float                        dpi,
    graphics::RenderTargetHandle target  = {},
    float                        ui_nits = 200
  ) -> status;
};
}  // namespace engine::overlay
