export module dnc.config.view;
import std;
import dnc.engine.session.presentation;
import dnc.engine.platform.config_ui;
import dnc.engine.platform.config_text;
import dnc.engine.core.config;
import dnc.engine.core.diag;
import dnc.engine.script.dialect;

export namespace desktop {
namespace model  = engine::config_ui;
namespace labels = engine::config_text;
using model::ConfigTab;
enum class Action {
  none,
  save,
  cancel,
  start,
  compile,
  clear,
  cancel_cache,
  check_update,
  calibrate,
  download,
  releases
};

struct View {
  struct Rect {
    float min_x{}, min_y{}, max_x{}, max_y{};
  };

  struct FooterLayout {
    std::array<Rect, 6> controls{};
    int                 rows{};
  };

  model::ConfigModel                              draft;
  std::vector<engine::config::Choice>             backends;
  std::vector<std::string>                        pads;
  engine::presentation::WindowExtent              logical{640, 480}, display_bounds{3840, 2160};
  std::string                                     window_preview{};
  std::string                                     game_mode_preview{};
  std::string                                     codepage_preview{};
  engine::script::DetectedEngine                  detected_engine{engine::script::DetectedEngine::ph3};
  std::string                                     detected_codepage{"cp932"};
  std::vector<std::uint8_t>                       window_enabled{};
  std::vector<engine::presentation::WindowExtent> custom_sizes{};
  std::vector<Rect>                               number_rects{};
  Rect game_mode_rect{}, auto_skip_rect{}, high_refresh_rect{}, game_fps_reset_rect{}, audio_speed_rect{};
  Rect skip_key_rect{};
  Rect socd_last_input_rect{};
  Rect subpixel_rect{}, separate_text_rect{};
  Rect mute_rect{};
  Rect auto_update_rect{}, disable_ime_rect{}, pause_on_blur_rect{}, check_update_rect{}, update_status_rect{},
    cancel_cache_rect{};
  std::optional<engine::diag::PrecompileProgress> cache_progress{};

  auto set_cache_progress(std::optional<engine::diag::PrecompileProgress> next) -> bool {
    if (!next && !cache_progress) return false;
    if (
      next
      && cache_progress
      && next->done == cache_progress->done
      && next->total == cache_progress->total
      && next->current_file == cache_progress->current_file
    )
      return false;
    cache_progress = std::move(next);
    return true;
  }

  bool                                 checking_update{};
  std::string                          update_status{};
  std::array<Rect, 2>                  download_links{};
  std::string                          hdr_preview{}, hdr_status{}, calibration_display{};
  engine::presentation::Options        calibration_backup{};
  unsigned                             calibration_step{};
  bool                                 expand_peak_range{};
  engine::graphics::DisplayHdrInfo     display{};
  engine::graphics::hdr_output         active_hdr{};
  engine::graphics::RenderTargetHandle scene{}, preview_target{};
  engine::graphics::TextureHandle      sprite{}, encoded{};
  bool                                 open_calibration{}, calibrating{}, preview_failed{};
  std::vector<Rect>                    calibration_rects{};

  [[nodiscard]] auto         ui_nits() const -> float;
  ConfigTab                  tab{};
  std::optional<std::size_t> capture{};
  labels::CacheResult        result{};
  labels::Text const*        error{};
  bool                       busy{}, popup_open{};
  float                      scale{1};
  model::ThemePalette        palette{};
  FooterLayout               footer_layout{};
  std::string                backend_preview{}, gpu_preview{};
  [[nodiscard]] auto         language() const -> std::size_t;
  [[nodiscard]] auto         title() const -> char const*;
  auto                       style(model::ThemeMode mode, float dpi) -> void;
  [[nodiscard]] auto         draw(engine::presentation::Output* output = nullptr) -> Action;
  auto                       advance() noexcept -> void;

 private:
  auto label(labels::Text const& text) const -> char const*;
  auto group(labels::Text const& heading) const -> void;
  auto end_group() const -> void;
  auto field(char const* text, char const* preview = nullptr, char const* help = nullptr) const -> void;
  auto choice(char const* id, std::span<labels::Text const> items, std::span<std::string_view const> values) -> void;
  auto flag(labels::Text const& text, char const* key) -> void;
  auto effect(labels::Text const& text, char const* key, char const* strength, char const* help = nullptr) -> void;
  auto device() -> void;
  auto graphics() -> Action;
  auto number(char const* key, int n, int low, int high, char const* unit) -> void;
  auto wizard_controls() -> void;
  auto pq_control(bool peak) -> void;

  auto can_calibrate() const -> bool { return display.hdr_active && active_hdr != engine::graphics::hdr_output::sdr; }

  auto begin_calibration() -> void;
  auto calibration(engine::presentation::Output* output) -> void;
  auto render_preview(engine::presentation::Output& output) -> bool;
  auto keys() -> void;
  auto options() -> Action;

  struct FooterMetrics {
    int   rows;
    float language_width, theme_width, middle_x, right_x, button;
  };

  auto measure_footer(float width) const -> FooterMetrics;
  auto footer(FooterMetrics const& layout) -> Action;
};
}  // namespace desktop
