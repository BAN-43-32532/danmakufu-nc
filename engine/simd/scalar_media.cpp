module;
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
module dnh.engine.simd;

namespace engine::simd::detail {
namespace {
struct Media {
  static auto gain(std::span<float> a) noexcept -> void {
    for (auto& x: a) x = x <= 0 ? 0 : x >= 1 ? 1 : std::pow(x, 1.66F);
  }

  static auto mix(Mix const& m) noexcept -> void {
    for (std::size_t i = 0; i < m.output.size(); ++i) m.output[i] += m.source[i] * m.gains[i];
  }

  static auto transform(Visual const& v) noexcept -> void {
    for (std::size_t i = 0; i < v.x.size(); ++i) {
      auto x = v.x[i], y = v.y[i], z = v.z[i];
      auto row = [&](unsigned j) {
        auto const& a = v.matrix;
        return x * a[j] + (y * a[j + 1] + (z * a[j + 2] + a[j + 3]));
      };
      v.u[i] = row(0);
      v.v[i] = row(4);
      v.w[i] = row(8);
    }
  }

  static auto interpolate(std::span<float const> a, std::span<float const> b, float t, std::span<float> out) noexcept
    -> void {
    for (std::size_t i = 0; i < a.size(); ++i) out[i] = a[i] + (b[i] - a[i]) * t;
  }
};
}  // namespace

template<>
struct MediaImplementation<tier::scalar>: Media {};

#include "outputs.inc"
template struct MediaKernel<tier::scalar>;
}  // namespace engine::simd::detail
