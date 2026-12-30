module;
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
module dnc.engine.core.vfs;
import std;

namespace fs = std::filesystem;

namespace engine::vfs {
Mapping::~Mapping() {
  if (data) ::munmap(data, size);
}

auto Mapping::view(std::string const& path) -> io::Bytes {
  auto const fd = ::open(io::native_path(path).c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0) return {};
  struct stat info{};
  if (!::fstat(fd, &info) && S_ISREG(info.st_mode) && info.st_size >= 20 && std::in_range<std::size_t>(info.st_size)) {
    size      = static_cast<std::size_t>(info.st_size);
    auto* ptr = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (ptr != MAP_FAILED) data = ptr;
  }
  ::close(fd);
  if (!data) return {};
  return {static_cast<std::byte const*>(data), size};
}

auto fold_path(io::Path key) -> std::string { return io::fold_path(std::move(key)); }

auto mount_key(std::string const& input) -> std::string {
  std::error_code ec;
  auto const      path = fs::absolute(io::native_path(input), ec);
  return fold_path(ec ? io::native_path(input) : path.lexically_normal().native());
}
}  // namespace engine::vfs
