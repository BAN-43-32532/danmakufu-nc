module;
#include <version>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

module dnc.engine.platform;
import std;
import dnc.vendor.sdl;
import dnc.vendor.ipc;

import dnc.engine.asset.unicode;
import dnc.engine.core.directory;
import dnc.engine.core.callback;

namespace engine::platform {
auto instance_key(std::string_view app, std::string_view directory) -> std::string;

struct SingleInstance::Impl {
  int                            fd{-1};
  std::string                    key;
  std::shared_ptr<ReceivePaths>  receive{std::make_unique<ReceivePaths>()};
  std::unique_ptr<ipc::Listener> listener;

  auto bind_window(SDL_Window* window) -> bool {
    if (!window || fd < 0) return false;
    if (!listener) listener = std::make_unique<ipc::Listener>();
    return listener->start(key, SDL_GetWindowID(window), receive, [](void* context, std::vector<std::string> paths) {
      auto& callback = *static_cast<ReceivePaths*>(context);
      // Explicit lookup loads the call operator from GCC 16.2's lazy module reader.
      return callback && callback.operator()(std::move(paths));
    });
  }

  ~Impl() {
    receive.reset();
    listener.reset();
    if (fd >= 0) {
      flock(fd, LOCK_UN);
      close(fd);
    }
  }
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
  auto const suffix   = instance_key(app_id, directory_utf8);
  auto       state    = std::make_unique<Impl>();
  state->key          = suffix;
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
  impl_     = std::move(state);
  return true;
}

auto SingleInstance::publish_window([[maybe_unused]] SDL_Window* window) noexcept -> void {
  if (locked()) impl_->bind_window(window);
}

auto SingleInstance::listen([[maybe_unused]] SDL_Window* window, [[maybe_unused]] ReceivePaths receive) -> bool {
  if (!locked() || *impl_->receive || !receive || !impl_->bind_window(window)) return false;
  *impl_->receive = std::move(receive);
  return true;
}

auto SingleInstance::forward([[maybe_unused]] std::span<std::string const> paths) const -> bool {
  constexpr auto max_batch = ipc::max_batch;
  if (paths.empty() || paths.size() > 4096) return false;
  std::string payload;
  for (auto const& path: paths) {
    if (path.empty() || path.find('\0') != path.npos || path.size() >= max_batch - payload.size()) return false;
    payload.append(path).push_back('\0');
  }
  return contact(payload);
}

auto SingleInstance::activate_existing() const noexcept -> bool { return contact({}); }

auto SingleInstance::contact([[maybe_unused]] std::span<char> payload) const noexcept -> bool {
  if (impl_ && !locked()) return ipc::send(impl_->key, payload);
  return false;
}

auto SingleInstance::release() noexcept -> void { impl_.reset(); }

auto SingleInstance::locked() const noexcept -> bool { return impl_ && impl_->fd >= 0; }
}  // namespace engine::platform
