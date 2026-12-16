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
  D const ca = a * 134217729., cb = b * 134217729.;
  D const ah = ca - (ca - a), al = a - ah, bh = cb - (cb - b), bl = b - bh;
  D const p = a * b;
  return {p, (((ah * bh - p) + ah * bl) + al * bh) + al * bl};
}

[[gnu::always_inline]] inline auto nearest(D x) -> D { return (x + 0x1.8p52) - 0x1.8p52; }

struct Result {
  D sine, cosine;
};

[[gnu::always_inline]] inline auto evaluate(D input, Result& result) -> std::uint64_t {
  auto valid  = (input < 0x1p24) & (input > -0x1p24);
  D    x      = choose(valid, input, D(0.));
  D    j      = nearest(x * 0x1.45f306dc9c883p-1);
  // Cody-Waite: j has at most 24 bits. Both leading products fit in 53 bits.
  D    v      = x - j * 0x1.921fb54p0;
  DD   t      = sum(v, -j * 0x1.10b4612p-30);
  DD   r      = sum(t.hi, t.lo + j * 0x1.676733ae8fe48p-60);
  DD   square = product(r.hi, r.hi);
  D    z = square.hi, zl = square.lo + 2. * r.hi * r.lo;
  // At z0 = 15 k / 2^24 the leading quadratics are exact multiples of 2^-51.
  D    k = nearest(z * (16777216. / 15.)), z0 = k * 0x1.ep-21, delta = (z - z0) + zl;
  D    s0 = 1. + (k * (15. * k - 5. * 0x1p26)) * 0x1p-51;
  D    c0 = 1. + (k * (75. * k - 15. * 0x1p26)) * 0x1p-51;
  D    z2 = z * z, z3 = z * z2, z4 = z2 * z2;
  // Estrin tails starting at r^7 and r^6. Error bounds in docs/ALGORITHMS.md.
  D    st =
    ((-0x1.a01a01a01a01ap-13 + z * 0x1.71de3a556c734p-19) + z2 * (-0x1.ae64567f544e4p-26 + z * 0x1.6124613a86d09p-33))
    + z4
        * ((-0x1.ae7f3e733b81fp-41 + z * 0x1.952c77030ad4ap-49) + z2 * (-0x1.2f49b46814157p-57 + z * 0x1.71b8ef6dcf572p-66));
  D ct =
    ((-0x1.6c16c16c16c17p-10 + z * 0x1.a01a01a01a01ap-16) + z2 * (-0x1.27e4fb7789f5cp-22 + z * 0x1.1eed8eff8d898p-29))
    + z4
        * ((-0x1.93974a8c07c9dp-37 + z * 0x1.ae7f3e733b81fp-45) + z2 * (-0x1.6827863b97d97p-53 + z * 0x1.e542ba4020225p-62));
  D          sc  = delta * ((z + z0) * (1. / 120.) - 1. / 6.) + z3 * st;
  D          cc  = delta * ((z + z0) * (1. / 24.) - .5) + z3 * ct;
  DD         p   = product(r.hi, s0);
  D          low = p.lo + (r.lo * s0 + r.hi * sc);
  D          es  = 0x1p-76 + choose(r.hi < 0., -r.hi, r.hi) * (0x1p-70 + z3 * 0x1p-61);
  D          ec  = 0x1p-70 + z3 * 0x1p-58;
  D          sr = p.hi + (low - es), cr = c0 + (cc - ec);
  auto       safe = (sr == (p.hi + (low + es))) & (cr == (c0 + (cc + ec)));
  D const    q    = j - nearest(j * .25) * 4.;
  auto const swap = (q == 1.) | (q == -1.);
  D          s = choose(swap, cr, sr), c = choose(swap, sr, cr);
  auto const flip_s = (q < -1.) | (q == -1.) | (q > 1.);
  auto const flip_c = (q < -1.) | (q > 0.);
  auto const tiny   = (x < 0x1p-27) & (x > -0x1p-27);
  result.sine       = choose(tiny, x, choose(flip_s, -s, s));
  result.cosine     = choose(tiny, D(1.), choose(flip_c, -c, c));
  return (~mask_of(valid & (tiny | safe))) & ((std::uint64_t{1} << width) - 1);
}
}  // namespace

namespace {
struct Trig {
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
