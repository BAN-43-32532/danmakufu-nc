module dnc.config.view;
import std;
import dnc.config.platform;
import dnc.vendor.imgui;
import dnc.engine.graphics.imgui_host;

namespace desktop {
namespace visual = engine::presentation;

namespace {
constexpr std::array       languages{"English", "简体中文", "日本語"};
constexpr std::string_view gpus[]{"auto", "high_performance", "integrated"};
constexpr std::string_view sampling[]{"linear", "sharp", "point", "bicubic"};
constexpr std::string_view filters[]{"sharp_bilinear", "integer_nearest", "easu", "bicubic_lanczos", "compat_bilinear"};
static_assert(std::size(labels::actions) == engine::input::defaults.size());

using engine::imgui::color;

auto rect() -> View::Rect {
  auto const min = gui::GetItemRectMin();
  auto const max = gui::GetItemRectMax();
  return {min.x, min.y, max.x, max.y};
}

auto select(
  char const*           id,
  std::size_t           current,
  std::size_t           count,
  auto                  name,
  std::span<bool const> enabled = {},
  char const*           preview = nullptr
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
  gui::PushStyleColor(ImGuiCol_Button, color(palette.accent));
  gui::PushStyleColor(ImGuiCol_ButtonHovered, color(palette.accent));
  gui::PushStyleColor(ImGuiCol_ButtonActive, color(palette.accent));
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

void View::style(model::ThemeMode mode, float dpi) {
  scale   = dpi;
  palette = model::palette_for(mode);
  engine::imgui::apply_theme(mode, dpi);
}

void View::group(labels::Text const& heading) const {
  gui::BeginChild(
    heading[0].data(),
    {0, 0},
    ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
    ImGuiWindowFlags_NoScrollbar
  );
  gui::TextColored(color(palette.accent), "%s", label(heading));
  gui::Separator();
}

void View::end_group() const { gui::EndChild(); }

void View::field(char const* text, char const* preview) const {
  auto const width  = gui::GetContentRegionAvail().x;
  auto       column = width * .43f;
  if (preview) {
    auto const& style  = gui::GetStyle();
    auto const  needed = gui::CalcTextSize(preview).x + 2 * style.FramePadding.x + gui::GetFrameHeight() + 1;
    column             = std::max(gui::CalcTextSize(text).x + style.ItemSpacing.x, std::min(column, width - needed));
  }
  auto const offset = gui::GetCursorPosX() + column;
  gui::AlignTextToFramePadding();
  gui::TextUnformatted(text);
  gui::SameLine(offset);
  gui::SetNextItemWidth(-1);
}

void View::device() {
  group(labels::display);
  field(label(labels::device[0]));
  gui::RadioButton(label(labels::device[2]), &draft.mode_screen, 1);
  gui::SameLine(0, 26 * scale);
  gui::RadioButton(label(labels::device[1]), &draft.mode_screen, 0);
  gui::BeginDisabled(!draft.mode_screen);
  auto& value = draft.graphics.at("window_size");
  auto  saved = visual::parse_window_size(value).value_or(
    visual::resolve_window_extent({logical.width, logical.height, draft.size_window})
  );
  auto sizes     = visual::window_size_presets(logical.width, logical.height);
  auto effective = visual::fit_window(saved, display_bounds, sizes);
  if (!std::ranges::contains(sizes, saved)) sizes.push_back(saved);
  auto current   = std::size_t(std::ranges::find(sizes, saved) - sizes.begin());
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
  field(label(labels::device[4]));
  draft.fps_type =
    static_cast<int>(select("##rate", static_cast<unsigned>(draft.fps_type), std::size(labels::rates), [&](auto i) {
    return label(labels::rates[i]);
  }));
  end_group();
  group(labels::device[6]);
  flag(labels::device[7], "mute");
  end_group();
}

void View::choice(char const* id, std::span<labels::Text const> items, std::span<std::string_view const> values) {
  auto& value   = draft.graphics.at(id);
  auto  current = static_cast<std::size_t>(std::ranges::find(values, value) - values.begin());
  gui::PushID(id);
  auto next = select("##choice", current, values.size(), [&](auto i) { return label(items[i]); });
  if (next != current) value = values[next];
  gui::PopID();
}

void View::flag(labels::Text const& text, char const* key) {
  auto& value = draft.graphics.at(key);
  bool  on    = value == "1";
  if (gui::Checkbox(label(text), &on)) value = on ? "1" : "0";
}

void View::number(char const* key, int n, int low, int high, char const* unit) {
  auto& value       = draft.graphics.at(key);
  float input_width = std::ceil(gui::CalcTextSize("00000").x + 2 * gui::GetStyle().FramePadding.x);
  float reserved    = input_width + gui::CalcTextSize("nit").x + 2 * gui::GetStyle().ItemSpacing.x + 2;
  gui::PushID(key);
  gui::SetNextItemWidth(-reserved);
  if (gui::SliderInt("##slider", &n, low, high, "", ImGuiSliderFlags_AlwaysClamp)) value = std::to_string(n);
  auto& items = calibrating ? calibration_rects : number_rects;
  items.push_back(rect());
  gui::SameLine();
  gui::SetNextItemWidth(input_width);
  // InputInt commits on focus loss. Enter also pins a typed value equal to the automatic reading.
  int  typed = n;
  bool enter =
    gui::InputInt("##number", &typed, 0, 0, ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
  if (enter || typed != n) value = std::to_string(std::clamp(typed, low, high));
  items.push_back(rect());
  gui::SameLine();
  gui::TextUnformatted(unit);
  items.push_back(rect());
  gui::PopID();
}

void View::effect(labels::Text const& text, char const* key, char const* strength) {
  auto offset = gui::GetCursorPosX() + gui::GetContentRegionAvail().x * .43f;
  flag(text, key);
  gui::SameLine(offset);
  gui::BeginDisabled(draft.graphics.at(key) != "1");
  number(strength, visual::parse_percent(draft.graphics.at(strength)).value_or(0), 0, 100, "%");
  gui::EndDisabled();
}

void View::graphics() {
  group(labels::graphics[0]);
  constexpr std::string_view ids[]{"auto", "d3d12", "d3d11", "vulkan"};
  std::array                 names{label(labels::automatic), "D3D12", "D3D11", "Vulkan"};
  auto                       fallback = [&](char const* saved, char const* target) {
    return std::vformat(label(labels::unavailable_fallback), std::make_format_args(saved, target));
  };
  std::array<bool, 4>                          enabled{true};
  std::array<engine::config::Choice const*, 4> devices{};
  for (auto const& item: backends) {
    if (!item.available) continue;
    for (std::size_t i = 0; i < names.size(); ++i) {
      if (!std::ranges::equal(item.name, ids[i])) continue;
      enabled[i] = true;
      devices[i] = &item;
    }
  }
  auto&      backend   = draft.graphics.at("backend");
  auto const current   = static_cast<std::size_t>(labels::index(ids, backend));
  auto       effective = current;
  if (!enabled[current]) {
    auto first      = std::ranges::find(enabled.begin() + 1, enabled.end(), true);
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
    return label(i == 0 && !available[1] && !available[2] ? labels::cpu_rendering : labels::gpu[i]);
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
  effect(labels::fxaa, "fxaa", "fxaa_strength");
  effect(labels::graphics[7], "cas", "cas_sharpness");
  end_group();
  group(labels::hdr_title);
  field("HDR");
  choice("hdr_mode", labels::hdr_modes, visual::hdr_modes);
  if (draft.graphics.at("hdr_mode") == "on" && !display.hdr_active) gui::TextWrapped("%s", label(labels::hdr_fallback));
  gui::TextWrapped(
    "HDR %s   %s",
    label(labels::hdr_modes[display.hdr_active ? 2 : 0]),
    active_hdr == engine::graphics::hdr_output::scrgb      ? "scRGB"
    : active_hdr == engine::graphics::hdr_output::hdr10_pq ? "HDR10"
                                                           : "SDR"
  );
  balance_controls();
  if (gui::Button(label(labels::detect))) detect_display();
  gui::SameLine();
  if (gui::Button(label(labels::calibrate))) open_calibration = true;
  end_group();
}

void View::detect_display() {
  if (window_handle) display = engine::graphics::query_display_hdr(window_handle);
  draft.graphics["hdr_paper_white"] = std::to_string(std::lround(std::clamp(display.sdr_white_nits, 80.f, 500.f)));
  draft.graphics["hdr_peak_nits"]   = std::to_string(std::lround(std::clamp(display.max_nits, 250.f, 4000.f)));
}

auto View::ui_nits() const -> float { return visual::make_present_config(draft.graphics).hdr.ui_nits; }

void View::balance_controls() {
  field(label(labels::hdr_style));
  choice("hdr_style", labels::hdr_styles, visual::hdr_styles);
  if (calibrating) calibration_rects.push_back(rect());
  auto h = engine::graphics::resolve_hdr(visual::make_present_config(draft.graphics).hdr, display);
  for (std::size_t i = 0; i < std::size(visual::light_settings); ++i) {
    auto  setting = visual::light_settings[i];
    auto& value   = draft.graphics.at(setting.key);
    int   n = visual::light_value(setting, value).value_or(int(std::lround(i == 0 ? h.paper_white_nits : h.peak_nits)));
    std::string title = label(labels::light_labels[i]);
    if (value == "auto") title += std::format(" ({})", label(labels::automatic));
    if (gui::CalcTextSize(title.c_str()).x + gui::GetStyle().ItemSpacing.x > gui::GetContentRegionAvail().x * .43f)
      gui::TextUnformatted(title.c_str());
    else field(title.c_str());
    gui::BeginDisabled(
      i == 2
      && (h.style == engine::graphics::hdr_style::accurate || h.style == engine::graphics::hdr_style::cinema_soft)
    );
    number(setting.key, n, setting.min, setting.max, i == 2 || i == 3 ? "%" : "nit");
    gui::EndDisabled();
  }
  if (gui::Button(label(labels::automatic))) {
    draft.graphics["hdr_paper_white"] = "auto";
    draft.graphics["hdr_peak_nits"]   = "auto";
  }
  if (calibrating) calibration_rects.push_back(rect());
  gui::SameLine();
  auto paper = std::lround(display.sdr_white_nits), peak = std::lround(display.max_nits);
  auto hint = std::vformat(label(labels::anchors), std::make_format_args(paper, peak));
  gui::TextWrapped("%s", hint.c_str());
  if (calibrating) calibration_rects.push_back(rect());
  auto manual = visual::light_value(visual::light_settings[1], draft.graphics.at("hdr_peak_nits"));
  if (manual && display.hdr_active && float(*manual) > display.max_nits) {
    auto warning = std::vformat(label(labels::clipping), std::make_format_args(peak));
    gui::PushStyleColor(ImGuiCol_Text, color(palette.accent));
    gui::TextWrapped("%s", warning.c_str());
    gui::PopStyleColor();
  }
}

auto View::render_preview(visual::Output& output) -> bool {
  namespace gfx = engine::graphics;
  return output.visit([&](auto& gpu) {
    if (!scene.generation) {
      auto source      = gpu.create_render_target({768, 168, false, 1, gfx::pixel_format::rgba16_float});
      auto destination = gpu.create_render_target({768, 168, false, 1, gfx::pixel_format::rgba16_float});
      if (!source || !destination) return false;
      scene          = *source;
      preview_target = *destination;
      auto texture   = gpu.render_target_texture(preview_target);
      if (!texture) return false;
      encoded   = *texture;
      auto mask = icon_mask();
      if (mask.empty()) return false;
      auto image = gpu.create_texture(256, 256, gfx::pixel_format::r8_unorm, std::as_bytes(std::span(mask)));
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
    for (unsigned i = 0; i < 3; ++i)
      logos.instances.push_back(
        {.x = 56 + 256 * float(i), .y = 12, .w = 144, .h = 144, .mode = gfx::sprite_mode::texture}
      );
    gfx::PresentConfig config;
    config.hdr                    = gfx::resolve_hdr(visual::make_present_config(draft.graphics).hdr, display);
    config.output_override        = active_hdr;
    config.calibration_white_nits = display.sdr_white_nits;
    frame.presents.push_back({scene, preview_target, config});
    return bool(gpu.submit(frame));
  });
}

void View::calibration(visual::Output* output) {
  calibration_rects.clear();
  if (std::exchange(open_calibration, false)) gui::OpenPopup("##calibration");
  if (!gui::IsPopupOpen("##calibration")) return;
  auto   screen = gui::GetIO().DisplaySize;
  ImVec2 size{std::min(screen.x - 16 * scale, 820 * scale), std::min(screen.y - 16 * scale, 620 * scale)};
  gui::SetNextWindowPos({(screen.x - size.x) / 2, (screen.y - size.y) / 2});
  gui::SetNextWindowSize(size);
  if (!gui::BeginPopupModal(
        "##calibration",
        nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
      ))
    return;
  calibrating = true;
  gui::TextColored(color(palette.accent), "%s", label(labels::hdr_title));
  gui::SameLine();
  gui::TextUnformatted(
    active_hdr == engine::graphics::hdr_output::scrgb      ? "scRGB"
    : active_hdr == engine::graphics::hdr_output::hdr10_pq ? "HDR10"
                                                           : "SDR"
  );
  auto& spacing          = gui::GetStyle().ItemSpacing.y;
  auto  original_spacing = spacing;
  spacing                = std::min(spacing, (size.y < 580 * scale ? 2.f : 6.f) * scale);
  if (gui::BeginChild("##balance", {0, -gui::GetFrameHeightWithSpacing()})) {
    auto  area = gui::GetContentRegionAvail();
    float available =
      area.y - gui::CalcTextSize("A").y - gui::GetStyle().ItemSpacing.y - 9 * gui::GetFrameHeightWithSpacing();
    float image_width = std::min(area.x, std::max(96 * scale, available) * 768 / 168);
    float left        = gui::GetCursorPosX() + (area.x - image_width) / 2;
    for (unsigned i = 0; i < 3; ++i) {
      auto  title_text = label(labels::cards[i]);
      float x          = left + image_width * (float(i) + .5f) / 3 - gui::CalcTextSize(title_text).x / 2;
      if (i) gui::SameLine(x);
      else gui::SetCursorPosX(x);
      gui::TextUnformatted(title_text);
      calibration_rects.push_back(rect());
    }
    if (output && !preview_failed) {
      preview_failed = !render_preview(*output);
      if (!preview_failed) {
        gui::SetCursorPosX(left);
        gui::Image(std::bit_cast<ImTextureID>(encoded), {image_width, image_width * 168 / 768});
        calibration_rects.push_back(rect());
      }
    }
    gui::TextWrapped(
      "%s", label(active_hdr == engine::graphics::hdr_output::sdr ? labels::sdr_preview : labels::calibration_guide)
    );
    calibration_rects.push_back(rect());
    balance_controls();
  }
  gui::EndChild();
  spacing = original_spacing;
  if (gui::Button(label(labels::close_panel), {114 * scale, 0})) gui::CloseCurrentPopup();
  calibration_rects.push_back(rect());
  calibrating = false;
  gui::EndPopup();
}

void View::advance() noexcept {
  if (capture) *capture = (*capture + 1) % draft.keys.size();
}

void View::keys() {
  group(labels::tabs[2]);
  field(label(labels::pad));
  gui::BeginDisabled(pads.empty());
  auto index = static_cast<unsigned>(draft.pad_index);
  if (pads.empty()) gui::Button(label(labels::no_pad), {-1, 0});
  else {
    std::array<bool, engine::input::max_pads> connected{};
    for (std::size_t i = 0; i < pads.size(); ++i) connected[i] = !pads[i].empty();
    auto next = select("##pad", index, pads.size(), [&](auto i) {
      return connected[i] ? pads[i].c_str() : label(labels::no_pad);
    }, connected);
    if (next != index) draft.pad_index = static_cast<int>(next);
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
      gui::Text("%d / %d", draft.pad_index + 1, key.get_pad_button());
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
  flag(labels::options[3], "auto_update");
  flag(labels::options[4], "disable_ime");
  field(label(labels::maintenance[0]));
  choice("script_codepage", labels::pages, labels::encodings);
  end_group();
  group(labels::maintenance[1]);
  gui::BeginDisabled(busy);
  if (gui::Button(label(labels::maintenance[2]))) action = Action::compile;
  gui::SameLine();
  if (gui::Button(label(labels::maintenance[3]))) action = Action::clear;
  gui::EndDisabled();
  if (busy) gui::TextUnformatted(label(labels::maintenance[4]));
  else if (!result.status[language()].empty()) gui::TextWrapped("%s", result.status[language()].c_str());
  end_group();
  gui::Indent(20 * scale);
  gui::TextUnformatted(label(labels::downloads));
  gui::SameLine();
  if (gui::TextLink("lenen.vip/dnc")) action = Action::download;
  gui::SameLine(0, 20 * scale);
  if (gui::TextLink(label(labels::github))) action = Action::releases;
  gui::Unindent(20 * scale);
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
  auto const  lang_w     = combo + std::ranges::max(languages | std::views::transform(text_width));
  float       theme_w{};
  for (auto const& option: labels::themes)
    for (auto word: option) theme_w = std::max(theme_w, combo + text_width(word.data()));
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
    + gui::GetFrameHeightWithSpacing() * float(layout.rows)
    + (error ? gui::CalcTextSize(label(*error), nullptr, false, width).y + gui::GetStyle().ItemSpacing.y : 0);
  Action action{};
  gui::PushStyleColor(ImGuiCol_ChildBg, color(palette.window_bg));
  bool visible = gui::BeginChild(labels::tabs[std::to_underlying(tab)][0].data(), {0, -footer_height});
  gui::PopStyleColor();
  if (visible) {
    gui::PushID(static_cast<int>(tab));
    switch (tab) {
    case ConfigTab::device  : device(); break;
    case ConfigTab::graphics: graphics(); break;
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
