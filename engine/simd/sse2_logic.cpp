module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_sse2_logic;

namespace engine::simd::detail {
template<>
struct Implementation<tier::sse2>: Logic<lanes::D> {};

auto text_sse2(TextRun run, std::span<char const> bytes, bool wide) noexcept -> std::size_t {
  // SSE2 uses 128-bit registers.
  constexpr auto width = 16;
  return wide ? text_blocks<std::uint16_t, width>(run, bytes) : text_blocks<std::uint8_t, width>(run, bytes);
}

template struct Kernel<tier::sse2>;
}  // namespace engine::simd::detail
