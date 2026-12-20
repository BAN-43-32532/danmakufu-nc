module;
#include <xsimd/xsimd.hpp>
module dnc.engine.simd;
import std;

namespace engine::simd::detail {
namespace {
using Arch   = xsimd::sse2;
using Native = xsimd::batch<double, Arch>;
}  // namespace

#include "arithmetic.inc"
#include "logic.inc"
#include "trig.inc"

template<>
struct Implementation<tier::sse2>: Logic, Trig {};

#include "instantiate.inc"
template struct Kernel<tier::sse2>;
}  // namespace engine::simd::detail
