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
using Arch   = xsimd::avx512f;
using Native = xsimd::batch<double, Arch>;
}  // namespace

#include "arithmetic.inc"
#include "logic.inc"
#include "trig.inc"

template<>
struct Implementation<tier::avx512>: Logic, Trig {};

#include "instantiate.inc"
template struct Kernel<tier::avx512>;
}  // namespace engine::simd::detail
