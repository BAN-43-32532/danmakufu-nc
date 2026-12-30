module;
#include <cstdlib>
#include <d3dcompiler.h>

module dnc.test.dxbc;
import std;
import dnc.engine.graphics.builtin;
import dnc.engine.graphics.shader;

namespace fixtures {
auto compile(std::string_view entry, std::string_view source, std::string_view profile, bool effect_stage)
  -> engine::shader::bytecode {
  ID3DBlob * code{}, *errors{};
  auto const hr = D3DCompile(
    source.data(),
    source.size(),
    nullptr,
    nullptr,
    nullptr,
    std::string(entry).c_str(),
    profile.empty() ? (entry.starts_with("v") ? "vs_5_0" : "ps_5_0") : std::string(profile).c_str(),
    effect_stage ? D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY | D3DCOMPILE_OPTIMIZATION_LEVEL3
                 : D3DCOMPILE_ENABLE_STRICTNESS,
    0,
    &code,
    &errors
  );
  if (errors) {
    std::print("{}", std::string_view(static_cast<char const*>(errors->GetBufferPointer()), errors->GetBufferSize()));
    errors->Release();
  }
  if (FAILED(hr)) std::terminate();
  engine::shader::bytecode result(code->GetBufferSize());
  std::ranges::copy_n(static_cast<std::byte const*>(code->GetBufferPointer()), result.size(), result.begin());
  code->Release();
  return result;
}
}  // namespace fixtures
