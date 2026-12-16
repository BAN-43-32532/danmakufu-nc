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
using Arch = xsimd::sse4_1;

using F = xsimd::batch<float, Arch>;
}  // namespace

#include "media.inc"

template<>
struct MediaImplementation<tier::sse41>: Media {};

#include "outputs.inc"
template struct MediaKernel<tier::sse41>;
}  // namespace engine::simd::detail
