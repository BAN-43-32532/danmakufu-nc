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
struct D {
  double value;

  D(double x): value(x) {}

  static auto read(double const* p) -> D { return D(*p); }

  auto write(double* p) const -> void { *p = value; }

  friend auto operator+(D a, D b) -> D { return D(a.value + b.value); }

  friend auto operator-(D a, D b) -> D { return D(a.value - b.value); }

  friend auto operator*(D a, D b) -> D { return D(a.value * b.value); }

  friend auto operator/(D a, D b) -> D { return D(a.value / b.value); }

  friend auto operator<(D a, D b) -> unsigned { return a.value < b.value; }

  friend auto operator>(D a, D b) -> unsigned { return a.value > b.value; }

  friend auto operator==(D a, D b) -> unsigned { return a.value == b.value; }

  friend auto operator<=(D a, D b) -> unsigned { return a.value <= b.value; }

  friend auto root(D a) -> D { return D(std::sqrt(a.value)); }

  friend auto choose(unsigned m, D a, D b) -> D { return m ? a : b; }
};

auto mask_of(unsigned m) -> std::uint64_t { return m ? 1u : 0u; }

constexpr std::size_t width = 1;

auto preserve(std::uint64_t bits, D old, D updated) -> D { return bits ? old : updated; }

struct Result {
  D sine, cosine;
};

auto evaluate(D radians, Result& result) -> std::uint64_t {
  auto const pair = reference(radians.value);
  result          = {pair.sine, pair.cosine};
  return 0;
}
}  // namespace

#include "logic.inc"

template<>
struct Implementation<tier::scalar>: Logic {
  static auto candidate(Column const& angles, Waves& w, Mask&, std::size_t n) noexcept -> void {
    for (std::size_t i = 0; i < n; ++i) {
      auto const pair = reference(angles[i]);
      w.sine[i]       = pair.sine;
      w.cosine[i]     = pair.cosine;
    }
  }
};

#include "instantiate.inc"
template struct Kernel<tier::scalar>;
}  // namespace engine::simd::detail
