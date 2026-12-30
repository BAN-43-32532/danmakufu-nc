module;
#include <version>
#include <windows.h>
// The IMM and TSF headers require Win32 handle declarations.
#include <imm.h>
#include <msctf.h>

module dnc.engine.platform;
import std;
import dnc.engine.session.presentation;
import dnc.vendor.sdl;

namespace ranges = std::ranges;

namespace engine::platform {
auto default_ui_language() noexcept -> std::string_view {
  switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
  case LANG_CHINESE : return "zh-CN";
  case LANG_JAPANESE: return "ja";
  default           : break;
  }
  return "en";
}

auto high_contrast() noexcept -> bool {
  HIGHCONTRASTW value{};
  value.cbSize = sizeof(value);
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(value), &value, 0)
      && (value.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

auto set_window_icon([[maybe_unused]] SDL_Window* target, [[maybe_unused]] WindowIcon kind) noexcept -> void {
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
}

auto title_bar([[maybe_unused]] SDL_Window* owner, [[maybe_unused]] bool dark) noexcept -> void {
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
}

struct Window::Impl::Native {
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

  ~Native() {
    if (previous) previous->Release();
    if (manager) manager->Release();
    if (tsf) FreeLibrary(tsf);
    if (com_initialized) CoUninitialize();
  }
};

Window::Impl::Impl() = default;

auto Window::Impl::sync_ime() noexcept -> void {
  if (!window) return;
  if (!native) native = std::make_unique<Native>();
  auto& hwnd = native->hwnd;
  hwnd       = static_cast<HWND>(native_window_handle(window));
  if (!hwnd) return;
  auto& before_text        = native->before_text;
  auto& suppressed_context = native->suppressed_context;
  if (!ime.start_text()) {
    // SDL may disassociate the current context on StopTextInput. Preserve
    // the exact association, including a private desktop's non-default IME.
    auto const previous_context = ImmGetContext(hwnd);
    if (previous_context) ImmReleaseContext(hwnd, previous_context);
    SDL_StopTextInput(window);
    if (before_text) {
      ImmAssociateContext(hwnd, std::exchange(before_text, nullptr));
    } else if (previous_context) {
      auto const current = ImmGetContext(hwnd);
      if (current) ImmReleaseContext(hwnd, current);
      else suppressed_context = previous_context;
    }
    text_started = false;
  }
  if (ime.suppress()) {
    if (!suppressed_context) suppressed_context = ImmAssociateContext(hwnd, nullptr);
    native->detach_focus();
  } else {
    if (suppressed_context) ImmAssociateContext(hwnd, std::exchange(suppressed_context, nullptr));
    native->restore_focus();
  }
  if (ime.start_text() && !text_started) {
    before_text = ImmGetContext(hwnd);
    if (before_text) ImmReleaseContext(hwnd, before_text);
    text_started = SDL_StartTextInput(window);
  }
}

Window::Impl::~Impl() {
  ime = {};
  if (window) sync_ime();
  native.reset();
  if (window) SDL_DestroyWindow(window);
  if (video) SDL_QuitSubSystem(sdl::init_video);
}

auto client_bounds(std::uint32_t display) noexcept -> ClientBounds {
  SDL_Rect bounds{};
  if (!display || !SDL_GetDisplayUsableBounds(display, &bounds))
    return {std::numeric_limits<int>::max(), std::numeric_limits<int>::max()};
  auto const      scale          = ranges::max(1.f, SDL_GetDisplayContentScale(display));
  // Reserve a conventional 32 logical pixel caption before WM decoration
  // information is available. SDL refreshes the border measurements after creation.
  constexpr auto  caption_height = 32.;
  auto            extra_h        = static_cast<int>(std::lround(caption_height * scale));
  int             extra_w{};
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
  return {ranges::max(1, bounds.w - extra_w), ranges::max(1, bounds.h - extra_h)};
}

auto native_window_handle(SDL_Window* window) noexcept -> void* {
  if (!window) return nullptr;
  auto const props = SDL_GetWindowProperties(window);
  return props ? SDL_GetPointerProperty(props, sdl::prop_window_win32_hwnd_pointer, nullptr) : nullptr;
}
}  // namespace engine::platform
