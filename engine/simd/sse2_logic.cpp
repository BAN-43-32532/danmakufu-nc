module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_sse2_logic;

namespace engine::simd::detail {
template<>
struct Implementation<tier::sse2>: Logic<lanes::D> {};

template struct Kernel<tier::sse2>;
}  // namespace engine::simd::detail
