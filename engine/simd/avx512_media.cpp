module;
#include <xsimd/xsimd.hpp>
module dnh.engine.simd;
import std;

namespace engine::simd::detail {
namespace {
using Arch = xsimd::avx512f;

using F = xsimd::batch<float, Arch>;
}  // namespace

#include "media.inc"

template<>
struct MediaImplementation<tier::avx512>: Media {};

#include "outputs.inc"
template struct MediaKernel<tier::avx512>;
}  // namespace engine::simd::detail
