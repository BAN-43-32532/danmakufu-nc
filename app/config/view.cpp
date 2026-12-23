#include <cstddef>
#include <imgui.h>
import std;
#include "view.hpp"

namespace desktop {
namespace visual = engine::presentation;

namespace {
constexpr std::array       languages{"English", "简体中文", "日本語"};
constexpr std::array       sizes{"640 x 480", "800 x 600", "960 x 720", "1280 x 960", "1600 x 1200", "1920 x 1440"};
constexpr std::string_view gpus[]{"auto", "high_performance", "integrated"};
constexpr std::string_view sampling[]{"linear", "sharp", "point"};
constexpr std::string_view filters[]{"sharp_bilinear", "integer_nearest", "easu", "bicubic_lanczos", "compat_bilinear"};
static_assert(std::size(labels::actions) == engine::input::defaults.size());

auto color(std::uint32_t rgb) noexcept -> ImVec4 {
  return {float(rgb >> 16) / 255.f, float((rgb >> 8) & 255) / 255.f, float(rgb & 255) / 255.f, 1};
}

auto select(char const* id, std::size_t current, std::size_t count, auto name, std::span<bool const> enabled = {})
  -> std::size_t {
  if (ImGui::BeginCombo(id, current < count ? name(current) : "-")) {
    for (std::size_t i = 0; i < count; ++i) {
      ImGui::PushID(static_cast<int>(i));
      ImGui::BeginDisabled(!enabled.empty() && !enabled[i]);
      if (ImGui::Selectable(name(i), i == current)) current = i;
      if (i == current) ImGui::SetItemDefaultFocus();
      ImGui::EndDisabled();
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  return current;
}

auto primary_button(char const* text, ImVec2 size, model::ThemePalette const& palette) -> bool {
  ImGui::PushStyleColor(ImGuiCol_Button, color(palette.accent));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color(palette.accent));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, color(palette.accent));
  ImGui::PushStyleColor(ImGuiCol_Text, color(palette.accent_text));
  bool pressed = ImGui::Button(text, size);
  ImGui::PopStyleColor(4);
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
  ImGuiStyle s;
  if (mode == model::ThemeMode::light) ImGui::StyleColorsLight(&s);
  else ImGui::StyleColorsDark(&s);
  s.WindowPadding = {20, 16};
  s.FramePadding  = {12, 7};
  s.ItemSpacing   = {10, 10};
  s.CellPadding   = {10, 5};
  s.ChildRounding = s.FrameRounding = s.PopupRounding = s.GrabRounding = 2;
  s.WindowBorderSize                                                   = 0;
  s.ChildBorderSize = s.PopupBorderSize = s.FrameBorderSize = 1;
  s.ScaleAllSizes(scale);
  s.FontSizeBase       = 17;
  s.FontScaleDpi       = scale;
  auto& c              = s.Colors;
  c[ImGuiCol_WindowBg] = color(palette.window_bg);
  c[ImGuiCol_ChildBg] = c[ImGuiCol_PopupBg] = color(palette.panel_bg);
  c[ImGuiCol_Text]                          = color(palette.text);
  c[ImGuiCol_TextDisabled]                  = color(palette.muted_text);
  c[ImGuiCol_Border] = c[ImGuiCol_TableBorderLight] = c[ImGuiCol_TableBorderStrong] = c[ImGuiCol_Separator] =
    color(palette.border);
  c[ImGuiCol_TableHeaderBg] = c[ImGuiCol_Button] = c[ImGuiCol_FrameBg] = color(palette.control_bg);
  c[ImGuiCol_HeaderHovered] = c[ImGuiCol_ButtonHovered] = c[ImGuiCol_FrameBgHovered] = color(palette.control_hover);
  c[ImGuiCol_Header] = c[ImGuiCol_HeaderActive] = c[ImGuiCol_ButtonActive] = c[ImGuiCol_FrameBgActive] =
    color(palette.control_active);
  c[ImGuiCol_TextLink] = c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] =
    c[ImGuiCol_NavCursor]                                               = color(palette.accent);
  ImGui::GetStyle()                                                     = s;
}

void View::group(labels::Text const& heading) const {
  ImGui::BeginChild(
    heading[0].data(),
    {0, 0},
    ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
    ImGuiWindowFlags_NoScrollbar
  );
  ImGui::TextColored(color(palette.accent), "%s", label(heading));
  ImGui::Separator();
}

void View::end_group() const { ImGui::EndChild(); }

void View::field(char const* text) const {
  auto offset = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x * .43f;
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(text);
  ImGui::SameLine(offset);
  ImGui::SetNextItemWidth(-1);
}

void View::device() {
  group(labels::display);
  field(label(labels::device[0]));
  ImGui::RadioButton(label(labels::device[2]), &draft.mode_screen, 1);
  ImGui::SameLine(0, 26 * scale);
  ImGui::RadioButton(label(labels::device[1]), &draft.mode_screen, 0);
  ImGui::BeginDisabled(!draft.mode_screen);
  field(label(labels::device[3]));
  draft.size_window = static_cast<int>(
    select("##size", static_cast<unsigned>(draft.size_window), sizes.size(), [](auto i) { return sizes[i]; })
  );
  ImGui::EndDisabled();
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
  ImGui::PushID(id);
  auto next = select("##choice", current, values.size(), [&](auto i) { return label(items[i]); });
  if (next != current) value = values[next];
  ImGui::PopID();
}

void View::flag(labels::Text const& text, char const* key) {
  auto& value = draft.graphics.at(key);
  bool  on    = value == "1";
  if (ImGui::Checkbox(label(text), &on)) value = on ? "1" : "0";
}

void View::effect(labels::Text const& text, char const* key, char const* strength) {
  auto offset = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x * .43f;
  flag(text, key);
  ImGui::SameLine(offset);
  ImGui::SetNextItemWidth(-62 * scale);
  ImGui::BeginDisabled(draft.graphics.at(key) != "1");
  auto& value   = draft.graphics.at(strength);
  int   percent = visual::parse_percent(value).value_or(0);
  ImGui::PushID(key);
  if (ImGui::SliderInt("##strength", &percent, 0, 100, "", ImGuiSliderFlags_NoInput)) value = std::to_string(percent);
  ImGui::PopID();
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::Text("%d%%", percent);
}

void View::graphics() {
  group(labels::graphics[0]);
  field(label(labels::graphics[1]));
  constexpr std::string_view ids[]{"auto", "d3d12", "d3d11", "vulkan"};
  std::array                 names{label(labels::automatic), "D3D12", "D3D11", "Vulkan"};
  std::array<bool, 4>        enabled{};
  for (std::size_t i = 0; i < names.size(); ++i)
    enabled[i] = std::ranges::any_of(backends, [&](auto const& item) {
      return item.available && std::ranges::equal(item.name, ids[i]);
    });
  auto& backend = draft.graphics.at("backend");
  auto  current = static_cast<unsigned>(labels::index(ids, backend));
  auto  next    = select("##backend", current, names.size(), [&](auto i) { return names[i]; }, enabled);
  if (next != current) backend = ids[next];
  field(label(labels::gpu_label));
  choice("gpu", labels::gpu, gpus);
  auto offset = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x * .43f;
  flag(labels::graphics[2], "vsync");
  ImGui::SameLine(offset);
  flag(labels::graphics[3], "gpu_boost");
  end_group();
  group(labels::graphics[4]);
  field(label(labels::graphics[5]));
  auto preset = std::to_underlying(visual::match_visual_preset(draft.graphics));
  auto selected =
    select("##preset", preset, std::size(labels::presets), [&](auto i) { return label(labels::presets[i]); });
  if (selected != preset) visual::apply_visual_preset(draft.graphics, static_cast<visual::VisualPreset>(selected));
  field(label(labels::graphics[6]));
  choice("sprite_filter", labels::sampling, sampling);
  field(label(labels::graphics[7]));
  choice("filter", labels::filters, filters);
  effect(labels::fxaa, "fxaa", "fxaa_strength");
  effect(labels::graphics[8], "cas", "cas_sharpness");
  end_group();
}

void View::advance() noexcept {
  if (capture) *capture = (*capture + 1) % draft.keys.size();
}

void View::keys() {
  group(labels::tabs[2]);
  field(label(labels::pad));
  ImGui::BeginDisabled(pads.empty());
  auto index = static_cast<unsigned>(draft.pad_index);
  if (pads.empty()) ImGui::Button(label(labels::no_pad), {-1, 0});
  else {
    std::array<bool, engine::input::max_pads> connected{};
    for (std::size_t i = 0; i < pads.size(); ++i) connected[i] = !pads[i].empty();
    auto next = select("##pad", index, pads.size(), [&](auto i) {
      return connected[i] ? pads[i].c_str() : label(labels::no_pad);
    }, connected);
    if (next != index) draft.pad_index = static_cast<int>(next);
  }
  ImGui::EndDisabled();
  ImGui::TextColored(color(palette.muted_text), "%s", label(labels::bind_hint));
  if (
    ImGui::BeginTable(
      "bindings", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchSame
    )
  ) {
    for (auto const& col: labels::columns) ImGui::TableSetupColumn(label(col));
    ImGui::TableHeadersRow();
    for (std::size_t i = 0; i < draft.keys.size(); ++i) {
      auto const& key = draft.keys[i];
      ImGui::PushID(static_cast<int>(i));
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      if (ImGui::Selectable(label(labels::actions[i]), capture == i, ImGuiSelectableFlags_SpanAllColumns)) {
        if (capture == i) capture.reset();
        else capture = i;
      }
      ImGui::TableNextColumn();
      auto name = model::localized_key_name(key.get_key_code(), static_cast<model::Language>(language()));
      ImGui::TextUnformatted(name.empty() ? "-" : name.data());
      ImGui::TableNextColumn();
      ImGui::Text("%d / %d", draft.pad_index + 1, key.get_pad_button());
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  end_group();
}

auto View::options() -> Action {
  Action action{};
  group(labels::general);
  ImGui::Checkbox(label(labels::options[0]), &draft.log_window);
  ImGui::Checkbox(label(labels::options[1]), &draft.log_file);
  bool hide = !draft.mouse_visible;
  if (ImGui::Checkbox(label(labels::options[2]), &hide)) draft.mouse_visible = !hide;
  flag(labels::options[3], "auto_update");
  flag(labels::options[4], "disable_ime");
  field(label(labels::maintenance[0]));
  choice("script_codepage", labels::pages, labels::encodings);
  end_group();
  group(labels::maintenance[1]);
  ImGui::BeginDisabled(busy);
  if (ImGui::Button(label(labels::maintenance[2]))) action = Action::compile;
  ImGui::SameLine();
  if (ImGui::Button(label(labels::maintenance[3]))) action = Action::clear;
  ImGui::EndDisabled();
  if (busy) ImGui::TextUnformatted(label(labels::maintenance[4]));
  else if (!result.status[language()].empty()) ImGui::TextWrapped("%s", result.status[language()].c_str());
  end_group();
  ImGui::Indent(20 * scale);
  ImGui::TextUnformatted(label(labels::downloads));
  ImGui::SameLine();
  if (ImGui::TextLink("lenen.vip/dnc")) action = Action::download;
  ImGui::SameLine(0, 20 * scale);
  if (ImGui::TextLink(label(labels::github))) action = Action::releases;
  ImGui::Unindent(20 * scale);
  return action;
}

auto View::footer() -> Action {
  Action action{};
  auto   width   = ImGui::GetContentRegionAvail().x;
  auto   gap     = ImGui::GetStyle().ItemSpacing.x;
  bool   compact = width < 830 * scale;
  ImGui::BeginDisabled(busy);
  if (ImGui::Button(label(labels::main[0]))) action = Action::start;
  ImGui::SameLine();
  if (ImGui::Button(label(labels::reset))) ImGui::OpenPopup("defaults");
  if (ImGui::BeginPopup("defaults")) {
    if (ImGui::MenuItem(label(labels::reset_tab))) {
      draft.reset_tab(tab);
      capture.reset();
    }
    if (ImGui::MenuItem(label(labels::reset_all))) {
      draft.reset_all();
      capture.reset();
    }
    ImGui::EndPopup();
  }
  ImGui::EndDisabled();
  if (!compact) ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + width * .40f);
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(label(labels::main[3]));
  ImGui::SameLine();
  ImGui::SetNextItemWidth(142 * scale);
  auto lang = select("##language", language(), languages.size(), [](auto i) { return languages[i]; });
  if (lang != language()) draft.graphics.at("ui_language") = labels::languages[lang];
  float button = 114 * scale;
  ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + width - 2 * button - gap);
  ImGui::BeginDisabled(busy);
  if (primary_button(label(labels::main[1]), {button, 0}, palette)) action = Action::save;
  ImGui::SameLine();
  if (ImGui::Button(label(labels::main[2]), {button, 0})) action = Action::cancel;
  ImGui::EndDisabled();
  return action;
}

auto View::draw() -> Action {
  ImGui::SetNextWindowPos({0, 0});
  ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
  ImGui::Begin(
    "##settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
  );
  auto const width     = ImGui::GetContentRegionAvail().x;
  auto const gap       = ImGui::GetStyle().ItemSpacing.x;
  float      tab_width = std::floor((width - 3 * gap) / 4);
  for (std::size_t i = 0; i < std::size(labels::tabs); ++i) {
    if (i) ImGui::SameLine();
    auto const id   = static_cast<ConfigTab>(i);
    auto       name = label(labels::tabs[i]);
    ImVec2     size{tab_width, 38 * scale};
    if (tab == id ? primary_button(name, size, palette) : ImGui::Button(name, size)) {
      tab = id;
      capture.reset();
    }
  }
  auto footer_height =
    ImGui::GetStyle().ItemSpacing.y
    + 1
    + ImGui::GetFrameHeightWithSpacing() * (width < 830 * scale ? 2 : 1)
    + (error ? ImGui::CalcTextSize(label(*error), nullptr, false, width).y + ImGui::GetStyle().ItemSpacing.y : 0);
  Action action{};
  ImGui::PushStyleColor(ImGuiCol_ChildBg, color(palette.window_bg));
  bool visible = ImGui::BeginChild(labels::tabs[std::to_underlying(tab)][0].data(), {0, -footer_height});
  ImGui::PopStyleColor();
  if (visible) {
    ImGui::PushID(static_cast<int>(tab));
    switch (tab) {
    case ConfigTab::device  : device(); break;
    case ConfigTab::graphics: graphics(); break;
    case ConfigTab::key     : keys(); break;
    case ConfigTab::option  : action = options(); break;
    }
    ImGui::PopID();
  }
  ImGui::EndChild();
  if (error) ImGui::TextWrapped("%s", label(*error));
  ImGui::Separator();
  auto command = footer();
  popup_open   = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
  ImGui::End();
  return command == Action::none ? action : command;
}
}  // namespace desktop
