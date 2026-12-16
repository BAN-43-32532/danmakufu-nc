#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../source/GcLib/directx/HLSL.hpp"
#include "pixel.hpp"
import dnh.engine.shader;
import dnh.engine.math;
import dnh.engine.graphics;
import dnh.engine.core.types;

namespace {
namespace fx = engine::shader;

auto require(bool value, std::source_location loc = std::source_location::current()) -> void {
  if (!value) {
    std::cerr << "Shader test failed at line " << loc.line() << '\n';
    std::exit(1);
  }
}

template<engine::graphics::render_backend backend_type>
auto warp(fx::Program const& skin, PixelComparison& diff) -> void {
  using namespace engine::graphics;
  static_assert(render_backend<D3d12Backend> && sizeof(ShaderHandle) == 8);
  auto program = fx::compile(R"fx(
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
 technique initial {pass p0 { PixelShader=compile ps_2_0 shade(0.5); }}
 technique second_tech {
 pass p1 { PixelShader=compile ps_3_0 shade(1); }
 pass p2 { PixelShader=compile ps_3_0 shade(0.25); }
 pass pair { VertexShader=compile vs_3_0 transform(0.25); PixelShader=compile ps_2_0 paired(); }
 }
 )fx");
  if (!program) std::cerr << program.error();
  require(program.has_value());
  std::cout << "backend=" << backend_type::backend_name << "\n";
  Renderer<backend_type> r;
  require(r.initialize({.prefer_warp = true, .enable_debug_layer = true}).has_value() && r.telemetry().is_warp);
  auto handle  = r.create_shader(*program);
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
    auto const it = std::ranges::find(layout.constants, name, &fx::Constant::name);
    require(it != layout.constants.end() && it->offset == offset && it->size == sizeof(value));
    std::memcpy(binding.cbuffer_bytes.data() + it->offset, &value, sizeof(value));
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
  auto view = r.render_target_texture(*rt);
  require(view.has_value());
  draw.shader.textures[7] = *view;
  require(!r.submit({{pass}}));
  draw.shader = binding;
  verify({48, 80, 0, 128});
  auto& sprites = pass.sprites.emplace_back();
  sprites.instances.push_back({.w = 8, .h = 8});
  sprites.blend = blend_mode::opaque;
  set("gain", 0, 0.25F);
  binding.technique = 1;
  binding.pass      = 1;
  sprites.shader    = binding;
  verify({24, 40, 0, 64});
  sprites.shader.pass = 0;
  verify({24, 160, 0, 160});
  pass.sprites.clear();
  draw.shader.pass      = 2;
  draw.shader.technique = 1;
  draw.shader.cbuffer_bytes.clear();
  verify({192, 0, 0, 128});
  require(r.destroy_shader(*handle) && !r.destroy_shader(*handle) && !r.submit({{pass}}));
  auto const& left  = program->samplers[0];
  auto const& right = program->samplers[7];
  require(!left.min_linear && !left.mag_linear && left.v == fx::address_mode::wrap);
  require(
    right.u == fx::address_mode::wrap && right.v == fx::address_mode::clamp && right.min_linear && right.mag_linear
  );
  auto logical = fx::compile(R"fx(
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
  diff.record(pixels);
  for (unsigned y = 0; y < 8; ++y)
    for (unsigned x = 0; x < 8; ++x) {
      auto const i = (y * 8 + x) * 4;
      if (x < 4) require(pixels[i] == 0 && pixels[i + 2] == 255);
      else
        require(pixels[i] == 255 && pixels[i + 1] == y / 2 * 85 && pixels[i + 2] == 0 && pixels[i + 3] == x / 2 * 85);
    }
  require(r.destroy_shader(*test).has_value());
  auto typed = fx::compile(R"fx(
int toggle;
bool live;
uint level;
int2 pair[2];
float4 shade(float2 uv:TEXCOORD0):COLOR0{
  return float4(toggle==1,live,level==3,pair[1].y==-2);
}
technique main {pass p0 {PixelShader=compile ps_3_0 shade();}}
)fx");
  if (!typed) std::cerr << typed.error();
  require(typed.has_value());
  auto typed_handle = r.create_shader(*typed);
  require(typed_handle.has_value());
  auto const& typed_layout  = typed->techniques.front().passes.front();
  draw.shader               = {*typed_handle};
  draw.shader.cbuffer_bytes = typed_layout.defaults;
  auto set_float            = [&](std::string_view name, fx::scalar_type type, float value, unsigned relative = 0) {
    auto const it = std::ranges::find(typed_layout.constants, name, &fx::Constant::name);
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
  std::cout << "WARP typed FX int/bool/uint/int2[] pixels=2x64 exact, RTV feedback rejected\n";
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
      std::memcpy(data.data() + c.offset + i * 4, &value, 4);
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
  std::cout << "WARP skin pixels=64 exact, FX defaults verified\n";
  require(r.destroy_texture(*red) && r.destroy_texture(*green) && r.destroy_render_target(*rt) && r.wait_for_frame());
  while (r.drain_retired_step()) {}
  auto const stats = r.telemetry();
  std::cout
    << "WARP FX pixels=4x64 exact b1=32 t0+t7 debug_layer="
    << stats.debug_layer_active
    << " debug_error_count="
    << stats.debug_error_count
    << " retired="
    << stats.retired_resources
    << " pending="
    << stats.pending_retirements
    << '\n';
  require(stats.pending_retirements == 0 && stats.retired_resources == 8 && stats.debug_error_count == 0);
  auto next = r.create_shader(*program);
  require(
    next && next->index == handle->index && *next != *handle && !r.destroy_shader(*handle) && r.destroy_shader(*next)
  );
  while (r.drain_retired_step()) {}
}

auto corpus(std::filesystem::path const& root) -> int {
  int total = 0, passed = 0;
  for (auto const& item: std::filesystem::recursive_directory_iterator(root)) {
    if (!item.is_regular_file() || item.path().extension() != ".fx") continue;
    std::ifstream file(item.path(), std::ios::binary);
    std::string   source(std::istreambuf_iterator<char>(file), {});
    auto          program = fx::compile(source);
    ++total;
    if (program) ++passed;
    std::cout << item.path().lexically_relative(root) << ' ' << (program ? "OK" : program.error()) << '\n';
  }
  std::cout << "Shader corpus " << passed << '/' << total << '\n';
  return passed == total && total > 0 ? 0 : 1;
}
}  // namespace

auto main(int argc, char** argv) -> int {
  if (argc == 3 && std::string_view(argv[1]) == "--corpus") return corpus(argv[2]);
  if (argc != 1) return 1;
  for (auto malformed:
       {"",
        "/*",
        "float4 P():COLOR0{return bad;} technique t{pass{PixelShader=compile ps_2_0 P();}}",
        "float4 P(uniform float n):COLOR0{return n;} technique t{pass{PixelShader=compile ps_2_0 P();}}",
        "sampler s:register(s1);sampler b:register(s1);technique t{pass{PixelShader=compile ps_3_0 P();}}",
        "technique t {pass{",
        "technique t {pass{PixelShader=compile ps_3_0 absent();}}",
        "sampler x:register(s8);technique t{pass{PixelShader=compile ps_2_0 P();}}"})
    if (fx::compile(malformed)) return 1;
  auto skin = fx::compile(directx::HLSL_DEFAULT_SKINED_MESH);
  if (!skin) {
    std::cerr << skin.error();
    return 1;
  }
  auto const& vs = skin->techniques.at(0).passes.at(0);
  if (vs.vertex.empty() || vs.constants.empty()) return 1;
  std::cout << "Shader skin VS bytes=" << vs.vertex.size() << " constants=" << vs.constants.size() << '\n';
  PixelComparison diff;
  warp<engine::graphics::D3d12Backend>(*skin, diff);
  diff.comparing = true;
  warp<engine::graphics::D3d11Backend>(*skin, diff);
  require(diff.exact());
  return 0;
}
