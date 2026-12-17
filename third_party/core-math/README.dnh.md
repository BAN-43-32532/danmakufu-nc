# CORE-MATH binary64

INRIA [source](https://gitlab.inria.fr/core-math/core-math/-/tree/97a2730c0796f8f3a5869f23d922eaf7c748ad41/src/binary64/sincos), revision 97a2730c0796f8f3a5869f23d922eaf7c748ad41. MIT license. The source retains its original authors and notices.

This copy targets binary64 round-to-nearest-even with gradual underflow. The upstream explicit fused operations would still require a runtime fma with -mno-fma. The local port recovers product residuals with Dekker splitting, uses cancellation plus the residual for the exact moderate reduction, handles tiny arguments directly, and uses the add/subtract rounding constant for the bounded nonnegative index. Directed rounding, errno and floating-point exception flags are outside this engine contract.

The test fixture contains a deterministic subset of upstream sincos.wc. The full upstream corpus can also be passed to the test executable.

## Elementary functions

The asin, acos, atan, atan2, tan, log, log10 and pow directories contain the C sources and private headers from the same [INRIA revision](https://gitlab.inria.fr/core-math/core-math/-/tree/97a2730c0796f8f3a5869f23d922eaf7c748ad41/src/binary64). Each file retains its authors and license.

For these functions the port replaces explicit fused builtins with dnh_round_product_sum. This local routine uses a 106-bit exact integer product and sticky alignment in an unsigned 128-bit accumulator, with one nearest-even rounding step including the subnormal range. No CPU FMA instruction or CRT fma is used. Finite roundeven sites use the compiler rint builtin under the engine's nearest-even contract. tests/script.cpp compares against quadmath on a grid of binary fractions.
