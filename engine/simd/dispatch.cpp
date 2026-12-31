module;
#if !defined(DNC_SCALAR_ONLY) && (defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86))
#  include <cpuid.h>
#endif
module dnc.engine.simd;
import std;

namespace ranges = std::ranges;

namespace engine::simd {
// Segment constants are prepared once. The inner loop only handles packed circle data.
Segment::Segment(Point start, Point end, double thickness) noexcept:
  x(start.x),
  y(start.y),
  u(end.x),
  v(end.y),
  width(thickness),
  dx(u - x),
  dy(v - y),
  length(std::sqrt(dx * dx + dy * dy)),
  unit_x(length == 0 ? 0 : dx / length),
  unit_y(length == 0 ? 0 : dy / length) {}

auto capabilities() noexcept -> Capabilities {
#if !defined(DNC_SCALAR_ONLY) && (defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86))
  unsigned a{}, b{}, c{}, d{};
  if (!__get_cpuid(1, &a, &b, &c, &d)) return {};
  Capabilities       caps{static_cast<bool>(d & bit_SSE2), static_cast<bool>(c & bit_SSE4_1)};
  constexpr unsigned needed =
    static_cast<unsigned>(bit_XSAVE) | static_cast<unsigned>(bit_OSXSAVE) | static_cast<unsigned>(bit_AVX);
  if ((c & needed) != needed) return caps;
  unsigned lo{}, hi{};
  asm volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
  if ((lo & 6u) != 6) return caps;
  caps.fma = static_cast<bool>(c & bit_FMA);
  if (!__get_cpuid_count(7, 0, &a, &b, &c, &d)) return caps;
  caps.avx2   = static_cast<bool>(b & bit_AVX2);
  caps.avx512 = caps.avx2 && (lo & 0xe6u) == 0xe6 && static_cast<bool>(b & bit_AVX512F);
  return caps;
#else
  return {};
#endif
}

auto ascii_run(
  [[maybe_unused]] tier                  level,
  [[maybe_unused]] TextRun               run,
  [[maybe_unused]] std::span<char const> bytes,
  [[maybe_unused]] bool                  wide
) noexcept -> std::size_t {
#if !defined(DNC_SCALAR_ONLY) && (defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86))
  if (level >= tier::avx2) return detail::text_avx2(run, bytes, wide);
  if (level >= tier::sse2) return detail::text_sse2(run, bytes, wide);
#elif defined(__wasm_simd128__)
  constexpr auto width = 16;  // WebAssembly v128.
  return wide ? detail::text_blocks<std::uint16_t, width>(run, bytes)
              : detail::text_blocks<std::uint8_t, width>(run, bytes);
#endif
  return 0;  // The caller always owns the scalar tail.
}

auto name(tier value) noexcept -> std::string_view {
  constexpr std::array names{"scalar", "sse2", "sse41", "avx2", "avx512"};
  return names[static_cast<unsigned>(value)];
}

Plan::Plan() noexcept: level_(tier::scalar) {
  if (!select("auto")) level_ = tier::scalar;
}

auto Plan::select(std::string_view requested) noexcept -> bool {
  auto caps = capabilities();
  for (auto t: {tier::avx512, tier::avx2, tier::sse41, tier::sse2, tier::scalar}) {
    if (requested != name(t) && !(requested == "auto" && t != tier::avx512)) continue;
    if (
      (t == tier::avx512 && !caps.avx512)
      || (t == tier::avx2 && !caps.avx2)
      || (t == tier::sse41 && !caps.sse41)
      || (t == tier::sse2 && !caps.sse2)
    )
      continue;
    level_ = t;
    media_ = media_tier(t, caps);
    return true;
  }
  return false;
}

namespace {
template<template<tier> class Batch = detail::Kernel>
auto dispatch(tier level, auto fn) noexcept -> void {
#if !defined(DNC_SCALAR_ONLY) && (defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86))
  switch (level) {
  case tier::avx512: fn(Batch<tier::avx512>{}); break;
  case tier::avx2  : fn(Batch<tier::avx2>{}); break;
  case tier::sse41 : fn(Batch<tier::sse41>{}); break;
  case tier::sse2  : fn(Batch<tier::sse2>{}); break;
  case tier::scalar: fn(Batch<tier::scalar>{}); break;
  }
#else
  static_cast<void>(level);
  fn(Batch<tier::scalar>{});
#endif
}
}  // namespace

auto detail::finish(Column const& angles, Waves& result, Mask const& mask, std::size_t n) noexcept -> Statistics {
  Statistics stats{};
  for (std::size_t j = 0; j < mask.size(); ++j) {
    auto bits = mask[j];
    while (bits) {
      auto i = j * 64 + static_cast<unsigned>(std::countr_zero(bits));
      bits  &= bits - 1;
      if (i >= n) break;
      auto p           = reference(angles[i]);
      result.sine[i]   = p.sine;
      result.cosine[i] = p.cosine;
      ++stats.fallback;
    }
  }
  return stats;
}

auto detail::finish(Polar& b, Bounds const& r, Mask& outside, Mask const& pending) noexcept -> Statistics {
  Statistics stats{};
  for (std::size_t j = 0; j < pending.size(); ++j) {
    auto bits = pending[j];
    while (bits) {
      auto const i    = j * 64 + static_cast<unsigned>(std::countr_zero(bits));
      auto const wave = reference(b.degrees[i] * 0x1.921fb54442d18p1 / 180.);
      auto const x = b.x[i] += b.speed[i] * wave.cosine;
      auto const y = b.y[i] += b.speed[i] * wave.sine;
      auto const bit         = std::uint64_t{1} << (i % 64);
      if (x < r.left || x > r.right || y < r.top || y > r.bottom) outside[j] |= bit;
      else outside[j] &= ~bit;
      ++stats.fallback;
      bits &= bits - 1;
    }
  }
  return stats;
}

auto Plan::linear(Linear& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) const noexcept -> void {
  m = {};
  n = ranges::min(n, capacity);
  dispatch(level_, [&](auto k) {
    if (mode.constant_speed && !mode.frozen) k.coast(b, r, m, n);
    else k.linear(b, r, m, n, mode);
  });
}

auto Plan::polar(Polar& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) const noexcept -> Statistics {
  m = {};
  Statistics stats{};
  dispatch(level_, [&](auto k) { stats = k.polar(b, r, m, ranges::min(n, capacity), mode); });
  return stats;
}

auto Plan::sincos(Column const& a, Waves& result, std::size_t n) const noexcept -> Statistics {
  n = ranges::min(n, capacity);
  Mask uncertain{};
  dispatch(level_, [&](auto k) { k.candidate(a, result, uncertain, n); });
  return detail::finish(a, result, uncertain, n);
}

auto Plan::circles(Circles const& c, Circle const& q, Hits& h, std::size_t n) const noexcept -> void {
  h.count = 0;
  dispatch(level_, [&](auto k) { k.circles(c, q, h, ranges::min(n, capacity)); });
}

auto Plan::chain(Circles const& c, std::span<Segment const> lines, Hits& h, std::size_t n) const noexcept -> void {
  h.count = 0;
  dispatch(level_, [&](auto k) { k.chain(c, lines, h, ranges::min(n, capacity)); });
}

auto Plan::gain(std::span<float> rates) const noexcept -> void {
  dispatch<detail::MediaKernel>(media_, [&](auto k) { k.gain(rates); });
}

auto Plan::mix(Mix const& m) const noexcept -> bool {
  if (m.output.size() != m.source.size() || m.gains.size() != m.source.size()) return false;
  dispatch<detail::MediaKernel>(media_, [&](auto k) { k.mix(m); });
  return true;
}

auto Plan::transform(Visual const& v) const noexcept -> bool {
  auto n = v.x.size();
  if (v.y.size() != n || v.z.size() != n || v.u.size() != n || v.v.size() != n || v.w.size() != n) return false;
  dispatch<detail::MediaKernel>(media_, [&](auto k) { k.transform(v); });
  return true;
}

auto Plan::interpolate(std::span<float const> a, std::span<float const> b, float t, std::span<float> out) const noexcept
  -> bool {
  if (a.size() != b.size() || out.size() != a.size()) return false;
  dispatch<detail::MediaKernel>(media_, [&](auto k) { k.interpolate(a, b, t, out); });
  return true;
}
}  // namespace engine::simd
