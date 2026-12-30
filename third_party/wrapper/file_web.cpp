module;
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
module dnc.vendor.llfio;
import std;

namespace engine::io::bridge {
struct Handle {
  int fd;
  bool append;
};

auto open(char const* path, Access mode) noexcept -> Handle* {
  auto const flags = mode == Access::read ? O_RDONLY :
                     mode == Access::append ? O_WRONLY | O_CREAT | O_APPEND : O_WRONLY | O_CREAT | O_EXCL;
  auto const fd = ::open(path, flags, 0600);
  if (fd < 0) return nullptr;
  auto* handle = new (std::nothrow) Handle{fd, mode == Access::append};
  if (!handle) ::close(fd);
  return handle;
}

auto close(Handle* handle) noexcept -> bool {
  if (!handle) return true;
  auto const ok = ::close(handle->fd) == 0;
  delete handle;
  return ok;
}

auto destroy(Handle* handle) noexcept -> void { static_cast<void>(close(handle)); }

auto extent(Handle& handle, Size& value) noexcept -> bool {
  struct stat info{};
  if (::fstat(handle.fd, &info) || info.st_size < 0) return false;
  value = static_cast<Size>(info.st_size);
  return true;
}

auto read(Handle& handle, Size offset, void* dest, Size length, Size& actual) noexcept -> bool {
  if (!std::in_range<off_t>(offset)) return false;
  auto const count = std::ranges::min(length, static_cast<Size>(std::numeric_limits<ssize_t>::max()));
  auto const n = ::pread(handle.fd, dest, static_cast<std::size_t>(count), static_cast<off_t>(offset));
  if (n < 0) return false;
  actual = static_cast<Size>(n);
  return true;
}

auto write(Handle& handle, Size offset, void const* src, Size length) noexcept -> bool {
  if (!std::in_range<std::size_t>(length)) return false;
  auto* data = static_cast<std::byte const*>(src);
  while (length) {
    if (!handle.append && !std::in_range<off_t>(offset)) return false;
    auto const count = static_cast<std::size_t>(std::ranges::min(length, static_cast<Size>(std::numeric_limits<ssize_t>::max())));
    auto const n = handle.append ? ::write(handle.fd, data, count) :
                                   ::pwrite(handle.fd, data, count, static_cast<off_t>(offset));
    if (n <= 0) return false;
    offset += static_cast<Size>(n);
    length -= static_cast<Size>(n);
    data += n;
  }
  return true;
}

auto flush(Handle& handle) noexcept -> bool { return ::fsync(handle.fd) == 0; }
}  // namespace engine::io::bridge
