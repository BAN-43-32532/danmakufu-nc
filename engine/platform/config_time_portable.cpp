module dnc.engine.core.config;
import std;
import dnc.engine.core.directory;

namespace fs = std::filesystem;

namespace engine::config {
auto query_mtime(std::string_view path) -> FileTime {
  std::error_code ec;
  auto const      stamp = fs::last_write_time(io::native_path(path), ec);
  if (ec)
    return {.exists = ec != std::errc::no_such_file_or_directory && ec != std::errc::not_a_directory, .modified = {}};
  return {.exists = true, .modified = static_cast<std::uint64_t>(stamp.time_since_epoch().count())};
}
}  // namespace engine::config
