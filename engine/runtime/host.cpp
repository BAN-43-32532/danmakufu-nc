module dnc.engine.runtime.host;
import std;

namespace engine::runtime {
auto Services::ready() const noexcept -> bool { return textures && sounds && graphics && input && camera && camera2d; }
}  // namespace engine::runtime
