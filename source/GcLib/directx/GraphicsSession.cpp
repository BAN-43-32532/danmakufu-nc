#include <cstdio>
#include <filesystem>
#include <fstream>

#include "RenderObject.hpp"
#include "Texture.hpp"
using namespace directx;

namespace {
auto release_resource(engine::status status) -> void {
  if (!status) throw gstd::wexception(L"Invalid D3D12 resource retirement");
}

auto checked(auto r) -> typename decltype(r)::value_type {
  if (!r) throw gstd::wexception(L"D3D12 resource allocation failed");
  return *r;
}
}  // namespace

auto GraphicsSession::start() -> void {
  frame        = {};
  queued_draws = 0;
  binding      = {};
  glyph_map    = {};
  stale_maps.clear();
  old_pages.clear();
  for (auto& i: images) {
    i->handle = {};
    i->mip    = {};
    i->rt     = {};
  }
  for (auto& e: effects) e->handle = {};
  effects.clear();
  images.clear();
  canvas  = {};
  output  = {};
  current = {};
  renderer.reset();
  renderer = std::make_unique<renderer_type>();
  if (!renderer->initialize(device)) throw gstd::wexception(L"D3D12 initialization failed");
  resize(device.width, device.height);
}

auto GraphicsSession::resize(unsigned w, unsigned h) -> void {
  if (!renderer || !w || !h) return;
  bool const resizing_canvas = current == canvas;
  if (canvas.generation) {
    if (device.width == w && device.height == h) return;
    flush();
    if (failed || !renderer->resize(w, h)) {
      failed = true;
      return;
    }
    release_resource(renderer->destroy_render_target(canvas));
    canvas = {};
    if (!device.native_window && output.generation) {
      release_resource(renderer->destroy_render_target(output));
      output = {};
    }
  }
  device.width  = w;
  device.height = h;
  scale         = std::min(float(w) / width, float(h) / height);
  if (present.filter == gfx::present_filter::compat_bilinear || present.filter == gfx::present_filter::integer_nearest)
    scale = 1;
  canvas = checked(
    renderer->create_render_target({unsigned(std::lround(width * scale)), unsigned(std::lround(height * scale)), true})
  );
  if (resizing_canvas) current = canvas;
  if (!device.native_window) output = checked(renderer->create_render_target(w, h));
}

auto GraphicsSession::resolve(std::shared_ptr<GpuImage> const& image, bool mip) -> gfx::TextureHandle {
  if (!image || !renderer) return {};
  if (image->glyph) {
    // A text object can span more than one atlas page before its first draw.
    if (image->page != atlas.page()) {
      auto& handle = old_pages[image->page];
      if (!handle.generation) {
        handle = checked(renderer->create_texture(
          atlas.side(), atlas.side(), gfx::pixel_format::r8_unorm, std::as_bytes(std::span(*image->page))
        ));
        stale_maps.push_back(handle);
      }
      return handle;
    }
    if (!glyph_map.generation || atlas.dirty()) {
      if (glyph_map.generation) stale_maps.push_back(glyph_map);
      glyph_map = checked(
        renderer->create_texture(atlas.side(), atlas.side(), gfx::pixel_format::r8_unorm, std::as_bytes(atlas.pixels()))
      );
      atlas.mark_uploaded();
    }
    return glyph_map;
  }
  auto& h = mip && !image->target ? image->mip : image->handle;
  if (h.generation) return h;
  auto& p = image->pixels;
  if (!image->target && p.rgba.empty()) return {};
  if (!image->mip.generation && !image->handle.generation) images.push_back(image);
  if (image->target) {
    image->rt = checked(renderer->create_render_target({p.width, p.height, true}));
    h         = checked(renderer->render_target_texture(image->rt));
  } else
    h = checked(renderer->create_texture(
      p.width, p.height, gfx::pixel_format::rgba8_unorm, std::as_bytes(std::span(p.rgba)), {mip}
    ));
  return h;
}

auto GraphicsSession::resolve(std::shared_ptr<GpuEffect> const& effect) -> gfx::ShaderHandle {
  if (!effect || !renderer) return {};
  if (!effect->handle.generation) {
    effect->handle = checked(renderer->create_shader(effect->program));
    effects.push_back(effect);
  }
  return effect->handle;
}

auto GraphicsSession::collect() -> void {
  for (auto h: stale_maps) release_resource(renderer->destroy_texture(h));
  stale_maps.clear();
  old_pages.clear();
  std::erase_if(images, [&](auto const& i) {
    if (i.use_count() != 1) return false;
    if (i->rt.generation) release_resource(renderer->destroy_render_target(i->rt));
    else if (i->handle.generation) release_resource(renderer->destroy_texture(i->handle));
    if (i->mip.generation) release_resource(renderer->destroy_texture(i->mip));
    return true;
  });
  std::erase_if(effects, [&](auto const& e) {
    if (e.use_count() != 1) return false;
    release_resource(renderer->destroy_shader(e->handle));
    return true;
  });
}

auto GraphicsSession::area(RECT r) const -> gfx::Region {
  float s     = current == canvas ? scale : 1;
  auto  pixel = [s](long v) { return int(std::lround(v * s)); };
  return {pixel(r.left), pixel(r.top), pixel(r.right), pixel(r.bottom)};
}

auto GraphicsSession::pass(bool clearing) -> gfx::RenderPass& {
  auto [x, y, w, h] = viewport;
  auto rect         = area({x, y, x + w, y + h});
  if (!clearing && !frame.passes.empty()) {
    auto& last = frame.passes.back();
    // A resource written by an earlier pass is sampled only after changing targets.
    if (last.target == current && last.viewport == rect && last.logical_width == w && last.logical_height == h)
      return last;
  }
  auto& p               = frame.passes.emplace_back();
  p.clear.enabled       = false;
  p.clear_depth.enabled = false;
  p.target              = current;
  p.viewport            = rect;
  p.logical_width       = float(w);
  p.logical_height      = float(h);
  return p;
}

auto GraphicsSession::flush() -> void {
  if (!frame.passes.empty() || !frame.presents.empty()) {
    if (!renderer->submit(frame)) {
      failed = true;
      if (!renderer->telemetry().device_removed) throw gstd::wexception(L"D3D12 frame submission failed");
    }
    passes      += frame.passes.size();
    queued_draws = 0;
    frame        = {};
  }
}

auto GraphicsSession::capture(gfx::RenderTargetHandle handle, std::wstring const& path, RECT const* rect, bool report)
  -> bool {
  flush();
  engine::image::Image image;
  auto&                w    = image.width;
  auto&                h    = image.height;
  auto&                data = image.rgba;
  if (!renderer->readback_rgba(handle, w, h, data)) return false;
  if (rect) {
    RECT bounds{0, 0, LONG(w), LONG(h)}, r{};
    if (!IntersectRect(&r, &bounds, rect)) return false;
    auto stride = w;
    w           = r.right - r.left;
    h           = r.bottom - r.top;
    for (unsigned y = 0; y < h; ++y)
      std::memmove(data.data() + 4 * y * w, data.data() + 4 * ((r.top + y) * stride + r.left), 4 * w);
    data.resize(w * h * 4);
  }
  if (!path.empty()) {
    auto encoded = engine::image::encode_bmp(image);
    if (!encoded) return false;
    std::ofstream out(std::filesystem::path(path), std::ios::binary);
    if (!out.write(reinterpret_cast<char const*>(encoded->data()), encoded->size()).flush()) return false;
  }
  if (!report) return true;
  unsigned           nonblack = 0, colored = 0;
  unsigned long long sum = 0;
  for (size_t i = 0; i < data.size(); i += 4) {
    int r = data[i], g = data[i + 1], b = data[i + 2];
    nonblack += r + g + b != 0;
    colored  += std::max({r, g, b}) - std::min({r, g, b}) > 8;
    sum      += 54 * r + 183 * g + 19 * b;
  }
  collect();
  if (!renderer->wait_for_frame()) return false;
  while (renderer->drain_retired_step()) {}
  auto t = renderer->telemetry();
  std::printf(
    "warp adapter=%s is_warp=%d debug_active=%d debug_error_count=%llu pending_retirements=%llu device_removed=%d "
    "recoveries=%llu frames=%llu size=%ux%u nonblack=%u colored=%u mean_luma=%.2f draws=%llu meshes=%llu fx=%llu "
    "glyphs=%llu fonts=%llu targets=%llu passes=%llu\n",
    t.adapter_name.c_str(),
    t.is_warp,
    t.debug_layer_active,
    t.debug_error_count,
    t.pending_retirements,
    t.device_removed,
    recoveries,
    frames,
    w,
    h,
    nonblack,
    colored,
    double(sum) / (256. * w * h),
    draws,
    meshes,
    shaders,
    letters,
    fonts,
    targets,
    passes
  );
  std::fflush(stdout);
  return frames
      && nonblack
      && colored
      && t.is_warp
      && !t.debug_error_count
      && !t.pending_retirements
      && !t.device_removed
      && !recoveries
      && !failed;
}

auto GraphicsSession::draw(
  int                    type,
  int                    count,
  void const*            vertices,
  std::span<short const> indices,
  Texture*               texture,
  int                    format
) -> void {
  if (!renderer || count <= 0) return;
  auto image = texture ? texture->asset() : nullptr;
  // Reserve one descriptor group for the final presentation draw.
  if (queued_draws >= gfx::submission_capacity - 1) flush();
  ++queued_draws;
  auto& p              = pass(false);
  auto& draw           = p.draws.emplace_back();
  draw.texture         = resolve(image, format != 0);
  draw.shader          = binding;
  draw.glyph           = image && image->glyph;
  draw.legacy_blend    = true;
  draw.blend           = static_cast<gfx::blend_mode>(blend);
  draw.depth_test      = depth;
  draw.depth_write     = depth && write_depth;
  draw.alpha_threshold = threshold;
  draw.comparison      = comparison;
  draw.cull            = cull == D3DCULL_CCW ? gfx::cull_mode::back
                       : cull == D3DCULL_CW  ? gfx::cull_mode::front
                                             : gfx::cull_mode::none;
  draw.projected       = format != 0;
  // Legacy samplers wrap scrolling UVs. Glyph atlas pages always clamp.
  draw.sampler         = format                                               ? gfx::sampler_mode::anisotropic_wrap
                       : draw.glyph                                           ? gfx::sampler_mode::linear_clamp
                       : filter == DirectGraphics::MODE_TEXTURE_FILTER_LINEAR ? gfx::sampler_mode::linear_wrap
                                                                              : gfx::sampler_mode::point_wrap;
  if (draw.projected) {
    draw.fog               = fog;
    draw.camera.view       = world * view;
    draw.camera.projection = draw.camera.view * projection;
  }
  ++draws;
  meshes        += format >= 2;
  shaders       += bool(binding.shader.generation);
  letters       += draw.glyph;
  draw.primitive = type == D3DPT_POINTLIST ? gfx::topology::points
                 : type <= D3DPT_LINESTRIP ? gfx::topology::lines
                                           : gfx::topology::triangles;
  auto emit      = [&](int i) {
    if (!indices.empty()) i = static_cast<unsigned short>(indices[i]);
    if (format == 3) {
      draw.skin.push_back(static_cast<gfx::SkinVertex const*>(vertices)[i]);
      return;
    }
    if (format == 0) {
      // Transformed positions already include the camera clip origin. The hardware viewport adds it back once.
      auto& v = static_cast<VERTEX_TLX const*>(vertices)[i];
      draw.vertices.push_back(
        {gfx::pixel_edge(v.position.x, viewport.X),
         gfx::pixel_edge(v.position.y, viewport.Y),
         v.position.z,
         v.texcoord.x,
         v.texcoord.y,
         v.diffuse_color}
      );
      return;
    }
    if (format == 1) {
      auto& v = static_cast<VERTEX_LX const*>(vertices)[i];
      draw.vertices.push_back({v.position.x, v.position.y, v.position.z, v.texcoord.x, v.texcoord.y, v.diffuse_color});
      return;
    }
    auto& v = static_cast<VERTEX_NX const*>(vertices)[i];
    auto  n = woo::m::mul(woo::Vec4{v.normal.x, v.normal.y, v.normal.z, 0}, world);
    float lambert =
      std::max(0.f, -woo::m::dot(woo::m::normalize(woo::Vec3{n.x, n.y, n.z}), woo::m::normalize(light.direction)));
    auto d = material.Diffuse, a = material.Ambient, e = material.Emissive;
    auto channel = [&](float diffuse, float ambient, float emission) {
      return lighting ? emission + diffuse * lambert * .5f + ambient * (.5f + 192.f / 255) : 1.f;
    };
    auto color =
      woo::m::Color{channel(d.r, a.r, e.r), channel(d.g, a.g, e.g), channel(d.b, a.b, e.b), lighting ? d.a : 1.f};
    draw.vertices.push_back(
      {v.position.x, v.position.y, v.position.z, v.texcoord.x, v.texcoord.y, color.to_argb_u32()}
    );
  };
  for (int i = 0; i < count; ++i) switch (type) {
    case D3DPT_TRIANGLELIST:
      emit(i * 3);
      emit(i * 3 + 1);
      emit(i * 3 + 2);
      break;
    case D3DPT_TRIANGLESTRIP:
      emit(i + (i & 1));
      emit(i + 1 - (i & 1));
      emit(i + 2);
      break;
    case D3DPT_TRIANGLEFAN:
      emit(0);
      emit(i + 1);
      emit(i + 2);
      break;
    case D3DPT_LINELIST:
      emit(i * 2);
      emit(i * 2 + 1);
      break;
    case D3DPT_LINESTRIP:
      emit(i);
      emit(i + 1);
      break;
    case D3DPT_POINTLIST: emit(i); break;
    }
}
