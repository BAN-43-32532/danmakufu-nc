module;
#include <version>  // Initialize libstdc++ outside the Windows SDK extern C block.
#include <windows.h>

module dnc.engine.core.log;
import std;
import dnc.engine.asset.unicode;

namespace engine::log {
auto path_prefix_matches(std::string_view value, std::string_view base) -> bool {
  auto prefix    = text::from_utf8(value.substr(0, base.size()));
  auto directory = text::from_utf8(base);
  return prefix && directory && CompareStringOrdinal(prefix->c_str(), -1, directory->c_str(), -1, TRUE) == CSTR_EQUAL;
}
}  // namespace engine::log
