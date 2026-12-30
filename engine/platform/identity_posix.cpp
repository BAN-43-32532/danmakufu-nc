module;
#include <sys/stat.h>
module dnc.engine.session.vfs_host;
import std;
import dnc.engine.core.directory;

namespace engine::runtime {
auto identity(std::string const& path) -> FileIdentity {
  struct stat meta{};
  if (::stat(io::native_path(path).c_str(), &meta) != 0) return {};
  auto const stamp = [](auto t) -> std::uint64_t {
    return static_cast<std::uint64_t>(t.tv_sec) * 1'000'000'000u + static_cast<std::uint64_t>(t.tv_nsec);
  };
  return {
    .index  = static_cast<std::uint64_t>(meta.st_ino),
    .change = stamp(meta.st_ctim),
    .write  = stamp(meta.st_mtim),
    .length = static_cast<std::uint64_t>(meta.st_size),
    .volume = static_cast<std::uint32_t>(meta.st_dev)
  };
}
}  // namespace engine::runtime
