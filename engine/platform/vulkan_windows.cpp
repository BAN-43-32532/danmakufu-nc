module;
#include <version>
#include <windows.h>
module dnc.engine.graphics.vk_instance;
import std;
import dnc.engine.core.directory;

namespace engine::graphics::vk {
auto loader_path() -> std::string {
  std::array<wchar_t, MAX_PATH> path{};
  auto const                    n = GetSystemDirectoryW(path.data(), static_cast<unsigned>(path.size()));
  if (!n || n >= path.size()) return {};
  return io::utf8_path({path.data(), n}) + "\\vulkan-1.dll";
}
}  // namespace engine::graphics::vk
