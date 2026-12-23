module;
#include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_video.h>
#ifdef _WIN32
#  include <windows.h>
// The IMM and TSF headers require Win32 handle declarations.
#  include <imm.h>
#  include <msctf.h>
#endif

module dnc.engine.platform;
import std;

namespace engine::platform {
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

void title_bar(void* owner, bool dark) noexcept {
#ifdef _WIN32
  if (!owner) return;
  auto module = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!module) return;
  using SetAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
  auto const address = std::bit_cast<std::uintptr_t>(GetProcAddress(module, "DwmSetWindowAttribute"));
  auto const set     = std::bit_cast<SetAttribute>(address);
  BOOL       value   = dark;
  auto       hwnd    = static_cast<HWND>(owner);
  if (set && FAILED(set(hwnd, 20, &value, sizeof(value)))) set(hwnd, 19, &value, sizeof(value));
  FreeLibrary(module);
#endif
}

struct Window::Impl {
  SDL_Window* window{};
  bool        video{};
  bool        ime_enabled{true};
#ifdef _WIN32
  HWND            hwnd{};
  HMODULE         tsf{};
  ITfThreadMgr*   manager{};
  ITfDocumentMgr* previous{};
  bool            initialized{}, detached{};

  void detach_focus() noexcept {
    if (!initialized) {
      if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return;
      initialized = true;
      tsf         = LoadLibraryExW(L"msctf.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
      if (!tsf) return;
      auto const entry = GetProcAddress(tsf, "TF_CreateThreadMgr");
      if (!entry) return;
      // The system export uses the SDK signature, not FARPROC's parameter list.
      auto const address = std::bit_cast<std::uintptr_t>(entry);
      auto const create  = std::bit_cast<decltype(&TF_CreateThreadMgr)>(address);
      if (FAILED(create(&manager))) return;
    }
    // A null previous document can also be a successful association.
    if (manager && !detached) detached = SUCCEEDED(manager->AssociateFocus(hwnd, nullptr, &previous));
  }

  void restore_focus() noexcept {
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

  ~Impl() {
#ifdef _WIN32
    if (!ime_enabled) ImmAssociateContextEx(hwnd, nullptr, IACE_DEFAULT);
    restore_focus();
    if (previous) previous->Release();
    if (manager) manager->Release();
    if (tsf) FreeLibrary(tsf);
    if (initialized) CoUninitialize();
#endif
    if (window) SDL_DestroyWindow(window);
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
  }
};

Window::Window()                                     = default;
Window::~Window()                                    = default;
Window::Window(Window&&) noexcept                    = default;
auto Window::operator=(Window&&) noexcept -> Window& = default;

auto Window::open(WindowConfig const& config) -> status {
  if (impl_ || config.width <= 0 || config.height <= 0) return std::unexpected(error::invalid_argument);
  SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
  SDL_SetHint(SDL_HINT_WINDOWS_RAW_KEYBOARD, "1");
  impl_        = std::make_unique<Impl>();
  impl_->video = SDL_InitSubSystem(SDL_INIT_VIDEO);
  if (!impl_->video) {
    impl_.reset();
    return std::unexpected(error::platform_unavailable);
  }
  SDL_Rect bounds{};
  double   scale = 1;
  if (auto const primary = SDL_GetPrimaryDisplay(); primary && SDL_GetDisplayUsableBounds(primary, &bounds)) {
    auto const dpi_scale = std::max(1.F, SDL_GetDisplayContentScale(primary));
    auto const margin    = static_cast<int>(std::lround(48.0 * static_cast<double>(dpi_scale)));
    scale                = std::min(
      {1.0,
       static_cast<double>(bounds.w) / config.width,
       static_cast<double>(std::max(1, bounds.h - margin)) / config.height}
    );
  }
  auto const width  = std::max(1, static_cast<int>(std::round(config.width * scale)));
  auto const height = std::max(1, static_cast<int>(std::round(config.height * scale)));
  impl_->window     = SDL_CreateWindow(
    config.title.c_str(), width, height, SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN | config.flags
  );
  if (!impl_->window || !native_handle() || (config.fullscreen && !SDL_SetWindowFullscreen(impl_->window, true))) {
    impl_.reset();
    return std::unexpected(error::platform_unavailable);
  }
#ifdef _WIN32
  impl_->hwnd = static_cast<HWND>(native_handle());
#endif
  if (config.disable_ime) set_ime_enabled(false);
  return {};
}

auto Window::set_ime_enabled(bool enabled) noexcept -> void {
  if (!impl_ || impl_->ime_enabled == enabled) return;
  if (!enabled) SDL_StopTextInput(impl_->window);
#ifdef _WIN32
  ImmAssociateContextEx(impl_->hwnd, nullptr, enabled ? IACE_DEFAULT : 0);
  if (enabled) impl_->restore_focus();
  else impl_->detach_focus();
#endif
  impl_->ime_enabled = enabled;
}

auto Window::ime_enabled() const noexcept -> bool { return !impl_ || impl_->ime_enabled; }

auto Window::show() -> status {
  if (!impl_ || !SDL_ShowWindow(impl_->window)) return std::unexpected(error::platform_unavailable);
  return {};
}

auto Window::toggle_fullscreen() -> status {
  if (!impl_) return std::unexpected(error::invalid_handle);
  auto* window = impl_->window;
  if (!SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)))
    return std::unexpected(error::platform_unavailable);
  return {};
}

auto Window::native_handle() const -> void* {
  if (!impl_) return nullptr;
  auto const props = SDL_GetWindowProperties(impl_->window);
  return props ? SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr) : nullptr;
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
  )
    return false;
  if (event.window.windowID != SDL_GetWindowID(impl_->window)) return false;
  current = metrics();
  return true;
}
}  // namespace engine::platform
