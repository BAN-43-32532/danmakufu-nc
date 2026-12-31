export module dnc.engine.session.render_session;
import std;
import dnc.vendor.sdl;
export import dnc.engine.core.math;
export import dnc.engine.session.render_type;
export import dnc.engine.core.type;
export import dnc.engine.asset.image;
export import dnc.engine.graphics.shader;
export import dnc.engine.graphics;
export import dnc.engine.session.presentation;
export import dnc.engine.graphics.overlay;
export import dnc.engine.asset.text;
export import dnc.engine.session.preload;
import dnc.engine.sim.world;
import dnc.engine.script.vm;
import dnc.engine.asset.mesh;
export import dnc.engine.sim.ecs;
import dnc.engine.core.callback;
import dnc.engine.session.input;
import dnc.engine.audio.sound;
export import dnc.engine.graphics.shader_state;
import dnc.engine.session.vfs_host;
export import dnc.engine.asset.elfreina;
export import dnc.engine.asset.gltf;

// --- merged from engine/session/render_session.cppm ---

export namespace engine::session {
namespace gfx = engine::graphics;
using preload::GpuEffect;
using preload::GpuImage;
using BackendRequest = presentation::BackendRequest;

inline constexpr std::uint32_t trim_margin_texels{limit::sprite_trim_margin_texels};

[[nodiscard]] auto trim_quad(gfx::SpriteInstance& quad, GpuImage const& image) noexcept -> bool;

struct RenderHooks {
  Callback<void(std::string const&)>       failure{};
  Callback<void(std::string const&, bool)> message{};
  Callback<void(std::size_t)>              submitted{};
  Callback<bool()>                         profiling{};
  bool                                     render_drill{}, profile_probe{};
};

struct PivotSource {
  struct Slot {
    std::uint64_t image_id{}, used{};
    bool          keyed{};
    image::Image  pixels;
  };

  std::array<Slot, 8>               slots{};
  std::uint64_t                     clock{}, decodes{};
  std::size_t                       bytes{};
  std::vector<std::array<float, 4>> premul;
};

struct ExtraBudget {
  using Duration = std::chrono::nanoseconds;
  Duration cpu{}, gpu{}, present{}, safety{};

  [[nodiscard]] constexpr auto admits(Duration remaining) const noexcept -> bool {
    for (auto cost: {cpu, gpu, present, safety}) {
      if (cost < Duration::zero() || cost >= remaining) return false;
      remaining -= cost;
    }
    return true;
  }
};

struct DrawSnapshot {
  // Bounded by the maximum quad run in a legacy batch. Excess invalidates the group.
  static constexpr auto capacity = 65536uz;

  struct Track {
    ecs::MotionSnapshot pose;
    std::size_t         index{}, count{};
    bool                guarded{};
    std::size_t         node{ecs::PoseNode::root}, ring{ecs::PoseNode::root};
  };

  struct Mesh {
    std::size_t pass{}, draw{}, offset{}, first{}, count{};
  };

  struct Beam {
    std::array<ecs::MotionSnapshot, 2> nodes;
    std::array<ecs::PoseKey, 2>        next;
    double                             radius{};
  };

  std::vector<Beam>          beams;
  std::vector<Mesh>          meshes;
  std::vector<gfx::Vertex2d> vertices, slice;

  struct Costs {
    // One hundred slots give an exact nearest-rank upper percentile.
    std::array<ExtraBudget::Duration, 100> window{};
    std::size_t                            count{};
    ExtraBudget::Duration                  p99{};

    auto record(ExtraBudget::Duration value) noexcept -> void {
      if (value <= ExtraBudget::Duration::zero()) return;
      window[count++ % window.size()] = value;
      auto       sorted               = window;
      auto const n                    = std::ranges::min(count, window.size());
      auto const rank                 = (99 * n - 1) / 100;
      auto       values               = std::span{sorted}.first(n);
      std::ranges::nth_element(values, values.begin() + static_cast<std::ptrdiff_t>(rank));
      p99 = sorted[rank];
    }
  };

  Costs          cpu, gpu, present;
  gfx::GpuSample samples;

  auto measure(gfx::RenderFrame& frame, bool extra, bool first, bool last) noexcept -> void {
    if (first) ++samples.issued;
    frame.samples = &samples;
    frame.tag     = {samples.issued, extra, first, last};
  }

  enum class Reason : std::uint8_t {
    none,
    geometry,
    enemy,
    shot,
    player,
    item,
    script,
    input,
    contact,
    resource,
    budget,
    count
  };
  Reason reason{};

  auto reject(Reason why) noexcept -> void {
    if (valid) reason = why;
    valid = false;
  }

  // Two generations keep the previous tick immutable during a reordered draw.
  // At most half of the buckets are occupied, so every probe has a terminating empty slot.
  struct History {
    static constexpr auto           buckets = capacity * 2;
    std::vector<unsigned>           index;
    std::vector<ecs::MotionHistory> entries;

    auto clear() -> void {
      if (index.empty()) {
        index.resize(buckets);
        entries.reserve(capacity);
      } else std::ranges::fill(index, 0u);
      entries.clear();
    }

    [[nodiscard]] auto slot(ecs::PoseKey const& key) const noexcept -> std::size_t {
      // Fibonacci hashing spreads consecutive IDs across the power-of-two table.
      constexpr auto multiplier = 0x9e3779b97f4a7c15ULL;
      auto           hash       = (key.manager ^ key.epoch) * multiplier;
      hash                      = (hash ^ key.object.generation) * multiplier;
      hash                      = (hash ^ key.primitive) * multiplier;
      hash                      = (hash ^ key.sequence ^ key.object.id) * multiplier;
      auto i =
        static_cast<std::size_t>(hash >> (std::numeric_limits<decltype(hash)>::digits - std::countr_zero(buckets)));
      while (index[i] && entries[index[i] - 1].key != key) i = (i + 1) % buckets;
      return i;
    }

    [[nodiscard]] auto find(ecs::PoseKey const& key) const noexcept -> ecs::MotionHistory const* {
      if (entries.empty()) return nullptr;
      auto const at = index[slot(key)];
      return at ? &entries[at - 1] : nullptr;
    }
  };

  History                      history, prior;
  std::vector<ecs::PoseNode>   nodes;
  std::vector<ecs::Pose>       composed;
  std::vector<ecs::Similarity> rings;
  std::vector<std::size_t>     order;
  std::vector<ecs::Point>      sources, destinations;

  auto prepare_motion() -> void;
  auto bind_followers() -> void;
  auto attach(std::size_t child, ecs::MotionSnapshot const& parent, ecs::Point origin, double turn, bool inherit)
    -> void;

  std::vector<Track>                   tracks;
  std::vector<gfx::SpriteInstance>     original, projected;
  gfx::RenderFrame                     scene, text, repeat;
  gfx::RenderTargetHandle              canvas{}, layer{};
  std::span<ecs::MotionSnapshot const> pending{};
  std::uint64_t                        tick{}, epoch{}, submitted{}, held{}, skipped{};
  bool                                 experience{}, capture{}, valid{}, with_text{}, committed{};
  double                               last_phase{};
  std::optional<ecs::MotionSnapshot>   player;
  std::vector<ecs::MotionSnapshot>     enemies;
  std::optional<ecs::MotionSnapshot>   drawing;
  bool                                 resolved{}, has_items{}, input_pending{};

  [[nodiscard]] auto resolve_player(ecs::Point next, bool known = true) noexcept -> bool;

  auto begin(std::uint64_t anchor, std::uint64_t generation) -> void {
    std::swap(history, prior);
    history.clear();
    tick  = anchor;
    epoch = generation;
    tracks.clear();
    nodes.clear();
    composed.clear();
    rings.clear();
    order.clear();
    meshes.clear();
    vertices.clear();
    beams.clear();
    reason = Reason::none;
    player.reset();
    enemies.clear();
    drawing.reset();
    resolved = has_items = input_pending = false;
    pending                              = {};
    capture = valid = true;
    committed = with_text = false;
    last_phase            = 0.;
  }

  auto mark(std::size_t instance, ecs::MotionSnapshot const& pose, std::size_t count = 0) -> void {
    if (!valid) return;
    if (tracks.size() >= capacity || pose.key.epoch != epoch || !pose.from.finite() || !pose.to.finite()) {
      valid = false;
      return;
    }
    auto value = pose;
    if (!pose.key.primitive) {
      auto const hash = history.slot(pose.key);
      if (!history.index[hash]) {
        auto const* old     = prior.find(pose.key);
        auto&       entry   = history.entries.emplace_back(old ? *old : ecs::MotionHistory{});
        history.index[hash] = static_cast<unsigned>(history.entries.size());
        entry.track         = tracks.size();
        auto const estimate = entry.push(pose, tick);
        if (entry.count > 1 && !pose.hold) {
          auto const& last   = old->last;
          auto const  visual = pose.role == ecs::TrackRole::visual;
          if (
            experience
            && pose.role != ecs::TrackRole::player
            && pose.role != ecs::TrackRole::item
            && estimate
            && pose.from.x == pose.to.x
            && pose.from.y == pose.to.y
          )
            value.to = *estimate;
          if (visual) {
            auto const ratio = [](double a, double b) { return a * b > 0 ? b / a : 1.; };
            entry.delta      = {
              pose.from - last.center,
              ecs::arc(pose.angle - last.angle),
              ratio(last.scale_x, pose.scale_x),
              ratio(last.scale_y, pose.scale_y)
            };
            if (entry.count >= 3) {
              // Two consecutive float transform differences, each with two rounded inputs.
              constexpr auto tolerance = 4. * std::numeric_limits<float>::epsilon();
              if (std::abs(ecs::arc(entry.delta.angle - old->delta.angle)) <= tolerance)
                value.omega = entry.delta.angle;
              if (std::abs(entry.delta.sx - old->delta.sx) <= tolerance) value.ratio_x = entry.delta.sx;
              if (std::abs(entry.delta.sy - old->delta.sy) <= tolerance) value.ratio_y = entry.delta.sy;
            }
          }
          if (pose.role != ecs::TrackRole::player && pose.role != ecs::TrackRole::item)
            value.tangents(pose.from - last.center);
        }
      } else {
        auto const& first = tracks[history.entries[history.index[hash] - 1].track].pose;
        if (
          pose.role == first.role
          && !pose.hold
          && !first.hold
          && pose.from.x == first.from.x
          && pose.from.y == first.from.y
        )
          value = first;
      }
    }
    tracks.push_back({value, instance, count});
  }

  [[nodiscard]] auto project(double u) noexcept -> bool;
};

struct RenderSession: engine::preload::Residency {
  PivotSource pivot_source;

 private:
  RenderHooks hooks_;

  auto release_resource(engine::status result) -> void {
    if (!result && hooks_.failure) hooks_.failure("Invalid GPU resource retirement");
  }

  auto checked(auto r, std::source_location where = std::source_location::current()) ->
    typename decltype(r)::value_type {
    if (!r) {
      if (hooks_.failure)
        hooks_.failure(
          std::format(
            "GPU resource allocation failed at {}:{} error={}",
            where.function_name(),
            where.line(),
            std::to_underlying(r.error())
          )
        );
      return {};
    }
    return *r;
  }

  using backend_kind = engine::presentation::Backend;
  engine::presentation::Output          local_;
  engine::presentation::Output*         device_owner_ = &local_;
  std::vector<gfx::RenderFrame>         batches_;
  std::vector<std::vector<gfx::Draw2d>> spare_, returned_;

  auto recycle(gfx::RenderFrame& batch) -> void {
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
    bool                      mip{};
  };

  std::vector<PendingImage>        pending_;
  std::vector<gfx::SpriteInstance> instances_;
  gfx::ScratchArena                arena_;
  int                              scene_{-1};

  struct Snapshot {
    unsigned                width, height;
    gfx::RenderTargetHandle target;
    gfx::pixel_format       format{};
  };

  gfx::pixel_format               canvas_format_{};
  gfx::RenderTargetHandle         text_layer_{};
  std::optional<gfx::PresentPass> last_present_;
  auto                            capture_draws(gfx::RenderFrame& src, bool tail) -> void;
  auto                            compose_text() -> void;

  struct Replica {
    gfx::RenderTargetHandle logical{}, private_target{}, history{};
    gfx::RenderTargetDesc   desc{};
    gfx::TextureHandle      original{}, replacement{};
    std::size_t             version{};
    bool                    seed{};
  };

  std::vector<Replica>  replicas_;
  std::size_t           active_replicas_{};
  std::vector<Snapshot> scratch_;
  unsigned long long    snapshots_{};
  auto                  scratch_for(gfx::RenderTargetHandle target) -> gfx::RenderTargetHandle;
  auto                  release_scratch() noexcept -> void;

  auto with_renderer(auto&& fn) -> decltype(auto) { return device_owner_->visit(std::forward<decltype(fn)>(fn)); }

 public:
  explicit RenderSession(RenderHooks const& hooks): hooks_(hooks) {}

  RenderSession(RenderSession const&)                    = delete;
  auto operator=(RenderSession const&) -> RenderSession& = delete;

  auto bind(engine::presentation::Output& owner) -> void { device_owner_ = &owner; }

  ~RenderSession() {
    release_scratch();
    epoch_.advance();
    finish_retirements();
  }

  BackendRequest request;

  auto active() const -> bool { return device_owner_->active(); }

  [[nodiscard]] auto active_scale() const noexcept -> float { return current == canvas ? scale : offscreen_scale; }

  [[nodiscard]] auto scaled_canvas() const noexcept -> bool {
    return !gfx::uses_logical_canvas(present.filter) && active_scale() > 1.f;
  }

  bool   extra_slot{};
  double interpolation_alpha{};

  [[nodiscard]] auto interpolation_active() const noexcept -> bool { return present.high_refresh && extra_slot; }

  DrawSnapshot       preview;
  [[nodiscard]] auto try_present_extra(
    std::uint64_t            tick,
    std::uint64_t            epoch,
    double                   u,
    std::chrono::nanoseconds remaining,
    ExtraBudget              budget,
    bool                     base = false
  ) -> bool;
  [[nodiscard]] auto repeat_present() -> bool;

  [[nodiscard]] auto subpixel_rendering() const noexcept -> bool { return present.subpixel && scaled_canvas(); }

  [[nodiscard]] auto snap_centers() const noexcept -> bool { return !present.subpixel && scaled_canvas(); }

  auto preload(std::span<std::shared_ptr<GpuImage> const> items) -> bool {
    return active() && static_cast<bool>(with_renderer([&](auto& gpu) { return upload(gpu, items); }));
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

  auto resume_warmup() -> void { warm_requested_ = warmup.has_work(); }

  auto begin_slack() -> void {
    if (!active()) return;
    begin_maintenance(with_renderer([](auto& gpu) { return gpu.retirement_backlog(); }));
    resume_warmup();
    uploaded_batch_ = false;
    while (slack_step(0)) {}
  }

  bool          uploaded_batch_{};
  std::uint64_t upload_estimate_{1'000'000};

  auto slack_step(std::uint64_t remaining) -> bool {
    retirement.slack_ns = remaining;
    if (pacer.plan_budget(remaining).target_steps && drain_retired_step()) {
      pacer.on_step_done(retirement.last_ns);
      return true;
    }
    if (!warm_requested_ || uploaded_batch_ || remaining < upload_estimate_ + 500'000) return false;
    uploaded_batch_  = true;
    auto const start = std::chrono::steady_clock::now();
    with_renderer([&](auto& gpu) { static_cast<void>(consume(gpu, atlas, 4)); });
    auto const elapsed =
      std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
    upload_estimate_ = std::ranges::clamp(
      (upload_estimate_ * 3 + static_cast<std::uint64_t>(elapsed)) / 4, std::uint64_t{250'000}, std::uint64_t{4'000'000}
    );
    resume_warmup();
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
    if (!retirement.pending) pacer.on_frame_begin({});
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
    if (!slot.consume()) return;
    if (!with_renderer([](auto& r) { return r.wait_for_frame(); })) failed = true;
  }

  engine::overlay::Overlay* overlay{};

  auto present_frame() -> engine::status {
    if (overlay && overlay->visible()) {
      auto result = overlay->render(
        *device_owner_,
        static_cast<int>(device.width),
        static_cast<int>(device.height),
        dpi,
        output,
        gfx::resolve_hdr(present.hdr, with_renderer([](auto& gpu) { return gpu.telemetry().display_hdr; })).ui_nits
      );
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
  std::array<int, 3>      object_filters{-1, -1, -1};
  static auto             display_quad(math::Mat4 const& matrix, math::Vec2 extent) -> std::array<gfx::Vertex2d, 4>;
  bool                    antialias{}, canvas_antialias{};
  auto                    transform_canvas(math::Mat4 const& matrix, bool effect = false) -> void;
  gfx::ShaderBinding      binding;
  math::Mat4              world = math::identity(), view = world, projection = world;
  gfx::blend_profile      profile{gfx::blend_profile::ph3_legacy};
  Light                   light;
  Material                material{};
  Viewport                viewport{};
  bool                    lighting{}, specular{}, depth{}, write_depth{};
  unsigned                filter{}, shade{}, fill{}, blend{}, cull{};
  gfx::alpha_compare      comparison{gfx::alpha_compare::greater};
  unsigned                queued_draws{};
  unsigned long long      passes{};

  // The draw callback consumes its span synchronously before the next part.
  std::vector<LitVertex> lit_scratch;

  [[nodiscard]] auto mesh_vertices(std::size_t count) -> std::span<LitVertex> {
    lit_scratch.resize(count);
    return lit_scratch;
  }

  auto text_scale() const noexcept -> float {
    if (!gfx::uses_logical_canvas(present.filter) || !present.separate_text || width <= 0 || height <= 0) return 1.f;
    float const fit = std::ranges::min(
      static_cast<float>(device.width) / static_cast<float>(width),
      static_cast<float>(device.height) / static_cast<float>(height)
    );
    return std::ranges::max(1.f, present.filter == gfx::present_filter::integer_nearest ? std::floor(fit) : fit);
  }

  auto raster_scale() const -> float {
    if (!present.separate_text && gfx::uses_logical_canvas(present.filter)) return 1.f;
    return std::ranges::max({1.f, dpi, scale, text_scale()});
  }

  template<class Point>
  [[nodiscard]] auto display_position(Point p) const noexcept -> Point {
    if (snap_centers()) {
      p.x = std::trunc(p.x);
      p.y = std::trunc(p.y);
    }
    return p;
  }

  float                    threshold{-1}, scale{1}, offscreen_scale{1}, dpi{1};
  int                      width{}, height{};
  gfx::FogParams           fog{};
  engine::text::GlyphAtlas atlas{2048};
  gfx::TextureHandle       glyph_map{};
  unsigned long long       draws{}, meshes{}, shaders{}, letters{}, targets{}, fonts{}, frames{}, recoveries{};
  bool                     failed{};
  auto                     start() -> bool;
  auto                     resize(unsigned w, unsigned h, bool refresh = false) -> void;
  auto                     resolve(std::shared_ptr<GpuImage> const& image, bool mip = false) -> gfx::TextureHandle;
  auto                     resolve(std::shared_ptr<GpuEffect> const& effect) -> gfx::ShaderHandle;
  auto                     pass(bool clearing = true) -> gfx::RenderPass&;
  auto                     area(gfx::Region rect) const -> gfx::Region;
  auto                     flush() -> void;
  auto                     collect() -> void;
  std::size_t              queued_bytes{};
  GpuImage const*          last_image{};
  bool                     adjacent_sprite{};

  auto break_sprites() -> void { adjacent_sprite = false; }

  auto        submit_vertices(VertexStream stream, std::shared_ptr<GpuImage> const& owner) -> void;
  auto        readback(gfx::RenderTargetHandle handle, image::Image& image, std::optional<gfx::Region> rect) -> bool;
  static auto save_bitmap(std::string const& path, image::Image const& image) -> bool;
  static auto save_image(std::string const& path, image::Image const& image, int format) -> bool;
  auto        report_capture(image::Image const& image, std::string& report) -> bool;
};
}  // namespace engine::session

// --- merged from engine/session/scene.cppm ---

export namespace engine::session {
[[nodiscard]] constexpr auto set_color_a(PackedColor color, int value) noexcept -> PackedColor {
  return (color & ~(PackedColor{255} << 24u)) | (static_cast<PackedColor>(std::ranges::clamp(value, 0, 255)) << 24u);
}

[[nodiscard]] constexpr auto get_color_a(PackedColor color) noexcept -> std::uint8_t {
  return static_cast<std::uint8_t>(color >> 24u);
}

[[nodiscard]] constexpr auto set_color_r(PackedColor color, int value) noexcept -> PackedColor {
  return (color & ~(PackedColor{255} << 16u)) | (static_cast<PackedColor>(std::ranges::clamp(value, 0, 255)) << 16u);
}

[[nodiscard]] constexpr auto get_color_r(PackedColor color) noexcept -> std::uint8_t {
  return static_cast<std::uint8_t>(color >> 16u);
}

[[nodiscard]] constexpr auto set_color_g(PackedColor color, int value) noexcept -> PackedColor {
  return (color & ~(PackedColor{255} << 8u)) | (static_cast<PackedColor>(std::ranges::clamp(value, 0, 255)) << 8u);
}

[[nodiscard]] constexpr auto get_color_g(PackedColor color) noexcept -> std::uint8_t {
  return static_cast<std::uint8_t>(color >> 8u);
}

[[nodiscard]] constexpr auto set_color_b(PackedColor color, int value) noexcept -> PackedColor {
  return (color & ~(PackedColor{255} << 0u)) | (static_cast<PackedColor>(std::ranges::clamp(value, 0, 255)) << 0u);
}

[[nodiscard]] constexpr auto get_color_b(PackedColor color) noexcept -> std::uint8_t {
  return static_cast<std::uint8_t>(color >> 0u);
}

struct Extent {
  int width{}, height{};
};

struct VertexAlpha {
  int index{}, alpha{};
};

struct VertexColor {
  int         index{};
  PackedColor color{};
};

[[nodiscard]] auto white_vertex() noexcept -> TransformedVertex;
auto               set_rgb(std::span<TransformedVertex> vertices, int r, int g, int b) -> void;
auto set_uv_rect(std::span<TransformedVertex> vertices, double l, double t, double r, double b, float w, float h)
  -> void;
auto set_xy_rect(std::span<TransformedVertex> vertices, double l, double t, double r, double b) -> void;
auto center_rect(
  std::span<TransformedVertex> vertices,
  Extent                       size,
  preload::GpuImage const*     image   = nullptr,
  PivotSource*                 scratch = nullptr
) -> std::array<float, 2>;

template<class TextureRef, class ShaderRef>
struct SpriteRowView {
  using Columns = world::SpriteColumns<math::Vec3, TransformedVertex, TextureRef, ShaderRef>;
  Columns& cols;
  unsigned row;

  static auto white_vertex() noexcept -> TransformedVertex { return session::white_vertex(); }

  auto vertices() const { return cols.vertices(row); }

  auto vertex_count() const -> int { return cols.vertex_count[row]; }

  auto set_vertex_count(int count) -> void {
    if (count < 0) return;
    cols.flags[row].pivot_offset = {};
    cols.vertex_count[row]       = count;
    cols.extra[row].resize(count > 4 ? static_cast<unsigned>(count) : 0u);
    std::ranges::fill(vertices(), white_vertex());
  }

  auto set_primitive_type(int type) -> void { cols.primitive[row] = type; }

  auto set_vertex_position(int i, float x, float y, float z = 1.f) -> void {
    if (auto span = vertices(); static_cast<unsigned>(i) < span.size()) {
      cols.flags[row].pivot_offset               = {};
      span[static_cast<std::size_t>(i)].position = {x - .5f, y - .5f, z, 1};
    }
  }

  auto vertex_position(int i) const -> math::Vec3 {
    if (static_cast<unsigned>(i) >= vertices().size()) return {0, 0, 0};
    auto p = vertices()[static_cast<std::size_t>(i)].position;
    return {p.x + .5f, p.y + .5f, 0};
  }

  auto set_vertex_uv(int i, float u, float v) -> void {
    if (auto span = vertices(); static_cast<unsigned>(i) < span.size())
      span[static_cast<std::size_t>(i)].texcoord = {u, v};
  }

  auto set_vertex_color(int i, int r, int g, int b) -> void {
    if (auto span = vertices(); static_cast<unsigned>(i) < span.size())
      set_rgb(span.subspan(static_cast<std::size_t>(i), 1), r, g, b);
  }

  auto set_vertex_alpha(VertexAlpha input) -> void {
    auto const [index, alpha] = input;
    if (auto span = vertices(); static_cast<unsigned>(index) < span.size()) {
      auto& v = span[static_cast<std::size_t>(index)].diffuse_color;
      v       = set_color_a(v, alpha);
    }
  }

  auto set_alpha(int a) -> void {
    for (auto& v: vertices()) v.diffuse_color = set_color_a(v.diffuse_color, a);
  }

  auto set_color(int r, int g, int b) -> void { set_rgb(vertices(), r, g, b); }

  auto set_source_rect(double l, double t, double r, double b, float w, float h) -> void {
    set_uv_rect(vertices(), l, t, r, b, w, h);
  }

  auto set_dest_rect(double l, double t, double r, double b) -> void {
    cols.flags[row].pivot_offset = {};
    set_xy_rect(vertices(), l, t, r, b);
  }

  auto set_dest_center(int width, int height, preload::GpuImage const* image = nullptr, PivotSource* scratch = nullptr)
    -> void {
    cols.flags[row].pivot_offset = center_rect(vertices(), {width, height}, image, scratch);
  }
};

template<class ShaderRef>
class SceneBuckets {
  std::vector<std::vector<unsigned>> buckets_;
  std::vector<ShaderRef>             shaders_;

 public:
  bool        fog_enabled_{};
  PackedColor fog_color_{0xffffffffu};
  float       fog_start_{}, fog_end_{};

  explicit SceneBuckets(std::size_t n = 101): buckets_(n), shaders_(n) {}

  auto resize(std::size_t n) -> void {
    buckets_.resize(n);
    shaders_.resize(n);
  }

  auto size() const noexcept -> std::size_t { return buckets_.size(); }

  auto clear_buckets() -> void {
    for (auto& ids: buckets_) ids.clear();
  }

  auto push(int priority, unsigned id) -> void {
    if (static_cast<unsigned>(priority) < size()) buckets_[static_cast<std::size_t>(priority)].push_back(id);
  }

  auto& bucket(std::size_t i) { return buckets_[i]; }

  auto const& buckets() const { return buckets_; }

  auto set_shader_indices(ShaderRef shader, int first, int last) -> void {
    if (first < 0 || last < first || std::cmp_greater_equal(first, size())) return;
    auto const limit{std::ranges::min(static_cast<std::size_t>(last) + 1, size())};
    std::ranges::fill(shaders_.begin() + first, shaders_.begin() + static_cast<std::ptrdiff_t>(limit), shader);
  }

  auto set_shader_range(ShaderRef shader, double min_p, double max_p, bool sx = false) -> void {
    if (!size() || !std::isfinite(min_p) || !std::isfinite(max_p)) return;
    if (min_p < 0 || max_p < min_p) return;
    if (sx) {
      auto const count{static_cast<double>(size())};
      if (min_p >= 1) return;
      return set_shader_indices(
        shader, static_cast<int>(min_p * count), static_cast<int>(std::ranges::min(1., max_p) * count)
      );
    }
    auto const last = static_cast<double>(size() - 1);
    auto const lo = std::trunc(min_p * last + .5), hi = std::trunc(max_p * last + .5);
    if (lo < 0 || lo > last || hi < lo) return;
    std::ranges::fill(
      shaders_.begin() + static_cast<std::ptrdiff_t>(lo),
      shaders_.begin() + static_cast<std::ptrdiff_t>(std::ranges::min(hi, last)) + 1,
      shader
    );
  }

  auto reset_shader_range(double min_p, double max_p) -> void { set_shader_range({}, min_p, max_p); }

  auto reset_all_shaders() -> void { std::ranges::fill(shaders_, ShaderRef{}); }

  auto shader_at(int priority) const -> ShaderRef {
    return static_cast<unsigned>(priority) < size() ? shaders_[static_cast<std::size_t>(priority)] : ShaderRef{};
  }

  auto set_fog(bool enabled, PackedColor color, math::Vec2 range) -> void {
    fog_enabled_ = enabled;
    fog_color_   = color;
    fog_start_   = range.x;
    fog_end_     = range.y;
  }
};

template<class LegacyRef, class TextureRef, class ShaderRef>
class ScenePool {
 public:
  using View    = SpriteRowView<TextureRef, ShaderRef>;
  using Columns = typename View::Columns;
  using Draw    = world::DrawColumns<math::Vec3, ShaderRef>;
  world::SlotTable                                                                    world_;
  std::vector<LegacyRef>                                                              legacy_;
  world::ObjPropStore<script::ScriptValue>                                            properties_;
  std::unordered_map<unsigned, std::unordered_map<std::int64_t, script::ScriptValue>> integer_properties;
  std::vector<unsigned>                                                               props_;
  Columns                                                                             sprites_;
  world::ItemColumns<math::Vec3, ShaderRef>                                           items_;
  world::ShotColumns<math::Vec3, ShaderRef>                                           shots_;
  SceneBuckets<ShaderRef>                                                             buckets_;
  std::int64_t                                                                        total_object_create_count_{};
  int                                                                                 limit_;
  using Expansion = void                                                              (*)(int, int);
  Expansion                                                                           expanded{};

  explicit ScenePool(int initial = 65536): limit_(std::ranges::max(initial, 1)) {}

  auto grow(std::size_t n) -> void {
    world_.grow(n);
    legacy_.resize(world_.capacity());
    props_.resize(world_.capacity());
  }

  auto set_limit(int n) -> void {
    if (n > 0) {
      limit_ = n;
      if (world_.capacity()) grow(static_cast<std::size_t>(n));
    }
  }

  auto ensure_space() -> void {
    if (!world_.capacity()) grow(static_cast<std::size_t>(limit_));
    if (world_.unused() <= world_.capacity() / 2) {
      int old = limit_;
      set_limit(old + std::ranges::max(1, old / 2));
      if (expanded) expanded(old, limit_);
    }
  }

  auto add_sprite(std::int64_t owner, int blend = 1, int primitive = 5) -> unsigned {
    return add_sprite(owner, blend, primitive, [](unsigned) {});
  }

  auto add_sprite(std::int64_t owner, int blend, int primitive, auto detach) -> unsigned {
    ensure_space();
    auto id = world_.insert(world::Kind::sprite);
    detach(id);
    legacy_[id] = LegacyRef{};
    world_.relocate(id, sprites_.append({id, owner, blend, primitive, white_vertex()}));
    world_.activate(id, false);
    ++total_object_create_count_;
    return id;
  }

  auto add_legacy(LegacyRef const& object) -> unsigned {
    ensure_space();
    auto id     = world_.insert();
    legacy_[id] = object;
    ++total_object_create_count_;
    return id;
  }

  auto view(unsigned id) -> View { return {sprites_, world_.row(id)}; }

  auto exists(unsigned id) const -> bool { return world_.kind(id) != world::Kind::vacant; }

  auto draw_data(world::Slot slot) -> Draw& {
    return slot.kind() == world::Kind::shot ? static_cast<Draw&>(shots_) : static_cast<Draw&>(items_);
  }

  auto activate(unsigned id, bool active, bool ticks = true) -> void {
    auto slot = world_.resolve(id);
    if (slot.kind() == world::Kind::vacant) return;
    if (slot.body()) {
      if (std::exchange(draw_data(slot).flags[slot.row].active, active) == active) return;
    } else if (slot.kind() == world::Kind::sprite) {
      if (static_cast<bool>(std::exchange(sprites_.active[slot.row], active)) == active) return;
      ticks = false;
    }
    if (active) world_.activate(id, ticks);
    else world_.suspend(id);
  }

  auto valid_ids() const -> std::vector<int> {
    std::vector<int> ids;
    for (unsigned i = 0; i < world_.capacity(); ++i)
      if (exists(i)) ids.push_back(static_cast<int>(i));
    return ids;
  }

  auto delete_by_script_id(std::int64_t owner, auto legacy_owner, auto remove) -> void {
    for (unsigned id = 0; id < world_.capacity(); ++id) {
      auto slot = world_.resolve(id);
      if (slot.kind() == world::Kind::vacant) continue;
      auto script_id = slot.kind() == world::Kind::sprite ? sprites_.owner[slot.row]
                     : slot.body()                        ? draw_data(slot).owner[slot.row]
                                                          : legacy_owner(legacy_[id]);
      if (script_id == owner) remove(id);
    }
  }

  auto erase_columns(unsigned id) -> void {
    if (world_.kind(id) == world::Kind::sprite) sprites_.erase(world_.row(id));
    integer_properties.erase(id);
    properties_.release(props_[id]);
    if (world_.erase(id)) world_.recycle(id);
  }

  auto compact(auto release) -> void {
    world_.compact([&](unsigned id) {
      if (!release(legacy_[id])) world_.recycle(id);
    });
    sprites_.compact(world_);
  }

  auto reset_columns() -> void {
    shots_   = {};
    items_   = {};
    sprites_ = {};
    integer_properties.clear();
    properties_ = {};
    props_.assign(world_.capacity(), 0);
    buckets_.clear_buckets();
    world_.clear();
    legacy_.resize(world_.capacity());
  }

  auto prepare(auto visible, auto priority) -> std::optional<double> {
    buckets_.clear_buckets();
    for (std::size_t i = 0; i < world_.size(); ++i) {
      auto id   = world_.ordered(i);
      auto slot = world_.resolve(id);
      if (slot.kind() == world::Kind::vacant) continue;
      auto row    = slot.row;
      bool sprite = slot.kind() == world::Kind::sprite;
      if (!(sprite ? sprites_.visible[row] : slot.body() ? draw_data(slot).flags[row].visible : visible(legacy_[id])))
        continue;
      double pri = sprite      ? sprites_.priority[row]
                 : slot.body() ? draw_data(slot).priority[row]
                               : priority(legacy_[id]);
      if (!(pri >= 0 && pri <= 1)) return pri;
      if (!slot.body() && buckets_.size())
        buckets_.push(static_cast<int>(std::trunc(pri * static_cast<double>(buckets_.size() - 1) + .5)), id);
    }
    return {};
  }
};
}  // namespace engine::session

// --- merged from engine/session/render_object.cppm ---

export namespace engine::session {
class Matrices {
  std::vector<math::Mat4> bones_;

 public:
  auto set_size(int size) -> void;

  [[nodiscard]] auto get_size() const noexcept -> int { return static_cast<int>(bones_.size()); }

  auto               set_matrix(int index, math::Mat4 const& value) noexcept -> void;
  [[nodiscard]] auto get_matrix(int index) const noexcept -> math::Mat4;
  [[nodiscard]] auto palette(math::Mat4 const& world) const -> std::vector<math::Mat4>;
};

struct Blend {
  int          slot{};
  std::uint8_t bone{};
  float        weight{};
};

template<std::size_t N>
struct BlendVertex {
  static_assert(N == 2 || N == 4);
  math::Vec3               position{};
  std::array<float, N - 1> weights{};
  std::uint32_t            indices{};
  math::Vec3               normal{};
  math::Vec2               texcoord{};
};

struct SkinBatch {
  std::vector<graphics::SkinVertex> vertices;
  std::vector<std::uint16_t>        indices;
  [[nodiscard]] auto                valid() const noexcept -> bool;
};

template<std::size_t N>
class SkinBuffer {
  std::vector<BlendVertex<N>> source_;

 public:
  auto resize(int size) -> void { source_.assign(size > 0 ? static_cast<std::size_t>(size) : 0, BlendVertex<N>{}); }

  [[nodiscard]] auto size() const noexcept -> int { return static_cast<int>(source_.size()); }

  [[nodiscard]] auto vertex(int i) noexcept -> BlendVertex<N>* {
    return i >= 0 && i < size() ? &source_[static_cast<unsigned>(i)] : nullptr;
  }

  auto set(int i, BlendVertex<N> const& value) -> void {
    if (auto* v = vertex(i)) *v = value;
  }

  auto position(int i, math::Vec3 p) -> void {
    if (auto* v = vertex(i)) v->position = {p.x - 0.5f, p.y - 0.5f, p.z};
  }

  auto normal(int i, math::Vec3 n) -> void {
    if (auto* v = vertex(i)) v->normal = n;
  }

  auto uv(int i, math::Vec2 p) -> void {
    if (auto* v = vertex(i)) v->texcoord = p;
  }

  auto blend(int i, Blend b) -> void {
    auto* v = vertex(i);
    if (!v || b.slot < 0 || std::cmp_greater_equal(b.slot, N)) return;
    auto shift = 8u * static_cast<unsigned>(b.slot);
    v->indices = (v->indices & ~(255u << shift)) | (std::uint32_t{b.bone} << shift);
    if (std::cmp_less(b.slot, N - 1)) v->weights[static_cast<unsigned>(b.slot)] = b.weight;
  }

  [[nodiscard]] auto center() const noexcept -> math::Vec3 {
    if (source_.empty()) return {};
    double x{}, y{}, z{};
    for (auto const& v: source_) {
      x += v.position.x;
      y += v.position.y;
      z += v.position.z;
    }
    auto count = static_cast<double>(source_.size());
    return {static_cast<float>(x / count), static_cast<float>(y / count), static_cast<float>(z / count)};
  }

  auto expand(SkinBatch& batch) const -> void {
    batch.vertices.clear();
    batch.vertices.reserve(source_.size());
    for (auto const& v: source_) {
      std::array<float, 4> weights{}, bones{};
      float                rest = 1;
      for (std::size_t j = 0; j < N; ++j) {
        bones[j] = static_cast<float>((v.indices >> (8 * j)) & 255);
        if (j < N - 1) {
          weights[j] = v.weights[j];
          rest      -= weights[j];
        }
      }
      weights[N - 1] = rest;
      batch.vertices.emplace_back(
        v.position, std::bit_cast<math::Vec4>(weights), std::bit_cast<math::Vec4>(bones), v.normal, v.texcoord
      );
    }
  }
};

template<class Block>
class RenderQueue {
  std::vector<Block> opaque_, translucent_;

 public:
  auto add(Block const& block, bool translucent) -> void { (translucent ? translucent_ : opaque_).push_back(block); }

  auto render(auto depth_write, auto calculate, auto depth, auto draw) -> void {
    depth_write(true);
    for (auto& item: opaque_) draw(item);
    depth_write(false);
    for (auto& item: translucent_) calculate(item);
    // Preserve the original comb gaps, including ties after non-adjacent swaps.
    auto& items = translucent_;
    auto  gap   = items.size();
    bool  swapped{};
    do {
      gap = std::ranges::max(1uz, (gap / 13) * 10 + ((gap % 13) * 10 + 3) / 13);
      if (gap == 9 || gap == 10) gap = 11;
      swapped = false;
      for (auto j = gap; j < items.size(); ++j)
        if (depth(items[j]) > depth(items[j - gap])) {
          std::ranges::swap(items[j - gap], items[j]);
          swapped = true;
        }
    } while (gap > 1 || swapped);
    for (auto& item: items) draw(item);
    opaque_.clear();
    items.clear();
  }
};
enum class FadeDirection : std::uint8_t { out, in };

class Fade {
  double alpha_{}, delta_{};

 public:
  auto start(int frames, FadeDirection direction = FadeDirection::out) noexcept -> void;

  [[nodiscard]] auto ended() const noexcept -> bool { return delta_ > 0 ? alpha_ >= 255 : alpha_ <= 0; }

  [[nodiscard]] auto alpha() const noexcept -> int { return static_cast<int>(alpha_); }

  [[nodiscard]] auto step() noexcept -> int;
};

struct Opacity {
  double scale{};
};

struct Hsv {
  int hue{}, saturation{}, value{};
};

[[nodiscard]] auto hsv(PackedColor color, Hsv value) noexcept -> PackedColor;
[[nodiscard]] auto fade_color(PackedColor color, Opacity opacity) noexcept -> PackedColor;
[[nodiscard]] auto tint(ColorValue base, PackedColor color) noexcept -> ColorValue;
[[nodiscard]] auto tint(Material base, PackedColor color) noexcept -> Material;
[[nodiscard]] auto lit_color(ColorValue base, ColorValue light, PackedColor tint) noexcept -> ColorValue;
[[nodiscard]] auto transform_point(math::Vec4 p, math::Mat4 const& transform) noexcept -> math::Vec4;
[[nodiscard]] auto inside(math::Vec2 point, std::span<math::Vec2 const> polygon) noexcept -> bool;

struct Ray {
  math::Vec3 start{}, end{};
};

using Triangle = std::array<math::Vec3, 3>;
[[nodiscard]] auto crossing(Ray line, Triangle const& vertices) noexcept -> std::optional<math::Vec3>;

struct MeshPart {
  int                       material{-1};
  std::vector<NormalVertex> vertices;
};

struct MeshSurface {
  std::string name, path;
  Material    material{};
};

struct MeshObjects {
  std::vector<MeshPart>    parts;
  std::vector<MeshSurface> materials;
};

[[nodiscard]] auto metasequoia(std::span<std::byte const> bytes, std::string_view directory)
  -> std::optional<MeshObjects>;
auto triangles(
  int                                           count,
  engine::FunctionRef<NormalVertex const*(int)> vertex,
  engine::FunctionRef<void(Triangle const&)>    add
) -> void;
}  // namespace engine::session

// --- merged from engine/session/geometry.cppm ---

export namespace engine::session {
struct Rect {
  double left{}, top{}, right{}, bottom{};
};

struct Camera3D {
  math::Vec3         pos_{}, look_at{};
  bool               look_at_mode{}, sx{};
  float              radius_{500}, angle_azimuth_{15}, angle_elevation_{45};
  math::Mat4         mat_projection_{};
  float              yaw_{}, pitch_{}, roll_{};
  double             clip_near_{10}, clip_far_{2000};
  Extent             screen{};
  auto               reset() noexcept -> void;
  [[nodiscard]] auto position() const -> math::Vec3;
  [[nodiscard]] auto view() const -> math::Mat4;
  auto               set_projection(float width, float height, float near_z, float far_z) -> void;
  [[nodiscard]] auto project(math::Vec3 pos) const -> math::Vec2;
  [[nodiscard]] static auto
  world_to_screen(math::Vec3 pos, Extent screen, math::Mat4 const& view, math::Mat4 const& projection, bool sx = false)
    -> math::Vec2;
};

struct Camera2D {
  bool       sx{};
  bool       b_enable_{};
  math::Vec2 pos_{400, 300};
  double     ratio_x_{1}, ratio_y_{1}, angle_z_{};
  Viewport   clip{};
  auto       reset(Extent size, std::optional<math::Vec2> focus = {}) -> void;
  [[nodiscard]] static auto
  left_top(math::Vec2 focus, double ratio_x, double ratio_y, Viewport clip, bool subpixel = false) -> math::Vec2;

  [[nodiscard]] auto origin(bool subpixel = false) const -> math::Vec2 {
    return left_top(pos_, ratio_x_, ratio_y_, clip, subpixel);
  }

  [[nodiscard]] auto matrix(bool subpixel = false) const -> math::Mat4;
};

struct Transform3D {
  math::Vec3         position_{}, angle_{}, scale_{1, 1, 1};
  math::Mat4         mat_relative_{math::identity()};
  [[nodiscard]] auto changed() const noexcept -> bool;
  [[nodiscard]] auto local(math::Mat4 const* billboard = nullptr) const -> math::Mat4;
  [[nodiscard]] auto calculate_world_matrix(math::Vec2 camera_origin = {}, bool permit_camera = false) const
    -> math::Mat4;
  [[nodiscard]] auto screen_matrix(RenderSession const& session, math::Mat4 const* camera) const -> math::Mat4;
  static auto        coordinate_matrices(RenderSession& session) -> void;
};

[[nodiscard]] auto primitive_count(Primitive type, int vertices) noexcept -> int;
auto               submit(RenderSession& session, VertexStream stream, std::shared_ptr<GpuImage> const& image) -> void;
[[nodiscard]] auto pack_argb(int a, int r, int g, int b) noexcept -> PackedColor;
[[nodiscard]] auto replace_rgb(PackedColor color, int r, int g, int b) noexcept -> PackedColor;
[[nodiscard]] auto replace_alpha(PackedColor color, int alpha) noexcept -> PackedColor;
[[nodiscard]] auto pivot_offset(preload::GpuImage const* image, Rect src, PivotSource* scratch = nullptr)
  -> std::array<float, 2>;
[[nodiscard]] auto centered(Rect src) noexcept -> Rect;

template<class V>
struct VertexStorage {
  std::array<V, 4> quad;
  std::vector<V>   extra;
  std::size_t      count{};

  auto resize(std::size_t n) -> std::span<V> {
    count = n;
    if (n > 4) extra.resize(n);
    return vertices();
  }

  auto vertices() -> std::span<V> { return count > 4 ? std::span(extra).first(count) : std::span(quad).first(count); }
};

template<class V>
struct PrimitiveBuffer: VertexStorage<V> {
  std::array<float, 2>       pivot_offset{};
  std::vector<std::uint16_t> indices;

  auto set_vertex_count(int n) -> void {
    if (n < 0) return;
    pivot_offset = {};
    auto dest    = this->resize(static_cast<std::size_t>(n));
    for (auto& v: dest) {
      v.position = {};
      v.texcoord = {};
      if constexpr (std::same_as<V, NormalVertex>) v.normal = {};
      else v.diffuse_color = 0xffffffffu;
    }
  }

  auto vertex_count() const noexcept -> int { return static_cast<int>(this->count); }

  auto vertex(int i) -> V* {
    return static_cast<unsigned>(i) < this->count ? &this->vertices()[static_cast<unsigned>(i)] : nullptr;
  }

  auto set_vertex(int i, V const& v) -> void {
    if (auto* p = vertex(i)) {
      pivot_offset = {};
      *p           = v;
    }
  }

  auto set_vertex_position(int i, math::Vec4 coordinates) -> void {
    auto const [x, y, z, w] = coordinates;
    if (auto* p = vertex(i)) {
      pivot_offset = {};
      if constexpr (std::same_as<V, TransformedVertex>) p->position = {x - .5f, y - .5f, z, w};
      else p->position = {x - .5f, y - .5f, z};
    }
  }

  auto set_vertex_uv(int i, math::Vec2 uv) -> void {
    if (auto* p = vertex(i)) p->texcoord = uv;
  }

  auto set_vertex_color(VertexColor input) -> void {
    if (auto* p = vertex(input.index)) p->diffuse_color = input.color;
  }

  auto set_vertex_alpha(VertexAlpha input) -> void {
    auto const [index, alpha] = input;
    if (auto* p = vertex(index)) p->diffuse_color = replace_alpha(p->diffuse_color, alpha);
  }

  auto set_rgb(PackedColor value) -> void {
    for (auto& v: this->vertices()) v.diffuse_color = (v.diffuse_color & 0xff000000u) | (value & 0xffffffu);
  }

  auto set_alpha(int a) -> void {
    for (auto& v: this->vertices()) v.diffuse_color = replace_alpha(v.diffuse_color, a);
  }

  // TLX traverses rows, LX traverses columns. Position and UV must use the same corner.
  static auto corner(Rect rect, int i) -> math::Vec2 {
    constexpr bool flat = std::same_as<V, TransformedVertex>;
    return {
      static_cast<float>((flat ? i % 2 != 0 : i >= 2) ? rect.right : rect.left),
      static_cast<float>((flat ? i >= 2 : i % 2 != 0) ? rect.bottom : rect.top)
    };
  }

  auto set_source_rect(Rect rect, Extent size) -> void {
    if (size.width <= 0 || size.height <= 0) return;
    for (int i = 0; i < 4; ++i) {
      auto p = corner(rect, i);
      set_vertex_uv(i, {p.x / static_cast<float>(size.width), p.y / static_cast<float>(size.height)});
    }
  }

  auto set_dest_rect(Rect rect) -> void {
    for (int i = 0; i < 4; ++i) {
      auto p = corner(rect, i);
      set_vertex_position(i, {p.x, p.y, std::same_as<V, TransformedVertex> ? 1.f : 0.f, 1.f});
    }
  }

  static constexpr int format = std::same_as<V, TransformedVertex> ? 0 : std::same_as<V, LitVertex> ? 1 : 2;

  auto stream(Primitive type, std::span<V const> data, bool sprite = false, bool linear = false) const -> VertexStream {
    return {
      type,
      primitive_count(type, static_cast<int>(indices.empty() ? data.size() : indices.size())),
      data.data(),
      indices,
      format,
      sprite,
      linear
    };
  }

  auto submit_to(RenderSession& session, Primitive type, std::shared_ptr<GpuImage> const& image, bool linear = false)
    -> void {
    submit(session, stream(type, this->vertices(), false, linear), image);
  }
};

struct Primitive2DBuffer: PrimitiveBuffer<TransformedVertex> {
  VertexStorage<TransformedVertex> transformed;
  auto set_dest_center(Extent size, preload::GpuImage const* image = nullptr, PivotSource* scratch = nullptr) -> void;
  [[nodiscard]] auto        dest_rect() -> Rect;
  [[nodiscard]] static auto expand(
    std::span<TransformedVertex const> input,
    VertexStorage<TransformedVertex>&  scratch,
    Transform3D const&                 transform,
    math::Mat4 const*                  camera,
    bool                               apply_local = true,
    bool                               subpixel    = false,
    std::array<float, 2>               pivot       = {}
  ) -> std::span<TransformedVertex const>;

  auto expand(Transform3D const& transform, math::Mat4 const* camera = nullptr, bool subpixel = false)
    -> std::span<TransformedVertex const> {
    return expand(vertices(), transformed, transform, camera, true, subpixel, pivot_offset);
  }
};

struct SpriteList2DBuffer: Primitive2DBuffer {
  Rect        source{}, destination{};
  PackedColor color{0xffffffffu};
  bool        closed{}, sx{};

  auto set_list_rect(Rect rect) -> void {
    pivot_offset = {};
    destination  = rect;
  }

  auto center_list(preload::GpuImage const* image = nullptr, PivotSource* scratch = nullptr) -> void {
    destination  = centered(source);
    pivot_offset = session::pivot_offset(image, source, scratch);
  }

  auto add_vertex(Extent size, Transform3D const& transform = {}, bool subpixel = false) -> void;
  auto close_vertex(Transform3D& transform) -> void;

  auto close_vertex() -> void {
    closed = true;
    if (sx) color = 0xffffffffu;
  }

  auto clear_vertex_count() -> void {
    count  = 0;
    closed = false;
  }

  auto expanded_list(Transform3D const& transform, math::Mat4 const* camera, bool subpixel = false)
    -> std::span<TransformedVertex const> {
    return Primitive2DBuffer::expand(vertices(), transformed, transform, camera, closed, subpixel);
  }
};

using LitPrimitive3D    = PrimitiveBuffer<LitVertex>;
using Primitive3DBuffer = LitPrimitive3D;

struct NormalPrimitive3D: PrimitiveBuffer<NormalVertex> {
  auto set_normal(int i, math::Vec3 normal) -> void {
    if (auto* v = vertex(i)) v->normal = normal;
  }
};

struct Sprite3DBuffer: LitPrimitive3D {
  [[nodiscard]] static auto world(Transform3D const& transform, math::Mat4 const* view) -> math::Mat4;
};

struct Trajectory3DBuffer {
  struct Segment {
    int        alpha{255};
    math::Vec3 first{}, second{};
  };

  Segment              initial{}, last{}, previous{};
  int                  decay{20}, subdivisions{8};
  PackedColor          color{0xffffffffu};
  std::vector<Segment> segments;

  auto set_initial_line(math::Vec3 first, math::Vec3 second) -> void { initial = {255, first, second}; }

  auto add_point(math::Mat4 const& matrix) -> void;
  auto advance() -> void;
  auto generate(LitPrimitive3D& out, int texture_width) const -> void;
};
}  // namespace engine::session

// --- merged from engine/runtime/texture.cppm ---

export namespace engine::runtime {
using ImageBytes = std::expected<std::vector<std::byte>, std::string_view>;
using LoadResult = std::expected<std::string, std::string>;

struct TextureEntry {
  struct Size {
    unsigned width{}, height{};
  };

  std::string                        name;
  std::shared_ptr<preload::GpuImage> image = std::make_unique<preload::GpuImage>();
  Size                               info{};
  mutable std::mutex                 mutex;
  mutable std::condition_variable    ready;

  bool                explicit_target{};
  preload::MipmapMode mipmap{};
  bool                pad_to_power{};
  std::atomic_bool    published{true};

  [[nodiscard]] auto loaded() const noexcept -> bool { return published.load(std::memory_order_acquire); }

  [[nodiscard]] auto get_name() const noexcept -> std::string const& { return name; }

  [[nodiscard]] auto get_image_info() const -> Size;
  [[nodiscard]] auto get_width() const -> int;
  [[nodiscard]] auto get_height() const -> int;
  [[nodiscard]] auto asset() const -> std::shared_ptr<preload::GpuImage>;
};

using TextureRef = std::shared_ptr<TextureEntry>;

struct Ticket {
  TextureRef entry;
  bool       fresh{};
};

class TextureCatalog {
  struct Index {
    std::mutex                                                   gate;
    std::unordered_map<std::string, std::weak_ptr<TextureEntry>> entries;
    std::map<std::string, TextureRef>                            named;
    std::atomic_uint64_t                                         version{1};
    Callback<void(std::string const&)>                           released;
  };

  std::shared_ptr<Index> index_ = std::make_unique<Index>();
  [[nodiscard]] auto     snapshot(bool clear) const -> std::vector<TextureRef>;
  auto                   publish(TextureRef const&, std::shared_ptr<preload::GpuImage>, TextureEntry::Size) -> bool;

 public:
  TextureRef const missing = []() -> TextureRef {
    auto entry = std::make_unique<TextureEntry>();
    entry->image.reset();
    return entry;
  }();

  [[nodiscard]] auto loading() const -> bool {
    // The final reference can reenter the index when a resident is released.
    return std::ranges::any_of(snapshot(false), [](auto const& entry) { return !entry->loaded(); });
  }

  TextureCatalog() = default;

  explicit TextureCatalog(Callback<void(std::string const&)> log) { index_->released.emplace(std::move(log)); }

  [[nodiscard]] auto version() const noexcept -> std::uint64_t { return index_->version.load(); }

  [[nodiscard]] auto find(std::string const&) const -> TextureRef;
  [[nodiscard]] auto named(std::string const&) const -> TextureRef;
  auto               add(std::string const&, TextureRef const&) -> void;
  auto               release(std::string const&) -> void;
  [[nodiscard]] auto reserve(std::string const& key) -> Ticket;
  [[nodiscard]] auto request(std::string_view path) -> Ticket;
  [[nodiscard]] auto target(std::string const&, session::Extent, bool exact = false, bool strict_gt = true) -> Ticket;
  [[nodiscard]] auto complete(TextureRef const&, session::RenderSession*, engine::FunctionRef<ImageBytes(bool)> read)
    -> LoadResult;
  [[nodiscard]] auto probe(TextureRef const&, ImageBytes) -> LoadResult;
  auto               cancel(TextureRef const&) -> void;
  auto               clear() -> void;
  auto               invalidate() -> void;
  [[nodiscard]] auto restore(session::RenderSession&) -> bool;
};
}  // namespace engine::runtime

// --- merged from engine/runtime/graphics.cppm ---

export namespace engine::runtime {
struct GraphicsHost: session::RenderSession {
  session::Extent                     monitor{};
  [[nodiscard]] auto                  current_monitor() const -> session::Extent;
  std::optional<math::Mat4>           display_transform, windowed_transform;
  std::shared_ptr<class ShaderHost>   display_shader, windowed_shader;
  std::shared_ptr<preload::GpuEffect> display_effect, windowed_effect;
  [[nodiscard]] auto                  fullscreen() const -> bool;
  using RenderSession::RenderSession;
  enum class CapturePhase : std::uint8_t { read, write };

  struct Capture {
    graphics::RenderTargetHandle    handle{};
    std::string_view                path;
    std::optional<graphics::Region> rect;
    std::string*                    report{};
    int                             format{};
  };

  [[nodiscard]] auto capture_frame(Capture capture, auto timed) -> bool {
    flush();
    image::Image pixels;
    if (!timed(CapturePhase::read, [&] { return readback(capture.handle, pixels, capture.rect); })) return false;
    if (!capture.path.empty() && !timed(CapturePhase::write, [&] {
      return save_image(std::string(capture.path), pixels, capture.format);
    }))
      return false;
    return !capture.report || report_capture(pixels, *capture.report);
  }

  auto submit_draw(session::VertexStream stream, TextureEntry const* texture, auto observe) -> void {
    if (!active() || stream.count <= 0 || !stream.vertices) return;
    auto        delayed = texture && !texture->loaded() ? texture->asset() : nullptr;
    auto const& owner   = !texture || delayed || !texture->loaded() ? delayed : texture->image;
    observe(stream);
    session::submit(*this, stream, owner);
  }

  std::vector<std::shared_ptr<preload::GpuImage>> stack;
  std::shared_ptr<preload::GpuImage>              target;
  [[nodiscard]] auto open(SDL_Window* window, session::Extent logical, session::Extent client) -> bool;
  [[nodiscard]] auto finish(bool display, std::optional<engine::FunctionRef<void()>> before_present = {}) -> bool;
  auto               reset_state(math::Mat4 const& camera) -> void;
  auto               clear_area(graphics::Region rect, std::optional<math::Color> color = {}) -> void;
  [[nodiscard]] auto select_target(std::shared_ptr<preload::GpuImage> const& image) -> bool;
  [[nodiscard]] auto push_target(std::shared_ptr<preload::GpuImage> const& image) -> bool;
  [[nodiscard]] auto pop_target() -> bool;
  auto               reset_targets() -> void;
  auto               set_blend(unsigned mode) noexcept -> void;
  auto               set_filter(unsigned mode) noexcept -> void;
  auto               set_fog(bool enabled, std::uint32_t color, math::Vec2 range) -> void;
  auto               set_viewport(session::Viewport value) noexcept -> void;
  [[nodiscard]] auto presentation_rect(session::Extent client) const noexcept -> graphics::Region;
  [[nodiscard]] auto screen_point(graphics::Region rect, math::Vec2 pos) const noexcept -> std::array<int, 2>;
};
}  // namespace engine::runtime

// --- merged from engine/runtime/host.cppm ---

export namespace engine::runtime {
struct Services {
  TextureCatalog*    textures{};
  SoundCatalog*      sounds{};
  GraphicsHost*      graphics{};
  InputHost*         input{};
  session::Camera3D* camera{};
  session::Camera2D* camera2d{};
  [[nodiscard]] auto ready() const noexcept -> bool;
};
}  // namespace engine::runtime

// --- merged from engine/runtime/render_host.cppm ---

export namespace engine::runtime {
[[nodiscard]] auto skin_source() noexcept -> std::string_view;

struct ShaderSource {
  std::string const& key;
  std::string const& label;
  std::string const* text{};
};

[[nodiscard]] auto compile_shader(GraphicsHost& host, VfsHost* files, ShaderSource input) -> shader::BuildResult;

struct VertexContext {
  math::Mat4 const* world{};
  math::Mat4 const* camera{};
  std::uint32_t     tint{0xffffffffu};
  bool              spatial{};

  [[nodiscard]] auto constants(GraphicsHost const& host) const -> shader::VertexConstants;
};

class ShaderHost {
  shader::ShaderInstanceState state_;
  std::vector<TextureRef>     textures_;
  std::vector<std::size_t>    available_;

  auto release_texture_slot(std::string_view name) -> void;

 public:
  [[nodiscard]] auto parameters() const noexcept -> auto const& { return state_; }

  auto technique(std::string name) -> void { state_.technique(std::move(name)); }

  auto               set(std::string name, std::int32_t value) -> void;
  auto               set(std::string name, std::vector<std::int32_t> value) -> void;
  auto               set(std::string name, float value) -> void;
  auto               set(std::string name, math::Vec4 value) -> void;
  auto               set(std::string name, math::Mat4 const& value) -> void;
  auto               set(std::string name, std::vector<float> value) -> void;
  auto               set(std::string name, std::vector<math::Mat4> value) -> void;
  auto               texture(std::string name, TextureRef value) -> void;
  [[nodiscard]] auto texture_at(std::string_view name) const -> TextureRef;
  [[nodiscard]] auto bind(
    GraphicsHost&                              host,
    std::shared_ptr<preload::GpuEffect> const& effect,
    int                                        pass,
    VertexContext                              context = {}
  ) const -> bool;
  static auto unbind(GraphicsHost& host) -> void;
};

struct ObjectDraw {
  session::Primitive primitive{session::Primitive::triangles};
  bool               list{}, sprite{};
};

struct RenderHost {
  GraphicsHost&      graphics;
  math::Mat4 const*  camera{};
  bool               linear{};
  [[nodiscard]] auto world(session::Transform3D const& transform, bool screen) const -> math::Mat4;
  [[nodiscard]] auto
  expand(session::SpriteList2DBuffer& buffer, session::Transform3D const& transform, ObjectDraw draw) const
    -> session::VertexStream;

  auto normal(session::Transform3D const& transform, bool screen, auto submit) const -> void {
    auto const view = graphics.view, projection = graphics.projection;
    auto const fog = graphics.fog.enabled;
    if (screen) {
      graphics.fog.enabled = false;
      session::Transform3D::coordinate_matrices(graphics);
    }
    graphics.world = world(transform, screen);
    submit();
    if (screen) {
      graphics.view        = view;
      graphics.projection  = projection;
      graphics.fog.enabled = fog;
    }
  }

  auto submit(session::VertexStream stream, TextureEntry const* texture, auto observe) const -> void {
    stream.linear = linear;
    graphics.submit_draw(stream, texture, observe);
  }
};
}  // namespace engine::runtime

// --- merged from engine/runtime/text_host.cppm ---

export namespace engine::runtime {
struct GlyphMetrics {
  int height{}, advance{};
};

struct GlyphSprite {
  session::Rect        destination{}, source{};
  TextureRef           page;
  session::PackedColor top{}, bottom{};
  int                  side{};
};

struct TextPlacement {
  float                x{}, y{};
  math::Vec3           angle{}, scale{1, 1, 1};
  math::Vec2           center{};
  session::PackedColor color{0xffffffffu};
  bool                 automatic{true};
};

struct TextBatch {
  std::vector<GlyphSprite> sprites;
  auto                     draw(
    RenderHost                                                            host,
    TextPlacement const&                                                  placement,
    engine::FunctionRef<void(session::VertexStream, TextureEntry const*)> submit
  ) const -> void;
};

class TextHost {
  struct Glyph {
    text::TextQuads         quads;
    std::vector<TextureRef> pages;
    int                     width{};
  };

  using Entry = std::shared_ptr<Glyph const>;
  text::GlyphCache<Entry> cache_;
  float                   scale_{};
  std::uint64_t           epoch_{};
  auto                    sync(GraphicsHost& graphics) -> void;
  [[nodiscard]] auto      glyph(
    GraphicsHost&                                                                graphics,
    text::GlyphCacheKey                                                          key,
    engine::FunctionRef<std::optional<GlyphMetrics>(text::GlyphCacheKey const&)> measure
  ) -> Entry;

 public:
  auto clear() -> void { cache_.clear(); }

  [[nodiscard]] auto size() const noexcept -> std::size_t { return cache_.size(); }

  [[nodiscard]] auto build(
    GraphicsHost&                                                                graphics,
    text::TextInfo const&                                                        info,
    text::LayoutOptions const&                                                   options,
    engine::FunctionRef<std::optional<GlyphMetrics>(text::GlyphCacheKey const&)> measure,
    engine::FunctionRef<void(text::Placement, TextBatch&)>                       ruby
  ) -> TextBatch;
};
}  // namespace engine::runtime

// --- merged from engine/runtime/mesh_host.cppm ---

export namespace engine::runtime {
enum class MeshKind : std::uint8_t { plain, skinned, gltf };

struct MeshSource {
  std::span<std::byte const> bytes;
  std::string_view           directory;
  MeshKind                   kind{};
};

struct MeshDraw {
  RenderHost  host;
  mesh::Pose  pose;
  ShaderHost* shader{};
};

struct MeshAsset {
  struct Surface {
    session::Material material{};
    TextureRef        texture;
    mesh::AlphaMode   alpha{};
    float             cutoff{};
    bool              double_sided{};
  };

  struct Part {
    int                                material{-1};
    std::vector<session::NormalVertex> vertices;
    session::SkinBatch                 skin;
    std::vector<math::Vec4>            colors{};
  };

  std::vector<Surface>          surfaces;
  std::vector<Part>             parts;
  std::optional<mesh::Elfreina> model;
  bool                          gltf{};
};

using MeshRef    = std::shared_ptr<MeshAsset const>;
using MeshResult = std::expected<MeshRef, mesh::ParseError>;
[[nodiscard]] auto
parse_mesh(MeshSource source, engine::FunctionRef<TextureRef(std::string const&)> texture, mesh::BufferRead read)
  -> MeshResult;
[[nodiscard]] auto parse_mesh(MeshSource source, engine::FunctionRef<TextureRef(std::string const&)> texture)
  -> MeshResult;

class MeshCatalog {
  std::map<std::string, std::weak_ptr<MeshAsset const>> assets_;
  std::mutex                                            mutex_;

 public:
  [[nodiscard]] auto acquire(std::string const& path, engine::FunctionRef<MeshResult()> load) -> MeshResult;
};

struct MeshInstance: session::Transform3D {
  MeshRef              asset;
  session::PackedColor color{0xffffffffu};
  bool                 screen{};
  [[nodiscard]] auto   bone(mesh::Pose pose, std::string_view name) const -> math::Mat4;
  auto draw(MeshDraw draw, engine::FunctionRef<void(session::VertexStream, TextureEntry const*)> submit) const -> void;
};
}  // namespace engine::runtime
