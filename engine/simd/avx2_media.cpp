module;
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <xsimd/xsimd.hpp>
module dnh.engine.simd;

namespace engine::simd::detail {
namespace {
using Arch = xsimd::fma3<xsimd::avx2>;

using F = xsimd::batch<float, Arch>;
}  // namespace

#include "media.inc"

template<>
struct MediaImplementation<tier::avx2>: Media {};

#include "outputs.inc"
template struct MediaKernel<tier::avx2>;
}  // namespace engine::simd::detail
