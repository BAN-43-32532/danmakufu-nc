module dnc.engine.core.utility;
import std;
import dnc.engine.core.vfs;

namespace engine::utility {
auto canonicalize_native(std::string_view path) -> std::string { return vfs::canonicalize_path(path); }

auto equal_path_native(std::string_view a, std::string_view b) -> bool {
  return a == b || ascii_case(a, true) == ascii_case(b, true);
}

auto relative_native(std::string_view, std::string_view) -> std::string { return {}; }
}  // namespace engine::utility
