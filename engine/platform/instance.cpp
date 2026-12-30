module;
#include <version>
#ifdef _WIN32
#  include <windows.h>
// Subclassing requires the Win32 window and message types.
#  include <commctrl.h>
#else
#  include <fcntl.h>
#  include <sys/file.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

module dnc.engine.platform;
import std;
import dnc.vendor.sdl;
#ifdef __linux__
import dnc.vendor.ipc;
import dnc.engine.core.callback;
#endif

import dnc.engine.asset.unicode;
import dnc.engine.core.directory;

namespace engine::platform {
namespace {
struct InstanceName {
  std::string_view app, directory;
};

auto instance_key(InstanceName name) -> std::string {
  auto const [app, directory] = name;
  std::string path{directory};
  std::ranges::replace(path, '\\', '/');
  auto normalized =
    std::filesystem::path(std::u8string_view{reinterpret_cast<char8_t const*>(path.data()), path.size()})
      .lexically_normal()
      .generic_u8string();
  while (normalized.size() > 1 && normalized.back() == '/') normalized.pop_back();
  std::uint64_t hash{14695981039346656037ULL};
  for (auto ch: normalized) {
#ifdef _WIN32
    if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
#endif
    hash = (hash ^ ch) * 1099511628211ULL;
  }
  return std::format("{}.{:016x}", app, hash);
}

#ifdef _WIN32
// A versioned batch of NUL-terminated absolute UTF-8 paths. No commands or keys.
constexpr ULONG_PTR   path_batch = 0x444e4301;
constexpr std::size_t max_batch  = 1024uz * 1024;

struct Subclass {
  HMODULE module{LoadLibraryExW(L"comctl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)};

  template<class F>
  auto resolve(char const* name) const -> F {
    if (!module) return nullptr;
    // Win32 returns a generic FARPROC. Use the exact SDK signature at the call site.
    auto const address = std::bit_cast<std::uintptr_t>(GetProcAddress(module, name));
    return std::bit_cast<F>(address);
  }

  decltype(&SetWindowSubclass)    install{resolve<decltype(install)>("SetWindowSubclass")};
  decltype(&RemoveWindowSubclass) remove{resolve<decltype(remove)>("RemoveWindowSubclass")};
  decltype(&DefSubclassProc)      next{resolve<decltype(next)>("DefSubclassProc")};

  ~Subclass() {
    if (module) FreeLibrary(module);
  }
};

auto subclass() -> Subclass const& {
  static Subclass const api;
  return api;
}

struct SharedWindow {
  std::uint32_t pid{};
  std::uint64_t hwnd{};
};

static_assert(std::is_standard_layout_v<SharedWindow>);
static_assert(sizeof(SharedWindow) == 16 && alignof(SharedWindow) == 8);

struct Close {
  auto operator()(HANDLE handle) const noexcept -> void { CloseHandle(handle); }
};

struct Unmap {
  auto operator()(SharedWindow const* view) const noexcept -> void { UnmapViewOfFile(view); }
};

using Handle = std::unique_ptr<void, Close>;
#endif
}  // namespace

struct SingleInstance::Impl {
#ifdef _WIN32
  HWND         listening{};
  ReceivePaths receive{};

  // Required SUBCLASSPROC ABI, including the order of the two pointer-sized payloads.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  static auto CALLBACK message(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) noexcept
    -> LRESULT {
    auto& self = *std::bit_cast<Impl*>(data);
    if (msg == WM_NCDESTROY) {
      subclass().remove(hwnd, message, id);
      self.listening = nullptr;
    }
    if (msg == WM_COPYDATA && l) {
      auto const& copy = *std::bit_cast<COPYDATASTRUCT const*>(l);
      if (copy.dwData == path_batch) {
        if (!copy.lpData || !copy.cbData || copy.cbData > max_batch) return FALSE;
        {
          std::string_view         bytes{static_cast<char const*>(copy.lpData), copy.cbData};
          std::vector<std::string> paths;
          while (!bytes.empty()) {
            auto end = bytes.find('\0');
            if (!end || end == bytes.npos || paths.size() >= 4096) return FALSE;
            auto path = bytes.substr(0, end);
            if (!text::from_utf8(path) || !std::filesystem::path{io::native_path(path)}.is_absolute()) return FALSE;
            paths.emplace_back(path);
            bytes.remove_prefix(end + 1);
          }
          return self.receive(std::move(paths)) ? TRUE : FALSE;
        }
      }
    }
    return subclass().next(hwnd, msg, w, l);
  }

  std::wstring                         mapping_name;
  Handle                               mutex, mapping;
  std::unique_ptr<SharedWindow, Unmap> shared;

  ~Impl() {
    if (listening) subclass().remove(listening, message, path_batch);
    if (shared && shared->pid == GetCurrentProcessId()) *shared = {};
    shared.reset();
    mapping.reset();
    if (mutex) ReleaseMutex(mutex.get());
  }
#else
  int fd{-1};
#  ifdef __linux__
  std::string                    key;
  std::shared_ptr<ReceivePaths>  receive{std::make_unique<ReceivePaths>()};
  std::unique_ptr<ipc::Listener> listener;

  auto bind_window(SDL_Window* window) -> bool {
    if (!window || fd < 0) return false;
    if (!listener) listener = std::make_unique<ipc::Listener>();
    return listener->start(key, SDL_GetWindowID(window), receive, [](void* context, std::vector<std::string> paths) {
      auto& callback = *static_cast<ReceivePaths*>(context);
      return callback && callback.operator()(std::move(paths));
    });
  }
#  endif
  ~Impl() {
#  ifdef __linux__
    receive.reset();
    listener.reset();
#  endif
    if (fd >= 0) {
      flock(fd, LOCK_UN);
      close(fd);
    }
  }
#endif
};

SingleInstance::SingleInstance() noexcept                 = default;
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
  if (app_id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != app_id.npos)
    return false;
  auto const suffix = instance_key({.app = app_id, .directory = directory_utf8});
  auto       state  = std::make_unique<Impl>();
#ifdef _WIN32
  auto const key      = std::wstring(suffix.begin(), suffix.end());
  state->mapping_name = std::format(L"Local\\dnc.single-instance-window.{}", key);
  auto const name     = std::format(L"Local\\dnc.single-instance.{}", key);
  Handle     mutex{CreateMutexW(nullptr, TRUE, name.c_str())};
  if (!mutex) return false;
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    impl_ = std::move(state);
    return false;
  }
  state->mutex = std::move(mutex);
  state->mapping.reset(CreateFileMappingW(
    INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(SharedWindow), state->mapping_name.c_str()
  ));
  if (!state->mapping) return false;
  state->shared.reset(
    static_cast<SharedWindow*>(MapViewOfFile(state->mapping.get(), FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedWindow)))
  );
  if (!state->shared) return false;
  *state->shared = {};
#elif defined(__EMSCRIPTEN__)
  static_cast<void>(suffix);
#else
#  ifdef __linux__
  state->key = suffix;
#  endif
  auto const* runtime = SDL_getenv("XDG_RUNTIME_DIR");
  auto const  file = std::format("{}/dnc.{}.{}.lock", runtime && *runtime == '/' ? runtime : "/tmp", getuid(), suffix);
  int const   fd   = open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fd < 0) return false;
  struct stat info{};
  if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != getuid()) {
    close(fd);
    return false;
  }
  if (flock(fd, LOCK_EX | LOCK_NB)) {
    impl_ = std::move(state);
    close(fd);
    return false;
  }
  // Keep the inode in place so concurrent openers always contend on the same file.
  state->fd = fd;
#endif
  impl_ = std::move(state);
  return true;
}

auto SingleInstance::publish_window([[maybe_unused]] SDL_Window* window) noexcept -> void {
#ifdef _WIN32
  auto const target = native_window_handle(window);
  if (locked() && target) {
    impl_->shared->hwnd = std::bit_cast<std::uintptr_t>(target);
    impl_->shared->pid  = GetCurrentProcessId();
  }
#elif defined(__linux__)
  if (locked()) impl_->bind_window(window);
#endif
}

auto SingleInstance::listen([[maybe_unused]] SDL_Window* window, [[maybe_unused]] ReceivePaths receive) -> bool {
#ifdef _WIN32
  auto        target = static_cast<HWND>(native_window_handle(window));
  auto const& api    = subclass();
  if (!locked() || impl_->listening || !target || !receive || !api.install || !api.remove || !api.next) return false;
  impl_->receive = std::move(receive);
  if (!api.install(target, Impl::message, path_batch, std::bit_cast<DWORD_PTR>(impl_.get()))) return false;
  impl_->listening = target;
  return true;
#elif defined(__linux__)
  if (!locked() || *impl_->receive || !receive || !impl_->bind_window(window)) return false;
  *impl_->receive = std::move(receive);
  return true;
#else
  return false;
#endif
}

auto SingleInstance::forward([[maybe_unused]] std::span<std::string const> paths) const -> bool {
#if defined(_WIN32) || defined(__linux__)
#  ifdef __linux__
  constexpr auto max_batch = ipc::max_batch;
#  endif
  if (paths.empty() || paths.size() > 4096) return false;
  std::string payload;
  for (auto const& path: paths) {
    if (path.empty() || path.find('\0') != path.npos || path.size() >= max_batch - payload.size()) return false;
    payload.append(path).push_back('\0');
  }
  return contact(payload);
#else
  return false;
#endif
}

auto SingleInstance::activate_existing() const noexcept -> bool { return contact({}); }

auto SingleInstance::contact([[maybe_unused]] std::span<char> payload) const noexcept -> bool {
#ifdef _WIN32
  if (!impl_ || locked()) return false;
  for (int attempt{}; attempt < (payload.empty() ? 50 : 250); ++attempt) {
    Handle mapping{OpenFileMappingW(FILE_MAP_READ, FALSE, impl_->mapping_name.c_str())};
    if (mapping) {
      std::unique_ptr<SharedWindow const, Unmap> shared{
        static_cast<SharedWindow const*>(MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, sizeof(SharedWindow)))
      };
      if (shared && shared->pid && shared->hwnd) {
        auto const pid  = shared->pid;
        auto const hwnd = std::bit_cast<HWND>(shared->hwnd);
        DWORD      owner{};
        if (!IsWindow(hwnd) || !GetWindowThreadProcessId(hwnd, &owner) || owner != pid) return false;
        if (!payload.empty()) {
          COPYDATASTRUCT request{path_batch, static_cast<DWORD>(payload.size()), payload.data()};
          DWORD_PTR      accepted{};
          if (
            !SendMessageTimeoutW(
              hwnd,
              WM_COPYDATA,
              0,
              std::bit_cast<LPARAM>(&request),
              SMTO_BLOCK | SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT,
              3000,
              &accepted
            )
            || !accepted
          )
            return false;
        }
        // Never show an intentionally hidden window. Foreground permission belongs to Windows.
        if (!IsWindowVisible(hwnd)) return true;
        AllowSetForegroundWindow(pid);
        if (IsIconic(hwnd)) ShowWindowAsync(hwnd, SW_RESTORE);
        return SetForegroundWindow(hwnd) != 0 || !payload.empty();
      }
    }
    Sleep(20);
  }
#elif defined(__linux__)
  if (impl_ && !locked()) return ipc::send(impl_->key, payload);
#endif
  return false;
}

auto SingleInstance::release() noexcept -> void { impl_.reset(); }

auto SingleInstance::locked() const noexcept -> bool {
#ifdef _WIN32
  return impl_ && impl_->mutex;
#elif defined(__EMSCRIPTEN__)
  return impl_ != nullptr;
#else
  return impl_ && impl_->fd >= 0;
#endif
}
}  // namespace engine::platform
