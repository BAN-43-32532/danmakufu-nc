module;
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
module dnc.engine.core.type;
import std;
import dnc.vendor.posix;
import dnc.engine.asset.unicode;

namespace engine::io {
namespace fs     = std::filesystem;
namespace ranges = std::ranges;

namespace {
auto interrupted_call(auto operation) noexcept {
  auto result = operation();
  while (result < 0 && posix::interrupted()) result = operation();
  return result;
}

// POSIX read/write byte counts must fit ssize_t.
auto chunk(std::size_t length) noexcept -> std::size_t {
  return ranges::min(length, static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
}

constexpr auto directory_permissions = 0777;  // Subject to process umask.
constexpr auto private_file          = 0600;  // Owner read/write only for saves and keys.
}  // namespace

auto native_path(std::string_view path) -> Path {
  if (path.contains('\0')) return {};
  auto result = std::string{path};
  ranges::replace(result, '\\', '/');
  return result;
}

auto diagnostic(std::string_view text) noexcept -> void {
  while (!text.empty()) {
    auto const count = ranges::min(text.size(), static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
    auto const sent  = ::write(STDERR_FILENO, text.data(), count);
    if (sent < 0 && posix::interrupted()) continue;
    if (sent <= 0) return;
    text.remove_prefix(static_cast<std::size_t>(sent));
  }
}

auto extended_path(Path const& path) -> Path { return path; }

auto file_size(Path const& path) noexcept -> std::expected<std::uint64_t, Error> {
  struct stat info{};
  if (interrupted_call([&] { return ::stat(path.c_str(), &info); }) != 0 || S_ISDIR(info.st_mode) || info.st_size < 0)
    return std::unexpected(Error::size);
  return static_cast<std::uint64_t>(info.st_size);
}

auto directories(Path const& path) -> bool {
  if (path.empty()) return false;
  auto const is_dir = [&] {
    struct stat info{};
    return interrupted_call([&] { return ::stat(path.c_str(), &info); }) == 0 && S_ISDIR(info.st_mode);
  };
  if (is_dir()) return true;
  auto const parent = fs::path(path).parent_path().native();
  if (parent == path || (!parent.empty() && !directories(parent))) return false;
  return interrupted_call([&] { return ::mkdir(path.c_str(), directory_permissions); }) == 0
      || (posix::exists() && is_dir());
}

auto replace(Path const& from, Path const& to, bool durable) noexcept -> Status {
  std::error_code ec;
  do { fs::rename(from, to, ec); } while (ec == std::errc::interrupted);
  if (ec) return std::unexpected(Error::replace);
  if (durable) {
    // The staged file is already synced. Persist its new directory entry too.
    auto const parent = fs::path(to).parent_path();
    auto const dir    = interrupted_call([&] {
      return ::open(parent.empty() ? "." : parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    });
    if (dir < 0) return std::unexpected(Error::flush);
    auto const synced = interrupted_call([&] { return ::fsync(dir); });
    if (::close(dir) != 0 || synced != 0) return std::unexpected(Error::flush);
  }
  return {};
}

auto discard(Path const& path) noexcept -> void {
  interrupted_call([&] { return ::unlink(path.c_str()); });
}

auto File::open(Path const& path, Access mode) noexcept -> std::expected<File, Error> {
  auto const flags =
    mode == Access::read ? O_RDONLY : O_WRONLY | O_CREAT | (mode == Access::append ? O_APPEND : O_EXCL);
  auto const fd = interrupted_call([&] { return ::open(path.c_str(), flags | O_CLOEXEC, private_file); });
  if (fd < 0) return std::unexpected(Error::open);
  File result;
  result.handle_ = fd;
  result.append_ = mode == Access::append;
  return result;
}

auto File::close() noexcept -> Status {
  // Linux releases the fd even on EINTR. Retrying close could close another thread's descriptor.
  if (*this && ::close(static_cast<int>(std::exchange(handle_, -1))) != 0) return std::unexpected(Error::close);
  return {};
}

auto File::size() const noexcept -> std::expected<std::uint64_t, Error> {
  struct stat info{};
  if (
    !*this
    || interrupted_call([&] { return ::fstat(static_cast<int>(handle_), &info); })
    || info.st_size < 0
    || S_ISDIR(info.st_mode)
  )
    return std::unexpected(Error::size);
  return static_cast<std::uint64_t>(info.st_size);
}

auto File::read(std::uint64_t offset, std::span<std::byte> data) const noexcept -> std::expected<std::size_t, Error> {
  if (!*this || !std::in_range<off_t>(offset)) return std::unexpected(Error::read);
  if (data.empty()) return 0uz;
  auto const n = interrupted_call([&] {
    return ::pread(static_cast<int>(handle_), data.data(), chunk(data.size()), static_cast<off_t>(offset));
  });
  if (n < 0) return std::unexpected(Error::read);
  return static_cast<std::size_t>(n);
}

auto File::write(std::uint64_t offset, Bytes data) noexcept -> Status {
  if (!*this) return std::unexpected(Error::write);
  auto const fd = static_cast<int>(handle_);
  while (!data.empty()) {
    if (!append_ && !std::in_range<off_t>(offset)) return std::unexpected(Error::write);
    auto const n = interrupted_call([&] {
      return append_ ? ::write(fd, data.data(), chunk(data.size()))
                     : ::pwrite(fd, data.data(), chunk(data.size()), static_cast<off_t>(offset));
    });
    if (n <= 0) return std::unexpected(Error::write);
    offset += static_cast<std::uint64_t>(n);
    data    = data.subspan(static_cast<std::size_t>(n));
  }
  return {};
}

auto File::flush() noexcept -> Status {
  if (!*this || interrupted_call([&] { return ::fsync(static_cast<int>(handle_)); }))
    return std::unexpected(Error::flush);
  return {};
}
}  // namespace engine::io
