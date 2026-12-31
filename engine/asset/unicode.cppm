export module dnc.engine.asset.unicode;
import std;
import dnc.engine.core.type;

namespace ranges = std::ranges;

export namespace engine::text {
enum class Encoding : std::uint8_t { utf8, utf8_bom, utf16_le, utf16_le_bom, utf16_be_bom, cp932, cp936 };
enum class CodepagePreference : std::uint8_t { automatic, utf8, cp932, cp936 };

// Selected at startup, before the definition file or any loading jobs run.
auto               set_script_codepage(std::string_view name) noexcept -> void;
[[nodiscard]] auto script_codepage() noexcept -> CodepagePreference;

struct DecodedText {
  std::wstring text;
  Encoding     encoding{};
};

[[nodiscard]] auto decode_script_text(std::span<std::byte const> bytes) -> result<DecodedText>;
[[nodiscard]] auto decode_text(
  std::span<std::byte const> bytes,
  CodepagePreference         pref = CodepagePreference::automatic
) -> result<DecodedText>;
[[nodiscard]] auto from_utf8(std::string_view text) -> result<std::wstring>;
[[nodiscard]] auto to_utf8(std::wstring_view text) -> result<std::string>;
[[nodiscard]] auto decode_ansi(std::string_view input, unsigned page) -> result<std::wstring>;
[[nodiscard]] auto from_codepage(std::string_view text, unsigned page) -> std::wstring;
[[nodiscard]] auto to_codepage(std::wstring_view text, unsigned page) -> std::string;
[[nodiscard]] auto win32_error_message(std::uint32_t code) -> std::wstring;
[[nodiscard]] auto to_utf32(std::wstring_view text) -> result<std::u32string>;

struct ReplaceSpec {
  std::wstring_view source{};
  std::wstring_view pattern{};
  std::wstring_view replacement{};
  std::size_t       limit{std::wstring_view::npos};
  std::size_t       start{0};
};

[[nodiscard]] auto replace_all(ReplaceSpec const& spec) -> std::wstring;
[[nodiscard]] auto trim_legacy_wide(std::wstring_view text) -> std::wstring;

struct TimedToken {
  int         frame{};
  std::string token{};
};

[[nodiscard]] auto parse_timed_tokens(std::string_view text) -> result<std::vector<TimedToken>>;
[[nodiscard]] auto from_utf32(std::u32string_view points) -> result<std::wstring>;
[[nodiscard]] auto utf8_byte_count(std::wstring_view text) noexcept -> std::size_t;

[[nodiscard]] constexpr auto utf16_unit_count(std::wstring_view text) noexcept -> std::size_t {
  if constexpr (sizeof(wchar_t) == 2) return text.size();
  return text.size() + static_cast<std::size_t>(ranges::count_if(text, [](wchar_t ch) {
    return (static_cast<char32_t>(ch) >> 16u) != 0;
  }));
}

[[nodiscard]] auto code_point_count(std::wstring_view text) noexcept -> std::size_t;

[[nodiscard]] constexpr auto scalar(char32_t cp) noexcept -> bool {
  return cp <= 0x10ffff && (cp < 0xd800 || cp > 0xdfff);
}

// Consume one scalar. Invalid input has a distinct sentinel outside Unicode.
[[nodiscard]] constexpr auto take_point(std::wstring_view& input) noexcept -> char32_t {
  if (input.empty()) return 0x110000;
  char32_t const first = static_cast<char32_t>(input.front());
  input.remove_prefix(1);
  if (scalar(first)) return first;
  if (first >= 0xdc00 || input.empty() || input.front() < 0xdc00 || input.front() > 0xdfff) return 0x110000;
  char32_t const second = static_cast<char32_t>(input.front());
  input.remove_prefix(1);
  return 0x10000 + ((first - 0xd800) << 10u) + (second - 0xdc00);
}

auto               append_point(std::wstring& output, char32_t cp) -> void;
[[nodiscard]] auto read_utf16(std::span<std::byte const> bytes, bool big = false) -> std::wstring;
[[nodiscard]] auto utf16_units(std::wstring_view value) -> std::u16string;
[[nodiscard]] auto truncate_points(std::wstring_view text, std::size_t max_points) -> std::wstring;
[[nodiscard]] auto split_command_line(std::wstring_view cmd) -> result<std::vector<std::wstring>>;
[[nodiscard]] auto parse_bool_flag(std::string_view value) noexcept -> result<bool>;
}  // namespace engine::text
