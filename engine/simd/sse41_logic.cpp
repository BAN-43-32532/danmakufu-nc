module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_sse41_logic;

namespace engine::simd::detail {
template<>
struct Implementation<tier::sse41>: Logic<lanes::D> {};

template struct Kernel<tier::sse41>;
}  // namespace engine::simd::detail
