export module dnc.engine.render_session;
import std;
export import dnc.engine.math;
export import dnc.engine.render_types;
export import dnc.engine.core.types;
export import dnc.engine.image;
export import dnc.engine.shader;
export import dnc.engine.graphics;
export import dnc.engine.presentation;
export import dnc.engine.overlay;
export import dnc.engine.text;
export import dnc.engine.preload;

export namespace engine::session {
namespace gfx = engine::graphics;
using preload::GpuEffect;
using preload::GpuImage;
using BackendRequest = presentation::BackendRequest;

struct RenderHooks {
  void (*failure)(std::wstring const&);
  void (*message)(std::string const&, bool);
  void (*submitted)(std::size_t);
  bool (*profiling)();
  void (*probe)();
  bool render_drill{}, profile_probe{};
};

struct RenderSession: engine::preload::Residency {
 private:
  RenderHooks hooks_;

  void release_resource(engine::status result) {
    if (!result) hooks_.failure(L"Invalid GPU resource retirement");
  }

  auto checked(auto r) -> typename decltype(r)::value_type {
    if (!r) {
      hooks_.failure(L"GPU resource allocation failed");
      return {};
    }
    return *r;
  }

  using backend_kind = engine::presentation::Backend;
  engine::presentation::Output          local_;
  engine::presentation::Output*         device_owner_ = &local_;
  std::vector<gfx::RenderFrame>         batches_;
  std::vector<std::vector<gfx::Draw2d>> spare_, returned_;

  void recycle(gfx::RenderFrame& batch) {
    for (auto& pass: batch.passes)
      if (pass.draws.capacity()) {
        pass.draws.clear();
        returned_.push_back(std::move(pass.draws));
      }
  }

  std::vector<gfx::RenderPass> initial_clears_;

  struct PendingImage {
    std::size_t               batch, pass, draw;
    std::shared_ptr<GpuImage> image;
  };

  std::vector<PendingImage>        pending_;
  std::vector<gfx::SpriteInstance> instances_;
  gfx::ScratchArena                arena_;
  int                              scene_{-1};

  struct Snapshot {
    unsigned                width, height;
    gfx::RenderTargetHandle target;
  };

  std::vector<Snapshot> scratch_;
  unsigned long long    snapshots_{};
  auto                  scratch_for(gfx::RenderTargetHandle target) -> gfx::RenderTargetHandle;
  auto                  release_scratch() noexcept -> void;

  auto with_renderer(auto&& fn) -> decltype(auto) { return device_owner_->visit(std::forward<decltype(fn)>(fn)); }

 public:
  explicit RenderSession(RenderHooks hooks): hooks_(hooks) {}

  RenderSession(RenderSession const&)                    = delete;
  auto operator=(RenderSession const&) -> RenderSession& = delete;

  void bind(engine::presentation::Output& owner) { device_owner_ = &owner; }

  ~RenderSession() {
    release_scratch();
    epoch_.advance();
    finish_retirements();
  }

  BackendRequest request;

  auto active() const -> bool { return device_owner_->active(); }

  auto preload(std::span<std::shared_ptr<GpuImage> const> items) -> bool {
    return active() && bool(with_renderer([&](auto& gpu) { return upload(gpu, items); }));
  }

  auto scene(int next) -> void {
    if (scene_ == next) return;
    scene_ = next;
    ++retirement.scene_changes;
    epoch_.advance();
    warm_requested_ = true;
    resume_warmup();
  }

  bool warm_requested_{};

  void resume_warmup() {
    if (active() && warm_requested_ && !pacer.plan_budget(0).hard_drain) {
      with_renderer([&](auto& gpu) { static_cast<void>(consume(gpu, atlas)); });
      warm_requested_ = false;
    }
  }

  void begin_slack() {
    if (!active()) return;
    begin_maintenance(with_renderer([](auto& gpu) { return gpu.retirement_backlog(); }));
    // A skipped sample wait may provide no callbacks. Only overdue/overfull ready work has a floor.
    while (slack_step(0)) {}
  }

  auto slack_step(std::uint64_t remaining) -> bool {
    retirement.slack_ns = remaining;
    if (!pacer.plan_budget(remaining).target_steps || !drain_retired_step()) return false;
    pacer.on_step_done(retirement.last_ns);
    return true;
  }

  auto drain_retired_step() -> bool {
    return active() && with_renderer([&](auto& gpu) { return step(gpu, [&] { failed = true; }); });
  }

  auto finish_retirements() -> bool {
    if (!active()) return true;
    sweeping_ = false;
    begin_sweep();
    while (drain_retired_step()) {}  // D3D11 enqueues a query per retirement before the final flush.
    if (!with_renderer([](auto& gpu) { return gpu.wait_idle(); })) return false;
    while (drain_retired_step()) {}
    if (!retirement.pending) pacer.on_frame_begin(0, 0, 0);
    return !retirement.pending && !failed;
  }

  gfx::SubmissionTimes times{};
  bool                 drill = hooks_.render_drill;
  long long            present_ns{};

  struct PresentSlot {
    bool pending{};

    auto submitted() noexcept -> void { pending = true; }

    auto consume() noexcept -> bool { return std::exchange(pending, false); }
  } slot;

  auto wait_for_slot() -> void {
    if (!slot.consume() || device_owner_->backend() == backend_kind::vulkan) return;
    if (!with_renderer([](auto& r) { return r.wait_for_frame(); })) failed = true;
  }

  engine::overlay::Overlay* overlay{};

  auto present_frame() -> engine::status {
    if (overlay && overlay->visible()) {
      auto result = overlay->render(*device_owner_, int(device.width), int(device.height), dpi, output);
      if (!result) return result;
    }
    return device_owner_->present();
  }

  auto                    prepare_frame() -> void;
  engine::shader::Cache   shader_cache;
  gfx::DeviceConfig       device{};
  gfx::PresentConfig      present{};
  gfx::sprite_filter      sprite_filter{gfx::sprite_filter::linear};
  gfx::RenderTargetHandle canvas{}, output{}, current{};
  gfx::RenderFrame        frame;
  gfx::ShaderBinding      binding;
  math::Mat4              world = math::identity(), view = world, projection = world;
  Light                   light;
  Material                material{};
  Viewport                viewport{};
  bool                    lighting{}, specular{}, depth{}, write_depth{};
  unsigned                filter{}, shade{}, fill{}, blend{}, cull{};
  gfx::alpha_compare      comparison{gfx::alpha_compare::greater};
  unsigned                queued_draws{};
  unsigned long long      passes{};

  auto raster_scale() const -> float { return std::max({1.f, dpi, scale}); }

  float                    threshold{-1}, scale{1}, dpi{1};
  int                      width{}, height{};
  gfx::FogParams           fog{};
  engine::text::GlyphAtlas atlas{2048};
  gfx::TextureHandle       glyph_map{};
  unsigned long long       draws{}, meshes{}, shaders{}, letters{}, targets{}, fonts{}, frames{}, recoveries{};
  bool                     failed{};
  auto                     start() -> bool;
  auto                     resize(unsigned w, unsigned h) -> void;
  auto                     resolve(std::shared_ptr<GpuImage> const& image, bool mip = false) -> gfx::TextureHandle;
  auto                     resolve(std::shared_ptr<GpuEffect> const& effect) -> gfx::ShaderHandle;
  auto                     pass(bool clearing = true) -> gfx::RenderPass&;
  auto                     area(gfx::Region rect) const -> gfx::Region;
  auto                     flush() -> void;
  auto                     collect() -> void;
  std::size_t              queued_bytes{};
  GpuImage const*          last_image{};
  bool                     adjacent_sprite{};

  void break_sprites() { adjacent_sprite = false; }

  void        submit_vertices(VertexStream stream, std::shared_ptr<GpuImage> const& owner);
  auto        readback(gfx::RenderTargetHandle handle, image::Image& image, std::optional<gfx::Region> rect) -> bool;
  static auto save_bitmap(std::wstring const& path, image::Image const& image) -> bool;
  auto        report_capture(image::Image const& image, std::string& report) -> bool;
};
}  // namespace engine::session
