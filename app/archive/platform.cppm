export module dnc.archive.platform;
import std;

export namespace archive_app {
auto              emit(std::string_view text, bool failure = false) -> bool;
[[noreturn]] auto invalid_arguments() noexcept -> void;
auto              set_icons(void* handle) noexcept -> void;
}  // namespace archive_app
