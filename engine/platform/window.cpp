module;
#include <version>
#ifdef _WIN32
#  include <windows.h>
// The IMM and TSF headers require Win32 handle declarations.
#  include <imm.h>
#  include <msctf.h>
#endif

module dnc.engine.platform;
import std;
import dnc.engine.session.presentation;
import dnc.vendor.sdl;

namespace engine::platform {
auto normalize_arguments(int argc, char const* const* argv) -> std::vector<std::string_view> {
  if (argc <= 0 || !argv) return {};
  std::vector<std::string_view> arguments;
  arguments.reserve(static_cast<std::size_t>(argc));
  for (int index{}; index < argc; ++index) arguments.emplace_back(argv[index] ? argv[index] : "");
  return arguments;
}

auto default_ui_language() noexcept -> std::string_view {
#ifdef _WIN32
  switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
  case LANG_CHINESE : return "zh-CN";
  case LANG_JAPANESE: return "ja";
  default           : break;
  }
#else
  int                                        count{};
  auto**                                     locales = SDL_GetPreferredLocales(&count);
  std::unique_ptr<void, decltype(&SDL_free)> owner{locales, SDL_free};
  if (locales && count > 0 && locales[0]->language) {
    std::string_view const language{locales[0]->language};
    if (language == "zh") return "zh-CN";
    if (language == "ja") return "ja";
  }
#endif
  return "en";
}

auto high_contrast() noexcept -> bool {
#ifdef _WIN32
  HIGHCONTRASTW value{};
  value.cbSize = sizeof(value);
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(value), &value, 0)
      && (value.dwFlags & HCF_HIGHCONTRASTON) != 0;
#else
  return false;
#endif
}

auto set_window_icon([[maybe_unused]] SDL_Window* target, [[maybe_unused]] WindowIcon kind) noexcept -> void {
#ifdef _WIN32
  auto window = static_cast<HWND>(native_window_handle(target));
  if (!window) return;
  int const icon_id  = kind == WindowIcon::game ? 103 : 100;
  auto      instance = GetModuleHandleW(nullptr);
  auto      load     = [&](int cx, int cy) {
    return static_cast<HICON>(
      LoadImageW(instance, MAKEINTRESOURCEW(icon_id), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR | LR_SHARED)
    );
  };
  if (auto big = load(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON)))
    SendMessageW(window, WM_SETICON, ICON_BIG, std::bit_cast<LPARAM>(big));
  if (auto small = load(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON)))
    SendMessageW(window, WM_SETICON, ICON_SMALL, std::bit_cast<LPARAM>(small));
#endif
}

auto title_bar([[maybe_unused]] SDL_Window* owner, [[maybe_unused]] bool dark) noexcept -> void {
#ifdef _WIN32
  if (!owner) return;
  auto module = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!module) return;
  using SetAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
  auto const address = std::bit_cast<std::uintptr_t>(GetProcAddress(module, "DwmSetWindowAttribute"));
  auto const set     = std::bit_cast<SetAttribute>(address);
  BOOL       value   = dark;
  auto       hwnd    = static_cast<HWND>(native_window_handle(owner));
  if (set && FAILED(set(hwnd, 20, &value, sizeof(value)))) set(hwnd, 19, &value, sizeof(value));
  FreeLibrary(module);
#endif
}

struct Window::Impl {
  SDL_Window* window{};
  bool        video{};
  ImePolicy   ime;
  bool        text_started{};
#ifdef _WIN32
  HWND            hwnd{};
  HIMC            suppressed_context{}, before_text{};
  HMODULE         tsf{};
  ITfThreadMgr*   manager{};
  ITfDocumentMgr* previous{};
  bool            com_initialized{}, detached{};

  auto detach_focus() noexcept -> void {
    if (!tsf) {
      auto const result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
      com_initialized   = result == S_OK || result == S_FALSE;
      if (!com_initialized && result != RPC_E_CHANGED_MODE) return;
      tsf = LoadLibraryExW(L"msctf.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
      if (!tsf) {
        if (com_initialized) CoUninitialize();
        com_initialized = false;
        return;
      }
    }
    if (!manager) {
      auto acquire = [&](char const* name) {
        auto const address = std::bit_cast<std::uintptr_t>(GetProcAddress(tsf, name));
        auto const get     = std::bit_cast<decltype(&TF_CreateThreadMgr)>(address);
        return get && SUCCEEDED(get(&manager)) && manager;
      };
      if (!acquire("TF_GetThreadMgr") && !acquire("TF_CreateThreadMgr")) return;
    }
    // A null previous document can also be a successful association.
    if (manager && !detached) detached = SUCCEEDED(manager->AssociateFocus(hwnd, nullptr, &previous));
  }

  auto restore_focus() noexcept -> void {
    if (!detached) return;
    ITfDocumentMgr* unused{};
    auto const      result = manager->AssociateFocus(hwnd, previous, &unused);
    if (unused) unused->Release();
    if (FAILED(result)) return;
    if (previous) previous->Release();
    previous = nullptr;
    detached = false;
  }
#endif

  auto sync_ime() noexcept -> void {
    if (!window) return;
#ifdef _WIN32
    if (!hwnd) return;
#endif
    if (!ime.start_text()) {
#ifdef _WIN32
      // SDL may disassociate the current context on StopTextInput. Preserve
      // the exact association, including a private desktop's non-default IME.
      auto const previous_context = ImmGetContext(hwnd);
      if (previous_context) ImmReleaseContext(hwnd, previous_context);
#endif
      SDL_StopTextInput(window);
#ifdef _WIN32
      if (before_text) {
        ImmAssociateContext(hwnd, std::exchange(before_text, nullptr));
      } else if (previous_context) {
        auto const current = ImmGetContext(hwnd);
        if (current) ImmReleaseContext(hwnd, current);
        else suppressed_context = previous_context;
      }
#endif
      text_started = false;
    }
#ifdef _WIN32
    if (ime.suppress()) {
      if (!suppressed_context) suppressed_context = ImmAssociateContext(hwnd, nullptr);
      detach_focus();
    } else {
      if (suppressed_context) ImmAssociateContext(hwnd, std::exchange(suppressed_context, nullptr));
      restore_focus();
    }
#endif
    if (ime.start_text() && !text_started) {
#ifdef _WIN32
      before_text = ImmGetContext(hwnd);
      if (before_text) ImmReleaseContext(hwnd, before_text);
#endif
      text_started = SDL_StartTextInput(window);
    }
  }

  ~Impl() {
    ime = {};
    if (window) sync_ime();
#ifdef _WIN32
    if (previous) previous->Release();
    if (manager) manager->Release();
    if (tsf) FreeLibrary(tsf);
    if (com_initialized) CoUninitialize();
#endif
    if (window) SDL_DestroyWindow(window);
    if (video) SDL_QuitSubSystem(sdl::init_video);
  }
};

Window::Window()                                     = default;
Window::~Window()                                    = default;
Window::Window(Window&&) noexcept                    = default;
auto Window::operator=(Window&&) noexcept -> Window& = default;

auto client_bounds(std::uint32_t display) noexcept -> ClientBounds {
  SDL_Rect bounds{};
  if (!display || !SDL_GetDisplayUsableBounds(display, &bounds))
    return {std::numeric_limits<int>::max(), std::numeric_limits<int>::max()};
  auto const     scale          = std::ranges::max(1.f, SDL_GetDisplayContentScale(display));
  // Reserve a conventional 32 logical pixel caption before WM decoration
  // information is available. SDL refreshes the border measurements after creation.
  constexpr auto caption_height = 32.;
  auto           extra_h        = static_cast<int>(std::lround(caption_height * scale));
  int            extra_w{};
#ifdef _WIN32
  RECT            rect{};
  constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  auto const      dpi   = static_cast<UINT>(std::lround(96.0 * static_cast<double>(scale)));
  using AdjustForDpi    = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
  bool adjusted{};
  if (auto user32 = GetModuleHandleW(L"user32.dll")) {
    auto const addr = std::bit_cast<std::uintptr_t>(GetProcAddress(user32, "AdjustWindowRectExForDpi"));
    if (auto const fn = std::bit_cast<AdjustForDpi>(addr)) adjusted = fn(&rect, style, FALSE, 0, dpi) != FALSE;
  }
  if (!adjusted) adjusted = AdjustWindowRectEx(&rect, style, FALSE, 0) != FALSE;
  if (adjusted) {
    extra_w = static_cast<int>(rect.right - rect.left);
    extra_h = static_cast<int>(rect.bottom - rect.top);
  }
#endif
  return {std::ranges::max(1, bounds.w - extra_w), std::ranges::max(1, bounds.h - extra_h)};
}

auto Window::open(WindowConfig const& config) -> status {
  if (impl_ || config.width <= 0 || config.height <= 0) return std::unexpected(error::invalid_argument);
  SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
  SDL_SetHint(sdl::hint_windows_raw_keyboard, "1");
  impl_        = std::make_unique<Impl>();
  impl_->video = SDL_InitSubSystem(sdl::init_video);
  if (!impl_->video) {
    impl_.reset();
    return std::unexpected(error::platform_unavailable);
  }
  auto const primary = SDL_GetPrimaryDisplay();
  auto       display = primary;
  float      mx{}, my{};
  SDL_GetGlobalMouseState(&mx, &my);
  SDL_Point const cursor{.x = static_cast<int>(std::lround(mx)), .y = static_cast<int>(std::lround(my))};
  if (auto const hovered = SDL_GetDisplayForPoint(&cursor)) display = hovered;
  auto [max_w, max_h] = client_bounds(display);
  auto sizes          = presentation::window_size_presets(config.logical_width, config.logical_height);
  for (auto const [cw, ch]: config.custom_sizes) sizes.push_back({cw, ch});
  std::ranges::sort(sizes, {}, [](auto size) { return std::pair{size.width, size.height}; });
  sizes.erase(std::ranges::unique(sizes).begin(), sizes.end());
  auto [width, height] = presentation::fit_window({config.width, config.height}, {max_w, max_h}, sizes);
  impl_->window        = sdl::create_on_display(
    config.title.c_str(), width, height, sdl::window_high_pixel_density | sdl::window_hidden | config.flags, display
  );
  if (!impl_->window || !native_handle()) {
    impl_.reset();
    return std::unexpected(error::platform_unavailable);
  }
  if (display && display != primary && !config.fullscreen) {
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(display, &usable)) {
      int top{}, left{}, bottom{}, right{};
      SDL_GetWindowBordersSize(impl_->window, &top, &left, &bottom, &right);
      auto const pos_x = usable.x + left + std::ranges::max(0, (usable.w - left - right - width) / 2);
      auto const pos_y = usable.y + top + std::ranges::max(0, (usable.h - top - bottom - height) / 2);
      SDL_SetWindowPosition(impl_->window, pos_x, pos_y);
    }
  }
  if (config.fullscreen && !SDL_SetWindowFullscreen(impl_->window, true)) {
    impl_.reset();
    return std::unexpected(error::platform_unavailable);
  }
#ifdef _WIN32
  impl_->hwnd = static_cast<HWND>(native_handle());
#endif
  impl_->ime = {.disabled = config.disable_ime, .focused = SDL_GetKeyboardFocus() == impl_->window};
  impl_->sync_ime();
  return {};
}

auto Window::set_ime_policy(bool disable_ime) noexcept -> void {
  if (impl_ && std::exchange(impl_->ime.disabled, disable_ime) != disable_ime) impl_->sync_ime();
}

auto Window::set_ime_focus(bool focused) noexcept -> void {
  if (impl_ && std::exchange(impl_->ime.focused, focused) != focused) impl_->sync_ime();
}

auto Window::set_ime_text_input(bool active) noexcept -> void {
  if (impl_ && std::exchange(impl_->ime.text_input, active) != active) impl_->sync_ime();
}

auto Window::set_ime_enabled(bool enabled) noexcept -> void { set_ime_policy(!enabled); }

auto Window::ime_enabled() const noexcept -> bool { return !impl_ || !impl_->ime.suppress(); }

auto Window::show() -> status {
  if (!impl_ || !SDL_ShowWindow(impl_->window)) return std::unexpected(error::platform_unavailable);
  set_ime_focus(SDL_GetKeyboardFocus() == impl_->window);
  return {};
}

auto Window::set_title(std::string const& title) -> void {
  if (impl_ && impl_->window) SDL_SetWindowTitle(impl_->window, title.c_str());
}

auto Window::toggle_fullscreen() -> status {
  if (!impl_) return std::unexpected(error::invalid_handle);
  auto* window = impl_->window;
  if (!SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & sdl::window_fullscreen)))
    return std::unexpected(error::platform_unavailable);
  return {};
}

auto Window::sdl_window() const noexcept -> SDL_Window* { return impl_ ? impl_->window : nullptr; }

auto Window::native_handle() const -> void* { return native_window_handle(sdl_window()); }

auto native_window_handle(SDL_Window* window) noexcept -> void* {
  if (!window) return nullptr;
#ifdef _WIN32
  auto const props = SDL_GetWindowProperties(window);
  return props ? SDL_GetPointerProperty(props, sdl::prop_window_win32_hwnd_pointer, nullptr) : nullptr;
#else
  return window;
#endif
}

auto Window::display_id() const -> std::uint32_t { return impl_ ? SDL_GetDisplayForWindow(impl_->window) : 0; }

auto Window::metrics() const -> WindowMetrics {
  WindowMetrics info{};
  if (impl_) {
    auto* window = impl_->window;
    SDL_GetWindowSize(window, &info.width, &info.height);
    SDL_GetWindowSizeInPixels(window, &info.pixel_width, &info.pixel_height);
    if (auto const scale = SDL_GetWindowDisplayScale(window); scale > 0) info.display_scale = scale;
    info.rate = display_rate({.display_id = SDL_GetDisplayForWindow(window)});
  }
  return info;
}

auto Window::refresh_metrics(SDL_Event const& event, WindowMetrics& current) const -> bool {
  if (!impl_) return false;
  if (
    event.type != SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
    && event.type != SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED
    && event.type != SDL_EVENT_WINDOW_DISPLAY_CHANGED
    && event.type != SDL_EVENT_WINDOW_HDR_STATE_CHANGED
  )
    return false;
  if (event.window.windowID != SDL_GetWindowID(impl_->window)) return false;
  current = metrics();
  return true;
}
}  // namespace engine::platform
