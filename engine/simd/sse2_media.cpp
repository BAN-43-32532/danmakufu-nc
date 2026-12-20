module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_sse2_media;

namespace engine::simd::detail {
template<>
struct MediaImplementation<tier::sse2>: Media<lanes::FloatOps> {};

template struct MediaKernel<tier::sse2>;
}  // namespace engine::simd::detail
