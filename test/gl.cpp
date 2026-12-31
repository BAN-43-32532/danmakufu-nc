import std;
import dnc.test.texture;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.graphics;
import dnc.engine.graphics.skin;
import dnc.engine.graphics.shader;
import dnc.vendor.sdl;

namespace ranges = std::ranges;

namespace {
using namespace engine::graphics;

// Independent channel equations in blend_mode order. Inputs match the Windows pixel fixture.
constexpr auto channels(unsigned i) {
  constexpr std::array src{66., 198., 132., 99.};
  constexpr std::array dst{135., 39., 202., 173.};
  auto const           s = src[i] / 255., d = dst[i] / 255., a = src[3] / 255., b = dst[3] / 255.;
  auto const           weighted = i == 3 ? a : s * a;
  auto const           over     = weighted + d * (1 - a);
  return std::array{
    s,
    over,
    s + d,
    weighted + d,
    s * d,
    d - weighted,
    d * (1 - s),
    s * (1 - d) + d * (1 - s),
    over,
    over,
    s + d * (1 - s),
    ranges::min(s, d),
    ranges::max(s, d),
    d - s,
    s - d,
    d + s * (1 - b),
    s * b,
    d * a,
    s * (1 - b) + d * (1 - a)
  };
}

static_assert(channels(0).size() == blend_count);

template<class Backend>
auto verify() -> int {
  Backend api;
  if (!api.initialize({.width = 64, .height = 48, .enable_debug_layer = true})) return 1;
  if (!media::blocks(api)) return 30;
  auto const invalid = api.create_render_target(0, 48);
  if (invalid || invalid.error() != engine::error::invalid_argument) return 18;
  auto const a = api.create_render_target({64, 48, true, 4});
  auto const b = api.create_render_target(128, 80);
  if (!a || !b) return 2;
  RenderFrame frame{};
  auto&       pass = frame.passes.emplace_back();
  pass.target      = *a;
  auto& sprites    = pass.sprites.emplace_back();
  sprites.instances.push_back({.x = 0, .y = 0, .w = 64, .h = 24, .color = 0xffff0000});
  sprites.instances.push_back({.x = 0, .y = 24, .w = 64, .h = 24, .color = 0xff0000ff});
  frame.presents.push_back({*a, *b, {}});
  if (!api.submit(frame)) return 3;
  std::vector<std::uint8_t> pixels;
  unsigned                  w{}, h{};
  if (!api.readback_rgba(*b, w, h, pixels) || w != 128 || h != 80) return 4;
  auto const channel = [&](unsigned x, unsigned y, unsigned c) { return pixels[(y * w + x) * 4 + c]; };
  if (channel(64, 20, 0) != 255 || channel(64, 60, 2) != 255 || channel(0, 20, 0) != 0) return 5;
  frame.presents.front().config.stretch_fill = true;
  if (!api.submit(frame) || !api.readback_rgba(*b, w, h, pixels) || channel(0, 20, 0) != 255) return 6;
  for (auto mode:
       {present_filter::compat_bilinear,
        present_filter::integer_nearest,
        present_filter::sharp_bilinear,
        present_filter::bicubic_lanczos,
        present_filter::easu}) {
    auto& cfg      = frame.presents.front().config;
    cfg.filter     = mode;
    cfg.enable_cas = true;
    cfg.aa         = present_aa::fxaa;
    if (
      !api.submit(frame) || !api.readback_rgba(*b, w, h, pixels) || channel(64, 20, 0) < 254 || channel(64, 60, 2) < 254
    )
      return 11;
  }
  frame.presents.clear();
  pass.sprites.clear();
  auto& draw    = pass.draws.emplace_back();
  draw.vertices = {
    { 0,  0, 0, 0, 0, 0xff00ff00},
    {64,  0, 0, 0, 0, 0xff00ff00},
    { 0, 48, 0, 0, 0, 0xff00ff00}
  };
  draw.scissor     = {0, 0, 20, 40};
  pass.clear.color = engine::math::Color::from_rgba8({135, 39, 202, 173});
  for (auto& v: draw.vertices) v.color = 0x6342c684;
  for (unsigned index = 0; index < blend_count; ++index) {
    draw.blend = static_cast<blend_mode>(index);
    if (!api.submit(frame) || !api.readback_rgba(*a, w, h, pixels)) return 7;
    for (unsigned i{}; i < 4; ++i) {
      auto const value = std::lround(ranges::clamp(channels(i)[index], 0., 1.) * 255.);
      if (std::abs(value - channel(10, 10, i)) > 1) {
        std::println(std::cerr, "blend {} channel {} expected {} got {}", index, i, value, channel(10, 10, i));
        return 16;
      }
    }
  }
  pass.clear = {};
  for (auto& v: draw.vertices) v.color = 0xff00ff00;
  draw.blend = blend_mode::opaque;
  if (
    !api.submit(frame) || !api.readback_rgba(*a, w, h, pixels) || channel(10, 10, 1) != 255 || channel(25, 10, 1) != 0
  )
    return 8;
  auto const fx = engine::shader::compile(R"(
float gain;
float4 paint(float4 color:COLOR0):COLOR0{
return float4(pow(-color.g*gain,2),0,-pow(-color.g*gain,5),1);
}
technique Main {pass P { PixelShader=compile ps_3_0 paint(); }}
)");
  if (!fx) {
    std::println(std::cerr, "{}", fx.error());
    return 17;
  }
  auto invalid_program = *fx;
  invalid_program.techniques[0].passes[0].pixel.clear();
  if (api.create_shader(invalid_program)) return 32;
  auto const effect = api.create_shader(*fx);
  if (!effect) return 19;
  draw.shader.shader        = *effect;
  draw.shader.cbuffer_bytes = fx->techniques[0].passes[0].defaults;
  fx->techniques[0].passes[0].constants.front().set_float(0, draw.shader.cbuffer_bytes, 1.f);
  if (!api.submit(frame) || !api.readback_rgba(*a, w, h, pixels)) return 20;
  if (channel(10, 10, 0) != 255 || channel(10, 10, 1) != 0 || channel(10, 10, 2) != 255 || channel(10, 10, 3) != 255) {
    std::println(
      std::cerr,
      "custom color {} {} {} {}",
      channel(10, 10, 0),
      channel(10, 10, 1),
      channel(10, 10, 2),
      channel(10, 10, 3)
    );
    return 21;
  }
  if (!api.destroy_shader(*effect) || api.submit(frame)) return 22;
  draw.shader = {};
  if (!api.submit(frame) || !api.readback_rgba(*a, w, h, pixels) || channel(10, 10, 1) != 255) return 23;
  {
    auto const clamp_fx = engine::shader::compile(R"fx(
texture src;
sampler2D s0 = sampler_state { Texture=<src>; MinFilter=Linear; MagFilter=Linear; AddressU=Wrap; AddressV=Wrap; };
float4 shade(float2 uv:TEXCOORD0):COLOR0{
  float4 c = tex2D(s0, uv);
  c.a = 1.0;
  return c;
}
technique main { pass p0 { PixelShader = compile ps_3_0 shade(); } }
)fx");
    if (!clamp_fx) std::print(std::cerr, "{}", clamp_fx.error());
    if (!clamp_fx) return 24;
    auto const                         clamp_handle = api.create_shader(*clamp_fx);
    auto const                         clamp_rt     = api.create_render_target(4, 4);
    std::array<std::uint8_t, 16> const texel_bytes{0, 0, 0, 255, 255, 255, 255, 0, 255, 255, 255, 0, 255, 255, 255, 0};
    auto const clamp_tex = api.create_texture(2, 2, pixel_format::rgba8_unorm, std::as_bytes(std::span{texel_bytes}));
    if (!clamp_handle || !clamp_rt || !clamp_tex) return 25;
    RenderPass clamp_pass{};
    clamp_pass.target         = *clamp_rt;
    clamp_pass.logical_width  = 4.f;
    clamp_pass.logical_height = 4.f;
    clamp_pass.clear          = {
      {0, 0, 0, 0},
      true
    };
    auto& clamp_draw                 = clamp_pass.draws.emplace_back();
    clamp_draw.primitive             = topology::triangle_strip;
    clamp_draw.blend                 = blend_mode::opaque;
    clamp_draw.cull                  = cull_mode::none;
    clamp_draw.shader                = {*clamp_handle};
    clamp_draw.shader.textures.at(0) = *clamp_tex;
    clamp_draw.vertices              = {
      {0.f, 0.f, 0.f,  0.f,  0.f, 0xffffffffu},
      {4.f, 0.f, 0.f, 0.5f,  0.f, 0xffffffffu},
      {0.f, 4.f, 0.f,  0.f, 0.5f, 0xffffffffu},
      {4.f, 4.f, 0.f, 0.5f, 0.5f, 0xffffffffu},
    };
    std::vector<std::uint8_t> out_pixels;
    unsigned                  ow{}, oh{};
    if (!(api.submit({{clamp_pass}}) && api.readback_rgba(*clamp_rt, ow, oh, out_pixels) && ow == 4 && oh == 4))
      return 26;
    for (std::size_t i = 0; i < out_pixels.size(); i += 4)
      if (!(out_pixels[i] == 0 && out_pixels[i + 1] == 0 && out_pixels[i + 2] == 0 && out_pixels[i + 3] == 255))
        return 26;
    if (!(api.destroy_texture(*clamp_tex) && api.destroy_render_target(*clamp_rt) && api.destroy_shader(*clamp_handle)))
      return 26;
  }
  {
    auto const paired = engine::shader::compile(R"fx(
struct Payload {float4 position:POSITION; float4 tint:COLOR0;};
Payload transform(float3 p:POSITION,float4 tint:COLOR0){
 Payload value;value.position=float4(p.x/32-1,1-p.y/24,0,1);value.tint=tint;return value;
}
float4 shade(Payload p):COLOR0 { return p.tint; }
technique pair {pass main {VertexShader=compile vs_3_0 transform(); PixelShader=compile ps_3_0 shade();}}
)fx");
    if (!paired) {
      std::println(std::cerr, "{}", paired.error());
      return 27;
    }
    auto const pair_handle = api.create_shader(*paired);
    if (!pair_handle) return 28;
    draw.shader.shader = *pair_handle;
    draw.shader.vertex = true;
    for (auto& v: draw.vertices) v.color = 0xffc43117;
    if (!api.submit(frame) || !api.readback_rgba(*a, w, h, pixels)) return 29;
    if (channel(10, 10, 0) != 196 || channel(10, 10, 1) != 49 || channel(10, 10, 2) != 23 || channel(10, 10, 3) != 255)
      return 30;
    if (!api.destroy_shader(*pair_handle)) return 31;
    draw.shader = {};
  }
  auto const program = engine::shader::skin_program();
  if (!program) return 12;
  auto const skin = api.create_shader(*program);
  if (!skin) return 13;
  draw               = {};
  draw.blend         = blend_mode::opaque;
  draw.shader.shader = *skin;
  draw.shader.vertex = true;
  // SM5 column-major float4x3 palette and float4x4 view projection.
  std::array<float, 992> uniforms{};
  uniforms[4] = uniforms[7] = uniforms[11] = 1;
  for (unsigned i = 0; i < 3; ++i) uniforms[16 + 5 * i] = 1;
  for (unsigned i = 0; i < 4; ++i) uniforms[976 + 5 * i] = 1;
  draw.shader.cbuffer_bytes.assign_range(std::as_bytes(std::span{uniforms}));
  for (auto p: std::array{
         std::pair{-1.f, -1.f},
         std::pair{ 1.f, -1.f},
         std::pair{ 0.f,  1.f}
  })
    draw.skin.push_back({
      .position = {p.first, p.second, 0.5f},
        .weights = {1, 0, 0, 0},
        .indices = {},
        .normal = {0, 0, 1},
        .uv = {}
    });
  if (
    !api.submit(frame) || !api.readback_rgba(*a, w, h, pixels) || channel(32, 24, 0) != 255 || channel(32, 24, 1) != 0
  )
    return 14;
  if (!api.destroy_shader(*skin) || api.submit(frame)) return 15;
  draw = {};
  pass.draws.clear();
  if (!api.destroy_render_target(*a) || api.submit(frame)) return 9;
  auto const fresh = api.create_render_target(64, 48);
  if (
    !fresh
    || *fresh == *a
    || api.render_target_texture(*a)
    || !api.destroy_render_target(*fresh)
    || !api.destroy_render_target(*b)
  )
    return 10;
  return api.telemetry().debug_error_count ? 31 : 0;
}
}  // namespace

auto main() -> int {
#if defined(DNC_TEST_VULKAN)
  if (auto rc = verify<VulkanBackend>()) {
    SDL_Log("vulkan test result %d (%s)", rc, SDL_GetError());
    return 100 + rc;
  }
#endif
  auto const rc = verify<GlBackend>();
  if (rc) SDL_Log("gl test result %d (%s)", rc, SDL_GetError());
  return rc;
}
