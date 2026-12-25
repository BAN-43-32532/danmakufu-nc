module;
#include <cstdlib>
#include <d3dcompiler.h>

export module dnc.test.dxbc;
import std;
import dnc.engine.graphics.builtin;
import dnc.engine.graphics.shader;

export namespace fixtures {
inline constexpr std::array<std::string_view, 7> entries{"vs_main", "vs_sprite", "vs_mesh", "ps_main", "ps_skin", "vs_present", "ps_present"};

inline auto compile(
  std::string_view entry,
  std::string_view source       = engine::graphics::builtin::source,
  std::string_view profile      = {},
  bool             effect_stage = false
) -> engine::shader::bytecode {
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
    std::print("{}", std::string_view(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()));
    errors->Release();
  }
  if (FAILED(hr)) std::exit(1);
  engine::shader::bytecode result(code->GetBufferSize());
  std::memcpy(result.data(), code->GetBufferPointer(), result.size());
  code->Release();
  return result;
}

inline constexpr std::string_view effect = R"fx(
int count;
uint mode;
bool enabled;
row_major float4x4 weights;
texture first; texture second;
sampler2D a = sampler_state {Texture=<first>;};
sampler2D b:register(s7) = sampler_state {Texture=<second>;};
float4 shade(float2 uv:TEXCOORD0, float2 pos:VPOS):COLOR0 {
 float4 color=tex2D(a,uv);
 if(enabled)color+=tex2D(b,uv)*pos.x;
 for(int j=0;j<count;++j)color+=weights[j&3]*pos.y;
 return mode==1 ? color : color.bgra;
}
technique main {pass p {PixelShader=compile ps_3_0 shade();}}
)fx";

inline auto translate(engine::shader::bytecode const& code) -> engine::shader::SpirvModule {
  auto module = engine::shader::translate_dxbc(code);
  if (!module) {
    auto const& e = module.error();
    std::println("Translation failed at {} opcode={}: {}", e.word_offset, e.opcode, e.message);
    std::exit(1);
  }
  return std::move(*module);
}
}  // namespace fixtures
