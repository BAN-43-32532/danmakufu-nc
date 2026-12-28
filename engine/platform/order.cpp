module;
#ifdef _WIN32
#  include <version>
#  include <windows.h>
#endif
module dnc.engine.platform.order;
import std;
import dnc.engine.core.directory;

namespace engine::platform {
auto path_before(std::string_view first, std::string_view second) -> bool {
#ifdef _WIN32
  auto const a = io::native_path(first), b = io::native_path(second);
  auto const order = CompareStringW(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, a.c_str(), -1, b.c_str(), -1);
  if (order) return order == CSTR_LESS_THAN;
#endif
  return first < second;
}
}  // namespace engine::platform
