export module dnc.engine.platform.order;
import std;

export namespace engine::platform {
[[nodiscard]] auto path_before(std::string_view first, std::string_view second) -> bool;
}  // namespace engine::platform
