module dnh.engine.simd;

namespace engine::simd {
auto sincos(double x) noexcept -> Pair { return reference(x); }
}  // namespace engine::simd
