module dnc.engine.graphics.shader;
import std;
import dnc.engine.core.callback;
import dnc.engine.graphics.effect;

namespace engine::shader {
auto preprocess(std::string_view source, include_resolver resolver, std::string_view path)
  -> std::expected<std::string, std::string> {
  return effect::expand(source, resolver, path);
}

auto compile(std::string_view source, Diagnostics* diagnostics) -> std::expected<Program, std::string> {
  return effect::compile_portable(source, diagnostics);
}
}  // namespace engine::shader

namespace engine::shader {
auto shader_compiler_version() noexcept -> std::uint64_t { return 0; }
}  // namespace engine::shader
