export module dnc.engine.graphics;
import std;
export import dnc.engine.graphics.pixel;
import dnc.engine.core.callback;
import dnc.vendor.sdl;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.graphics.shader;

namespace engine::graphics::detail {
struct ReadbackSize {
  std::uint32_t& width;
  std::uint32_t& height;
};
}  // namespace engine::graphics::detail

export namespace engine::graphics {
struct TextureHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(TextureHandle const&) const -> bool = default;
};

static_assert(sizeof(TextureHandle) == 8);

struct BufferHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(BufferHandle const&) const -> bool = default;
};

static_assert(sizeof(BufferHandle) == 8);

struct RenderTargetHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(RenderTargetHandle const&) const -> bool = default;
};

static_assert(sizeof(RenderTargetHandle) == 8);

struct PipelineHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(PipelineHandle const&) const -> bool = default;
};

static_assert(sizeof(PipelineHandle) == 8);
enum class hdr_mode : std::uint8_t { off, automatic, on };
enum class hdr_style : std::uint8_t { accurate, danmaku_glow, vivid_arcade, cinema_soft };
enum class hdr_output : std::uint8_t { sdr, scrgb, hdr10_pq };

struct DisplayHdrInfo {
  bool        hdr_active{}, scrgb_supported{}, hdr10_supported{};
  float       min_nits{0.05f}, max_nits{400}, max_full_frame_nits{250}, sdr_white_nits{200};
  std::string display_id{};
};

struct HdrConfig {
  hdr_mode    mode{};
  hdr_style   style{hdr_style::danmaku_glow};
  float       paper_white_nits{}, peak_nits{}, boost{1}, saturation{1}, ui_nits{}, black_nits{-1.f};
  std::string display_id{};
};

[[nodiscard]] constexpr auto hdr_display_mismatch(HdrConfig const& h, DisplayHdrInfo const& display) noexcept -> bool {
  return !h.display_id.empty() && !display.display_id.empty() && h.display_id != display.display_id;
}

[[nodiscard]] constexpr auto default_peak_slider_max(float peak) noexcept -> int {
  return peak <= 600 ? 1000 : peak <= 1200 ? 2000 : 4000;
}

namespace pq {
inline constexpr double m1 = 2610.0 / 16384, m2 = 2523.0 / 32, c1 = 3424.0 / 4096, c2 = 2413.0 / 128, c3 = 2392.0 / 128;
}  // namespace pq

[[nodiscard]] constexpr auto nits_to_pq(float nits) noexcept -> float {
  auto p = std::pow(static_cast<double>(std::ranges::clamp(nits, 0.f, 10000.f)) / 10000, pq::m1);
  return static_cast<float>(std::pow((pq::c1 + pq::c2 * p) / (1 + pq::c3 * p), pq::m2));
}

[[nodiscard]] constexpr auto pq_to_nits(float value) noexcept -> float {
  auto p = std::pow(static_cast<double>(std::ranges::clamp(value, 0.f, 1.f)), 1 / pq::m2);
  return static_cast<float>(10000 * std::pow((p > pq::c1 ? p - pq::c1 : 0.) / (pq::c2 - pq::c3 * p), 1 / pq::m1));
}

// Zero selects the monitor value. A headless renderer has no monitor.
[[nodiscard]] constexpr auto resolve_hdr(HdrConfig h, DisplayHdrInfo const& display) noexcept -> HdrConfig {
  if (hdr_display_mismatch(h, display)) {
    h.black_nits       = -1.f;
    h.paper_white_nits = h.peak_nits = h.ui_nits = 0.f;
  }
  if (h.black_nits < 0) h.black_nits = display.max_nits > 0 ? std::ranges::clamp(display.min_nits, 0.f, 2.f) : 0.f;
  if (h.paper_white_nits == 0.f)
    h.paper_white_nits = display.max_nits > 0 && display.sdr_white_nits > 0
                         ? std::ranges::clamp(display.sdr_white_nits, 80.f, 500.f)
                         : 200.f;
  if (h.peak_nits == 0.f)
    h.peak_nits = display.max_nits > 0 ? std::ranges::clamp(display.max_nits, 250.f, 10000.f) : 1000.f;
  if (h.ui_nits == 0) h.ui_nits = h.paper_white_nits;
  return h;
}

[[nodiscard]] constexpr auto emissive_gain(HdrConfig const& resolved) noexcept -> float {
  float raw = 1.f;
  if (resolved.style == hdr_style::danmaku_glow) raw = 1.f + .65f * resolved.boost;
  else if (resolved.style == hdr_style::vivid_arcade) raw = 1.f + resolved.boost;
  if (raw <= 1.f) return 1.f;
  if (resolved.paper_white_nits <= 0.f || resolved.peak_nits <= 0.f) return raw;

  float const headroom = std::ranges::max(1.f, resolved.peak_nits / std::ranges::max(80.f, resolved.paper_white_nits));
  if (headroom <= 1.01f) return 1.f;
  // Above white, linear_light rises by 2.2 per unit of encoded gain.
  float const max_gain = 1.f + (headroom - 1.f) / 2.2f;
  float const over     = raw - 1.f;
  float const room     = std::ranges::max(0.f, max_gain - 1.f);
  return 1.f + (room > 0.f ? room * over / (room + over) : 0.f);
}

[[nodiscard]] auto query_display_hdr(SDL_Window* window = nullptr) noexcept -> DisplayHdrInfo;
// The first eight entries follow Woo. The rest describe extended compositing operations.
enum class blend_mode : std::uint8_t {
  opaque,
  alpha,
  add_rgb,
  add_argb,
  multiply,
  subtract,
  shadow,
  inv_destrgb,
  alpha_inv,
  premultiplied_alpha,
  screen,
  darken,
  lighten,
  subtract_rgb,
  source_minus_dest,
  dest_over,
  source_in,
  dest_in,
  exclusive_or
};

constexpr auto subtractive(blend_mode mode) noexcept -> bool {
  return mode == blend_mode::subtract || mode == blend_mode::subtract_rgb || mode == blend_mode::source_minus_dest;
}

enum class blend_profile : std::uint8_t { native, ph3_legacy, ph3sx_separate };

enum class blend_factor : std::uint8_t {
  zero,
  one,
  src_alpha,
  inv_src_alpha,
  src_color,
  inv_src_color,
  inv_dest_color,
  dest_alpha,
  inv_dest_alpha
};
enum class blend_operation : std::uint8_t { add, subtract, reverse_subtract, minimum, maximum };

struct BlendSpec {
  blend_factor    color_src, color_dst;
  blend_operation color_op;
  blend_factor    alpha_src, alpha_dst;
  blend_operation alpha_op;
};

constexpr unsigned blend_count = static_cast<unsigned>(blend_mode::exclusive_or) + 1;

constexpr auto blend_spec(blend_mode mode, blend_profile profile = {}) -> BlendSpec {
  using enum blend_factor;
  using enum blend_operation;
  // Straight RGB uses source coverage once. Alpha always uses scalar coverage factors.
  constexpr auto specs = std::to_array<BlendSpec>({
    {           one,          zero,              add,            one,          zero,              add},
    {     src_alpha, inv_src_alpha,              add,            one, inv_src_alpha,              add},
    {           one,           one,              add,            one,           one,              add},
    {     src_alpha,           one,              add,            one,           one,              add},
    {          zero,     src_color,              add,           zero,     src_alpha,              add},
    {     src_alpha,           one, reverse_subtract,            one,           one, reverse_subtract},
    {          zero, inv_src_color,              add,           zero, inv_src_alpha,              add},
    {inv_dest_color, inv_src_color,              add, inv_dest_alpha, inv_src_alpha,              add},
    {     src_alpha, inv_src_alpha,              add,            one, inv_src_alpha,              add},
    {           one, inv_src_alpha,              add,            one, inv_src_alpha,              add},
    {           one, inv_src_color,              add,            one, inv_src_alpha,              add},
    {           one,           one,          minimum,            one,           one,          minimum},
    {           one,           one,          maximum,            one,           one,          maximum},
    {           one,           one, reverse_subtract,            one,           one, reverse_subtract},
    {           one,           one,         subtract,            one,           one,         subtract},
    {inv_dest_alpha,           one,              add, inv_dest_alpha,           one,              add},
    {    dest_alpha,          zero,              add,     dest_alpha,          zero,              add},
    {          zero,     src_alpha,              add,           zero,     src_alpha,              add},
    {inv_dest_alpha, inv_src_alpha,              add, inv_dest_alpha, inv_src_alpha,              add}
  });
  static_assert(sizeof(specs) / sizeof(BlendSpec) == blend_count);
  auto spec = specs[static_cast<unsigned>(mode)];
  if (
    profile == blend_profile::ph3_legacy
    && (mode == blend_mode::alpha || mode == blend_mode::add_argb || mode == blend_mode::subtract)
  )
    spec.alpha_src = src_alpha;
  if (profile == blend_profile::ph3sx_separate && mode != blend_mode::opaque && mode <= blend_mode::alpha_inv) {
    spec.alpha_src = one;
    spec.alpha_dst = mode == blend_mode::add_rgb ? one : inv_src_alpha;
    spec.alpha_op  = add;
  }
  return spec;
}

consteval auto valid_blends() -> bool {
  for (unsigned i = 0; i < blend_count; ++i) {
    auto const b      = blend_spec(static_cast<blend_mode>(i));
    auto const scalar = [](blend_factor f) {
      return f <= blend_factor::inv_src_alpha || f == blend_factor::dest_alpha || f == blend_factor::inv_dest_alpha;
    };
    if (
      !scalar(b.alpha_src)
      || !scalar(b.alpha_dst)
      || b.color_src > blend_factor::inv_dest_alpha
      || b.color_dst > blend_factor::inv_dest_alpha
      || b.alpha_op > blend_operation::maximum
      || b.color_op > blend_operation::maximum
    )
      return false;
  }
  return true;
}

static_assert(blend_count == 19 && valid_blends());
enum class alpha_scope : std::uint8_t { straight, premultiplied };
enum class sampler_mode : std::uint8_t {
  point_clamp,
  linear_clamp,
  anisotropic_wrap,
  point_wrap,
  linear_wrap,
  sharp_wrap,
  bicubic_wrap,
  // Explicit min, mag and mip modes use two bits each, evaluated per fragment.
  object_first = 64,
  object_last  = 127
};
enum class sprite_mode : std::uint8_t { solid, texture, glyph, gradient_glyph, transformed_quad };
enum class cull_mode : std::uint8_t { none, front, back };

struct ShaderHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(ShaderHandle const&) const -> bool = default;
};

static_assert(sizeof(ShaderHandle) == 8);

struct ShaderBinding {
  ShaderHandle                 shader{};
  std::uint32_t                technique{}, pass{};
  std::vector<std::byte>       cbuffer_bytes{};
  std::array<TextureHandle, 8> textures{};
  bool                         vertex{};
};

struct MeshHandle {
  std::uint32_t index{}, generation{};
  auto          operator==(MeshHandle const&) const -> bool = default;
};

static_assert(sizeof(MeshHandle) == 8);

struct Vertex3d {
  float         x, y, z, nx, ny, nz, u, v;
  std::uint32_t color;
};

// The anchor is a pixel offset in the unrotated sprite, relative to its upper left.
struct SpriteInstance {
  float         x{}, y{}, z{}, w{}, h{}, origin_x{}, origin_y{}, angle_rad{};
  float         u0{}, v0{}, u1{1}, v1{1};
  std::uint32_t color{0xffffffff};
  sprite_mode   mode{};
  std::uint32_t bottom_color{0xffffffff};
};

enum class alpha_compare : std::uint8_t {
  never = 1,
  less,
  equal,
  less_equal,
  greater,
  not_equal,
  greater_equal,
  always
};

struct DrawSprites2d {
  std::vector<SpriteInstance> instances;
  TextureHandle               texture{};
  blend_mode                  blend{blend_mode::alpha};
  sampler_mode                sampler{};
  // Describes the texture data. Vertex tint is always straight.
  alpha_scope                 scope{};
  ShaderBinding               shader{};
  blend_profile               profile{};
  float                       alpha_threshold{-1};
  alpha_compare               comparison{alpha_compare::greater};
};

struct TextureDesc {
  bool     generate_mipmaps{};
  unsigned levels{1};
};

struct TextureUpload {
  std::uint32_t              width{}, height{};
  pixel_format               format{};
  std::span<std::byte const> data;
  TextureDesc                desc{};
};

struct RenderTargetDesc {
  std::uint32_t width{}, height{};
  bool          with_depth{};
  std::uint8_t  sample_count{1};
  pixel_format  format{pixel_format::rgba8_unorm};
};

struct Camera3d {
  math::Mat4 view{math::identity()}, projection{math::identity()};
};

struct FogParams {
  bool        enabled{};
  float       start{}, end{1};
  math::Color color{};

  [[nodiscard]] auto options() const noexcept -> std::array<float, 4> {
    // A zero reciprocal selects a step at the far boundary.
    auto const span{end - start};
    if (span < std::numeric_limits<float>::min()) return {end, 0, 0, 1};
    return {start, 1.f / span, 0, 1};
  }
};

struct ClearDepth {
  float depth{1};
  bool  enabled{true};
};

struct DrawMesh3d {
  MeshHandle    mesh{};
  math::Mat4    world{math::identity()};
  TextureHandle texture{};
  blend_mode    blend{};
  sampler_mode  sampler{sampler_mode::anisotropic_wrap};
  bool          depth_test{true}, depth_write{true}, fog_enable{};
  cull_mode     cull{};
  blend_profile profile{};
};
enum class sprite_filter : std::uint8_t { linear, sharp, point, bicubic };
enum class present_filter : std::uint8_t { compat_bilinear, integer_nearest, sharp_bilinear, bicubic_lanczos, easu };

[[nodiscard]] constexpr auto uses_logical_canvas(present_filter filter) noexcept -> bool {
  return filter == present_filter::compat_bilinear
      || filter == present_filter::integer_nearest
      || filter == present_filter::bicubic_lanczos
      || filter == present_filter::easu;
}

[[nodiscard]] constexpr auto resolve_sprite_sampler(sprite_filter mode, bool linear_default) noexcept -> sampler_mode {
  if (mode == sprite_filter::bicubic) return sampler_mode::bicubic_wrap;
  if (mode == sprite_filter::point) return sampler_mode::point_wrap;
  if (mode == sprite_filter::sharp) return sampler_mode::sharp_wrap;
  return linear_default ? sampler_mode::linear_wrap : sampler_mode::point_wrap;
}

enum class present_aa : std::uint8_t { none, fxaa };

struct PresentConfig {
  present_filter            filter{present_filter::sharp_bilinear};
  present_aa                aa{};
  bool                      enable_cas{};
  float                     cas_sharpness{0.5f};
  float                     fxaa_strength{1.0f};
  HdrConfig                 hdr{};
  std::optional<hdr_output> output_override{};
  std::uint8_t              calibration_step{};
  float                     calibration_white_nits{};
  float                     canvas_scale{1.f};
  bool                      subpixel{true};
  bool                      separate_text{true};
  bool                      high_refresh{true};
  bool                      stretch_fill{};
};

struct PresentPass {
  RenderTargetHandle source{}, destination{};
  PresentConfig      config{};
};

// Colors are numeric ARGB. Each consecutive triple forms one triangle.
struct Vertex2d {
  float         x, y, z, u, v;
  std::uint32_t color;
};

static_assert(std::is_standard_layout_v<Vertex2d> && sizeof(Vertex2d) == 24);

struct ClearTarget {
  math::Color color{};
  bool        enabled{true};
};

enum class topology : std::uint8_t { triangles, triangle_strip, lines, points };

struct Region {
  auto operator==(Region const&) const -> bool = default;
  int  left{}, top{}, right{}, bottom{};
};

struct SkinVertex {
  math::Vec3 position;
  math::Vec4 weights, indices;
  math::Vec3 normal;
  math::Vec2 uv;
};

static_assert(sizeof(SkinVertex) == 64);

constexpr auto target_extent(unsigned logical, bool strict_gt = true) -> unsigned {
  if (!strict_gt) return logical <= 16384 ? std::bit_ceil(std::ranges::max(logical, 1u)) : 0;
  return logical && logical < 16384 ? std::bit_ceil(logical + 1) : 0;
}

constexpr auto pixel_edge(float stored, int origin = 0) -> float { return stored + 0.5F - static_cast<float>(origin); }

inline constexpr unsigned submission_capacity = 4096;

// Pages never move while a recorded batch borrows its vertex ranges.
class ScratchArena {
  struct Page {
    std::unique_ptr<Vertex2d[]> data;
    std::size_t                 capacity{}, used{};
  };

  std::vector<Page> pages_;
  std::size_t       page_{};

 public:
  auto reset() noexcept -> void {
    for (auto& page: pages_) page.used = 0;
    page_ = 0;
  }

  [[nodiscard]] auto pages() const noexcept -> std::size_t { return pages_.size(); }

  // Only join allocations ending at the cursor of the same backing array.
  [[nodiscard]] auto join(std::span<Vertex2d const>& first, std::span<Vertex2d const> last) const noexcept -> bool {
    if (first.empty() || last.empty() || page_ >= pages_.size()) return false;
    auto const& page = pages_[page_];
    if (last.size() > page.used || first.size() > page.used - last.size()) return false;
    auto const count = first.size() + last.size();
    if (page.data.get() + (page.used - count) != first.data() || first.data() + first.size() != last.data())
      return false;
    first = {first.data(), count};
    return true;
  }

  template<std::same_as<Vertex2d> T>
  [[nodiscard]] auto allocate(std::size_t n) -> std::span<T> {
    if (!n || n > std::numeric_limits<std::size_t>::max() / sizeof(T)) return {};
    for (;; ++page_) {
      if (page_ == pages_.size()) {
        auto const capacity = std::ranges::max(n, 65536uz / sizeof(T));
        pages_.push_back({.data = std::make_unique_for_overwrite<T[]>(capacity), .capacity = capacity});
      }
      auto& page = pages_[page_];
      if (n > page.capacity - page.used) continue;
      auto* start = page.data.get() + page.used;
      page.used  += n;
      return {start, n};
    }
  }
};

[[nodiscard]] constexpr auto zero_alpha_identity(blend_mode mode) noexcept -> bool {
  using enum blend_mode;
  return mode == alpha || mode == add_argb || mode == subtract || mode == premultiplied_alpha;
}

struct Draw2d {
  std::vector<Vertex2d>           vertices;
  TextureHandle                   texture{};
  blend_mode                      blend{};
  ShaderBinding                   shader{};
  sampler_mode                    sampler{};
  topology                        primitive{};
  cull_mode                       cull{};
  bool                            depth_test{}, depth_write{}, projected{}, glyph{}, wireframe{};
  blend_profile                   profile{};
  float                           alpha_threshold{-1};
  std::vector<SkinVertex>         skin{};
  Camera3d                        camera{};
  FogParams                       fog{};
  alpha_compare                   comparison{alpha_compare::greater};
  // Optional frame-local alternative to owned vertices, valid through submit.
  std::span<Vertex2d const>       scratch{};
  // In-order runs (interleaved with arbitrary triangles). Empty for ordinary draws.
  std::span<SpriteInstance const> instances{};
  std::size_t                     instance_offset{}, instance_count{};

  Region                         scissor{};
  std::span<std::uint16_t const> indices{};  // Borrowed through submit, like scratch.
  std::int32_t                   base_vertex{};
  bool                           pre_encoded{};
  alpha_scope                    scope{};
  // Retain the original general shader for reference draws and compatibility.
  bool                           generic_sampling{};
  // A concatenated stream can no longer reveal the original quad boundaries.
  std::array<float, 4>           merged_bounds{0, 0, 0, -1};

  auto stream() const noexcept -> std::span<Vertex2d const> {
    return scratch.empty() ? std::span<Vertex2d const>{vertices} : scratch;
  }
};

inline auto sampling_bounds(Draw2d const& draw, bool quad_only = false) noexcept -> std::array<float, 4> {
  if (draw.merged_bounds[3] >= 0) return draw.merged_bounds;
  auto                 vertices = draw.stream();
  std::array<float, 4> bounds{1, 1, 0, 0};
  for (auto const& v: vertices) {
    if (v.u < -.0001f || v.u > 1.0001f || v.v < -.0001f || v.v > 1.0001f) return {};
    bounds[0] = std::ranges::min(bounds[0], v.u);
    bounds[1] = std::ranges::min(bounds[1], v.v);
    bounds[2] = std::ranges::max(bounds[2], v.u);
    bounds[3] = std::ranges::max(bounds[3], v.v);
  }
  if (vertices.size() == 6 || (draw.primitive == topology::triangle_strip && vertices.size() == 4)) {
    unsigned corners{};
    for (auto const& v: vertices) {
      if ((v.u != bounds[0] && v.u != bounds[2]) || (v.v != bounds[1] && v.v != bounds[3])) break;
      corners |= 1u << (static_cast<unsigned>(v.u == bounds[2]) + 2u * static_cast<unsigned>(v.v == bounds[3]));
    }
    if (corners == 15) return bounds;
  }
  return quad_only ? std::array<float, 4>{} : std::array<float, 4>{0, 0, 1, 1};
}

inline auto vertex_bounds(Draw2d const& draw) noexcept -> std::array<float, 4> {
  if (draw.projected || draw.glyph || !draw.instances.empty()) return {};
  if (draw.shader.shader.generation) return sampling_bounds(draw, true);
  if (!draw.texture.generation || draw.sampler < sampler_mode::linear_wrap) return {};
  return sampling_bounds(draw);
}

// The caller also checks image identity and that both draws belong to the same pass.
[[nodiscard]] inline auto merge_triangles(ScratchArena const& arena, Draw2d& a, Draw2d const& b) noexcept -> bool {
  auto const eligible = [](Draw2d const& d) {
    return d.primitive == topology::triangles
        && d.indices.empty()
        && !d.pre_encoded
        && !d.instance_count
        && d.instances.empty()
        && !d.projected
        && !d.wireframe
        && !d.shader.shader.generation
        && d.skin.empty()
        && d.vertices.empty();
  };
  if (!(eligible(a)
        && eligible(b)
        && a.scissor == b.scissor
        && a.blend == b.blend
        && a.profile == b.profile
        && a.sampler == b.sampler
        && a.scope == b.scope
        && a.generic_sampling == b.generic_sampling
        && a.depth_test == b.depth_test
        && a.depth_write == b.depth_write
        && a.cull == b.cull
        && a.alpha_threshold == b.alpha_threshold
        && a.comparison == b.comparison
        && a.glyph == b.glyph
        && a.texture == b.texture))
    return false;
  if (a.glyph || a.sampler < sampler_mode::linear_wrap) return arena.join(a.scratch, b.scratch);
  // The texture handle can still be pending here. Compare the bounds the
  // shader will see after resolution, including wrap outside [0, 1].
  auto const bounds = sampling_bounds(a);
  if (bounds != sampling_bounds(b) || !arena.join(a.scratch, b.scratch)) return false;
  a.merged_bounds = bounds;
  return true;
}

// A default target selects the current back buffer in windowed mode.
struct RenderPass {
  RenderTargetHandle         target{};
  ClearTarget                clear{};
  std::vector<Draw2d>        draws{};
  Camera3d                   camera{};
  FogParams                  fog{};
  ClearDepth                 clear_depth{};
  std::vector<DrawMesh3d>    meshes{};
  std::vector<DrawSprites2d> sprites{};
  Region                     viewport{}, clear_rect{};
  float                      logical_width{}, logical_height{};
  // A copy pass replaces the entire destination color plane. No draw, clear or depth operation.
  RenderTargetHandle         copy_source{};
  float                      ui_nits{};
  float                      emissive_gain{1.f};
  TextureHandle              backdrop{};

  auto set_canvas_light(RenderTargetHandle canvas, pixel_format format, HdrConfig const& hdr, auto&& display) -> void {
    emissive_gain = target == canvas && format == pixel_format::rgba16_float
                    ? graphics::emissive_gain(resolve_hdr(hdr, display()))
                    : 1.f;
  }
};

struct SubmissionTimes {
  double        validate{}, fence{}, prepare{}, record{}, execute{}, resolve{}, build{}, slot{}, present{}, cleanup{};
  std::uint64_t bytes{}, growth{}, draws{}, submits{};
};

// Query results are consumed only after retirement, with the role saved at issue time.
// A split text pass contributes to the same observation as its scene.
struct GpuSample {
  using Duration = std::chrono::nanoseconds;

  struct Tag {
    std::uint64_t serial{};
    bool          extra{}, first{}, last{};
  };

  struct Channel {
    Duration      partial{}, ready{};
    std::uint64_t serial{};

    auto receive(Tag tag, Duration cost) noexcept -> void {
      if (tag.first) {
        serial  = tag.serial;
        partial = {};
      }
      if (!serial || tag.serial != serial) return;
      partial += cost;
      if (tag.last) {
        ready  = partial;
        serial = 0;
      }
    }
  };

  Channel       base, extra;
  std::uint64_t issued{};

  auto receive(Tag tag, double ns) noexcept -> void {
    // Discard unavailable/disjoint counters and samples beyond the pacer's stall recovery horizon.
    if (!tag.serial || !(ns > 0 && ns < 1e9)) return;
    (tag.extra ? extra : base).receive(tag, Duration{static_cast<std::int64_t>(ns)});
  }
};

struct RenderFrame {
  std::vector<RenderPass>  passes{};
  std::vector<PresentPass> presents{};
  SubmissionTimes*         timings{};
  GpuSample*               samples{};
  GpuSample::Tag           tag{};
};

// Run after resolving texture handles. A draw reads the color produced by all preceding draws,
// including earlier feedback draws in this pass. Leave frames without feedback in place.
template<class hdr_type = std::false_type>
auto snapshot_feedback(RenderFrame& frame, auto&& texture_for, auto&& scratch_for, hdr_type hdr = {}) -> std::size_t {
  std::vector<RenderPass> split;
  std::size_t             copies{};
  for (auto it = frame.passes.begin(); it != frame.passes.end(); ++it) {
    auto&      pass     = *it;
    bool const has_work = !pass.meshes.empty() || !pass.draws.empty() || !pass.sprites.empty();
    auto const active   = pass.target.generation && has_work ? texture_for(pass.target) : TextureHandle{};
    auto const inverse  = [&](auto const& draw) {
      if constexpr (std::same_as<hdr_type, std::false_type>) return false;
      else return draw.blend == blend_mode::inv_destrgb && hdr(pass.target);
    };
    auto const reads_mesh = [&](DrawMesh3d const& draw) { return inverse(draw) || draw.texture == active; };
    auto const reads_draw = [&](auto const& draw) {
      return inverse(draw) || draw.texture == active || std::ranges::contains(draw.shader.textures, active);
    };
    if (
      !active.generation
      || (std::ranges::none_of(pass.meshes, reads_mesh)
          && std::ranges::none_of(pass.draws, reads_draw)
          && std::ranges::none_of(pass.sprites, reads_draw))
    ) {
      if (copies) split.push_back(std::move(pass));
      continue;
    }
    if (!copies) {
      split.reserve(frame.passes.size() + 2);
      for (auto prev = frame.passes.begin(); prev != it; ++prev) split.push_back(std::move(*prev));
    }
    auto const scratch  = scratch_for(pass.target);
    auto const snapshot = texture_for(scratch);
    auto       meshes   = std::exchange(pass.meshes, {});
    auto       draws    = std::exchange(pass.draws, {});
    auto       sprites  = std::exchange(pass.sprites, {});
    auto       segment  = pass;
    pass.clear.enabled = pass.clear_depth.enabled = false;
    auto const emit_copy                          = [&] {
      if (
        segment.clear.enabled
        || segment.clear_depth.enabled
        || !segment.meshes.empty()
        || !segment.draws.empty()
        || !segment.sprites.empty()
      )
        split.push_back(std::move(segment));
      split.push_back(
        {.target = scratch, .clear = {.enabled = false}, .clear_depth = {.enabled = false}, .copy_source = pass.target}
      );
      ++copies;
      segment = pass;
    };
    for (auto& mesh: meshes) {
      if (reads_mesh(mesh)) {
        emit_copy();
        if (mesh.texture == active) mesh.texture = snapshot;
        if (inverse(mesh)) segment.backdrop = snapshot;
      }
      segment.meshes.push_back(mesh);
    }
    for (auto& draw: draws) {
      if (reads_draw(draw)) {
        emit_copy();
        if (inverse(draw)) segment.backdrop = snapshot;
        if (draw.texture == active) draw.texture = snapshot;
        std::ranges::replace(draw.shader.textures, active, snapshot);
      }
      segment.draws.push_back(std::move(draw));
    }
    for (auto& sprite: sprites) {
      if (reads_draw(sprite)) {
        emit_copy();
        if (inverse(sprite)) segment.backdrop = snapshot;
        if (sprite.texture == active) sprite.texture = snapshot;
        std::ranges::replace(sprite.shader.textures, active, snapshot);
      }
      segment.sprites.push_back(std::move(sprite));
    }
    split.push_back(std::move(segment));
  }
  if (copies) frame.passes = std::move(split);
  return copies;
}

enum class gpu_preference : std::uint8_t { automatic, high_performance, integrated };

struct MemoryBudget {
  std::uint64_t local{}, used{}, shared{}, shared_used{};
  bool          uma{};

  [[nodiscard]] auto soft_limit() const noexcept -> std::uint64_t {
    // Policy in RGBA8 4K pages (4096² texels). Keep four pages on discrete
    // memory, one on a shared heap and at most half a page without telemetry.
    constexpr std::uint64_t page             = 4096ull * 4096 * 4;
    constexpr auto          discrete_pages   = 4u;
    // Split free space between live textures, targets, transfers and cache.
    // Share the cache slice with CPU users on UMA. Reserve that same 1/8
    // of each total budget for transient peaks before keeping any cold data.
    constexpr auto          consumers        = 4u;
    constexpr auto          shared_consumers = consumers * 2;
    constexpr auto          reserve_divisor  = shared_consumers;
    auto const              cap              = uma ? page : page * discrete_pages;
    if (!local) return page / 2;
    if (used >= local - local / reserve_divisor || (shared && shared_used >= shared - shared / reserve_divisor))
      return 0;
    return std::ranges::min(cap, (local - used) / (uma ? shared_consumers : consumers));
  }
};

[[nodiscard]] auto memory_budget(std::uint64_t luid, bool uma) noexcept -> MemoryBudget;

struct SceneEpoch {
  std::uint64_t current{1}, serial{};

  struct Stamp {
    std::uint64_t epoch{}, use{};
  };

  auto advance() noexcept -> void { ++current; }

  auto touch(Stamp& s) noexcept -> void { s = {current, ++serial}; }

  [[nodiscard]] auto expired(Stamp const& s) const noexcept -> bool { return s.epoch != current; }
};

struct DeviceConfig {
  SDL_Window*    window{};
  std::uint32_t  width{}, height{};
  bool           prefer_warp{}, enable_debug_layer{}, enable_gbv{}, allow_tearing{true};
  shader::Cache  shader_cache{};
  gpu_preference gpu{};
  hdr_mode       hdr{};
  bool           require_gpu{};  // One hardware class only, without software fallback.
  bool           defer_effects{};
  bool           prewarm{true};  // Precompile the game core PSOs during initialization and HDR resize.

  [[nodiscard]] constexpr auto accepts(bool integrated) const noexcept -> bool {
    return !require_gpu || gpu == (integrated ? gpu_preference::integrated : gpu_preference::high_performance);
  }
};

struct RetirementBacklog {
  std::size_t ready{}, waiting_fence{}, cooling{};
};

struct FrameTelemetry {
  hdr_output     active_hdr{};
  DisplayHdrInfo display_hdr{.max_nits = 0};
  std::size_t    spare_textures{}, spare_targets{};
  std::string    adapter_name;
  double         factory_ms{}, device_ms{}, builtin_ms{}, states_ms{};
  std::uint64_t  luid{};
  bool           uma{};
  bool           is_warp{};
  std::uint64_t  frames_presented{};
  std::int64_t   present_p99_ns{};
  std::uint64_t  present_spikes_over_20_83ms{}, retired_resources{}, pending_retirements{};
  bool           device_removed{};
  std::int32_t   last_hresult{};
  bool           debug_layer_active{}, gbv_active{};
  std::uint64_t  pipeline_hits{}, pipeline_cache_bytes{};
  std::uint64_t  copy_batches{}, texture_uploads{}, pipelines_created{};
  std::uint64_t  debug_error_count{}, sprite_draws{}, sprite_instances{}, mesh_uploads{}, mesh_draws{};
};

struct BackendStatus {
  std::string_view name;
  bool             available{};
  bool             high_performance{}, integrated{};
};

template<class backend_type>
concept render_backend = requires(
  backend_type&              backend,
  backend_type const&        view,
  DeviceConfig const&        config,
  std::uint32_t&             width,
  std::uint32_t&             height,
  pixel_format               format,
  std::span<std::byte const> rgba,
  TextureHandle              texture,
  RenderTargetHandle         target,
  RenderFrame const&         frame,
  std::vector<float>&        floats,
  std::vector<std::uint8_t>& out
) {
  requires std::same_as<decltype(backend_type::backend_name), std::string_view const>;
  requires std::same_as<decltype(backend_type::sdl_window_flags), std::uint64_t const>;
  requires(!backend_type::backend_name.empty());
  typename std::integral_constant<std::uint64_t, backend_type::sdl_window_flags>;
  { backend_type::inspect_capabilities(config, true) } -> std::same_as<BackendStatus>;
  { backend_type::probe(config) } -> std::same_as<bool>;
  {
    backend.create_mesh(std::span<Vertex3d const>{}, std::span<std::uint32_t const>{})
  } -> std::same_as<result<MeshHandle>>;
  { backend.create_shader(shader::Program{}) } -> std::same_as<result<ShaderHandle>>;
  { backend.destroy_shader(ShaderHandle{}) } -> std::same_as<status>;
  { backend.destroy_mesh(MeshHandle{}) } -> std::same_as<status>;
  { backend.create_render_target(RenderTargetDesc{}) } -> std::same_as<result<RenderTargetHandle>>;
  { backend.create_textures(std::span<TextureUpload const>{}) } -> std::same_as<result<std::vector<TextureHandle>>>;
  { backend.create_texture(width, height, format, rgba, TextureDesc{}) } -> std::same_as<result<TextureHandle>>;
  { backend.initialize(config) } -> std::same_as<status>;
  { backend.resize(width, height) } -> std::same_as<status>;
  { backend.create_texture(width, height, format, rgba) } -> std::same_as<result<TextureHandle>>;
  { backend.destroy_texture(texture) } -> std::same_as<status>;
  { backend.create_render_target(width, height) } -> std::same_as<result<RenderTargetHandle>>;
  { view.render_target_texture(target) } -> std::same_as<result<TextureHandle>>;
  { backend.destroy_render_target(target) } -> std::same_as<status>;
  { backend.submit(frame) } -> std::same_as<status>;
  { backend.present() } -> std::same_as<status>;
  { backend.wait_for_frame() } -> std::same_as<status>;
  { backend.drain_retired_step() } -> std::same_as<bool>;
  { backend.readback_rgba16f(target, width, height, floats) } -> std::same_as<status>;
  { backend.readback_rgba(target, width, height, out) } -> std::same_as<status>;
  { view.telemetry() } -> std::same_as<FrameTelemetry>;
};

template<render_backend... backends>
struct BackendList {
  [[nodiscard]] static constexpr auto window_flags(std::string_view requested) noexcept
    -> std::optional<std::uint64_t> {
    if (requested.empty() || requested == "auto") return 0;
    std::optional<std::uint64_t> flags;
    static_cast<void>(((requested == backends::backend_name && (flags = backends::sdl_window_flags, true)) || ...));
    return flags;
  }

  static auto enumerate(DeviceConfig const& config, bool inspect_gpus = false)
    -> std::array<BackendStatus, sizeof...(backends)> {
    return {backends::inspect_capabilities(config, inspect_gpus)...};
  }

  // Exhaust the preferred class across eligible backends before falling back.
  static auto start(std::string_view requested, DeviceConfig config, auto&& initialize, bool direct = true) -> status {
    auto attempt = [&](auto tag) { return initialize(tag, config); };
    if (config.prefer_warp) return select_and_run(requested, config, attempt, direct);
    using enum gpu_preference;
    bool const low_power = config.gpu == integrated;
    config.require_gpu   = true;
    for (auto gpu: {low_power ? integrated : high_performance, low_power ? high_performance : integrated}) {
      config.gpu = gpu;
      if (select_and_run(requested, config, attempt, direct)) return {};
    }
    config.require_gpu = false;
    config.prefer_warp = true;
    config.gpu         = automatic;
    return select_and_run(requested, config, attempt, direct);
  }

  static auto select_and_run(
    std::string_view    requested,
    DeviceConfig const& config,
    auto&&              action,
    bool                initialize_directly = false
  ) -> status {
    bool const automatic = requested.empty() || requested == "auto";
    status     outcome   = std::unexpected(error::platform_unavailable);
    auto const attempt   = [&]<class backend_type>(std::type_identity<backend_type> tag) {
      if (
        (!automatic && requested != backend_type::backend_name)
        || (!initialize_directly && !backend_type::probe(config))
      )
        return false;
      if constexpr (std::same_as<decltype(action(tag)), void>) {
        action(tag);
        outcome = {};
      } else outcome = action(tag);
      return !automatic || outcome.has_value();
    };
    static_cast<void>((attempt(std::type_identity<backends>{}) || ...));
    return outcome;
  }
};

// Backends without a separate transfer queue still publish all handles or none.
inline auto upload_sequence(auto& backend, std::span<TextureUpload const> uploads)
  -> result<std::vector<TextureHandle>> {
  std::vector<TextureHandle> handles;
  handles.reserve(uploads.size());
  for (auto const& u: uploads) {
    auto const handle = backend.create_texture(u.width, u.height, u.format, u.data, u.desc);
    if (!handle) {
      for (auto h: handles) static_cast<void>(backend.destroy_texture(h));
      return std::unexpected(handle.error());
    }
    handles.push_back(*handle);
  }
  return handles;
}

class D3d12Backend {
 public:
  static constexpr std::string_view backend_name     = "d3d12";
  static constexpr std::uint64_t    sdl_window_flags = 0;
  static auto                       probe(DeviceConfig const& config) -> bool;
  [[nodiscard]] static auto inspect_capabilities(DeviceConfig const& config, bool inspect_gpus) -> BackendStatus;
  [[nodiscard]] static auto supports_gpu(gpu_preference gpu) -> bool;
  D3d12Backend();
  ~D3d12Backend();
  D3d12Backend(D3d12Backend&&) noexcept;
  auto               operator=(D3d12Backend&&) noexcept -> D3d12Backend&;
  auto               initialize(DeviceConfig const& config) -> status;
  auto               resize(std::uint32_t width, std::uint32_t height) -> status;
  [[nodiscard]] auto supports_texture(pixel_format format) const -> bool;
  auto               create_textures(std::span<TextureUpload const> uploads) -> result<std::vector<TextureHandle>>;

  auto create_texture(
    std::uint32_t              width,
    std::uint32_t              height,
    pixel_format               format,
    std::span<std::byte const> rgba,
    TextureDesc                desc = {}
  ) -> result<TextureHandle>;
  auto create_mesh(std::span<Vertex3d const> vertices, std::span<std::uint32_t const> indices) -> result<MeshHandle>;
  auto create_shader(shader::Program const& program) -> result<ShaderHandle>;
  [[nodiscard]] auto warm_shader(ShaderHandle id, std::chrono::steady_clock::time_point deadline) -> bool;
  auto               destroy_shader(ShaderHandle handle) -> status;
  auto               destroy_mesh(MeshHandle mesh) -> status;
  auto               create_render_target(RenderTargetDesc desc) -> result<RenderTargetHandle>;
  auto               destroy_texture(TextureHandle texture) -> status;
  auto               create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle>;
  auto               render_target_texture(RenderTargetHandle target) const -> result<TextureHandle>;
  auto               destroy_render_target(RenderTargetHandle target) -> status;
  auto               submit(RenderFrame const& frame) -> status;
  auto               present() -> status;
  [[nodiscard]] auto extra_ready(bool pending, bool split = false) noexcept -> bool;
  [[nodiscard]] auto present_extra() noexcept -> result<bool>;
  auto               wait_for_frame() -> status;
  auto               retirement_backlog() -> RetirementBacklog;
  auto               pending_retirements() const noexcept -> std::size_t;
  auto               wait_idle() -> status;
  auto               drain_retired_step() -> bool;
  auto
  readback_rgba(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<std::uint8_t>& out)
    -> status;
  auto readback_rgba16f(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<float>& out)
    -> status;
  auto telemetry() const -> FrameTelemetry;

 private:
  auto read_pixels(RenderTargetHandle, detail::ReadbackSize, std::vector<std::uint8_t>&) -> status;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

static_assert(render_backend<D3d12Backend>);

class D3d11Backend {
 public:
  static constexpr std::string_view backend_name     = "d3d11";
  static constexpr std::uint64_t    sdl_window_flags = 0;
  static auto                       probe(DeviceConfig const& config) -> bool;
  [[nodiscard]] static auto inspect_capabilities(DeviceConfig const& config, bool inspect_gpus) -> BackendStatus;
  [[nodiscard]] static auto supports_gpu(gpu_preference gpu) -> bool;
  D3d11Backend();
  ~D3d11Backend();
  D3d11Backend(D3d11Backend&&) noexcept;
  auto operator=(D3d11Backend&&) noexcept -> D3d11Backend&;
  auto initialize(DeviceConfig const& config) -> status;
  auto resize(std::uint32_t width, std::uint32_t height) -> status;

  [[nodiscard]] auto supports_texture(pixel_format format) const -> bool;
  auto               create_textures(std::span<TextureUpload const> uploads) -> result<std::vector<TextureHandle>>;

  auto create_texture(
    std::uint32_t              width,
    std::uint32_t              height,
    pixel_format               format,
    std::span<std::byte const> rgba,
    TextureDesc                desc = {}
  ) -> result<TextureHandle>;
  auto create_mesh(std::span<Vertex3d const> vertices, std::span<std::uint32_t const> indices) -> result<MeshHandle>;
  auto create_shader(shader::Program const& program) -> result<ShaderHandle>;
  auto destroy_shader(ShaderHandle handle) -> status;
  auto destroy_mesh(MeshHandle mesh) -> status;
  auto create_render_target(RenderTargetDesc desc) -> result<RenderTargetHandle>;
  auto destroy_texture(TextureHandle texture) -> status;
  auto create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle>;
  auto render_target_texture(RenderTargetHandle target) const -> result<TextureHandle>;
  auto destroy_render_target(RenderTargetHandle target) -> status;
  auto submit(RenderFrame const& frame) -> status;
  auto present() -> status;
  [[nodiscard]] auto extra_ready(bool pending, bool split = false) noexcept -> bool;
  [[nodiscard]] auto present_extra() noexcept -> result<bool>;
  auto               wait_for_frame() -> status;
  auto               retirement_backlog() -> RetirementBacklog;
  auto               pending_retirements() const noexcept -> std::size_t;
  auto               wait_idle() -> status;
  auto               drain_retired_step() -> bool;
  auto
  readback_rgba(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<std::uint8_t>& out)
    -> status;
  auto readback_rgba16f(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<float>& out)
    -> status;
  auto telemetry() const -> FrameTelemetry;

 private:
  friend auto simulate_d3d11_query_failure_for_test(D3d11Backend& backend) noexcept -> void;
  auto        read_pixels(RenderTargetHandle, detail::ReadbackSize, std::vector<std::uint8_t>&) -> status;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

auto simulate_d3d11_query_failure_for_test(D3d11Backend& backend) noexcept -> void;

static_assert(render_backend<D3d11Backend>);

struct VulkanSurfaceFormat {
  std::uint32_t format{};
  std::uint32_t color_space{};
};

[[nodiscard]] auto select_vulkan_hdr_surface_format(
  std::span<VulkanSurfaceFormat const>     formats,
  engine::FunctionRef<bool(std::uint32_t)> supports_transfer_dst
) -> std::optional<VulkanSurfaceFormat>;
[[nodiscard]] auto select_vulkan_sdr_surface_format(
  std::span<VulkanSurfaceFormat const>     formats,
  engine::FunctionRef<bool(std::uint32_t)> supports_blit_dst
) -> std::optional<VulkanSurfaceFormat>;

class VulkanBackend {
 public:
  static constexpr std::string_view backend_name     = "vulkan";
  static constexpr std::uint64_t    sdl_window_flags = 0x10000000ULL;
  static auto                       probe(DeviceConfig const& config) -> bool;
  [[nodiscard]] static auto inspect_capabilities(DeviceConfig const& config, bool inspect_gpus) -> BackendStatus;
  [[nodiscard]] static auto supports_gpu(gpu_preference gpu) -> bool;
  VulkanBackend();
  ~VulkanBackend();
  VulkanBackend(VulkanBackend&&) noexcept;
  auto operator=(VulkanBackend&&) noexcept -> VulkanBackend&;
  auto initialize(DeviceConfig const& config) -> status;
  auto resize(std::uint32_t width, std::uint32_t height) -> status;

  [[nodiscard]] auto supports_texture(pixel_format format) const -> bool;
  auto               create_textures(std::span<TextureUpload const> uploads) -> result<std::vector<TextureHandle>>;

  auto create_texture(
    std::uint32_t              width,
    std::uint32_t              height,
    pixel_format               format,
    std::span<std::byte const> rgba,
    TextureDesc                desc = {}
  ) -> result<TextureHandle>;
  auto create_mesh(std::span<Vertex3d const> vertices, std::span<std::uint32_t const> indices) -> result<MeshHandle>;
  auto create_shader(
    shader::Program const&            program,
    decltype(shader::translate_dxbc)& translate = shader::translate_dxbc
  ) -> result<ShaderHandle>;
  [[nodiscard]] auto warm_shader(ShaderHandle id, std::chrono::steady_clock::time_point deadline) -> bool;
  auto               destroy_shader(ShaderHandle handle) -> status;
  auto               destroy_mesh(MeshHandle mesh) -> status;
  auto               create_render_target(RenderTargetDesc desc) -> result<RenderTargetHandle>;
  auto               destroy_texture(TextureHandle texture) -> status;
  auto               create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle>;
  auto               render_target_texture(RenderTargetHandle target) const -> result<TextureHandle>;
  auto               destroy_render_target(RenderTargetHandle target) -> status;
  auto               submit(RenderFrame const& frame) -> status;
  auto               present() -> status;
  [[nodiscard]] auto extra_ready(bool pending, bool split = false) noexcept -> bool;
  [[nodiscard]] auto present_extra() noexcept -> result<bool>;
  auto               wait_for_frame() -> status;
  auto               retirement_backlog() -> RetirementBacklog;
  auto               pending_retirements() const noexcept -> std::size_t;
  auto               wait_idle() -> status;
  auto               drain_retired_step() -> bool;
  auto
  readback_rgba(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<std::uint8_t>& out)
    -> status;
  auto readback_rgba16f(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<float>& out)
    -> status;
  auto telemetry() const -> FrameTelemetry;

 private:
  friend auto disable_vulkan_depth_clamp_for_test(VulkanBackend& backend) noexcept -> void;
  auto        read_pixels(RenderTargetHandle, detail::ReadbackSize, std::vector<std::uint8_t>&) -> status;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

auto disable_vulkan_depth_clamp_for_test(VulkanBackend& backend) noexcept -> void;

static_assert(render_backend<VulkanBackend>);

class GlBackend {
 public:
  static constexpr std::string_view backend_name     = "opengl";
  static constexpr std::uint64_t    sdl_window_flags = 2ULL;
  static auto                       probe(DeviceConfig const& config) -> bool;
  [[nodiscard]] static auto inspect_capabilities(DeviceConfig const& config, bool inspect_gpus) -> BackendStatus;
  [[nodiscard]] static auto supports_gpu(gpu_preference gpu) -> bool;
  GlBackend();
  ~GlBackend();
  GlBackend(GlBackend&&) noexcept;
  auto operator=(GlBackend&&) noexcept -> GlBackend&;
  auto initialize(DeviceConfig const& config) -> status;
  auto resize(std::uint32_t width, std::uint32_t height) -> status;

  [[nodiscard]] auto supports_texture(pixel_format format) const -> bool;
  auto               create_textures(std::span<TextureUpload const> uploads) -> result<std::vector<TextureHandle>>;

  auto create_texture(
    std::uint32_t              width,
    std::uint32_t              height,
    pixel_format               format,
    std::span<std::byte const> rgba,
    TextureDesc                desc = {}
  ) -> result<TextureHandle>;
  auto create_mesh(std::span<Vertex3d const> vertices, std::span<std::uint32_t const> indices) -> result<MeshHandle>;
  auto create_shader(shader::Program const& program) -> result<ShaderHandle>;
  auto destroy_shader(ShaderHandle handle) -> status;
  auto destroy_mesh(MeshHandle mesh) -> status;
  auto create_render_target(RenderTargetDesc desc) -> result<RenderTargetHandle>;
  auto destroy_texture(TextureHandle texture) -> status;
  auto create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle>;
  auto render_target_texture(RenderTargetHandle target) const -> result<TextureHandle>;
  auto destroy_render_target(RenderTargetHandle target) -> status;
  auto submit(RenderFrame const& frame) -> status;
  auto present() -> status;
  [[nodiscard]] auto extra_ready(bool pending, bool split = false) noexcept -> bool;
  [[nodiscard]] auto present_extra() noexcept -> result<bool>;
  auto               wait_for_frame() -> status;
  auto               retirement_backlog() -> RetirementBacklog;
  auto               pending_retirements() const noexcept -> std::size_t;
  auto               wait_idle() -> status;
  auto               drain_retired_step() -> bool;
  auto
  readback_rgba(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<std::uint8_t>& out)
    -> status;
  auto readback_rgba16f(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<float>& out)
    -> status;
  auto telemetry() const -> FrameTelemetry;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

static_assert(render_backend<GlBackend>);

template<render_backend backend_type>
class Renderer {
 public:
  auto initialize(DeviceConfig const& config) -> status { return backend_.initialize(config); }

  auto resize(std::uint32_t width, std::uint32_t height) -> status { return backend_.resize(width, height); }

  [[nodiscard]] auto supports_texture(pixel_format format) const -> bool { return backend_.supports_texture(format); }

  auto create_textures(std::span<TextureUpload const> uploads) -> result<std::vector<TextureHandle>> {
    return backend_.create_textures(uploads);
  }

  auto create_texture(
    std::uint32_t              width,
    std::uint32_t              height,
    pixel_format               format,
    std::span<std::byte const> rgba,
    TextureDesc                desc = {}
  ) -> result<TextureHandle> {
    return backend_.create_texture(width, height, format, rgba, desc);
  }

  auto create_mesh(std::span<Vertex3d const> vertices, std::span<std::uint32_t const> indices) -> result<MeshHandle> {
    return backend_.create_mesh(vertices, indices);
  }

  [[nodiscard]] auto warm_shader(ShaderHandle id, std::chrono::steady_clock::time_point deadline) -> bool {
    if constexpr (requires { backend_.warm_shader(id, deadline); }) return backend_.warm_shader(id, deadline);
    return true;
  }

  auto create_shader(shader::Program const& program) -> result<ShaderHandle> { return backend_.create_shader(program); }

  auto destroy_shader(ShaderHandle handle) -> status { return backend_.destroy_shader(handle); }

  auto destroy_mesh(MeshHandle mesh) -> status { return backend_.destroy_mesh(mesh); }

  auto create_render_target(RenderTargetDesc desc) -> result<RenderTargetHandle> {
    return backend_.create_render_target(desc);
  }

  auto destroy_texture(TextureHandle texture) -> status { return backend_.destroy_texture(texture); }

  auto create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle> {
    return backend_.create_render_target(width, height);
  }

  auto render_target_texture(RenderTargetHandle target) const -> result<TextureHandle> {
    return backend_.render_target_texture(target);
  }

  auto destroy_render_target(RenderTargetHandle target) -> status { return backend_.destroy_render_target(target); }

  auto submit(RenderFrame const& frame) -> status { return backend_.submit(frame); }

  auto present() -> status { return backend_.present(); }

  [[nodiscard]] auto extra_ready(bool pending, bool split = false) noexcept -> bool {
    return backend_.extra_ready(pending, split);
  }

  [[nodiscard]] auto present_extra() noexcept -> result<bool> { return backend_.present_extra(); }

  auto wait_for_frame() -> status { return backend_.wait_for_frame(); }

  auto retirement_backlog() -> RetirementBacklog { return backend_.retirement_backlog(); }

  auto pending_retirements() const noexcept -> std::size_t { return backend_.pending_retirements(); }

  auto wait_idle() -> status { return backend_.wait_idle(); }

  auto drain_retired_step() -> bool { return backend_.drain_retired_step(); }

  auto
  readback_rgba(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<std::uint8_t>& out)
    -> status {
    return backend_.readback_rgba(target, width, height, out);
  }

  auto readback_rgba16f(RenderTargetHandle target, std::uint32_t& width, std::uint32_t& height, std::vector<float>& out)
    -> status {
    return backend_.readback_rgba16f(target, width, height, out);
  }

  auto telemetry() const -> FrameTelemetry { return backend_.telemetry(); }

 private:
  backend_type backend_;
};
}  // namespace engine::graphics

// Internal draw contracts shared by the concrete backends.
namespace engine::graphics::detail {
enum class stream_kind : std::uint8_t { triangles, sprites, mesh, present };

enum class sampling : std::uint8_t { generic, solid_or_point_linear, filtered_bicubic, object_custom_or_aniso };

[[nodiscard]] constexpr auto sampling_for(sampler_mode mode) noexcept -> sampling {
  if (mode == sampler_mode::bicubic_wrap) return sampling::filtered_bicubic;
  if (mode >= sampler_mode::object_first || mode == sampler_mode::anisotropic_wrap)
    return sampling::object_custom_or_aniso;
  return sampling::solid_or_point_linear;
}

struct PipelineKey {
  stream_kind   kind{};
  blend_mode    blend{};
  unsigned      samples{1};
  bool          test{}, write{};
  cull_mode     cull{};
  unsigned      technique{}, pass{};
  topology      primitive{};
  bool          skin{};
  blend_profile profile{};
  bool          projected{}, wireframe{};
  pixel_format  format{};
  sampling      path{};
  bool          fused{};

  [[nodiscard]] constexpr auto for_target(pixel_format f) const -> PipelineKey {
    auto key   = *this;
    key.format = f;
    if (f == pixel_format::rgba16_float && blend == blend_mode::inv_destrgb) key.blend = blend_mode::opaque;
    return key;
  }

  [[nodiscard]] constexpr auto depth_clip() const noexcept -> bool {
    return projected || kind == stream_kind::mesh || kind == stream_kind::present;
  }

  auto operator<=>(PipelineKey const&) const = default;
};

inline auto prewarm_core(pixel_format format, auto&& prepare) -> bool {
  using enum blend_mode;
  for (auto kind: {stream_kind::triangles, stream_kind::sprites})
    for (auto blend:
         {opaque,
          alpha,
          add_rgb,
          add_argb,
          multiply,
          subtract,
          shadow,
          inv_destrgb,
          alpha_inv,
          premultiplied_alpha,
          lighten})
      for (auto profile: {blend_profile::native, blend_profile::ph3_legacy, blend_profile::ph3sx_separate})
        for (int depth: {0, 1, 2}) {
          PipelineKey key{kind, blend, 1, depth > 0, depth == 2};
          key.profile = profile;
          key.format  = format;
          key.path    = sampling::solid_or_point_linear;
          if (!prepare(key)) return false;
          if (!depth && (blend == alpha || blend == add_argb || blend == premultiplied_alpha)) {
            key.path = sampling::filtered_bicubic;
            if (!prepare(key)) return false;
            if (profile != blend_profile::ph3_legacy) {
              key.fused = true;
              if (!prepare(key)) return false;
            }
          }
        }
  for (auto blend: {opaque, alpha, add_rgb, add_argb})
    for (bool write: {false, true}) {
      auto key{
        PipelineKey{stream_kind::mesh, blend, 1, true, write}
        .for_target(format)
      };
      key.path = sampling::object_custom_or_aniso;
      if (!prepare(key)) return false;
    }
  return format != pixel_format::rgba16_float || prepare(PipelineKey{stream_kind::present, lighten}.for_target(format));
}

inline auto prewarm_effect(ShaderHandle shader_id, shader::Program const& program, pixel_format format, auto&& prepare)
  -> bool {
  ShaderBinding b{.shader = shader_id};
  for (auto const& technique: program.techniques) {
    b.pass = 0;
    for (; b.pass < technique.passes.size(); ++b.pass) {
      for (auto kind: {stream_kind::triangles, stream_kind::sprites})
        for (auto blend: {blend_mode::opaque, blend_mode::alpha, blend_mode::add_rgb, blend_mode::add_argb}) {
          PipelineKey key{kind, blend};
          key.format = format;
          for (auto profile: {blend_profile::native, blend_profile::ph3_legacy, blend_profile::ph3sx_separate}) {
            key.profile = profile;
            if (!prepare(key, b)) return false;
          }
        }
    }
    ++b.technique;
  }
  return true;
}

inline auto sprite_key(DrawSprites2d const& draw, unsigned samples) -> PipelineKey {
  PipelineKey key{stream_kind::sprites, draw.blend, samples};
  if (!draw.shader.shader.generation) key.path = sampling_for(draw.sampler);
  key.profile = draw.profile;
  return key;
}

// Legacy RGB-only draws ignore vertex alpha (2). Other RGB additions keep alpha
// for testing and output, but their texture RGB is independent of coverage (3).
inline auto texture_alpha(blend_mode blend, blend_profile profile, alpha_scope scope = {}) -> unsigned {
  if (
    profile == blend_profile::ph3_legacy
    && (blend == blend_mode::opaque || blend == blend_mode::add_rgb || blend == blend_mode::multiply || blend == blend_mode::shadow)
  )
    return 2;
  if (blend == blend_mode::alpha_inv) return 4;
  if (scope == alpha_scope::premultiplied) return 1;
  return blend == blend_mode::add_rgb ? 3u : 0u;
}

// Draw shaders reuse the present-only hdr_params register for 2D vertex UV bounds.
// Instanced sprites supply their own rectangle. Projected and scrolling UVs wrap.
inline auto mesh_key(DrawMesh3d const& draw, unsigned samples) -> PipelineKey {
  PipelineKey key{stream_kind::mesh, draw.blend, samples, draw.depth_test, draw.depth_write, draw.cull};
  key.path    = sampling_for(draw.sampler);
  key.profile = draw.profile;
  return key;
}

inline auto draw_key(Draw2d const& draw, unsigned samples) -> PipelineKey {
  PipelineKey key{
    draw.instances.empty() ? stream_kind::triangles : stream_kind::sprites,
    draw.blend,
    samples,
    draw.depth_test,
    draw.depth_write,
    draw.cull,
    0,
    0,
    draw.primitive,
    !draw.skin.empty(),
    draw.profile,
    draw.projected,
    draw.wireframe
  };
  if (!draw.generic_sampling && !draw.shader.shader.generation && !key.skin) key.path = sampling_for(draw.sampler);
  // Preweight RGB in the shader, preserving the profile-specific alpha equation.
  key.fused = draw.scope == alpha_scope::premultiplied
           && key.path != sampling::generic
           && draw.texture.generation
           && draw.profile != blend_profile::ph3_legacy
           && !draw.projected
           && !draw.glyph
           && (draw.blend == blend_mode::alpha
               || draw.blend == blend_mode::add_argb
               || draw.blend == blend_mode::premultiplied_alpha);
  return key;
}

struct Extent {
  unsigned width{}, height{};
};

[[nodiscard]] constexpr auto clamp_region(Region const& r, Extent bounds) noexcept -> Region {
  auto const w = static_cast<int>(bounds.width), h = static_cast<int>(bounds.height);
  auto const left = std::ranges::clamp(r.left, 0, w), top = std::ranges::clamp(r.top, 0, h);
  return {left, top, std::ranges::clamp(r.right, left, w), std::ranges::clamp(r.bottom, top, h)};
}

[[nodiscard]] constexpr auto nonempty(Region r) noexcept -> bool { return r.right > r.left && r.bottom > r.top; }

[[nodiscard]] constexpr auto pass_scissor(Region viewport, Extent size) noexcept -> Region {
  return nonempty(viewport) ? clamp_region(viewport, size)
                            : Region{0, 0, static_cast<int>(size.width), static_cast<int>(size.height)};
}

[[nodiscard]] constexpr auto draw_scissor(Region clip, Region draw) noexcept -> Region {
  if (!nonempty(draw)) return clip;
  return {
    std::ranges::max(clip.left, draw.left),
    std::ranges::max(clip.top, draw.top),
    std::ranges::min(clip.right, draw.right),
    std::ranges::min(clip.bottom, draw.bottom)
  };
}

// Adjacent indexed commands may share the vertex binding, including its screen-space Z conversion.
struct VertexBinding {
  Draw2d const* previous{};

  auto reuse(Draw2d const& draw) noexcept -> bool {
    auto const* last = std::exchange(previous, draw.indices.empty() ? nullptr : &draw);
    return previous
        && last
        && last->projected == draw.projected
        && last->stream().data() == draw.stream().data()
        && last->stream().size() == draw.stream().size();
  }
};

// Resolve t0 identically when validating and when copying SRVs.
inline auto sampled_texture(ShaderBinding const& binding, TextureHandle fallback, unsigned slot) -> TextureHandle {
  auto t = binding.textures[slot];
  return slot == 0 && !t.generation ? fallback : t;
}

// Sessions resolve inverse reads in-place with their preallocated feedback surface.
// Standalone submissions allocate a transient snapshot only for unprepared FP16 inversions.
auto submit_inverse(auto& api, auto& backend, RenderFrame const& input) -> std::optional<status> {
  auto hdr = [&](RenderTargetHandle target) {
    auto* s = backend.find(target);
    return s && s->format == pixel_format::rgba16_float;
  };
  auto inverse        = [](auto const& draw) { return draw.blend == blend_mode::inv_destrgb; };
  auto needs_snapshot = [&](RenderPass const& pass) {
    return pass.target.generation
        && !pass.backdrop.generation
        && hdr(pass.target)
        && (std::ranges::any_of(pass.draws, inverse)
            || std::ranges::any_of(pass.sprites, inverse)
            || std::ranges::any_of(pass.meshes, inverse));
  };
  if (!std::ranges::any_of(input.passes, needs_snapshot)) return {};
  auto                            frame = input;
  std::vector<RenderTargetHandle> scratch;
  bool                            failed{};
  snapshot_feedback(frame, [](RenderTargetHandle h) {
    return TextureHandle{h.index, h.generation};
  }, [&](RenderTargetHandle target) {
    auto* s = backend.find(target);
    if (s) {
      auto tmp = api.create_render_target({s->width, s->height, false, 1, s->format});
      if (tmp) return scratch.emplace_back(*tmp);
    }
    failed = true;
    return RenderTargetHandle{};
  }, hdr);
  status result = failed ? status{std::unexpected(error::platform_unavailable)} : api.submit(frame);
  for (auto h: scratch)
    if (!api.destroy_render_target(h)) return status{std::unexpected(error::platform_unavailable)};
  return result;
}

struct SubtractionRun {
  bool pending{};

  auto finish_before(blend_mode next) noexcept -> bool {
    bool const sub = subtractive(next);
    return std::exchange(pending, sub) && !sub;
  }
};

inline auto floor_key(unsigned samples) -> PipelineKey {
  return PipelineKey{stream_kind::present, blend_mode::lighten, samples}.for_target(pixel_format::rgba16_float);
}

inline auto floor_count(RenderPass const& pass) -> unsigned {
  SubtractionRun run;
  unsigned       count{};
  auto           scan = [&](auto const& stream) {
    for (auto const& draw: stream)
      if (run.finish_before(draw.blend)) ++count;
  };
  scan(pass.meshes);
  scan(pass.draws);
  scan(pass.sprites);
  return count + static_cast<unsigned>(run.pending);
}

auto validate_frame(auto& backend, RenderFrame const& frame, std::size_t* index_bytes = nullptr)
  -> result<std::size_t> {
  std::size_t bytes{};
  unsigned    draws{};
  for (auto const& pass: frame.passes) {
    auto* surface = backend.destination(pass.target);
    if (!surface) return std::unexpected(error::invalid_handle);
    auto const samples = surface->output().samples;
    if (!(pass.emissive_gain >= 0 && pass.emissive_gain <= 3)) return std::unexpected(error::invalid_argument);
    if (pass.copy_source != RenderTargetHandle{}) {
      auto const* source = backend.find(pass.copy_source);
      if (!source || !pass.target.generation) return std::unexpected(error::invalid_handle);
      if (
        source->format != surface->format
        || source == surface
        || pass.clear.enabled
        || pass.clear_depth.enabled
        || samples != 1
        || source->width != surface->width
        || source->height != surface->height
        || !pass.draws.empty()
        || !pass.sprites.empty()
        || !pass.meshes.empty()
      )
        return std::unexpected(error::invalid_argument);
      continue;
    }
    auto const valid_texture = [&](TextureHandle t) {
      if (t == TextureHandle{}) return true;
      auto* source = backend.find(t);
      return source && source != surface;
    };
    if (!valid_texture(pass.backdrop)) return std::unexpected(error::invalid_handle);
    if (surface->format == pixel_format::rgba16_float) {
      auto count = floor_count(pass);
      draws     += count;
      if (draws > submission_capacity) return std::unexpected(error::invalid_argument);
      if (count && !backend.prepare(floor_key(samples))) return std::unexpected(error::platform_unavailable);
    }
    auto const validate_binding = [&](ShaderBinding const& binding, TextureHandle fallback) -> status {
      if (binding.shader == ShaderHandle{}) {
        if (
          binding.technique
          || binding.pass
          || !binding.cbuffer_bytes.empty()
          || std::ranges::any_of(binding.textures, [](auto h) { return h != TextureHandle{}; })
        )
          return std::unexpected(error::invalid_argument);
        return {};
      }
      if (!backend.valid_shader(binding.shader)) return std::unexpected(error::invalid_handle);
      for (unsigned i = 0; i < 8u; ++i)
        if (!valid_texture(sampled_texture(binding, fallback, i))) return std::unexpected(error::invalid_handle);
      auto const& techniques = backend.effects[binding.shader.index].program.techniques;
      if (binding.technique >= techniques.size()) return std::unexpected(error::invalid_argument);
      auto const& passes = techniques[binding.technique].passes;
      if (binding.pass >= passes.size() || binding.cbuffer_bytes.size() != passes[binding.pass].cbuffer_size)
        return std::unexpected(error::invalid_argument);
      if (!binding.cbuffer_bytes.empty()) bytes += 255 + ((binding.cbuffer_bytes.size() + 255) & ~std::size_t{255});
      return {};
    };
    auto const append = [&](auto const& data) {
      auto const size = data.size() * sizeof(data.front());
      if (!size || size > std::numeric_limits<unsigned>::max() || ++draws > submission_capacity) return false;
      bytes += size;
      return true;
    };
    if (surface->depth && pass.clear_depth.enabled && !(pass.clear_depth.depth >= 0 && pass.clear_depth.depth <= 1))
      return std::unexpected(error::invalid_argument);
    for (auto const& draw: pass.meshes) {
      if (!backend.valid_mesh(draw.mesh) || !valid_texture(draw.texture)) return std::unexpected(error::invalid_handle);
      if (
        ++draws > submission_capacity
        || static_cast<unsigned>(draw.blend) >= blend_count
        || draw.cull > cull_mode::back
        || (draw.sampler > sampler_mode::bicubic_wrap && draw.sampler < sampler_mode::object_first)
        || draw.sampler > sampler_mode::object_last
        || ((draw.depth_test || draw.depth_write) && !surface->depth)
        || (draw.fog_enable && pass.fog.enabled && (!std::isfinite(pass.fog.start) || !std::isfinite(pass.fog.end)))
      )
        return std::unexpected(error::invalid_argument);
      if (!backend.prepare(mesh_key(draw, samples).for_target(surface->format)))
        return std::unexpected(error::platform_unavailable);
    }
    VertexBinding binding;
    for (auto const& draw: pass.draws) {
      if (!valid_texture(draw.texture)) return std::unexpected(error::invalid_handle);
      if (
        static_cast<unsigned>(draw.blend) >= blend_count
        || draw.cull > cull_mode::back
        || draw.comparison < alpha_compare::never
        || draw.comparison > alpha_compare::always
        || !std::isfinite(draw.alpha_threshold)
        || (draw.fog.enabled && (!std::isfinite(draw.fog.start) || !std::isfinite(draw.fog.end)))
      )
        return std::unexpected(error::invalid_argument);
      if (
        draw.primitive > topology::points
        || (draw.sampler > sampler_mode::bicubic_wrap && draw.sampler < sampler_mode::object_first)
        || draw.sampler > sampler_mode::object_last
        || ((draw.depth_test || draw.depth_write) && !surface->depth)
      )
        return std::unexpected(error::invalid_argument);
      auto const group = draw.primitive == topology::triangles      ? 3u
                       : draw.primitive == topology::triangle_strip ? 1u
                       : draw.primitive == topology::lines          ? 2u
                                                                    : 1u;
      bool const reuse = binding.reuse(draw);
      if (!draw.indices.empty()) {
        auto const vertices = draw.stream();
        if (
          vertices.empty()
          || !draw.skin.empty()
          || !draw.instances.empty()
          || draw.instance_count
          || draw.indices.size() % group
          || draw.indices.size() > std::numeric_limits<unsigned>::max() / 2
          || (reuse ? ++draws > submission_capacity : !append(vertices))
        )
          return std::unexpected(error::invalid_argument);
        for (auto index: draw.indices) {
          auto const vertex = std::int64_t{draw.base_vertex} + index;
          if (vertex < 0 || static_cast<std::size_t>(vertex) >= vertices.size())
            return std::unexpected(error::invalid_argument);
        }
        if (index_bytes) *index_bytes += draw.indices.size_bytes();
        else bytes += (draw.indices.size_bytes() + 3) & ~std::size_t{3};
      } else if (!draw.instances.empty()) {
        if (
          !draw.stream().empty()
          || !draw.skin.empty()
          || draw.projected
          || draw.depth_test
          || draw.depth_write
          || draw.shader.shader.generation
          || draw.primitive != topology::triangles
          || !append(draw.instances)
        )
          return std::unexpected(error::invalid_argument);
        for (auto const& item: draw.instances)
          if (
            item.mode > sprite_mode::transformed_quad
            || (item.mode != sprite_mode::solid && item.mode != sprite_mode::transformed_quad && !draw.texture.generation && !draw.shader.shader.generation)
          )
            return std::unexpected(error::invalid_argument);
      } else if (draw.skin.empty()) {
        if (draw.stream().size() % group || !append(draw.stream())) return std::unexpected(error::invalid_argument);
      } else if (draw.skin.size() % group || !draw.shader.shader.generation || !append(draw.skin))
        return std::unexpected(error::invalid_argument);
      if (auto ok = validate_binding(draw.shader, draw.texture); !ok) return std::unexpected(ok.error());
      if (!backend.prepare(draw_key(draw, samples).for_target(surface->format), draw.shader))
        return std::unexpected(error::platform_unavailable);
    }
    for (auto const& draw: pass.sprites) {
      if (!valid_texture(draw.texture)) return std::unexpected(error::invalid_handle);
      if (
        static_cast<unsigned>(draw.blend) >= blend_count
        || draw.comparison < alpha_compare::never
        || draw.comparison > alpha_compare::always
        || !std::isfinite(draw.alpha_threshold)
        || !append(draw.instances)
        || (draw.sampler > sampler_mode::bicubic_wrap && draw.sampler < sampler_mode::object_first)
        || draw.sampler > sampler_mode::object_last
        || draw.scope > alpha_scope::premultiplied
      )
        return std::unexpected(error::invalid_argument);
      for (auto const& item: draw.instances)
        if (
          item.mode > sprite_mode::gradient_glyph
          || (item.mode != sprite_mode::solid && !draw.texture.generation && !draw.shader.shader.generation)
        )
          return std::unexpected(error::invalid_argument);
      if (auto ok = validate_binding(draw.shader, draw.texture); !ok) return std::unexpected(ok.error());
      if (!backend.prepare(sprite_key(draw, samples).for_target(surface->format), draw.shader))
        return std::unexpected(error::platform_unavailable);
    }
  }
  for (auto const& pass: frame.presents) {
    auto* out = backend.destination(pass.destination);
    if (!out || !backend.find(pass.source) || pass.source == pass.destination)
      return std::unexpected(error::invalid_handle);
    auto const& hdr = pass.config.hdr;
    if (
      hdr.style > hdr_style::cinema_soft
      || hdr.mode > hdr_mode::on
      || pass.config.output_override > hdr_output::hdr10_pq
      || !(hdr.paper_white_nits == 0 || (hdr.paper_white_nits >= 80 && hdr.paper_white_nits <= 500))
      || !(hdr.peak_nits == 0 || (hdr.peak_nits >= 250 && hdr.peak_nits <= 10000))
      || !(hdr.black_nits == -1.f || (hdr.black_nits >= 0 && hdr.black_nits <= 2))
      || pass.config.calibration_step > 3
      || !(pass.config.calibration_white_nits >= 0 && pass.config.calibration_white_nits <= 500)
      || !(hdr.boost >= 0 && hdr.boost <= 2)
      || !(hdr.saturation >= 0.5f && hdr.saturation <= 1.5f)
      || !(hdr.ui_nits == 0 || (hdr.ui_nits >= 80 && hdr.ui_nits <= 500))
      || ++draws > submission_capacity
      || pass.config.filter > present_filter::easu
      || pass.config.aa > present_aa::fxaa
      || !std::isfinite(pass.config.cas_sharpness)
      || !std::isfinite(pass.config.fxaa_strength)
    )
      return std::unexpected(error::invalid_argument);
    if (!backend.prepare(
          PipelineKey{stream_kind::present, blend_mode::opaque, out->output().samples}.for_target(out->format)
        ))
      return std::unexpected(error::platform_unavailable);
  }
  return bytes;
}

export struct alignas(16) Constants {
  math::Mat4              projection{}, model_view{};
  std::array<unsigned, 4> control{};
  math::Color             fog{};
  std::array<float, 4>    options{};
  std::array<float, 4>    pixel_scale{1, 1, 0, 0};
  std::array<float, 4>    hdr_params{}, hdr_balance{};
  std::array<float, 4>    inv_tex_size{0.f, 0.f, 1.f, 1.f};
};

struct PresentViewport {
  float x, y, width, height;
};

[[nodiscard]] inline auto
present_viewport(PresentConfig const& config, float w, float h, float dw, float dh, Constants& values) noexcept
  -> PresentViewport {
  auto const sx = dw / w, sy = dh / h;
  auto       scale   = std::ranges::min(sx, sy);
  auto const integer = config.filter == present_filter::integer_nearest;
  if (integer && scale >= 1) scale = std::floor(scale);
  values.control = {static_cast<unsigned>(config.filter), config.aa == present_aa::fxaa, config.enable_cas, 0};
  values.options = {
    config.stretch_fill ? sx : scale,
    config.stretch_fill ? sy : scale,
    std::ranges::clamp(config.cas_sharpness, 0.f, 1.f),
    std::ranges::clamp(config.fxaa_strength, 0.f, 1.f)
  };
  if (config.stretch_fill) return {0.f, 0.f, dw, dh};
  auto const x = (dw - w * scale) * .5f, y = (dh - h * scale) * .5f;
  return {integer ? std::floor(x) : x, integer ? std::floor(y) : y, w * scale, h * scale};
}

// control.w bits 1..4 store the comparison. Keep present and effect contracts unchanged.
constexpr unsigned discard_zero_alpha{1u << 5u}, unorm_coverage{1u << 6u}, fused_coverage{1u << 7u};

inline auto bind_atlas(Constants& values, PipelineKey const& key, TextureHandle texture, auto const& surfaces) -> void {
  if (texture.generation) {
    auto const& atlas{surfaces[texture.index]};
    auto const  w{static_cast<float>(atlas.width)}, h{static_cast<float>(atlas.height)};
    values.inv_tex_size = {1.f / w, 1.f / h, w, h};
    if (key.path != sampling::generic && atlas.format == pixel_format::rgba8_unorm) values.control[3] |= unorm_coverage;
  }
  if (key.path == sampling::generic) return;
  if (!key.write && values.hdr_balance[3] <= 0 && zero_alpha_identity(key.blend))
    values.control[3] |= discard_zero_alpha;
  if (key.fused) values.control[3] |= fused_coverage;
}

constexpr auto encoding(pixel_format format) noexcept -> hdr_output {
  return format == pixel_format::rgba16_float  ? hdr_output::scrgb
       : format == pixel_format::rgb10a2_unorm ? hdr_output::hdr10_pq
                                               : hdr_output::sdr;
}

constexpr auto target_format(hdr_output output) noexcept -> pixel_format {
  return output == hdr_output::scrgb    ? pixel_format::rgba16_float
       : output == hdr_output::hdr10_pq ? pixel_format::rgb10a2_unorm
                                        : pixel_format::rgba8_unorm;
}

inline auto set_hdr(Constants& values, PresentConfig const& cfg, pixel_format format, DisplayHdrInfo const& display)
  -> void {
  auto const h      = resolve_hdr(cfg.hdr, display);
  values.control[3] = std::to_underlying(cfg.output_override.value_or(encoding(format)));
  values.hdr_params = {
    h.paper_white_nits / 80.f,
    std::ranges::max(h.peak_nits, h.paper_white_nits) / 80.f,
    h.black_nits / 80.f,
    h.saturation
  };
  values.pixel_scale[2] = std::ranges::max(1.f, cfg.canvas_scale);
  values.pixel_scale[3] = static_cast<float>(cfg.calibration_step);
  values.hdr_balance    = {
    static_cast<float>(std::to_underlying(h.style)),
    h.ui_nits / 80.f,
    h.peak_nits / 80.f,
    cfg.calibration_white_nits / 80.f
  };
}

inline auto set_draw_light(
  Constants&        values,
  RenderPass const& pass,
  pixel_format      format,
  blend_mode        blend,
  bool              pre_encoded = false
) -> void {
  if (format == pixel_format::rgba16_float && blend == blend_mode::inv_destrgb && pass.backdrop.generation)
    values.hdr_balance[3] = 1.f;
  if (format == pixel_format::rgba16_float && (blend == blend_mode::add_rgb || blend == blend_mode::add_argb))
    values.hdr_balance[0] = blend == blend_mode::add_argb ? -pass.emissive_gain : pass.emissive_gain;
  if (pass.ui_nits > 0 && !pre_encoded) {
    values.hdr_balance[1] = pass.ui_nits / 80.f;
    values.hdr_balance[2] = static_cast<float>(std::to_underlying(encoding(format)));
  }
}

auto configure_swap(
  void*           swap,
  hdr_mode        mode,
  SDL_Window*     window,
  unsigned        count,
  unsigned        width,
  unsigned        height,
  unsigned        flags,
  FrameTelemetry& stats
) -> long;

inline auto unpack_float(std::vector<std::uint8_t> const& bytes, std::vector<float>& out) -> void {
  out.resize(bytes.size() / 2);
  for (std::size_t i = 0; i < out.size(); ++i) {
    auto     bits = static_cast<unsigned>(bytes[2 * i]) | (static_cast<unsigned>(bytes[2 * i + 1]) << 8u);
    unsigned exp = (bits >> 10u) & 31u, mant = bits & 1023u;
    auto     value = exp == 0 ? static_cast<float>(mant) * 0x1p-24f
                              : std::bit_cast<float>(((exp == 31 ? 255u : exp + 112u) << 23u) | (mant << 13u));
    out[i]         = (bits & 0x8000u) ? -value : value;
  }
}

inline auto convert_readback(pixel_format format, std::vector<std::uint8_t>& bytes) -> void {
  if (format == pixel_format::rgba16_float) {
    std::vector<float> values;
    unpack_float(bytes, values);
    bytes.resize(values.size());
    std::ranges::transform(values, bytes.begin(), [](float v) {
      return static_cast<std::uint8_t>(std::lround(std::ranges::clamp(std::isfinite(v) ? v : 0.f, 0.f, 1.f) * 255.f));
    });
  } else if (format == pixel_format::rgb10a2_unorm) {
    for (std::size_t i = 0; i < bytes.size(); i += 4) {
      std::array<std::uint8_t, 4> pixel{};
      std::ranges::copy_n(bytes.data() + i, 4, pixel.begin());
      auto bits = std::bit_cast<unsigned>(pixel);
      for (unsigned c = 0; c < 3; ++c)
        bytes[i + c] = static_cast<std::uint8_t>((((bits >> (10 * c)) & 1023u) * 255 + 511) / 1023);
      bytes[i + 3] = static_cast<std::uint8_t>((bits >> 30u) * 85);
    }
  }
}

inline constexpr unsigned scene_words = sizeof(Constants) / sizeof(float);

[[nodiscard]] inline auto logical_pixel_scale(RenderPass const& pass, float width, float height) noexcept
  -> std::array<float, 4> {
  return {
    pass.logical_width > 0 ? pass.logical_width / width : 1,
    pass.logical_height > 0 ? pass.logical_height / height : 1,
    0,
    0
  };
}

static_assert(
  std::is_standard_layout_v<Constants>
  && sizeof(Constants) == 60 * sizeof(float)
  && alignof(Constants) == 16
  && sizeof(math::Mat4) * 2 + sizeof(std::array<unsigned, 4>) + sizeof(math::Color) + sizeof(std::array<float, 4>) * 4
       == 56 * sizeof(float)
);

inline auto next_level(std::span<std::byte const> rgba, Extent parent, unsigned channels) -> std::vector<std::byte> {
  auto const [parent_width, parent_height] = parent;
  auto const width = std::ranges::max(1u, parent_width / 2), height = std::ranges::max(1u, parent_height / 2);
  // Partition odd dimensions as well, so the last row and column contribute.
  std::vector<std::byte> filtered(std::size_t{width} * height * channels);
  for (unsigned y = 0; y < height; ++y)
    for (unsigned x = 0; x < width; ++x) {
      auto const left = x * parent_width / width, right = (x + 1) * parent_width / width;
      auto const top = y * parent_height / height, bottom = (y + 1) * parent_height / height;
      auto const count = std::ranges::max(1u, (right - left) * (bottom - top));
      for (unsigned c = 0; c < channels; ++c) {
        unsigned sum{};
        for (auto j = top; j < bottom; ++j)
          for (auto i = left; i < right; ++i)
            sum += std::to_integer<unsigned>(rgba[(j * parent_width + i) * channels + c]);
        filtered[(y * width + x) * channels + c] = static_cast<std::byte>((sum + count / 2) / count);
      }
    }
  return filtered;
}
}  // namespace engine::graphics::detail
