module dnc.engine.platform.order;
import std;

namespace engine::platform {
auto path_before(std::string_view first, std::string_view second) -> bool { return first < second; }
}  // namespace engine::platform
