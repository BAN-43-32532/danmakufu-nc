module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_avx2_logic;

namespace engine::simd::detail {
template<>
struct Implementation<tier::avx2>: Logic<lanes::D> {};

template struct Kernel<tier::avx2>;
}  // namespace engine::simd::detail
