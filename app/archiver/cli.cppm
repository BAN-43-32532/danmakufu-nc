export module dnc.archiver.cli;
import std;

export namespace archiver_app {
auto cli(std::span<std::string_view const> args) -> int;
}  // namespace archiver_app
