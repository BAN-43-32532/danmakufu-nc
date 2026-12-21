export module dnc.engine.geometry;
import std;
import dnc.engine.math;
import dnc.engine.render_types;
import dnc.engine.render_session;

export namespace engine::session {
struct Rect {
  double left{}, top{}, right{}, bottom{};
};

struct Extent {
  int width{}, height{};
};

struct Camera3D {
  math::Vec3         pos_{};
  float              radius_{500}, angleAzimuth_{15}, angleElevation_{45};
  math::Mat4         matProjection_{};
  float              yaw_{}, pitch_{}, roll_{};
  double             clipNear_{10}, clipFar_{2000};
  Extent             screen{};
  void               reset() noexcept;
  [[nodiscard]] auto position() const -> math::Vec3;
  [[nodiscard]] auto view() const -> math::Mat4;
  void               set_projection(float width, float height, float near_z, float far_z);
  [[nodiscard]] auto project(math::Vec3 pos) const -> math::Vec2;
  [[nodiscard]] static auto
  world_to_screen(math::Vec3 pos, Extent screen, math::Mat4 const& view, math::Mat4 const& projection) -> math::Vec2;
};

struct Camera2D {
  bool                      bEnable_{};
  math::Vec2                pos_{400, 300};
  double                    ratioX_{1}, ratioY_{1}, angleZ_{};
  Viewport                  clip{};
  void                      reset(Extent size, std::optional<math::Vec2> focus = {});
  [[nodiscard]] static auto left_top(math::Vec2 focus, double ratio_x, double ratio_y, Viewport clip) -> math::Vec2;

  [[nodiscard]] auto origin() const -> math::Vec2 { return left_top(pos_, ratioX_, ratioY_, clip); }

  [[nodiscard]] auto matrix() const -> math::Mat4;
};

struct Transform3D {
  math::Vec3         position_{}, angle_{}, scale_{1, 1, 1};
  math::Mat4         matRelative_{math::identity()};
  [[nodiscard]] auto changed() const noexcept -> bool;
  [[nodiscard]] auto local(math::Mat4 const* billboard = nullptr) const -> math::Mat4;
  [[nodiscard]] auto calculate_world_matrix(math::Vec2 camera_origin = {}, bool permit_camera = false) const
    -> math::Mat4;
  [[nodiscard]] auto screen_matrix(RenderSession const& session, math::Mat4 const* camera) const -> math::Mat4;
  static void        coordinate_matrices(RenderSession& session);
};

[[nodiscard]] auto primitive_count(Primitive type, int vertices) noexcept -> int;
void               submit(RenderSession& session, VertexStream stream, std::shared_ptr<GpuImage> const& image);
[[nodiscard]] auto pack_argb(int a, int r, int g, int b) noexcept -> PackedColor;
[[nodiscard]] auto replace_rgb(PackedColor color, int r, int g, int b) noexcept -> PackedColor;
[[nodiscard]] auto replace_alpha(PackedColor color, int alpha) noexcept -> PackedColor;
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
  std::vector<short> indices;

  void set_vertex_count(int n) {
    if (n < 0) return;
    auto dest = this->resize(static_cast<std::size_t>(n));
    for (auto& v: dest) {
      v.position = {};
      v.texcoord = {};
      if constexpr (std::same_as<V, NormalVertex>) v.normal = {};
      else v.diffuse_color = 0xffffffffu;
    }
  }

  auto vertex_count() const noexcept -> int { return static_cast<int>(this->count); }

  auto vertex(int i) -> V* { return static_cast<unsigned>(i) < this->count ? &this->vertices()[i] : nullptr; }

  void set_vertex(int i, V const& v) {
    if (auto* p = vertex(i)) *p = v;
  }

  // Vertex setters keep the index first, as required by the script interface.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void set_vertex_position(int i, float x, float y, float z = 1.f, float w = 1.f) {
    if (auto* p = vertex(i)) {
      if constexpr (std::same_as<V, TransformedVertex>) p->position = {x - .5f, y - .5f, z, w};
      else p->position = {x - .5f, y - .5f, z};
    }
  }

  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void set_vertex_uv(int i, float u, float v) {
    if (auto* p = vertex(i)) p->texcoord = {u, v};
  }

  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void set_vertex_color(int i, PackedColor value) {
    if (auto* p = vertex(i)) p->diffuse_color = value;
  }

  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void set_vertex_alpha(int index, int alpha) {
    if (auto* p = vertex(index)) p->diffuse_color = replace_alpha(p->diffuse_color, alpha);
  }

  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void set_vertex_rgb(int i, int r, int g, int b) {
    if (auto* p = vertex(i)) p->diffuse_color = replace_rgb(p->diffuse_color, r, g, b);
  }

  void set_rgb(PackedColor value) {
    for (auto& v: this->vertices()) v.diffuse_color = (v.diffuse_color & 0xff000000u) | (value & 0xffffffu);
  }

  void set_alpha(int a) {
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

  void set_source_rect(Rect rect, Extent size) {
    if (size.width <= 0 || size.height <= 0) return;
    for (int i = 0; i < 4; ++i) {
      auto p = corner(rect, i);
      set_vertex_uv(i, p.x / static_cast<float>(size.width), p.y / static_cast<float>(size.height));
    }
  }

  void set_dest_rect(Rect rect) {
    for (int i = 0; i < 4; ++i) {
      auto p = corner(rect, i);
      set_vertex_position(i, p.x, p.y, std::same_as<V, TransformedVertex> ? 1.f : 0.f);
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

  void submit_to(RenderSession& session, Primitive type, std::shared_ptr<GpuImage> const& image, bool linear = false) {
    submit(session, stream(type, this->vertices(), false, linear), image);
  }
};

struct Primitive2DBuffer: PrimitiveBuffer<TransformedVertex> {
  VertexStorage<TransformedVertex> transformed;
  void                             set_dest_center(Extent size);
  [[nodiscard]] auto               dest_rect() -> Rect;
  [[nodiscard]] static auto        expand(
    std::span<TransformedVertex const> input,
    VertexStorage<TransformedVertex>&  scratch,
    Transform3D const&                 transform,
    math::Mat4 const*                  camera,
    bool                               apply_local = true
  ) -> std::span<TransformedVertex const>;

  auto expand(Transform3D const& transform, math::Mat4 const* camera = nullptr) -> std::span<TransformedVertex const> {
    return expand(vertices(), transformed, transform, camera);
  }
};

struct SpriteList2DBuffer: Primitive2DBuffer {
  Rect        source{}, destination{};
  PackedColor color{0xffffffffu};
  bool        closed{};
  void        add_vertex(Extent size, Transform3D const& transform = {});
  void        close_vertex(Transform3D& transform);

  void close_vertex() { closed = true; }

  void clear_vertex_count() {
    count  = 0;
    closed = false;
  }

  auto expanded_list(Transform3D const& transform, math::Mat4 const* camera) -> std::span<TransformedVertex const> {
    return Primitive2DBuffer::expand(vertices(), transformed, transform, camera, closed);
  }
};

using LitPrimitive3D    = PrimitiveBuffer<LitVertex>;
using Primitive3DBuffer = LitPrimitive3D;

struct NormalPrimitive3D: PrimitiveBuffer<NormalVertex> {
  void set_normal(int i, math::Vec3 normal) {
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

  void set_initial_line(math::Vec3 first, math::Vec3 second) { initial = {255, first, second}; }

  void add_point(math::Mat4 const& matrix);
  void advance();
  void generate(LitPrimitive3D& out, int texture_width) const;
};
}  // namespace engine::session
