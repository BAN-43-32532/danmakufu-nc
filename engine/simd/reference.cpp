module          dnh.engine.simd;
extern "C" void cr_sincos(double, double*, double*);

namespace engine::simd {
auto reference(double x) noexcept -> Pair {
  Pair out{};
  cr_sincos(x, &out.sine, &out.cosine);
  return out;
}

auto sincos(double x) noexcept -> Pair { return reference(x); }
}  // namespace engine::simd
