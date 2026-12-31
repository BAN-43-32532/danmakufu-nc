module dnc.engine.core.log;
import std;

namespace engine::log {
auto path_prefix_matches(std::string_view value, std::string_view base) -> bool { return value.starts_with(base); }
}  // namespace engine::log
