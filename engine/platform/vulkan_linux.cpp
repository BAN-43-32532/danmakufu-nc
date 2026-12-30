module dnc.engine.graphics.vk_instance;
import std;

namespace engine::graphics::vk {
auto loader_path() -> std::string { return "libvulkan.so.1"; }
}  // namespace engine::graphics::vk
