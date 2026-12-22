export module dnc.engine.session.render_types;
import std;
import dnc.engine.core.math;

export namespace engine::session {
// On LLP64 the host exposes these fields by unsigned long reference.
using PackedColor = std::conditional_t<sizeof(unsigned long) == 4, unsigned long, std::uint32_t>;

struct ColorValue {
  float r, g, b, a;
};

struct Material {
  ColorValue Diffuse, Ambient, Specular, Emissive;
  float      Power;
};

struct Light {
  ColorValue Diffuse{.5f, .5f, .5f, 1}, Ambient{.5f, .5f, .5f, 1};
  math::Vec3 direction{-1, -1, -1};
};

struct Viewport {
  int X{}, Y{}, Width{}, Height{};
};

struct TransformedVertex {
  TransformedVertex() = default;

  TransformedVertex(math::Vec4 pos, PackedColor diffcol, math::Vec2 tex):
    position(pos), diffuse_color(diffcol), texcoord(tex) {}

  math::Vec4  position{};
  PackedColor diffuse_color{};
  math::Vec2  texcoord{};
};

struct LitVertex {
  LitVertex() = default;

  LitVertex(math::Vec3 pos, PackedColor diffcol, math::Vec2 tex):
    position(pos), diffuse_color(diffcol), texcoord(tex) {}

  math::Vec3  position{};
  PackedColor diffuse_color{};
  math::Vec2  texcoord{};
};

struct NormalVertex {
  NormalVertex() = default;

  // Preserve the position, normal, UV constructor used by mesh producers.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  NormalVertex(math::Vec3 pos, math::Vec3 n, math::Vec2 tc): position(pos), normal(n), texcoord(tc) {}

  math::Vec3 position{};
  math::Vec3 normal{};
  math::Vec2 texcoord{};
};

inline auto inverse(math::Mat4* out, std::nullptr_t, math::Mat4 const* matrix) -> math::Mat4* {
  auto a = *matrix, inv = math::identity();
  for (int i = 0; i < 4; ++i) {
    int k = i;
    for (int j = i + 1; j < 4; ++j)
      if (std::abs(a.m[j][i]) > std::abs(a.m[k][i])) k = j;
    if (a.m[k][i] == 0) return nullptr;
    if (i != k) {
      std::swap(a.m[i], a.m[k]);
      std::swap(inv.m[i], inv.m[k]);
    }
    float divisor = a.m[i][i];
    for (int j = 0; j < 4; ++j) {
      a.m[i][j]   /= divisor;
      inv.m[i][j] /= divisor;
    }
    for (int r = 0; r < 4; ++r)
      if (r != i) {
        float f = a.m[r][i];
        for (int j = 0; j < 4; ++j) {
          a.m[r][j]   -= a.m[i][j] * f;
          inv.m[r][j] -= inv.m[i][j] * f;
        }
      }
  }
  *out = inv;
  return out;
}

enum class Primitive : std::uint8_t { points = 1, lines, line_strip, triangles, triangle_strip, triangle_fan };

struct VertexStream {
  Primitive              primitive;
  int                    count;
  void const*            vertices;
  std::span<short const> indices;
  int                    format;
  bool                   sprite, linear;
};
}  // namespace engine::session
