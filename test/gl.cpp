import std;
import dnc.engine.core.type;
import dnc.engine.graphics;
import dnc.vendor.sdl;

namespace {
using namespace engine::graphics;

template<class Backend>
auto verify() -> int {
  Backend api;
  if (!api.initialize({.width = 64, .height = 48})) return 1;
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
  draw.scissor = {0, 0, 20, 40};
  for (unsigned index = 0; index < blend_count; ++index) {
    draw.blend = static_cast<blend_mode>(index);
    if (!api.submit(frame)) return 7;
  }
  draw.blend = blend_mode::opaque;
  if (
    !api.submit(frame) || !api.readback_rgba(*a, w, h, pixels) || channel(10, 10, 1) != 255 || channel(25, 10, 1) != 0
  )
    return 8;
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
  return 0;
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
