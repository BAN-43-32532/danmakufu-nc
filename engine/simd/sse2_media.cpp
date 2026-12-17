module;
#include <xsimd/xsimd.hpp>
module dnh.engine.simd;
import std;

namespace engine::simd::detail {
namespace {
using Arch = xsimd::sse2;

using F = xsimd::batch<float, Arch>;
}  // namespace

#include "media.inc"

template<>
struct MediaImplementation<tier::sse2>: Media {};

#include "outputs.inc"
template struct MediaKernel<tier::sse2>;
}  // namespace engine::simd::detail
