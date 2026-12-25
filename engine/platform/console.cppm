export module dnc.engine.platform.console;
import std;

export namespace engine::platform::console {
auto              emit(std::string_view text, bool failure = false) -> bool;
[[noreturn]] auto invalid_arguments() noexcept -> void;
}  // namespace engine::platform::console
