module;
#include <version>
#ifdef _WIN32
#  include <windows.h>
#else
#  include <fcntl.h>
#  include <sys/file.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

module dnc.engine.platform;
import std;
import dnc.vendor.sdl;

namespace engine::platform {
namespace {
auto instance_key(std::string_view app, std::string_view directory) -> std::string {
  std::string path{directory};
  std::ranges::replace(path, '\\', '/');
  auto normalized = std::filesystem::path(std::u8string_view{
    reinterpret_cast<char8_t const*>(path.data()), path.size()
  }).lexically_normal().generic_u8string();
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
struct SharedWindow {
  std::uint32_t pid{};
  std::uint64_t hwnd{};
};
static_assert(std::is_standard_layout_v<SharedWindow>);
static_assert(sizeof(SharedWindow) == 16 && alignof(SharedWindow) == 8);
struct Close {
  void operator()(HANDLE handle) const noexcept { CloseHandle(handle); }
};
struct Unmap {
  void operator()(SharedWindow const* view) const noexcept { UnmapViewOfFile(view); }
};
using Handle = std::unique_ptr<void, Close>;
#endif
}  // namespace

struct SingleInstance::Impl {
#ifdef _WIN32
  std::wstring mapping_name;
  Handle mutex, mapping;
  std::unique_ptr<SharedWindow, Unmap> shared;
  ~Impl() {
    if (shared && shared->pid == GetCurrentProcessId()) *shared = {};
    shared.reset();
    mapping.reset();
    if (mutex) ReleaseMutex(mutex.get());
  }
#else
  int fd{-1};
  ~Impl() {
    if (fd >= 0) {
      flock(fd, LOCK_UN);
      close(fd);
    }
  }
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
  if (app_id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != app_id.npos)
    return false;
  auto const suffix = instance_key(app_id, directory_utf8);
  auto state = std::make_unique<Impl>();
#ifdef _WIN32
  auto const key = std::wstring(suffix.begin(), suffix.end());
  state->mapping_name = std::format(L"Local\\dnc.single-instance-window.{}", key);
  auto const name = std::format(L"Local\\dnc.single-instance.{}", key);
  Handle mutex{CreateMutexW(nullptr, TRUE, name.c_str())};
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
  state->shared.reset(static_cast<SharedWindow*>(
    MapViewOfFile(state->mapping.get(), FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedWindow))
  ));
  if (!state->shared) return false;
  *state->shared = {};
#else
  auto const* runtime = SDL_getenv("XDG_RUNTIME_DIR");
  auto const file = std::format("{}/dnc.{}.{}.lock", runtime && *runtime == '/' ? runtime : "/tmp", getuid(), suffix);
  int const fd = open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fd < 0) return false;
  struct stat info{};
  if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != getuid() || flock(fd, LOCK_EX | LOCK_NB)) {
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
    impl_->shared->hwnd = reinterpret_cast<std::uintptr_t>(target);
    impl_->shared->pid = GetCurrentProcessId();
  }
#endif
}

auto SingleInstance::activate_existing() const noexcept -> bool {
#ifdef _WIN32
  if (!impl_ || locked()) return false;
  for (int attempt{}; attempt < 50; ++attempt) {
    Handle mapping{OpenFileMappingW(FILE_MAP_READ, FALSE, impl_->mapping_name.c_str())};
    if (mapping) {
      std::unique_ptr<SharedWindow const, Unmap> shared{static_cast<SharedWindow const*>(
        MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, sizeof(SharedWindow))
      )};
      if (shared && shared->pid && shared->hwnd) {
        auto const pid = shared->pid;
        auto const hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(shared->hwnd));
        DWORD owner{};
        if (!IsWindow(hwnd) || !GetWindowThreadProcessId(hwnd, &owner) || owner != pid) return false;
        // Never show an intentionally hidden window. Foreground permission belongs to Windows.
        if (!IsWindowVisible(hwnd)) return true;
        AllowSetForegroundWindow(pid);
        if (IsIconic(hwnd)) ShowWindowAsync(hwnd, SW_RESTORE);
        return SetForegroundWindow(hwnd) != 0;
      }
    }
    Sleep(20);
  }
#endif
  return false;
}

auto SingleInstance::release() noexcept -> void { impl_.reset(); }

auto SingleInstance::locked() const noexcept -> bool {
#ifdef _WIN32
  return impl_ && impl_->mutex;
#else
  return impl_ && impl_->fd >= 0;
#endif
}
}  // namespace engine::platform
