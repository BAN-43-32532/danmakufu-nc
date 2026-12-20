module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_avx2_media;

namespace engine::simd::detail {
template<>
struct MediaImplementation<tier::avx2>: Media<lanes::FloatOps> {};

template struct MediaKernel<tier::avx2>;
}  // namespace engine::simd::detail
