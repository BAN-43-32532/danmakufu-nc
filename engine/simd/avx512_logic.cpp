module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_avx512_logic;

namespace engine::simd::detail {
template<>
struct Implementation<tier::avx512>: Logic<lanes::D> {};

template struct Kernel<tier::avx512>;
}  // namespace engine::simd::detail
