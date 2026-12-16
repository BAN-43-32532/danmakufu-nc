#pragma once
#include <utility>

#include "DxConstant.hpp"
#include "../Compatibility.hpp"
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
  std::vector<std::byte> encoded;
  bool keyed{};
  gfx::SceneEpoch::Stamp stamp;
  std::uint64_t cost{};
  bool                     target{}, glyph{};
  engine::text::glyph_page page;
  gfx::TextureHandle       handle{}, mip{};
  gfx::RenderTargetHandle  rt{};
};

struct GpuEffect {
  engine::shader::Program program;
  gfx::ShaderHandle       handle{};
};

using graphics_backends = gfx::BackendList<gfx::D3d12Backend, gfx::D3d11Backend, gfx::VulkanBackend>;

struct BackendRequest {
  std::string name{"auto"};
  bool        strict{}, gpu_boost{true};
  bool vsync{}, offscreen{};
  gfx::gpu_preference gpu{};
};

struct GraphicsSession {
 private:
  enum class backend_kind : std::uint8_t { d3d12, d3d11, vulkan };
  backend_kind                                      kind_{};
  std::unique_ptr<gfx::Renderer<gfx::D3d12Backend>> renderer12_;
  std::unique_ptr<gfx::Renderer<gfx::D3d11Backend>> renderer11_;
  std::unique_ptr<gfx::Renderer<gfx::VulkanBackend>> vulkan_;
  std::vector<gfx::RenderFrame>                     batches_;
  std::vector<gfx::RenderPass>                      initial_clears_;

  struct PendingImage {
    std::size_t               batch, pass, draw;
    std::shared_ptr<GpuImage> image;
  };

  std::vector<PendingImage> pending_;
  gfx::ScratchArena arena_;
  gfx::SceneEpoch epoch_;
  gfx::MemoryBudget budget_;
  std::uint64_t resident_{}, hits_{}, uploaded_{}, retired_{};
  std::size_t scan_{}, oldest_{}, effect_scan_{};
  bool refresh_budget_{}, sweeping_{};
  int scene_{-1};
  auto evict(std::size_t index) -> void;
  auto maintain() -> bool;

  struct Snapshot {
    unsigned                width, height;
    gfx::RenderTargetHandle target;
  };

  std::vector<Snapshot> scratch_;
  unsigned long long    snapshots_{};
  auto                  scratch_for(gfx::RenderTargetHandle target) -> gfx::RenderTargetHandle;
  auto                  release_scratch() noexcept -> void;

  auto with_renderer(auto&& fn) -> decltype(auto) {
    switch (kind_) {
    case backend_kind::d3d12: return fn(*renderer12_);
    case backend_kind::d3d11: return fn(*renderer11_);
    case backend_kind::vulkan: return fn(*vulkan_);
    }
    std::unreachable();
  }

 public:
  ~GraphicsSession() { release_scratch(); }

  BackendRequest request;

  auto active() const -> bool { return renderer12_ || renderer11_ || vulkan_; }

  // Optional application cap, always subordinate to the current DXGI budget.
  std::uint64_t cache_limit = UINT64_MAX;

  auto scene(int next) noexcept -> void {
    if (scene_ != next) {
      scene_ = next;
      epoch_.advance();
    }
  }

  auto drain_retired_step() -> bool {
    if (!active()) return false;
    if (with_renderer([](auto& r) { return r.drain_retired_step(); })) return true;
    return maintain();
  }

  long long present_ns{};
  woo::PresentSlot slot;
  auto wait_for_slot() -> void {
    if (!slot.consume() || kind_ == backend_kind::vulkan) return;
    if (!with_renderer([](auto& r) {return r.wait_for_frame();})) failed = true;
  }

  auto present_frame() -> engine::status {
    return with_renderer([](auto& r) { return r.present(); });
  }

  auto                                                   prepare_frame() -> void;
  engine::shader::Cache shader_cache;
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
