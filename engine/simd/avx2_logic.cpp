module dnc.engine.simd;
import std;
import dnc.vendor.xsimd_avx2_logic;

namespace ranges = std::ranges;

namespace engine::simd::detail {
template<>
struct Implementation<tier::avx2>: Logic<lanes::D> {};

// Keep the entire 256-bit kernel in the AVX2 translation unit. A template
// imported from the baseline BMI uses the Win64 16-byte stack alignment,
// even for a compiler-generated aligned YMM spill during mask conversion.
template<class Unit>
auto scan_avx2(TextRun run, std::span<char const> bytes) noexcept -> std::size_t {
  constexpr auto width                    = 32uz;  // One YMM register, one mask bit per source byte.
  using Pack [[gnu::vector_size(width)]]  = Unit;
  using Bytes [[gnu::vector_size(width)]] = char;
  std::size_t offset{};
  while (bytes.size() - offset >= width) {
    std::array<char, width> raw;
    ranges::copy(bytes.subspan(offset, width), raw.begin());
    auto const v    = std::bit_cast<Pack>(raw);
    auto       stop = v > 127;
    switch (run) {
    case TextRun::space     : stop = (v != ' ') & (v != '\t') & (v != '\r') & (v != '\v') & (v != '\f'); break;
    case TextRun::identifier: {
      auto const lower = v | 32;
      stop             = ((lower < 'a') | (lower > 'z')) & ((v < '0') | (v > '9')) & (v != '_');
      break;
    }
    case TextRun::quoted: stop |= (v == '"') | (v == '\\') | (v == '\n') | (v == 0); break;
    case TextRun::line  : stop |= (v == '\r') | (v == '\n') | (v == 0); break;
    case TextRun::block : stop |= (v == '*') | (v == '\n') | (v == 0); break;
    }
    auto const mask = static_cast<unsigned>(__builtin_ia32_pmovmskb256(std::bit_cast<Bytes>(stop)));
    if (mask) return offset + static_cast<std::size_t>(std::countr_zero(mask));
    offset += width;
  }
  return offset;
}

auto text_avx2(TextRun run, std::span<char const> bytes, bool wide) noexcept -> std::size_t {
  return wide ? scan_avx2<std::uint16_t>(run, bytes) : scan_avx2<std::uint8_t>(run, bytes);
}

template struct Kernel<tier::avx2>;
}  // namespace engine::simd::detail
