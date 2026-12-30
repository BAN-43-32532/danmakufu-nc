export module dnc.test.dxbc;
import std;
import dnc.engine.graphics.builtin;
import dnc.engine.graphics.shader;

export namespace fixtures {
auto verified(engine::shader::bytecode const&, bool vertex) -> bool;
inline constexpr std::array<std::string_view, 7>
  entries{"vs_main", "vs_sprite", "vs_mesh", "ps_main", "ps_skin", "vs_present", "ps_present"};

auto compile(
  std::string_view entry,
  std::string_view source       = engine::graphics::builtin::source,
  std::string_view profile      = {},
  bool             effect_stage = false
) -> engine::shader::bytecode;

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
    std::terminate();
  }
  return std::move(*module);
}
}  // namespace fixtures
