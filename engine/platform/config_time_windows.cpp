module;
#include <version>
#include <windows.h>
module dnc.engine.core.config;
import std;
import dnc.engine.core.directory;

namespace engine::config {
auto query_mtime(std::string_view path) -> FileTime {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  auto const                physical = io::extended_path(io::native_path(path));
  if (!GetFileAttributesExW(physical.c_str(), GetFileExInfoStandard, &data)) {
    auto const err = GetLastError();
    return {.exists = err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND, .modified = {}};
  }
  auto const time = data.ftLastWriteTime;
  return {.exists = true, .modified = (std::uint64_t{time.dwHighDateTime} << 32U) | time.dwLowDateTime};
}
}  // namespace engine::config
