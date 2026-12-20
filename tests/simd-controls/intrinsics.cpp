module;
#include <immintrin.h>

module dnc.tests.control;
import std;

void move_batch(Block& b) {
  for (std::size_t i = 0; i < n; i += 4) {
    auto load = [&](auto& a) { return _mm256_load_pd(a.data() + i); };
    auto vx = _mm256_add_pd(load(b.vx), load(b.ax)), vy = _mm256_add_pd(load(b.vy), load(b.ay));
    _mm256_store_pd(b.vx.data() + i, vx);
    _mm256_store_pd(b.vy.data() + i, vy);
    _mm256_store_pd(b.x.data() + i, _mm256_add_pd(load(b.x), vx));
    _mm256_store_pd(b.y.data() + i, _mm256_add_pd(load(b.y), vy));
  }
}

void filter_batch(Block& b) {
  for (std::size_t i = 0; i < n; i += 4) {
    auto load = [&](auto& a) { return _mm256_load_pd(a.data() + i); };
    auto x = _mm256_sub_pd(load(b.x), _mm256_set1_pd(192.)), y = _mm256_sub_pd(load(b.y), _mm256_set1_pd(224.)),
         r        = _mm256_add_pd(load(b.r), _mm256_set1_pd(4.));
    auto d        = _mm256_add_pd(_mm256_mul_pd(x, x), _mm256_mul_pd(y, y));
    b.mask[i / 4] = static_cast<unsigned char>(_mm256_movemask_pd(_mm256_cmp_pd(d, _mm256_mul_pd(r, r), _CMP_LE_OQ)));
  }
}
