export module dnc.config.platform;
import std;

export namespace desktop {
[[nodiscard]] auto launch() -> bool;
[[noreturn]] void  invalid_arguments() noexcept;
bool               emit_bytes(std::string_view text);
bool               emit_line(std::string_view text);
bool               emit_error(std::string_view text);
}  // namespace desktop
