#pragma once
#include "DxConstant.hpp"
import dnh.engine.core.types;
import dnh.engine.image;
import dnh.engine.shader;
import dnh.engine.graphics;
import dnh.engine.text;

namespace directx {
namespace gfx = engine::graphics;
class Texture;

struct GpuImage {
  engine::image::Image     pixels;
  bool                     target{}, glyph{};
  engine::text::glyph_page page;
  gfx::TextureHandle       handle{}, mip{};
  gfx::RenderTargetHandle  rt{};
};

struct GpuEffect {
  engine::shader::Program program;
  gfx::ShaderHandle       handle{};
};

struct GraphicsSession {
  using renderer_type = gfx::Renderer<gfx::D3d12Backend>;
  std::unique_ptr<renderer_type>                         renderer;
  gfx::DeviceConfig                                      device{};
  gfx::PresentConfig                                     present{};
  gfx::RenderTargetHandle                                canvas{}, output{}, current{};
  gfx::RenderFrame                                       frame;
  std::vector<std::shared_ptr<GpuImage>>                 images;
  std::vector<std::shared_ptr<GpuEffect>>                effects;
  gfx::ShaderBinding                                     binding;
  woo::Mat4                                              world = woo::m::identity(), view = world, projection = world;
  Light                                                  light;
  Material                                               material{};
  Viewport                                               viewport{};
  bool                                                   lighting{}, specular{}, depth{}, write_depth{};
  unsigned                                               filter{}, shade{}, fill{}, blend{}, cull{};
  gfx::alpha_compare                                     comparison{gfx::alpha_compare::greater};
  unsigned                                               queued_draws{};
  unsigned long long                                     passes{};
  std::map<engine::text::glyph_page, gfx::TextureHandle> old_pages;

  auto raster_scale() const -> float { return std::max({1.f, dpi, scale}); }

  float                           threshold{-1}, scale{1}, dpi{1};
  int                             width{}, height{};
  gfx::FogParams                  fog{};
  engine::text::GlyphAtlas        atlas{2048};
  gfx::TextureHandle              glyph_map{};
  std::vector<gfx::TextureHandle> stale_maps;
  unsigned long long              draws{}, meshes{}, shaders{}, letters{}, targets{}, fonts{}, frames{}, recoveries{};
  bool                            failed{};
  auto                            start() -> void;
  auto                            resize(unsigned w, unsigned h) -> void;
  auto resolve(std::shared_ptr<GpuImage> const& image, bool mip = false) -> gfx::TextureHandle;
  auto resolve(std::shared_ptr<GpuEffect> const& effect) -> gfx::ShaderHandle;
  auto pass(bool clearing = true) -> gfx::RenderPass&;
  auto area(RECT rect) const -> gfx::Region;
  auto flush() -> void;
  auto collect() -> void;
  auto draw(int type, int count, void const* vertices, std::span<short const> indices, Texture* texture, int format)
    -> void;
  auto capture(gfx::RenderTargetHandle target, std::wstring const& path, RECT const* rect, bool report = false) -> bool;
};
}  // namespace directx
