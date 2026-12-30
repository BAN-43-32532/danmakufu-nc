module dnc.engine.graphics.shader;
import std;
import dnc.engine.core.type;
import dnc.engine.core.callback;

namespace engine::shader {
namespace {
constexpr std::string_view unsupported{"dnc: compiling HLSL source requires the Windows shader compiler"};
}  // namespace

auto preprocess(std::string_view, include_resolver, std::string_view) -> std::expected<std::string, std::string> {
  io::diagnostic(std::string{unsupported} + "\n");
  return std::unexpected(std::string{unsupported});
}

auto compile(std::string_view, Diagnostics* diagnostics) -> std::expected<Program, std::string> {
  if (diagnostics) *diagnostics = {.translated = {}, .warnings = std::string{unsupported}};
  io::diagnostic(std::string{unsupported} + "\n");
  return std::unexpected(std::string{unsupported});
}
}  // namespace engine::shader
