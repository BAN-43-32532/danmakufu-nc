module;
#include <array>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <numbers>

export module dnh.engine.math;

export namespace engine::math {
static_assert(
  std::numeric_limits<double>::is_iec559 && sizeof(double) == 8 && std::numeric_limits<double>::digits == 53
);
[[nodiscard]] auto tan(double x) noexcept -> double;
[[nodiscard]] auto atan(double x) noexcept -> double;
[[nodiscard]] auto asin(double x) noexcept -> double;
[[nodiscard]] auto acos(double x) noexcept -> double;
[[nodiscard]] auto atan2(double x, double y) noexcept -> double;
[[nodiscard]] auto log(double x) noexcept -> double;
[[nodiscard]] auto log10(double x) noexcept -> double;
[[nodiscard]] auto pow(double x, double y) noexcept -> double;
[[nodiscard]] auto sin(double x) noexcept -> double;
[[nodiscard]] auto cos(double x) noexcept -> double;

constexpr auto to_radians(double deg) noexcept -> double { return deg * (std::numbers::pi / 180.0); }

constexpr auto to_degrees(double rad) noexcept -> double { return rad * (180.0 / std::numbers::pi); }

struct Vec2 {
  float          x{}, y{};
  constexpr auto operator==(Vec2 const&) const -> bool = default;
};

constexpr auto operator+(Vec2 a, Vec2 b) noexcept -> Vec2 { return {a.x + b.x, a.y + b.y}; }

constexpr auto operator-(Vec2 a, Vec2 b) noexcept -> Vec2 { return {a.x - b.x, a.y - b.y}; }

constexpr auto operator*(Vec2 a, float b) noexcept -> Vec2 { return {a.x * b, a.y * b}; }

constexpr auto operator/(Vec2 a, float b) noexcept -> Vec2 { return {a.x / b, a.y / b}; }

constexpr auto dot(Vec2 a, Vec2 b) noexcept -> float { return a.x * b.x + a.y * b.y; }

struct Vec3 {
  float          x{}, y{}, z{};
  constexpr auto operator==(Vec3 const&) const -> bool = default;
};

constexpr auto operator+(Vec3 a, Vec3 b) noexcept -> Vec3 { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

constexpr auto operator-(Vec3 a, Vec3 b) noexcept -> Vec3 { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

constexpr auto operator*(Vec3 a, float b) noexcept -> Vec3 { return {a.x * b, a.y * b, a.z * b}; }

constexpr auto operator/(Vec3 a, float b) noexcept -> Vec3 { return {a.x / b, a.y / b, a.z / b}; }

constexpr auto dot(Vec3 a, Vec3 b) noexcept -> float { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Vec4 {
  float          x{}, y{}, z{}, w{};
  constexpr auto operator==(Vec4 const&) const -> bool = default;
};

constexpr auto operator+(Vec4 a, Vec4 b) noexcept -> Vec4 { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }

constexpr auto operator-(Vec4 a, Vec4 b) noexcept -> Vec4 { return {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w}; }

constexpr auto operator*(Vec4 a, float b) noexcept -> Vec4 { return {a.x * b, a.y * b, a.z * b, a.w * b}; }

constexpr auto operator/(Vec4 a, float b) noexcept -> Vec4 { return {a.x / b, a.y / b, a.z / b, a.w / b}; }

constexpr auto dot(Vec4 a, Vec4 b) noexcept -> float { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }

constexpr auto cross(Vec2 a, Vec2 b) noexcept -> float { return a.x * b.y - a.y * b.x; }

constexpr auto cross(Vec3 a, Vec3 b) noexcept -> Vec3 {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

template<class value_type>
concept vector_type =
  std::same_as<value_type, Vec2> || std::same_as<value_type, Vec3> || std::same_as<value_type, Vec4>;

template<vector_type vector>
constexpr auto length_squared(vector v) noexcept -> float {
  return dot(v, v);
}

template<vector_type vector>
constexpr auto normalize(vector v) noexcept -> vector {
  auto const squared = length_squared(v);
  if (!(squared > 0 && squared <= std::numeric_limits<float>::max())) return {};
  if consteval {
    double root = squared;
    for (int i = 0; i < 85; ++i) {
      auto const next = (root + squared / root) * 0.5;
      if (next == root) break;
      root = next;
    }
    return v / static_cast<float>(root);
  } else {
    return v / std::sqrt(squared);
  }
}

// Row-major storage. Row vectors multiply on the left, as in HLSL mul(position, projection).
struct Mat4 {
  float          m[4][4]{};
  constexpr auto operator==(Mat4 const&) const -> bool = default;
};

static_assert(sizeof(Mat4) == 16 * sizeof(float));

constexpr auto identity() noexcept -> Mat4 {
  return {
    {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}
  };
}

constexpr auto transpose(Mat4 const& a) noexcept -> Mat4 {
  Mat4 out;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) out.m[i][j] = a.m[j][i];
  return out;
}

constexpr auto mul(Mat4 const& a, Mat4 const& b) noexcept -> Mat4 {
  Mat4 out;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j)
      for (int k = 0; k < 4; ++k) out.m[i][j] += a.m[i][k] * b.m[k][j];
  return out;
}

constexpr auto mul(Vec4 v, Mat4 const& a) noexcept -> Vec4 {
  auto const column = [&](int j) { return v.x * a.m[0][j] + v.y * a.m[1][j] + v.z * a.m[2][j] + v.w * a.m[3][j]; };
  return {column(0), column(1), column(2), column(3)};
}

constexpr auto translation(float x, float y, float z) noexcept -> Mat4 {
  return {
    {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {x, y, z, 1}}
  };
}

constexpr auto scale(float x, float y, float z) noexcept -> Mat4 {
  return {
    {{x, 0, 0, 0}, {0, y, 0, 0}, {0, 0, z, 0}, {0, 0, 0, 1}}
  };
}

namespace detail {
constexpr auto sine_cosine(double angle) noexcept -> Vec2 {
  if consteval {
    constexpr double turn = 2 * std::numbers::pi;
    if (!(angle > -1e18 && angle < 1e18)) return {};
    angle      -= static_cast<double>(static_cast<std::int64_t>(angle / turn)) * turn;
    double sine = angle, cosine = 1, term = 1;
    for (int i = 2; i <= 40; i += 2) {
      term   *= -angle * angle / (i * (i - 1));
      cosine += term;
      sine   += term * angle / (i + 1);
    }
    return {static_cast<float>(sine), static_cast<float>(cosine)};
  } else {
    return {static_cast<float>(std::sin(angle)), static_cast<float>(std::cos(angle))};
  }
}
}  // namespace detail

constexpr auto rotation_x(double angle) noexcept -> Mat4 {
  auto const [s, c] = detail::sine_cosine(angle);
  return {
    {{1, 0, 0, 0}, {0, c, s, 0}, {0, -s, c, 0}, {0, 0, 0, 1}}
  };
}

constexpr auto rotation_y(double angle) noexcept -> Mat4 {
  auto const [s, c] = detail::sine_cosine(angle);
  return {
    {{c, 0, -s, 0}, {0, 1, 0, 0}, {s, 0, c, 0}, {0, 0, 0, 1}}
  };
}

constexpr auto rotation_z(double angle) noexcept -> Mat4 {
  auto const [s, c] = detail::sine_cosine(angle);
  return {
    {{c, s, 0, 0}, {-s, c, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}
  };
}

constexpr auto ortho_off_center_lh(float left, float right, float bottom, float top, float near_z, float far_z) noexcept
  -> Mat4 {
  auto const w = right - left, h = top - bottom, d = far_z - near_z;
  return {
    {{2 / w, 0, 0, 0}, {0, 2 / h, 0, 0}, {0, 0, 1 / d, 0}, {-(right + left) / w, -(top + bottom) / h, -near_z / d, 1}}
  };
}

// Raw projection coefficients also cover the legacy zero near plane.
constexpr auto perspective_from_scale_lh(float y, float aspect, float near_z, float far_z) noexcept -> Mat4 {
  auto const z = far_z / (far_z - near_z);
  return {
    {{y / aspect, 0, 0, 0}, {0, y, 0, 0}, {0, 0, z, 1}, {0, 0, -near_z * z, 0}}
  };
}

constexpr auto perspective_fov_lh(double fov, float aspect, float near_z, float far_z) noexcept -> Mat4 {
  if (!(fov > 0 && fov < std::numbers::pi && aspect > 0 && far_z > near_z && near_z > 0)) return {};
  auto const [s, c] = detail::sine_cosine(fov * 0.5);
  return perspective_from_scale_lh(c / s, aspect, near_z, far_z);
}

constexpr auto look_at_lh(Vec3 eye, Vec3 target, Vec3 up) noexcept -> Mat4 {
  if (target == eye || up == Vec3{}) return {};
  auto const z = normalize(target - eye), x = normalize(cross(up, z)), y = cross(z, x);
  if (x == Vec3{}) return {};
  return {
    {{x.x, y.x, z.x, 0}, {x.y, y.y, z.y, 0}, {x.z, y.z, z.z, 0}, {-dot(x, eye), -dot(y, eye), -dot(z, eye), 1}}
  };
}

using rgba8 = std::array<std::uint8_t, 4>;

struct Color {
  float r{}, g{}, b{}, a{};

  static constexpr auto from_rgba8(rgba8 p) noexcept -> Color {
    return {
      static_cast<float>(p[0]) / 255.f,
      static_cast<float>(p[1]) / 255.f,
      static_cast<float>(p[2]) / 255.f,
      static_cast<float>(p[3]) / 255.f
    };
  }

  static constexpr auto from_argb_u32(std::uint32_t value) noexcept -> Color {
    auto const byte = [value](unsigned shift) { return static_cast<std::uint8_t>(value >> shift); };
    return from_rgba8({byte(16), byte(8), byte(0), byte(24)});
  }

  constexpr auto to_rgba8() const noexcept -> rgba8 {
    auto const byte = [](float x) -> std::uint8_t {
      if (!(x > 0)) return 0;
      if (x >= 1) return 255;
      auto const scaled = x * 255;
      auto const whole  = static_cast<std::uint8_t>(scaled);
      return static_cast<std::uint8_t>(whole + (scaled - static_cast<float>(whole) >= 0.5f));
    };
    return {byte(r), byte(g), byte(b), byte(a)};
  }

  constexpr auto to_argb_u32() const noexcept -> std::uint32_t {
    auto const p = to_rgba8();
    return (std::uint32_t{p[3]} << 24u) | (std::uint32_t{p[0]} << 16u) | (std::uint32_t{p[1]} << 8u) | p[2];
  }
};
}  // namespace engine::math
