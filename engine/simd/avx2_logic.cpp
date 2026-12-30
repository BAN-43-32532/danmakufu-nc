module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_avx2_logic;

namespace engine::simd::detail {
template<>
struct Implementation<tier::avx2>: Logic<lanes::D> {};

auto text_avx2(TextRun run, std::span<char const> bytes, bool wide) noexcept -> std::size_t {
  // AVX2 uses 256-bit registers.
  constexpr auto width = 32;
  return wide ? text_blocks<std::uint16_t, width>(run, bytes) : text_blocks<std::uint8_t, width>(run, bytes);
}

template struct Kernel<tier::avx2>;
}  // namespace engine::simd::detail
