export module dnc.engine.graphics.effect;
import std;
import dnc.engine.graphics.shader;
import dnc.engine.core.callback;

export namespace engine::shader::effect {
using Stage =
  engine::FunctionRef<std::expected<bytecode, std::string>(std::string_view, char const*, char const*, Diagnostics*)>;
[[nodiscard]] auto build(std::string_view, Diagnostics*, Stage) -> std::expected<Program, std::string>;
[[nodiscard]] auto reflect(std::span<std::byte const>, Pass&, bool vertex) -> std::expected<void, std::string>;
[[nodiscard]] auto compile_portable(std::string_view, Diagnostics* = nullptr) -> std::expected<Program, std::string>;
[[nodiscard]] auto expand(std::string_view, include_resolver, std::string_view)
  -> std::expected<std::string, std::string>;
}  // namespace engine::shader::effect
