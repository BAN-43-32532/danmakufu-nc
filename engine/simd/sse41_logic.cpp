module;
#include <xsimd/xsimd.hpp>
module dnh.engine.simd;
import std;

namespace engine::simd::detail {
namespace {
using Arch   = xsimd::sse4_1;
using Native = xsimd::batch<double, Arch>;
}  // namespace

#include "arithmetic.inc"
#include "logic.inc"
#include "trig.inc"

template<>
struct Implementation<tier::sse41>: Logic, Trig {};

#include "instantiate.inc"
template struct Kernel<tier::sse41>;
}  // namespace engine::simd::detail
