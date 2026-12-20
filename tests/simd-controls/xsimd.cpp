#include <xsimd/xsimd.hpp>

import std;
#include "control.hpp"
using V = xsimd::batch<double, xsimd::avx2>;

void move_batch(Block& b) {
  for (std::size_t i = 0; i < n; i += 4) {
    auto load = [&](auto& a) { return V::load_aligned(a.data() + i); };
    auto vx = load(b.vx) + load(b.ax), vy = load(b.vy) + load(b.ay);
    vx.store_aligned(b.vx.data() + i);
    vy.store_aligned(b.vy.data() + i);
    (load(b.x) + vx).store_aligned(b.x.data() + i);
    (load(b.y) + vy).store_aligned(b.y.data() + i);
  }
}

void filter_batch(Block& b) {
  for (std::size_t i = 0; i < n; i += 4) {
    auto load = [&](auto& a) { return V::load_aligned(a.data() + i); };
    auto x = load(b.x) - 192., y = load(b.y) - 224., r = load(b.r) + 4.;
    b.mask[i / 4] = static_cast<unsigned char>((x * x + y * y <= r * r).mask());
  }
}
