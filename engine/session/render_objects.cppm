export module dnc.engine.session.render_objects;
import std;
import dnc.engine.math;
import dnc.engine.mesh;
import dnc.engine.graphics;
export import dnc.engine.render_types;
export import dnc.engine.collision;
export import dnc.engine.scene;

export namespace engine::session {
class Matrices {
  std::vector<math::Mat4> bones_;

 public:
  void SetSize(int size);

  [[nodiscard]] int GetSize() const noexcept { return static_cast<int>(bones_.size()); }

  void                     SetMatrix(int index, math::Mat4 const& value) noexcept;
  [[nodiscard]] math::Mat4 GetMatrix(int index) const noexcept;
  [[nodiscard]] auto       palette(math::Mat4 const& world) const -> std::vector<math::Mat4>;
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
  std::vector<short>                indices;
  [[nodiscard]] bool                valid() const noexcept;
};

template<std::size_t N>
class SkinBuffer {
  std::vector<BlendVertex<N>> source_;

 public:
  void resize(int size) { source_.assign(size > 0 ? static_cast<std::size_t>(size) : 0, BlendVertex<N>{}); }

  [[nodiscard]] int size() const noexcept { return static_cast<int>(source_.size()); }

  [[nodiscard]] auto vertex(int i) noexcept -> BlendVertex<N>* { return i >= 0 && i < size() ? &source_[i] : nullptr; }

  void set(int i, BlendVertex<N> const& value) {
    if (auto* v = vertex(i)) *v = value;
  }

  void position(int i, math::Vec3 p) {
    if (auto* v = vertex(i)) v->position = {p.x - 0.5f, p.y - 0.5f, p.z};
  }

  void normal(int i, math::Vec3 n) {
    if (auto* v = vertex(i)) v->normal = n;
  }

  void uv(int i, math::Vec2 p) {
    if (auto* v = vertex(i)) v->texcoord = p;
  }

  void blend(int i, Blend b) {
    auto* v = vertex(i);
    if (!v || b.slot < 0 || std::cmp_greater_equal(b.slot, N)) return;
    auto shift = 8u * static_cast<unsigned>(b.slot);
    v->indices = (v->indices & ~(255u << shift)) | (std::uint32_t{b.bone} << shift);
    if (std::cmp_less(b.slot, N - 1)) v->weights[b.slot] = b.weight;
  }

  [[nodiscard]] math::Vec3 center() const noexcept {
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

  void expand(SkinBatch& batch) const {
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
  void add(Block const& block, bool translucent) { (translucent ? translucent_ : opaque_).push_back(block); }

  void render(auto depth_write, auto calculate, auto depth, auto draw) {
    depth_write(true);
    for (auto& item: opaque_) draw(item);
    depth_write(false);
    for (auto& item: translucent_) calculate(item);
    // Preserve the original comb gaps, including ties after non-adjacent swaps.
    auto& items = translucent_;
    auto  gap   = items.size();
    bool  swapped{};
    do {
      gap = std::max(1uz, (gap / 13) * 10 + ((gap % 13) * 10 + 3) / 13);
      if (gap == 9 || gap == 10) gap = 11;
      swapped = false;
      for (auto j = gap; j < items.size(); ++j)
        if (depth(items[j]) > depth(items[j - gap])) {
          std::swap(items[j - gap], items[j]);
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
  void start(int frames, FadeDirection direction = FadeDirection::out) noexcept;

  [[nodiscard]] bool ended() const noexcept { return delta_ > 0 ? alpha_ >= 255 : alpha_ <= 0; }

  [[nodiscard]] int alpha() const noexcept { return static_cast<int>(alpha_); }

  [[nodiscard]] int step() noexcept;
};

struct Opacity {
  double scale{};
};

struct Hsv {
  int hue{}, saturation{}, value{};
};

[[nodiscard]] PackedColor hsv(PackedColor color, Hsv value) noexcept;
[[nodiscard]] PackedColor fade_color(PackedColor color, Opacity opacity) noexcept;
[[nodiscard]] ColorValue  tint(ColorValue base, PackedColor color) noexcept;
[[nodiscard]] Material    tint(Material base, PackedColor color) noexcept;
[[nodiscard]] ColorValue  lit_color(ColorValue base, ColorValue light, PackedColor tint) noexcept;
[[nodiscard]] math::Vec4  transform_point(math::Vec4 p, math::Mat4 const& transform) noexcept;
[[nodiscard]] bool        inside(math::Vec2 point, std::span<math::Vec2 const> polygon) noexcept;

struct Ray {
  math::Vec3 start{}, end{};
};

using Triangle = std::array<math::Vec3, 3>;
[[nodiscard]] std::optional<math::Vec3> crossing(Ray line, Triangle const& vertices) noexcept;

struct MeshPart {
  int                       material{-1};
  std::vector<NormalVertex> vertices;
};

struct MeshSurface {
  std::wstring name, path;
  Material     material{};
};

struct MeshObjects {
  std::vector<MeshPart>    parts;
  std::vector<MeshSurface> materials;
};

[[nodiscard]] std::optional<MeshObjects> metasequoia(std::span<std::byte const> bytes, std::wstring_view directory);
void
triangles(int count, std::function_ref<NormalVertex const*(int)> vertex, std::function_ref<void(Triangle const&)> add);
}  // namespace engine::session
