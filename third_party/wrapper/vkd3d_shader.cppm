export module dnc.vendor.vkd3d_shader;
import std;
import dnc.engine.core.callback;

export namespace vkd {
struct File {
  std::string path, contents;
};

using Resolver = engine::FunctionRef<std::expected<File, std::string>(std::string_view, std::string_view, bool)>;
using Code     = std::expected<std::vector<std::byte>, std::string>;

struct Source {
  std::string_view text;
  std::string      entry, profile, path;
  std::string*     warnings{};
};

[[nodiscard]] auto preprocess_hlsl(Source const& input, Resolver resolver) -> std::expected<std::string, std::string>;
[[nodiscard]] auto compile_hlsl_to_dxbc(Source const& input) -> Code;
[[nodiscard]] auto compile_hlsl_to_spirv(Source const& input) -> Code;
}  // namespace vkd
