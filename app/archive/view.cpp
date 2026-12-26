module dnc.archive.view;
import std;
import dnc.vendor.imgui;
import dnc.engine.graphics.imgui_host;

namespace archive_app {
auto display_size(std::uint64_t bytes) -> std::string {
  if (bytes < 1024) return std::format("{} B", bytes);
  if (bytes < 1024 * 1024) return std::format("{:.1f} KiB", static_cast<double>(bytes) / 1024);
  return std::format("{:.2f} MiB", static_cast<double>(bytes) / (1024 * 1024));
}

namespace {
auto size_cell(std::uint64_t bytes) -> void {
  gui::TextUnformatted(display_size(bytes).c_str());
  if (gui::IsItemHovered()) gui::SetTooltip("%s", std::format("{} B", bytes).c_str());
}

namespace l = labels;
using engine::imgui::color;

auto primary_button(char const* text, ImVec2 size, engine::config_ui::ThemePalette const& palette) -> bool {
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

auto cell(std::string const& value) -> void {
  gui::TextUnformatted(value.c_str());
  if (gui::IsItemHovered()) gui::SetTooltip("%s", value.c_str());
}

auto combo(char const* id, std::size_t selected, auto name, std::size_t count = 3) -> std::size_t {
  if (gui::BeginCombo(id, name(selected))) {
    for (std::size_t i = 0; i < count; ++i) {
      if (gui::Selectable(name(i), i == selected)) selected = i;
      if (i == selected) gui::SetItemDefaultFocus();
    }
    gui::EndCombo();
  }
  return selected;
}

auto format_id(arc::Format format) -> l::Id {
  if (format == arc::Format::utf8) return l::utf8;
  if (format == arc::Format::ph3sx) return l::ph3sx;
  return format == arc::Format::classic_cp932 ? l::cp932 : format == arc::Format::classic_cp936 ? l::cp936 : l::utf16;
}
}  // namespace

auto View::table(float height) -> void {
  bool const browse = model.browsing;
  auto const count  = browse ? model.visible.size() : model.sources.size();
  if ((browse && model.archive_path.empty()) || (!browse && !count)) {
    gui::BeginChild("empty", {0, height}, ImGuiChildFlags_Borders);
    auto const hint  = label(browse ? l::drop_archive : l::drop_files);
    auto const width = gui::GetContentRegionAvail().x;
    auto const size  = gui::CalcTextSize(hint, nullptr, false, width);
    gui::SetCursorPosY(std::max(0.f, (height - size.y) * .5f));
    if (size.x < width) gui::SetCursorPosX(gui::GetCursorPosX() + (width - size.x) * .5f);
    gui::TextWrapped("%s", hint);
    gui::EndChild();
    return;
  }
  if (!gui::BeginTable(
        browse ? "entries" : "sources",
        5,
        ImGuiTableFlags_SizingStretchSame
          | ImGuiTableFlags_Resizable
          | ImGuiTableFlags_RowBg
          | ImGuiTableFlags_Borders
          | ImGuiTableFlags_ScrollY,
        {0, height}
      ))
    return;
  gui::TableSetupScrollFreeze(0, 1);
  gui::TableSetupColumn("##sel", ImGuiTableColumnFlags_WidthFixed, gui::GetFrameHeight());
  gui::TableSetupColumn(label(browse ? l::path : l::file), 0, browse ? 2.8f : 1.4f);
  gui::TableSetupColumn(label(browse ? l::raw_size : l::directory), 0, 1.2f);
  gui::TableSetupColumn(label(browse ? l::stored : l::size), 0, 1.f);
  gui::TableSetupColumn(label(browse ? l::method : l::source), 0, browse ? 1.f : 1.6f);
  gui::TableHeadersRow();
  ImGuiListClipper clip;
  clip.Begin(static_cast<int>(count));
  while (clip.Step())
    for (int row = clip.DisplayStart; row < clip.DisplayEnd; ++row) {
      auto i = static_cast<std::size_t>(row);
      gui::PushID(row);
      gui::TableNextRow();
      gui::TableNextColumn();
      if (browse) {
        auto        j       = model.visible[i];
        auto const& entry   = model.archive.entries[j];
        bool        checked = model.checked[j];
        if (gui::Checkbox("##include", &checked)) model.checked[j] = checked;
        gui::TableNextColumn();
        cell(model.names[j]);
        gui::TableNextColumn();
        size_cell(entry.size);
        gui::TableNextColumn();
        size_cell(entry.compression == arc::Compression::none ? entry.size : entry.packed);
        gui::TableNextColumn();
        gui::TextUnformatted(label(entry.compression == arc::Compression::none ? l::raw : l::zlib));
      } else {
        auto&       source = model.sources[i];
        auto const& input  = source.input;
        gui::Checkbox("##include", &source.checked);
        gui::TableNextColumn();
        auto name = input.name;
        if (gui::Selectable(name.c_str(), model.highlighted == i)) model.highlighted = i;
        if (gui::IsItemHovered()) gui::SetTooltip("%s", name.c_str());
        gui::TableNextColumn();
        cell(input.directory);
        gui::TableNextColumn();
        size_cell(input.size);
        gui::TableNextColumn();
        cell(input.source_path);
      }
      gui::PopID();
    }
  gui::EndTable();
}

void View::key_field() {
  gui::TextUnformatted(label(l::archive_key));
  gui::SetNextItemWidth(-1);
  constexpr int password = 1 << 10;  // ImGuiInputTextFlags_Password in the pinned ImGui version.
  gui::InputTextWithHint("##archive_key", label(l::key_hint), archive_key.data(), archive_key.size(), password);
}

auto View::settings() -> void {
  advanced = gui::CollapsingHeader(label(l::advanced));
  if (!advanced) return;
  auto& options = model.options;
  gui::SetNextItemWidth(226 * scale);
  auto const current = std::ranges::find(Model::formats, options.format);
  auto const selected = combo(label(l::format), current - Model::formats.begin(), [&](auto i) {
    return label(format_id(Model::formats[i]));
  }, Model::formats.size());
  options.format = Model::formats[selected];
  if (options.format == arc::Format::ph3sx) key_field();
  if (options.format == arc::Format::utf8) gui::TextWrapped("%s", label(l::compatibility));
  gui::SetNextItemWidth(150 * scale);
  gui::SliderInt(label(l::level), &options.compression_level, 1, 12, "%d", ImGuiSliderFlags_AlwaysClamp);
  if (options.format != arc::Format::ph3sx) gui::Checkbox(label(l::compress_table), &options.compress_table);
  gui::Checkbox(label(l::skip_media), &options.skip_media_compression);
}

auto View::draw() -> labels::Id {
  auto action = l::ready;
  gui::SetNextWindowPos({0, 0});
  gui::SetNextWindowSize(gui::GetIO().DisplaySize);
  gui::Begin(
    "##archive", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
  );
  auto const gap          = gui::GetStyle().ItemSpacing.x;
  auto const line         = gui::GetFrameHeightWithSpacing();
  auto const button_width = 124 * scale;
  gui::BeginDisabled(busy || dialog);
  for (bool inspect: {false, true}) {
    if (inspect) gui::SameLine();
    auto title = label(inspect ? l::browse : l::create);
    if (model.browsing == inspect ? primary_button(title, {0, 0}, palette) : gui::Button(title)) {
      model.browsing = inspect;
      status         = l::ready;
    }
  }
  gui::SameLine();
  auto const lang_width = 112 * scale;
  gui::SetCursorPosX(
    gui::GetCursorPosX()
    + std::max(0.f, gui::GetContentRegionAvail().x - lang_width - gap - gui::CalcTextSize(label(l::language)).x)
  );
  gui::AlignTextToFramePadding();
  gui::TextUnformatted(label(l::language));
  gui::SameLine();
  gui::SetNextItemWidth(lang_width);
  language = combo("##language", language, [](auto i) { return l::languages[i].data(); });
  gui::Separator();
  bool const browse = model.browsing;
  auto const area   = gui::GetContentRegionAvail();
  auto const height = std::max(line, area.y - line * 1.5f);
  auto const left   = area.x - button_width - gap;
  gui::BeginChild("main", {left, height});
  if (browse) {
    if (gui::CollapsingHeader(label(l::advanced))) key_field();
    auto const& archive      = model.archive;
    auto        summary      = model.archive_path.empty() ? std::string{}
                                                          : std::format(
                                                              "{}   {}   {} / {}   {}",
                                                              label(format_id(archive.format)),
                                                              archive.entries.size(),
                                                              display_size(archive.total_raw_bytes),
                                                              display_size(archive.total_stored_bytes),
                                                              model.archive_path
                                                            );
    auto const  filter_width = 126 * scale;
    gui::BeginChild(
      "summary", {std::max(1.f, left - filter_width - gap), gui::GetFrameHeight()}, 0, ImGuiWindowFlags_NoScrollbar
    );
    gui::AlignTextToFramePadding();
    cell(summary);
    gui::EndChild();
    gui::SameLine();
    gui::SetNextItemWidth(filter_width);
    if (gui::InputTextWithHint("##filter", label(l::filter), query.data(), query.size())) model.filter(query.data());
  }
  auto const settings_lines = model.options.format == arc::Format::ph3sx ? 6.f : 5.f;
  auto const options_height = browse ? 0.f : line * (advanced ? settings_lines : 1.f);
  table(std::max(line * 2, gui::GetContentRegionAvail().y - options_height));
  if (!browse) settings();
  gui::EndChild();
  gui::SameLine();
  gui::BeginChild("actions", {0, height});
  auto button = [&](l::Id id, bool enable = true) {
    gui::BeginDisabled(!enable);
    bool pressed = gui::Button(label(id), {button_width, 0});
    gui::EndDisabled();
    return pressed;
  };
  bool const loaded = !model.archive_path.empty();
  if (browse) {
    if (button(l::open)) action = l::open;
    if (button(l::select_all, loaded)) model.select(true);
    if (button(l::clear_selection, loaded)) model.select(false);
    if (button(l::verify, loaded)) action = l::verify;
  } else {
    if (button(l::add_files)) action = l::add_files;
    if (button(l::add_folder)) action = l::add_folder;
    if (button(l::rescan, !model.roots.empty())) status = model.rescan() ? l::ready : l::failed;
    if (button(l::remove_selected, model.highlighted.has_value())) model.remove();
    if (button(l::clear, !model.roots.empty())) {
      model.clear();
      status = l::ready;
    }
  }
  gui::EndChild();
  gui::EndDisabled();
  gui::Separator();
  if (busy) {
    auto const amount = progress.total_bytes
                        ? double(progress.completed_bytes) / double(progress.total_bytes)
                        : double(progress.completed_items) / double(std::max<std::uint64_t>(1, progress.total_items));
    auto       detail = std::format("{}  {} / {}", label(status), progress.completed_items, progress.total_items);
    gui::ProgressBar(static_cast<float>(amount), {area.x - button_width - gap, gui::GetFrameHeight()}, detail.c_str());
    gui::SameLine();
    if (button(l::cancel)) action = l::cancel;
  } else {
    std::uint64_t bytes{};
    std::size_t   count{};
    if (!browse)
      for (auto const& row: model.sources)
        if (row.checked) {
          ++count;
          bytes += row.input.size;
        }
    auto const extra =
      browse
        ? std::max(button_width, gui::CalcTextSize(label(l::unpack_selected)).x + 2 * gui::GetStyle().FramePadding.x)
            + gap
        : 0.f;
    gui::BeginChild(
      "status", {area.x - button_width - gap - extra, gui::GetFrameHeight()}, 0, ImGuiWindowFlags_NoScrollbar
    );
    gui::AlignTextToFramePadding();
    cell(
      !browse && status == l::ready
        ? std::format("{}   {} / {}   {}", label(status), count, model.sources.size(), display_size(bytes))
        : label(status)
    );
    gui::EndChild();
    gui::SameLine();
    gui::BeginDisabled(dialog || (browse ? !loaded : !count));
    if (browse) {
      gui::BeginDisabled(std::ranges::find(model.checked, true) == model.checked.end());
      if (gui::Button(label(l::unpack_selected), {extra - gap, 0})) action = l::unpack_selected;
      gui::EndDisabled();
      gui::SameLine();
    }
    auto const primary = browse ? l::unpack_all : l::start;
    if (primary_button(label(primary), {button_width, 0}, palette)) action = primary;
    gui::EndDisabled();
  }
  gui::End();
  return action;
}
}  // namespace archive_app
