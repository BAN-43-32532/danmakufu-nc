export module dnc.engine.session.presentation;
import std;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;
import dnc.engine.platform.update;
export import dnc.engine.graphics.backend;

namespace ranges = std::ranges;
namespace views = std::views;

export namespace engine::presentation {
enum class GameMode : std::uint8_t { automatic, ph3, woo, ph3sx_130, ph3sx, zlabel };
inline constexpr auto game_modes =
  std::to_array<std::string_view>({"auto", "ph3", "woo", "ph3sx_130", "ph3sx", "zlabel"});

[[nodiscard]] constexpr auto parse_game_mode(std::string_view value) noexcept -> GameMode {
  if (value == "woo") return GameMode::woo;
  if (value == "ph3") return GameMode::ph3;
  if (value == "ph3sx_130") return GameMode::ph3sx_130;
  if (value == "ph3sx") return GameMode::ph3sx;
  if (value == "zlabel") return GameMode::zlabel;
  return GameMode::automatic;
}

enum class Backend : std::uint8_t { d3d12, d3d11, vulkan, opengl };

struct BackendRequest {
  std::string              name{"auto"};
  bool                     strict{};
  bool                     vsync{}, offscreen{};
  graphics::gpu_preference gpu{};
};

template<class B>
struct RendererSlot {
  std::unique_ptr<graphics::Renderer<B>> renderer;
};

template<class List>
class DeviceOutput;

template<class... B>
class DeviceOutput<graphics::BackendList<B...>>: private RendererSlot<B>... {
  std::shared_ptr<int> lifetime_{std::make_unique<int>()};
  std::uint64_t        generation_{};
  Backend              backend_{Backend::d3d12};

  template<class First, class... Rest>
  auto dispatch(auto& fn) -> decltype(auto) {
    if (auto& current = RendererSlot<First>::renderer) return fn(*current);
    if constexpr (sizeof...(Rest)) return dispatch<Rest...>(fn);
    else std::terminate();
  }

 public:
  [[nodiscard]] auto lifetime() const noexcept -> std::weak_ptr<int> { return lifetime_; }

  [[nodiscard]] auto generation() const noexcept -> std::uint64_t { return generation_; }

  auto reset() noexcept -> void {
    ++generation_;
    (RendererSlot<B>::renderer.reset(), ...);
    backend_ = Backend::d3d12;
  }

  auto active() const noexcept -> bool { return (static_cast<bool>(RendererSlot<B>::renderer) || ...); }

  auto backend() const noexcept -> Backend { return backend_; }

  template<class T>
  requires(std::same_as<T, B> || ...) auto install(std::unique_ptr<graphics::Renderer<T>> next) -> void {
    reset();
    if (!next) return;
    if constexpr (std::same_as<T, graphics::GlBackend>) backend_ = Backend::opengl;
    else if constexpr (std::same_as<T, graphics::VulkanBackend>) backend_ = Backend::vulkan;
    else if constexpr (std::same_as<T, graphics::D3d11Backend>) backend_ = Backend::d3d11;
    RendererSlot<T>::renderer = std::move(next);
  }

  auto visit(auto&& fn) -> decltype(auto) { return dispatch<B...>(fn); }

  auto present() -> status {
    if (!active()) return std::unexpected(error::invalid_handle);
    return visit([](auto& renderer) { return renderer.present(); });
  }
};

using Output = DeviceOutput<graphics::Backends::Types>;

using Options = std::map<std::string, std::string>;

[[nodiscard]] inline auto known_gpu(std::string_view value) noexcept -> bool {
  return value == "auto" || value == "high_performance" || value == "integrated";
}

[[nodiscard]] inline auto is_flag(std::string_view key) noexcept -> bool {
  return key == "disable_ime"
      || key == "auto_update"
      || key == "mute"
      || key == "vsync"
      || key == "subpixel"
      || key == "separate_text"
      || key == "high_refresh"
      || key == "dynamic_frame_delay"
      || key == "cas"
      || key == "fxaa"
      || key == "pause_on_blur"
      || key == "skip_key"
      || key == "socd_last_input";
}

[[nodiscard]] inline auto parse_percent(std::string_view value) noexcept -> std::optional<int> {
  if (value.empty()) return std::nullopt;
  int percent{};
  for (char digit: value) {
    if (digit < '0' || digit > '9') return std::nullopt;
    percent = percent * 10 + (digit - '0');
    if (percent > 100) return std::nullopt;
  }
  return percent;
}

struct CanvasPreset {
  int screen_width{};
  int screen_height{};
  int preset_index{};
};

struct WindowExtent {
  int  width{};
  int  height{};
  auto operator==(WindowExtent const&) const -> bool = default;

  [[nodiscard]] constexpr auto fits(WindowExtent bounds) const noexcept -> bool {
    return width <= bounds.width && height <= bounds.height;
  }
};

[[nodiscard]] constexpr auto resolve_window_extent(CanvasPreset preset) noexcept -> WindowExtent {
  if (preset.screen_width == 640 && preset.screen_height == 480) {
    constexpr std::array<int, 6> widths{640, 800, 960, 1280, 1600, 1920};
    if (preset.preset_index >= 0 && preset.preset_index < std::ssize(widths)) {
      int const w = widths[static_cast<std::size_t>(preset.preset_index)];
      return {w, w * 3 / 4};
    }
  }
  return {preset.screen_width, preset.screen_height};
}

[[nodiscard]] inline auto parse_window_size(std::string_view value) noexcept -> std::optional<WindowExtent> {
  auto sep = value.find('x');
  if (sep == value.npos || !sep || sep + 1 == value.size()) return {};
  WindowExtent result;
  auto         start = value.data();
  auto         mid   = start + sep;
  auto         end   = start + value.size();
  auto         w     = std::from_chars(start, mid, result.width);
  auto         h     = std::from_chars(mid + 1, end, result.height);
  if (
    w.ec != std::errc{}
    || h.ec != std::errc{}
    || w.ptr != mid
    || h.ptr != end
    || result.width < 320
    || result.height < 240
    || !result.fits({3840, 2160})
  )
    return {};
  return result;
}

[[nodiscard]] inline auto format_window_size(WindowExtent extent) -> std::string {
  return std::format("{}x{}", extent.width, extent.height);
}

[[nodiscard]] inline auto window_size_presets(int screen_width, int screen_height) -> std::vector<WindowExtent> {
  std::vector<WindowExtent> sizes;
  if (screen_width <= 0 || screen_height <= 0) return sizes;
  sizes.push_back({screen_width, screen_height});
  for (int h: {600, 720, 960, 1080, 1200, 1440, 1920, 2160}) {
    if (h <= screen_height || (h == 600 && (screen_width != 640 || screen_height != 480))) continue;
    auto w = (static_cast<std::int64_t>(screen_width) * h + screen_height / 2) / screen_height;
    if (w >= 320 && w <= 3840) sizes.push_back({static_cast<int>(w), h});
  }
  return sizes;
}

[[nodiscard]] inline auto fit_window(WindowExtent saved, WindowExtent bounds, std::span<WindowExtent const> sizes)
  -> WindowExtent {
  if (saved.fits(bounds)) return saved;
  for (auto size: sizes | views::reverse)
    if (size.fits(bounds) && size.fits(saved)) return size;
  double sx = static_cast<double>(bounds.width) / saved.width, sy = static_cast<double>(bounds.height) / saved.height;
  auto   scale = sx < sy ? sx : sy;
  return {
    ranges::max(1, static_cast<int>(std::lround(saved.width * scale))),
    ranges::max(1, static_cast<int>(std::lround(saved.height * scale)))
  };
}

// The original six indices only scale a 640 x 480 logical canvas.
inline auto choose_window(WindowExtent logical, WindowExtent size, int& index, std::string& value) -> void {
  value       = format_window_size(size);
  index       = 0;
  int nearest = std::numeric_limits<int>::max();
  for (int i = 0; i < 6; ++i) {
    auto legacy   = resolve_window_extent({logical.width, logical.height, i});
    auto distance = std::abs(legacy.width - size.width) + std::abs(legacy.height - size.height);
    if (distance < nearest) {
      nearest = distance;
      index   = i;
    }
    if (legacy == size) {
      value.clear();
      break;
    }
  }
}

struct LightSetting {
  char const* key;
  int         min, max;
  char const* initial;
};

inline constexpr auto light_settings = std::to_array<LightSetting>({
  {"hdr_paper_white",  80,   500, "auto"},
  {  "hdr_peak_nits", 250, 10000, "auto"},
  {      "hdr_boost",   0,   200,  "100"},
  { "hdr_saturation",  50,   150,  "100"},
  {    "hdr_ui_nits",  80,   500, "auto"}
});
inline constexpr auto hdr_modes      = std::to_array<std::string_view>({"off", "auto", "on"});
inline constexpr auto hdr_styles =
  std::to_array<std::string_view>({"accurate", "danmaku_glow", "vivid_arcade", "cinema_soft"});

[[nodiscard]] inline auto parse_black_nits(std::string_view value) noexcept -> std::optional<float> {
  if (value == "auto") return -1.f;
  auto dot = value.find('.');
  if (
    value.empty()
    || dot == 0
    || value.find_first_not_of("0123456789.") != value.npos
    || (dot != value.npos && (value.size() - dot < 2 || value.size() - dot > 3))
  )
    return {};
  float f{};
  auto  start  = value.data();
  auto  end    = start + value.size();
  auto  parsed = std::from_chars(start, end, f, std::chars_format::fixed);
  if (parsed.ec != std::errc{} || parsed.ptr != end || f > 2) return {};
  return f;
}

[[nodiscard]] inline auto format_black_nits(float value) -> std::string {
  return value < 0 ? "auto" : std::format("{:.2f}", value);
}

inline auto reset_brightness(Options& options) -> void {
  for (auto key: {"hdr_black_nits", "hdr_paper_white", "hdr_peak_nits", "hdr_ui_nits"}) options[key] = "auto";
  options["hdr_display_id"].clear();
}

inline auto reset_hdr(Options& options) -> void {
  reset_brightness(options);
  options["hdr_mode"]  = "off";
  options["hdr_style"] = "danmaku_glow";
  for (auto setting: light_settings) options[setting.key] = setting.initial;
}

[[nodiscard]] inline auto light_value(LightSetting setting, std::string_view value) noexcept -> std::optional<int> {
  int n{};
  if (value.empty() || value.front() == '-') return {};
  auto result = std::from_chars(value.data(), value.data() + value.size(), n);
  if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || n < setting.min || n > setting.max)
    return {};
  return n;
}

[[nodiscard]] inline auto light_is_auto(LightSetting setting, std::string_view value) noexcept -> bool {
  return std::string_view(setting.initial) == "auto" && value == "auto";
}

[[nodiscard]] inline auto default_options() -> Options {
  Options options{
    {                        "window_size",               ""},
    {                          "game_mode",           "auto"},
    {"legacy_multiline_string_line_offset",           "auto"},
    {                            "backend",           "auto"},
    {                                "gpu",           "auto"},
    {                        "disable_ime",              "1"},
    {                        "auto_update",              "1"},
    {             "ignored_update_version",               ""},
    {                           "ui_theme",           "auto"},
    {                        "ui_language",             "en"},
    {                    "script_codepage",           "auto"},
    {                      "sprite_filter",        "bicubic"},
    {                             "filter", "sharp_bilinear"},
    {                           "subpixel",              "1"},
    {                "dynamic_frame_delay",              "1"},
    {                  "high_refresh_mode",         "strict"},
    {                       "high_refresh",              "1"},
    {                          "logic_fps",           "auto"},
    {                           "game_fps",             "60"},
    {                  "audio_sample_rate",           "auto"},
    {                        "audio_speed",       "original"},
    {                      "separate_text",              "1"},
    {                               "mute",              "0"},
    {                              "vsync",              "1"},
    {                           "skip_key",              "1"},
    {                    "socd_last_input",              "0"},
    {                                "cas",              "1"},
    {                               "fxaa",              "0"},
    {                      "cas_sharpness",             "35"},
    {                      "fxaa_strength",            "100"},
    {                      "pause_on_blur",              "1"}
  };
  reset_hdr(options);
  return options;
}

inline constexpr auto audio_rates =
  std::to_array<std::string_view>({"auto", "44100", "48000", "88200", "96000", "192000"});
inline constexpr auto audio_speeds = std::to_array<std::string_view>({"original", "follow"});

[[nodiscard]] inline auto bounded_number(std::string_view value, int low, int high) noexcept -> int {
  if (value.empty()) return 0;
  int result{};
  auto const [end, ec] = std::from_chars(value.data(), value.data() + value.size(), result);
  return ec == std::errc{} && end == value.data() + value.size() && result >= low && result <= high ? result : 0;
}

inline constexpr int min_game_fps     = 60;
inline constexpr int max_game_fps     = 300;
inline constexpr int default_game_fps = 60;

inline auto parse_logic_fps(std::string_view value) noexcept -> int { return bounded_number(value, 15, 480); }

inline auto parse_game_fps(std::string_view value) noexcept -> int {
  return bounded_number(value, min_game_fps, max_game_fps);
}

inline auto parse_audio_sample_rate(std::string_view value) noexcept -> std::uint32_t {
  return ranges::contains(audio_rates, value) ? static_cast<std::uint32_t>(bounded_number(value, 44100, 192000))
                                                   : 0;
}

[[nodiscard]] inline auto valid_option(std::string_view key, std::string_view value) noexcept -> bool {
  if (key == "high_refresh_mode") return value == "strict" || value == "experience";
  if (key == "logic_fps") return value == "auto" || parse_logic_fps(value) != 0;
  if (key == "game_fps") return parse_game_fps(value) != 0;
  if (key == "audio_sample_rate") return ranges::contains(audio_rates, value);
  if (key == "audio_speed") return ranges::contains(audio_speeds, value);
  if (key == "cas_sharpness" || key == "fxaa_strength") return parse_percent(value).has_value();
  if (key == "window_size") return value.empty() || parse_window_size(value).has_value();
  if (key == "legacy_multiline_string_line_offset") return value == "auto" || value == "on" || value == "off";
  if (key == "game_mode") return ranges::contains(game_modes, value);
  if (key == "gpu") return known_gpu(value);
  if (key == "ignored_update_version") return value.empty() || update::parse_release_key(value).has_value();
  if (key == "ui_theme") return value == "auto" || value == "light" || value == "dark";
  if (key == "ui_language") return value == "en" || value == "zh-CN" || value == "ja";
  if (key == "script_codepage") return value == "auto" || value == "utf8" || value == "cp932" || value == "cp936";
  if (key == "hdr_black_nits") return parse_black_nits(value).has_value();
  if (key == "hdr_display_id")
    return value.size() <= 48 && value.find_first_not_of("0123456789abcdefABCDEF:") == value.npos;
  if (key == "hdr_mode") return ranges::contains(hdr_modes, value);
  if (key == "hdr_style") return ranges::contains(hdr_styles, value);
  for (auto setting: light_settings)
    if (key == setting.key) return light_is_auto(setting, value) || light_value(setting, value).has_value();
  if (key == "sprite_filter") return value == "linear" || value == "sharp" || value == "point" || value == "bicubic";
  if (key == "filter")
    return value == "sharp_bilinear"
        || value == "integer_nearest"
        || value == "easu"
        || value == "compat_bilinear"
        || value == "bicubic_lanczos";
  return is_flag(key) && (value == "0" || value == "1");
}

struct LaunchMode {
  bool strict{};
  bool offscreen{};
};

[[nodiscard]] inline auto option_flag(Options const& options, std::string const& key, bool fallback = false) -> bool {
  auto const it = options.find(key);
  return it != options.end() ? text::parse_bool_flag(it->second).value_or(fallback) : fallback;
}

[[nodiscard]] inline auto option_value(Options const& options, std::string const& key) -> std::string_view {
  auto const it = options.find(key);
  return it != options.end() ? std::string_view(it->second) : std::string_view{};
}

[[nodiscard]] inline auto make_backend_request(Options const& options, LaunchMode mode) -> BackendRequest {
  auto name = std::string(option_value(options, "backend"));
  if (name.empty() && !mode.strict) name = "auto";
  auto const gpu_name = option_value(options, "gpu");
  auto const gpu      = gpu_name == "integrated"       ? graphics::gpu_preference::integrated
                      : gpu_name == "high_performance" ? graphics::gpu_preference::high_performance
                                                       : graphics::gpu_preference::automatic;
  return {std::move(name), mode.strict, option_flag(options, "vsync", true), mode.offscreen, gpu};
}

[[nodiscard]] inline auto make_hdr_mode(Options const& options) -> graphics::hdr_mode {
  auto v = option_value(options, "hdr_mode");
  return v == "auto" ? graphics::hdr_mode::automatic : v == "on" ? graphics::hdr_mode::on : graphics::hdr_mode::off;
}

[[nodiscard]] inline auto make_present_config(Options const& options) -> graphics::PresentConfig {
  graphics::PresentConfig cfg{};
  auto&                   h = cfg.hdr;
  h.mode                    = make_hdr_mode(options);
  auto style                = ranges::find(hdr_styles, option_value(options, "hdr_style"));
  if (style != std::end(hdr_styles)) h.style = static_cast<graphics::hdr_style>(style - hdr_styles.begin());
  auto number = [&](unsigned i) {
    auto setting = light_settings[i];
    return static_cast<float>(light_value(setting, option_value(options, setting.key))
                                .value_or(light_value(setting, setting.initial).value_or(0)));
  };
  h.black_nits       = parse_black_nits(option_value(options, "hdr_black_nits")).value_or(-1.f);
  h.display_id       = option_value(options, "hdr_display_id");
  h.paper_white_nits = number(0);
  h.peak_nits        = number(1);
  h.boost            = number(2) / 100;
  h.saturation       = number(3) / 100;
  h.ui_nits          = number(4);
  auto const filter  = option_value(options, "filter");
  if (filter == "integer_nearest") cfg.filter = graphics::present_filter::integer_nearest;
  else if (filter == "easu") cfg.filter = graphics::present_filter::easu;
  else if (filter == "compat_bilinear") cfg.filter = graphics::present_filter::compat_bilinear;
  else if (filter == "bicubic_lanczos") cfg.filter = graphics::present_filter::bicubic_lanczos;
  cfg.high_refresh  = option_flag(options, "high_refresh", true);
  cfg.separate_text = option_flag(options, "separate_text", true);
  cfg.subpixel      = option_flag(options, "subpixel", true);
  cfg.enable_cas    = option_flag(options, "cas", false);
  if (option_flag(options, "fxaa", false)) cfg.aa = graphics::present_aa::fxaa;
  if (auto p = parse_percent(option_value(options, "cas_sharpness")))
    cfg.cas_sharpness = static_cast<float>(*p) / 100.f;
  if (auto p = parse_percent(option_value(options, "fxaa_strength")))
    cfg.fxaa_strength = static_cast<float>(*p) / 100.f;
  return cfg;
}

[[nodiscard]] inline auto make_sprite_filter(Options const& options) -> graphics::sprite_filter {
  auto const mode = option_value(options, "sprite_filter");
  if (mode == "bicubic") return graphics::sprite_filter::bicubic;
  if (mode == "sharp") return graphics::sprite_filter::sharp;
  if (mode == "point") return graphics::sprite_filter::point;
  return graphics::sprite_filter::linear;
}

enum class VisualPreset : std::uint8_t { balanced, crisp, hd_smooth, pixel_art, classic, custom };

namespace detail {
struct Quality {
  std::string_view   sprite, filter;
  // A disabled effect is reset to its default strength on application.
  std::optional<int> fxaa, cas;
  bool               subpixel{true}, separate_text{true};
};

inline constexpr auto presets = std::to_array<Quality>({
  {"bicubic", "sharp_bilinear", {}, {}},
  {"sharp", "sharp_bilinear", {}, 45},
  {"bicubic", "sharp_bilinear", {}, 35},
  {"point", "integer_nearest", {}, {}, false, false},
  {"linear", "compat_bilinear", {}, {}, false, false}
});
static_assert(std::size(presets) == std::to_underlying(VisualPreset::custom));
}  // namespace detail

[[nodiscard]] inline auto match_visual_preset(Options const& options) noexcept -> VisualPreset {
  auto const sprite = option_value(options, "sprite_filter");
  auto const filter = option_value(options, "filter");
  for (std::size_t i = 0; i < std::size(detail::presets); ++i) {
    auto const& q = detail::presets[i];
    if (
      sprite == q.sprite
      && filter == q.filter
      && option_flag(options, "subpixel", true) == q.subpixel
      && option_flag(options, "separate_text", true) == q.separate_text
      && option_value(options, "fxaa") == (q.fxaa ? "1" : "0")
      && option_value(options, "cas") == (q.cas ? "1" : "0")
      && (!q.fxaa || parse_percent(option_value(options, "fxaa_strength")) == q.fxaa)
      && (!q.cas || parse_percent(option_value(options, "cas_sharpness")) == q.cas)
    )
      return static_cast<VisualPreset>(i);
  }
  return VisualPreset::custom;
}

inline auto apply_visual_preset(Options& options, VisualPreset preset) -> void {
  if (preset >= VisualPreset::custom) return;
  auto const& q            = detail::presets[std::to_underlying(preset)];
  options["sprite_filter"] = q.sprite;
  options["filter"]        = q.filter;
  options["separate_text"] = q.separate_text ? "1" : "0";
  options["subpixel"]      = q.subpixel ? "1" : "0";
  options["fxaa"]          = q.fxaa ? "1" : "0";
  options["fxaa_strength"] = std::to_string(q.fxaa.value_or(100));
  options["cas"]           = q.cas ? "1" : "0";
  options["cas_sharpness"] = std::to_string(q.cas.value_or(50));
}
}  // namespace engine::presentation
