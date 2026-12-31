export module dnc.engine.session.render_type;
import std;
import dnc.engine.core.math;

namespace ranges = std::ranges;

export namespace engine::session {
// On LLP64 the host exposes these fields by unsigned long reference.
using PackedColor = std::conditional_t<sizeof(unsigned long) == 4, unsigned long, std::uint32_t>;

struct ColorValue {
  float r{}, g{}, b{}, a{};
};

struct Material {
  ColorValue diffuse, ambient, specular, emissive;
  float      power{};
};

struct Light {
  ColorValue diffuse{.5f, .5f, .5f, 1}, ambient{.5f, .5f, .5f, 1};
  math::Vec3 direction{-1, -1, -1};
  ColorValue specular{1, 1, 1, 1};
};

struct Viewport {
  int x{}, y{}, width{}, height{};
};

struct TransformedVertex {
  math::Vec4  position{};
  PackedColor diffuse_color{};
  math::Vec2  texcoord{};
};

struct LitVertex {
  math::Vec3  position{};
  PackedColor diffuse_color{};
  math::Vec2  texcoord{};
};

struct NormalVertex {
  math::Vec3 position{};
  math::Vec3 normal{};
  math::Vec2 texcoord{};
};

inline auto inverse(math::Mat4* out, std::nullptr_t, math::Mat4 const* matrix) -> math::Mat4* {
  auto a = *matrix, inv = math::identity();
  for (std::size_t i = 0; i < 4; ++i) {
    auto k = i;
    for (std::size_t j = i + 1; j < 4; ++j)
      if (std::abs(a.m[j][i]) > std::abs(a.m[k][i])) k = j;
    if (a.m[k][i] == 0) return nullptr;
    if (i != k) {
      ranges::swap(a.m[i], a.m[k]);
      ranges::swap(inv.m[i], inv.m[k]);
    }
    float divisor = a.m[i][i];
    for (std::size_t j = 0; j < 4; ++j) {
      a.m[i][j]   /= divisor;
      inv.m[i][j] /= divisor;
    }
    for (std::size_t r = 0; r < 4; ++r)
      if (r != i) {
        float f = a.m[r][i];
        for (std::size_t j = 0; j < 4; ++j) {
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
  Primitive                      primitive;
  int                            count;
  void const*                    vertices;
  std::span<std::uint16_t const> indices;
  int                            format;
  bool                           sprite, linear;
};
}  // namespace engine::session
