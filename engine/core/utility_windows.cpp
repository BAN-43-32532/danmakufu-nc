module;
#include <version>
#include <shlwapi.h>
#include <windows.h>

module dnc.engine.core.utility;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.vfs;

namespace engine::utility {
auto canonicalize_native(std::string_view path) -> std::string {
  auto         native = io::native_path(path);
  std::wstring result(MAX_PATH, L'\0');
  if (native.size() < MAX_PATH && PathCanonicalizeW(result.data(), native.c_str())) return io::utf8_path(result.data());
  return vfs::canonicalize_path(path);
}

auto equal_path_native(std::string_view a, std::string_view b) -> bool {
  if (a == b) return true;
  auto left  = io::native_path(a);
  auto right = io::native_path(b);
  return !left.empty()
      && !right.empty()
      && CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_EQUAL;
}

auto relative_native(std::string_view from, std::string_view to) -> std::string {
  auto         start    = io::native_path(from);
  auto         end_path = io::native_path(to);
  std::wstring result(MAX_PATH, L'\0');
  if (
    start.size() < MAX_PATH
    && end_path.size() < MAX_PATH
    && PathRelativePathToW(
      result.data(), start.c_str(), FILE_ATTRIBUTE_DIRECTORY, end_path.c_str(), FILE_ATTRIBUTE_DIRECTORY
    )
  )
    return PathProperty::get_file_directory(io::utf8_path(result.data()));
  return {};
}
}  // namespace engine::utility
