module;
#include <xsimd/xsimd.hpp>
module dnc.engine.simd;
import std;

namespace engine::simd::detail {
namespace {
using Arch = xsimd::sse4_1;

using F = xsimd::batch<float, Arch>;
}  // namespace

#include "media.inc"

template<>
struct MediaImplementation<tier::sse41>: Media {};

#include "outputs.inc"
template struct MediaKernel<tier::sse41>;
}  // namespace engine::simd::detail
