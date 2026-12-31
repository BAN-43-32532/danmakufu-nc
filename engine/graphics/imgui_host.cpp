module dnc.engine.graphics.imgui_host;
import std;
import dnc.vendor.sdl;
import dnc.vendor.imgui;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace engine::imgui {
namespace gfx = graphics;

auto color(std::uint32_t rgb) noexcept -> ImVec4 {
  return {
    static_cast<float>(rgb >> 16U) / 255.f,
    static_cast<float>((rgb >> 8U) & 255U) / 255.f,
    static_cast<float>(rgb & 255U) / 255.f,
    1
  };
}

auto apply_theme(config_ui::ThemeMode mode, float scale) -> void {
  auto const palette = config_ui::palette_for(mode);
  ImGuiStyle s;
  // Both tools use the project palette. Derive intermediate shades from it
  // so table selections, check marks and progress bars stay in the same theme.
  auto       blend = [](std::array<std::uint32_t, 2> endpoints, float t) {
    auto const [a, b] = endpoints;
    auto x = color(a), y = color(b);
    return ImVec4{std::lerp(x.x, y.x, t), std::lerp(x.y, y.y, t), std::lerp(x.z, y.z, t), 1};
  };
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
  bool const dark                           = mode == config_ui::ThemeMode::dark;
  bool const light                          = mode == config_ui::ThemeMode::light;
  c[ImGuiCol_Border] = c[ImGuiCol_TableBorderLight] = c[ImGuiCol_Separator] = color(palette.border);
  c[ImGuiCol_TableBorderStrong] = color(dark ? palette.border : light ? 0xb3b9c3 : palette.border);
  c[ImGuiCol_TableRowBg]        = color(palette.panel_bg);
  c[ImGuiCol_TableRowBgAlt]     = color(dark ? 0x1e2024 : light ? 0xf5f6f8 : 0x181818);
  c[ImGuiCol_TableHeaderBg] = c[ImGuiCol_Button] = c[ImGuiCol_FrameBg] = color(palette.control_bg);
  c[ImGuiCol_ButtonHovered] = c[ImGuiCol_FrameBgHovered] = color(palette.control_hover);
  c[ImGuiCol_ButtonActive] = c[ImGuiCol_FrameBgActive] = color(palette.control_active);
  c[ImGuiCol_Header]                                   = color(palette.control_hover);
  c[ImGuiCol_HeaderHovered]                            = color(palette.control_active);
  c[ImGuiCol_HeaderActive]                             = blend({palette.control_active, palette.text}, .12f);
  c[ImGuiCol_TextLink] = c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] =
    c[ImGuiCol_NavCursor]                                               = color(palette.accent);
  c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgCollapsed] = c[ImGuiCol_MenuBarBg] = c[ImGuiCol_TabDimmed] =
    color(palette.panel_bg);
  c[ImGuiCol_ScrollbarBg]   = color(palette.window_bg);
  c[ImGuiCol_TitleBgActive] = c[ImGuiCol_ResizeGrip] = c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmedSelected] =
    color(palette.control_bg);
  c[ImGuiCol_ResizeGripHovered] = c[ImGuiCol_TabHovered] = color(palette.control_hover);
  c[ImGuiCol_ResizeGripActive] = c[ImGuiCol_TabSelected] = c[ImGuiCol_CheckboxSelectedBg] =
    color(palette.control_active);
  c[ImGuiCol_SeparatorHovered] = c[ImGuiCol_SeparatorActive] = c[ImGuiCol_TabSelectedOverline] =
    c[ImGuiCol_InputTextCursor] = c[ImGuiCol_PlotLinesHovered] = c[ImGuiCol_DragDropTarget] =
      c[ImGuiCol_UnsavedMarker] = c[ImGuiCol_NavWindowingHighlight] = color(palette.accent);
  c[ImGuiCol_TabDimmedSelectedOverline] = c[ImGuiCol_PlotLines] = color(palette.muted_text);
  c[ImGuiCol_PlotHistogram]                                     = c[ImGuiCol_PlotHistogramHovered] =
    blend({palette.control_active, palette.muted_text}, light ? .36f : .18f);
  c[ImGuiCol_ScrollbarGrab]        = color(dark ? palette.control_bg : light ? 0xaeb5bf : 0x888888);
  c[ImGuiCol_ScrollbarGrabHovered] = color(dark ? palette.control_hover : light ? 0x9199a6 : 0xcccccc);
  c[ImGuiCol_ScrollbarGrabActive]  = color(dark ? palette.control_active : light ? 0x737d8a : 0xffffff);
  s.DisabledAlpha                  = .68f;
  c[ImGuiCol_TreeLines]            = color(palette.border);
  auto selection                   = color(palette.accent);
  selection.w                      = .22f;
  c[ImGuiCol_TextSelectedBg] = c[ImGuiCol_DragDropTargetBg] = selection;
  c[ImGuiCol_NavWindowingDimBg] =
    c[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, mode == config_ui::ThemeMode::light ? .28f : .55f};
  gui::GetStyle()                = s;
}

namespace {
using Clock = chrono::steady_clock;

auto key(SDL_Scancode code) -> ImGuiKey {
  if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z)
    return static_cast<ImGuiKey>(ImGuiKey_A + (code - SDL_SCANCODE_A));
  if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9)
    return static_cast<ImGuiKey>(ImGuiKey_1 + (code - SDL_SCANCODE_1));
  if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12)
    return static_cast<ImGuiKey>(ImGuiKey_F1 + (code - SDL_SCANCODE_F1));
  if (code >= SDL_SCANCODE_F13 && code <= SDL_SCANCODE_F24)
    return static_cast<ImGuiKey>(ImGuiKey_F13 + (code - SDL_SCANCODE_F13));
  if (code >= SDL_SCANCODE_KP_1 && code <= SDL_SCANCODE_KP_9)
    return static_cast<ImGuiKey>(ImGuiKey_Keypad1 + (code - SDL_SCANCODE_KP_1));
  switch (code) {
  case SDL_SCANCODE_KP_0        : return ImGuiKey_Keypad0;
  case SDL_SCANCODE_KP_PERIOD   : return ImGuiKey_KeypadDecimal;
  case SDL_SCANCODE_KP_DIVIDE   : return ImGuiKey_KeypadDivide;
  case SDL_SCANCODE_KP_MULTIPLY : return ImGuiKey_KeypadMultiply;
  case SDL_SCANCODE_KP_MINUS    : return ImGuiKey_KeypadSubtract;
  case SDL_SCANCODE_KP_PLUS     : return ImGuiKey_KeypadAdd;
  case SDL_SCANCODE_KP_EQUALS   : return ImGuiKey_KeypadEqual;
  case SDL_SCANCODE_APOSTROPHE  : return ImGuiKey_Apostrophe;
  case SDL_SCANCODE_COMMA       : return ImGuiKey_Comma;
  case SDL_SCANCODE_MINUS       : return ImGuiKey_Minus;
  case SDL_SCANCODE_PERIOD      : return ImGuiKey_Period;
  case SDL_SCANCODE_SLASH       : return ImGuiKey_Slash;
  case SDL_SCANCODE_SEMICOLON   : return ImGuiKey_Semicolon;
  case SDL_SCANCODE_EQUALS      : return ImGuiKey_Equal;
  case SDL_SCANCODE_LEFTBRACKET : return ImGuiKey_LeftBracket;
  case SDL_SCANCODE_BACKSLASH   : return ImGuiKey_Backslash;
  case SDL_SCANCODE_RIGHTBRACKET: return ImGuiKey_RightBracket;
  case SDL_SCANCODE_GRAVE       : return ImGuiKey_GraveAccent;
  case SDL_SCANCODE_CAPSLOCK    : return ImGuiKey_CapsLock;
  case SDL_SCANCODE_SCROLLLOCK  : return ImGuiKey_ScrollLock;
  case SDL_SCANCODE_NUMLOCKCLEAR: return ImGuiKey_NumLock;
  case SDL_SCANCODE_PRINTSCREEN : return ImGuiKey_PrintScreen;
  case SDL_SCANCODE_PAUSE       : return ImGuiKey_Pause;
  case SDL_SCANCODE_APPLICATION : return ImGuiKey_Menu;
  case SDL_SCANCODE_0           : return ImGuiKey_0;
  case SDL_SCANCODE_TAB         : return ImGuiKey_Tab;
  case SDL_SCANCODE_RETURN      : return ImGuiKey_Enter;
  case SDL_SCANCODE_ESCAPE      : return ImGuiKey_Escape;
  case SDL_SCANCODE_SPACE       : return ImGuiKey_Space;
  case SDL_SCANCODE_DELETE      : return ImGuiKey_Delete;
  case SDL_SCANCODE_BACKSPACE   : return ImGuiKey_Backspace;
  case SDL_SCANCODE_UP          : return ImGuiKey_UpArrow;
  case SDL_SCANCODE_DOWN        : return ImGuiKey_DownArrow;
  case SDL_SCANCODE_LEFT        : return ImGuiKey_LeftArrow;
  case SDL_SCANCODE_RIGHT       : return ImGuiKey_RightArrow;
  case SDL_SCANCODE_HOME        : return ImGuiKey_Home;
  case SDL_SCANCODE_END         : return ImGuiKey_End;
  case SDL_SCANCODE_PAGEUP      : return ImGuiKey_PageUp;
  case SDL_SCANCODE_PAGEDOWN    : return ImGuiKey_PageDown;
  case SDL_SCANCODE_LCTRL       : return ImGuiKey_LeftCtrl;
  case SDL_SCANCODE_RCTRL       : return ImGuiKey_RightCtrl;
  case SDL_SCANCODE_LSHIFT      : return ImGuiKey_LeftShift;
  case SDL_SCANCODE_RSHIFT      : return ImGuiKey_RightShift;
  case SDL_SCANCODE_LALT        : return ImGuiKey_LeftAlt;
  case SDL_SCANCODE_RALT        : return ImGuiKey_RightAlt;
  case SDL_SCANCODE_LGUI        : return ImGuiKey_LeftSuper;
  case SDL_SCANCODE_RGUI        : return ImGuiKey_RightSuper;
  case SDL_SCANCODE_INSERT      : return ImGuiKey_Insert;
  case SDL_SCANCODE_KP_ENTER    : return ImGuiKey_KeypadEnter;
  default                       : return ImGuiKey_None;
  }
}

auto upload(ImDrawData& data, auto& gpu, bool rebuilt, Stats& stats) -> status {
  if (!data.Textures) return {};
  for (auto* t: *data.Textures) {
    if (t->Status == ImTextureStatus_Destroyed) continue;
    if (!rebuilt && t->Status == ImTextureStatus_OK) continue;
    if (!rebuilt && t->TexID != invalid_texture_id) {
      auto expired = gpu.destroy_texture(std::bit_cast<gfx::TextureHandle>(t->TexID));
      if (!expired) return expired;
    }
    t->SetTexID(invalid_texture_id);
    if (t->Status == ImTextureStatus_WantDestroy) {
      t->SetStatus(ImTextureStatus_Destroyed);
      continue;
    }
    auto tex = gpu.create_texture(
      static_cast<std::uint32_t>(t->Width),
      static_cast<std::uint32_t>(t->Height),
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

static_assert(sizeof(ImDrawIdx) == sizeof(std::uint16_t));

// Draw lists and their indices remain valid until the synchronous submit returns.
auto
convert(ImDrawData const& data, std::vector<gfx::Vertex2d>& vertices, gfx::RenderPass& pass, gfx::TextureHandle encoded)
  -> void {
  vertices.clear();
  vertices.reserve(static_cast<std::size_t>(data.TotalVtxCount));
  pass.draws.clear();
  for (auto const* list: data.CmdLists) {
    auto const base = vertices.size();
    for (auto const& v: list->VtxBuffer) {
      auto const c = v.col;
      vertices.push_back(
        {v.pos.x - data.DisplayPos.x,
         v.pos.y - data.DisplayPos.y,
         0,
         v.uv.x,
         v.uv.y,
         (c & 0xff00ff00u) | ((c & 255u) << 16u) | ((c >> 16u) & 255u)}
      );
    }
    auto const stream = std::span(vertices).subspan(base);
    for (auto const& cmd: list->CmdBuffer) {
      if (cmd.UserCallback || !cmd.ElemCount) continue;
      auto const& clip   = cmd.ClipRect;
      int         x      = ranges::max(0, static_cast<int>(clip.x - data.DisplayPos.x)),
                  y      = ranges::max(0, static_cast<int>(clip.y - data.DisplayPos.y));
      int         right  = ranges::min(pass.viewport.right, static_cast<int>(clip.z - data.DisplayPos.x)),
                  bottom = ranges::min(pass.viewport.bottom, static_cast<int>(clip.w - data.DisplayPos.y));
      if (x >= right || y >= bottom) continue;
      auto& draw       = pass.draws.emplace_back();
      draw.texture     = std::bit_cast<gfx::TextureHandle>(cmd.GetTexID());
      draw.blend       = gfx::blend_mode::alpha;
      draw.sampler     = gfx::sampler_mode::linear_clamp;
      draw.scratch     = stream;
      draw.indices     = {list->IdxBuffer.Data + cmd.IdxOffset, cmd.ElemCount};
      draw.base_vertex = static_cast<std::int32_t>(cmd.VtxOffset);
      draw.scissor     = {x, y, right, bottom};
      draw.pre_encoded = encoded.generation && draw.texture == encoded;
    }
  }
}
}  // namespace

struct Host::State {
  ImGuiContext*              context = gui::CreateContext();
  Clock::time_point          last    = Clock::now();
  std::uint64_t              generation{};
  std::string                clipboard;
  std::vector<gfx::Vertex2d> vertices;
  gfx::RenderFrame           frame;
  int                        width{}, height{};
  float                      mouse_scale{1};

  State() {
    gui::SetCurrentContext(context);
    auto& io        = gui::GetIO();
    io.IniFilename  = nullptr;
    io.LogFilename  = nullptr;
    io.BackendFlags = static_cast<int>(
      static_cast<unsigned>(io.BackendFlags)
      | static_cast<unsigned>(ImGuiBackendFlags_RendererHasTextures)
      | static_cast<unsigned>(ImGuiBackendFlags_RendererHasVtxOffset)
    );
    auto& platform                       = gui::GetPlatformIO();
    platform.Platform_ClipboardUserData  = this;
    platform.Platform_SetClipboardTextFn = [](ImGuiContext*, char const* text) { SDL_SetClipboardText(text); };
    platform.Platform_GetClipboardTextFn = [](ImGuiContext*) -> char const* {
      auto& self     = *static_cast<State*>(gui::GetPlatformIO().Platform_ClipboardUserData);
      auto* text     = SDL_GetClipboardText();
      self.clipboard = text ? text : "";
      SDL_free(text);
      return self.clipboard.c_str();
    };
    // Dynamic glyphs come from the first font with coverage, including Japanese-only kanji.
    ImFontConfig font;
    auto         add = [&](std::string const& path) {
      SDL_PathInfo info{};
      if (!SDL_GetPathInfo(path.c_str(), &info) || !io.Fonts->AddFontFromFileTTF(path.c_str(), 16, &font)) return false;
      font.MergeMode = true;
      return true;
    };
    // SDL's environment keys retain the spelling inherited from the parent process.
    auto const* windows = SDL_getenv("SystemRoot");
    if (!windows) windows = SDL_getenv("windir");
    if (!windows) windows = SDL_getenv("WINDIR");
    if (windows) {
      auto load = [&](char const* name) { return add(std::format("{}/Fonts/{}", windows, name)); };
      if (!load("msyh.ttc")) load("simsun.ttc");
      if (!load("YuGothR.ttc") && !load("meiryo.ttc")) load("msgothic.ttc");
      load("segoeui.ttf");
    } else {
      if (!add("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"))
        add("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc");
      add("/System/Library/Fonts/PingFang.ttc");
      add("/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc");
    }
    if (!font.MergeMode) io.Fonts->AddFontDefault();
  }

  presentation::Output* owner{};
  std::weak_ptr<int>    lifetime;

  auto release() -> void {
    if (!owner || lifetime.expired() || !owner->active() || owner->generation() != generation) return;
    owner->visit([](auto& gpu) {
      for (auto* texture: gui::GetPlatformIO().Textures) {
        if (texture->TexID == invalid_texture_id) continue;
        auto result = gpu.destroy_texture(std::bit_cast<gfx::TextureHandle>(texture->TexID));
        if (result) texture->SetTexID(invalid_texture_id);
      }
    });
  }

  ~State() {
    auto* previous = gui::GetCurrentContext();
    gui::SetCurrentContext(context);
    release();
    gui::DestroyContext(context);
    if (previous != context) gui::SetCurrentContext(previous);
  }
};

Host::Host(): state_(std::make_unique<State>()) {}

Host::~Host() = default;

auto Host::activate() const noexcept -> void { gui::SetCurrentContext(state_->context); }

auto Host::event(SDL_Event const& e) -> bool {
  activate();
  auto& io = gui::GetIO();
  switch (e.type) {
  case SDL_EVENT_WINDOW_FOCUS_LOST  :
  case SDL_EVENT_WINDOW_FOCUS_GAINED: io.AddFocusEvent(e.type == SDL_EVENT_WINDOW_FOCUS_GAINED); return false;
  case SDL_EVENT_TEXT_INPUT         : io.AddInputCharactersUTF8(e.text.text); return io.WantTextInput;
  case SDL_EVENT_KEY_UP             :
  case SDL_EVENT_KEY_DOWN           : {
    auto k = key(e.key.scancode);
    io.AddKeyEvent(ImGuiMod_Ctrl, (e.key.mod & sdl::kmod_ctrl) != 0);
    io.AddKeyEvent(ImGuiMod_Shift, (e.key.mod & sdl::kmod_shift) != 0);
    io.AddKeyEvent(ImGuiMod_Alt, (e.key.mod & sdl::kmod_alt) != 0);
    io.AddKeyEvent(ImGuiMod_Super, (e.key.mod & sdl::kmod_gui) != 0);
    if (k != ImGuiKey_None) io.AddKeyEvent(k, e.type == SDL_EVENT_KEY_DOWN);
    return io.WantCaptureKeyboard && e.type == SDL_EVENT_KEY_DOWN;
  }
  case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    io.AddMousePosEvent(-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max());
    return false;
  case SDL_EVENT_MOUSE_MOTION:
    io.AddMousePosEvent(e.motion.x * state_->mouse_scale, e.motion.y * state_->mouse_scale);
    return io.WantCaptureMouse;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP  : {
    auto button = e.button.button;
    int  n      = button == sdl::button_left   ? 0
                : button == sdl::button_right  ? 1
                : button == sdl::button_middle ? 2
                                               : static_cast<int>(button) - 1;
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

auto Host::begin(Display display) -> void {
  auto const [width, height, density] = display;
  activate();
  auto& s        = *state_;
  s.width        = width;
  s.height       = height;
  s.mouse_scale  = density;
  auto& io       = gui::GetIO();
  io.DisplaySize = {static_cast<float>(width), static_cast<float>(height)};
  auto now       = Clock::now();
  io.DeltaTime   = ranges::clamp(chrono::duration<float>(now - s.last).count(), .001f, .25f);
  s.last         = now;
  gui::NewFrame();
}

auto Host::submit(
  presentation::Output&   output,
  Stats&                  stats,
  gfx::RenderTargetHandle target,
  float                   ui_nits,
  gfx::TextureHandle      encoded
) -> status {
  activate();
  gui::Render();
  auto&      s       = *state_;
  auto&      data    = *gui::GetDrawData();
  bool const changed = s.owner != &output || s.lifetime.expired() || s.generation != output.generation();
  if (changed) {
    s.release();
    s.owner      = &output;
    s.lifetime   = output.lifetime();
    s.generation = output.generation();
  }
  return output.visit([&](auto& gpu) -> status {
    auto updated = upload(data, gpu, changed, stats);
    if (!updated) return updated;
    s.generation = output.generation();
    auto& frame  = s.frame;
    if (frame.passes.empty()) frame.passes.emplace_back();
    auto& pass          = frame.passes.front();
    pass.target         = target;
    pass.clear.enabled  = false;
    pass.viewport       = {0, 0, s.width, s.height};
    pass.logical_width  = static_cast<float>(s.width);
    pass.logical_height = static_cast<float>(s.height);
    pass.ui_nits        = ui_nits;
    convert(data, s.vertices, pass, encoded);
    stats.draws = pass.draws.size();
    if (!stats.draws) frame.passes.clear();
    stats.passes = frame.passes.size();
    if (!stats.passes) return {};
    return gpu.submit(frame);
  });
}
}  // namespace engine::imgui
