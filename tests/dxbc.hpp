#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <d3dcompiler.h>
#include <string_view>
#include <utility>

#include "../engine/graphics/builtin.hpp"

import dnh.engine.shader;

namespace fixtures {
inline constexpr char const*
  entries[]{"vs_main", "vs_sprite", "vs_mesh", "ps_main", "ps_skin", "vs_present", "ps_present"};

inline auto
compile(char const* entry, std::string_view source = engine::graphics::builtin::source, char const* profile = nullptr)
  -> engine::shader::bytecode {
  ID3DBlob * code{}, *errors{};
  auto const hr = D3DCompile(
    source.data(),
    source.size(),
    nullptr,
    nullptr,
    nullptr,
    entry,
    profile ? profile : (entry[0] == 'v' ? "vs_5_0" : "ps_5_0"),
    D3DCOMPILE_ENABLE_STRICTNESS,
    0,
    &code,
    &errors
  );
  if (errors) {
    std::fputs(static_cast<char const*>(errors->GetBufferPointer()), stderr);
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
    std::fprintf(stderr, "Translation failed at %zu opcode=%u: %s\n", e.word_offset, e.opcode, e.message.c_str());
    std::exit(1);
  }
  return std::move(*module);
}
}  // namespace fixtures
