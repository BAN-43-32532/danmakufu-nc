export module dnc.engine.simd;
import std;

namespace ranges = std::ranges;

export namespace engine::simd {
enum class tier : std::uint8_t { scalar, sse2, sse41, avx2, avx512 };

// Stop before delimiters, line accounting or non-ASCII decoding is required.
enum class TextRun : std::uint8_t { space, identifier, quoted, line, block };
[[nodiscard]] auto ascii_run(tier level, TextRun run, std::span<char const> bytes, bool wide) noexcept -> std::size_t;

struct Capabilities {
  bool sse2{}, sse41{}, avx2{}, avx512{}, fma{};
};

[[nodiscard]] auto           capabilities() noexcept -> Capabilities;
[[nodiscard]] auto           name(tier value) noexcept -> std::string_view;
inline constexpr std::size_t capacity = 256;

struct alignas(64) Column: std::array<double, capacity> {};

using Mask = std::array<std::uint64_t, 4>;

struct Bounds {
  double left{}, top{}, right{}, bottom{};
};

struct alignas(64) Linear {
  Column x, y, vx, vy, ax, ay, limit_x, limit_y;
};

struct alignas(64) Polar {
  Column x, y, degrees, turn, speed, accel, limit, reserved;
};

static_assert(sizeof(Linear) == 16384 && sizeof(Polar) == 16384);

struct alignas(64) Circles {
  Column x, y, r;
};

struct Circle {
  double x, y, r;
};

struct Segment {
  struct Point {
    double x, y;
  };

  double const x, y, u, v, width, dx, dy, length, unit_x, unit_y;
  Segment(Point start, Point end, double thickness) noexcept;
};

struct Hits {
  std::array<std::uint32_t, capacity> ids;
  std::size_t                         count{};
};

struct alignas(64) Waves {
  Column sine, cosine;
};

struct Statistics {
  std::size_t fallback{};
};

struct Pair {
  double sine, cosine;
};

[[nodiscard]] auto reference(double x) noexcept -> Pair;
[[nodiscard]] auto sincos(double x) noexcept -> Pair;

struct Mix {
  std::span<float const> source, gains;
  std::span<float>       output;
};

struct Visual {
  std::span<float const> x, y, z;
  std::span<float>       u, v, w;
  std::array<float, 12>  matrix;
};

[[nodiscard]] constexpr auto media_tier(tier logic, Capabilities caps) noexcept -> tier {
  if ((logic == tier::avx2 || logic == tier::avx512) && !caps.fma) {
    if (caps.sse41) return tier::sse41;
    return caps.sse2 ? tier::sse2 : tier::scalar;
  }
  return logic;
}

// Only set the uniform flags when all active lanes have the corresponding zero rate.
struct MotionMode {
  Mask const* frozen{};
  bool        constant_speed{};
  bool        constant_angle{};
};

class Plan {
  tier level_;
  tier media_{tier::scalar};

 public:
  Plan() noexcept;
  [[nodiscard]] auto select(std::string_view requested) noexcept -> bool;

  [[nodiscard]] auto level() const noexcept -> tier { return level_; }

  auto linear(Linear&, Bounds const&, Mask&, std::size_t count = capacity, MotionMode mode = {}) const noexcept -> void;
  auto polar(Polar&, Bounds const&, Mask&, std::size_t count = capacity, MotionMode mode = {}) const noexcept
    -> Statistics;
  auto sincos(Column const& angles, Waves& result, std::size_t count = capacity) const noexcept -> Statistics;
  auto circles(Circles const& input, Circle const& target, Hits& hits, std::size_t count = capacity) const noexcept
    -> void;
  auto chain(
    Circles const&           input,
    std::span<Segment const> segments,
    Hits&                    hits,
    std::size_t              count = capacity
  ) const noexcept -> void;
  auto               gain(std::span<float> rates) const noexcept -> void;
  [[nodiscard]] auto mix(Mix const& samples) const noexcept -> bool;
  [[nodiscard]] auto transform(Visual const& points) const noexcept -> bool;
  [[nodiscard]] auto
  interpolate(std::span<float const> a, std::span<float const> b, float t, std::span<float> out) const noexcept -> bool;
};
}  // namespace engine::simd

namespace engine::simd::detail {
// The vector type never crosses a module or ISA boundary. A full load is
// made only when every byte belongs to the input, including a wide tail.
template<class Unit, std::size_t Width>
auto text_blocks(TextRun run, std::span<char const> bytes) noexcept -> std::size_t {
  using Pack [[gnu::vector_size(Width)]] = Unit;
  constexpr auto words                   = Width / sizeof(std::uint64_t);
  std::size_t    offset{};
  while (bytes.size() - offset >= Width) {
    std::array<char, Width> raw;
    ranges::copy(bytes.subspan(offset, Width), raw.begin());
    auto const v    = std::bit_cast<Pack>(raw);
    auto       stop = v > 127;
    switch (run) {
    case TextRun::space     : stop = (v != ' ') & (v != '\t') & (v != '\r') & (v != '\v') & (v != '\f'); break;
    case TextRun::identifier: {
      auto const lower = v | 32;
      stop             = ((lower < 'a') | (lower > 'z')) & ((v < '0') | (v > '9')) & (v != '_');
      break;
    }
    case TextRun::quoted: stop |= (v == '"') | (v == '\\') | (v == '\n') | (v == 0); break;
    case TextRun::line  : stop |= (v == '\r') | (v == '\n') | (v == 0); break;
    case TextRun::block : stop |= (v == '*') | (v == '\n') | (v == 0); break;
    }
    auto const mask = std::bit_cast<std::array<std::uint64_t, words>>(stop);
    for (auto const bits: mask) {
      if (bits)
        return offset + static_cast<std::size_t>(std::countr_zero(bits)) / std::numeric_limits<unsigned char>::digits;
      offset += sizeof(bits);
    }
  }
  return offset;
}

auto text_sse2(TextRun, std::span<char const>, bool) noexcept -> std::size_t;
auto text_avx2(TextRun, std::span<char const>, bool) noexcept -> std::size_t;

template<tier Level>
struct Implementation;

template<tier Level>
struct Kernel {
  static auto linear(Linear&, Bounds const&, Mask&, std::size_t, MotionMode) noexcept -> void;
  static auto coast(Linear&, Bounds const&, Mask&, std::size_t) noexcept -> void;
  static auto polar(Polar&, Bounds const&, Mask&, std::size_t, MotionMode) noexcept -> Statistics;
  static auto candidate(Column const&, Waves&, Mask&, std::size_t) noexcept -> void;
  static auto circles(Circles const&, Circle const&, Hits&, std::size_t) noexcept -> void;
  static auto chain(Circles const&, std::span<Segment const>, Hits&, std::size_t) noexcept -> void;
};
template<tier Level>
struct MediaImplementation;

template<tier Level>
struct MediaKernel {
  static auto gain(std::span<float>) noexcept -> void;
  static auto mix(Mix const&) noexcept -> void;
  static auto transform(Visual const&) noexcept -> void;
  static auto interpolate(std::span<float const>, std::span<float const>, float, std::span<float>) noexcept -> void;
};
// Each specialization is instantiated only in its own target-specific TU.
extern template struct Kernel<tier::scalar>;
extern template struct Kernel<tier::sse2>;
extern template struct Kernel<tier::sse41>;
extern template struct Kernel<tier::avx2>;
extern template struct Kernel<tier::avx512>;
extern template struct MediaKernel<tier::scalar>;
extern template struct MediaKernel<tier::sse2>;
extern template struct MediaKernel<tier::sse41>;
extern template struct MediaKernel<tier::avx2>;
extern template struct MediaKernel<tier::avx512>;
auto finish(Polar&, Bounds const&, Mask&, Mask const&) noexcept -> Statistics;
auto finish(Column const&, Waves&, Mask const&, std::size_t) noexcept -> Statistics;

template<tier Level>
auto Kernel<Level>::linear(Linear& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) noexcept -> void {
  Implementation<Level>::linear(b, r, m, n, mode);
}

template<tier Level>
auto Kernel<Level>::coast(Linear& b, Bounds const& r, Mask& m, std::size_t n) noexcept -> void {
  Implementation<Level>::coast(b, r, m, n);
}

template<tier Level>
auto Kernel<Level>::polar(Polar& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) noexcept -> Statistics {
  return Implementation<Level>::polar(b, r, m, n, mode);
}

template<tier Level>
auto Kernel<Level>::candidate(Column const& a, Waves& w, Mask& m, std::size_t n) noexcept -> void {
  Implementation<Level>::candidate(a, w, m, n);
}

template<tier Level>
auto Kernel<Level>::circles(Circles const& p, Circle const& c, Hits& out, std::size_t n) noexcept -> void {
  Implementation<Level>::circles(p, c, out, n);
}

template<tier Level>
auto Kernel<Level>::chain(Circles const& p, std::span<Segment const> lines, Hits& out, std::size_t n) noexcept -> void {
  Implementation<Level>::chain(p, lines, out, n);
}

template<tier Level>
auto MediaKernel<Level>::gain(std::span<float> a) noexcept -> void {
  MediaImplementation<Level>::gain(a);
}

template<tier Level>
auto MediaKernel<Level>::mix(Mix const& m) noexcept -> void {
  MediaImplementation<Level>::mix(m);
}

template<tier Level>
auto MediaKernel<Level>::transform(Visual const& v) noexcept -> void {
  MediaImplementation<Level>::transform(v);
}

template<tier Level>
auto MediaKernel<Level>::interpolate(
  std::span<float const> a,
  std::span<float const> b,
  float                  t,
  std::span<float>       out
) noexcept -> void {
  MediaImplementation<Level>::interpolate(a, b, t, out);
}

template<class D>
struct Logic {
  static constexpr auto width = D::width;
  using Bits                  = std::uint64_t;

  template<bool Tail>
  struct Slice {
    std::size_t i, count;

    [[gnu::always_inline]] inline auto read(Column const& a) const -> D {
      if constexpr (!Tail) return D::read(a.data() + i);
      alignas(64) std::array<double, width> tmp{};
      // batches() only emits a tail for 0 < count < width. Copy exactly
      // those lanes. A signed copy_n count also generates an empty-tail
      // scalar subtraction path on GCC, even though it cannot be reached.
      std::memcpy(tmp.data(), a.data() + i, count * sizeof(double));
      return D::read(tmp.data());
    }

    [[gnu::always_inline]] inline auto write(Column& a, D x) const -> void {
      if constexpr (!Tail) x.write(a.data() + i);
      else {
        alignas(64) std::array<double, width> tmp{};
        x.write(tmp.data());
        ranges::copy_n(tmp.data(), static_cast<std::ptrdiff_t>(count), a.data() + i);
      }
    }

    [[gnu::always_inline]] inline auto live() const -> Bits { return (Bits{1} << count) - 1; }
  };

  template<class Fn>
  [[gnu::always_inline]] static inline auto batches(std::size_t n, Fn fn) -> void {
    std::size_t i = 0;
    for (; i + width <= n; i += width) fn(Slice<false>{i, width});
    if constexpr (width > 1) {
      if (i < n) fn(Slice<true>{i, n - i});
    }
  }

  [[gnu::always_inline]] static inline auto speed(D v, D a, D cap) -> D {
    auto t = v + a;
    return choose(a == 0., v, choose(a > 0., choose(t < cap, t, cap), choose(a < 0., choose(t > cap, t, cap), t)));
  }

  [[gnu::always_inline]] static inline auto clip(D x, D y, Bounds const& r) -> Bits {
    return D::mask_of((x < r.left) | (x > r.right) | (y < r.top) | (y > r.bottom));
  }

  [[gnu::always_inline]] static inline auto emit(Hits& out, Bits bits, std::size_t i) -> void {
    while (bits) {
      out.ids[out.count++] = static_cast<std::uint32_t>(i + static_cast<unsigned>(std::countr_zero(bits)));
      bits                &= bits - 1;
    }
  }

  template<bool PolarMotion, bool Constant, bool Frozen, class Fn>
  [[gnu::always_inline]] static inline auto select_angle(MotionMode mode, Fn& fn) -> void {
    if constexpr (PolarMotion) {
      if (mode.constant_angle) return fn.template operator()<Constant, true, Frozen>();
    }
    fn.template operator()<Constant, false, Frozen>();
  }

  // Select one compiled loop per block. The linear kernel has no angle column.
  template<bool PolarMotion, class Fn>
  [[gnu::always_inline]] static inline auto select_mode(MotionMode mode, Fn fn) -> void {
    if (mode.frozen) {
      if (mode.constant_speed) return select_angle<PolarMotion, true, true>(mode, fn);
      return select_angle<PolarMotion, false, true>(mode, fn);
    }
    if (mode.constant_speed) return select_angle<PolarMotion, true, false>(mode, fn);
    select_angle<PolarMotion, false, false>(mode, fn);
  }

  template<bool Frozen>
  [[gnu::always_inline]] static inline auto held(Mask const* bits, std::size_t i) -> Bits {
    if constexpr (Frozen) return ((*bits)[i / 64] >> (i % 64)) & ((Bits{1} << width) - 1);
    return 0;
  }

  template<bool Frozen>
  [[gnu::always_inline]] static inline auto commit(Bits bits, D old, D updated) -> D {
    if constexpr (Frozen) return D::preserve(bits, old, updated);
    return updated;
  }

  [[gnu::always_inline]] static inline auto coast(Linear& b, Bounds const& r, Mask& m, std::size_t n) noexcept -> void {
    batches(n, [&] [[gnu::always_inline]] (auto batch) {
      auto const x = batch.read(b.x) + batch.read(b.vx);
      auto const y = batch.read(b.y) + batch.read(b.vy);
      batch.write(b.x, x);
      batch.write(b.y, y);
      m[batch.i / 64] |= (clip(x, y, r) & batch.live()) << (batch.i % 64);
    });
  }

  [[gnu::always_inline]] static inline auto
  linear(Linear& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) noexcept -> void {
    select_mode<false>(mode, [&]<bool Constant, bool, bool Frozen> [[gnu::always_inline]] () {
      batches(n, [&] [[gnu::always_inline]] (auto batch) {
        auto const frozen = held<Frozen>(mode.frozen, batch.i);
        auto       vx = batch.read(b.vx), vy = batch.read(b.vy);
        if constexpr (!Constant) {
          vx = commit<Frozen>(frozen, vx, speed(vx, batch.read(b.ax), batch.read(b.limit_x)));
          vy = commit<Frozen>(frozen, vy, speed(vy, batch.read(b.ay), batch.read(b.limit_y)));
          batch.write(b.vx, vx);
          batch.write(b.vy, vy);
        }
        auto const x0 = batch.read(b.x), y0 = batch.read(b.y);
        auto const x = commit<Frozen>(frozen, x0, x0 + vx), y = commit<Frozen>(frozen, y0, y0 + vy);
        batch.write(b.x, x);
        batch.write(b.y, y);
        m[batch.i / 64] |= (clip(x, y, r) & batch.live()) << (batch.i % 64);
      });
    });
  }

  [[gnu::always_inline]] static inline auto
  circles(Circles const& p, Circle const& q, Hits& out, std::size_t n) noexcept -> void {
    batches(n, [&] [[gnu::always_inline]] (auto batch) {
      D x = batch.read(p.x) - q.x, y = batch.read(p.y) - q.y, r = batch.read(p.r) + q.r;
      emit(out, D::mask_of(x * x + y * y <= r * r) & batch.live(), batch.i);
    });
  }

  [[gnu::always_inline]] static inline auto
  chain(Circles const& p, std::span<Segment const> lines, Hits& out, std::size_t n) noexcept -> void {
    Mask accepted{};
    for (auto const& s: lines) {
      D dx(s.dx), dy(s.dy), l(s.length), a(s.unit_x), b(s.unit_y);
      batches(n, [&] [[gnu::always_inline]] (auto batch) {
        D    px = batch.read(p.x), py = batch.read(p.y), r = batch.read(p.r);
        D    x = px - s.x, y = py - s.y, u = px - s.u, v = py - s.v;
        D    d = x * a + y * b, rx = x - d * a, ry = y - d * b;
        auto end    = (root(x * x + y * y) <= r) | (root(u * u + v * v) <= r);
        auto reject = (dx * x + dy * y < 0.) | (dx * u + dy * v > 0.) | (l <= 0.);
        auto hits   = D::mask_of(end) | (D::mask_of(root(rx * rx + ry * ry) < r + s.width) & ~D::mask_of(reject));
        accepted[batch.i / 64] |= (hits & batch.live()) << (batch.i % 64);
      });
    }
    for (std::size_t i = 0; i < n; i += 64) emit(out, accepted[i / 64], i);
  }

  // Non-overlapping double-double arithmetic. Keep every product and sum separate.
  struct DD {
    D hi, lo;
  };

  [[gnu::always_inline]] static inline auto sum(D a, D b) -> DD {
    D const s = a + b, z = s - a;
    return {s, (a - (s - z)) + (b - z)};
  }

  [[gnu::always_inline]] static inline auto product(D a, D b) -> DD {
    D const ah = high(a), al = a - ah, bh = high(b), bl = b - bh;
    D const p = a * b;
    return {p, (((ah * bh - p) + ah * bl) + al * bh) + al * bl};
  }

  [[gnu::always_inline]] static inline auto nearest(D x) -> D { return (x + 0x1.8p52) - 0x1.8p52; }

  struct Result {
    D                    sine, cosine;
    typename D::MaskType valid{};
  };

  [[gnu::always_inline]] static inline auto evaluate(D input, Result& result) -> std::uint64_t {
    auto    valid  = (input < 0x1p24) & (input > -0x1p24);
    D       x      = choose(valid, input, D(0.));
    D const packed = (x * 0x1.45f306dc9c883p-1) + 0x1.8p52;
    D const j      = packed - 0x1.8p52;
    // Cody-Waite: j has at most 24 bits. Both leading products fit in 53 bits.
    D       v      = x - j * 0x1.921fb54p0;
    DD      t      = sum(v, -j * 0x1.10b4612p-30);
    DD      r      = sum(t.hi, t.lo + j * 0x1.676733ae8fe48p-60);
    DD      square = product(r.hi, r.hi);
    D       z = square.hi, zl = square.lo + 2. * r.hi * r.lo;
    // At z0 = 15 k / 2^24 the leading quadratics are exact multiples of 2^-51.
    D       k = nearest(z * (16777216. / 15.)), z0 = k * 0x1.ep-21, delta = (z - z0) + zl;
    D       s0 = 1. + (k * (15. * k - 5. * 0x1p26)) * 0x1p-51;
    D       c0 = 1. + (k * (75. * k - 15. * 0x1p26)) * 0x1p-51;
    D       z2 = z * z, z3 = z * z2, z4 = z2 * z2;
    // Estrin tails starting at r^7 and r^6. Error bounds in devlog/ALGORITHMS.md.
    D       st =
      ((-0x1.a01a01a01a01ap-13 + z * 0x1.71de3a556c734p-19) + z2 * (-0x1.ae64567f544e4p-26 + z * 0x1.6124613a86d09p-33))
      + z4
          * ((-0x1.ae7f3e733b81fp-41 + z * 0x1.952c77030ad4ap-49) + z2 * (-0x1.2f49b46814157p-57 + z * 0x1.71b8ef6dcf572p-66));
    D ct =
      ((-0x1.6c16c16c16c17p-10 + z * 0x1.a01a01a01a01ap-16) + z2 * (-0x1.27e4fb7789f5cp-22 + z * 0x1.1eed8eff8d898p-29))
      + z4
          * ((-0x1.93974a8c07c9dp-37 + z * 0x1.ae7f3e733b81fp-45) + z2 * (-0x1.6827863b97d97p-53 + z * 0x1.e542ba4020225p-62));
    D    sc  = delta * ((z + z0) * (1. / 120.) - 1. / 6.) + z3 * st;
    D    cc  = delta * ((z + z0) * (1. / 24.) - .5) + z3 * ct;
    DD   p   = product(r.hi, s0);
    D    low = p.lo + (r.lo * s0 + r.hi * sc);
    D    es  = 0x1p-76 + choose(r.hi < 0., -r.hi, r.hi) * (0x1p-70 + z3 * 0x1p-60);
    D    ec  = 0x1p-70 + z3 * 0x1p-58;
    D    sr = p.hi + (low - es), cr = c0 + (cc - ec);
    auto safe = (sr == (p.hi + (low + es))) & (cr == (c0 + (cc + ec)));
    D    s = sr, c = cr;
    quadrant(packed, s, c);
    auto const tiny = (x < 0x1p-27) & (x > -0x1p-27);
    result.sine     = choose(tiny, x, s);
    result.cosine   = choose(tiny, D(1.), c);
    result.valid    = valid & (tiny | safe);
    return (~D::mask_of(result.valid)) & ((std::uint64_t{1} << width) - 1);
  }

  struct Masks {
    Mask& outside;
    Mask& uncertain;
  };

  template<bool Constant, bool Fixed, bool Frozen, bool Tail>
  [[gnu::always_inline]] static inline auto
  advance(Polar& b, Bounds const& r, Masks masks, Mask const* hold, Slice<Tail> batch) noexcept -> void {
    auto [m, pending] = masks;
    auto const i = batch.i, frozen = held<Frozen>(hold, i);
    auto       a = batch.read(b.degrees);
    if constexpr (!Fixed) {
      auto const turn = batch.read(b.turn);
      a               = commit<Frozen>(frozen, a, choose(turn == 0., a, a + turn));
      batch.write(b.degrees, a);
    }
    Result     wave{0., 0.};
    auto const uncertain = evaluate(a * 0x1.921fb54442d18p1 / 180., wave);
    pending[i / 64]     |= (uncertain & batch.live() & ~frozen) << (i % 64);
    auto v               = batch.read(b.speed);
    if constexpr (!Constant) {
      v = commit<Frozen>(frozen, v, speed(v, batch.read(b.accel), batch.read(b.limit)));
      batch.write(b.speed, v);
    }
    auto const x0 = batch.read(b.x), y0 = batch.read(b.y);
    // Keep the Ziv predicate in vector registers until both stores.
    auto       accepted = wave.valid;
    if constexpr (Frozen) accepted = accepted & ~D::MaskType::from_mask(frozen);
    auto const x = choose(accepted, x0 + v * wave.cosine, x0);
    auto const y = choose(accepted, y0 + v * wave.sine, y0);
    batch.write(b.x, x);
    batch.write(b.y, y);
    m[i / 64] |= (clip(x, y, r) & batch.live()) << (i % 64);
  }

  [[gnu::always_inline]] static inline auto
  polar(Polar& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) noexcept -> Statistics {
    Mask       pending{};
    auto const end = n - n % width;
    select_mode<true>(mode, [&]<bool Constant, bool Fixed, bool Frozen> [[gnu::always_inline]] () {
      for (std::size_t i = 0; i < end; i += width)
        advance<Constant, Fixed, Frozen>(b, r, {m, pending}, mode.frozen, Slice<false>{i, width});
    });
    // One common partial vector. The uniform-rate flags imply actual zero
    // columns, so executing the general formula preserves signed zeros.
    if (end < n) {
      Mask const empty{};
      advance<false, false, true>(b, r, {m, pending}, mode.frozen ? mode.frozen : &empty, Slice<true>{end, n - end});
    }
    if ((pending[0] | pending[1] | pending[2] | pending[3]) != 0) [[unlikely]]
      return detail::finish(b, r, m, pending);
    return {};
  }

  [[gnu::always_inline]] static inline auto
  candidate(Column const& a, Waves& w, Mask& uncertain, std::size_t n) noexcept -> void {
    std::size_t i = 0;
    for (; i + width <= n; i += width) {
      Result result{0., 0.};
      auto   mask = evaluate(D::read(a.data() + i), result);
      result.sine.write(w.sine.data() + i);
      result.cosine.write(w.cosine.data() + i);
      uncertain[i / 64] |= mask << (i % 64);
    }
    if (i < n) uncertain[i / 64] |= ((Bits{1} << (n - i)) - 1) << (i % 64);
  }
};

template<class Ops>
struct Media {
  using F = typename Ops::Batch;

  // Media spans can start at any float. GCC 16 can lose the unaligned
  // attribute of intrinsic pointer types imported from another module.
  [[gnu::always_inline]] static inline auto read(float const* src) noexcept -> F {
    alignas(64) std::array<float, F::size> lanes{};
    std::memcpy(lanes.data(), src, sizeof lanes);
    return F::load_aligned(lanes.data());
  }

  [[gnu::always_inline]] static inline auto write(float* dst, F values) noexcept -> void {
    alignas(64) std::array<float, F::size> lanes{};
    values.store_aligned(lanes.data());
    std::memcpy(dst, lanes.data(), sizeof lanes);
  }

  [[gnu::always_inline]] static inline auto gain(std::span<float> a) noexcept -> void {
    std::size_t i = 0;
    for (; i + F::size <= a.size(); i += F::size) {
      auto x        = read(a.data() + i);
      auto positive = x > F(0.F);
      auto y        = Ops::exp(Ops::log(Ops::select(positive, x, F(1.F))) * F(1.66F));
      write(a.data() + i, Ops::select(positive, Ops::select(x < F(1.F), y, F(1.F)), F(0.F)));
    }
    MediaKernel<tier::scalar>::gain(a.subspan(i));
  }

  [[gnu::always_inline]] static inline auto mix(Mix const& m) noexcept -> void {
    std::size_t i = 0;
    for (; i + F::size <= m.output.size(); i += F::size) {
      auto a = read(m.source.data() + i), b = read(m.gains.data() + i), c = read(m.output.data() + i);
      write(m.output.data() + i, Ops::fma(a, b, c));
    }
    MediaKernel<tier::scalar>::mix({m.source.subspan(i), m.gains.subspan(i), m.output.subspan(i)});
  }

  [[gnu::always_inline]] static inline auto transform(Visual const& v) noexcept -> void {
    std::size_t i = 0;
    for (; i + F::size <= v.x.size(); i += F::size) {
      auto x = read(v.x.data() + i), y = read(v.y.data() + i), z = read(v.z.data() + i);
      // MinGW can under-align the hidden return slot of an outlined batch lambda.
      auto row = [&](unsigned j, float* dst) {
        auto const& a = v.matrix;
        write(dst, Ops::fma(x, F(a[j]), Ops::fma(y, F(a[j + 1]), Ops::fma(z, F(a[j + 2]), F(a[j + 3])))));
      };
      row(0, v.u.data() + i);
      row(4, v.v.data() + i);
      row(8, v.w.data() + i);
    }
    MediaKernel<tier::scalar>::transform(
      {v.x.subspan(i), v.y.subspan(i), v.z.subspan(i), v.u.subspan(i), v.v.subspan(i), v.w.subspan(i), v.matrix}
    );
  }

  [[gnu::always_inline]] static inline auto
  interpolate(std::span<float const> a, std::span<float const> b, float t, std::span<float> out) noexcept -> void {
    std::size_t i = 0;
    for (; i + F::size <= a.size(); i += F::size) {
      auto x = read(a.data() + i), y = read(b.data() + i);
      write(out.data() + i, Ops::fma(y - x, F(t), x));
    }
    MediaKernel<tier::scalar>::interpolate(a.subspan(i), b.subspan(i), t, out.subspan(i));
  }
};
}  // namespace engine::simd::detail
