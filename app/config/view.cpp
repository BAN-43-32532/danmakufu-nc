module dnc.config.view;
import std;
import dnc.vendor.imgui;
import dnc.engine.graphics.imgui_host;

namespace desktop {
namespace visual = engine::presentation;

namespace {
constexpr std::array       languages{"English", "简体中文", "日本語"};
constexpr std::array       sizes{"640 x 480", "800 x 600", "960 x 720", "1280 x 960", "1600 x 1200", "1920 x 1440"};
constexpr std::string_view gpus[]{"auto", "high_performance", "integrated"};
constexpr std::string_view sampling[]{"linear", "sharp", "point"};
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
  field(label(labels::device[3]));
  draft.size_window = static_cast<int>(
    select("##size", static_cast<unsigned>(draft.size_window), sizes.size(), [](auto i) { return sizes[i]; })
  );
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

void View::effect(labels::Text const& text, char const* key, char const* strength) {
  auto offset = gui::GetCursorPosX() + gui::GetContentRegionAvail().x * .43f;
  flag(text, key);
  gui::SameLine(offset);
  gui::SetNextItemWidth(-62 * scale);
  gui::BeginDisabled(draft.graphics.at(key) != "1");
  auto& value   = draft.graphics.at(strength);
  int   percent = visual::parse_percent(value).value_or(0);
  gui::PushID(key);
  if (gui::SliderInt("##strength", &percent, 0, 100, "", ImGuiSliderFlags_NoInput)) value = std::to_string(percent);
  gui::PopID();
  gui::EndDisabled();
  gui::SameLine();
  gui::Text("%d%%", percent);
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

auto View::draw() -> Action {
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
  popup_open   = gui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
  gui::End();
  return command == Action::none ? action : command;
}
}  // namespace desktop
