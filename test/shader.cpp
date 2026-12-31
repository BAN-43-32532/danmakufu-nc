#include <cstddef>
#include <cstdint>
#include <cstdlib>

import std;
import dnc.engine.graphics.effect;
import dnc.engine.platform;
import dnc.engine.core.directory;
import dnc.engine.core.vfs;
import dnc.engine.asset.unicode;
import dnc.test.fixture;
import dnc.engine.session.render_session;
import dnc.test.dxbc;
import dnc.test.pixel;
import dnc.engine.graphics.shader;
import dnc.engine.core.math;
import dnc.engine.graphics;
import dnc.engine.core.type;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;
namespace ranges = std::ranges;
namespace views  = std::views;

namespace {
namespace fx = engine::shader;

constexpr std::string_view clamp_effect{R"fx(
texture src;
sampler2D s0 = sampler_state { Texture=<src>; MinFilter=Linear; MagFilter=Linear; AddressU=Wrap; AddressV=Wrap; };
float4 shade(float2 uv:TEXCOORD0):COLOR0{
  float4 c = tex2D(s0, uv);
  c.a = 1.0;
  return c;
}
technique main { pass p0 { PixelShader = compile ps_3_0 shade(); } }
)fx"};

auto require(bool value, std::source_location loc = std::source_location::current()) -> void {
  if (!value) {
    std::println(std::cerr, "Shader test failed at line {}", loc.line());
    std::terminate();
  }
}

auto checked_compile(std::string_view source, fx::Diagnostics* diagnostics = nullptr)
  -> std::expected<fx::Program, std::string> {
  auto result = fx::compile(source, diagnostics);
  if (!result) return result;
  auto const verify = [](fx::Program const& program) {
    for (auto const& tech: program.techniques)
      for (auto const& pass: tech.passes) {
        if (!pass.vertex.empty()) require(fixtures::verified(pass.vertex, true));
        if (!pass.pixel.empty()) require(fixtures::verified(pass.pixel, false));
      }
  };
  verify(*result);
  auto candidate = fx::effect::compile_portable(source);
  if (candidate) verify(*candidate);
  else std::println(std::cerr, "vkd3d comparison: {}", candidate.error());
  return result;
}

template<class T>
auto read_field(std::span<std::byte const> bytes, std::size_t offset) -> T {
  static_assert(std::is_trivially_copyable_v<T>);
  require(offset <= bytes.size() && bytes.size() - offset >= sizeof(T));
  T value{};
  ranges::copy(bytes.subspan(offset, sizeof(T)), std::as_writable_bytes(std::span{&value, 1}).begin());
  return value;
}

template<class T>
auto write_field(std::span<std::byte> bytes, std::size_t offset, T const& value) -> void {
  static_assert(std::is_trivially_copyable_v<T>);
  require(offset <= bytes.size() && bytes.size() - offset >= sizeof(T));
  ranges::copy(std::as_bytes(std::span{&value, 1}), bytes.subspan(offset).begin());
}

template<engine::graphics::render_backend backend_type>
auto warp(fx::Program const& skin, PixelComparison& diff, bool integrated, bool portable = false) -> void {
  auto const compile_fx = [&](std::string_view source) {
    return portable ? fx::effect::compile_portable(source) : checked_compile(source);
  };
  using namespace engine::graphics;
  static_assert(render_backend<D3d12Backend> && sizeof(ShaderHandle) == 8);
  auto program = compile_fx(R"fx(
 /* technique bogus { */ float gain = 0.5;float4 tint = float4(0.5,1,1,1);
 texture first;texture second;
 sampler2D left_sample=sampler_state{Texture=<first>;MinFilter=Point;MagFilter=Point;};
 sampler2D right_sample:register(s7)=sampler_state{Texture=<second>;AddressV=Clamp;};
 float4 shade(float2 uv:TEXCOORD0,uniform float mix_value):COLOR0 {
 // pass fake { }
 return (tex2D(left_sample,uv)*gain+tex2D(right_sample,uv)*mix_value)*tint;
 }
 struct link_data { float4 pos:POSITION; float2 uv:TEXCOORD0; };
 link_data transform(float3 pos:POSITION, float2 uv:TEXCOORD0,uniform float scale) {
 link_data v;
 v.pos=float4(pos.x*scale-1,1-pos.y*scale,0,1);v.uv=uv;return v;
 }
 float4 paired(link_data v):COLOR0{return tex2D(left_sample,v.uv);}
 struct colored { float4 pos:POSITION; float4 tint:COLOR0; };
 colored color_vertex(float3 pos:POSITION, float4 tint:COLOR0) {
   colored v;
   v.pos=float4(pos.x*0.25-1,1-pos.y*0.25,0,1);
   v.tint=tint;
   return v;
 }
 float4 color_pixel(colored v):COLOR0{return v.tint;}
 technique initial {pass p0 { PixelShader=compile ps_2_0 shade(0.5); }}
 technique second_tech {
 pass p1 { PixelShader=compile ps_3_0 shade(1); }
 pass p2 { PixelShader=compile ps_3_0 shade(0.25); }
 pass pair { VertexShader=compile vs_3_0 transform(0.25); PixelShader=compile ps_2_0 paired(); }
 pass color_input { VertexShader=compile vs_3_0 color_vertex(); PixelShader=compile ps_3_0 color_pixel(); }
 }
 )fx");
  if (!program) std::print(std::cerr, "{}", program.error());
  require(program.has_value());
  std::println("backend={}", backend_type::backend_name);
  Renderer<backend_type> r;
  require(
    r.initialize({.prefer_warp        = !integrated,
                  .enable_debug_layer = true,
                  .gpu                = integrated ? gpu_preference::integrated : gpu_preference::automatic,
                  .hdr                = hdr_mode::automatic,
                  .prewarm            = false})
      .has_value()
    && (integrated ? !r.telemetry().is_warp : r.telemetry().is_warp || std::same_as<backend_type, VulkanBackend>)
  );
  std::println("adapter={}", r.telemetry().adapter_name);
  auto const cold   = r.telemetry().pipelines_created;
  auto       handle = r.create_shader(*program);
  require(r.telemetry().pipelines_created == cold);
  auto rt      = r.create_render_target(8, 8);
  auto texture = [&](std::array<std::uint8_t, 4> rgba) {
    return r.create_texture(1, 1, pixel_format::rgba8_unorm, std::as_bytes(std::span(rgba)));
  };
  auto red = texture({192, 0, 0, 128}), green = texture({0, 160, 0, 128});
  require(handle && rt && red && green);
  auto const& layout = program->techniques.at(0).passes.at(0);
  require(layout.constants.size() == 2 && layout.textures.size() == 2 && layout.cbuffer_size == 32);
  ShaderBinding binding{*handle};
  binding.cbuffer_bytes.resize(layout.cbuffer_size);
  auto set = [&](std::string_view name, unsigned offset, auto const& value) {
    auto const it = ranges::find(layout.constants, name, &fx::Constant::name);
    require(it != layout.constants.end() && it->offset == offset && it->size == sizeof(value));
    write_field(binding.cbuffer_bytes, it->offset, value);
  };
  set("gain", 0, 0.5F);
  set("tint", 16, std::array{0.5F, 1.F, 1.F, 1.F});
  require(layout.defaults == binding.cbuffer_bytes);
  binding.cbuffer_bytes = layout.defaults;
  for (auto const& t: layout.textures) {
    require((t.name == "first" && t.slot == 0) || (t.name == "second" && t.slot == 7));
    binding.textures.at(t.slot) = t.name == "first" ? *red : *green;
  }
  RenderPass pass{*rt};
  auto&      draw = pass.draws.emplace_back();
  draw.vertices   = {
    {0, 0, 0, 0, 0, 0xffffffff},
    {8, 0, 0, 1, 0, 0xffffffff},
    {0, 8, 0, 0, 1, 0xffffffff},
    {0, 8, 0, 0, 1, 0xffffffff},
    {8, 0, 0, 1, 0, 0xffffffff},
    {8, 8, 0, 1, 1, 0xffffffff}
  };
  draw.shader      = binding;
  draw.shader.pass = 5;
  require(!r.submit({{pass}}));
  draw.shader.pass = 0;
  draw.shader.cbuffer_bytes.pop_back();
  require(!r.submit({{pass}}));
  draw.shader = binding;
  auto verify = [&](std::array<std::uint8_t, 4> expected) {
    std::vector<std::uint8_t> pixels;
    unsigned                  w{}, h{};
    require(r.submit({{pass}}) && r.readback_rgba(*rt, w, h, pixels) && w == 8 && h == 8 && pixels.size() == 256);

    diff.record(pixels);
    for (std::size_t i = 0; i < pixels.size(); ++i) require(pixels[i] == expected[i % 4]);
  };
  diff.label   = "inverted alpha texture";
  draw.shader  = {};
  draw.texture = *red;
  draw.profile = blend_profile::ph3sx_separate;
  draw.blend   = blend_mode::alpha_inv;
  verify({32, 128, 128, 128});
  draw.blend   = blend_mode::opaque;
  draw.texture = {};
  draw.profile = blend_profile::native;
  draw.shader  = binding;
  auto view    = r.render_target_texture(*rt);
  require(view.has_value());
  draw.shader.textures[7] = *view;
  require(!r.submit({{pass}}));
  draw.shader = binding;
  diff.label  = "FX resources";
  verify({48, 80, 0, 128});
  draw.blend = blend_mode::premultiplied_alpha;
  verify({24, 40, 0, 128});
  draw.blend      = blend_mode::opaque;
  draw.profile    = engine::graphics::blend_profile::ph3_legacy;
  auto& sprites   = pass.sprites.emplace_back();
  sprites.profile = engine::graphics::blend_profile::ph3_legacy;
  sprites.instances.push_back({.w = 8, .h = 8});
  sprites.blend = blend_mode::opaque;
  set("gain", 0, 0.25F);
  binding.technique = 1;
  binding.pass      = 1;
  sprites.shader    = binding;
  verify({24, 40, 0, 64});
  sprites.shader.pass = 0;
  verify({24, 160, 0, 160});
  auto hdr = r.create_render_target({8, 8, false, 1, pixel_format::rgba16_float});
  require(hdr.has_value());
  auto glowing                  = pass;
  glowing.target                = *hdr;
  glowing.draws.front().blend   = blend_mode::add_rgb;
  glowing.sprites.front().blend = blend_mode::add_argb;
  require(r.submit({{glowing}}).has_value());
  pass.sprites.clear();
  draw.profile          = engine::graphics::blend_profile::native;
  draw.shader.pass      = 2;
  draw.shader.technique = 1;
  draw.shader.cbuffer_bytes.clear();
  verify({192, 0, 0, 128});
  diff.label       = "custom VS COLOR0";
  draw.shader.pass = 3;
  for (auto& vertex: draw.vertices) vertex.color = 0xffc43117u;
  verify({196, 49, 23, 255});
  for (auto& vertex: draw.vertices) vertex.color = 0xffffffffu;
  draw.shader.pass  = 2;
  auto const warmed = r.telemetry().pipelines_created;
  require(warmed > cold);
  verify({192, 0, 0, 128});
  require(r.telemetry().pipelines_created == warmed);
  require(r.destroy_shader(*handle) && !r.destroy_shader(*handle) && !r.submit({{pass}}));
  auto invert = compile_fx(R"fx(
    texture source;
    sampler2D image:register(s1)=sampler_state{Texture=<source>;};
    float4 sample_image(float2 uv:TEXCOORD0):COLOR0 {return tex2D(image,uv);}
    float4 emission(float2 uv:TEXCOORD0):COLOR0 {
      if(uv.x<0.25)return float4(-0.5,0.2,-1.0,1.0);
      return float4(1,1,1,uv.x<0.5?0.15:1.0);
    }
    technique main {
      pass p {PixelShader=compile ps_3_0 sample_image();}
      pass light {PixelShader=compile ps_3_0 emission();}
    }
  )fx");
  require(invert.has_value());
  auto inverse = r.create_shader(*invert);
  require(inverse.has_value());
  auto ring                  = pass;
  ring.target                = *hdr;
  ring.clear.color           = {2, .25f, 0, .25f};
  auto& fx_draw              = ring.draws.front();
  fx_draw.blend              = blend_mode::inv_destrgb;
  fx_draw.profile            = engine::graphics::blend_profile::ph3_legacy;
  fx_draw.shader             = {*inverse};
  fx_draw.shader.textures[1] = *red;
  std::vector<float> fp16;
  unsigned           w{}, h{};
  require(r.submit({{ring}}) && r.readback_rgba16f(*hdr, w, h, fp16) && fp16.size() == 256);
  auto const ready = r.telemetry().pipelines_created;
  require(r.submit({{ring}}) && r.readback_rgba16f(*hdr, w, h, fp16));
  require(r.telemetry().pipelines_created == ready);
  for (std::size_t i = 0; i < fp16.size(); i += 4) {
    require(std::abs(fp16[i] - 2.f * (1.f - 192.f / 255.f)) < .001f);
    require(fp16[i + 1] == .25f && fp16[i + 2] == 0 && std::abs(fp16[i + 3] - (.25f + 64.f / 255.f)) < .001f);
  }
  ring.clear.color    = {};
  ring.emissive_gain  = 2.f;
  fx_draw.shader.pass = 1;
  fx_draw.blend       = blend_mode::add_argb;
  require(r.submit({{ring}}) && r.readback_rgba16f(*hdr, w, h, fp16) && fp16.size() == 256);
  for (std::size_t i = 0; i < fp16.size(); i += 4) {
    auto const x = (i / 4) % w;
    for (unsigned c = 0; c < 3; ++c) {
      float const expected = x < 2 ? (c == 1 ? .2f : 0.f) : x < 4 ? .15f : 2.f;
      require(fp16[i + c] >= 0 && std::abs(fp16[i + c] - expected) < .001f);
    }
  }
  std::println("FX FP16 RGB={}/{}/{} low-alpha={} core={}", fp16[0], fp16[1], fp16[2], fp16[8], fp16[16]);
  require(r.destroy_shader(*inverse) && r.destroy_render_target(*hdr));
  auto const& left  = program->samplers[0];
  auto const& right = program->samplers[7];
  require(!left.min_linear && !left.mag_linear && left.v == fx::address_mode::wrap);
  require(
    right.u == fx::address_mode::wrap && right.v == fx::address_mode::clamp && !right.min_linear && !right.mag_linear
  );
  auto logical = compile_fx(R"fx(
struct Output {float4 color:COLOR0;};
Output check_pixel(float2 pos:VPOS,float4 color:COLOR0){
 float4 pix;
 pix+=float4(color.r,pos.y/3,0,pos.x/3);
 Output o;o.color=pix;return o;
}
technique main {pass p {PixelShader=compile ps_3_0 check_pixel();}}
)fx");
  require(logical.has_value());
  auto test = r.create_shader(*logical);
  require(test.has_value());
  auto scaled          = pass;
  scaled.logical_width = scaled.logical_height = 4;
  scaled.clear.color                           = {0, 0, 1, 1};
  auto& quad                                   = scaled.draws.front();
  quad.shader                                  = {*test};
  quad.alpha_threshold                         = 0.5F;
  for (auto& v: quad.vertices) {
    v.x    /= 2;
    v.y    /= 2;
    v.z     = v.x == 0 ? -50.F : 50.F;
    v.color = 0xffff0000;
  }
  std::vector<std::uint8_t> pixels;
  unsigned                  width{}, height{};
  require(r.submit({{scaled}}) && r.readback_rgba(*rt, width, height, pixels) && width == 8 && height == 8);
  diff.label = "VPOS + depth clamp + alpha test";
  diff.record(pixels);
  for (unsigned y = 0; y < 8; ++y)
    for (unsigned x = 0; x < 8; ++x) {
      auto const i = (y * 8 + x) * 4;
      if (x < 4) require(pixels[i] == 0 && pixels[i + 2] == 255);
      else
        require(pixels[i] == 255 && pixels[i + 1] == y / 2 * 85 && pixels[i + 2] == 0 && pixels[i + 3] == x / 2 * 85);
    }
  require(r.destroy_shader(*test).has_value());
  diff.label = "typed FX";
  auto typed = compile_fx(R"fx(
int toggle;
bool live;
uint level;
int2 pair[2];
float4 shade(float2 uv:TEXCOORD0):COLOR0{
  return float4(toggle==1,live,level==3,pair[1].y==-2);
}
technique main {pass p0 {PixelShader=compile ps_3_0 shade();}}
)fx");
  if (!typed) std::print(std::cerr, "{}", typed.error());
  require(typed.has_value());
  auto typed_handle = r.create_shader(*typed);
  require(typed_handle.has_value());
  auto const& typed_layout  = typed->techniques.front().passes.front();
  draw.shader               = {*typed_handle};
  draw.shader.cbuffer_bytes = typed_layout.defaults;
  auto set_float            = [&](std::string_view name, fx::scalar_type type, float value, unsigned relative = 0) {
    auto const it = ranges::find(typed_layout.constants, name, &fx::Constant::name);
    require(it != typed_layout.constants.end() && it->type == type);
    it->set_float(relative, draw.shader.cbuffer_bytes, value);
  };
  set_float("toggle", fx::scalar_type::int_type, 1.f);
  set_float("live", fx::scalar_type::bool_type, 1.f);
  set_float("level", fx::scalar_type::uint_type, 3.75f);
  set_float("pair", fx::scalar_type::int_type, -2.5f, 20);
  verify({255, 255, 255, 255});
  set_float("toggle", fx::scalar_type::int_type, 0.f);
  set_float("live", fx::scalar_type::bool_type, 0.f);
  verify({0, 0, 255, 255});
  require(r.destroy_shader(*typed_handle).has_value());
  std::print("typed FX int/bool/uint/int2[] pixels=2x64 exact, RTV feedback rejected\n");
  {
    auto const clamp_fx = compile_fx(clamp_effect);
    if (!clamp_fx) std::print(std::cerr, "{}", clamp_fx.error());
    require(clamp_fx.has_value());
    auto const                         clamp_handle = r.create_shader(*clamp_fx);
    auto const                         clamp_rt     = r.create_render_target(4, 4);
    std::array<std::uint8_t, 16> const texel_bytes{0, 0, 0, 255, 255, 255, 255, 0, 255, 255, 255, 0, 255, 255, 255, 0};
    auto const clamp_tex = r.create_texture(2, 2, pixel_format::rgba8_unorm, std::as_bytes(std::span{texel_bytes}));
    require(clamp_handle && clamp_rt && clamp_tex);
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
    require(r.submit({{clamp_pass}}) && r.readback_rgba(*clamp_rt, ow, oh, out_pixels) && ow == 4 && oh == 4);
    for (std::size_t i = 0; i < out_pixels.size(); i += 4)
      require(out_pixels[i] == 0 && out_pixels[i + 1] == 0 && out_pixels[i + 2] == 0 && out_pixels[i + 3] == 255);
    require(r.destroy_texture(*clamp_tex) && r.destroy_render_target(*clamp_rt) && r.destroy_shader(*clamp_handle));
  }
  {
    fx::Diagnostics diagnostic;
    auto const      multi = checked_compile(
      R"fx(
 texture first,second;
 sampler2D a=sampler_state{Texture=<first>;};
 sampler2D b=sampler_state{Texture=<second>;};
 float4 shade(float2 uv:TEXCOORD0):COLOR0{return tex2D(a,uv)+tex2D(b,uv)+uv.xyxy;}
 technique main {pass p {PixelShader=compile ps_3_0 shade();}}
 )fx",
      &diagnostic
    );
    require(
      multi.has_value()
      && !diagnostic.translated.contains("dnc_sample(")
      && !diagnostic.translated.contains("dnc_clamp_uv(dnc_uv)")
    );
    Draw2d scrolling;
    scrolling.primitive = topology::triangle_strip;
    scrolling.vertices  = {
      {0, 0, 0, -.5f, 0, 0xffffffffu},
      {1, 0, 0,  .5f, 0, 0xffffffffu},
      {0, 1, 0, -.5f, 1, 0xffffffffu},
      {1, 1, 0,  .5f, 1, 0xffffffffu}
    };
    require(sampling_bounds(scrolling, true) == std::array<float, 4>{});
  }
  {
    fx::Diagnostics diagnostic;
    auto const      masked = checked_compile(
      R"fx(
 sampler sampler0_:register(s0);
 texture mask_tex;
 sampler samplerMask_=sampler_state{Texture=<mask_tex>;};
 float4 shade(float2 uv:TEXCOORD0,float2 pos:VPOS):COLOR0{
   float4 c=tex2D(sampler0_,uv);
   float4 m=tex2D(samplerMask_,pos/float2(64,64));
   c.a=m.a;
   return c;
 }
 technique main {pass p {PixelShader=compile ps_3_0 shade();}}
 )fx",
      &diagnostic
    );
    require(masked.has_value());
    require(masked->samplers[0].min_linear && masked->samplers[0].mag_linear);
    require(!masked->samplers[1].min_linear && !masked->samplers[1].mag_linear);
    require(
      diagnostic.translated.contains("dnc_sample(")
      && diagnostic.translated.contains("dnc_texture1.Sample(dnc_sampler1")
    );
  }
  diff.label   = "skin";
  auto skinned = r.create_shader(skin);
  require(skinned.has_value());
  auto const& vs     = skin.techniques.at(0).passes.at(0);
  draw               = {};
  draw.shader.shader = *skinned;
  auto& data         = draw.shader.cbuffer_bytes;
  data               = vs.defaults;
  for (auto const& c: vs.constants) {
    auto store = [&](unsigned i, float value) {
      require(i * 4 < c.size);
      write_field(data, c.offset + i * 4, value);
    };
    if (c.name == "mWorldMatrixArray" || c.name == "mViewProj") {
      for (unsigned i = 0; i < c.columns; ++i) store(5 * i, 1);
    } else if (c.name == "materialAmbient") {
      store(0, 1);
      store(3, 1);
    } else if (c.name == "materialDiffuse") store(3, 1);
    else if (c.name == "fogFar") store(0, 100);
  }
  for (auto p: std::array<engine::math::Vec3, 3>{
         {{-1, -1, 0}, {-1, 3, 0}, {3, -1, 0}}
  })
    draw.skin.push_back({
      p, {1, 0, 0, 0},
       {},
       {0, 0, 1},
       {}
    });
  verify({255, 0, 0, 255});
  std::array<std::uint8_t, 8> stripes{255, 255, 255, 255, 0, 0, 0, 255};
  auto stripe = r.create_texture(2, 1, pixel_format::rgba8_unorm, std::as_bytes(std::span(stripes)));
  require(stripe.has_value());
  draw.texture = *stripe;
  for (auto& v: draw.skin) v.uv = {1.25f, 0.5f};
  draw.sampler = sampler_mode::point_clamp;
  verify({0, 0, 0, 255});
  draw.sampler = sampler_mode::point_wrap;
  verify({255, 0, 0, 255});
  require(r.destroy_texture(*stripe).has_value());
  require(r.destroy_shader(*skinned).has_value());
  std::print("skin pixels=64 exact, FX defaults verified\n");
  require(r.destroy_texture(*red) && r.destroy_texture(*green) && r.destroy_render_target(*rt) && r.wait_for_frame());
  while (r.drain_retired_step()) {}
  auto const stats = r.telemetry();
  std::println(
    "FX pixels=4x64 exact b1=32 t0+t7 debug_layer={} debug_error_count={} retired={} pending={}",
    static_cast<int>(stats.debug_layer_active),
    stats.debug_error_count,
    stats.retired_resources,
    stats.pending_retirements
  );
  require(stats.pending_retirements == 0 && stats.retired_resources == 15 && stats.debug_error_count == 0);
  auto next = r.create_shader(*program);
  require(
    next && next->index == handle->index && *next != *handle && !r.destroy_shader(*handle) && r.destroy_shader(*next)
  );
  while (r.drain_retired_step()) {}
}

auto translation() -> void {
  using enum fx::DescriptorKind;
  // SM5 packs each scene register into 16 bytes. The general shader ends at
  // c13 (balance). Only the standalone clamped sampler reads c14 (inverse size).
  constexpr unsigned scene_bytes   = 14 * 16;
  constexpr unsigned clamped_bytes = 15 * 16;
  auto const         binding =
    [](fx::SpirvModule const& module, fx::DescriptorKind kind, unsigned slot, unsigned index, unsigned bytes = 0) {
    auto const found =
      ranges::find_if(module.bindings, [&](auto const& b) { return b.kind == kind && b.slot == slot; });
    if (found == module.bindings.end() || found->set || found->binding != index || found->bytes != bytes) {
      std::println(
        std::cerr, "Expected kind={} slot={} set=0 binding={} bytes={}", std::to_underlying(kind), slot, index, bytes
      );
      for (auto const& b: module.bindings)
        std::println(
          std::cerr,
          "Actual kind={} slot={} set={} binding={} bytes={}",
          std::to_underlying(b.kind),
          b.slot,
          b.set,
          b.binding,
          b.bytes
        );
      require(false);
    }
  };
  for (auto const name: fixtures::entries) {
    auto const module = fixtures::translate(fixtures::compile(name));
    require(fx::validate_spirv(module.words).has_value());
    auto const entry  = std::string_view(name);
    auto const vertex = entry.starts_with("vs");
    require((module.stage == fx::ShaderStage::vertex) == vertex);
    bool point_size{};
    for (std::size_t i = 5; i < module.words.size(); i += module.words[i] >> 16)
      if ((module.words[i] & 65535u) == 71 && module.words[i + 2] == 11 && module.words[i + 3] == 1) point_size = true;
    require(point_size == vertex);
    if (vertex)
      require(ranges::any_of(module.interfaces, [](auto const& field) { return !field.input && field.builtin == 0; }));
    if (entry == "vs_present" || entry == "vs_sprite")
      require(ranges::any_of(module.interfaces, [](auto const& field) { return field.input && field.builtin == 42; }));
    if (entry == "ps_main") {
      binding(module, uniform_buffer, 0, 0, scene_bytes);
      require(ranges::any_of(module.interfaces, [](auto const& field) {
        return field.input && field.location == 3 && field.mask == 15;
      }));
      binding(module, sampled_image, 0, 2);
      binding(module, sampled_image, 1, 3);
      for (unsigned n = 8; n <= 13; ++n) binding(module, sampler, n, n + 10);
      require(ranges::any_of(module.interfaces, [](auto const& field) {
        return field.input && field.reg == 1 && field.mask == 4 && field.location == 2;
      }));
    }
  }
  static_assert(fx::detail::effect_wrapper_revision == 7);
  fx::Diagnostics compiled;
  auto const      custom = checked_compile(fixtures::effect, &compiled);
  if (!custom) std::print(std::cerr, "{}", custom.error());
  require(custom.has_value());
  auto const& pass = custom->techniques.front().passes.front();
  require(pass.pixel == fixtures::compile("dnc_pixel", compiled.translated, "ps_5_0", true));
  {
    auto const dir =
      fs::current_path() / ("shader-check-" + std::to_string(chrono::steady_clock::now().time_since_epoch().count()));
    require(fs::create_directory(dir));
    fx::Cache  cache{engine::io::utf8_path(dir.native())};
    auto const reference = fixtures::translate(pass.pixel);
    auto       compare   = [&](bool expected) {
      bool       hit     = false;
      auto const program = cache.compile(fixtures::effect, &hit);
      require(hit == expected && program && *program == *custom);
      auto const module = cache.translate_dxbc(pass.pixel, &hit);
      require(hit == expected && module && *module == reference);
    };
    compare(false);
    compare(true);
    for (auto offset: {0, 8, 24, 32, 48, -1}) {
      int n = 0;
      for (auto const& file: fs::directory_iterator(dir)) {
        require(file.path().extension() == ".bin");
        ++n;
        if (offset < 0) fs::resize_file(file.path(), 7);
        else {
          auto data = test_files::read(file.path());
          require(std::cmp_less(offset, data.size()));
          data[static_cast<std::size_t>(offset)] ^= 1;
          test_files::write(file.path(), data);
        }
      }
      require(n == 2);
      compare(false);
      compare(true);
    }
    bool hit = true;
    require(cache.compile(std::string(fixtures::effect) + "\n", &hit).has_value() && !hit);
    auto const nested = dir / "nested/a/b";
    cache.directory   = engine::io::utf8_path(nested.native());
    compare(false);
    compare(true);
    require(fs::is_directory(nested));
    {
      // Cleanup runs once per existing directory, even across independent caches.
      auto const sweep = dir / "sweep";
      require(fs::create_directory(sweep));
      auto const stale  = sweep / "dxbc-0000000000000000.bin";
      auto       header = test_files::read(fs::directory_iterator(nested)->path());
      require(header.size() > 8);
      header[8] ^= 1;
      test_files::write(stale, header);
      fx::Cache const first{engine::io::utf8_path(sweep.native())};
      require(first.compile(fixtures::effect).has_value() && !fs::exists(stale));
      test_files::write(stale, header);
      fx::Cache const second{first.directory};
      require(second.translate_dxbc(pass.pixel).has_value() && fs::exists(stale));
    }
    auto bad_prog          = *custom;
    bad_prog.samplers[0].u = static_cast<fx::address_mode>(9);
    require(!fx::detail::decode_program(fx::detail::encode_program(bad_prog)));
    bad_prog                                           = *custom;
    bad_prog.techniques[0].passes[0].constants[0].type = static_cast<fx::scalar_type>(9);
    require(!fx::detail::decode_program(fx::detail::encode_program(bad_prog)));
    bad_prog                                          = *custom;
    bad_prog.techniques[0].passes[0].textures[0].slot = 8;
    require(!fx::detail::decode_program(fx::detail::encode_program(bad_prog)));
    bad_prog                                      = *custom;
    bad_prog.techniques[0].passes[0].cbuffer_size = 12;
    bad_prog.techniques[0].passes[0].defaults.resize(12);
    require(!fx::detail::decode_program(fx::detail::encode_program(bad_prog)));
    bad_prog                                      = *custom;
    bad_prog.techniques[0].passes[0].cbuffer_size = 65552;
    bad_prog.techniques[0].passes[0].defaults.resize(65552);
    require(!fx::detail::decode_program(fx::detail::encode_program(bad_prog)));
    bad_prog = *custom;
    bad_prog.techniques[0].passes[0].defaults.pop_back();
    require(!fx::detail::decode_program(fx::detail::encode_program(bad_prog)));
    auto bad_spv  = reference;
    bad_spv.stage = static_cast<fx::ShaderStage>(9);
    require(!fx::detail::decode_spirv(fx::detail::encode_spirv(bad_spv)));
    bad_spv                  = reference;
    bad_spv.bindings[0].kind = static_cast<fx::DescriptorKind>(9);
    require(!fx::detail::decode_spirv(fx::detail::encode_spirv(bad_spv)));
    bad_spv = reference;
    bad_spv.bindings.push_back({fx::DescriptorKind::sampled_image, 8, 0, 2, 0});
    require(!fx::detail::decode_spirv(fx::detail::encode_spirv(bad_spv)));
    bad_spv          = reference;
    bad_spv.words[0] = 0;
    require(!fx::detail::decode_spirv(fx::detail::encode_spirv(bad_spv)));
    auto const blocker = dir / "blocker";
    test_files::write(blocker, std::string_view{"regular file"});
    cache.directory = engine::io::utf8_path((blocker / "no-directory").native());
    compare(false);
    fs::remove_all(dir);
  }
  {
    fx::Diagnostics diag;
    auto const      ext = checked_compile(
      R"fx(
      float4 tint : COLOR0 = float4(0.25, 0.5, 0.75, 1.0);
      float gain : register(c2) = 2.0;
      texture tex0;
      uniform sampler2D smp = sampler_state { Texture = <tex0>; };
      float tex2D_helper(float x) { return x; }
      static inline float4 sample_grad(float2 uv);
      static inline float4 sample_grad(float2 uv) {
        return tex2D(smp, uv, float2(0, 0), float2(0, 0)) * tint * tex2D_helper(gain);
      }
      float4 ps_fx_ext(float2 uv : TEXCOORD0) : COLOR0 { return sample_grad(uv); }
      technique main { pass p0 { PixelShader = compile PS_3_0 ps_fx_ext(); } }
      )fx",
      &diag
    );
    if (!ext) std::print(std::cerr, "{}", ext.error());
    require(ext.has_value());
    auto const& ext_pass = ext->techniques.front().passes.front();
    require(ext_pass.textures.size() == 1 && ext_pass.textures[0].name == "tex0" && ext_pass.textures[0].slot == 0);
    auto const body_pos = diag.translated.find("float4 sample_grad");
    require(body_pos != std::string::npos);
    auto const body = std::string_view(diag.translated).substr(body_pos);
    require(body.contains(".SampleGrad") && !body.contains(".Sample("));
    require(diag.translated.contains("tex2D_helper"));
    auto const check_default = [&](std::string_view name, std::span<float const> expected) {
      auto const it = ranges::find(ext_pass.constants, name, &fx::Constant::name);
      require(it != ext_pass.constants.end() && it->size == expected.size_bytes());
      for (std::size_t k = 0; k < expected.size(); ++k) {
        auto const val = read_field<float>(ext_pass.defaults, it->offset + k * sizeof(float));
        require(val == expected[k]);
      }
    };
    check_default("tint", std::array{0.25f, 0.5f, 0.75f, 1.0f});
    check_default("gain", std::array{2.0f});
    require(!fixtures::translate(ext_pass.pixel).words.empty());
  }
  auto const shader = fixtures::translate(pass.pixel);
  binding(shader, uniform_buffer, 0, 0, scene_bytes);
  auto const clamped = checked_compile(clamp_effect);
  require(clamped.has_value());
  auto const single = fixtures::translate(clamped->techniques.front().passes.front().pixel);
  binding(single, uniform_buffer, 0, 0, clamped_bytes);
  binding(single, sampled_image, 0, 2);
  binding(single, sampler, 0, 10);
  binding(shader, sampled_image, 8, 24);
  binding(shader, sampler, 8, 18);
  binding(shader, uniform_buffer, 1, 1, 80);
  binding(shader, sampled_image, 0, 2);
  binding(shader, sampled_image, 7, 9);
  binding(shader, sampler, 0, 10);
  binding(shader, sampler, 7, 17);
  require(
    pass.cbuffer_size == 80
    && pass.constants.size() == 4
    && pass.constants[0].offset == 0
    && pass.constants[1].offset == 4
    && pass.constants[2].offset == 8
    && pass.constants[3].offset == 16
    && pass.constants[3].row_major
  );
  require(ranges::any_of(shader.interfaces, [](auto const& field) { return field.input && field.builtin == 15; }));
  require(ranges::any_of(shader.interfaces, [](auto const& field) { return !field.input && !field.location; }));
  for (auto const op: {13u, 31u, 48u, 65u, 69u}) require(ranges::contains(shader.opcodes, op));
  auto const maths = fixtures::translate(fixtures::compile("ps_math", R"(
 Texture2D tex:register(t3);SamplerState s:register(s12);
 float4 ps_math(float2 uv:TEXCOORD0):SV_Target{
   float2 a=exp2(uv)+log2(abs(uv))+ceil(uv);
   return tex.SampleBias(s,uv,a.y)+tex.SampleLevel(s,uv,a.x)+float4(a,uv);
 })"));
  for (auto const op: {25u, 47u, 66u, 72u, 74u}) require(ranges::contains(maths.opcodes, op));
  auto const legacy = fixtures::translate(
    fixtures::compile(
      "ps_legacy",
      R"(
    Texture2D atlas; SamplerState filter_state;
    float4 ps_legacy(float2 uv:TEXCOORD):SV_Target{return atlas.Sample(filter_state,uv);}
  )",
      "ps_4_0"
    )
  );
  require(ranges::contains(legacy.opcodes, 69u));
  auto broken = pass.pixel;
  broken.pop_back();
  require(!fx::translate_dxbc(broken));
  broken                = pass.pixel;
  auto const word       = [&](std::size_t pos) { return read_field<std::uint32_t>(broken, pos * 4); };
  // Keep the negated source token, substituting IMAD/IEQ/AND for float ops.
  // HLSL optimizers can otherwise fold integer negation into another instruction.
  auto const rewrite_op = [&](fx::bytecode& blob, std::uint32_t from_op, std::uint32_t to_op) {
    auto const rword = [&](std::size_t pos) { return read_field<std::uint32_t>(blob, pos * 4); };
    bool       hit   = false;
    for (std::size_t n = 0; n < rword(7); ++n) {
      auto const start = rword(8 + n) / 4;
      if (rword(start) != 0x58454853) continue;
      for (auto i = start + 4; i < start + 2 + rword(start + 3); i += (rword(i) >> 24) & 127u) {
        require(((rword(i) >> 24) & 127u) != 0);
        if ((rword(i) & 2047u) != from_op) continue;
        auto const next_op = (rword(i) & ~2047u) | to_op;
        write_field(blob, i * 4, next_op);
        hit = true;
      }
    }
    return hit;
  };
  auto const verify_int_negate = [&](fx::bytecode const& blob) {
    auto const translated = fixtures::translate(blob);
    bool       negated{};
    for (std::size_t i = 5; i < translated.words.size(); i += translated.words[i] >> 16) {
      auto const opcode = translated.words[i] & 65535u;
      require(opcode != 127);    // OpFNegate
      negated |= opcode == 126;  // OpSNegate
    }
    require(negated);
  };
  broken = fixtures::compile("ps_mad", "float4 a,b,c; float4 ps_mad():SV_Target{return mad(-a,b,c);}");
  require(rewrite_op(broken, 50u, 35u));
  verify_int_negate(broken);
  broken = fixtures::compile("ps_eq", "float4 a,b; float4 ps_eq():SV_Target{return (-a == b);}");
  require(rewrite_op(broken, 24u, 32u));
  verify_int_negate(broken);
  broken = fixtures::compile("ps_sub", "float4 a,b; float4 ps_sub():SV_Target{return b - a;}");
  require(rewrite_op(broken, 0u, 1u));
  verify_int_negate(broken);
  broken = pass.pixel;
  for (std::size_t n = 0; n < word(7); ++n) {
    auto const start = word(8 + n) / 4;
    if (word(start) != 0x58454853) continue;
    auto const invalid_length = word(start + 4) & 0x80ffffffu;
    write_field(broken, (start + 4) * 4, invalid_length);
    auto const truncated = fx::translate_dxbc(broken);
    require(!truncated && truncated.error().code == fx::TranslationError::malformed_dxbc);
    broken             = pass.pixel;
    auto const unknown = word(start + 4) | 2047u;
    write_field(broken, (start + 4) * 4, unknown);
  }
  auto const bad = fx::translate_dxbc(broken);
  require(
    !bad
    && bad.error().code == fx::TranslationError::unsupported
    && bad.error().opcode == 2047
    && !bad.error().message.empty()
  );
  auto const& words = shader.words;
  auto const  find  = [&](unsigned op) {
    for (std::size_t k = 5; k < words.size(); k += words[k] >> 16)
      if ((words[k] & 65535) == op) return k;
    std::terminate();
  };
  auto const reject = [&](std::size_t pos, unsigned value) {
    auto altered = words;
    altered[pos] = value;
    require(!fx::validate_spirv(altered));
  };
  unsigned strides{}, offsets{}, sets{}, slots{};
  for (std::size_t k = 5; k < words.size(); k += words[k] >> 16) {
    auto const op = words[k] & 65535;
    if (op == 71 && words[k + 2] == 6) {
      require(words[k + 3] == 16);
      ++strides;
    }
    if (op == 72 && words[k + 3] == 35) {
      require(words[k + 2] == 0 && words[k + 4] == 0);
      ++offsets;
    }
    if (op == 71 && words[k + 2] == 34) {
      require(words[k + 3] == 0);
      ++sets;
    }
    if (op == 71 && words[k + 2] == 33) {
      require(words[k + 3] < 25);
      slots |= 1u << words[k + 3];
    }
  }
  require(
    strides == 2
    && offsets == 2
    && sets == 8
    && slots == (7u | (1u << 9) | (1u << 10) | (1u << 17) | (1u << 18) | (1u << 24))
  );
  reject(0, 0);
  reject(1, 0x10500);
  reject(3, 2);
  reject(5, 17);
  reject(5, 0xffff0011);
  reject(find(15) + 5, words[find(15) + 2]);
  reject(find(22) + 1, words[find(20) + 1]);
  reject(find(61) + 3, words[find(61) + 2]);
  reject(find(249) + 1, 0);
  reject(find(253), 0x10038);
  reject(find(71), (words[find(71)] & 0xffff0000) | 17);
  require(!fx::validate_spirv(std::span(words).first(words.size() - 1)));
  std::print("SPIR-V builtins=7 typed FX, VPOS, discard, loop, sampler slots and invalid modules verified\n");
}

auto effect_compatibility() -> void {
  auto verify = [](std::string_view source) {
    fx::Diagnostics diag;
    auto            program = checked_compile(source, &diag);
    if (!program) std::println(std::cerr, "{}", program.error());
    require(program.has_value());
    for (auto const& pass: program->techniques.front().passes)
      for (auto const* bytes: {&pass.vertex, &pass.pixel})
        if (!bytes->empty()) {
          auto module = fx::translate_dxbc(*bytes);
          if (!module)
            std::println(
              std::cerr, "{} opcode {} at {}", module.error().message, module.error().opcode, module.error().word_offset
            );
          require(module.has_value());
        }
    require(diag.translated.contains("dnc_control.w&1"));
    return std::move(*program);
  };
  auto        program = verify(R"fx(
    #define FACTOR 0.5
    /* #include "missing" */
    #if 0
    #include "unused.fx"
    #endif
    #ifdef FACTOR
    texture a, b;
    sampler2D left = sampler_state {Texture = a; AddressU = Border; AddressV = 5; MinFilter = Anisotropic;};
    float amount <string UIName="factor";> = FACTOR;
    float4 helper(sampler2D tex, float2 uv){return tex2D(tex,uv);}
    void main_ps(float2 uv:TEXCOORD, out float4 result:COLOR0){result=helper(left,uv)*amount;}
    technique {pass {ZEnable=true; VertexShader=NULL; PixelShader=compile ps_1_4 main_ps();}}
    #endif
  )fx");
  auto const& sampler = program.samplers.front();
  require(sampler.anisotropic && sampler.u == fx::address_mode::border && sampler.v == fx::address_mode::mirror_once);
  for (auto type: {"float2", "float3", "float4"}) {
    auto source =
      std::string{"float4 vs(float4 p:POSITION):POSITION{return p;} float4 ps("} + type + R"fx( p:VPOS):COLOR{
      return float4(p.xy,0,1);
    }
    technique V { pass {VertexShader=compile vs_1_1 vs(); PixelShader=compile ps_2_a ps();}
                  pass {PixelShader=compile ps_3_0 ps();} }
    )fx";
    verify(source);
  }
  verify(R"fx(
    struct Result {float4 color:COLOR0;float z:DEPTH;};
    Result face(float side:VFACE,float2 uv:TEXCOORD0) {
      Result o; o.z=uv.x; o.color=side>0?uv.x:uv.y;return o;
    }
    technique V {pass {PixelShader=compile ps_3_0 face();}}
  )fx");
  auto code   = fixtures::compile("features", R"(
    Texture2D img; SamplerState smp;
    float4 features(float2 uv:TEXCOORD0):SV_Target {
      static const float table[6]={0.1,0.35,0.2,0.99,0.45,0.83};
      int n=uv.x*6;
      float4 c=img.Sample(smp,uv,int2(1,-2))*table[n];
      [forcecase] switch(n) {
        case 1: c+=0.2;break;
        case 3: c*=0.5;break;
        default: c-=0.1;break;
      }
      return c+ddx_fine(uv.x)+ddy_fine(uv.y);
    })");
  auto module = fx::translate_dxbc(code);
  if (!module)
    std::println(
      std::cerr, "{} opcode {} at {}", module.error().message, module.error().opcode, module.error().word_offset
    );
  require(module.has_value());
  for (auto op: {53u, 76u, 123u, 125u}) require(ranges::contains(module->opcodes, op));
  auto corrupt = [&](fx::SpirvModule m) { require(!fx::detail::decode_spirv(fx::detail::encode_spirv(std::move(m)))); };
  auto bad     = *module;
  bad.stage    = fx::ShaderStage::vertex;
  corrupt(bad);
  bad                      = *module;
  bad.bindings.front().set = 1;
  corrupt(bad);
  bad                         = *module;
  bad.interfaces.front().mask = 0;
  corrupt(bad);
}

auto corpus(fs::path const& root) -> int {
  namespace gfx = engine::graphics;
  gfx::Renderer<gfx::D3d11Backend>  dx11;
  gfx::Renderer<gfx::D3d12Backend>  dx12;
  gfx::Renderer<gfx::VulkanBackend> vk;
  gfx::DeviceConfig                 config{.prefer_warp = true, .prewarm = false};
  require(dx11.initialize(config).has_value() && dx12.initialize(config).has_value());
  config.prefer_warp = false;
  require(vk.initialize(config).has_value());
  int        total{}, passed{};
  // Pixel-only effects use canvas coordinates. For paired shaders supply clip
  // coordinates and identity matrices, preserving the same texture pattern.
  auto const read_effect = [&](fx::Program const& effect, float scalar) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> out;
    auto                      handle = dx11.create_shader(effect);
    auto                      target = dx11.create_render_target(8, 8);
    require(handle && target);
    std::array<gfx::TextureHandle, 8> textures{};
    for (unsigned i = 0; i < textures.size(); ++i) {
      std::array<unsigned, 4> colors{0xc03a8abd, 0xa0ff0080, 0xff9123ca, 0xe0aaaaff};
      for (auto& color: colors) color ^= i * 0x00112317u;
      auto tex = dx11.create_texture(2, 2, gfx::pixel_format::rgba8_unorm, std::as_bytes(std::span{colors}));
      require(tex.has_value());
      textures[i] = *tex;
    }
    unsigned ti{};
    for (auto const& technique: effect.techniques) {
      unsigned pi{};
      for (auto const& pass: technique.passes) {
        auto const index = pi++;
        if (pass.skin) continue;
        gfx::RenderFrame frame;
        auto&            layer = frame.passes.emplace_back();
        layer.target           = *target;
        layer.clear            = {engine::math::Color::from_rgba8({17, 23, 29, 37}), true};
        auto& draw             = layer.draws.emplace_back();
        draw.shader            = {
          .shader = *handle, .technique = ti, .pass = index, .cbuffer_bytes = pass.defaults, .textures = textures
        };
        draw.shader.vertex = !pass.vertex.empty();
        for (auto const& param: pass.constants)
          for (unsigned offset{}; offset + 4 <= param.size; offset += 4) {
            auto const diagonal = offset / 16 % 4 == offset / 4 % 4;
            auto const matrix   = param.rows > 1 && param.columns > 1;
            param.set_float(offset, draw.shader.cbuffer_bytes, matrix ? (diagonal ? 1.f : 0.f) : scalar);
          }
        draw.blend     = gfx::blend_mode::opaque;
        draw.primitive = gfx::topology::triangle_strip;
        draw.vertices  = {
          {0, 0, 0, 0, 0, 0xffffffff},
          {8, 0, 0, 1, 0, 0xffffffff},
          {0, 8, 0, 0, 1, 0xffffffff},
          {8, 8, 0, 1, 1, 0xffffffff}
        };
        if (draw.shader.vertex)
          for (auto& v: draw.vertices) {
            v.x = v.x / 4.f - 1.f;
            v.y = 1.f - v.y / 4.f;
          }
        std::vector<std::uint8_t> image;
        unsigned                  w{}, h{};
        require(dx11.submit(frame) && dx11.readback_rgba(*target, w, h, image) && w == 8 && h == 8);
        out.append_range(image);
      }
      ++ti;
    }
    for (auto texture: textures) require(dx11.destroy_texture(texture).has_value());
    require(dx11.destroy_render_target(*target) && dx11.destroy_shader(*handle));
    return out;
  };
  auto check_source = [&](std::string const& name, std::string_view source) {
    auto program = checked_compile(source);
    if (!program && program.error() == "No techniques" && !source.empty() && name.ends_with(".hlsl")) {
      std::println("{} HLSL library (no technique)", name);
      return;
    }
    ++total;
    if (!program) {
      std::println("{} {}", name, program.error());
      return;
    }
    for (auto const& technique: program->techniques)
      for (auto const& pass: technique.passes)
        for (auto const* code: {&pass.vertex, &pass.pixel}) {
          if (code->empty()) continue;
          if (auto module = fx::translate_dxbc(*code); !module) {
            std::println(
              "{} SPIR-V opcode={} offset={} {}",
              name,
              module.error().opcode,
              module.error().word_offset,
              module.error().message
            );
            return;
          }
        }
    auto load = [&](auto& renderer) {
      auto shader = renderer.create_shader(*program);
      if (!shader) return false;
      auto target = renderer.create_render_target(8, 8);
      require(target.has_value());
      gfx::RenderFrame frame;
      auto&            render = frame.passes.emplace_back();
      render.target           = *target;
      unsigned technique_index{};
      for (auto const& technique: program->techniques) {
        unsigned pass_index{};
        for (auto const& pass: technique.passes) {
          auto& draw                = render.draws.emplace_back();
          draw.profile              = gfx::blend_profile::ph3sx_separate;
          draw.shader.shader        = *shader;
          draw.shader.technique     = technique_index;
          draw.shader.pass          = pass_index++;
          draw.shader.cbuffer_bytes = pass.defaults;
          if (pass.skin) draw.skin.resize(3);
          else draw.vertices.resize(3);
        }
        ++technique_index;
      }
      bool const submitted = renderer.submit(frame).has_value();
      require(renderer.wait_idle().has_value());
      require(renderer.destroy_render_target(*target).has_value());
      require(renderer.destroy_shader(*shader).has_value());
      return submitted;
    };
    bool const a = load(dx11), b = load(dx12), c = load(vk);
    auto       portable = fx::effect::compile_portable(source);
    if (!portable) {
      std::println("{} portable compilation failed: {}", name, portable.error());
      return;
    }
    int         peak{};
    std::size_t pixels{}, covered{};
    // A threshold of one can discard the full quad. Retain the discard check,
    // then exercise the color path with a second, smaller uniform value.
    for (float scalar: {1.f, 0.0625f}) {
      auto const reference = read_effect(*program, scalar), candidate = read_effect(*portable, scalar);
      require(reference.size() == candidate.size());
      pixels += reference.size() / 4;
      for (auto [x, y]: views::zip(reference, candidate)) peak = ranges::max(peak, std::abs(x - y));
      for (auto pixel: reference | views::chunk(4)) covered += !ranges::equal(pixel, std::array{17, 23, 29, 37});
      if (covered) break;
    }
    std::println("{} pixels={} covered={} max_diff={}", name, pixels, covered, peak);
    if (a && b && c && covered && peak <= 1) ++passed;
    std::println("{} D3D11={} D3D12={} Vulkan={}", name, a, b, c);
  };
  if (fs::is_regular_file(root)) {
    auto entries = engine::vfs::index_archive(engine::io::utf8_path(root.native()));
    if (!entries) {
      std::println(std::cerr, "Expected an effect archive or directory");
      return 1;
    }
    for (auto const& entry: *entries) {
      if (!entry.name.ends_with(".hlsl") && !entry.name.ends_with(".fx")) continue;
      require(entry.size <= 16 * 1024 * 1024);
      std::vector<std::byte> bytes(static_cast<std::size_t>(entry.size));
      require(entry.read(bytes).has_value());
      auto text = engine::text::decode_text(bytes, engine::text::script_codepage());
      require(text.has_value());
      auto utf = engine::text::to_utf8(text->text);
      require(utf.has_value());
      check_source(entry.directory + entry.name, *utf);
    }
  } else {
    for (auto const& item: fs::recursive_directory_iterator(root)) {
      if (
        !item.is_regular_file()
        || (item.path().extension() != ".fx" && item.path().extension() != ".hlsl" && !item.path().string().ends_with("_HLSL.txt"))
      )
        continue;
      check_source(engine::io::utf8_path(item.path().lexically_relative(root).native()), test_files::read(item.path()));
    }
  }
  std::println("Shader corpus {}/{}", passed, total);
  return passed == total && total > 0 ? 0 : 1;
}
}  // namespace

auto main(int argc, char** argv) -> int {
  if (argc == 2 && std::string_view{argv[1]} == "--loading-bench") {
    using Clock   = chrono::steady_clock;
    auto const ms = [](Clock::time_point begin) {
      return chrono::duration<double, std::milli>{Clock::now() - begin}.count();
    };

    namespace gfx = engine::graphics;
    auto const root{fs::temp_directory_path() / std::format("pso-{}", Clock::now().time_since_epoch().count())};
    require(fs::create_directory(root));
    auto const run = [&]<class Backend>() {
      for (int i{}; i < 3; ++i) {
        if (i == 2) {
          bool found{};
          for (auto const& entry: fs::directory_iterator{root}) {
            if (!entry.path().filename().string().starts_with("pso-")) continue;
            found = true;
            fs::resize_file(entry.path(), 3);
          }
          require(found);
        }
        gfx::DeviceConfig config{};
        config.gpu                    = gfx::gpu_preference::high_performance;
        config.defer_effects          = true;
        config.shader_cache.directory = engine::io::utf8_path(root.native()) + "/";
        auto const             start{Clock::now()};
        gfx::Renderer<Backend> renderer;
        require(renderer.initialize(config).has_value());
        auto const               init{ms(start)};
        std::vector<fx::Program> programs;
        for (int n{1}; n <= 4; ++n) {
          auto const path   = root / std::format("probe-{}.fx", n);
          auto const source = std::format(
            "float4 shade(float2 uv:TEXCOORD0):COLOR0{{return float4(uv,0.{}f,1);}} technique t{{pass "
            "p{{PixelShader=compile ps_3_0 shade();}}}}",
            n
          );
          if (!i) test_files::write(path, source);
          auto const code    = test_files::read(path);
          auto       program = config.shader_cache.compile(std::string_view{code.data(), code.size()});
          require(program.has_value());
          programs.push_back(std::move(*program));
        }
        auto     frame = Clock::now();
        double   peak{};
        unsigned slices{};
        for (auto const& program: programs) {
          auto handle = renderer.create_shader(program);
          require(handle.has_value());
          while (!renderer.warm_shader(*handle, frame + chrono::microseconds{1800})) {
            peak  = ranges::max(peak, ms(frame));
            frame = Clock::now();
            require(++slices < 500);
          }
        }
        peak             = ranges::max(peak, ms(frame));
        auto const stats = renderer.telemetry();
        std::println(
          "{} {} {} init={} total={} warm={} hits={} bytes={} slices={}",
          Backend::backend_name,
          stats.adapter_name,
          i,
          init,
          ms(start),
          peak,
          stats.pipeline_hits,
          stats.pipeline_cache_bytes,
          slices + 1
        );
        require((stats.pipeline_cache_bytes != 0) == (i == 1));
        if (i == 1 && std::same_as<Backend, gfx::D3d12Backend>) require(stats.pipeline_hits > 0);
      }
    };
    run.operator()<gfx::D3d12Backend>();
    run.operator()<gfx::VulkanBackend>();
    fs::remove_all(root);
    return 0;
  }
  auto const                              arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.size() == 3 && options[1] == "--corpus") return corpus(options[2]);
  bool const integrated = options.size() == 2 && options[1] == "--gpu=integrated";
  if (!integrated && options.size() != 1) return 1;
  for (auto malformed:
       {"",
        "/*",
        "float4 P():COLOR0{return bad;} technique t{pass{PixelShader=compile ps_2_0 P();}}",
        "float4 P(uniform float n):COLOR0{return n;} technique t{pass{PixelShader=compile ps_2_0 P();}}",
        "sampler s:register(s1);sampler b:register(s1);technique t{pass{PixelShader=compile ps_3_0 P();}}",
        "technique t {pass{",
        "technique t {pass{PixelShader=compile ps_3_0 absent();}}",
        "sampler x:register(s8);technique t{pass{PixelShader=compile ps_2_0 P();}}"})
    if (checked_compile(malformed)) return 1;
  effect_compatibility();
  translation();
  auto skin = checked_compile(engine::runtime::skin_source());
  if (!skin) {
    std::print(std::cerr, "{}", skin.error());
    return 1;
  }
  auto const& vs = skin->techniques.at(0).passes.at(0);
  if (vs.vertex.empty() || vs.constants.empty()) return 1;
  require(fixtures::translate(vs.vertex).stage == fx::ShaderStage::vertex);
  std::println("Shader skin VS bytes={} constants={}", vs.vertex.size(), vs.constants.size());
  PixelComparison diff;
  warp<engine::graphics::D3d12Backend>(*skin, diff, integrated);
  diff.comparing = true;
  warp<engine::graphics::D3d11Backend>(*skin, diff, integrated);
  require(diff.exact());
  diff.index = diff.channels = 0;
  warp<engine::graphics::D3d11Backend>(*skin, diff, integrated, true);
  std::println("vkd3d vs D3DCompile readbacks={} max_diff={}", diff.index, diff.maximum);
  require(diff.index == diff.frames.size() && diff.maximum <= 1);
  if (engine::graphics::VulkanBackend::probe({})) {
    diff.start_vulkan();
    warp<engine::graphics::VulkanBackend>(*skin, diff, integrated);
    require(diff.index == diff.frames.size() && diff.maximum <= 1);
  }
  return 0;
}
