module;
#include <cstddef>
#include <imgui.h>
#include <SDL3/SDL.h>

module dnc.engine.graphics.overlay;
import std;
import dnc.engine.assets.unicode;

namespace engine::overlay {
namespace gfx = graphics;

void startup(log::FileLog& file, std::string_view version, Startup const& s, presentation::Options const& options) {
  file.write(version, log::Level::info, "app");
  constexpr std::array fps{"normal", "1/2", "1/3", "auto"};
  auto                 package = text::to_utf8(log::sanitize_path({.path = s.package, .root = s.root})).value_or("");
  file.write(
    std::format(
      "screen_mode={} logical_size={}x{} window_size={}x{} fps_mode={} log_window={} log_file={} mouse_visible={} "
      "pad_index={} package_script=[{}]",
      s.fullscreen ? "fullscreen" : "window",
      s.width,
      s.height,
      s.window_width,
      s.window_height,
      fps[std::clamp(s.fps, 0, 3)],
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
  constexpr std::array names{"balanced", "crisp", "hd_smooth", "pixel_art", "classic", "custom"};
  std::string          result;
  for (auto key:
       {"backend",
        "gpu",
        "gpu_boost",
        "vsync",
        "sprite_filter",
        "filter",
        "cas",
        "cas_sharpness",
        "fxaa",
        "fxaa_strength",
        "script_codepage",
        "ui_language",
        "auto_update"})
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
using Clock = std::chrono::steady_clock;
// ImGui packs RGBA in little-endian byte order.
constexpr std::array colors{0xff907864u, 0xff400000u, 0xff0080ffu, 0xff1818ffu, 0xffc02000u};
constexpr std::array labels{"Debug", "Info", "Warning", "Error", "Script"};

auto category(log::Record const& r) -> std::size_t { return r.channel == "script" ? 4 : std::to_underlying(r.level); }

void style(float scale) {
  ImGuiStyle value;
  ImGui::StyleColorsLight(&value);
  value.ChildBorderSize = value.FrameBorderSize = value.PopupBorderSize = value.TabBorderSize = value.WindowBorderSize =
    1;
  value.ChildRounding = value.FrameRounding = value.GrabRounding = value.PopupRounding = value.ScrollbarRounding =
    value.TabRounding = value.WindowRounding = 0;
  value.ScaleAllSizes(scale);
  ImVec4 const light{.62f, .80f, 1, 1}, dark{.06f, .53f, .98f, 1};
  auto&        c            = value.Colors;
  c[ImGuiCol_Button]        = {.73f, .73f, .73f, .4f};
  c[ImGuiCol_ButtonHovered] = c[ImGuiCol_TabHovered] = c[ImGuiCol_ScrollbarGrabHovered] = c[ImGuiCol_FrameBgHovered] =
    light;
  c[ImGuiCol_ButtonActive] = c[ImGuiCol_FrameBgActive] = dark;
  c[ImGuiCol_TabSelected]                              = {.70f, .70f, 1, 1};
  value.FontScaleDpi                                   = scale;
  ImGui::GetStyle()                                    = value;
}

auto key(SDL_Scancode code) -> ImGuiKey {
  if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z)
    return static_cast<ImGuiKey>(ImGuiKey_A + (code - SDL_SCANCODE_A));
  if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9)
    return static_cast<ImGuiKey>(ImGuiKey_1 + (code - SDL_SCANCODE_1));
  switch (code) {
  case SDL_SCANCODE_0        : return ImGuiKey_0;
  case SDL_SCANCODE_TAB      : return ImGuiKey_Tab;
  case SDL_SCANCODE_RETURN   : return ImGuiKey_Enter;
  case SDL_SCANCODE_ESCAPE   : return ImGuiKey_Escape;
  case SDL_SCANCODE_SPACE    : return ImGuiKey_Space;
  case SDL_SCANCODE_DELETE   : return ImGuiKey_Delete;
  case SDL_SCANCODE_BACKSPACE: return ImGuiKey_Backspace;
  case SDL_SCANCODE_UP       : return ImGuiKey_UpArrow;
  case SDL_SCANCODE_DOWN     : return ImGuiKey_DownArrow;
  case SDL_SCANCODE_LEFT     : return ImGuiKey_LeftArrow;
  case SDL_SCANCODE_RIGHT    : return ImGuiKey_RightArrow;
  case SDL_SCANCODE_HOME     : return ImGuiKey_Home;
  case SDL_SCANCODE_END      : return ImGuiKey_End;
  case SDL_SCANCODE_PAGEUP   : return ImGuiKey_PageUp;
  case SDL_SCANCODE_PAGEDOWN : return ImGuiKey_PageDown;
  default                    : return ImGuiKey_None;
  }
}

auto upload(ImDrawData& data, auto& gpu, bool rebuilt, Stats& stats) -> status {
  for (auto* t: *data.Textures) {
    if (t->Status == ImTextureStatus_Destroyed) continue;
    if (!rebuilt && t->Status == ImTextureStatus_OK) continue;
    if (!rebuilt && t->TexID != ImTextureID_Invalid) {
      auto expired = gpu.destroy_texture(std::bit_cast<gfx::TextureHandle>(t->TexID));
      if (!expired) return expired;
    }
    t->SetTexID(ImTextureID_Invalid);
    if (t->Status == ImTextureStatus_WantDestroy) {
      t->SetStatus(ImTextureStatus_Destroyed);
      continue;
    }
    auto tex = gpu.create_texture(
      t->Width,
      t->Height,
      gfx::pixel_format::rgba8_unorm,
      std::as_bytes(std::span(t->Pixels, static_cast<std::size_t>(t->GetSizeInBytes())))
    );
    if (!tex) return std::unexpected(tex.error());
    t->SetTexID(std::bit_cast<ImTextureID>(*tex));
    t->SetStatus(ImTextureStatus_OK);
    ++stats.uploads;
  }
  return {};
}

// The viewport supplies the hardware clip. Express pixel coordinates relative to its origin.
auto convert(ImDrawData const& data, int width, int height, gfx::RenderTargetHandle target) -> gfx::RenderFrame {
  gfx::RenderFrame frame;
  for (auto const* list: data.CmdLists)
    for (auto const& cmd: list->CmdBuffer) {
      if (cmd.UserCallback || !cmd.ElemCount) continue;
      auto const& clip = cmd.ClipRect;
      int         x = std::max(0, int(clip.x - data.DisplayPos.x)), y = std::max(0, int(clip.y - data.DisplayPos.y));
      int         right  = std::min(width, int(clip.z - data.DisplayPos.x)),
                  bottom = std::min(height, int(clip.w - data.DisplayPos.y));
      if (x >= right || y >= bottom) continue;
      auto& pass          = frame.passes.emplace_back();
      pass.target         = target;
      pass.clear.enabled  = false;
      pass.viewport       = {x, y, right, bottom};
      pass.logical_width  = float(right - x);
      pass.logical_height = float(bottom - y);
      auto& draw          = pass.draws.emplace_back();
      draw.texture        = std::bit_cast<gfx::TextureHandle>(cmd.GetTexID());
      draw.blend          = gfx::blend_mode::alpha;
      draw.sampler        = gfx::sampler_mode::linear_clamp;
      draw.vertices.reserve(cmd.ElemCount);
      for (unsigned i = 0; i < cmd.ElemCount; ++i) {
        auto const& v = list->VtxBuffer[int(cmd.VtxOffset + list->IdxBuffer[int(cmd.IdxOffset + i)])];
        auto        c = v.col;
        draw.vertices.push_back(
          {v.pos.x - data.DisplayPos.x - float(x),
           v.pos.y - data.DisplayPos.y - float(y),
           0,
           v.uv.x,
           v.uv.y,
           (c & 0xff00ff00u) | ((c & 255u) << 16u) | ((c >> 16u) & 255u)}
        );
      }
    }
  return frame;
}
}  // namespace

struct Overlay::State {
  ImGuiContext*                                     context = ImGui::CreateContext();
  Clock::time_point                                 start = Clock::now(), last = start;
  std::array<log::Ring::Entry, log::Ring::capacity> records;
  std::uint64_t                                     cursor{}, first{}, generation{};
  std::array<bool, 5>                               enabled{false, true, true, true, true};
  bool                                              scroll = true, refresh = true;
  std::optional<Panel>                              requested;
  ImGuiTextFilter                                   filter;
  std::string                                       clipboard;
  float                                             scale{}, mouse_scale = 1;

  struct Line {
    std::uint64_t id;
    std::string   text;
  };

  std::vector<Line> lines;

  State() {
    ImGui::SetCurrentContext(context);
    auto& io        = ImGui::GetIO();
    io.IniFilename  = nullptr;
    io.LogFilename  = nullptr;
    io.BackendFlags = int(
      unsigned(io.BackendFlags)
      | unsigned(ImGuiBackendFlags_RendererHasTextures)
      | unsigned(ImGuiBackendFlags_RendererHasVtxOffset)
    );
    auto& platform                       = ImGui::GetPlatformIO();
    platform.Platform_ClipboardUserData  = this;
    platform.Platform_SetClipboardTextFn = [](ImGuiContext*, char const* text) { SDL_SetClipboardText(text); };
    platform.Platform_GetClipboardTextFn = [](ImGuiContext*) -> char const* {
      auto& self     = *static_cast<State*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
      auto* text     = SDL_GetClipboardText();
      self.clipboard = text ? text : "";
      SDL_free(text);
      return self.clipboard.c_str();
    };
    if (auto const* windows = SDL_getenv("WINDIR")) {
      for (auto name: {"msyh.ttc", "msgothic.ttc", "meiryo.ttc", "simsun.ttc", "segoeui.ttf"}) {
        auto         path = std::format("{}/Fonts/{}", windows, name);
        SDL_PathInfo info{};
        if (SDL_GetPathInfo(path.c_str(), &info) && io.Fonts->AddFontFromFileTTF(path.c_str(), 16)) break;
      }
    }
  }

  ~State() { ImGui::DestroyContext(context); }

  void update(log::Ring const& ring) {
    auto old = cursor;
    cursor   = ring.read(cursor, [&](auto seq, auto const& entry) { records[seq % records.size()] = entry; });
    if (cursor > records.size()) first = std::max(first, cursor - records.size());
    if (refresh) {
      lines.clear();
      old     = first;
      refresh = false;
    } else if (!lines.empty() && lines.front().id < first)
      std::erase_if(lines, [&](auto const& l) { return l.id < first; });
    for (auto id = std::max(first, old); id < cursor; ++id) {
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

  void events(log::Ring const& ring, Stats& stats, Overlay const& ui) {
    bool clear = ImGui::Button("Clear");
    ImGui::SameLine();
    bool copy = ImGui::Button("Copy");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (filter.DrawWithHint("##Filter", "Filter")) refresh = true;
    for (std::size_t i = 0; i < enabled.size(); ++i) {
      if (
        i
        && ImGui::GetItemRectMax().x + ImGui::CalcTextSize(labels[i]).x + 48 * scale
             < ImGui::GetWindowPos().x + ImGui::GetWindowWidth()
      )
        ImGui::SameLine();
      if (ImGui::Checkbox(labels[i], &enabled[i])) refresh = true;
    }
    if (ImGui::GetItemRectMax().x + 148 * scale < ImGui::GetWindowPos().x + ImGui::GetWindowWidth()) ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &scroll);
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
      ImGui::BeginChild(
        "Events",
        {0, -ImGui::GetFrameHeightWithSpacing()},
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_HorizontalScrollbar
      )
    ) {
      ImGuiListClipper clipper;
      clipper.Begin(int(lines.size()), ImGui::GetTextLineHeightWithSpacing());
      while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
          auto const& l = lines[i];
          ImGui::PushStyleColor(ImGuiCol_Text, colors[category(records[l.id % records.size()])]);
          ImGui::TextUnformatted(l.text.empty() ? " " : l.text.c_str());
          ImGui::PopStyleColor();
        }
      if (scroll && old != cursor) ImGui::SetScrollY(float(lines.size()) * ImGui::GetTextLineHeightWithSpacing());
    }
    ImGui::EndChild();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
    ImGui::TextUnformatted(
      std::format("Time elapsed: {}:{:02}:{:02}.{:03}", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000)
        .c_str()
    );
  }

  void info(Info const& data, std::string const& version, std::string const& backend, int w, int h) const {
    if (!ImGui::BeginTable(
          "Runtime",
          2,
          int(
            unsigned(ImGuiTableFlags_Resizable)
            | unsigned(ImGuiTableFlags_ScrollY)
            | unsigned(ImGuiTableFlags_RowBg)
            | unsigned(ImGuiTableFlags_Borders)
          )
        ))
      return;
    ImGui::TableSetupColumn("Info");
    ImGui::TableSetupColumn("Data");
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    auto row = [](char const* name, auto const& value) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(name);
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(std::format("{}", value).c_str());
    };
    row("Version", version);
    row("Backend", backend);
    row("Fps", std::format("{:.2f}", data.fps));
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
    ImGui::EndTable();
  }
};

Overlay::Overlay() = default;

Overlay::~Overlay() {
  if (file_) file_->remove_sink(sink_id_);
}

void Overlay::show_debug(bool enabled) {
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

void Overlay::attach(log::FileLog& file, std::string version, bool open, bool hide_cursor) {
  ring_ = std::make_unique<log::Ring>();
  if (file_) file_->remove_sink(sink_id_);
  show(false);
  state_.reset();
  file_        = &file;
  sink_id_     = file.add_sink([sink = ring_](log::Record const& r) { sink->push(r); }, log::Level::debug);
  version_     = std::move(version);
  hide_cursor_ = hide_cursor;
  show(open);
}

void Overlay::show(bool open) {
  if (!ring_ || visible_ == open) return;
  visible_ = open;
  if (visible_ && !state_) state_ = std::make_unique<State>();
  ImGui::SetCurrentContext(state_->context);
  if (!visible_) {
    ImGui::GetIO().ClearEventsQueue();
    ImGui::GetIO().ClearInputKeys();
    ImGui::GetIO().ClearInputMouse();
  }
  if (auto* window = SDL_GetKeyboardFocus()) {
    if (visible_) SDL_StartTextInput(window);
    else SDL_StopTextInput(window);
  }
  if (hide_cursor_) {
    if (open) SDL_ShowCursor();
    else SDL_HideCursor();
  }
}

void Overlay::select(Panel panel, std::string_view filter) {
  if (!visible_) return;
  ImGui::SetCurrentContext(state_->context);
  state_->requested = panel;
  auto& buf         = state_->filter.InputBuf;
  auto  count       = std::min(filter.size(), sizeof(buf) - 1);
  std::ranges::copy(filter.substr(0, count), buf);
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
  ImGui::SetCurrentContext(state_->context);
  auto& io = ImGui::GetIO();
  switch (e.type) {
  case SDL_EVENT_WINDOW_FOCUS_LOST:
  case SDL_EVENT_WINDOW_FOCUS_GAINED:
    io.AddFocusEvent(e.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
    if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED)
      if (auto* window = SDL_GetWindowFromID(e.window.windowID)) SDL_StartTextInput(window);
    return false;
  case SDL_EVENT_TEXT_INPUT: io.AddInputCharactersUTF8(e.text.text); return io.WantTextInput;
  case SDL_EVENT_KEY_UP    :
  case SDL_EVENT_KEY_DOWN  : {
    auto k = key(e.key.scancode);
    io.AddKeyEvent(ImGuiMod_Ctrl, (e.key.mod & SDL_KMOD_CTRL) != 0);
    io.AddKeyEvent(ImGuiMod_Shift, (e.key.mod & SDL_KMOD_SHIFT) != 0);
    io.AddKeyEvent(ImGuiMod_Alt, (e.key.mod & SDL_KMOD_ALT) != 0);
    if (k != ImGuiKey_None) io.AddKeyEvent(k, e.type == SDL_EVENT_KEY_DOWN);
    return io.WantCaptureKeyboard && e.type == SDL_EVENT_KEY_DOWN;
  }
  case SDL_EVENT_MOUSE_MOTION:
    io.AddMousePosEvent(e.motion.x * state_->mouse_scale, e.motion.y * state_->mouse_scale);
    return io.WantCaptureMouse;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP  : {
    auto button = e.button.button;
    int  n      = button == SDL_BUTTON_LEFT   ? 0
                : button == SDL_BUTTON_RIGHT  ? 1
                : button == SDL_BUTTON_MIDDLE ? 2
                                              : int(button) - 1;
    io.AddMousePosEvent(e.button.x * state_->mouse_scale, e.button.y * state_->mouse_scale);
    if (n >= 0 && n < 5) io.AddMouseButtonEvent(n, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
    return io.WantCaptureMouse && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
  }
  case SDL_EVENT_MOUSE_WHEEL: {
    float sign = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
    io.AddMouseWheelEvent(e.wheel.x * sign, e.wheel.y * sign);
    return io.WantCaptureMouse;
  }
  default: return false;
  }
}

auto Overlay::render(presentation::Output& output, int width, int height, float dpi, gfx::RenderTargetHandle target)
  -> status {
  stats_.draws = 0;
  if (!visible_ || !output.active() || width <= 0 || height <= 0) return {};
  auto& s = *state_;
  ImGui::SetCurrentContext(s.context);
  auto& io       = ImGui::GetIO();
  io.DisplaySize = {float(width), float(height)};
  if (auto* window = SDL_GetKeyboardFocus()) s.mouse_scale = SDL_GetWindowPixelDensity(window);
  auto now     = Clock::now();
  io.DeltaTime = std::clamp(std::chrono::duration<float>(now - s.last).count(), .001f, .25f);
  s.last       = now;
  dpi          = std::max(dpi, 1.f);
  if (s.scale != dpi) {
    style(dpi);
    s.scale = dpi;
  }
  ImGui::NewFrame();
  ++stats_.frames;
  ImGui::SetNextWindowPos({8, 8}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(
    {std::min(float(width - 16), 800 * dpi), std::min(float(height - 16), 540 * dpi)}, ImGuiCond_FirstUseEver
  );
  ImGui::SetNextWindowSizeConstraints({220, 170}, io.DisplaySize);
  bool open = true;
  info_     = false;
  if (ImGui::Begin("Logger", &open) && ImGui::BeginTabBar("Panels")) {
    auto panel = [&](Panel id, char const* name, auto&& paint) {
      if (ImGui::BeginTabItem(name, nullptr, s.requested == id ? ImGuiTabItemFlags_SetSelected : 0)) {
        info_ = id == Panel::info;
        paint();
        ImGui::EndTabItem();
      }
    };
    panel(Panel::events, "Log", [&] { s.events(*ring_, stats_, *this); });
    panel(Panel::info, "Info", [&] {
      constexpr std::array names{"D3D12", "D3D11", "Vulkan"};
      s.info(snapshot, version_, names[std::to_underlying(output.backend())], width, height);
    });
    if (!s.requested || info_ == (*s.requested == Panel::info)) s.requested.reset();
    ImGui::EndTabBar();
  }
  ImGui::End();
  ImGui::Render();
  if (!open) {
    show(false);
    return {};
  }
  auto& data = *ImGui::GetDrawData();
  return output.visit([&](auto& gpu) -> status {
    auto updated = upload(data, gpu, s.generation != output.generation(), stats_);
    if (!updated) return updated;
    s.generation = output.generation();
    auto frame   = convert(data, width, height, target);
    stats_.draws = frame.passes.size();
    if (frame.passes.empty()) return {};
    return gpu.submit(frame);
  });
}
}  // namespace engine::overlay
