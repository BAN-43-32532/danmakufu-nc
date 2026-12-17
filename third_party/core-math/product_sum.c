/* Local support for CORE-MATH reductions under RN-even, without hardware
   contraction or a dependency on the system math library. */
#include <stdint.h>
#include <string.h>

typedef unsigned __int128 wide;

static uint64_t bits(double x) {
  uint64_t r;
  memcpy(&r, &x, sizeof r);
  return r;
}

static double number(uint64_t x) {
  double r;
  memcpy(&r, &x, sizeof r);
  return r;
}

static uint64_t mantissa(uint64_t x) {
  return (x & ((UINT64_C(1) << 52) - 1)) | ((x >> 52) ? UINT64_C(1) << 52 : 0);
}

static int exponent(uint64_t x) {
  int e = (int)(x >> 52);
  return (e ? e : 1) - 1075;
}

static int top(wide x) {
  uint64_t hi = x >> 64;
  return hi ? 127 - __builtin_clzll(hi) : 63 - __builtin_clzll((uint64_t)x);
}

/* Put the leading bit at 126, leaving one carry bit and at least 21
   trailing bits below an exact 106-bit product. Only the smaller operand
   can lose bits. A discarded tail sets the sticky bit; when this happens
   the exponents are too far apart for cancellation to expose that bit. */
static wide align_term(wide m, int shift) {
  if (shift >= 0) return m << shift;
  if (shift <= -128) return 1;
  wide q = m >> -shift;
  return q | ((q << -shift) != m);
}

double dnh_round_product_sum(double x, double y, double z) {
  const uint64_t sign = UINT64_C(1) << 63, inf = UINT64_C(0x7ff) << 52;
  uint64_t a = bits(x) & ~sign, b = bits(y) & ~sign, c = bits(z) & ~sign;
  if (!a || !b || a >= inf || b >= inf) return x*y + z;
  if (!c) return x*y;
  if (c >= inf) return z + z;
  wide p = (wide)mantissa(a) * mantissa(b), q = mantissa(c);
  int ep = exponent(a) + exponent(b), eq = exponent(c);
  int hp = ep + top(p), hq = eq + top(q);
  int base = (hp > hq ? hp : hq) - 126;
  p = align_term(p, ep - base);
  q = align_term(q, eq - base);
  uint64_t ps = (bits(x) ^ bits(y)) & sign, qs = bits(z) & sign;
  if (ps != qs && p == q) return 0.;
  wide m = ps == qs ? p+q : (p > q ? p-q : q-p);
  uint64_t s = p >= q ? ps : qs;
  int h = top(m), e = base + h;
  if (e > 1023) return number(s | inf);
  if (e < -1075) return number(s);
  int unit = e < -1022 ? -1074 : e - 52;
  int n = unit - base;
  /* A nearly cancelling addend can leave fewer than 53 significant
     bits. The residual is exact, so left-align it without rounding. */
  if (n <= 0)
    return number(s | (((uint64_t)(unit + 1074) << 52) + (uint64_t)(m << -n)));
  wide half = (wide)1 << (n-1);
  wide tail = m & (half | (half-1));
  uint64_t r = n == 128 ? 0 : (uint64_t)(m >> n);
  r += tail > half || (tail == half && (r & 1));
  return number(s | (((uint64_t)(unit + 1074) << 52) + r));
}
