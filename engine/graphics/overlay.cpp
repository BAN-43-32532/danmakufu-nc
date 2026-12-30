module dnc.engine.graphics.overlay;
import std;
import dnc.vendor.sdl;
import dnc.vendor.imgui;
import dnc.engine.asset.unicode;

namespace chrono = std::chrono;
namespace ranges = std::ranges;
namespace meta   = std::meta;

namespace engine::overlay {
auto backend_name(presentation::Backend backend) noexcept -> std::string_view {
  constexpr std::array names{"D3D12", "D3D11", "Vulkan", "OpenGL"};
  static_assert(names.size() == meta::enumerators_of(^^presentation::Backend).size());
  return names[std::to_underlying(backend)];
}

namespace gfx = graphics;

auto startup(log::FileLog& file, std::string_view version, Startup const& s, presentation::Options const& options)
  -> void {
  file.write(version, log::Level::info, "app");
  auto package = log::sanitize_path({.path = s.package, .root = s.root});
  file.write(
    std::format(
      "screen_mode={} logical_size={}x{} window_size={}x{} fps_mode={} log_window={} log_file={} mouse_visible={} "
      "pad_index={} package_script=[{}]",
      s.fullscreen ? "fullscreen" : "window",
      s.width,
      s.height,
      s.window_width,
      s.window_height,
      s.fps == 3 ? "auto" : "normal",
      s.log_window,
      s.log_file,
      s.mouse,
      s.pad,
      package
    ),
    log::Level::info,
    "config"
  );
  auto values = presentation::default_options();
  for (auto& [key, value]: values)
    if (auto it = options.find(key); it != options.end() && presentation::valid_option(key, it->second))
      value = it->second;
  auto backend = presentation::option_value(options, "backend");
  if (backend == "d3d11" || backend == "d3d12" || backend == "vulkan") values["backend"] = backend;
  if (presentation::valid_option("script_codepage", s.codepage)) values["script_codepage"] = s.codepage;
  auto effective = s.effective_game_mode == presentation::GameMode::automatic
                   ? presentation::parse_game_mode(values.at("game_mode"))
                   : s.effective_game_mode;
  if (effective == presentation::GameMode::automatic) effective = presentation::GameMode::ph3;
  values["effective_game_mode"] = presentation::game_modes[std::to_underlying(effective)];
  constexpr std::array names{"balanced", "crisp", "hd_smooth", "pixel_art", "classic", "custom"};
  std::string          result;
  for (auto key:
       {"backend",
        "gpu",
        "vsync",
        "sprite_filter",
        "filter",
        "subpixel",
        "separate_text",
        "cas",
        "cas_sharpness",
        "fxaa",
        "fxaa_strength",
        "game_mode",
        "effective_game_mode",
        "script_codepage",
        "ui_language",
        "auto_update",
        "skip_key",
        "socd_last_input",
        "high_refresh",
        "logic_fps",
        "game_fps",
        "audio_sample_rate",
        "audio_speed"})
    result.append(key).append("=").append(values.at(key)).append(" ");
  result += std::format(
    "visual_preset={} mute={} headless={} offscreen={}",
    names[std::to_underlying(presentation::match_visual_preset(values))],
    s.mute,
    s.headless,
    s.offscreen
  );
  file.write(result, log::Level::info, "config");
  if (s.headless && !s.offscreen) file.write("backend_actual=none adapter=none", log::Level::info, "config");
}

namespace {
using Clock = chrono::steady_clock;
constexpr std::array labels{"Debug", "Info", "Warning", "Error", "Script"};

auto category(log::Record const& r) -> std::size_t { return r.channel == "script" ? 4 : std::to_underlying(r.level); }
}  // namespace

struct Overlay::State {
  imgui::Host                                       host;
  Clock::time_point                                 start = Clock::now();
  std::array<log::Ring::Entry, log::Ring::capacity> records{};
  std::uint64_t                                     cursor{}, first{};
  std::array<bool, 5>                               enabled{false, true, true, true, true};
  bool                                              scroll = true, refresh = true;
  std::optional<Panel>                              requested;
  ImGuiTextFilter                                   filter;
  float                                             scale{};

  struct Line {
    std::uint64_t id;
    std::string   text;
  };

  std::vector<Line> lines;

  auto update(log::Ring const& ring) -> void {
    auto old = cursor;
    cursor   = ring.read(cursor, [&](auto seq, auto const& entry) { records[seq % records.size()] = entry; });
    if (cursor > records.size()) first = ranges::max(first, cursor - records.size());
    if (refresh) {
      lines.clear();
      old     = first;
      refresh = false;
    } else if (!lines.empty() && lines.front().id < first)
      std::erase_if(lines, [&](auto const& l) { return l.id < first; });
    for (auto id = ranges::max(first, old); id < cursor; ++id) {
      auto const& r     = records[id % records.size()];
      auto        group = category(r);
      if (!enabled[group] || !filter.PassFilter(r.message.c_str())) continue;
      std::string_view rest   = r.message;
      std::string      prefix = log::local_timestamp(r.timestamp)
                              + " "
                              + (group == 2   ? "[warn] "
                                 : group == 3 ? "[error] "
                                              : "");
      do {
        auto n   = rest.find('\n');
        auto row = rest.substr(0, n);
        if (row.ends_with('\r')) row.remove_suffix(1);
        lines.push_back({id, prefix + std::string(row)});
        if (n == rest.npos) break;
        prefix.assign(13, ' ');
        rest.remove_prefix(n + 1);
      } while (!rest.empty());
    }
  }

  auto events(log::Ring const& ring, Stats& stats, Overlay const& ui) -> void {
    auto const palette  = config_ui::palette_for(ui.theme_);
    auto const light    = ui.theme_ == config_ui::ThemeMode::light;
    auto const contrast = ui.theme_ == config_ui::ThemeMode::high_contrast;
    // Preserve the logger's semantic colors independently of widget accents.
    auto const colors   = std::array{
      palette.muted_text,
      palette.text,
      contrast ? palette.accent
      : light  ? 0x9a5b00U
               : 0xffc664U,
      contrast ? palette.accent
      : light  ? 0xb3261eU
               : 0xff9494U,
      palette.accent
    };

    bool clear = gui::Button("Clear");
    gui::SameLine();
    bool copy = gui::Button("Copy");
    gui::SameLine();
    gui::SetNextItemWidth(-1);
    if (filter.DrawWithHint("##Filter", "Filter")) refresh = true;
    for (std::size_t i = 0; i < enabled.size(); ++i) {
      if (
        i
        && gui::GetItemRectMax().x + gui::CalcTextSize(labels[i]).x + 48 * scale
             < gui::GetWindowPos().x + gui::GetWindowWidth()
      )
        gui::SameLine();
      if (gui::Checkbox(labels[i], &enabled[i])) refresh = true;
    }
    if (gui::GetItemRectMax().x + 148 * scale < gui::GetWindowPos().x + gui::GetWindowWidth()) gui::SameLine();
    gui::Checkbox("Auto-scroll", &scroll);
    auto old = cursor;
    update(ring);
    if (clear) {
      first = cursor;
      lines.clear();
    }
    if (copy) {
      auto text = ui.copy_text();
      SDL_SetClipboardText(text.c_str());
    }
    stats.filtered = lines.size();
    if (
      gui::BeginChild(
        "Events", {0, -gui::GetFrameHeightWithSpacing()}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar
      )
    ) {
      ImGuiListClipper clipper;
      clipper.Begin(static_cast<int>(lines.size()), gui::GetTextLineHeightWithSpacing());
      while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
          auto const& l = lines[static_cast<std::size_t>(i)];
          gui::PushStyleColor(ImGuiCol_Text, imgui::color(colors[category(records[l.id % records.size()])]));
          gui::TextUnformatted(l.text.empty() ? " " : l.text.c_str());
          gui::PopStyleColor();
        }
      if (scroll && old != cursor)
        gui::SetScrollY(static_cast<float>(lines.size()) * gui::GetTextLineHeightWithSpacing());
    }
    gui::EndChild();
    auto ms = chrono::duration_cast<chrono::milliseconds>(Clock::now() - start).count();
    gui::TextUnformatted(
      std::format("Time elapsed: {}:{:02}:{:02}.{:03}", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000)
        .c_str()
    );
  }

  auto info(Info const& data, std::string const& version, std::string_view backend, int w, int h) const -> void {
    if (!gui::BeginTable(
          "Runtime",
          2,
          static_cast<int>(
            static_cast<unsigned>(ImGuiTableFlags_Resizable)
            | static_cast<unsigned>(ImGuiTableFlags_ScrollY)
            | static_cast<unsigned>(ImGuiTableFlags_RowBg)
            | static_cast<unsigned>(ImGuiTableFlags_Borders)
          )
        ))
      return;
    gui::TableSetupColumn("Info");
    gui::TableSetupColumn("Data");
    gui::TableSetupScrollFreeze(0, 1);
    gui::TableHeadersRow();
    auto row = [](char const* name, auto const& value) {
      gui::TableNextRow();
      gui::TableNextColumn();
      gui::TextUnformatted(name);
      gui::TableNextColumn();
      gui::TextUnformatted(std::format("{}", value).c_str());
    };
    row("Version", version);
    row("Backend", backend);
    row("Logic FPS", std::format("{:.2f}", data.logic_fps));
    row("Render FPS", std::format("{:.2f}", data.fps));
    row("Present FPS", std::format("{:.2f}", data.present_fps));
    row("Screen", std::format("{}x{}", w, h));
    row("Font cache", data.fonts);
    row("Task count", data.tasks);
    row("Object count", data.objects);
    row("Shot count", data.shots);
    row("Enemy count", data.enemies);
    row("Item count", data.items);
    row("Intersection count", data.intersections);
    row("Rand seed", data.seed);
    row(
      "Pending retirements",
      std::format("{} (debt {}, fence {}, cooling {})", data.pending, data.debt, data.waiting, data.cooling)
    );
    gui::EndTable();
  }
};

Overlay::Overlay() = default;

Overlay::~Overlay() {
  if (file_) file_->remove_sink(sink_id_);
}

auto Overlay::show_debug(bool enabled) -> void {
  if (state_) {
    state_->enabled[0] = enabled;
    state_->refresh    = true;
  }
}

auto Overlay::copy_text() const -> std::string {
  std::string text;
  if (state_)
    for (auto const& line: state_->lines) text.append(line.text).append("\n");
  return text;
}

auto Overlay::attach(log::FileLog& file, std::string version, bool open, bool hide_cursor, SDL_Window* window) -> void {
  window_ = window;
  ring_   = std::make_unique<log::Ring>();
  if (file_) file_->remove_sink(sink_id_);
  show(false);
  state_.reset();
  file_        = &file;
  sink_id_     = file.add_sink([sink = ring_](log::Record const& r) { sink->push(r); }, log::Level::debug);
  version_     = std::move(version);
  hide_cursor_ = hide_cursor;
  show(open);
}

auto Overlay::set_theme(config_ui::ThemeMode mode) noexcept -> void {
  if (theme_ == mode) return;
  theme_ = mode;
  if (state_) state_->scale = 0;
}

auto Overlay::show(bool open) -> void {
  if (!ring_ || visible_ == open) return;
  visible_    = open;
  text_input_ = false;
  if (visible_ && !state_) state_ = std::make_unique<State>();
  state_->host.activate();
  if (!visible_) {
    gui::GetIO().ClearEventsQueue();
    gui::GetIO().ClearInputKeys();
    gui::GetIO().ClearInputMouse();
  }
  if (hide_cursor_) {
    if (open) SDL_ShowCursor();
    else SDL_HideCursor();
  }
}

auto Overlay::select(Panel panel, std::string_view filter) -> void {
  if (!visible_) return;
  state_->host.activate();
  state_->requested = panel;
  auto& buf         = state_->filter.InputBuf;
  auto  count       = ranges::min(filter.size(), sizeof(buf) - 1);
  ranges::copy(filter.substr(0, count), buf);
  buf[count] = 0;
  state_->filter.Build();
  state_->refresh = true;
}

auto Overlay::event(SDL_Event const& e) -> bool {
  if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F3) {
    if (!e.key.repeat) show(!visible_);
    return true;
  }
  if (!visible_) return false;
  return state_->host.event(e);
}

auto Overlay::render(
  presentation::Output&   output,
  int                     width,
  int                     height,
  float                   dpi,
  gfx::RenderTargetHandle target,
  float                   ui_nits
) -> status {
  stats_.draws = stats_.passes = 0;
  if (!visible_ || !output.active() || width <= 0 || height <= 0) return {};
  auto& s = *state_;
  s.host.activate();
  auto* window = window_;
  dpi          = ranges::max(dpi, 1.f);
  if (s.scale != dpi) {
    imgui::apply_theme(theme_, dpi);
    s.scale = dpi;
  }
  s.host.begin({width, height, window ? SDL_GetWindowPixelDensity(window) : 1.f});
  ++stats_.frames;
  gui::SetNextWindowPos({8, 8}, ImGuiCond_FirstUseEver);
  gui::SetNextWindowSize(
    {ranges::min(static_cast<float>(width - 16), 800 * dpi), ranges::min(static_cast<float>(height - 16), 540 * dpi)},
    ImGuiCond_FirstUseEver
  );
  auto const display = gui::GetIO().DisplaySize;
  gui::SetNextWindowSizeConstraints({ranges::min(220 * dpi, display.x), ranges::min(170 * dpi, display.y)}, display);
  bool open = true;
  info_     = false;
  if (gui::Begin("Logger", &open) && gui::BeginTabBar("Panels")) {
    auto panel = [&](Panel id, char const* name, auto&& paint) {
      if (gui::BeginTabItem(name, nullptr, s.requested == id ? ImGuiTabItemFlags_SetSelected : 0)) {
        info_ = id == Panel::info;
        paint();
        gui::EndTabItem();
      }
    };
    panel(Panel::events, "Log", [&] { s.events(*ring_, stats_, *this); });
    panel(Panel::info, "Info", [&] { s.info(snapshot, version_, backend_name(output.backend()), width, height); });
    if (!s.requested || info_ == (*s.requested == Panel::info)) s.requested.reset();
    gui::EndTabBar();
  }
  gui::End();
  if (!open) {
    gui::EndFrame();
    show(false);
    return {};
  }
  auto result = s.host.submit(output, stats_, target, ui_nits);
  text_input_ = gui::GetIO().WantTextInput;
  return result;
}
}  // namespace engine::overlay
