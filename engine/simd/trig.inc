namespace {
// Non-overlapping double-double arithmetic. Keep every product and sum separate.
struct DD {
  D hi, lo;
};

[[gnu::always_inline]] inline auto sum(D a, D b) -> DD {
  D const s = a + b, z = s - a;
  return {s, (a - (s - z)) + (b - z)};
}

[[gnu::always_inline]] inline auto product(D a, D b) -> DD {
  D const ah = high(a), al = a - ah, bh = high(b), bl = b - bh;
  D const p = a * b;
  return {p, (((ah * bh - p) + ah * bl) + al * bh) + al * bl};
}

[[gnu::always_inline]] inline auto nearest(D x) -> D { return (x + 0x1.8p52) - 0x1.8p52; }

struct Result {
  D                       sine, cosine;
  Native::batch_bool_type valid{};
};

[[gnu::always_inline]] inline auto evaluate(D input, Result& result) -> std::uint64_t {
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
  // Estrin tails starting at r^7 and r^6. Error bounds in docs/ALGORITHMS.md.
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
  D    es  = 0x1p-76 + choose(r.hi < 0., -r.hi, r.hi) * (0x1p-70 + z3 * 0x1p-61);
  D    ec  = 0x1p-70 + z3 * 0x1p-58;
  D    sr = p.hi + (low - es), cr = c0 + (cc - ec);
  auto safe = (sr == (p.hi + (low + es))) & (cr == (c0 + (cc + ec)));
  D    s = sr, c = cr;
  quadrant(packed, s, c);
  auto const tiny = (x < 0x1p-27) & (x > -0x1p-27);
  result.sine     = choose(tiny, x, s);
  result.cosine   = choose(tiny, D(1.), c);
  result.valid    = valid & (tiny | safe);
  return (~mask_of(result.valid)) & ((std::uint64_t{1} << width) - 1);
}
}  // namespace

namespace {
struct Trig {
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
    if constexpr (Frozen) accepted = accepted & ~Native::batch_bool_type::from_mask(frozen);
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
}  // namespace
