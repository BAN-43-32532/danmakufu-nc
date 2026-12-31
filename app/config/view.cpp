module dnc.config.view;
import std;
import dnc.engine.graphics.backend;
import dnc.engine.platform.process;
import dnc.vendor.imgui;
import dnc.engine.graphics.imgui_host;

namespace ranges = std::ranges;
namespace views = std::views;

namespace desktop {
namespace visual = engine::presentation;
namespace gfx    = engine::graphics;

namespace {
auto automatic_brightness(gfx::HdrConfig const& h) -> bool {
  return h.black_nits < 0 && h.peak_nits == 0 && h.paper_white_nits == 0 && h.ui_nits == 0;
}

constexpr std::array languages{"English", "简体中文", "日本語"};
constexpr auto       gpus     = std::to_array<std::string_view>({"auto", "high_performance", "integrated"});
constexpr auto       sampling = std::to_array<std::string_view>({"linear", "sharp", "point", "bicubic"});
constexpr auto       filters =
  std::to_array<std::string_view>({"sharp_bilinear", "integer_nearest", "easu", "bicubic_lanczos", "compat_bilinear"});
static_assert(std::size(labels::actions) == engine::input::defaults.size());

using engine::imgui::color;

auto rect() -> View::Rect {
  auto const min = gui::GetItemRectMin();
  auto const max = gui::GetItemRectMax();
  return {min.x, min.y, max.x, max.y};
}

auto help_marker(char const* text) -> void {
  if (!text || !*text) return;
  auto const wrap = ranges::min(gui::GetFontSize() * 26.f, gui::GetIO().DisplaySize.x * .6f);
  gui::SameLine(0, gui::GetStyle().ItemInnerSpacing.x);
  gui::TextDisabled("(?)");
  if (gui::BeginItemTooltip()) {
    gui::PushTextWrapPos(wrap);
    gui::TextUnformatted(text);
    gui::PopTextWrapPos();
    gui::EndTooltip();
  }
}

template<class Enabled = std::span<bool const>>
auto select(
  char const*    id,
  std::size_t    current,
  std::size_t    count,
  auto           name,
  Enabled const& enabled = {},
  char const*    preview = nullptr
) -> std::size_t {
  if (gui::BeginCombo(id, preview ? preview : current < count ? name(current) : "-")) {
    for (std::size_t i = 0; i < count; ++i) {
      gui::PushID(static_cast<int>(i));
      gui::BeginDisabled(!enabled.empty() && !enabled[i]);
      if (gui::Selectable(name(i), i == current)) current = i;
      if (i == current) gui::SetItemDefaultFocus();
      gui::EndDisabled();
      gui::PopID();
    }
    gui::EndCombo();
  }
  return current;
}

auto primary_button(char const* text, ImVec2 size, model::ThemePalette const& palette) -> bool {
  // BeginDisabled already dims text. Avoid fading the inverted accent on top of it.
  if (gui::GetStyle().Alpha < 1.f) return gui::Button(text, size);
  auto const accent     = color(palette.accent);
  auto const text_color = color(palette.accent_text);
  auto       shade      = [&](float t) {
    return ImVec4{
      std::lerp(accent.x, text_color.x, t),
      std::lerp(accent.y, text_color.y, t),
      std::lerp(accent.z, text_color.z, t),
      1
    };
  };
  gui::PushStyleColor(ImGuiCol_Button, accent);
  gui::PushStyleColor(ImGuiCol_ButtonHovered, shade(.09f));
  gui::PushStyleColor(ImGuiCol_ButtonActive, shade(.18f));
  gui::PushStyleColor(ImGuiCol_Text, color(palette.accent_text));
  bool pressed = gui::Button(text, size);
  gui::PopStyleColor(4);
  return pressed;
}
}  // namespace

auto View::language() const -> std::size_t {
  return static_cast<std::size_t>(labels::index(labels::languages, draft.graphics.at("ui_language")));
}

auto View::label(labels::Text const& text) const -> char const* { return text[language()].data(); }

auto View::title() const -> char const* { return label(labels::title); }

auto View::style(model::ThemeMode mode, float dpi) -> void {
  scale   = dpi;
  palette = model::palette_for(mode);
  engine::imgui::apply_theme(mode, dpi);
}

auto View::group(labels::Text const& heading) const -> void {
  gui::BeginChild(
    heading[0].data(),
    {0, 0},
    ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
    ImGuiWindowFlags_NoScrollbar
  );
  gui::TextColored(color(palette.accent), "%s", label(heading));
  gui::Separator();
}

auto View::end_group() const -> void { gui::EndChild(); }

auto View::field(char const* text, char const* preview, char const* help) const -> void {
  auto const  width  = gui::GetContentRegionAvail().x;
  auto const& style  = gui::GetStyle();
  auto        column = width * .43f;
  if (preview) {
    auto const help_w = help && *help ? style.ItemInnerSpacing.x + gui::CalcTextSize("(?)").x : 0.f;
    auto const needed = gui::CalcTextSize(preview).x + 2 * style.FramePadding.x + gui::GetFrameHeight() + 1;
    column            = ranges::max(
      gui::CalcTextSize(text).x + help_w + style.ItemSpacing.x, ranges::min(column, width - needed)
    );
  }
  auto const offset = gui::GetCursorPosX() + column;
  gui::AlignTextToFramePadding();
  gui::TextUnformatted(text);
  help_marker(help);
  gui::SameLine(offset);
  gui::SetNextItemWidth(-1);
}

auto View::device() -> void {
  // Fit all three groups above the footer at the default window size.
  auto&      style   = gui::GetStyle();
  auto const spacing = std::exchange(style.ItemSpacing.y, 6.f * scale);
  auto const padding = std::exchange(style.WindowPadding.y, 10.f * scale);
  group(labels::display);
  field(label(labels::device[0]));
  gui::RadioButton(label(labels::device[2]), &draft.mode_screen, 1);
  gui::SameLine(0, 26 * scale);
  gui::RadioButton(label(labels::device[1]), &draft.mode_screen, 0);
  gui::BeginDisabled(!draft.mode_screen);
  auto&      value = draft.graphics.at("window_size");
  auto const default_size =
    !custom_sizes.empty() && draft.size_window >= 0 && std::cmp_less(draft.size_window, custom_sizes.size())
      ? custom_sizes[static_cast<std::size_t>(draft.size_window)]
      : visual::resolve_window_extent({logical.width, logical.height, draft.size_window});
  auto saved = visual::parse_window_size(value).value_or(default_size);
  auto sizes = visual::window_size_presets(logical.width, logical.height);
  sizes.append_range(custom_sizes);
  sizes.push_back(saved);
  ranges::sort(sizes, {}, [](auto size) { return std::pair{size.width, size.height}; });
  sizes.erase(ranges::unique(sizes).begin(), sizes.end());
  window_enabled.resize(sizes.size());
  auto effective = visual::fit_window(saved, display_bounds, sizes);
  auto current   = static_cast<std::size_t>(ranges::find(sizes, saved) - sizes.begin());
  auto size_name = [](visual::WindowExtent extent) { return std::format("{} x {}", extent.width, extent.height); };
  std::vector<std::string> names;
  for (auto size: sizes) {
    window_enabled[names.size()] = size.fits(display_bounds);
    names.push_back(size_name(size));
  }
  window_preview = names[current];
  if (saved != effective) {
    auto fallback  = size_name(effective);
    window_preview = std::vformat(label(labels::unavailable_fallback), std::make_format_args(names[current], fallback));
  }
  field(label(labels::device[3]), window_preview.c_str());
  auto next = select("##size", current, names.size(), [&](auto i) {
    return names[i].c_str();
  }, window_enabled, window_preview.c_str());
  if (next != current) visual::choose_window(logical, sizes[next], draft.size_window, value);
  gui::EndDisabled();
  bool       auto_skip = draft.fps_type == 3;
  auto const column    = gui::GetCursorPosX() + gui::GetContentRegionAvail().x * .43f;
  if (gui::Checkbox(label(labels::device[5]), &auto_skip)) draft.fps_type = auto_skip ? 3 : 0;
  auto_skip_rect = rect();
  help_marker(label(labels::auto_skip_tip));
  gui::SameLine(column);
  flag(labels::high_refresh, "high_refresh");
  high_refresh_rect = rect();
  help_marker(label(labels::high_refresh_tip));
  flag(labels::dynamic_delay, "dynamic_frame_delay");
  help_marker(label(labels::dynamic_delay_tip));
  gui::SameLine(column);
  auto& motion_mode = draft.graphics.at("high_refresh_mode");
  auto  predict     = motion_mode == "experience";
  if (gui::Checkbox(label(labels::experience), &predict)) motion_mode = predict ? "experience" : "strict";
  help_marker(label(labels::prediction_tip));
  end_group();
  group(labels::game_section);
  auto& game_mode = draft.graphics.at("game_mode");
  if (game_mode == "auto") {
    auto const detected_mode = engine::script::effective_game_mode(visual::GameMode::automatic, detected_engine);
    auto const detected_name = std::string_view{label(labels::game_modes[std::to_underlying(detected_mode)])};
    game_mode_preview        = std::vformat(label(labels::auto_detected_format), std::make_format_args(detected_name));
  } else {
    game_mode_preview = label(labels::game_modes[std::to_underlying(visual::parse_game_mode(game_mode))]);
  }
  field(label(labels::game_mode_label), game_mode_preview.c_str());
  {
    auto const cur =
      static_cast<std::size_t>(ranges::find(visual::game_modes, game_mode) - visual::game_modes.begin());
    gui::PushID("game_mode");
    auto const pick = select("##choice", cur, std::size(labels::game_modes), [&](auto i) {
      return label(labels::game_modes[i]);
    }, {}, game_mode_preview.c_str());
    if (pick != cur) game_mode = visual::game_modes[pick];
    gui::PopID();
  }
  game_mode_rect = rect();
  field(label(labels::game_speed));
  {
    auto& speed_value = draft.graphics.at("game_fps");
    auto  current_fps = ranges::max(visual::min_game_fps, visual::parse_game_fps(speed_value));
    gui::BeginDisabled(current_fps == visual::default_game_fps);
    if (gui::Button("60")) {
      speed_value = "60";
      current_fps = visual::default_game_fps;
    }
    gui::EndDisabled();
    game_fps_reset_rect = rect();
    gui::SameLine();
    number("game_fps", current_fps, visual::min_game_fps, visual::max_game_fps, "fps");
  }
  auto& codepage = draft.graphics.at("script_codepage");
  if (codepage == "auto") {
    auto const detected_index = static_cast<std::size_t>(labels::index(labels::encodings, detected_codepage));
    auto const detected_name  = std::string_view{label(labels::page_names[detected_index])};
    codepage_preview          = std::vformat(label(labels::auto_detected_format), std::make_format_args(detected_name));
  } else {
    codepage_preview = label(labels::pages[static_cast<std::size_t>(labels::index(labels::encodings, codepage))]);
  }
  field(label(labels::maintenance[0]), codepage_preview.c_str());
  {
    auto const cur =
      static_cast<std::size_t>(ranges::find(labels::encodings, codepage) - labels::encodings.begin());
    gui::PushID("script_codepage");
    auto const pick = select("##choice", cur, std::size(labels::pages), [&](auto i) {
      return label(labels::pages[i]);
    }, {}, codepage_preview.c_str());
    if (pick != cur) codepage = labels::encodings[pick];
    gui::PopID();
  }
  flag(labels::socd_last_input, "socd_last_input");
  socd_last_input_rect = rect();
  help_marker(label(labels::socd_tip));
  end_group();
  group(labels::device[6]);
  flag(labels::device[7], "mute");
  mute_rect = rect();
  field(label(labels::sample_rate));
  auto&      rate       = draft.graphics.at("audio_sample_rate");
  auto const rate_index = ranges::find(visual::audio_rates, rate) - visual::audio_rates.begin();
  auto const selected =
    select("##audio_rate", static_cast<std::size_t>(rate_index), visual::audio_rates.size(), [&](auto i) {
    return i ? visual::audio_rates[i].data() : label(labels::automatic);
  });
  if (selected < visual::audio_rates.size() && selected != static_cast<std::size_t>(rate_index))
    rate = visual::audio_rates[selected];
  field(label(labels::audio_speed), nullptr, label(labels::audio_speed_tip));
  choice("audio_speed", labels::speed_modes, visual::audio_speeds);
  audio_speed_rect = rect();
  end_group();
  style.WindowPadding.y = padding;
  style.ItemSpacing.y   = spacing;
}

auto View::choice(char const* id, std::span<labels::Text const> items, std::span<std::string_view const> values)
  -> void {
  auto& value   = draft.graphics.at(id);
  auto  current = static_cast<std::size_t>(ranges::find(values, value) - values.begin());
  gui::PushID(id);
  auto next = select("##choice", current, values.size(), [&](auto i) { return label(items[i]); });
  if (next != current) value = values[next];
  gui::PopID();
}

auto View::flag(labels::Text const& text, char const* key) -> void {
  auto& value = draft.graphics.at(key);
  bool  on    = value == "1";
  if (gui::Checkbox(label(text), &on)) value = on ? "1" : "0";
}

auto View::number(char const* key, int n, int low, int high, char const* unit) -> void {
  auto& value       = draft.graphics.at(key);
  float input_width = std::ceil(gui::CalcTextSize("00000").x + 2 * gui::GetStyle().FramePadding.x);
  float reserved    = input_width
                    + ranges::max(gui::CalcTextSize("nit").x, gui::CalcTextSize(unit).x)
                    + 2 * gui::GetStyle().ItemSpacing.x
                    + 2;
  gui::PushID(key);
  gui::SetNextItemWidth(-reserved);
  if (gui::SliderInt("##slider", &n, low, high, "", ImGuiSliderFlags_AlwaysClamp)) value = std::to_string(n);
  auto& items = std::string_view(unit) == "nit" ? calibration_rects : number_rects;
  items.push_back(rect());
  gui::SameLine();
  gui::SetNextItemWidth(input_width);
  // InputInt commits on focus loss. Enter also pins a typed value equal to the automatic reading.
  int  typed = n;
  bool enter =
    gui::InputInt("##number", &typed, 0, 0, ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
  if (enter || typed != n) value = std::to_string(ranges::clamp(typed, low, high));
  items.push_back(rect());
  gui::SameLine();
  gui::TextUnformatted(unit);
  items.push_back(rect());
  gui::PopID();
}

auto View::effect(labels::Text const& text, char const* key, char const* strength, char const* help) -> void {
  auto offset = gui::GetCursorPosX() + gui::GetContentRegionAvail().x * .43f;
  flag(text, key);
  help_marker(help);
  gui::SameLine(offset);
  gui::BeginDisabled(draft.graphics.at(key) != "1");
  number(strength, visual::parse_percent(draft.graphics.at(strength)).value_or(0), 0, 100, "%");
  gui::EndDisabled();
}

auto View::graphics() -> Action {
  group(labels::graphics[0]);
  constexpr auto                      ids = engine::graphics::Backends::names;
  std::array<char const*, ids.size()> names{label(labels::automatic)};
  for (std::size_t i{1}; i < ids.size(); ++i)
    names[i] = ids[i] == "d3d12" ? "D3D12" : ids[i] == "d3d11" ? "D3D11" : ids[i] == "opengl" ? "OpenGL" : "Vulkan";
  auto fallback = [&](char const* saved, char const* target) {
    return std::vformat(label(labels::unavailable_fallback), std::make_format_args(saved, target));
  };
  std::array<bool, ids.size()>                          enabled{true};
  std::array<engine::config::Choice const*, ids.size()> devices{};
  for (auto const& item: backends) {
    if (!item.available) continue;
    for (std::size_t i = 0; i < names.size(); ++i) {
      if (item.name != ids[i]) continue;
      enabled[i] = true;
      devices[i] = &item;
    }
  }
  auto&      backend   = draft.graphics.at("backend");
  auto const current   = static_cast<std::size_t>(labels::index(ids, backend));
  auto       effective = current;
  if (!enabled[current]) {
    auto first      = ranges::find(enabled.begin() + 1, enabled.end(), true);
    effective       = first == enabled.end() ? 0 : static_cast<std::size_t>(first - enabled.begin());
    backend_preview = fallback(names[current], names[effective]);
  } else backend_preview = names[current];
  field(label(labels::graphics[1]), backend_preview.c_str());
  auto next =
    select("##backend", current, names.size(), [&](auto i) { return names[i]; }, enabled, backend_preview.c_str());
  if (next != current) {
    backend   = ids[next];
    effective = next;
  }

  auto const* device = devices[effective];
  std::array  available{true, device && device->high_performance, device && device->integrated};
  auto&       gpu      = draft.graphics.at("gpu");
  auto const  index    = static_cast<std::size_t>(labels::index(gpus, gpu));
  auto        gpu_name = [&](auto i) {
    return label(
      i == 0 && !available[1] && !available[2] ? labels::cpu_rendering : labels::gpu[static_cast<unsigned>(i)]
    );
  };
  if (available[index]) gpu_preview = gpu_name(index);
  else {
    auto const target = available[1]                                             ? gpu_name(1)
                      : available[2]                                             ? gpu_name(2)
                      : language() == std::to_underlying(model::Language::zh_cn) ? " CPU"
                                                                                 : "CPU";
    gpu_preview       = fallback(gpu_name(index), target);
  }
  field(label(labels::gpu_label), gpu_preview.c_str());
  auto selected_gpu = select("##gpu", index, std::size(gpus), gpu_name, available, gpu_preview.c_str());
  if (selected_gpu != index) gpu = gpus[selected_gpu];
  flag(labels::graphics[2], "vsync");
  end_group();
  group(labels::graphics[3]);
  field(label(labels::graphics[4]));
  auto preset = std::to_underlying(visual::match_visual_preset(draft.graphics));
  auto selected =
    select("##preset", preset, std::size(labels::presets), [&](auto i) { return label(labels::presets[i]); });
  if (selected != preset) visual::apply_visual_preset(draft.graphics, static_cast<visual::VisualPreset>(selected));
  field(label(labels::graphics[5]));
  choice("sprite_filter", labels::sampling, sampling);
  field(label(labels::graphics[6]));
  choice("filter", labels::filters, filters);
  flag(labels::subpixel, "subpixel");
  subpixel_rect = rect();
  flag(labels::separate_text, "separate_text");
  separate_text_rect = rect();
  help_marker(label(labels::separate_text_tip));
  effect(labels::fxaa, "fxaa", "fxaa_strength", label(labels::fxaa_tip));
  effect(labels::graphics[7], "cas", "cas_sharpness", label(labels::cas_tip));
  end_group();
  group(labels::hdr_title);
  auto& opts  = draft.graphics;
  auto& mode  = opts.at("hdr_mode");
  auto  m     = static_cast<std::size_t>(labels::index(visual::hdr_modes, mode));
  hdr_preview = label(labels::hdr_modes[m]);
  if (mode == "on" && !can_calibrate())
    hdr_preview = fallback(label(labels::hdr_modes[2]), language() == 1 ? " SDR" : "SDR");
  field(label(labels::hdr_mode_label), hdr_preview.c_str());
  auto pick = select("##hdr", m, std::size(visual::hdr_modes), [&](auto i) {
    return label(labels::hdr_modes[i]);
  }, {}, hdr_preview.c_str());
  if (pick != m) mode = visual::hdr_modes[pick];
  field(label(labels::hdr_style));
  choice("hdr_style", labels::hdr_styles, visual::hdr_styles);
  auto raw = visual::make_present_config(opts).hdr;
  auto h   = gfx::resolve_hdr(raw, display);
  for (unsigned i: {2u, 3u}) {
    auto setting = visual::light_settings[i];
    gui::BeginDisabled(i == 2 && (h.style == gfx::hdr_style::accurate || h.style == gfx::hdr_style::cinema_soft));
    field(label(i == 2 ? labels::hdr_boost_label : labels::hdr_saturation_label));
    number(
      setting.key, visual::light_value(setting, opts.at(setting.key)).value_or(100), setting.min, setting.max, "%"
    );
    gui::EndDisabled();
  }
  bool automatic = automatic_brightness(raw);
  auto peak = std::lround(h.peak_nits), game = std::lround(h.paper_white_nits), ui = std::lround(h.ui_nits);
  if (!can_calibrate()) hdr_status = label(labels::hdr_status_sdr);
  else if (gfx::hdr_display_mismatch(raw, display))
    hdr_status = std::vformat(label(labels::hdr_status_switched), std::make_format_args(peak, game));
  else
    hdr_status = std::vformat(
      label(automatic ? labels::hdr_status_auto : labels::hdr_status_custom),
      std::make_format_args(h.black_nits, peak, game, ui)
    );
  gui::TextUnformatted(label(labels::hdr_calibration_label));
  gui::TextWrapped("%s", hdr_status.c_str());
  gui::BeginDisabled(!can_calibrate());
  bool const calibrate = gui::Button(label(labels::hdr_calibrate_btn));
  gui::EndDisabled();
  gui::SameLine();
  gui::BeginDisabled(automatic && raw.display_id.empty());
  if (gui::Button(label(labels::hdr_reset_auto_btn))) visual::reset_brightness(opts);
  gui::EndDisabled();
  end_group();
  return calibrate ? Action::calibrate : Action::none;
}

auto View::ui_nits() const -> float {
  return gfx::resolve_hdr(visual::make_present_config(draft.graphics).hdr, display).ui_nits;
}

auto View::begin_calibration() -> void {
  calibration_display = display.display_id;
  calibration_step    = 0;
  auto h              = visual::make_present_config(draft.graphics).hdr;
  if (gfx::hdr_display_mismatch(h, display)) visual::reset_brightness(draft.graphics);
  expand_peak_range =
    gfx::resolve_hdr(h, display).peak_nits > static_cast<float>(gfx::default_peak_slider_max(display.max_nits));
}

auto View::pq_control(bool peak) -> void {
  auto& options = draft.graphics;
  auto& value   = options.at(peak ? "hdr_peak_nits" : "hdr_black_nits");
  auto  h       = gfx::resolve_hdr(visual::make_present_config(options).hdr, display);
  int   limit   = gfx::default_peak_slider_max(display.max_nits);
  if (peak && h.peak_nits > static_cast<float>(limit)) expand_peak_range = true;
  float lo       = gfx::nits_to_pq(peak ? 250.f : 0.f);
  float hi       = gfx::nits_to_pq(peak ? (expand_peak_range ? 10000.f : static_cast<float>(limit)) : 2.f);
  auto  position = [&](float n) { return ranges::clamp((gfx::nits_to_pq(n) - lo) / (hi - lo), 0.f, 1.f); };
  float n        = peak ? h.peak_nits : h.black_nits;
  float t        = position(n);
  auto  save     = [&](float f) {
    if (!std::isfinite(f)) return;
    if (peak) {
      auto v = std::lround(ranges::clamp(f, 250.f, 10000.f));
      if (v > limit) expand_peak_range = true;
      value = std::to_string(v);
    } else value = visual::format_black_nits(ranges::clamp(f, 0.f, 2.f));
  };
  field(label(peak ? labels::wizard_peak_label : labels::wizard_black_label));
  calibration_rects.push_back(rect());
  auto const& style       = gui::GetStyle();
  float       input_width = std::ceil(gui::CalcTextSize("00000").x + 2 * style.FramePadding.x);
  gui::SetNextItemWidth(-(input_width + gui::CalcTextSize("nit").x + 2 * style.ItemSpacing.x + 2));
  if (gui::SliderFloat("##pq", &t, 0, 1, "", ImGuiSliderFlags_NoInput)) {
    n = gfx::pq_to_nits(std::lerp(lo, hi, t));
    save(n);
  }
  auto track = rect();
  calibration_rects.push_back(track);
  if (peak) {
    float inset = 2 + style.GrabMinSize / 2;
    float x     = std::lerp(track.min_x + inset, track.max_x - inset, position(display.max_nits));
    gui::GetWindowDrawList()->AddLine(
      {x, track.min_y + 2}, {x, track.max_y - 2}, gui::GetColorU32(ImGuiCol_Text), scale
    );
  }
  gui::SameLine();
  gui::SetNextItemWidth(input_width);
  constexpr auto flags = ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue;
  if (peak) {
    auto typed = static_cast<int>(std::lround(n));
    if (gui::InputInt("##peak", &typed, 0, 0, flags) || typed != std::lround(n)) save(static_cast<float>(typed));
  } else {
    float typed = n;
    if (gui::InputFloat("##black", &typed, 0, 0, "%.2f", flags) || typed != n) save(typed);
  }
  calibration_rects.push_back(rect());
  gui::SameLine();
  gui::TextUnformatted("nit");
  calibration_rects.push_back(rect());
  auto report = std::lround(display.max_nits);
  auto follow = peak ? std::vformat(label(labels::wizard_use_display_peak), std::make_format_args(report))
                     : std::vformat(label(labels::wizard_use_display_black), std::make_format_args(display.min_nits));
  if (gui::Button(follow.c_str())) value = "auto";
  calibration_rects.push_back(rect());
  if (peak) {
    gui::SameLine();
    gui::BeginDisabled(value != "auto" && visual::light_value(visual::light_settings[1], value).value_or(0) > limit);
    gui::Checkbox(label(labels::wizard_expand_range), &expand_peak_range);
    gui::EndDisabled();
    calibration_rects.push_back(rect());
  }
}

auto View::wizard_controls() -> void {
  auto&       options = draft.graphics;
  auto const& io      = gui::GetIO();
  if (can_calibrate() && gui::IsWindowFocused() && !gui::IsAnyItemActive() && !io.WantTextInput) {
    int delta = static_cast<int>(gui::IsKeyPressed(ImGuiKey_RightArrow))
              - static_cast<int>(gui::IsKeyPressed(ImGuiKey_LeftArrow));
    delta    += io.MouseWheel > 0 ? 1 : io.MouseWheel < 0 ? -1 : 0;
    if (delta) {
      auto h = gfx::resolve_hdr(visual::make_present_config(options).hdr, display);
      if (calibration_step == 0) {
        auto n                    = h.black_nits + static_cast<float>(delta) * (io.KeyShift ? .05f : .01f);
        options["hdr_black_nits"] = visual::format_black_nits(ranges::clamp(n, 0.f, 2.f));
      } else if (calibration_step == 1) {
        auto n = std::lround(h.peak_nits) + delta;
        if (!io.KeyCtrl) {
          auto step = std::lround(gfx::pq_to_nits(gfx::nits_to_pq(h.peak_nits) + static_cast<float>(delta) * .004f));
          n         = delta > 0 ? ranges::max(n, step) : ranges::min(n, step);
        }
        options["hdr_peak_nits"] = std::to_string(ranges::clamp(n, 250L, 10000L));
      } else
        options["hdr_paper_white"] =
          std::to_string(ranges::clamp(std::lround(h.paper_white_nits) + delta * (io.KeyCtrl ? 1 : 5), 80L, 500L));
    }
  }
  gui::PushID(static_cast<int>(calibration_step));
  if (calibration_step < 2) pq_control(calibration_step == 1);
  else {
    auto h = gfx::resolve_hdr(visual::make_present_config(options).hdr, display);
    field(label(labels::wizard_paper_label));
    calibration_rects.push_back(rect());
    number("hdr_paper_white", static_cast<int>(std::lround(h.paper_white_nits)), 80, 500, "nit");
    bool follow = options.at("hdr_ui_nits") == "auto";
    gui::BeginDisabled(follow);
    field(label(labels::wizard_ui_label));
    calibration_rects.push_back(rect());
    number("hdr_ui_nits", static_cast<int>(std::lround(h.ui_nits)), 80, 500, "nit");
    gui::EndDisabled();
    auto desktop = std::lround(display.sdr_white_nits);
    auto match   = std::vformat(label(labels::wizard_match_desktop), std::make_format_args(desktop));
    if (gui::Button(match.c_str())) options["hdr_paper_white"] = "auto";
    calibration_rects.push_back(rect());
    gui::SameLine();
    if (gui::Checkbox(label(labels::wizard_ui_follow), &follow))
      options["hdr_ui_nits"] = follow ? "auto" : std::to_string(std::lround(h.ui_nits));
    calibration_rects.push_back(rect());
  }
  gui::PopID();
}

auto View::render_preview(visual::Output& output) -> bool {
  return output.visit([&](auto& gpu) {
    if (!scene.generation) {
      auto source      = gpu.create_render_target({768, 320, false, 1, gfx::pixel_format::rgba16_float});
      auto destination = gpu.create_render_target({768, 320, false, 1, gfx::pixel_format::rgba16_float});
      if (!source || !destination) return false;
      scene          = *source;
      preview_target = *destination;
      auto texture   = gpu.render_target_texture(preview_target);
      if (!texture) return false;
      encoded   = *texture;
      auto mask = model::build_taiji_calibration_mask();
      if (mask.empty()) return false;
      auto image = gpu.create_texture(256, 256, gfx::pixel_format::rgba8_unorm, std::as_bytes(std::span(mask)));
      if (!image) return false;
      sprite = *image;
    }
    gfx::RenderFrame frame;
    auto&            pass = frame.passes.emplace_back();
    pass.target           = scene;
    auto& logos           = pass.sprites.emplace_back();
    logos.texture         = sprite;
    logos.blend           = gfx::blend_mode::opaque;
    logos.sampler         = gfx::sampler_mode::linear_clamp;
    logos.instances.push_back(
      {.x = calibration_step == 2 ? 464.f : 272.f, .y = 48, .w = 224, .h = 224, .mode = gfx::sprite_mode::texture}
    );
    gfx::PresentConfig config;
    config.calibration_step       = static_cast<std::uint8_t>(calibration_step + 1);
    config.hdr                    = gfx::resolve_hdr(visual::make_present_config(draft.graphics).hdr, display);
    config.output_override        = active_hdr;
    config.calibration_white_nits = display.sdr_white_nits;
    frame.presents.push_back({scene, preview_target, config});
    return static_cast<bool>(gpu.submit(frame));
  });
}

auto View::calibration(visual::Output* output) -> void {
  calibration_rects.clear();
  if (std::exchange(open_calibration, false) && can_calibrate()) {
    calibration_backup = draft.graphics;
    begin_calibration();
    gui::OpenPopup("##calibration");
  }
  calibrating = gui::IsPopupOpen("##calibration");
  if (!calibrating) return;
  if (can_calibrate() && !display.display_id.empty() && display.display_id != calibration_display) {
    draft.graphics = calibration_backup;
    begin_calibration();
  }
  auto   screen = gui::GetIO().DisplaySize;
  ImVec2 size{
    ranges::min(screen.x - 16 * scale, 860 * scale), ranges::min(screen.y - 16 * scale, 648 * scale)
  };
  gui::SetNextWindowPos({(screen.x - size.x) / 2, (screen.y - size.y) / 2});
  gui::SetNextWindowSize(size);
  if (!gui::BeginPopupModal(
        "##calibration",
        nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
      ))
    return;
  auto& style       = gui::GetStyle();
  auto  old_spacing = style.ItemSpacing;
  style.ItemSpacing = {8 * scale, (size.y < 580 * scale ? 3 : 7) * scale};
  float width = gui::GetContentRegionAvail().x, left = gui::GetCursorPosX();
  float gap = style.ItemSpacing.x, row = gui::GetFrameHeightWithSpacing();
  auto  record = [&] { calibration_rects.push_back(rect()); };
  gui::TextColored(color(palette.accent), "%s", label(labels::wizard_title));
  record();
  if (!can_calibrate()) {
    gui::TextWrapped("%s", label(labels::wizard_sdr_notice));
    record();
  }
  for (unsigned i = 0; i < 3; ++i) {
    if (i) gui::SameLine();
    auto   text = label(labels::wizard_steps[i]);
    ImVec2 span{std::floor((width - 2 * gap) / 3), 0};
    if (i == calibration_step ? primary_button(text, span, palette) : gui::Button(text, span)) calibration_step = i;
    record();
  }
  gui::TextWrapped(
    "%s",
    label(
      calibration_step == 0   ? labels::wizard_step1_guide
      : calibration_step == 1 ? labels::wizard_step2_guide
                              : labels::wizard_step3_guide
    )
  );
  record();
  auto peak = std::lround(display.max_nits), white = std::lround(display.sdr_white_nits);
  auto report = std::vformat(label(labels::wizard_hardware_info), std::make_format_args(display.min_nits, peak, white));
  float button = std::ceil(
    ranges::max(
      {gui::CalcTextSize(label(labels::main[2])).x,
       gui::CalcTextSize(label(labels::wizard_apply)).x,
       gui::CalcTextSize(label(labels::wizard_prev)).x,
       gui::CalcTextSize(label(labels::wizard_next)).x}
    )
    + style.FramePadding.x * 2
    + 4
  );
  float text_width  = gui::CalcTextSize(report.c_str()).x;
  bool  stacked     = text_width + 3 * button + 4 * gap > width;
  float footer      = row + (stacked ? gui::GetTextLineHeightWithSpacing() : 0);
  auto  end_y       = gui::GetCursorPosY() + gui::GetContentRegionAvail().y;
  float space       = gui::GetContentRegionAvail().y
                    - footer
                    - (calibration_step == 2 ? 3 * row + gui::GetTextLineHeightWithSpacing() : 2 * row)
                    - style.ItemSpacing.y
                    - 4;
  float image_width = std::floor(ranges::min(width, ranges::max(space, 48.f * scale) * 2.4f));
  if (output && !preview_failed) preview_failed = !render_preview(*output);
  if (!preview_failed) {
    gui::SetCursorPosX(left + (width - image_width) / 2);
    gui::Image(output ? std::bit_cast<ImTextureID>(encoded) : ImTextureID{}, {image_width, image_width / 2.4f});
    record();
  }
  if (calibration_step == 2) {
    auto h    = gfx::resolve_hdr(visual::make_present_config(draft.graphics).hdr, display);
    auto game = std::lround(h.paper_white_nits), ui = std::lround(h.ui_nits);
    auto a = std::vformat(label(labels::wizard_step3_left), std::make_format_args(white));
    auto b = std::vformat(label(labels::wizard_step3_right), std::make_format_args(game, ui));
    gui::SetCursorPosX(left + width * .25f - gui::CalcTextSize(a.c_str()).x / 2);
    gui::TextUnformatted(a.c_str());
    record();
    gui::SameLine(left + width * .75f - gui::CalcTextSize(b.c_str()).x / 2);
    gui::TextUnformatted(b.c_str());
    record();
  }
  gui::BeginDisabled(!can_calibrate());
  wizard_controls();
  gui::EndDisabled();
  gui::SetCursorPosY(end_y - footer);
  auto summary = [&] {
    gui::TextColored(style.Colors[ImGuiCol_TextDisabled], "%s", report.c_str());
    record();
  };
  if (stacked) {
    gui::SetCursorPosX(left + (width - text_width) / 2);
    summary();
  }
  bool cancel = gui::Button(label(labels::main[2]), {button, 0}) || gui::IsKeyPressed(ImGuiKey_Escape, false);
  record();
  if (!stacked) {
    gui::SameLine(left + button + gap + (width - 3 * button - gap * 3 - text_width) / 2);
    summary();
  }
  if (calibration_step) {
    gui::SameLine(left + width - 2 * button - gap);
    if (gui::Button(label(labels::wizard_prev), {button, 0})) --calibration_step;
    record();
  }
  gui::SameLine(left + width - button);
  gui::BeginDisabled(calibration_step == 2 && !can_calibrate());
  bool next =
    primary_button(label(calibration_step == 2 ? labels::wizard_apply : labels::wizard_next), {button, 0}, palette);
  record();
  gui::EndDisabled();
  if (cancel || (next && calibration_step == 2 && can_calibrate())) {
    if (cancel) draft.graphics = calibration_backup;
    else
      draft.graphics["hdr_display_id"] =
        automatic_brightness(visual::make_present_config(draft.graphics).hdr) ? "" : display.display_id;
    calibration_backup.clear();
    gui::CloseCurrentPopup();
    calibrating = false;
  } else if (next) ++calibration_step;
  style.ItemSpacing = old_spacing;
  gui::EndPopup();
}

auto View::advance() noexcept -> void {
  if (capture) *capture = (*capture + 1) % draft.keys.size();
}

auto View::keys() -> void {
  group(labels::tabs[2]);
  field(label(labels::pad));
  gui::BeginDisabled(pads.empty());
  if (draft.pad_index < 0) draft.set_pad_index(0);
  auto index = static_cast<unsigned>(draft.pad_index);
  if (pads.empty()) gui::Button(label(labels::no_pad), {-1, 0});
  else {
    std::array<bool, engine::input::max_pads> connected{};
    for (std::size_t i = 0; i < pads.size(); ++i) connected[i] = !pads[i].empty();
    auto next = select("##pad", index, pads.size(), [&](auto i) {
      return connected[i] ? pads[i].c_str() : label(labels::no_pad);
    }, connected);
    if (next != index) draft.set_pad_index(static_cast<int>(next));
  }
  gui::EndDisabled();
  gui::PushStyleColor(ImGuiCol_Text, color(palette.muted_text));
  gui::TextWrapped("%s", label(labels::bind_hint));
  gui::PopStyleColor();
  if (
    gui::BeginTable(
      "bindings", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchSame
    )
  ) {
    for (auto const& col: labels::columns) gui::TableSetupColumn(label(col));
    gui::TableHeadersRow();
    for (std::size_t i = 0; i < draft.keys.size(); ++i) {
      auto const& key = draft.keys[i];
      gui::PushID(static_cast<int>(i));
      gui::TableNextRow();
      gui::TableNextColumn();
      if (gui::Selectable(label(labels::actions[i]), capture == i, ImGuiSelectableFlags_SpanAllColumns)) {
        if (capture == i) capture.reset();
        else capture = i;
      }
      gui::TableNextColumn();
      auto name = model::localized_key_name(key.get_key_code(), static_cast<model::Language>(language()));
      gui::TextUnformatted(name.empty() ? "-" : name.data());
      gui::TableNextColumn();
      gui::Text("%u / %d", static_cast<unsigned>(draft.pad_index) + 1u, key.get_pad_button());
      gui::PopID();
    }
    gui::EndTable();
  }
  end_group();
}

auto View::options() -> Action {
  Action action{};
  group(labels::general);
  gui::Checkbox(label(labels::options[0]), &draft.log_window);
  gui::Checkbox(label(labels::options[1]), &draft.log_file);
  bool hide = !draft.mouse_visible;
  if (gui::Checkbox(label(labels::options[2]), &hide)) draft.mouse_visible = !hide;
  flag(labels::options[4], "disable_ime");
  disable_ime_rect = rect();
  flag(labels::options[5], "pause_on_blur");
  pause_on_blur_rect = rect();
  flag(labels::options[6], "skip_key");
  skip_key_rect = rect();
  end_group();
  group(labels::maintenance[1]);
  gui::BeginDisabled(busy);
  if (gui::Button(label(labels::maintenance[2]))) action = Action::compile;
  gui::SameLine();
  if (gui::Button(label(labels::maintenance[3]))) action = Action::clear;
  gui::EndDisabled();
  if (busy && cache_progress) {
    if (cache_progress->total == 0) gui::TextUnformatted(label(labels::maintenance[5]));
    else {
      auto const ratio = static_cast<float>(cache_progress->done) / static_cast<float>(cache_progress->total);
      auto const text  = std::format("{} / {} ({:.0f}%)", cache_progress->done, cache_progress->total, ratio * 100);
      gui::ProgressBar(ratio, {-1, 0}, text.c_str());
      if (!cache_progress->current_file.empty()) gui::TextWrapped("%s", cache_progress->current_file.c_str());
    }
    if (gui::Button(label(labels::maintenance[6]))) action = Action::cancel_cache;
    cancel_cache_rect = rect();
  } else if (busy) gui::TextUnformatted(label(labels::maintenance[4]));
  else if (!result.status[language()].empty()) gui::TextWrapped("%s", result.status[language()].c_str());
  end_group();
  group(labels::update_section);
  flag(labels::options[3], "auto_update");
  auto_update_rect = rect();
  gui::BeginDisabled(busy || checking_update);
  if (gui::Button(label(labels::check_updates))) action = Action::check_update;
  check_update_rect = rect();
  gui::EndDisabled();
  if (checking_update || !update_status.empty()) {
    gui::SameLine();
    gui::AlignTextToFramePadding();
    gui::TextUnformatted(checking_update ? label(labels::checking_updates) : update_status.c_str());
    update_status_rect = rect();
  } else update_status_rect = {};
  gui::Indent(20 * scale);
  gui::TextUnformatted(label(labels::downloads));
  gui::SameLine();
  if (gui::TextLink(label(labels::github))) action = Action::releases;
  download_links[0] = rect();
  gui::SameLine(0, 20 * scale);
  if (gui::TextLink("lenen.vip/dnc")) action = Action::download;
  download_links[1] = rect();
  gui::Unindent(20 * scale);
  end_group();
  return action;
}

auto View::measure_footer(float width) const -> FooterMetrics {
  auto const& style      = gui::GetStyle();
  auto const  gap        = style.ItemSpacing.x;
  auto const  padding    = 2 * style.FramePadding.x;
  auto        text_width = [](char const* text) { return gui::CalcTextSize(text).x; };
  auto const  button     = 114 * scale;
  auto const  left       = text_width(label(labels::main[0])) + text_width(label(labels::reset)) + 2 * padding + gap;
  auto const  right      = 2 * button + gap;
  auto const  combo      = padding + gui::GetFrameHeight();
  auto const  lang_w     = combo + ranges::max(languages | views::transform(text_width));
  float       theme_w{};
  for (auto const& option: labels::themes)
    for (auto word: option) theme_w = ranges::max(theme_w, combo + text_width(word.data()));
  auto const middle  = text_width(label(labels::main[3]))
                     + text_width(label(labels::theme))
                     + lang_w
                     + theme_w
                     + 2 * style.ItemInnerSpacing.x
                     + gap;
  auto const min_gap = std::ceil(4 * scale);
  auto const room    = width - left - right;
  int const  rows    = room >= middle + 2 * min_gap ? 1 : room >= min_gap ? 2 : 3;
  auto const start   = gui::GetCursorPosX();
  return {rows, lang_w, theme_w, start + left + (room - middle) * .5f, start + width - right, button};
}

auto View::footer(FooterMetrics const& layout) -> Action {
  Action action{};
  auto   lang = language();
  auto   left = [&] {
    gui::BeginDisabled(busy);
    if (gui::Button(label(labels::main[0]))) action = Action::start;
    footer_layout.controls[0] = rect();
    gui::SameLine();
    if (gui::Button(label(labels::reset))) gui::OpenPopup("defaults");
    footer_layout.controls[1] = rect();
    if (gui::BeginPopup("defaults")) {
      if (gui::MenuItem(label(labels::reset_tab))) {
        draft.reset_tab(tab);
        capture.reset();
      }
      if (gui::MenuItem(label(labels::reset_all))) {
        draft.reset_all();
        capture.reset();
      }
      gui::EndPopup();
    }
    gui::EndDisabled();
  };
  auto middle = [&] {
    gui::AlignTextToFramePadding();
    gui::TextUnformatted(label(labels::main[3]));
    gui::SameLine(0, gui::GetStyle().ItemInnerSpacing.x);
    gui::SetNextItemWidth(layout.language_width);
    lang                      = select("##language", language(), languages.size(), [](auto i) { return languages[i]; });
    footer_layout.controls[2] = rect();
    gui::SameLine();
    gui::AlignTextToFramePadding();
    gui::TextUnformatted(label(labels::theme));
    gui::SameLine(0, gui::GetStyle().ItemInnerSpacing.x);
    gui::SetNextItemWidth(layout.theme_width);
    auto theme = static_cast<std::size_t>(labels::index(labels::theme_values, draft.graphics.at("ui_theme")));
    auto next_theme =
      select("##theme", theme, std::size(labels::themes), [&](auto i) { return label(labels::themes[i]); });
    footer_layout.controls[3] = rect();
    if (next_theme != theme) draft.graphics.at("ui_theme") = labels::theme_values[next_theme];
  };

  if (layout.rows == 1) {
    left();
    gui::SameLine(layout.middle_x);
    middle();
  } else {
    middle();
    left();
  }
  if (layout.rows == 3) gui::SetCursorPosX(layout.right_x);
  else gui::SameLine(layout.right_x);
  gui::BeginDisabled(busy);
  if (primary_button(label(labels::main[1]), {layout.button, 0}, palette)) action = Action::save;
  footer_layout.controls[4] = rect();
  gui::SameLine();
  if (gui::Button(label(labels::main[2]), {layout.button, 0})) action = Action::cancel;
  footer_layout.controls[5] = rect();
  if (lang != language()) draft.graphics.at("ui_language") = labels::languages[lang];
  gui::EndDisabled();
  return action;
}

auto View::draw(visual::Output* output) -> Action {
  number_rects.clear();
  gui::SetNextWindowPos({0, 0});
  gui::SetNextWindowSize(gui::GetIO().DisplaySize);
  gui::Begin(
    "##settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
  );
  auto const width     = gui::GetContentRegionAvail().x;
  auto const gap       = gui::GetStyle().ItemSpacing.x;
  float      tab_width = std::floor((width - 3 * gap) / 4);
  for (std::size_t i = 0; i < std::size(labels::tabs); ++i) {
    if (i) gui::SameLine();
    auto const id   = static_cast<ConfigTab>(i);
    auto       name = label(labels::tabs[i]);
    ImVec2     size{tab_width, 38 * scale};
    if (tab == id ? primary_button(name, size, palette) : gui::Button(name, size)) {
      tab = id;
      capture.reset();
    }
  }
  auto const layout  = measure_footer(width);
  footer_layout.rows = layout.rows;
  auto footer_height =
    gui::GetStyle().ItemSpacing.y
    + 1
    + gui::GetFrameHeightWithSpacing() * static_cast<float>(layout.rows)
    + (error ? gui::CalcTextSize(label(*error), nullptr, false, width).y + gui::GetStyle().ItemSpacing.y : 0);
  Action action{};
  gui::PushStyleColor(ImGuiCol_ChildBg, color(palette.window_bg));
  bool visible = gui::BeginChild(labels::tabs[std::to_underlying(tab)][0].data(), {0, -footer_height});
  gui::PopStyleColor();
  if (visible) {
    gui::PushID(static_cast<int>(tab));
    switch (tab) {
    case ConfigTab::device  : device(); break;
    case ConfigTab::graphics: action = graphics(); break;
    case ConfigTab::key     : keys(); break;
    case ConfigTab::option  : action = options(); break;
    }
    gui::PopID();
  }
  gui::EndChild();
  if (error) gui::TextWrapped("%s", label(*error));
  gui::Separator();
  auto command = footer(layout);
  calibration(output);
  popup_open = gui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
  gui::End();
  return command == Action::none ? action : command;
}
}  // namespace desktop
