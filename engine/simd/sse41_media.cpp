module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_sse41_media;

namespace engine::simd::detail {
template<>
struct MediaImplementation<tier::sse41>: Media<lanes::FloatOps> {};

template struct MediaKernel<tier::sse41>;
}  // namespace engine::simd::detail
