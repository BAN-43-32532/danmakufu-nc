module dnc.engine.graphics.effect;
import std;
import dnc.engine.core.callback;
import dnc.engine.graphics.shader;
import dnc.vendor.vkd3d_shader;

namespace engine::shader::effect {
namespace {
template<class value_type>
using result = std::expected<value_type, std::string>;
using view   = std::string_view;
}  // namespace

auto expand(view source, include_resolver resolver, view path) -> result<std::string> {
  if (source.starts_with("\xef\xbb\xbf")) source.remove_prefix(3);
  return vkd::preprocess_hlsl(
    {source, {}, {}, std::string{path}},
    [&](view name, view parent, bool system) -> std::expected<vkd::File, std::string> {
    auto file = resolver({name, parent, system});
    if (!file) return std::unexpected(file.error());
    return vkd::File{std::move(file->path), std::move(file->contents)};
  }
  );
}

auto compile_portable(view source, Diagnostics* diagnostics) -> result<Program> {
  if (diagnostics) *diagnostics = {};
  auto const stage = [](view text, char const* entry, char const* profile, Diagnostics* diag) {
    return vkd::compile_hlsl_to_dxbc({text, entry, profile, {}, diag ? &diag->warnings : nullptr});
  };
  if (!source.contains('#')) return build(source, diagnostics, stage);
  auto expanded = expand(source, reject_include, {});
  if (!expanded) return std::unexpected(expanded.error());
  return build(*expanded, diagnostics, stage);
}
}  // namespace engine::shader::effect
