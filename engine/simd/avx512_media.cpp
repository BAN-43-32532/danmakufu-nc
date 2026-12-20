module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_avx512_media;

namespace engine::simd::detail {
template<>
struct MediaImplementation<tier::avx512>: Media<lanes::FloatOps> {};

template struct MediaKernel<tier::avx512>;
}  // namespace engine::simd::detail
