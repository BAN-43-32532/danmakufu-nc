module;
#include <xsimd/xsimd.hpp>
module dnh.engine.simd;
import std;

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
