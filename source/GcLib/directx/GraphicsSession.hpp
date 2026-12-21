#pragma once

#include "DxConstant.hpp"
#include "../Compatibility.hpp"
import dnc.engine.core.types;
import dnc.engine.image;
import dnc.engine.shader;
import dnc.engine.graphics;
import dnc.engine.presentation;
import dnc.engine.text;

namespace directx {
namespace gfx = engine::graphics;
class Texture;
class TextureData;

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

using BackendRequest = engine::presentation::BackendRequest;

struct GraphicsSession {
 private:
  using backend_kind = engine::presentation::Backend;
  engine::presentation::Output local_;
  engine::presentation::Output* device_owner_ = &local_;
  std::vector<gfx::RenderFrame>                     batches_;
  std::vector<std::vector<gfx::Draw2d>> spare_, returned_;
  void recycle(gfx::RenderFrame& batch) {
    for(auto& pass:batch.passes) if(pass.draws.capacity()){
      pass.draws.clear();
      returned_.push_back(std::move(pass.draws));
    }
  }
  std::vector<gfx::RenderPass>                      initial_clears_;

  struct PendingImage {
    std::size_t               batch, pass, draw;
    std::shared_ptr<GpuImage> image;
  };

  std::vector<PendingImage> pending_;
  std::vector<gfx::SpriteInstance> instances_;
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
    return device_owner_->visit(std::forward<decltype(fn)>(fn));
  }

 public:
  void bind(engine::presentation::Output& owner) { device_owner_=&owner; }
  ~GraphicsSession() { release_scratch(); }

  BackendRequest request;

  auto active() const -> bool { return device_owner_->active(); }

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

  gfx::SubmissionTimes times{};
  bool drill=std::getenv("DNH_RENDER_DRILL")!=nullptr;
  long long present_ns{};
  woo::PresentSlot slot;
  auto wait_for_slot() -> void {
    if (!slot.consume() || device_owner_->backend() == backend_kind::vulkan) return;
    if (!with_renderer([](auto& r) {return r.wait_for_frame();})) failed = true;
  }

  auto present_frame() -> engine::status {
    return device_owner_->present();
  }

  auto                                                   prepare_frame() -> void;
  engine::shader::Cache shader_cache;
  gfx::DeviceConfig                                      device{};
  gfx::PresentConfig                                     present{};
  gfx::sprite_filter sprite_filter{gfx::sprite_filter::linear};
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
  auto                            start() -> bool;
  auto                            resize(unsigned w, unsigned h) -> void;
  auto resolve(std::shared_ptr<GpuImage> const& image, bool mip = false) -> gfx::TextureHandle;
  auto resolve(std::shared_ptr<GpuEffect> const& effect) -> gfx::ShaderHandle;
  auto pass(bool clearing = true) -> gfx::RenderPass&;
  auto area(RECT rect) const -> gfx::Region;
  auto flush() -> void;
  auto collect() -> void;
  std::size_t queued_bytes{};
  GpuImage const* last_image{};
  bool adjacent_sprite{};
  void break_sprites(){adjacent_sprite=false;}
  auto draw(int type, int count, void const* vertices, std::span<short const> indices, Texture* texture, int format,bool sprite=false)
    -> void;
  auto draw_data(int type, int count, void const* vertices, std::span<short const> indices,
                 TextureData const* texture, int format, bool sprite) -> void;
  auto capture(gfx::RenderTargetHandle target, std::wstring const& path, RECT const* rect, bool report = false) -> bool;
};
}  // namespace directx
