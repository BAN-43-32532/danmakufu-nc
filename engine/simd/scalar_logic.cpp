module;
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
module dnh.engine.simd;

extern "C" void cr_sincos(double, double*, double*);

namespace engine::simd {
// Keep the scalar caller and wrapper in one TU. cr_sincos writes both
// outputs on every path, including tiny and non-finite inputs.
auto reference(double x) noexcept -> Pair {
  Pair out;
  cr_sincos(x, &out.sine, &out.cosine);
  return out;
}
}  // namespace engine::simd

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
}  // namespace

#include "logic.inc"

template<>
struct Implementation<tier::scalar>: Logic {
  // No candidate buffer, uncertain mask or repair exit on the reference tier.
  [[gnu::always_inline]] static inline auto
  polar(Polar& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) noexcept -> Statistics {
    auto const bounds = r;
    select_mode<true>(mode, [&]<bool Constant, bool Fixed, bool Frozen> [[gnu::always_inline]] () {
      auto radians = [&] [[gnu::always_inline]] (std::size_t i) {
        double a = b.degrees[i];
        if constexpr (!Fixed) {
          auto const turn = b.turn[i];
          if (turn != 0.) b.degrees[i] = a = a + turn;
        }
        return a * 0x1.921fb54442d18p1 / 180.;
      };
      auto update = [&] [[gnu::always_inline]] (std::size_t i, double rad) {
        auto const wave = reference(rad);
        auto       v    = b.speed[i];
        if constexpr (!Constant) {
          auto const a = b.accel[i];
          if (a != 0.) b.speed[i] = v = speed(v, a, b.limit[i]).value;
        }
        auto const x = b.x[i] += v * wave.cosine;
        auto const y = b.y[i] += v * wave.sine;
        return clip(x, y, bounds);
      };
      std::size_t i = 0;
      if constexpr (!Frozen) {
        // Pair independent divisions ahead of the scalar calls. No block scratch.
        for (; i + 2 <= n; i += 2) {
          auto const a = radians(i), b1 = radians(i + 1);
          auto const first  = update(i, a);
          auto const second = update(i + 1, b1);
          // Even pairs cannot straddle a mask word.
          m[i / 64]        |= (first | (second << 1u)) << (i % 64);
        }
      }
      for (; i < n; ++i) {
        if (held<Frozen>(mode.frozen, i)) m[i / 64] |= clip(b.x[i], b.y[i], bounds) << (i % 64);
        else m[i / 64] |= update(i, radians(i)) << (i % 64);
      }
    });
    return {};
  }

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
