#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <expected>
#include <format>
#include <memory>
#include <span>
#include <vector>

#include "../gstd/GstdLib.hpp"

#include <mmreg.h>
import dnh.engine.math;

using D3DCOLOR         = DWORD;
using D3DVECTOR        = engine::math::Vec3;
using D3DPRIMITIVETYPE = int;
using D3DCMPFUNC       = int;

enum {
  D3DPT_POINTLIST = 1,
  D3DPT_LINELIST,
  D3DPT_LINESTRIP,
  D3DPT_TRIANGLELIST,
  D3DPT_TRIANGLESTRIP,
  D3DPT_TRIANGLEFAN
};

enum { D3DFILL_POINT = 1, D3DFILL_WIREFRAME, D3DFILL_SOLID };
enum { D3DCULL_NONE = 1, D3DCULL_CW, D3DCULL_CCW };

enum {
  D3DCMP_NEVER = 1,
  D3DCMP_LESS,
  D3DCMP_EQUAL,
  D3DCMP_LESSEQUAL,
  D3DCMP_GREATER,
  D3DCMP_NOTEQUAL,
  D3DCMP_GREATEREQUAL,
  D3DCMP_ALWAYS
};

constexpr auto D3DCOLOR_ARGB(unsigned a, unsigned r, unsigned g, unsigned b) -> D3DCOLOR {
  return (a << 24) | ((r & 255) << 16) | ((g & 255) << 8) | (b & 255);
}

constexpr auto D3DCOLOR_XRGB(unsigned r, unsigned g, unsigned b) -> D3DCOLOR { return D3DCOLOR_ARGB(255, r, g, b); }

struct D3DCOLORVALUE {
  float r, g, b, a;
};

struct Material {
  D3DCOLORVALUE Diffuse, Ambient, Specular, Emissive;
  float         Power;
};

struct Light {
  D3DCOLORVALUE Diffuse{.5f, .5f, .5f, 1}, Ambient{.5f, .5f, .5f, 1};
  D3DVECTOR     direction{-1, -1, -1};
};

struct Viewport {
  int X{}, Y{}, Width{}, Height{};
};

struct ImageSize {
  unsigned Width{}, Height{};
};

namespace woo {
using engine::math::Mat4;
using engine::math::Vec2;
using engine::math::Vec3;
using engine::math::Vec4;
namespace m = engine::math;

constexpr auto degrees_to_radians(double v) -> float { return float(v * (3.141592654f / 180.f)); }

inline auto identity(Mat4* out) -> Mat4* {
  *out = m::identity();
  return out;
}

inline auto translation(Mat4* out, float x, float y, float z) -> void { *out = m::translation(x, y, z); }

inline auto scale(Mat4* out, float x, float y, float z) -> void { *out = m::scale(x, y, z); }

inline auto perspective(Mat4* out, float angle, float ratio, float near_z, float far_z) -> void {
  *out = m::perspective_from_scale_lh(1.f / std::tan(angle * .5f), ratio, near_z, far_z);
}

inline auto look_at(Mat4* out, Vec3 const* from, Vec3 const* to, Vec3 const* up) -> void {
  *out = m::look_at_lh(*from, *to, *up);
}

inline auto rotate(Mat4* out, float y, float x, float z) -> void {
  *out = m::mul(m::mul(m::rotation_z(z), m::rotation_x(x)), m::rotation_y(y));
}

inline auto quaternion(Vec4* out, float yaw, float pitch, float roll) -> void {
  float cy = std::cos(yaw / 2), sy = std::sin(yaw / 2), cx = std::cos(pitch / 2), sx = std::sin(pitch / 2),
        cz = std::cos(roll / 2), sz = std::sin(roll / 2);
  *out = {
    cy * sx * cz + sy * cx * sz, sy * cx * cz - cy * sx * sz, cy * cx * sz - sy * sx * cz, cy * cx * cz + sy * sx * sz
  };
}

inline auto rotation_matrix(Mat4* out, Vec4 const* q) -> void {
  auto [x, y, z, w] = *q;
  *out              = {
    {{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0},
     {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0},
     {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0},
     {0, 0, 0, 1}}
  };
}

inline auto slerp(Vec4* out, Vec4 const* a, Vec4 const* b, float t) -> void {
  float d = m::dot(*a, *b), angle = std::acos(std::min(1.f, std::abs(d)));
  float s = 1 - t, u = t;
  if (angle > 0.001f) {
    s = std::sin((1 - t) * angle) / std::sin(angle);
    u = std::sin(t * angle) / std::sin(angle);
  }
  *out = *a * s + *b * (d < 0 ? -u : u);
}

inline auto inverse(Mat4* out, std::nullptr_t, Mat4 const* matrix) -> Mat4* {
  auto a = *matrix, inv = m::identity();
  for (int i = 0; i < 4; ++i) {
    int k = i;
    for (int j = i + 1; j < 4; ++j)
      if (std::abs(a.m[j][i]) > std::abs(a.m[k][i])) k = j;
    if (!a.m[k][i]) return nullptr;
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

inline auto coord(Vec3* out, Vec3 const* p, Mat4 const* mat) -> Vec3* {
  auto v = m::mul(Vec4{p->x, p->y, p->z, 1}, *mat);
  *out   = {v.x / v.w, v.y / v.w, v.z / v.w};
  return out;
}

inline auto unit(auto* out, auto const* v) {
  *out = m::normalize(*v);
  return out;
}

inline auto product(auto const* a, auto const* b) { return m::dot(*a, *b); }

inline auto ccw(Vec2 const* a, Vec2 const* b) { return m::cross(*a, *b); }

inline auto normal(Vec3* out, Vec3 const* a, Vec3 const* b) {
  *out = m::cross(*a, *b);
  return out;
}

inline auto plane(Vec4* out, Vec3 const* a, Vec3 const* b, Vec3 const* c) -> void {
  auto n = m::normalize(m::cross(*b - *a, *c - *a));
  *out   = {n.x, n.y, n.z, -m::dot(n, *a)};
}

inline auto intersect(Vec3* out, Vec4 const* eq, Vec3 const* a, Vec3 const* b) -> Vec3* {
  Vec3 n{eq->x, eq->y, eq->z};
  auto d = m::dot(n, *b - *a);
  if (!d) return nullptr;
  *out = *a - (*b - *a) * ((m::dot(n, *a) + eq->w) / d);
  return out;
}

inline auto hermite(Vec3* out, Vec3 const* p, Vec3 const* v, Vec3 const* q, Vec3 const* w, float t) -> void {
  float b = t * t, c = b * t;
  *out = *p * (2 * c - 3 * b + 1) + *v * (c - 2 * b + t) + *q * (3 * b - 2 * c) + *w * (c - b);
}
}  // namespace woo

inline auto operator*(engine::math::Mat4 const& a, engine::math::Mat4 const& b) -> engine::math::Mat4 {
  return engine::math::mul(a, b);
}

inline auto operator*=(engine::math::Mat4& a, engine::math::Mat4 const& b) -> engine::math::Mat4& { return a = a * b; }

inline auto operator+=(D3DVECTOR& a, D3DVECTOR b) -> D3DVECTOR& { return a = a + b; }

inline auto operator-=(D3DVECTOR& a, D3DVECTOR b) -> D3DVECTOR& { return a = a - b; }

inline auto operator*=(D3DVECTOR& a, float b) -> D3DVECTOR& { return a = a * b; }

inline auto operator/=(D3DVECTOR& a, float b) -> D3DVECTOR& { return a = a / b; }

inline auto operator*(float a, D3DVECTOR b) -> D3DVECTOR { return b * a; }

inline auto operator-(D3DVECTOR a) -> D3DVECTOR { return a * -1.f; }
