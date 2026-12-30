module dnc.archiver.view;
import std;
import dnc.vendor.imgui;
import dnc.engine.graphics.imgui_host;

namespace archiver_app {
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

auto section(char const* title, engine::config_ui::ThemePalette const& palette) -> bool {
  gui::PushStyleColor(ImGuiCol_Header, color(palette.control_bg));
  gui::PushStyleColor(ImGuiCol_HeaderHovered, color(palette.control_hover));
  gui::PushStyleColor(ImGuiCol_HeaderActive, color(palette.control_active));
  bool open = gui::CollapsingHeader(title);
  gui::PopStyleColor(3);
  return open;
}

auto cell(std::string const& value) -> void {
  auto width = gui::GetContentRegionAvail().x;
  if (gui::CalcTextSize(value.c_str()).x <= width) {
    gui::TextUnformatted(value.c_str());
    return;
  }
  // Keep the last visible glyph intact when a column is narrow.
  auto        budget = width - gui::CalcTextSize("…").x;
  std::size_t low{}, high = value.size();
  while (low < high) {
    auto end = std::midpoint(low, high);
    while (end > low && (value[end] & 0xc0) == 0x80) --end;
    if (end == low) break;
    if (gui::CalcTextSize(value.data(), value.data() + end).x <= budget) low = end;
    else high = end;
  }
  gui::TextUnformatted((value.substr(0, low) + "…").c_str());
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
  if (format == arc::Format::ph3sx_sp) return l::ph3sx_sp;
  if (format == arc::Format::ph3sx) return l::ph3sx;
  return format == arc::Format::classic_cp932 ? l::cp932 : format == arc::Format::classic_cp936 ? l::cp936 : l::utf16;
}
}  // namespace

auto View::reset_status() -> void {
  status = l::ready;
  error_detail.clear();
}

auto describe_error(engine::error code, std::string_view path, std::size_t language) -> std::string {
  using enum engine::error;
  auto reason = l::failed;
  switch (code) {
  case invalid_argument    : reason = l::bad_argument; break;
  case invalid_handle      : reason = l::bad_handle; break;
  case invalid_stream      : reason = l::bad_stream; break;
  case unsupported_format  : reason = l::unsupported; break;
  case read_failed         : reason = l::read_error; break;
  case platform_unavailable: reason = l::unavailable; break;
  case seek_failed         : reason = l::seek_error; break;
  case cancelled           : reason = l::cancelled; break;
  case write_failed        : reason = l::write_error; break;
  }
  return std::format("{}  {}", l::strings[reason][language], path);
}

auto View::loaded(bool success) -> void {
  reset_status();
  if (success) {
    if (model.browsing) query.fill(0);
    return;
  }
  status = model.browsing ? l::invalid_archive : l::failed;
  if (model.last_error) error_detail = error_message(*model.last_error, model.pending_archive_path);
  expand_key = model.browsing;
}

auto View::close_archive() -> void {
  model.close_archive();
  archive_key.fill(0);
  query.fill(0);
  single_entry.reset();
  expand_key = focus_filter = show_key = false;
  reset_status();
}

auto View::clear_filter() -> void {
  if (model.browsing) {
    query.fill(0);
    model.filter({});
  } else {
    source_query.fill(0);
    model.filter_sources({});
  }
}

auto View::filter_field() -> void {
  auto& buffer = model.browsing ? query : source_query;
  auto  h      = gui::GetFrameHeight();
  bool  filled = buffer[0] != 0;
  gui::SetNextItemWidth(filled ? -h - gui::GetStyle().ItemSpacing.x : -1);
  if (std::exchange(focus_filter, false)) gui::SetKeyboardFocusHere();
  if (
    gui::InputTextWithHint(
      model.browsing ? "##filter" : "##source_filter", label(l::filter), buffer.data(), buffer.size()
    )
  ) {
    if (model.browsing) model.filter(buffer.data());
    else model.filter_sources(buffer.data());
  }
  if (filled) {
    gui::SameLine();
    if (gui::Button("×##clear", {h, h})) clear_filter();
  }
}

auto View::table(float height) -> void {
  bool const  browse  = model.browsing;
  auto const& indices = browse ? model.visible : model.source_visible;
  if (browse ? model.archive_path.empty() : model.sources.empty()) {
    gui::PushStyleColor(ImGuiCol_ChildBg, color(palette.panel_bg));
    gui::BeginChild("empty", {0, height}, ImGuiChildFlags_Borders);
    gui::PopStyleColor();
    auto const hint  = label(browse ? l::drop_archive : l::drop_files);
    auto const width = gui::GetContentRegionAvail().x;
    auto const size  = gui::CalcTextSize(hint, nullptr, false, width);
    gui::SetCursorPosY(std::ranges::max(0.f, (height - size.y) * .5f));
    if (size.x < width) gui::SetCursorPosX(gui::GetCursorPosX() + (width - size.x) * .5f);
    gui::TextWrapped("%s", hint);
    gui::EndChild();
    return;
  }
  if (!gui::BeginTable(
        browse ? (model.batch() ? "packages" : "entries") : "sources",
        5,
        ImGuiTableFlags_SizingStretchSame
          | ImGuiTableFlags_Resizable
          | ImGuiTableFlags_RowBg
          | ImGuiTableFlags_Borders
          | ImGuiTableFlags_ScrollY
          | ImGuiTableFlags_Sortable,
        {0, height}
      ))
    return;
  gui::TableSetupScrollFreeze(0, 1);
  gui::TableSetupColumn(
    "##sel", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort, gui::GetFrameHeight()
  );
  gui::TableSetupColumn(label(browse ? l::path : l::file), ImGuiTableColumnFlags_DefaultSort, browse ? 2.8f : 1.6f);
  gui::TableSetupColumn(label(browse ? l::raw_size : l::directory), 0, 1.35f);
  gui::TableSetupColumn(label(browse ? l::stored : l::size), 0, 1.2f);
  gui::TableSetupColumn(
    label(browse ? (model.batch() ? l::format : l::method) : l::source), 0, browse ? (model.batch() ? 1.4f : 1.f) : 1.9f
  );
  gui::TableHeadersRow();
  if (auto* specs = gui::TableGetSortSpecs(); specs && specs->SpecsCount) {
    auto const& by = specs->Specs[0];
    if (specs->SpecsDirty || !(browse ? model.archive_sort : model.source_sort).column)
      model.sort(browse, {.column = by.ColumnIndex, .descending = by.SortDirection == ImGuiSortDirection_Descending});
    specs->SpecsDirty = false;
  }
  if (indices.empty()) {
    gui::TableNextRow();
    gui::TableNextColumn();
    gui::TableNextColumn();
    gui::TextUnformatted(label(l::no_match));
  }
  ImGuiListClipper clip;
  clip.Begin(static_cast<int>(indices.size()));
  auto const& io = gui::GetIO();
  while (clip.Step()) {
    for (int row = clip.DisplayStart; row < clip.DisplayEnd; ++row) {
      auto pos = static_cast<std::size_t>(row);
      auto i   = indices[pos];
      gui::PushID(static_cast<int>(i));
      gui::TableNextRow();
      gui::TableNextColumn();
      bool checked = browse ? model.checked[i] : model.sources[i].checked;
      if (gui::Checkbox("##include", &checked)) {
        if (browse) model.toggle(pos, io.KeyShift);
        else model.sources[i].checked = checked;
      }
      if (!browse && gui::IsItemHovered()) gui::SetTooltip("%s", label(l::check_hint));
      gui::TableNextColumn();
      auto origin   = gui::GetCursorPos();
      bool selected = browse ? model.checked[i] : model.sources[i].selected;
      // Selectable adds the baseline inherited from the checkbox column.
      // Offset only the hit rectangle, keeping the text on that baseline.
      gui::SetCursorPosY(origin.y - gui::GetStyle().FramePadding.y);
      if (gui::Selectable("##row", selected, ImGuiSelectableFlags_SpanAllColumns, {0, gui::GetFrameHeight()})) {
        if (browse) model.toggle(pos, io.KeyShift);
        else model.choose(pos, io.KeyCtrl, io.KeyShift);
      }
      if (gui::BeginPopupContextItem("item")) {
        if (browse) {
          if (gui::MenuItem(label(l::unpack_one))) {
            single_entry = i;
            row_action   = l::unpack_one;
          }
          if (gui::MenuItem(label(l::include_dir))) model.directory(i, true);
          if (gui::MenuItem(label(l::exclude_dir))) model.directory(i, false);
          if (gui::MenuItem(label(l::copy_path))) gui::SetClipboardText(model.names[i].c_str());
        } else {
          if (!model.sources[i].selected) model.choose(pos, false, false);
          for (bool value: {true, false})
            if (gui::MenuItem(label(value ? l::check_rows : l::uncheck_rows)))
              for (auto j: indices)
                if (model.sources[j].selected) model.sources[j].checked = value;
          if (gui::MenuItem(label(l::remove_selected))) row_action = l::remove_selected;
          if (gui::MenuItem(label(l::show_source))) {
            folder_request =
              path_text(fs::path{engine::io::native_path(model.sources[i].input.source_path)}.parent_path());
            row_action = l::show_source;
          }
        }
        gui::EndPopup();
      }
      gui::SetCursorPos(origin);
      gui::AlignTextToFramePadding();
      if (browse) {
        cell(model.names[i]);
        gui::TableNextColumn();
        size_cell(model.raw(i));
        gui::TableNextColumn();
        size_cell(model.stored(i));
        gui::TableNextColumn();
        cell(label(
          model.batch()                                                    ? format_id(model.folder.packages[i].format)
          : model.archive.entries[i].compression == arc::Compression::none ? l::raw
                                                                           : l::zlib
        ));
      } else {
        auto const& input = model.sources[i].input;
        cell(input.name);
        gui::TableNextColumn();
        cell(input.directory);
        gui::TableNextColumn();
        size_cell(input.size);
        gui::TableNextColumn();
        cell(input.source_path);
      }
      gui::PopID();
    }
  }
  gui::EndTable();
}

auto View::key_field() -> void {
  if (!model.batch()) gui::InputScalar(label(l::offset), ImGuiDataType_U64, &model.options.read_offset);
  bool const retry = model.browsing && !model.retry_target().empty();
  auto width     = gui::CalcTextSize(label(l::show_key)).x + gui::GetFrameHeight() + gui::GetStyle().ItemInnerSpacing.x;
  auto const gap = gui::GetStyle().ItemSpacing.x;
  auto const retry_width  = gui::CalcTextSize(label(l::retry)).x + 2 * gui::GetStyle().FramePadding.x;
  bool       inline_retry = retry && gui::GetContentRegionAvail().x >= width + retry_width + 2 * gap + 165 * scale;
  gui::SetNextItemWidth(-width - gap - (inline_retry ? retry_width + gap : 0.f));
  bool enter = gui::InputTextWithHint(
    "##archive_key",
    label(l::key_hint),
    archive_key.data(),
    archive_key.size(),
    (show_key ? 0 : ImGuiInputTextFlags_Password) | ImGuiInputTextFlags_EnterReturnsTrue
  );
  gui::SameLine();
  gui::Checkbox(label(l::show_key), &show_key);
  if (retry) {
    if (inline_retry) gui::SameLine();
    bool pressed = gui::Button(label(l::retry));
    if (pressed || enter) row_action = l::retry;
    if (!model.pending_archive_path.empty()) { gui::TextWrapped("%s", label(l::retry_hint)); }
  }
}

auto View::settings() -> void {
  advanced = section(label(l::advanced), palette);
  if (!advanced) return;
  auto& options = model.options;
  gui::SetNextItemWidth(226 * scale);
  auto const current = std::ranges::find(Model::formats, options.format);
  auto const selected =
    combo(label(l::format), static_cast<std::size_t>(current - Model::formats.begin()), [&](auto i) {
    return label(format_id(Model::formats[i]));
  }, Model::formats.size());
  options.format = Model::formats[selected];
  if (options.format >= arc::Format::ph3sx) key_field();
  if (options.format == arc::Format::utf8) gui::TextWrapped("%s", label(l::compatibility));
  gui::SetNextItemWidth(150 * scale);
  gui::SliderInt(label(l::level), &options.compression_level, 1, 12, "%d", ImGuiSliderFlags_AlwaysClamp);
  if (options.format < arc::Format::ph3sx) gui::Checkbox(label(l::compress_table), &options.compress_table);
  gui::Checkbox(label(l::skip_media), &options.skip_media_compression);
}

auto View::draw() -> labels::Id {
  auto        action = l::ready;
  auto const& io     = gui::GetIO();
  row_action         = l::ready;
  auto key           = [&](ImGuiKey k) { return gui::IsKeyPressed(k, false); };
  bool escape        = key(ImGuiKey_Escape) && !gui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
  if (busy && escape) action = l::cancel;
  if (!busy && !dialog && !gui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
    if (io.KeyCtrl && key(ImGuiKey_F)) focus_filter = true;
    if (!io.WantTextInput) {
      if (io.KeyCtrl && key(ImGuiKey_O)) action = l::open;
      if (io.KeyCtrl && key(ImGuiKey_W) && model.browsing) close_archive();
      if (io.KeyCtrl && key(ImGuiKey_A)) {
        if (model.browsing) model.select(true);
        else model.include_visible(true);
      }
      if (!model.browsing && key(ImGuiKey_Delete)) model.remove();
    }
  }
  gui::SetNextWindowPos({0, 0});
  gui::SetNextWindowSize(gui::GetIO().DisplaySize);
  gui::Begin(
    "##archiver", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
  );
  auto const gap  = gui::GetStyle().ItemSpacing.x;
  auto const line = gui::GetFrameHeightWithSpacing();
  auto const button_width =
    std::ranges::max(168 * scale, gui::CalcTextSize(label(l::close)).x + gui::GetStyle().FramePadding.x * 2);
  ImVec2 tab{std::floor((gui::GetContentRegionAvail().x - gap) * .5f), 38 * scale};
  gui::BeginDisabled(busy || dialog);
  for (bool inspect: {false, true}) {
    if (inspect) gui::SameLine();
    auto title = label(inspect ? l::browse : l::create);
    if (model.browsing == inspect ? primary_button(title, tab, palette) : gui::Button(title, tab)) {
      if (model.browsing != inspect) show_key = false;
      model.browsing = inspect;
      reset_status();
      if (inspect && !model.pending_archive_path.empty()) expand_key = true;
    }
  }
  bool const  browse         = model.browsing;
  auto const  area           = gui::GetContentRegionAvail();
  auto const  left           = area.x - button_width - gap;
  auto const& style          = gui::GetStyle();
  auto        width_of       = [&](l::Id id) { return gui::CalcTextSize(label(id)).x + 2 * style.FramePadding.x; };
  auto        primary        = browse ? l::unpack_all : l::start;
  auto        extra          = browse ? width_of(l::unpack_selected) + gap : 0.f;
  bool        completed      = (status == l::created || status == l::unpacked) && !output_path.empty();
  auto        output_width   = completed ? width_of(l::show_folder) + gap : 0.f;
  auto        primary_width  = std::ranges::max(button_width, width_of(primary));
  auto        lang_width     = 110 * scale;
  auto        language_space = gui::CalcTextSize(label(l::language)).x + style.ItemInnerSpacing.x + lang_width;
  auto        room           = area.x - primary_width - gap - extra - output_width;
  bool        stacked        = !busy && room - language_space - gap < 208 * scale;
  auto        height         = std::ranges::max(line, area.y - line * (stacked ? 2 : 1) - style.ItemSpacing.y - 1);
  gui::PushStyleColor(ImGuiCol_ChildBg, color(palette.window_bg));
  gui::BeginChild("main", {left, height});
  filter_field();
  if (!busy && !dialog && escape && (browse ? query : source_query)[0]) clear_filter();
  if (browse) {
    if (std::exchange(expand_key, false)) gui::SetNextItemOpen(true);
    if (section(label(l::archive_key), palette)) key_field();
    if (!model.pending_archive_path.empty()) cell(model.pending_archive_path);
    else if (!model.archive_path.empty()) {
      auto const& archive = model.archive;
      cell(
        std::format(
          "{}   {} / {}   {}",
          model.batch() ? label(l::batch) : label(format_id(archive.format)),
          display_size(archive.total_raw_bytes),
          display_size(archive.total_stored_bytes),
          model.folder.skipped
            ? std::format(
                "{} {}  {}  {}", label(l::skipped), model.folder.skipped, model.archive_path, model.folder.first_skipped
              )
            : model.archive_path
        )
      );
    }
  } else settings();
  gui::BeginDisabled(browse && !model.pending_archive_path.empty());
  table(std::ranges::max(line * 2, gui::GetContentRegionAvail().y));
  gui::EndDisabled();
  if (row_action == l::remove_selected) model.remove();
  else if (row_action != l::ready) action = row_action;
  gui::EndChild();
  gui::SameLine();
  gui::BeginChild("actions", {0, height});
  auto button = [&](l::Id id, bool enable = true) {
    gui::BeginDisabled(!enable);
    bool pressed = gui::Button(label(id), {button_width, 0});
    gui::EndDisabled();
    return pressed;
  };
  bool const loaded_archive = !model.retry_target().empty();
  if (browse) {
    if (button(l::open)) action = l::open;
    if (button(l::close, loaded_archive)) close_archive();
    if (button(l::verify, model.can_process())) action = l::verify;
  } else {
    if (button(l::add_files)) action = l::add_files;
    if (button(l::add_folder)) action = l::add_folder;
    if (button(l::rescan, !model.roots.empty())) loaded(model.rescan());
  }
  for (bool value: {true, false}) {
    if (
      button(
        value ? l::select_all : l::clear_selection,
        browse ? model.can_process() && !model.visible.empty() : !model.source_visible.empty()
      )
    ) {
      if (browse) model.select(value);
      else model.include_visible(value);
    }
  }
  if (!browse) {
    if (button(l::remove_selected, model.has_selection())) {
      model.remove();
      reset_status();
    }
    if (button(l::clear, !model.roots.empty())) {
      model.clear();
      clear_filter();
      reset_status();
    }
  }
  gui::EndChild();
  gui::EndDisabled();
  gui::Separator();
  if (busy) {
    auto const amount = progress.total_bytes
                        ? static_cast<double>(progress.completed_bytes) / static_cast<double>(progress.total_bytes)
                        : static_cast<double>(progress.completed_items)
                            / static_cast<double>(std::ranges::max(std::uint64_t{1}, progress.total_items));
    auto       detail = status == l::scanning
                        ? std::format("{}  {}", label(status), progress.completed_items)
                        : std::format("{}  {} / {}", label(status), progress.completed_items, progress.total_items);
    gui::ProgressBar(
      status == l::scanning ? 0.f : static_cast<float>(amount), {area.x - button_width - gap, gui::GetFrameHeight()}, ""
    );
    auto const lower = gui::GetItemRectMin(), upper = gui::GetItemRectMax();
    auto const extent = gui::CalcTextSize(detail.c_str());
    gui::GetWindowDrawList()->AddText(
      {(lower.x + upper.x - extent.x) * .5f, (lower.y + upper.y - extent.y) * .5f},
      gui::GetColorU32(ImGuiCol_Text),
      detail.c_str()
    );
    gui::SameLine();
    if (button(l::cancel)) action = l::cancel;
  } else {
    std::uint64_t bytes{};
    std::size_t   count{};
    if (browse) {
      for (std::size_t i = 0; i < model.checked.size(); ++i)
        if (model.checked[i]) {
          ++count;
          bytes += model.raw(i);
        }
    } else {
      for (auto const& row: model.sources)
        if (row.checked) {
          ++count;
          bytes += row.input.size;
        }
    }
    auto details = std::string{label(status)};
    if (status == l::ready)
      details = std::format(
        "{} {} / {}   {} {}   {}",
        label(l::selected),
        count,
        browse ? model.names.size() : model.sources.size(),
        label(l::shown),
        browse ? model.visible.size() : model.source_visible.size(),
        display_size(bytes)
      );
    else if (!error_detail.empty()) details = error_detail;
    else if (completed) details += "  " + output_path;
    auto status_width = stacked ? area.x - output_width : room - language_space - gap;
    gui::BeginChild("status", {status_width, gui::GetFrameHeight()}, 0, ImGuiWindowFlags_NoScrollbar);
    gui::AlignTextToFramePadding();
    cell(details);
    gui::EndChild();
    gui::BeginDisabled(dialog);
    if (stacked && completed) {
      gui::SameLine();
      if (gui::Button(label(l::show_folder))) action = l::show_folder;
    }
    if (!stacked) gui::SameLine();
    gui::AlignTextToFramePadding();
    gui::TextUnformatted(label(l::language));
    gui::SameLine(0, style.ItemInnerSpacing.x);
    gui::SetNextItemWidth(lang_width);
    language = combo("##language", language, [](auto i) { return l::languages[i].data(); });
    gui::SameLine(style.WindowPadding.x + room + gap + (stacked ? output_width : 0.f));
    if (!stacked && completed) {
      if (gui::Button(label(l::show_folder))) action = l::show_folder;
      gui::SameLine();
    }
    bool can_unpack = model.can_process();
    if (browse) {
      gui::BeginDisabled(!count || !can_unpack);
      if (gui::Button(label(l::unpack_selected))) action = l::unpack_selected;
      gui::EndDisabled();
      gui::SameLine();
    }
    gui::BeginDisabled(browse ? !can_unpack : !count);
    if (primary_button(label(primary), {primary_width, 0}, palette)) action = primary;
    gui::EndDisabled();
    gui::EndDisabled();
  }
  gui::PopStyleColor();
  gui::End();
  return action;
}
}  // namespace archiver_app
