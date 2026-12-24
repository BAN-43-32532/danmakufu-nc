export module dnc.archive.cli;
import std;

export namespace archive_app {
auto cli(std::span<std::string_view const> args) -> int;
}  // namespace archive_app
