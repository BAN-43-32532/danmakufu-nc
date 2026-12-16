# CORE-MATH binary64 sincos

INRIA [source](https://gitlab.inria.fr/core-math/core-math/-/tree/97a2730c0796f8f3a5869f23d922eaf7c748ad41/src/binary64/sincos), revision 97a2730c0796f8f3a5869f23d922eaf7c748ad41. MIT license. The source retains its original authors and notices.

This copy targets binary64 round-to-nearest-even with gradual underflow. The upstream explicit fused operations would still require a runtime fma with -mno-fma. The local port recovers product residuals with Dekker splitting, uses cancellation plus the residual for the exact moderate reduction, handles tiny arguments directly, and uses the add/subtract rounding constant for the bounded nonnegative index. Directed rounding, errno and floating-point exception flags are outside this engine contract.

The test fixture contains a deterministic subset of upstream sincos.wc. The full upstream corpus can also be passed to the test executable.
