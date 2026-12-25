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
struct SingleInstance::Impl {
  std::wstring mapping_name;
#ifdef _WIN32
  struct SharedWindow {
    std::uint32_t pid{};
    std::uint64_t hwnd{};
  };
  static_assert(std::is_standard_layout_v<SharedWindow>);
  static_assert(sizeof(SharedWindow) == 16 && alignof(SharedWindow) == 8);

  HANDLE mutex{};
  HANDLE mapping{};
  SharedWindow* shared{};
  bool owns_mutex{};
#endif
};

SingleInstance::SingleInstance() noexcept = default;
SingleInstance::SingleInstance(SingleInstance&&) noexcept = default;
auto SingleInstance::operator=(SingleInstance&& other) noexcept -> SingleInstance& {
  if (this == &other) return *this;
  release();
  impl_ = std::move(other.impl_);
  return *this;
}
SingleInstance::~SingleInstance() noexcept { release(); }

auto SingleInstance::acquire(std::string_view app_id, std::string_view directory_utf8) -> bool {
  release();
  if (app_id.empty() || directory_utf8.empty()) return false;
  if (!impl_) impl_ = std::make_unique<Impl>();
#ifdef _WIN32
  std::string normalized;
  normalized.reserve(directory_utf8.size());
  for (auto ch: directory_utf8) {
    if (ch == '\\') ch = '/';
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
    normalized.push_back(ch);
  }
  while (normalized.size() > 1 && normalized.back() == '/') normalized.pop_back();
  std::uint64_t hash = 14695981039346656037ULL;
  for (unsigned char ch: normalized) hash = (hash ^ ch) * 1099511628211ULL;
  auto const suffix = std::format("{}.{:016x}", app_id, hash);
  auto const suffix_w = std::wstring(suffix.begin(), suffix.end());
  auto const mutex_name = std::format(L"Local\\dnc.single-instance.{}", suffix_w);
  impl_->mapping_name = std::format(L"Local\\dnc.single-instance-window.{}", suffix_w);
  impl_->mutex = CreateMutexW(nullptr, TRUE, mutex_name.c_str());
  if (!impl_->mutex) return false;
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    CloseHandle(std::exchange(impl_->mutex, nullptr));
    return false;
  }
  impl_->owns_mutex = true;
  impl_->mapping = CreateFileMappingW(
    INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Impl::SharedWindow), impl_->mapping_name.c_str()
  );
  if (!impl_->mapping) {
    release();
    return false;
  }
  impl_->shared = static_cast<Impl::SharedWindow*>(MapViewOfFile(impl_->mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Impl::SharedWindow)));
  if (!impl_->shared) {
    release();
    return false;
  }
  *impl_->shared = {};
  return true;
#else
  return true;
#endif
}

auto SingleInstance::publish_window(void* native_hwnd) noexcept -> void {
#ifdef _WIN32
  if (locked() && impl_->shared && native_hwnd) {
    impl_->shared->pid = GetCurrentProcessId();
    impl_->shared->hwnd = reinterpret_cast<std::uintptr_t>(native_hwnd);
  }
#endif
}

auto SingleInstance::activate_existing() const noexcept -> bool {
#ifdef _WIN32
  if (!impl_ || impl_->owns_mutex) return false;
  std::uint32_t pid{};
  HWND hwnd{};
  for (int attempt{}; attempt < 50; ++attempt) {
    auto mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, impl_->mapping_name.c_str());
    if (mapping) {
      auto shared = static_cast<Impl::SharedWindow const*>(
        MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(Impl::SharedWindow))
      );
      if (shared) {
        pid = shared->pid;
        hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(shared->hwnd));
        UnmapViewOfFile(shared);
      }
      CloseHandle(mapping);
      if (pid && hwnd) break;
    }
    Sleep(20);
  }
  if (!pid || !hwnd || !IsWindow(hwnd)) return false;
  DWORD owner{};
  if (!GetWindowThreadProcessId(hwnd, &owner) || owner != pid) return false;
  AllowSetForegroundWindow(pid);
  if (IsIconic(hwnd)) ShowWindowAsync(hwnd, SW_RESTORE);
  return SetForegroundWindow(hwnd) != 0;
#else
  return false;
#endif
}

auto SingleInstance::release() noexcept -> void {
#ifdef _WIN32
  if (!impl_) return;
  if (impl_->shared) {
    if (impl_->owns_mutex && impl_->shared->pid == GetCurrentProcessId()) *impl_->shared = {};
    UnmapViewOfFile(std::exchange(impl_->shared, nullptr));
  }
  if (impl_->mapping) CloseHandle(std::exchange(impl_->mapping, nullptr));
  if (impl_->mutex) {
    if (std::exchange(impl_->owns_mutex, false)) ReleaseMutex(impl_->mutex);
    CloseHandle(std::exchange(impl_->mutex, nullptr));
  }
#endif
}

auto SingleInstance::locked() const noexcept -> bool {
#ifdef _WIN32
  return impl_ && impl_->owns_mutex && impl_->mutex;
#else
  return impl_ != nullptr;
#endif
}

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
  case LANG_CHINESE: return "zh-CN";
  case LANG_JAPANESE: return "ja";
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

auto set_window_icon(SDL_Window* target, WindowIcon kind) noexcept -> void {
#ifdef _WIN32
  auto window = static_cast<HWND>(native_window_handle(target));
  if (!window) return;
  int const icon_id = kind == WindowIcon::game ? 103 : 100;
  auto          instance = GetModuleHandleW(nullptr);
  auto          load     = [&](int cx, int cy) {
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

void title_bar(SDL_Window* owner, bool dark) noexcept {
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
  HMODULE         tsf{};
  ITfThreadMgr*   manager{};
  ITfDocumentMgr* previous{};
  bool            com_initialized{}, detached{}, imm_disabled{};

  void detach_focus() noexcept {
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

  void sync_ime() noexcept {
    if (!ime.start_text()) {
#ifdef _WIN32
      auto has_context = [&] {
        auto context = ImmGetContext(hwnd);
        if (context) ImmReleaseContext(hwnd, context);
        return context != nullptr;
      };
      bool const associated = text_started && has_context();
#endif
      SDL_StopTextInput(window);
#ifdef _WIN32
      // SDL may disassociate the main HWND when this instance stops text input.
      if (associated && !has_context()) imm_disabled = true;
#endif
      text_started = false;
    }
#ifdef _WIN32
    if (ime.suppress()) {
      if (!imm_disabled) {
        if (auto context = ImmGetContext(hwnd)) {
          ImmReleaseContext(hwnd, context);
          imm_disabled = ImmAssociateContextEx(hwnd, nullptr, 0) != 0;
        }
      }
      detach_focus();
    } else {
      if (imm_disabled && ImmAssociateContextEx(hwnd, nullptr, IACE_DEFAULT)) imm_disabled = false;
      restore_focus();
    }
#endif
    if (ime.start_text() && !text_started) text_started = SDL_StartTextInput(window);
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

auto client_bounds(std::uint32_t display) noexcept -> std::pair<int, int> {
  SDL_Rect bounds{};
  if (!display || !SDL_GetDisplayUsableBounds(display, &bounds))
    return {std::numeric_limits<int>::max(), std::numeric_limits<int>::max()};
  // Windows per-monitor v2 reports work area pixels. Scale only the frame allowance.
  auto margin = int(std::lround(48.0 * std::max(1.f, SDL_GetDisplayContentScale(display))));
  return {bounds.w, std::max(1, bounds.h - margin)};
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
  auto [max_w, max_h]  = client_bounds(SDL_GetPrimaryDisplay());
  auto sizes           = presentation::window_size_presets(config.logical_width, config.logical_height);
  auto [width, height] = presentation::fit_window({config.width, config.height}, {max_w, max_h}, sizes);
  impl_->window        = SDL_CreateWindow(
    config.title.c_str(), width, height, sdl::window_high_pixel_density | sdl::window_hidden | config.flags
  );
  if (!impl_->window || !native_handle() || (config.fullscreen && !SDL_SetWindowFullscreen(impl_->window, true))) {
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
