module;
#ifdef _WIN32
#  include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#  include <windows.h>
#endif
module dnc.engine.platform.order;
import std;

namespace engine::platform {
bool path_before(std::wstring const& first, std::wstring const& second) noexcept {
#ifdef _WIN32
  auto const order = CompareStringW(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, first.c_str(), -1, second.c_str(), -1);
  if (order) return order == CSTR_LESS_THAN;
#endif
  return first < second;
}
}  // namespace engine::platform
