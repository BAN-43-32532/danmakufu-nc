#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>

#include "control.hpp"

int main() {
  if (!__builtin_cpu_supports("avx2")) return 77;
  Block        b{};
  std::mt19937 rng(73);
  for (std::size_t i = 0; i < n; ++i) {
    b.x[i]  = double(rng() % 384);
    b.y[i]  = double(rng() % 448);
    b.vx[i] = double(rng() % 100) * 1e-5;
    b.vy[i] = -b.vx[i];
    b.ax[i] = double(rng() % 11) * 1e-10;
    b.ay[i] = -b.ax[i];
    b.r[i]  = double(rng() % 100) + 4.;
  }
  auto time = [&](auto op) {
    std::array<double, 101> times{};
    for (auto& t: times) {
      auto start = std::chrono::steady_clock::now();
      for (int j = 0; j < 128; ++j) op(b);
      t = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / 128.;
    }
    std::sort(times.begin(), times.end());
    return times[50];
  };
  auto          move   = time([](Block& a) { move_batch(a); });
  auto          filter = time([](Block& a) { filter_batch(a); });
  std::uint64_t sum    = 0;
  for (std::size_t i = 0; i < n; ++i) {
    sum    = sum * 31 + std::bit_cast<std::uint64_t>(b.x[i]) + std::bit_cast<std::uint64_t>(b.y[i]);
    auto x = b.x[i] - 192., y = b.y[i] - 224., r = b.r[i] + 4.;
    if (((b.mask[i / 4] >> (i % 4)) & 1) != (x * x + y * y <= r * r)) return 1;
  }
  for (auto m: b.mask) sum = sum * 31 + m;
  std::printf("move=%.4f filter=%.4f checksum=%llu\n", move, filter, sum);
}
