import std;
import dnc.engine.graphics;
import dnc.engine.core.vfs;
import dnc.engine.asset.unicode;
import dnc.vendor.spirv_cross;
import dnc.vendor.vkd3d_shader;
import dnc.engine.graphics.shader;
import dnc.engine.graphics.effect;

namespace {
namespace fx          = engine::shader;
constexpr auto sample = R"(
sampler image : register(s0);
float amount;
int mode;
float4x4 world : WORLD;
float4 paint(float2 uv : TEXCOORD0) : COLOR0 {
return tex2D(image,uv) * amount + mode * world[0]; }
technique Main { pass P { PixelShader = compile ps_3_0 paint(); } }
)";

struct Corpus {
  engine::graphics::GlBackend     gl;
  engine::graphics::VulkanBackend vk;

  auto check(std::string_view name, std::string_view source, bool layout = false) -> bool {
    fx::Diagnostics diag;
    auto            prog = fx::compile(source, &diag);
    if (!prog) {
      std::println(std::cerr, "{} {} {}", name, prog.error(), diag.translated);
      return false;
    }
    for (auto const& tech: prog->techniques)
      for (auto const& pass: tech.passes) {
        if (layout && (
          pass.constants.size() != 3 || pass.cbuffer_size != 80 || pass.constants[1].offset != 4
          || pass.constants[1].type != fx::scalar_type::int_type || pass.constants[2].semantic != "WORLD"
          || pass.constants[2].rows != 4 || pass.constants[2].columns != 4 || pass.textures.size() != 1
          || pass.textures.front().slot != 0)) {
          std::println(std::cerr, "layout {} {} {}", pass.cbuffer_size, pass.constants.size(), pass.textures.size());
          return false;
        }
        for (auto const* code: {&pass.vertex, &pass.pixel}) {
          if (code->empty()) continue;
          auto module = fx::translate_dxbc(*code);
          if (!module) {
            auto const& err = module.error();
            std::println(std::cerr, "{} opcode {} at {} {}", name, err.opcode, err.word_offset, err.message);
            return false;
          }
          if (!fx::validate_spirv(module->words)) return false;
          for (auto target: {cross::GlslTarget::desktop_330, cross::GlslTarget::es_300}) {
            auto glsl = cross::spirv_to_glsl(module->words, target);
            if (!glsl) {
              std::println(std::cerr, "{} {}", name, glsl.error());
              return false;
            }
            if (
              layout && (!glsl->contains("DncScenePS") || !glsl->contains("UserParamsPS") || !glsl->contains("dncT0S0"))
            )
              return false;
          }
          auto bad = *code;
          bad.pop_back();
          fx::Pass rejected;
          if (fx::effect::reflect(bad, rejected, false)) return false;
        }
      }
    if (!layout) {
      auto const load = [&](auto& backend) {
        auto handle = backend.create_shader(*prog);
        if (!handle) return false;
        return backend.destroy_shader(*handle).has_value();
      };
      auto const a = load(gl), b = load(vk);
      if (!a || !b) {
        std::println(std::cerr, "{} GL={} Vulkan={}", name, a, b);
        return false;
      }
    }
    std::println("{} OK", name);
    return true;
  }
};
}  // namespace

auto main(int argc, char** argv) -> int {
  auto file = fx::preprocess("#include \"test.fx\"\n", [](fx::IncludeRequest r) -> fx::include_result {
    return fx::IncludeSource{std::string{r.name}, sample};
  }, "main.fx");
  if (!file) {
    std::println(std::cerr, "{}", file.error());
    return 1;
  }
  Corpus corpus;
  if (
    argc > 1
    && (!corpus.gl.initialize({.width = 64, .height = 48}) || !corpus.vk.initialize({.width = 64, .height = 48, .prewarm = false}))
  )
    return 9;
  auto ok = corpus.check("sample", *file, true);
  {
    constexpr std::string_view nested_blur = R"(
sampler Tex0 : register(s0);
float m_frame;
float4 PS(float2 uv : TEXCOORD0) : COLOR0 {
  float4 pix = 0;
  for (float i = 0; i < 16; ++i) {
    for (float j = 0; j < 64; ++j) {
      float a = radians(45 + j * (360.0 / 64.0) + m_frame);
      pix += tex2D(Tex0, uv + float2((i / 32.0) * cos(a), (i / 32.0) * sin(a)));
    }
  }
  return pix / 8.0;
}
technique T { pass P { PixelShader = compile ps_3_0 PS(); } }
)";
    auto const                 prog = fx::compile(nested_blur);
    auto                       glsl = std::expected<std::string, std::string>{std::unexpected("compile failed")};
    if (prog && !prog->techniques.empty() && !prog->techniques[0].passes.empty()) {
      if (auto mod = fx::translate_dxbc(prog->techniques[0].passes[0].pixel); mod && fx::validate_spirv(mod->words))
        glsl = cross::spirv_to_glsl(mod->words, cross::GlslTarget::es_300);
      else glsl = std::unexpected("translate failed");
    }
    if (!glsl || glsl->size() >= 65536 || (!glsl->contains("for (") && !glsl->contains("while ("))) {
      std::println(
        std::cerr, "nested_blur failed size={} err={}", glsl ? glsl->size() : 0, glsl ? "" : glsl.error()
      );
      ok = false;
    } else std::println("nested_blur OK size={}", glsl->size());
  }
  for (auto const& source: {
         vkd::Source{"[numthreads(1,1,1)] void main() {}", "main", "cs_5_0", {}},
         vkd::Source{"float4 main():SV_Target{return 1;}", "main", "ps_4_0", {}}
  }) {
    auto a = vkd::compile_hlsl_to_dxbc(source), b = vkd::compile_hlsl_to_spirv(source);
    if (!a || !b || b->size() < 20 || b->front() != std::byte{3}) {
      std::println(std::cerr, "{} {} {}", source.profile, a ? "" : a.error(), b ? "" : b.error());
      ok = false;
    }
  }
  for (int i = 1; i < argc; ++i) {
    if (std::string_view{argv[i]}.ends_with(".dat")) {
      auto entries = engine::vfs::index_archive(argv[i]);
      if (!entries) return 3;
      auto count = 0;
      for (auto const& entry: *entries) {
        if (!entry.name.ends_with(".hlsl") && !entry.name.ends_with(".fx")) continue;
        if (entry.size > 16 * 1024 * 1024) return 4;
        std::vector<std::byte> bytes(static_cast<std::size_t>(entry.size));
        if (!entry.read(bytes)) return 5;
        auto text = engine::text::decode_text(bytes, engine::text::script_codepage());
        if (!text) return 6;
        auto utf = engine::text::to_utf8(text->text);
        if (!utf) return 7;
        if (!utf->contains("technique")) continue;
        ++count;
        if (!corpus.check(entry.directory + entry.name, *utf)) ok = false;
      }
      if (!count) return 8;
      continue;
    }
    std::ifstream      input{argv[i], std::ios::binary};
    std::ostringstream content;
    content << input.rdbuf();
    if (!corpus.check(argv[i], content.view())) ok = false;
  }
  return ok ? 0 : 2;
}
