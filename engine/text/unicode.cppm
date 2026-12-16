module;
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
export module dnh.engine.unicode;
import dnh.engine.core.types;

export namespace engine::text {
enum class Encoding : std::uint8_t { utf8, utf8_bom, utf16_le, utf16_le_bom, utf16_be_bom, cp932 };

struct DecodedText {
  std::wstring text;
  Encoding     encoding{};
};

[[nodiscard]] auto decode_text(std::span<std::byte const> bytes) -> result<DecodedText>;
[[nodiscard]] auto from_utf8(std::string_view text) -> result<std::wstring>;
[[nodiscard]] auto to_utf8(std::wstring_view text) -> result<std::string>;
[[nodiscard]] auto to_utf32(std::wstring_view text) -> result<std::u32string>;
[[nodiscard]] auto from_utf32(std::u32string_view points) -> result<std::wstring>;
[[nodiscard]] auto utf8_byte_count(std::wstring_view text) noexcept -> std::size_t;

[[nodiscard]] constexpr auto utf16_unit_count(std::wstring_view text) noexcept -> std::size_t { return text.size(); }

[[nodiscard]] auto code_point_count(std::wstring_view text) noexcept -> std::size_t;

[[nodiscard]] constexpr auto scalar(char32_t cp) noexcept -> bool {
  return cp <= 0x10ffff && (cp < 0xd800 || cp > 0xdfff);
}

// Consume one scalar. Invalid input has a distinct sentinel outside Unicode.
[[nodiscard]] constexpr auto take_point(std::wstring_view& input) noexcept -> char32_t {
  if (input.empty()) return 0x110000;
  char32_t const first = input.front();
  input.remove_prefix(1);
  if (scalar(first)) return first;
  if (first >= 0xdc00 || input.empty() || input.front() < 0xdc00 || input.front() > 0xdfff) return 0x110000;
  char32_t const second = input.front();
  input.remove_prefix(1);
  return 0x10000 + ((first - 0xd800) << 10u) + (second - 0xdc00);
}

auto append_point(std::wstring& output, char32_t cp) -> void;
}  // namespace engine::text
