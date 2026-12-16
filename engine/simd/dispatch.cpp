module;
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cpuid.h>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
module dnh.engine.simd;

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
  unsigned a{}, b{}, c{}, d{};
  if (!__get_cpuid(1, &a, &b, &c, &d)) return {};
  Capabilities       caps{bool(d & bit_SSE2), bool(c & bit_SSE4_1)};
  constexpr unsigned needed =
    static_cast<unsigned>(bit_XSAVE) | static_cast<unsigned>(bit_OSXSAVE) | static_cast<unsigned>(bit_AVX);
  if ((c & needed) != needed) return caps;
  unsigned lo{}, hi{};
  asm volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
  if ((lo & 6u) != 6) return caps;
  caps.fma = bool(c & bit_FMA);
  if (!__get_cpuid_count(7, 0, &a, &b, &c, &d)) return caps;
  caps.avx2   = bool(b & bit_AVX2);
  caps.avx512 = caps.avx2 && (lo & 0xe6u) == 0xe6 && bool(b & bit_AVX512F);
  return caps;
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
  switch (level) {
  case tier::avx512: fn(Batch<tier::avx512>{}); break;
  case tier::avx2  : fn(Batch<tier::avx2>{}); break;
  case tier::sse41 : fn(Batch<tier::sse41>{}); break;
  case tier::sse2  : fn(Batch<tier::sse2>{}); break;
  case tier::scalar: fn(Batch<tier::scalar>{}); break;
  }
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

auto Plan::linear(Linear& b, Bounds const& r, Mask& m, std::size_t n) const noexcept -> void {
  m = {};
  dispatch(level_, [&](auto k) { k.linear(b, r, m, std::min(n, capacity)); });
}

auto Plan::polar(Polar& b, Bounds const& r, Mask& m, std::size_t n, WaveCache* cache) const noexcept -> Statistics {
  n = std::min(n, capacity);
  m = {};
  Waves result;
  dispatch(level_, [&](auto k) { k.angles(b, n); });
  Statistics stats{};
  if (!cache) stats = sincos(b.radians, result, n);
  else {
    // Bursts can share headings even when position, speed and limits differ.
    // Hash collisions are misses. Match all input bits, including -0 and NaN payloads.
    auto lookup = [&](std::uint64_t bits) -> WaveCache::Entry& {
      constexpr auto index_bits = static_cast<unsigned>(std::countr_zero(capacity * 4));
      static_assert(std::has_single_bit(capacity * 4));
      // Fibonacci hashing: use the high bits of the golden-ratio product.
      return cache->entries_[(bits * 0x9e3779b97f4a7c15ULL) >> (64u - index_bits)];
    };
    Column                            misses;
    std::array<std::size_t, capacity> lanes;
    std::size_t                       count{};
    for (std::size_t i = 0; i < n; ++i) {
      auto const  key   = std::bit_cast<std::uint64_t>(b.radians[i]);
      auto const& entry = lookup(key);
      if (entry.key == key) {
        result.sine[i]   = entry.wave.sine;
        result.cosine[i] = entry.wave.cosine;
      } else {
        lanes[count]    = i;
        misses[count++] = b.radians[i];
      }
    }
    if (count) {
      Waves fresh;
      stats = sincos(misses, fresh, count);
      for (std::size_t j = 0; j < count; ++j) {
        auto const key = std::bit_cast<std::uint64_t>(misses[j]);
        lookup(key)    = {
          key, {fresh.sine[j], fresh.cosine[j]}
        };
        result.sine[lanes[j]]   = fresh.sine[j];
        result.cosine[lanes[j]] = fresh.cosine[j];
      }
    }
  }
  dispatch(level_, [&](auto k) { k.integrate(b, result, r, m, n); });
  return stats;
}

auto Plan::sincos(Column const& a, Waves& result, std::size_t n) const noexcept -> Statistics {
  n = std::min(n, capacity);
  Mask uncertain{};
  dispatch(level_, [&](auto k) { k.candidate(a, result, uncertain, n); });
  return detail::finish(a, result, uncertain, n);
}

auto Plan::circles(Circles const& c, Circle const& q, Hits& h, std::size_t n) const noexcept -> void {
  h.count = 0;
  dispatch(level_, [&](auto k) { k.circles(c, q, h, std::min(n, capacity)); });
}

auto Plan::chain(Circles const& c, std::span<Segment const> lines, Hits& h, std::size_t n) const noexcept -> void {
  h.count = 0;
  dispatch(level_, [&](auto k) { k.chain(c, lines, h, std::min(n, capacity)); });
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
