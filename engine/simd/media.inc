namespace {
struct Media {
  [[gnu::always_inline]] static inline auto gain(std::span<float> a) noexcept -> void {
    std::size_t i = 0;
    for (; i + F::size <= a.size(); i += F::size) {
      auto x        = F::load_unaligned(a.data() + i);
      auto positive = x > F(0.F);
      auto y        = xsimd::exp(xsimd::log(xsimd::select(positive, x, F(1.F))) * F(1.66F));
      xsimd::select(positive, xsimd::select(x < F(1.F), y, F(1.F)), F(0.F)).store_unaligned(a.data() + i);
    }
    MediaKernel<tier::scalar>::gain(a.subspan(i));
  }

  [[gnu::always_inline]] static inline auto mix(Mix const& m) noexcept -> void {
    std::size_t i = 0;
    for (; i + F::size <= m.output.size(); i += F::size) {
      auto a = F::load_unaligned(m.source.data() + i), b = F::load_unaligned(m.gains.data() + i),
           c = F::load_unaligned(m.output.data() + i);
      xsimd::fma(a, b, c).store_unaligned(m.output.data() + i);
    }
    MediaKernel<tier::scalar>::mix({m.source.subspan(i), m.gains.subspan(i), m.output.subspan(i)});
  }

  [[gnu::always_inline]] static inline auto transform(Visual const& v) noexcept -> void {
    std::size_t i = 0;
    for (; i + F::size <= v.x.size(); i += F::size) {
      auto x = F::load_unaligned(v.x.data() + i), y = F::load_unaligned(v.y.data() + i),
           z   = F::load_unaligned(v.z.data() + i);
      auto row = [&](unsigned j) {
        auto const& a = v.matrix;
        return xsimd::fma(x, F(a[j]), xsimd::fma(y, F(a[j + 1]), xsimd::fma(z, F(a[j + 2]), F(a[j + 3]))));
      };
      row(0).store_unaligned(v.u.data() + i);
      row(4).store_unaligned(v.v.data() + i);
      row(8).store_unaligned(v.w.data() + i);
    }
    MediaKernel<tier::scalar>::transform(
      {v.x.subspan(i), v.y.subspan(i), v.z.subspan(i), v.u.subspan(i), v.v.subspan(i), v.w.subspan(i), v.matrix}
    );
  }

  [[gnu::always_inline]] static inline auto
  interpolate(std::span<float const> a, std::span<float const> b, float t, std::span<float> out) noexcept -> void {
    std::size_t i = 0;
    for (; i + F::size <= a.size(); i += F::size) {
      auto x = F::load_unaligned(a.data() + i), y = F::load_unaligned(b.data() + i);
      xsimd::fma(y - x, F(t), x).store_unaligned(out.data() + i);
    }
    MediaKernel<tier::scalar>::interpolate(a.subspan(i), b.subspan(i), t, out.subspan(i));
  }
};
}  // namespace
