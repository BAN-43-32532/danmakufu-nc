module dnc.engine.script.vm;
import std;
import dnc.engine.core.math;
import dnc.engine.asset.unicode;
import dnc.engine.sim.world;
import dnc.engine.simd;

namespace engine::script {
enum TokenKind : std::uint8_t {
  tk_end,
  tk_invalid,
  tk_word,
  tk_real,
  tk_char,
  tk_string,
  tk_open_par,
  tk_close_par,
  tk_open_bra,
  tk_close_bra,
  tk_open_cur,
  tk_close_cur,
  tk_open_abs,
  tk_close_abs,
  tk_comma,
  tk_semicolon,
  tk_tilde,
  tk_assign,
  tk_plus,
  tk_minus,
  tk_inc,
  tk_dec,
  tk_asterisk,
  tk_slash,
  tk_percent,
  tk_caret,
  tk_e,
  tk_g,
  tk_ge,
  tk_l,
  tk_le,
  tk_ne,
  tk_exclamation,
  tk_ampersand,
  tk_and_then,
  tk_vertical,
  tk_or_else,
  tk_at,
  tk_add_assign,
  tk_subtract_assign,
  tk_multiply_assign,
  tk_divide_assign,
  tk_remainder_assign,
  tk_power_assign,
  tk_range,
  tk_alternative,
  tk_ascent,
  tk_break,
  tk_case,
  tk_descent,
  tk_else,
  tk_function,
  tk_if,
  tk_in,
  tk_let,
  tk_local,
  tk_loop,
  tk_others,
  tk_real_keyword,
  tk_return,
  tk_sub,
  tk_task,
  tk_times,
  tk_while,
  tk_yield,
  tk_integer,
  tk_type,
  tk_const,
  tk_for,
  tk_each,
  tk_continue,
  tk_async,
  tk_wait,
  tk_funcptr,
  tk_query,
  tk_colon,
  tk_left,
  tk_right,
  tk_xor,
  tk_quotient,
  tk_concat_assign,
  tk_left_assign,
  tk_right_assign,
  tk_or_assign,
  tk_and_assign,
  tk_quotient_assign,
  tk_variadic,
};

namespace {
enum class Class : std::uint8_t { space = 1, digit = 2, hex = 4, first = 8, part = 16, quote = 32, op = 64, eol = 128 };

constexpr auto ascii = [] consteval {
  std::array<std::uint8_t, 256> table{};
  auto                          set = [&](std::string_view set_chars, Class flag) {
    for (auto c: set_chars) table[static_cast<unsigned char>(c)] |= std::to_underlying(flag);
  };
  constexpr std::string_view digits{"0123456789"};
  constexpr std::string_view letters{"_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"};
  set(" \t\v\f\r\n", Class::space);
  set("\r\n", Class::eol);
  set(digits, Class::digit);
  set(digits, Class::hex);
  set("ABCDEFabcdef", Class::hex);
  set(letters, Class::first);
  set(letters, Class::part);
  set(digits, Class::part);
  set("\"'\\", Class::quote);
  set("()[]{}@,;~*/%^=><!+-&|.?:", Class::op);
  return table;
}();

constexpr auto has(wchar_t ch, Class flag) noexcept -> bool {
  auto const code = static_cast<unsigned>(ch);
  return code < ascii.size() && (ascii[code] & std::to_underlying(flag));
}

constexpr auto ascii_digit(wchar_t ch) noexcept -> bool { return has(ch, Class::digit); }

constexpr auto ascii_hex(wchar_t ch) noexcept -> bool { return has(ch, Class::hex); }

// Frozen 6D-3b UTF-16 classification, expressed as alternating start/end
// boundaries. The scanner still stores the original identifier bytes.
// clang-format off
constexpr auto letter_edges = std::to_array<std::uint16_t>({
    0x00aa, 0x00ab, 0x00b5, 0x00b6, 0x00ba, 0x00bb, 0x00c0, 0x00d7, 0x00d8, 0x00f7, 0x00f8, 0x02b9,
    0x02bb, 0x02c2, 0x02d0, 0x02d2, 0x02e0, 0x02e5, 0x02ee, 0x02ef, 0x0370, 0x0374, 0x0376, 0x0378,
    0x037a, 0x037e, 0x0386, 0x0387, 0x0388, 0x038b, 0x038c, 0x038d, 0x038e, 0x03a2, 0x03a3, 0x03f6,
    0x03f7, 0x0482, 0x048a, 0x0524, 0x0531, 0x0557, 0x0559, 0x055a, 0x0561, 0x0588, 0x05d0, 0x05eb,
    0x05f0, 0x05f3, 0x0621, 0x064b, 0x066e, 0x0670, 0x0671, 0x06d4, 0x06d5, 0x06d6, 0x06e5, 0x06e7,
    0x06ee, 0x06f0, 0x06fa, 0x06fd, 0x06ff, 0x0700, 0x0710, 0x0711, 0x0712, 0x0730, 0x074d, 0x07a6,
    0x07b1, 0x07b2, 0x07ca, 0x07eb, 0x07f4, 0x07f6, 0x07fa, 0x07fb, 0x0904, 0x093a, 0x093d, 0x093e,
    0x0950, 0x0951, 0x0958, 0x0962, 0x0971, 0x0973, 0x097b, 0x0980, 0x0985, 0x098d, 0x098f, 0x0991,
    0x0993, 0x09a9, 0x09aa, 0x09b1, 0x09b2, 0x09b3, 0x09b6, 0x09ba, 0x09bd, 0x09be, 0x09ce, 0x09cf,
    0x09dc, 0x09de, 0x09df, 0x09e2, 0x09f0, 0x09f2, 0x0a05, 0x0a0b, 0x0a0f, 0x0a11, 0x0a13, 0x0a29,
    0x0a2a, 0x0a31, 0x0a32, 0x0a34, 0x0a35, 0x0a37, 0x0a38, 0x0a3a, 0x0a59, 0x0a5d, 0x0a5e, 0x0a5f,
    0x0a72, 0x0a75, 0x0a85, 0x0a8e, 0x0a8f, 0x0a92, 0x0a93, 0x0aa9, 0x0aaa, 0x0ab1, 0x0ab2, 0x0ab4,
    0x0ab5, 0x0aba, 0x0abd, 0x0abe, 0x0ad0, 0x0ad1, 0x0ae0, 0x0ae2, 0x0b05, 0x0b0d, 0x0b0f, 0x0b11,
    0x0b13, 0x0b29, 0x0b2a, 0x0b31, 0x0b32, 0x0b34, 0x0b35, 0x0b3a, 0x0b3d, 0x0b3e, 0x0b5c, 0x0b5e,
    0x0b5f, 0x0b62, 0x0b71, 0x0b72, 0x0b83, 0x0b84, 0x0b85, 0x0b8b, 0x0b8e, 0x0b91, 0x0b92, 0x0b96,
    0x0b99, 0x0b9b, 0x0b9c, 0x0b9d, 0x0b9e, 0x0ba0, 0x0ba3, 0x0ba5, 0x0ba8, 0x0bab, 0x0bae, 0x0bba,
    0x0bd0, 0x0bd1, 0x0c05, 0x0c0d, 0x0c0e, 0x0c11, 0x0c12, 0x0c29, 0x0c2a, 0x0c34, 0x0c35, 0x0c3a,
    0x0c3d, 0x0c3e, 0x0c58, 0x0c5a, 0x0c60, 0x0c62, 0x0c85, 0x0c8d, 0x0c8e, 0x0c91, 0x0c92, 0x0ca9,
    0x0caa, 0x0cb4, 0x0cb5, 0x0cba, 0x0cbd, 0x0cbe, 0x0cde, 0x0cdf, 0x0ce0, 0x0ce2, 0x0d05, 0x0d0d,
    0x0d0e, 0x0d11, 0x0d12, 0x0d29, 0x0d2a, 0x0d3a, 0x0d3d, 0x0d3e, 0x0d60, 0x0d62, 0x0d7a, 0x0d80,
    0x0d85, 0x0d97, 0x0d9a, 0x0db2, 0x0db3, 0x0dbc, 0x0dbd, 0x0dbe, 0x0dc0, 0x0dc7, 0x0e01, 0x0e3b,
    0x0e40, 0x0e4f, 0x0e81, 0x0e83, 0x0e84, 0x0e85, 0x0e87, 0x0e89, 0x0e8a, 0x0e8b, 0x0e8d, 0x0e8e,
    0x0e94, 0x0e98, 0x0e99, 0x0ea0, 0x0ea1, 0x0ea4, 0x0ea5, 0x0ea6, 0x0ea7, 0x0ea8, 0x0eaa, 0x0eac,
    0x0ead, 0x0eb1, 0x0eb2, 0x0eb4, 0x0ebd, 0x0ebe, 0x0ec0, 0x0ec5, 0x0ec6, 0x0ec7, 0x0edc, 0x0ede,
    0x0f00, 0x0f01, 0x0f40, 0x0f48, 0x0f49, 0x0f6d, 0x0f88, 0x0f8c, 0x1000, 0x102b, 0x103f, 0x1040,
    0x1050, 0x1056, 0x105a, 0x105e, 0x1061, 0x1062, 0x1065, 0x1067, 0x106e, 0x1071, 0x1075, 0x1082,
    0x108e, 0x108f, 0x10a0, 0x10c6, 0x10d0, 0x10fb, 0x10fc, 0x10fd, 0x1100, 0x115a, 0x115f, 0x11a3,
    0x11a8, 0x11fa, 0x1200, 0x1249, 0x124a, 0x124e, 0x1250, 0x1257, 0x1258, 0x1259, 0x125a, 0x125e,
    0x1260, 0x1289, 0x128a, 0x128e, 0x1290, 0x12b1, 0x12b2, 0x12b6, 0x12b8, 0x12bf, 0x12c0, 0x12c1,
    0x12c2, 0x12c6, 0x12c8, 0x12d7, 0x12d8, 0x1311, 0x1312, 0x1316, 0x1318, 0x135b, 0x1380, 0x1390,
    0x13a0, 0x13f5, 0x1401, 0x166d, 0x166f, 0x1677, 0x1681, 0x169b, 0x16a0, 0x16eb, 0x16ee, 0x16f1,
    0x1700, 0x170d, 0x170e, 0x1712, 0x1720, 0x1732, 0x1740, 0x1752, 0x1760, 0x176d, 0x176e, 0x1771,
    0x1780, 0x17b4, 0x17d7, 0x17d8, 0x17dc, 0x17dd, 0x1820, 0x1878, 0x1880, 0x18a9, 0x18aa, 0x18ab,
    0x1900, 0x191d, 0x1950, 0x196e, 0x1970, 0x1975, 0x1980, 0x19aa, 0x19c1, 0x19c8, 0x1a00, 0x1a17,
    0x1b05, 0x1b34, 0x1b45, 0x1b4c, 0x1b83, 0x1ba1, 0x1bae, 0x1bb0, 0x1c00, 0x1c24, 0x1c4d, 0x1c50,
    0x1c5a, 0x1c7e, 0x1d00, 0x1dc0, 0x1e00, 0x1f16, 0x1f18, 0x1f1e, 0x1f20, 0x1f46, 0x1f48, 0x1f4e,
    0x1f50, 0x1f58, 0x1f59, 0x1f5a, 0x1f5b, 0x1f5c, 0x1f5d, 0x1f5e, 0x1f5f, 0x1f7e, 0x1f80, 0x1fb5,
    0x1fb6, 0x1fbd, 0x1fbe, 0x1fbf, 0x1fc2, 0x1fc5, 0x1fc6, 0x1fcd, 0x1fd0, 0x1fd4, 0x1fd6, 0x1fdc,
    0x1fe0, 0x1fed, 0x1ff2, 0x1ff5, 0x1ff6, 0x1ffd, 0x2071, 0x2072, 0x207f, 0x2080, 0x2090, 0x2095,
    0x2102, 0x2103, 0x2107, 0x2108, 0x210a, 0x2114, 0x2115, 0x2116, 0x2119, 0x211e, 0x2124, 0x2125,
    0x2126, 0x2127, 0x2128, 0x2129, 0x212a, 0x212e, 0x212f, 0x213a, 0x213c, 0x2140, 0x2145, 0x214a,
    0x214e, 0x214f, 0x2160, 0x2189, 0x2c00, 0x2c2f, 0x2c30, 0x2c5f, 0x2c60, 0x2c70, 0x2c71, 0x2c7e,
    0x2c80, 0x2ce5, 0x2d00, 0x2d26, 0x2d30, 0x2d66, 0x2d6f, 0x2d70, 0x2d80, 0x2d97, 0x2da0, 0x2da7,
    0x2da8, 0x2daf, 0x2db0, 0x2db7, 0x2db8, 0x2dbf, 0x2dc0, 0x2dc7, 0x2dc8, 0x2dcf, 0x2dd0, 0x2dd7,
    0x2dd8, 0x2ddf, 0x3005, 0x3008, 0x3021, 0x302a, 0x3031, 0x3036, 0x3038, 0x303d, 0x3041, 0x3097,
    0x309d, 0x30a0, 0x30a1, 0x30fb, 0x30fc, 0x3100, 0x3105, 0x312e, 0x3131, 0x318f, 0x31a0, 0x31b8,
    0x31f0, 0x3200, 0x3400, 0x4db6, 0x4e00, 0x9fc4, 0xa000, 0xa48d, 0xa500, 0xa60d, 0xa610, 0xa620,
    0xa62a, 0xa62c, 0xa640, 0xa660, 0xa662, 0xa66f, 0xa680, 0xa698, 0xa722, 0xa788, 0xa78b, 0xa78d,
    0xa7fb, 0xa802, 0xa803, 0xa806, 0xa807, 0xa80b, 0xa80c, 0xa823, 0xa840, 0xa874, 0xa882, 0xa8b4,
    0xa90a, 0xa926, 0xa930, 0xa947, 0xaa00, 0xaa29, 0xaa40, 0xaa43, 0xaa44, 0xaa4c, 0xac00, 0xd7a4,
    0xf900, 0xfa2e, 0xfa30, 0xfa6b, 0xfa70, 0xfada, 0xfb00, 0xfb07, 0xfb13, 0xfb18, 0xfb1d, 0xfb1e,
    0xfb1f, 0xfb29, 0xfb2a, 0xfb37, 0xfb38, 0xfb3d, 0xfb3e, 0xfb3f, 0xfb40, 0xfb42, 0xfb43, 0xfb45,
    0xfb46, 0xfbb2, 0xfbd3, 0xfd3e, 0xfd50, 0xfd90, 0xfd92, 0xfdc8, 0xfdf0, 0xfdfc, 0xfe70, 0xfe75,
    0xfe76, 0xfefd, 0xff21, 0xff3b, 0xff41, 0xff5b, 0xff66, 0xffbf, 0xffc2, 0xffc8, 0xffca, 0xffd0,
    0xffd2, 0xffd8, 0xffda, 0xffdd
});
constexpr auto digit_edges = std::to_array<std::uint16_t>({
    0x00b2, 0x00b4, 0x00b9, 0x00ba, 0x0660, 0x066a, 0x06f0, 0x06fa, 0x07c0, 0x07ca, 0x0966, 0x0970,
    0x09e6, 0x09f0, 0x0a66, 0x0a70, 0x0ae6, 0x0af0, 0x0b66, 0x0b70, 0x0be6, 0x0bf0, 0x0c66, 0x0c70,
    0x0ce6, 0x0cf0, 0x0d66, 0x0d70, 0x0e50, 0x0e5a, 0x0ed0, 0x0eda, 0x0f20, 0x0f2a, 0x1040, 0x104a,
    0x1090, 0x109a, 0x17e0, 0x17ea, 0x1810, 0x181a, 0x1946, 0x1950, 0x19d0, 0x19da, 0x1b50, 0x1b5a,
    0x1bb0, 0x1bba, 0x1c40, 0x1c4a, 0x1c50, 0x1c5a, 0xa620, 0xa62a, 0xa8d0, 0xa8da, 0xa900, 0xa90a,
    0xaa50, 0xaa5a, 0xff10, 0xff1a
});
// clang-format on

auto classified(wchar_t ch, std::span<std::uint16_t const> boundaries) -> bool {
  return (std::ranges::upper_bound(boundaries, ch) - boundaries.begin()) % 2 != 0;
}

auto identifier_start(wchar_t ch) -> bool {
  if (ch >= 128) return classified(ch, letter_edges);

  return has(ch, Class::first);
}

auto identifier_part(wchar_t ch) noexcept -> bool {
  return ch < 128 ? has(ch, Class::part) : classified(ch, letter_edges);
}

constexpr auto script_space(wchar_t ch) noexcept -> bool {
  return has(ch, Class::space) || ch == L'\u00a0' || ch == L'\u3000';
}

enum class Gate : std::uint8_t { common, typed, loop, wait, extension };

struct Keyword {
  std::string_view name;
  TokenKind        kind;
  Gate             gate{Gate::common};
};

constexpr auto keywords = std::to_array<Keyword>({
  {"if", tk_if},
  {"in", tk_in},
  {"let", tk_let},
  {"sub", tk_sub},
  {"var", tk_let},
  {"case", tk_case},
  {"else", tk_else},
  {"loop", tk_loop},
  {"real", tk_real_keyword},
  {"task", tk_task},
  {"break", tk_break},
  {"local", tk_local},
  {"times", tk_times},
  {"while", tk_while},
  {"yield", tk_yield},
  {"ascent", tk_ascent},
  {"others", tk_others},
  {"return", tk_return},
  {"descent", tk_descent},
  {"function", tk_function},
  {"alternative", tk_alternative},
  {"int", tk_type, Gate::typed},
  {"float", tk_type, Gate::typed},
  {"bool", tk_type, Gate::typed},
  {"string", tk_type, Gate::typed},
  {"char", tk_type, Gate::typed},
  {"void", tk_type, Gate::typed},
  {"const", tk_const, Gate::typed},
  {"for", tk_for, Gate::loop},
  {"each", tk_each, Gate::loop},
  {"continue", tk_continue, Gate::loop},
  {"async", tk_async, Gate::wait},
  {"wait", tk_wait, Gate::wait},
  {"func", tk_function, Gate::extension},
  {"__funcptr", tk_funcptr, Gate::extension}
});

// Length and first byte bound the candidates. Zero terminates a collision chain.
constexpr auto keyword_index = [] consteval {
  constexpr auto longest = std::string_view{"alternative"}.size();
  struct Index {
    std::array<std::array<std::uint8_t, 128>, longest + 1> heads{};
    std::array<std::uint8_t, keywords.size()>              links{};
  };
  Index index{};
  for (std::size_t i{}; i < keywords.size(); ++i) {
    auto  name     = keywords[i].name;
    auto& head     = index.heads[name.size()][static_cast<unsigned char>(name.front())];
    index.links[i] = head;
    head           = static_cast<std::uint8_t>(i + 1);
  }
  return index;
}();

auto keyword(std::string_view name, SyntaxFeatures const& syntax) noexcept -> TokenKind {
  if (name.empty() || name.size() >= keyword_index.heads.size()) return tk_word;
  auto const first = static_cast<unsigned char>(name.front());
  if (first >= keyword_index.heads.front().size()) return tk_word;
  for (auto i = keyword_index.heads[name.size()][first]; i; i = keyword_index.links[i - 1]) {
    auto const& item = keywords[i - 1];
    if (item.name != name) continue;
    switch (item.gate) {
    case Gate::common   : return item.kind;
    case Gate::typed    : return syntax.typed_declarations ? item.kind : tk_word;
    case Gate::loop     : return syntax.c_for_loop ? item.kind : tk_word;
    case Gate::wait     : return syntax.wait_statement ? item.kind : tk_word;
    case Gate::extension: return syntax.typed_declarations || syntax.zlabel_keywords ? item.kind : tk_word;
    }
  }
  return tk_word;
}
}  // namespace

class Parser;

constexpr auto lead_byte(unsigned char ch) noexcept -> bool {
  return (ch >= 0x81 && ch <= 0x9f) || (ch >= 0xe0 && ch <= 0xfc);
}

class Lexer {
  friend class Parser;

 public:
  TokenKind         next{};
  std::wstring_view error_message;

  [[gnu::cold]] auto fail(std::wstring_view message) -> void {
    if (error_message.empty()) error_message = message;
    next = tk_end;
  }

  std::string          word;
  double               real_value{};
  std::int64_t         integer_value{};
  char32_t             char_value{};
  std::vector<wchar_t> string_value;
  std::string          numeric;
  int                  line;
  // Collect literal line breaks once, in source order, for legacy line offsets.
  std::vector<int>*    literal_newlines{};

  Lexer(char const* source, char const* end, SyntaxFeatures features): line(1), syntax(features), current(source) {
    end_point = end;
    encoding  = false;
    if (
      source != end && end - source >= 2 && source[0] == static_cast<char>(0xff) && source[1] == static_cast<char>(0xfe)
    ) {
      encoding = true;

      current += 2;
    }
  }

  Lexer(Lexer const&)                                = delete;
  auto             operator=(Lexer const&) -> Lexer& = delete;
  char const*      start{};
  bool             sliced{};
  std::string_view spelling{};

  auto position() const noexcept -> char const* { return current; }

  auto wide() const noexcept -> bool { return encoding; }

  simd::tier level{simd::Plan{}.level()};

  auto run(simd::TextRun kind) noexcept -> wchar_t {
    // A complete SSE register is the smallest safe block.
    constexpr std::ptrdiff_t minimum = 16;
    if (end_point - current >= minimum) current += simd::ascii_run(level, kind, {current, end_point}, encoding);
    return current_char();
  }

  auto skip() -> void;
  auto advance() -> void;

  auto number() -> void;

 private:
  SyntaxFeatures syntax;
  bool           encoding;
  char const*    current;
  char const*    end_point;

  inline auto current_char() -> wchar_t;
  inline auto index_from_current_char(int index) -> wchar_t;
  inline auto next_char() -> wchar_t;
};

auto Lexer::current_char() -> wchar_t { return index_from_current_char(0); }

auto Lexer::index_from_current_char(int index) -> wchar_t {
  auto const units = encoding ? 2 : 1;
  if (current == end_point || index >= (end_point - current) / units) return 0;
  if (units == 1) return current[index];
  std::uint16_t result;
  std::ranges::copy(
    std::as_bytes(std::span(current + static_cast<std::ptrdiff_t>(index) * 2, 2)),
    std::as_writable_bytes(std::span(&result, 1)).begin()
  );
  if constexpr (std::endian::native == std::endian::big) result = std::byteswap(result);
  return static_cast<wchar_t>(result);
}

auto Lexer::next_char() -> wchar_t {
  if (current != end_point) current += std::ranges::min(end_point - current, std::ptrdiff_t{encoding ? 2 : 1});
  return current_char();
}

auto Lexer::skip() -> void {
  wchar_t ch1 = current_char();
  wchar_t ch2 = index_from_current_char(1);
  while (script_space(ch1) || ch1 == L'#' || (ch1 == L'/' && (ch2 == L'/' || ch2 == L'*'))) {
    if (ch1 == L'#' || (ch1 == L'/' && (ch2 == L'/' || ch2 == L'*'))) {
      if (ch1 == L'/' && !syntax.slash_comments) return fail(L"Slash comments disabled");
      if (ch1 == L'#' && !syntax.include_directive) {
        int i = 1;
        while (index_from_current_char(i) == L' '
               || index_from_current_char(i) == L'\t'
               || index_from_current_char(i) == L'\u3000')
          ++i;
        constexpr std::wstring_view directive = L"include";
        if (
          std::ranges::all_of(directive, [&](wchar_t c) { return index_from_current_char(i++) == c; })
          && !identifier_part(index_from_current_char(i))
          && !classified(index_from_current_char(i), digit_edges)
        )
          return fail(L"#include disabled");
      }
      if (ch1 == L'#' || ch2 == L'/') {
        next_char();
        do {
          ch1 = run(simd::TextRun::line);
          if (!ch1 || has(ch1, Class::eol)) break;
          next_char();
        } while (true);
      } else {
        next_char();
        ch1 = next_char();
        ch2 = index_from_current_char(1);
        while (ch1 != L'*' || ch2 != L'/') {
          if (ch1 > 0 && ch1 < 128 && ch1 != '*' && ch1 != '\n') {
            ch1 = run(simd::TextRun::block);
            if (ch1 == '*' && index_from_current_char(1) == '/') break;
          }
          if (!ch1) return fail(L"Unterminated comment");
          if (ch1 == L'\n') ++line;
          ch1 = next_char();
          ch2 = index_from_current_char(1);
        }
        next_char();
        ch1 = next_char();
      }
    } else if (ch1 == L'\n') {
      ++line;
      ch1 = next_char();
    } else {
      ch1 = next_char();
      if (ch1 == ' ' || ch1 == '\t') ch1 = run(simd::TextRun::space);
    }
    ch2 = index_from_current_char(1);
  }
}

auto Lexer::number() -> void {
  auto& token = numeric;
  token.clear();
  auto ch   = current_char();
  int  base = 10;
  if (ch == '0' && syntax.hex_bin_oct_literals) {
    auto lead = index_from_current_char(1);
    if (lead == 'x' || lead == 'X') base = 16;
    if (lead == 'o' || lead == 'O') base = 8;
    if (lead == 'b' || lead == 'B') base = 2;
    if (base != 10) {
      next_char();
      ch = next_char();
    }
  }
  auto digits = [&] {
    while (ascii_digit(ch) || ch == '_' || (base == 16 && ascii_hex(ch))) {
      if (ch != '_') token.push_back(static_cast<char>(ch));
      ch = next_char();
    }
  };
  digits();
  bool real = base == 10 && !syntax.integer_decimal_literals;
  if (base == 10 && ch == '.' && index_from_current_char(1) != '.') {
    real   = true;
    token += '.';
    ch     = next_char();
    digits();
  }
  if (base == 10 && (ch == 'e' || ch == 'E')) {
    real   = true;
    token += 'e';
    ch     = next_char();
    if (ch == '-' || ch == '+') {
      token.push_back(static_cast<char>(ch));
      ch = next_char();
    }
    digits();
  }
  bool const force_integer = ch == 'i' || ch == 'I';
  if (force_integer || ch == 'f' || ch == 'F') {
    real = !force_integer;
    ch   = next_char();
  }
  if (token.empty() || identifier_part(ch)) return fail(L"Invalid number literal");
  auto const end = token.data() + token.size();
  if (base != 10) {
    std::uint64_t value{};
    auto const    parsed = std::from_chars(token.data(), end, value, base);
    if (parsed.ec != std::errc{} || parsed.ptr != end) return fail(L"Invalid integer literal");
    integer_value = std::bit_cast<std::int64_t>(value);
    real_value    = static_cast<double>(value);
  } else if (real) {
    auto const parsed = std::from_chars(token.data(), end, real_value);
    if (parsed.ec != std::errc{} || parsed.ptr != end) return fail(L"Invalid floating point literal");
  } else {
    // An explicit i uses only the leading decimal digits, including before an exponent.
    auto const last   = force_integer ? token.data() + std::ranges::min(token.size(), token.find_first_of(".e")) : end;
    integer_value     = 0;
    auto const parsed = std::from_chars(token.data(), last, integer_value);
    if (parsed.ec == std::errc::result_out_of_range) integer_value = std::numeric_limits<std::int64_t>::max();
    else if (parsed.ptr != last || (parsed.ec != std::errc{} && !force_integer))
      return fail(L"Invalid integer literal");
  }
  next = real ? tk_real : tk_integer;
}

auto Lexer::advance() -> void {
  skip();
  start    = current;
  spelling = {};
  sliced   = false;
  if (!error_message.empty()) return;

  wchar_t ch = current_char();
  if (ch == L'\0' || current >= end_point) {
    next = tk_end;
    return;
  }

  if (syntax.typed_declarations && (ascii_digit(ch) || (ch == '.' && ascii_digit(index_from_current_char(1)))))
    return number();
  auto take = [&](wchar_t c) {
    if (current_char() != c) return false;
    next_char();
    return true;
  };
  if (syntax.ternary_op && (ch == '?' || ch == ':')) {
    next = ch == '?' ? tk_query : tk_colon;
    next_char();
    return;
  }
  if (syntax.typed_declarations && ch == '~') {
    next_char();
    if (take('/')) next = take('=') ? tk_quotient_assign : tk_quotient;
    else next = take('=') ? tk_concat_assign : tk_tilde;
    return;
  }
  if (syntax.bitwise_ops) {
    if ((ch == '<' || ch == '>' || ch == '^') && index_from_current_char(1) == ch) {
      next_char();
      next_char();
      if (ch == '^') next = tk_xor;
      else if (ch == '<') next = take('=') ? tk_left_assign : tk_left;
      else next = take('=') ? tk_right_assign : tk_right;
      return;
    }
    if ((ch == '&' || ch == '|') && index_from_current_char(1) == '=') {
      next_char();
      next_char();
      next = ch == '&' ? tk_and_assign : tk_or_assign;
      return;
    }
  }
  switch (ch) {
  case L'[':
    next = tk_open_bra;
    next_char();
    break;
  case L']':
    next = tk_close_bra;
    next_char();
    break;
  case L'(':
    next = tk_open_par;
    ch   = next_char();
    if (ch == L'|') {
      next = tk_open_abs;
      next_char();
    }
    break;
  case L')':
    next = tk_close_par;
    next_char();
    break;
  case L'{':
    next = tk_open_cur;
    next_char();
    break;
  case L'}':
    next = tk_close_cur;
    next_char();
    break;
  case L'@':
    next = tk_at;
    next_char();
    break;
  case L',':
    next = tk_comma;
    next_char();
    break;
  case L';':
    next = tk_semicolon;
    next_char();
    break;
  case L'~':
    next = tk_tilde;
    next_char();
    break;
  case L'*':
    next = tk_asterisk;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_multiply_assign;
      next_char();
    }
    break;
  case L'/':
    next = tk_slash;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_divide_assign;
      next_char();
    }
    break;
  case L'%':
    next = tk_percent;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_remainder_assign;
      next_char();
    }
    break;
  case L'^':
    next = tk_caret;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_power_assign;
      next_char();
    }
    break;
  case L'=':
    next = tk_assign;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_e;
      next_char();
    }
    break;
  case L'>':
    next = tk_g;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_ge;
      next_char();
    }
    break;
  case L'<':
    next = tk_l;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_le;
      next_char();
    }
    break;
  case L'!':
    next = tk_exclamation;
    ch   = next_char();
    if (ch == L'=') {
      next = tk_ne;
      next_char();
    }
    break;
  case L'+':
    next = tk_plus;
    ch   = next_char();
    if (ch == L'+') {
      next = tk_inc;
      next_char();
    } else if (ch == L'=') {
      next = tk_add_assign;
      next_char();
    }
    break;
  case L'-':
    next = tk_minus;
    ch   = next_char();
    if (ch == L'-') {
      next = tk_dec;
      next_char();
    } else if (ch == L'=') {
      next = tk_subtract_assign;
      next_char();
    }
    break;
  case L'&':
    next = tk_ampersand;
    ch   = next_char();
    if (ch == L'&') {
      next = tk_and_then;
      next_char();
    }
    break;
  case L'|':
    next = tk_vertical;
    ch   = next_char();
    if (ch == L'|') {
      next = tk_or_else;
      next_char();
    } else if (ch == L')') {
      next = tk_close_abs;
      next_char();
    }
    break;
  case L'.':
    ch = next_char();
    if (ch == L'.') {
      next = tk_range;
      next_char();
      if (syntax.typed_declarations && take('.')) next = tk_variadic;
    } else {
      constexpr std::wstring_view diagnostic{L"It's script does not allow to alone period\r\n"
                                             L"(単独のピリオドはこのスクリプトでは使いません)"};
      return fail(diagnostic);
    }
    break;

  case L'\'':
  case L'\"': {
    auto const newline = [&] {
      ++line;
      if (literal_newlines && next == tk_string) literal_newlines->push_back(line);
    };
    int const  start_line   = line;
    auto const fail_literal = [&](std::wstring_view message) {
      line = start_line;
      fail(message);
    };
    wchar_t q   = current_char();
    next        = (q == L'\"') ? tk_string : tk_char;
    ch          = next_char();
    wchar_t pre = next;
    // Plain ASCII strings keep the source slice. Complex literals use the dialect decoder.
    if (next == tk_string) {
      auto const* begin = current;
      ch                = run(simd::TextRun::quoted);
      while (ch > 0 && (encoding || ch < 128) && ch != q && ch != '\\' && ch != '\n') ch = next_char();
      if (ch == q) {
        sliced = true;
        next_char();
        return;
      }
      current = begin;
      ch      = current_char();
    }
    if (syntax.typed_declarations) {
      string_value.clear();
      while (ch != q) {
        if (!ch) return fail_literal(L"Unterminated string literal");
        if (ch == L'\n') newline();
        if (ch == L'\\') {
          ch = next_char();
          if (ch == L'\n') newline();
          switch (ch) {
          case 0   : return fail_literal(L"Unterminated string literal");
          case L'f': ch = L'\f'; break;
          case L'n': ch = L'\n'; break;
          case L'r': ch = L'\r'; break;
          case L't': ch = L'\t'; break;
          case L'v': ch = L'\v'; break;
          case L'0': ch = L'\0'; break;
          case L'x':
            if (ascii_hex(index_from_current_char(1))) {
              unsigned value{};
              while (ascii_hex(index_from_current_char(1))) {
                auto const c = next_char();
                auto const digit =
                  ascii_digit(c) ? static_cast<unsigned>(c) - '0' : (static_cast<unsigned>(c) | 32u) - 'a' + 10u;
                value = (value << 4u) | digit;
              }
              ch = static_cast<wchar_t>(value);
            }
            break;
          default: break;
          }
        } else if (!encoding && ch > 127) {
          auto const* begin = current;
          if (lead_byte(static_cast<unsigned char>(*current)) && !next_char())
            return fail_literal(L"Unterminated string literal");
          ch = next_char();
          string_value.append_range(text::from_codepage({begin, current}, 932));
          continue;
        }
        string_value.push_back(ch);
        ch = next_char();
      }
      next_char();
    } else if (encoding) {
      auto& s = string_value;
      s.clear();
      while (true) {
        if (!ch) return fail_literal(L"Unterminated string literal");
        if (ch == L'\n') newline();
        if (ch == q && pre != L'\\') break;

        if (ch == L'\\') {
          if (pre == L'\\') s.push_back(ch);
        } else {
          s.push_back(ch);
        }

        pre = ch;
        ch  = next_char();
      }
      next_char();
    } else {
      std::string s;
      while (true) {
        if (!ch) return fail_literal(L"Unterminated string literal");
        if (ch == L'\n') newline();
        if (ch == q && pre != L'\\') break;

        if (ch == L'\\') {
          if (pre == L'\\') s += *current;
        } else {
          s += *current;
        }

        pre = ch;

        if (lead_byte(static_cast<unsigned char>(*current))) {
          ch = next_char();
          if (!ch) return fail_literal(L"Unterminated string literal");
          s += *current;
        }
        ch = next_char();
      }
      next_char();
      string_value.clear();
      string_value.append_range(to_wide(s));
    }

    if (q == L'\'') {
      std::wstring_view rest{string_value.data(), string_value.size()};
      char_value = engine::text::take_point(rest);
      if (!rest.empty() || !engine::text::scalar(char_value)) return fail_literal(L"文字型の値の長さは1だけです");
    }
  } break;
  case L'\\': {
    ch        = next_char();
    next      = tk_char;
    wchar_t c = ch;
    ch        = next_char();
    switch (c) {
    case L'0': char_value = L'\0'; break;
    case L'n': char_value = L'\n'; break;
    case L'r': char_value = L'\r'; break;
    case L't': char_value = L'\t'; break;
    case L'x':
      char_value = 0;
      while (ascii_hex(ch)) {
        // The original condition includes the accumulator, not the selected digit.
        char_value = (char_value * 16 + (ch >= L'a')) != 0 ? static_cast<char32_t>(ch - L'a' + 10)
                   : (ch >= L'A')                          ? static_cast<char32_t>(ch - L'A' + 10)
                                                           : static_cast<char32_t>(ch - L'0');
        ch         = next_char();
      }
      break;
    default: {
      constexpr std::wstring_view diagnostic{L"There is a strange character.\r\n"
                                             L"特殊文字が変です(「\"...\"」を忘れていませんか)"};
      return fail(diagnostic);
    }
    }
  } break;
  default:
    if (ch >= L'0' && ch <= L'9') {
      next       = tk_real;
      real_value = 0.0;
      do {
        real_value = real_value * 10. + (ch - L'0');
        ch         = next_char();
      } while (ch >= L'0' && ch <= L'9');

      wchar_t ch2 = index_from_current_char(1);
      if (ch == L'.' && ascii_digit(ch2)) {
        ch       = next_char();
        double d = 1;
        while (ch >= L'0' && ch <= L'9') {
          d          = d / 10;
          real_value = real_value + d * (ch - L'0');
          ch         = next_char();
        }
      }
    } else if (identifier_start(ch)) {
      auto const* begin = current;
      bool        plain = true;
      do {
        plain &= ch < 128;
        ch     = next_char();
        if (ch < 128 && has(ch, Class::part)) ch = run(simd::TextRun::identifier);
      } while (identifier_part(ch));
      auto const size = static_cast<std::size_t>(current - begin);
      if (!encoding) spelling = {begin, size};
      else {
        if (!plain && syntax.typed_declarations) {
          auto utf8 = text::to_utf8(text::read_utf16(std::as_bytes(std::span{begin, size})));
          if (!utf8) return fail(L"Invalid identifier");
          word = std::move(*utf8);
        } else {
          // Classic scripts intentionally truncate each UTF-16 unit.
          word.resize(size / sizeof(char16_t));
          for (std::size_t i{}; i < word.size(); ++i) word[i] = begin[i * sizeof(char16_t)];
        }
        spelling = word;
      }
      next = keyword(spelling, syntax);
    } else {
      next = tk_invalid;
    }
  }
}

struct SymbolId {
  std::uint32_t value{};
  auto          operator==(SymbolId const&) const noexcept -> bool = default;
};

// IDs survive both index growth and relocation of the backing byte buffer.
class StringInterner {
  struct Entry {
    std::uint32_t offset, length;
    std::size_t   hash;
    bool          borrowed;
  };

  StringInterner const* base_{};
  std::uint32_t         count_{};
  std::string_view      source_;
  std::vector<char>     bytes_;
  std::vector<Entry>    entries_;
  std::vector<SymbolId> slots_;

  auto locate(std::string_view name, std::size_t hash) const noexcept -> std::size_t {
    auto const mask  = slots_.size() - 1;
    auto       index = hash & mask;
    while (auto id = slots_[index].value) {
      if (entries_[id - 1 - count_].hash == hash && view({id}) == name) break;
      index = (index + 1) & mask;
    }
    return index;
  }

  auto grow() -> void {
    // Two cache lines of 32-bit indices initially, then maintain <= 1/2 occupancy.
    constexpr std::size_t initial = 32;
    slots_.assign(slots_.empty() ? initial : slots_.size() * 2, {});
    for (std::uint32_t i{}; i < entries_.size(); ++i) {
      auto const id                              = SymbolId{count_ + i + 1};
      slots_[locate(view(id), entries_[i].hash)] = id;
    }
  }

 public:
  explicit StringInterner(std::string_view source = {}, StringInterner const* base = nullptr):
    base_{base}, count_{base ? static_cast<std::uint32_t>(base->entries_.size()) : 0}, source_{source} {}

  [[nodiscard]] auto find(std::string_view name, std::size_t hash) const noexcept -> SymbolId {
    return slots_.empty() ? SymbolId{} : slots_[locate(name, hash)];
  }

  [[nodiscard]] auto find(std::string_view name) const noexcept -> SymbolId {
    return find(name, std::hash<std::string_view>{}(name));
  }

  [[nodiscard]] auto view(SymbolId id) const noexcept -> std::string_view {
    if (!id.value) return {};
    if (id.value <= count_) return base_->view(id);
    auto const& entry = entries_[id.value - count_ - 1];
    return {(entry.borrowed ? source_.data() : bytes_.data()) + entry.offset, entry.length};
  }

  [[nodiscard]] auto intern(std::string_view name, bool borrowed = false) -> SymbolId {
    auto const hash = std::hash<std::string_view>{}(name);

    if (base_) {
      auto const id = base_->find(name, hash);
      if (id.value) return id;
    }
    if (entries_.size() * 2 >= slots_.size()) grow();
    auto& slot = slots_[locate(name, hash)];
    if (slot.value) return slot;
    auto const offset = borrowed ? static_cast<std::size_t>(name.data() - source_.data()) : bytes_.size();
    if (!borrowed) bytes_.append_range(name);
    entries_.push_back({static_cast<std::uint32_t>(offset), static_cast<std::uint32_t>(name.size()), hash, borrowed});
    slot.value = count_ + static_cast<std::uint32_t>(entries_.size());
    return slot;
  }
};

// Fixed operator spellings are resolved exactly once per native registry.
// Keep both typed and ordinary candidates for custom syntax profiles.
constexpr auto operation_names = std::to_array<std::string_view>(
  {"",
   "length",
   "append",
   "absolute",
   "slice",
   "index_",
   "power",
   "invert",
   "negative",
   "not",
   "xor",
   "or",
   "and",
   "compare",
   "left",
   "right",
   "concatenate",
   "add",
   "subtract",
   "multiply",
   "divide",
   "quotient",
   "remainder",
   "as_bool",
   "as_int",
   "as_char",
   "as_float",
   "as_string",
   "as_void",
   "$array_as_bool",
   "$array_as_int",
   "$array_as_char",
   "$array_as_float",
   "$array_as_string",
   "replace",
   "$unique",
   "successor",
   "predecessor"}
);

struct Operation {
  std::uint8_t index{};
  constexpr Operation() = default;

  consteval explicit Operation(std::string_view name) {
    auto it = std::ranges::find(operation_names, name);
    if (it == operation_names.end()) std::unreachable();
    index = static_cast<std::uint8_t>(it - operation_names.begin());
  }

  constexpr explicit operator bool() const noexcept { return index != 0; }

  auto operator==(Operation const&) const noexcept -> bool = default;
};

// Immutable by construction after publication. Only spellings and their
// order matter here. Arity, effects and callbacks always come from this VM.
struct NativeIndex {
  StringInterner             names;
  std::vector<std::uint32_t> last{0}, previous{0};
  std::vector<SymbolId>      external;

  DialectMask dialect{};

  struct Candidates {
    SymbolId plain, typed;
  };

  std::array<Candidates, operation_names.size()> operations{};

  NativeIndex(DialectMask mask, std::span<NativeFunction const> functions): dialect{mask} {
    auto add = [&](NativeFunction const& fn) {
      auto const id = names.intern(fn.name);
      if (last.size() <= id.value) last.push_back(0);
      auto const index = static_cast<std::uint32_t>(previous.size());
      previous.push_back(std::exchange(last[id.value], index));
      return id;
    };
    for (auto const& fn: builtins()) add(fn);
    if (matches(mask, Dialect::ph3sx))
      for (auto const& fn: typed_builtins()) add(fn);
    if (matches(mask, Dialect::zlabel))
      for (auto const& fn: zlabel_builtins()) add(fn);
    external.reserve(functions.size());

    for (auto const& fn: functions) external.push_back(add(fn));
    for (std::size_t i = 1; i < operations.size(); ++i) {
      auto const name  = operation_names[i];
      auto const plain = names.find(name);
      auto const typed = names.find(std::string{"$"}.append(name));
      operations[i]    = {plain, typed.value ? typed : plain};
    }
  }

  [[nodiscard]] auto accepts(DialectMask mask, std::span<NativeFunction const> functions) const noexcept -> bool {
    if (mask != dialect || functions.size() != external.size()) return false;
    for (std::size_t i{}; i < functions.size(); ++i)
      if (names.view(external[i]) != functions[i].name) return false;
    return true;
  }
};

struct Token {
  TokenKind     kind;
  bool          slice{}, identifier{};
  int           line;
  std::uint32_t offset, payload{};
};

static_assert(sizeof(Token) == 16);

struct TokenStorage {
  std::vector<Token>         tokens;
  std::vector<std::uint64_t> numbers;

  struct Text {
    std::uint32_t start, length;
  };

  std::vector<Text>    strings;
  std::vector<wchar_t> decoded;

  std::vector<std::uint32_t> openings;
  std::vector<wchar_t>       literal;

  auto clear() noexcept -> void {
    tokens.clear();
    numbers.clear();
    strings.clear();
    decoded.clear();
    openings.clear();
    literal.clear();
  }

  [[nodiscard]] auto retained_size() const noexcept -> std::size_t {
    return tokens.capacity() * sizeof(Token)
         + numbers.capacity() * sizeof(std::uint64_t)
         + strings.capacity() * sizeof(Text)
         + openings.capacity() * sizeof(std::uint32_t)
         + (decoded.capacity() + literal.capacity()) * sizeof(wchar_t);
  }
};

struct ParserPool::State {
  TokenStorage idle;

  std::deque<NativeIndex> registries;
};

auto ParserPool::Delete::operator()(State* storage) const noexcept -> void { delete storage; }

struct NativeLease {
  std::unique_ptr<NativeIndex> owned;
  ParserPool*                  owner{};
  TokenStorage                 scratch;
  NativeIndex const*           index{};

  NativeLease(ParserPool* pool, DialectMask mask, std::span<NativeFunction const> functions, bool cached) {
    if (cached) return;
    if (functions.empty()) {
      // Woo and classic ph3 have the same operator layer, as do both sx versions.
      if (matches(mask, Dialect::zlabel) && matches(mask, Dialect::ph3sx)) {
        static NativeIndex const extended{Dialect::ph3sx | Dialect::zlabel, {}};
        index = &extended;
      } else if (matches(mask, Dialect::ph3sx)) {
        static NativeIndex const typed{std::to_underlying(Dialect::ph3sx), {}};
        index = &typed;
      } else if (!matches(mask, Dialect::zlabel)) {
        static NativeIndex const classic{0, {}};
        index = &classic;
      }
      if (index) return;
    }
    if (pool) {
      std::scoped_lock lock{pool->gate};
      if (!pool->state) pool->state.reset(new ParserPool::State{});

      owner        = pool;
      scratch      = std::move(pool->state->idle);
      auto& tables = pool->state->registries;
      for (auto const& table: tables)
        if (table.accepts(mask, functions)) {
          index = &table;
          return;
        }
      // Bounded per installation. Six script roles across five engine profiles.
      constexpr auto capacity = 6u * 5u;
      if (tables.size() < capacity) {
        index = &tables.emplace_back(mask, functions);
        return;
      }
    }
    owned = std::make_unique<NativeIndex>(mask, functions);
    index = owned.get();
  }
};

struct TokenStream: TokenStorage {
  ParserPool*                    owner{};
  std::string_view               source;
  SyntaxFeatures                 syntax;
  NativeIndex const*             native;
  StringInterner                 names;
  std::wstring_view              failure;
  std::vector<std::wstring_view> deferred;
  bool                           wide{};

  TokenStream(
    std::span<char const> data,
    SyntaxFeatures        features,
    NativeLease&          lease,
    std::vector<int>*     newlines = nullptr,
    bool                  cached   = false
  ):
    TokenStorage{std::move(lease.scratch)},
    owner{lease.owner},
    source{data.data(), data.size()},
    syntax{features},
    native{lease.index},
    names{source, native ? &native->names : nullptr} {
    if (cached) return;
    if (!std::in_range<std::uint32_t>(source.size())) {
      failure = L"Script too large";
      tokens.push_back({.kind = tk_end, .line = 1, .offset = 0});
      return;
    }
    Lexer lexer{data.data(), data.data() + data.size(), features};
    lexer.literal_newlines                = newlines;
    wide                                  = lexer.wide();
    // Initial estimate: three source units per token, including whitespace.
    constexpr std::size_t units_per_token = 3;
    tokens.reserve(1 + source.size() / (units_per_token * (wide ? 2u : 1u)));
    for (;;) {
      lexer.advance();
      auto const index = static_cast<std::uint32_t>(tokens.size());
      auto&      token = tokens.emplace_back(
        Token{
          .kind       = lexer.next,
          .slice      = lexer.sliced,
          .identifier = !lexer.spelling.empty(),
          .line       = lexer.line,
          .offset     = static_cast<std::uint32_t>(lexer.start - source.data())
        }
      );
      if (!lexer.spelling.empty()) token.payload = names.intern(lexer.spelling, !wide).value;
      switch (token.kind) {
      case tk_end    :
      case tk_invalid: {
        // The classic wide lookahead only interprets delimiters, comments,
        // literals and the first token after a newline inside nested blocks.
        // Keep other lexical faults on their token until its scope is read.
        if (
          wide
          && !openings.empty()
          && lexer.position() > lexer.start
          && lexer.line == tokens[index - 1].line
          && !lexer.error_message.empty()
        ) {
          auto const leading = static_cast<unsigned char>(*lexer.start);
          if (lexer.start[1] == 0 && (leading == '.' || ascii_digit(leading))) {
            deferred.push_back(std::exchange(lexer.error_message, {}));
            token.kind    = tk_invalid;
            token.payload = static_cast<std::uint32_t>(deferred.size());
            continue;
          }
        }
        failure = lexer.error_message;
        break;
      }
      case tk_open_cur: openings.push_back(index); break;
      case tk_close_cur:
        if (!openings.empty()) {
          tokens[openings.back()].payload = index;
          openings.pop_back();
        }
        break;
      case tk_real:
      case tk_integer:
        token.payload = static_cast<std::uint32_t>(numbers.size());
        numbers.push_back(
          token.kind == tk_real ? std::bit_cast<std::uint64_t>(lexer.real_value)
                                : std::bit_cast<std::uint64_t>(lexer.integer_value)
        );
        break;
      case tk_char: token.payload = lexer.char_value; break;
      case tk_string:
        if (token.slice) {
          auto const unit = wide ? 2u : 1u;
          token.offset   += unit;
          token.payload   = static_cast<std::uint32_t>(lexer.position() - source.data()) - unit - token.offset;
        } else {
          token.payload = static_cast<std::uint32_t>(strings.size());
          strings.push_back(
            {static_cast<std::uint32_t>(decoded.size()), static_cast<std::uint32_t>(lexer.string_value.size())}
          );
          decoded.append_range(lexer.string_value);
        }
        break;
      default: break;
      }
      if (token.kind == tk_end || token.kind == tk_invalid) break;
    }
    for (auto index: openings) tokens[index].payload = static_cast<std::uint32_t>(tokens.size() - 1);
    if (syntax.typed_declarations) {
      // In sx, real is contextual even before multiple empty array suffixes.
      for (std::size_t i{}; i + 1 < tokens.size(); ++i) {
        if (tokens[i].kind != tk_real_keyword) continue;
        auto j = i + 1;
        while (j + 1 < tokens.size() && tokens[j].kind == tk_open_bra && tokens[j + 1].kind == tk_close_bra) j += 2;
        if (!tokens[j].identifier) tokens[i].kind = tk_word;
      }
    }
  }

  ~TokenStream() {
    // Retain one slab per installation, at most 256 Ki token records
    // (including sidecars in the same four MiB budget).
    constexpr auto budget = 256uz * 1024 * sizeof(Token);
    if (!owner || retained_size() > budget) return;
    clear();
    std::scoped_lock lock{owner->gate};
    if (tokens.capacity() > owner->state->idle.tokens.capacity())
      owner->state->idle = std::move(static_cast<TokenStorage&>(*this));
  }

  TokenStream(TokenStream const&)                    = delete;
  auto operator=(TokenStream const&) -> TokenStream& = delete;

  auto append(Token const& token, std::vector<wchar_t>& output) const -> void {
    if (!token.slice) {
      auto const [offset, size] = strings[token.payload];
      output.append_range(std::span{decoded}.subspan(offset, size));
      return;
    }
    auto const bytes  = source.substr(token.offset, token.payload);
    auto const stride = wide ? 2u : 1u;

    if (wide) {
      auto const old = output.size();
      output.resize(old + bytes.size() / stride);
      if constexpr (sizeof(wchar_t) == 2 && std::endian::native == std::endian::little) {
        std::ranges::copy(
          std::as_bytes(std::span{bytes}), std::as_writable_bytes(std::span{output}.subspan(old)).begin()
        );
      } else {
        for (std::size_t i{}; i < bytes.size(); i += stride) {
          auto const lo            = static_cast<unsigned char>(bytes[i]);
          auto const hi            = static_cast<unsigned char>(bytes[i + 1]);
          output[old + i / stride] = static_cast<wchar_t>(lo | (static_cast<unsigned>(hi) << 8u));
        }
      }
    } else output.append_range(bytes);
  }
};

struct TokenCursor {
  TokenStream&           stream;
  std::span<Token const> tokens{stream.tokens};
  SyntaxFeatures         syntax{stream.syntax};
  std::uint32_t          index{};
  TokenKind              next{};
  int                    line{1};
  SymbolId               word{};
  std::wstring_view      error_message{};

  [[nodiscard]] auto current() const noexcept -> Token const& { return tokens[index - 1]; }

  auto advance() noexcept -> void {
    if (index == tokens.size()) return;
    auto const& token = tokens[index++];
    next              = token.kind;
    line              = token.line;
    if (next == tk_invalid && token.payload) {
      error_message = stream.deferred[token.payload - 1];
      next          = tk_end;
    } else if (next == tk_end || next == tk_invalid) error_message = stream.failure;
    if (token.identifier) word = {token.payload};
  }

  auto skip_block() noexcept -> void {
    index = current().payload;
    advance();
    if (next == tk_close_cur) advance();
  }
};

class Parser {
 public:
  struct Declaration {
    Operation cast{};
    unsigned  rank{};
    bool      fixed{};
  };

  struct Symbol {
    int                    level;
    CompiledScript::Block* sub;
    int                    variable;
    Declaration            declaration{};
  };

  struct Scope {
    struct Slot {
      SymbolId name{};
      Symbol   second{};
    };

    struct Insert {
      Slot* entry;
      bool  second;
    };

    CompiledScript::BlockKind kind;
    int                       slots{};
    std::vector<Slot>         table;
    std::size_t               count{};

    explicit Scope(CompiledScript::BlockKind type): kind{type} {}

    [[nodiscard]] auto locate(SymbolId name) noexcept -> Slot* {
      auto const mask = table.size() - 1;
      auto       i    = name.value & mask;
      while (table[i].name.value && table[i].name != name) i = (i + 1) & mask;
      return &table[i];
    }

    [[nodiscard]] auto find(SymbolId name) noexcept -> Symbol* {
      if (!name.value || !count) return nullptr;
      auto* slot = locate(name);
      return slot->name.value ? &slot->second : nullptr;
    }

    [[nodiscard]] auto contains(SymbolId name) noexcept -> bool { return find(name) != nullptr; }

    auto try_emplace(SymbolId name, Symbol value) -> Insert {
      if (count * 2 >= table.size()) {
        // Start with space for result and a parameter, growing at half occupancy.
        constexpr auto initial  = 4u;
        auto           previous = std::move(table);
        table.resize(previous.empty() ? initial : previous.size() * 2);
        for (auto& entry: previous)
          if (entry.name.value) *locate(entry.name) = std::move(entry);
      }
      auto* slot = locate(name);
      if (slot->name.value) return {slot, false};
      *slot = {name, std::move(value)};
      ++count;
      return {slot, true};
    }

    auto operator[](SymbolId name) -> Symbol& { return try_emplace(name, {}).entry->second; }
  };

  std::vector<std::vector<Scope::Slot>> recycled;

  auto enter(CompiledScript::BlockKind kind) -> void {
    auto& scope = frame.emplace_back(kind);
    if (!recycled.empty()) {
      scope.table = std::move(recycled.back());
      recycled.pop_back();
      for (auto& slot: scope.table) slot.name = {};
    }
  }

  auto leave() -> void {
    if (!frame.back().table.empty()) recycled.push_back(std::move(frame.back().table));
    frame.pop_back();
  }

  std::vector<Symbol> natives;

  [[nodiscard]] auto native(SymbolId id) noexcept -> Symbol* {
    auto const& entries = lex->stream.native->last;
    if (id.value >= entries.size() || !id.value) return nullptr;
    return &natives[entries[id.value] - 1];
  }

  std::vector<Scope> frame;
  TokenCursor*       lex;
  SourceAudit*       audit{};

  auto spelling(SymbolId id) const noexcept -> std::string_view { return lex->stream.names.view(id); }

  auto diagnostic_name(SymbolId id) const -> std::wstring { return text::from_codepage(spelling(id), 932); }

  auto intern(std::string_view name) -> SymbolId { return lex->stream.names.intern(name); }

  CompiledScript* engine;
  SymbolId const  result_key{intern(engine->dialect_.semantics.typed_int64 ? "\x01" : "result")};
  bool            error;

  int error_line{};

  struct Nesting {
    unsigned& level;

    explicit Nesting(unsigned& value) noexcept: level{value} { ++level; }

    ~Nesting() { --level; }

    Nesting(Nesting const&)                    = delete;
    auto operator=(Nesting const&) -> Nesting& = delete;
  };

  static constexpr unsigned nesting_limit{256};
  unsigned                  parse_depth{};

  [[gnu::cold]] auto fail(std::wstring_view message, int line) -> void {
    if (error) return;
    error               = true;
    error_line          = line;
    auto* error_message = audit ? &audit->error : &engine->error_message_;
    error_message->assign(message);

    // Keep the first diagnostic. Synchronize without emitting instructions
    // from a partially compiled statement into the rejected program.
    while (lex->next != tk_end && lex->next != tk_invalid && lex->next != tk_semicolon && lex->next != tk_close_cur)
      lex->advance();
    lex->next = tk_end;
  }

  auto advance() -> bool {
    lex->advance();
    return !failed(*lex);
  }

  auto failed(TokenCursor const& cursor) -> bool {
    if (!cursor.error_message.empty() || (audit && cursor.next == tk_invalid)) {
      if (audit) audit->lexical = true;
      fail(cursor.error_message.empty() ? L"Invalid token" : cursor.error_message, cursor.line);
    }
    return error;
  }

  std::map<std::string, CompiledScript::Block*, std::less<>> events;

  Parser(
    CompiledScript*       e,
    TokenCursor*          s,
    int                   funcc,
    NativeFunction const* funcv,
    bool                  cached,
    SourceAudit*          report = nullptr
  );

  ~Parser() = default;

  static auto audit_unit(std::span<char const> source, DialectProfile profile) -> SourceAudit {
    TypeRegistry   types;
    CompiledScript unit;
    unit.type_manager = &types;
    unit.dialect_     = profile;
    unit.main_block   = unit.new_block(0, CompiledScript::bk_normal);
    NativeLease base{nullptr, profile.enabled, {}, false};
    TokenStream stream{source, profile.syntax, base};
    TokenCursor scan{stream};
    SourceAudit report;
    Parser      parser(&unit, &scan, 0, nullptr, false, &report);

    report.line = parser.error_line;
    return report;
  }

  std::deque<Symbol> references;
  auto               reference(bool statement) -> Symbol*;
  auto               parse_parentheses(CompiledScript::Block* block) -> void;
  auto               parse_clause(CompiledScript::Block* block) -> void;
  auto               parse_prefix(CompiledScript::Block* block) -> void;
  auto               parse_suffix(CompiledScript::Block* block) -> void;

  auto parse_binary(CompiledScript::Block* block, unsigned minimum = 1) -> void;
  auto parse_expression(CompiledScript::Block* block) -> void;
  auto parse_arguments(CompiledScript::Block* block) -> int;
  auto parse_statements(CompiledScript::Block* block, bool single = false) -> void;
  auto parse_each(CompiledScript::Block* parent) -> void;
  auto parse_for(CompiledScript::Block* block) -> void;
  auto parse_declaration(CompiledScript::Block* block) -> void;
  auto parse_assignment(CompiledScript::Block* block, Symbol const& target) -> void;
  auto convert(CompiledScript::Block* block, Declaration const& type) -> void;
  auto declaration(TokenCursor& scan) -> Declaration;

  struct Signature {
    Declaration              result;
    SymbolId                 name;
    std::vector<SymbolId>    args;
    std::vector<Declaration> types;
  };

  auto signature(TokenCursor& scan) -> Signature;

  static auto declares(TokenKind t) -> bool {
    return t == tk_const || t == tk_type || t == tk_let || t == tk_real_keyword;
  }

  std::unordered_map<CompiledScript::Block*, std::vector<Declaration>> parameters;
  std::unordered_map<CompiledScript::Block*, Declaration>              returns;
  std::unordered_map<std::uint32_t, CompiledScript::Block*>            routines;
  auto parse_inline_block(CompiledScript::Block* block, CompiledScript::BlockKind kind) -> void;
  auto parse_block(CompiledScript::Block* block, std::vector<SymbolId> const* args, bool adding_result) -> void;

 private:
  auto register_function(NativeFunction const& func, bool external, bool cached) -> void;
  auto search(SymbolId name) -> Symbol*;
  std::unordered_map<CompiledScript::Block*, CompiledScript::Block*> overloads;
  auto resolve(CompiledScript::Block* target, int arguments) const -> CompiledScript::Block*;
  auto search_result() -> Symbol*;
  auto scan_current_scope(int level, std::vector<SymbolId> const* args, bool adding_result) -> void;
  auto write_operation(CompiledScript::Block* block, Operation op, int clauses) -> void;

  using Code = CompiledScript::Code;
};

Parser::Parser(
  CompiledScript*       e,
  TokenCursor*          s,
  int                   funcc,
  NativeFunction const* funcv,
  bool                  cached,
  SourceAudit*          report
):
  lex(s), audit(report), engine(e), error(false) {
  if (!cached) natives.reserve(lex->stream.native->previous.size() - 1);

  for (auto const& op: builtins()) register_function(op, false, cached);
  if (matches(e->dialect_.enabled, Dialect::ph3sx))
    for (auto const& op: typed_builtins()) register_function(op, false, cached);
  if (matches(e->dialect_.enabled, Dialect::zlabel))
    for (auto const& op: zlabel_builtins()) register_function(op, false, cached);
  for (int i = 0; i < funcc; ++i) register_function(funcv[i], true, cached);
  if (cached) return;

  if (!advance()) return;

  enter(CompiledScript::bk_normal);
  scan_current_scope(0, nullptr, false);
  if (error) return;
  parse_statements(engine->main_block);
  if (error) return;
  if (lex->next != tk_end) {
    constexpr std::wstring_view diagnostic{L"Unable to be interpreted (Don't forget \";\"s).\r\n"
                                           L"(解釈できないものがあります(「;」を忘れていませんか))"};
    fail(diagnostic, lex->line);
  }
}

auto Parser::register_function(NativeFunction const& func, bool external, bool cached) -> void {
  Symbol s;
  s.level          = 0;
  s.sub            = engine->new_block(0, CompiledScript::bk_function);
  s.sub->arguments = static_cast<int>(func.arguments);
  if (!cached || engine->hooks_.observer().detail()) s.sub->name = func.name;
  s.sub->func             = func.func;
  s.sub->variadic         = func.variadic;
  s.sub->external_binding = external;
  s.sub->numeric          = func.numeric;
  s.sub->leaf             = func.leaf;
  if (external) s.sub->effects = func.effects;
  s.sub->return_kind     = func.return_kind;
  s.sub->scalar_overload = func.scalar_overload;
  s.sub->direct_vm       = func.direct_vm;
  s.sub->direct          = func.direct;
  s.sub->direct_values   = func.direct_values;
  if (func.integral_input && engine->dialect_.semantics.typed_int64) {
    // The unboxed double ABI uses classic truncation. Typed operands need as_int even for real arguments.
    s.sub->direct        = nullptr;
    s.sub->direct_values = nullptr;
    s.sub->numeric       = NumericBinding::none;
  }
  if (func.integral_result && engine->dialect_.semantics.typed_int64) {
    // Direct numeric thunks have a binary64 return ABI.
    s.sub->return_kind = Kind::integer;
    // The interpreter can rebox exact 32-bit results. Native calls need the tagged ABI.
    s.sub->numeric     = NumericBinding::none;
  }
  s.sub->literal = func.literal;
  s.sub->number  = func.number;
  s.variable     = -1;
  if (!cached) {
    s.sub->id = static_cast<unsigned>(natives.size() + 1);
    natives.push_back(std::move(s));
  }
}

auto Parser::search(SymbolId name) -> Parser::Symbol* {
  for (auto i = frame.size(); i-- > 0;) {
    if (auto* slot = frame[i].find(name)) return slot;
  }
  return native(name);
}

auto Parser::reference(bool statement) -> Symbol* {
  auto* known = search(lex->word);
  if (known || !audit) return known;
  TokenCursor look(*lex);
  look.advance();
  bool const call  = look.next == tk_open_par || (statement && look.next == tk_semicolon);
  auto&      names = call ? audit->calls : statement ? audit->writes : audit->reads;
  names.emplace(spelling(lex->word));
  // Keep placeholders out of lexical scopes. A later include may use the
  // same spelling with a different arity or as a variable.
  auto& ref = references.emplace_back(Symbol{0, nullptr, 0});
  if (call) {
    ref.sub           = engine->new_block(0, CompiledScript::bk_function);
    ref.sub->name     = spelling(lex->word);
    ref.sub->variadic = true;
  }
  return &ref;
}

auto audit_source(std::span<char const> source, DialectProfile profile) -> SourceAudit {
  return Parser::audit_unit(source, profile);
}

auto Parser::resolve(CompiledScript::Block* target, int arguments) const -> CompiledScript::Block* {
  while (target->variadic ? arguments < target->arguments : arguments != target->arguments) {
    if (target->id) {
      auto const previous = lex->stream.native->previous[target->id];
      if (!previous) return nullptr;
      target = natives[previous - 1].sub;
      continue;
    }
    auto const next = overloads.find(target);
    if (next == overloads.end()) return nullptr;
    target = next->second;
  }
  return target;
}

auto Parser::search_result() -> Parser::Symbol* {
  for (auto i = frame.size(); i-- > 0;) {
    if (auto* slot = frame[i].find(result_key)) return slot;
    if (frame[i].kind == CompiledScript::bk_sub || frame[i].kind == CompiledScript::bk_microthread) return nullptr;
  }
  return nullptr;
}

auto Parser::declaration(TokenCursor& scan) -> Declaration {
  Declaration type;
  bool        specified{};
  while (declares(scan.next)) {
    if (scan.next == tk_const) {
      type.fixed = true;
      scan.advance();
      continue;
    }
    if (specified) {
      fail(L"Type already specified", scan.line);
      return {};
    }
    specified = true;

    if (scan.next == tk_type) {
      auto const name = spelling(scan.word);
      if (name == "int") type.cast = Operation{"as_int"};
      else if (name == "float") type.cast = Operation{"as_float"};
      else if (name == "bool") type.cast = Operation{"as_bool"};
      else if (name == "string") type.cast = Operation{"as_string"};
      else if (name == "char") type.cast = Operation{"as_char"};
      else type.cast = Operation{"as_void"};
    }
    if (scan.next == tk_real_keyword) type.cast = Operation{"as_float"};
    scan.advance();
    while (scan.next == tk_open_bra) {
      scan.advance();
      if (scan.next != tk_close_bra || !type.cast) {
        fail(L"Expected array type", scan.line);
        return {};
      }
      ++type.rank;
      scan.advance();
    }
  }
  failed(scan);
  return type;
}

auto Parser::signature(TokenCursor& scan) -> Signature {
  Signature  sig{};
  bool const procedure = scan.next == tk_at || scan.next == tk_sub;
  scan.advance();
  if (scan.next == tk_l) {
    if (procedure) {
      fail(L"Events and subroutines cannot declare a return type", scan.line);
      return {};
    }
    scan.advance();
    sig.result = declaration(scan);
    if (scan.next != tk_g) {
      fail(L"Missing '>' in return type", scan.line);
      return {};
    }
    scan.advance();
  }
  if (scan.next != tk_word) {
    fail(L"Expected routine name", scan.line);
    return {};
  }
  sig.name = scan.word;
  scan.advance();
  if (scan.next == tk_open_par) {
    scan.advance();
    if (procedure && scan.next != tk_close_par) {
      fail(L"Events and subroutines cannot declare parameters", scan.line);
      return {};
    }
    while (scan.next != tk_close_par && !error) {
      sig.types.push_back(declaration(scan));
      if (scan.next != tk_word) {
        fail(L"Expected parameter name", scan.line);
        return {};
      }
      sig.args.push_back(scan.word);
      scan.advance();
      if (scan.next != tk_comma) break;
      scan.advance();
    }
    if (scan.next != tk_close_par) {
      fail(L"Missing ')' in parameter list", scan.line);
      return {};
    }
    scan.advance();
  }
  failed(scan);
  return sig;
}

// Some historical APIs were removed or renamed upstream. Keep them callable
// when no script declaration exists, without reserving those names in dialects
// whose native table does not contain them. The check runs only on a collision.
[[nodiscard]] static constexpr auto compatibility_name(std::string_view name, Dialect active) noexcept -> bool {
  if (active != Dialect::ph3_woo && active != Dialect::ph3sx && active != Dialect::zlabel) return false;
  constexpr auto common = std::to_array<std::string_view>(
    {"GetShotDelayRenderBlendType",
     "SetShotDelayRenderBlendType",
     "StgStraightLaserA1",
     "ObjShot_GetDamageReductionRate",
     "ObjShot_SetDamageReductionRate"}
  );
  if (std::ranges::contains(common, name)) return true;
  if (active == Dialect::ph3_woo) return name == "ObjShot_SetGrazeInvalidFrame";
  constexpr auto typed = std::to_array<std::string_view>(
    {"abs",
     "CollectItemsByType",
     "GetMainScriptDirectory",
     "INFO_MAXIMUM_DAMAGE",
     "ObjItem_SetAutoCollectEnable",
     "ObjLaser_SetGrazeInvalidFrame",
     "ObjRender_SetRalativeObject",
     "ObjShot_AddShotA1",
     "ObjShot_AddShotA2",
     "ObjShot_SetSourceBlendType",
     "ObjSound_SetRestartEnable",
     "ObjText_SetFontUnderLine",
     "SetDefaultCommonDataArea",
     "SetRenderTarget",
     "StartShotScript"}
  );
  if (std::ranges::contains(typed, name)) return true;
  constexpr auto standard = std::to_array<std::string_view>(
    {"ObjPatternShot_SetAutoDelete", "ObjPatternShot_SetExtraData", "ObjPatternShot_SetShotParent"}
  );
  return active == Dialect::ph3sx && std::ranges::contains(standard, name);
}

auto Parser::scan_current_scope(int level, std::vector<SymbolId> const* args, bool adding_result) -> void {
  // 先読みして識別子を登録する
  TokenCursor lex2(*lex);

  Scope* current_frame = &frame[frame.size() - 1];

  int var = 0;

  if (adding_result) {
    Symbol s;
    s.level    = level;
    s.sub      = nullptr;
    s.variable = var;
    ++var;
    (*current_frame)[result_key] = s;
  }

  if (args != nullptr) {
    for (unsigned i = 0; i < args->size(); ++i) {
      Symbol s;
      s.level    = level;
      s.sub      = nullptr;
      s.variable = var;
      ++var;
      if (!current_frame->try_emplace((*args)[i], s).second)
        return fail(L"Duplicate parameter: " + diagnostic_name((*args)[i]), lex2.line);
    }
  }

  while (lex2.next != tk_end && lex2.next != tk_invalid) {
    if (lex2.syntax.typed_declarations) {
      auto const token   = lex2.next;
      auto const control = [](TokenKind kind) {
        return kind == tk_if
            || kind == tk_else
            || kind == tk_while
            || kind == tk_loop
            || kind == tk_times
            || kind == tk_for
            || kind == tk_ascent
            || kind == tk_descent;
      };
      if (control(token)) {
        lex2.advance();
        if (token == tk_for && lex2.next == tk_each) lex2.advance();
        if (token != tk_else && lex2.next == tk_open_par) {
          int depth{};
          do {
            if (lex2.next == tk_open_par) ++depth;
            if (lex2.next == tk_close_par) --depth;
            lex2.advance();
          } while (depth > 0 && lex2.next != tk_end && lex2.next != tk_invalid);
        }
        // Leave braces for the normal matching pass and chained controls for the next iteration.
        if (!control(lex2.next)) {
          while (lex2.next != tk_semicolon
                 && lex2.next != tk_open_cur
                 && lex2.next != tk_close_cur
                 && lex2.next != tk_end
                 && lex2.next != tk_invalid)
            lex2.advance();
        }
        if (failed(lex2)) return;
        continue;
      }
      if (token == tk_at || token == tk_function || token == tk_task || token == tk_sub) {
        auto const pos = lex2.index;
        auto       sig = signature(lex2);
        if (error) return;
        if (level == 0 && native(sig.name) && !compatibility_name(spelling(sig.name), engine->dialect_.active))
          return fail(L"Cannot overload builtin: " + diagnostic_name(sig.name), lex2.line);
        auto  kind   = token == tk_function ? CompiledScript::bk_function
                     : token == tk_task     ? CompiledScript::bk_microthread
                                            : CompiledScript::bk_sub;
        auto* target = engine->new_block(level + 1, kind);
        target->name = spelling(sig.name);
        if (audit && !level) audit->declarations.emplace(spelling(sig.name));
        target->arguments = static_cast<int>(sig.args.size());
        auto [it, added]  = current_frame->try_emplace(sig.name, Symbol{.level = level, .sub = target, .variable = -1});
        if (!added) {
          auto& slot = it->second;
          if (slot.variable >= 0) return fail(L"Duplicate symbol: " + diagnostic_name(sig.name), lex2.line);
          if (!engine->dialect_.semantics.varargs_and_overload || resolve(slot.sub, target->arguments))
            return fail(L"Duplicate routine signature", lex2.line);
          overloads.emplace(target, slot.sub);
          slot.sub = target;
        }
        routines[pos]      = target;
        parameters[target] = std::move(sig.types);
        returns[target]    = std::move(sig.result);
        continue;
      }
      if (declares(token)) {
        auto type = declaration(lex2);
        if (error) return;
        if (lex2.next == tk_open_par) continue;  // Explicit cast in an expression.
        while (lex2.next == tk_word) {
          if (audit && !level) audit->declarations.emplace(spelling(lex2.word));
          if (!current_frame->try_emplace(lex2.word, Symbol{level, nullptr, var++, type}).second)
            return fail(L"Duplicate variable: " + diagnostic_name(lex2.word), lex2.line);
          lex2.advance();
          if (lex2.next == tk_assign) {
            int nesting{};
            do {
              lex2.advance();
              if (lex2.next == tk_open_par || lex2.next == tk_open_bra) ++nesting;
              if (lex2.next == tk_close_par || lex2.next == tk_close_bra) --nesting;
            } while (lex2.next != tk_end
                     && lex2.next != tk_invalid
                     && lex2.next != tk_close_cur
                     && lex2.next != tk_semicolon
                     && (nesting || lex2.next != tk_comma));
          }
          if (lex2.next != tk_comma) break;
          lex2.advance();
        }
        if (failed(lex2)) return;
        continue;
      }
    }
    switch (lex2.next) {
    case tk_open_cur:
      lex2.skip_block();
      if (failed(lex2)) return;
      break;
    case tk_close_cur:
      lex2.advance();
      if (failed(lex2)) return;
      current_frame->slots = var;
      return;
    case tk_at      :
    case tk_sub     :
    case tk_function:
    case tk_task    : {
      TokenKind type = lex2.next;
      lex2.advance();
      if (failed(lex2)) return;
      {
        if (level == 0 && native(lex2.word) && !compatibility_name(spelling(lex2.word), engine->dialect_.active))
          return fail(L"Cannot overload builtin: " + diagnostic_name(lex2.word), lex2.line);
        if (current_frame->contains(lex2.word)) {
          constexpr std::wstring_view diagnostic{
            L"Functions and variables of the same name are declared in the same scope.\r\n"
            L"(同じスコープで同名のルーチンが複数宣言されています)"
          };
          return fail(diagnostic, lex2.line);
        }
        CompiledScript::BlockKind kind = (type == tk_sub || type == tk_at) ? CompiledScript::bk_sub
                                       : (type == tk_function)             ? CompiledScript::bk_function
                                                                           : CompiledScript::bk_microthread;

        Symbol s;
        s.level                     = level;
        s.sub                       = engine->new_block(level + 1, kind);
        s.sub->name                 = spelling(lex2.word);
        s.sub->func                 = nullptr;
        s.variable                  = -1;
        (*current_frame)[lex2.word] = s;
        lex2.advance();
        if (failed(lex2)) return;
        if (kind != CompiledScript::bk_sub && lex2.next == tk_open_par) {
          lex2.advance();
          if (failed(lex2)) return;
          while (lex2.next == tk_word || lex2.next == tk_let || lex2.next == tk_real_keyword) {
            ++(s.sub->arguments);
            if (lex2.next == tk_let || lex2.next == tk_real_keyword) {
              lex2.advance();
              if (failed(lex2)) return;
            }
            if (lex2.next == tk_word) {
              lex2.advance();
              if (failed(lex2)) return;
            }
            if (lex2.next != tk_comma) break;
            lex2.advance();
            if (failed(lex2)) return;
          }
        }
      }
    } break;
    case tk_real_keyword:
    case tk_let:
      lex2.advance();
      if (failed(lex2)) return;
      {
        if (current_frame->contains(lex2.word)) {
          constexpr std::wstring_view diagnostic{L"Variables of the same name are declared in the same scope.\r\n"
                                                 L"(同じスコープで同名の変数が複数宣言されています)"};
          return fail(diagnostic, lex2.line);
        }
        Symbol s;
        s.level    = level;
        s.sub      = nullptr;
        s.variable = var;
        ++var;
        (*current_frame)[lex2.word] = s;

        lex2.advance();
        if (failed(lex2)) return;
      }
      break;
    default:
      lex2.advance();
      if (failed(lex2)) return;
      break;
    }
  }
  current_frame->slots = var;
}

auto Parser::write_operation(CompiledScript::Block* block, Operation op, int clauses) -> void {
  auto const& ids = lex->stream.native->operations[op.index];
  auto*       s   = native(engine->dialect_.semantics.typed_int64 ? ids.typed : ids.plain);
  if (!s || !s->sub)
    return fail(text::from_codepage(operation_names[op.index], 932) + L" is not defined as an operator.", lex->line);
  if (s->sub->arguments != clauses) {
    constexpr std::wstring_view diagnostic{L"Overwriting function does not allow to different argument count.\r\n"
                                           L"(演算子に対応する関数が上書き定義されましたが引数の数が違います)"};
    return fail(diagnostic, lex->line);
  }

  block->codes.push_back(
    CompiledScript::Code(lex->line, CompiledScript::pc_call_and_push_result, s->sub, static_cast<unsigned>(clauses))
  );
}

auto Parser::parse_parentheses(CompiledScript::Block* block) -> void {
  if (lex->next != tk_open_par) {
    constexpr std::wstring_view diagnostic{L"\"(\" is nessasary.\r\n"
                                           L"(\"(\"が必要です)"};
    return fail(diagnostic, lex->line);
  }
  if (!advance()) return;

  parse_expression(block);
  if (error) return;

  if (lex->next != tk_close_par) {
    constexpr std::wstring_view diagnostic{L"\")\" is nessasary.\r\n"
                                           L"(\")\"が必要です)"};
    return fail(diagnostic, lex->line);
  }
  if (!advance()) return;
}

auto Parser::parse_clause(CompiledScript::Block* block) -> void {
  if (lex->next == tk_integer) {
    block->codes.emplace_back(
      lex->line,
      CompiledScript::pc_push_value,
      ScriptValue::integer(std::bit_cast<std::int64_t>(lex->stream.numbers[lex->current().payload]))
    );
    advance();
  } else if (lex->next == tk_type || (lex->next == tk_real_keyword && lex->syntax.typed_declarations)) {
    auto type = declaration(*lex);
    parse_parentheses(block);
    if (!error) convert(block, type);
  } else if (lex->next == tk_funcptr) {
    if (!advance() || lex->next != tk_open_par || !advance() || lex->next != tk_word)
      return fail(L"__funcptr requires a function name", lex->line);
    auto* item   = search(lex->word);
    auto* target = item ? item->sub : nullptr;
    if (!advance()) return;
    if (lex->next == tk_comma) {
      if (!advance() || (lex->next != tk_integer && lex->next != tk_real))
        return fail(L"Invalid argument count", lex->line);
      auto count = lex->next == tk_integer
                   ? static_cast<double>(std::bit_cast<std::int64_t>(lex->stream.numbers[lex->current().payload]))
                   : std::bit_cast<double>(lex->stream.numbers[lex->current().payload]);
      if (count < 0 || count > 65535) return fail(L"Invalid argument count", lex->line);
      if (target) target = resolve(target, static_cast<int>(count));
      if (!advance()) return;
    }
    if (!target || lex->next != tk_close_par) return fail(L"Invalid function reference", lex->line);
    // Preserve the upstream marker and arity, using the stable block index in place of a truncated host pointer.
    auto index = std::ranges::distance(
      engine->blocks.begin(), std::ranges::find_if(engine->blocks, [target](auto const& b) { return &b == target; })
    );
    if (!std::in_range<std::uint16_t>(target->arguments) || !std::in_range<std::uint32_t>(index))
      return fail(L"Invalid function reference", lex->line);
    auto const handle = 0x6a53000000000000ULL
                      | (static_cast<std::uint64_t>(target->arguments) << 32u)
                      | static_cast<std::uint64_t>(index);
    block->codes.emplace_back(
      lex->line, CompiledScript::pc_push_value, ScriptValue::integer(static_cast<std::int64_t>(handle))
    );
    advance();
  } else if (lex->next == tk_real) {
    block->codes.push_back(Code(
      lex->line,
      CompiledScript::pc_push_value,
      ScriptValue(engine->get_real_type(), std::bit_cast<double>(lex->stream.numbers[lex->current().payload]))
    ));
    if (!advance()) return;
  } else if (lex->next == tk_char) {
    block->codes.push_back(Code(
      lex->line,
      CompiledScript::pc_push_value,
      ScriptValue(engine->get_char_type(), static_cast<char32_t>(lex->current().payload))
    ));
    if (!advance()) return;
  } else if (lex->next == tk_string) {
    auto& str = lex->stream.literal;
    str.clear();
    do {
      if (lex->next == tk_string) lex->stream.append(lex->current(), str);
      else {
        auto point = static_cast<char32_t>(lex->current().payload);
        if (!text::scalar(point)) point = 0xfffd;
        if constexpr (sizeof(wchar_t) == 2) {
          if (point > 0xffff) {
            // UTF-16 supplementary characters use two ten-bit surrogate payloads.
            point -= 0x10000;
            str.push_back(static_cast<wchar_t>(0xd800 + (point >> 10)));
            point = 0xdc00 + (point & 0x3ff);
          }
        }
        str.push_back(static_cast<wchar_t>(point));
      }
      if (!advance()) return;
    } while (lex->next == tk_string || lex->next == tk_char);
    block->codes.emplace_back(
      lex->line,
      CompiledScript::pc_push_value,
      ScriptValue::from_cell(Value::string(engine->get_string_type(), std::wstring_view{str.data(), str.size()}))
    );
  } else if (lex->next == tk_word) {
    Symbol* s = reference(false);
    if (s == nullptr) {
      std::wstring diagnostic;
      diagnostic += diagnostic_name(lex->word) + L" is not defined.\r\n";
      diagnostic += L"(" + diagnostic_name(lex->word) + L"は未定義の識別子です)";
      return fail(diagnostic, lex->line);
    }

    if (!advance()) return;

    if (s->sub != nullptr) {
      if (s->sub->kind != CompiledScript::bk_function) {
        constexpr std::wstring_view diagnostic{L"sub and task cannot call in the statement.\r\n"
                                               L"(subやtaskは式中で呼べません)"};
        return fail(diagnostic, lex->line);
      }

      int argc = parse_arguments(block);
      if (error) return;

      auto* target = resolve(s->sub, argc);
      if (!target) {
        std::wstring diagnostic;
        diagnostic +=
          to_wide(s->sub->name)
          + L" incorrect number of parameters. Check to make sure you have the correct number of parameters.\r\n";
        diagnostic += L"(" + to_wide(s->sub->name) + L"の引数の数が違います)";
        return fail(diagnostic, lex->line);
      }

      if (lex->syntax.typed_declarations && target->id && target->name == "length" && !target->external_binding)
        write_operation(block, Operation{"length"}, argc);
      else
        block->codes.push_back(
          Code(lex->line, CompiledScript::pc_call_and_push_result, target, static_cast<unsigned>(argc))
        );
    } else {
      block->codes.push_back(Code(
        lex->line, CompiledScript::pc_push_variable, Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
      ));
    }
  } else if (lex->next == tk_open_bra) {
    if (!advance()) return;
    auto* seed = lex->syntax.typed_declarations && lex->next == tk_close_bra ? engine->get_array_type(nullptr)
                                                                             : engine->get_string_type();
    block->codes.emplace_back(lex->line, CompiledScript::pc_push_value, ScriptValue::from_cell(Value::sequence(seed)));
    while (lex->next != tk_close_bra) {
      parse_expression(block);
      if (error) return;
      write_operation(block, Operation{"append"}, 2);
      if (error) return;
      if (lex->next != tk_comma) break;
      if (!advance()) return;
    }
    if (lex->next != tk_close_bra) {
      constexpr std::wstring_view diagnostic{L"\"]\" is nessasary.\r\n"
                                             L"(\"]\"が必要です)"};
      return fail(diagnostic, lex->line);
    }
    if (!advance()) return;
  } else if (lex->next == tk_open_abs) {
    if (!advance()) return;
    parse_expression(block);
    if (error) return;
    write_operation(block, Operation{"absolute"}, 1);
    if (error) return;
    if (lex->next != tk_close_abs) {
      constexpr std::wstring_view diagnostic{L"\"|\" is nessasary.\r\n"
                                             L"(\"|)\"が必要です)"};
      return fail(diagnostic, lex->line);
    }
    if (!advance()) return;
  } else if (lex->next == tk_open_par) {
    parse_parentheses(block);
    if (error) return;
  } else {
    constexpr std::wstring_view diagnostic{L"Invalid expression.\r\n"
                                           L"(項として無効な式があります)"};
    return fail(diagnostic, lex->line);
  }
}

auto Parser::parse_suffix(CompiledScript::Block* block) -> void {
  // Power binds above unary operators and its right operand is another
  // suffix, not a prefix. Emit the pending operations right to left without
  // using one native stack frame for each caret.
  unsigned powers{};
  for (;;) {
    parse_clause(block);
    if (error) return;
    if (lex->next != tk_caret) break;
    if (!advance()) return;
    ++powers;
  }
  {
    while (lex->next == tk_open_bra) {
      if (!advance()) return;
      parse_expression(block);
      if (error) return;

      if (lex->next == tk_range) {
        if (!advance()) return;
        parse_expression(block);
        if (error) return;
        write_operation(block, Operation{"slice"}, 3);
        if (error) return;
      } else {
        write_operation(block, Operation{"index_"}, 2);
        if (error) return;
      }

      if (lex->next != tk_close_bra) {
        constexpr std::wstring_view diagnostic{L"\"]\" is nessasary.\r\n"
                                               L"(\"]\"が必要です)"};
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;
    }
  }
  while (powers && !error) {
    write_operation(block, Operation{"power"}, 2);
    --powers;
  }
}

auto Parser::parse_prefix(CompiledScript::Block* block) -> void {
  Nesting guard{parse_depth};
  if (parse_depth > nesting_limit) return fail(L"Script nesting limit exceeded", lex->line);
  if (lex->next == tk_tilde && lex->syntax.bitwise_ops) {
    if (!advance()) return;
    parse_prefix(block);
    if (!error) write_operation(block, Operation{"invert"}, 1);
  } else if (lex->next == tk_plus) {
    if (!advance()) return;
    parse_prefix(block);  // 再帰
    if (error) return;
  } else if (lex->next == tk_minus) {
    if (!advance()) return;
    parse_prefix(block);  // 再帰
    if (error) return;
    write_operation(block, Operation{"negative"}, 1);
    if (error) return;
  } else if (lex->next == tk_exclamation) {
    if (!advance()) return;
    parse_prefix(block);  // 再帰
    if (error) return;
    write_operation(block, Operation{"not"}, 1);
    if (error) return;
  } else {
    parse_suffix(block);
    if (error) return;
  }
}

namespace {
// Both short-circuit operators share a level. Comparisons bind *above*
// bitwise operators and cannot be chained. The ternary tail nests complete
// expressions, with ':' as its own delimiter.
enum class Precedence : unsigned { none, logic, bit_xor, bit_or, bit_and, compare, shift, sum, product };

struct Binding {
  unsigned  left{}, right{};
  Operation operation{};
};

constexpr auto bindings = [] consteval {
  std::array<Binding, tk_variadic + 1> table{};
  auto                                 set = [&](TokenKind token, Precedence order, Operation name = {}) {
    auto const power = std::to_underlying(order);
    table[token]     = {power, power + 1, name};
  };
  using enum Precedence;
  set(tk_and_then, logic);
  set(tk_or_else, logic);
  set(tk_xor, bit_xor, Operation{"xor"});
  set(tk_vertical, bit_or, Operation{"or"});
  set(tk_ampersand, bit_and, Operation{"and"});
  for (auto token: {tk_assign, tk_e, tk_g, tk_ge, tk_l, tk_le, tk_ne}) set(token, compare, Operation{"compare"});
  set(tk_left, shift, Operation{"left"});
  set(tk_right, shift, Operation{"right"});
  set(tk_tilde, sum, Operation{"concatenate"});
  set(tk_plus, sum, Operation{"add"});
  set(tk_minus, sum, Operation{"subtract"});
  set(tk_asterisk, product, Operation{"multiply"});
  set(tk_slash, product, Operation{"divide"});
  set(tk_percent, product, Operation{"remainder"});
  set(tk_quotient, product, Operation{"quotient"});
  return table;
}();
}  // namespace

auto Parser::parse_binary(CompiledScript::Block* block, unsigned minimum) -> void {
  parse_prefix(block);
  bool compared{};
  while (!error) {
    auto const op      = lex->next;
    auto const binding = bindings[op];
    if (binding.left < minimum) return;
    if (
      binding.left >= std::to_underlying(Precedence::bit_xor)
      && binding.left <= std::to_underlying(Precedence::bit_and)
      && !lex->syntax.bitwise_ops
    )
      return;
    bool const comparison = binding.left == std::to_underlying(Precedence::compare);
    if (comparison && compared) return;
    if (op == tk_assign)
      return fail(
        L"Do you not mistake it for \"==\"?\r\n"
        L"(\"==\"と間違えてませんか？)",
        lex->line
      );
    if (!advance()) return;
    if (!binding.operation) {
      auto const cmd = op == tk_and_then ? CompiledScript::pc_case_if_not : CompiledScript::pc_case_if;
      block->codes.emplace_back(lex->line, CompiledScript::pc_dup);
      block->codes.emplace_back(lex->line, CompiledScript::pc_case_begin);
      block->codes.emplace_back(lex->line, cmd);
      block->codes.emplace_back(lex->line, CompiledScript::pc_pop);
    }
    parse_binary(block, binding.right);
    if (error) return;
    if (!binding.operation) {
      block->codes.emplace_back(lex->line, CompiledScript::pc_case_end);
      if (lex->syntax.typed_declarations) write_operation(block, Operation{"as_bool"}, 1);
      continue;
    }
    write_operation(block, binding.operation, 2);
    if (!comparison || error) continue;
    compared = true;
    switch (op) {
    case tk_e : block->codes.push_back(Code(lex->line, CompiledScript::pc_compare_e)); break;
    case tk_g : block->codes.push_back(Code(lex->line, CompiledScript::pc_compare_g)); break;
    case tk_ge: block->codes.push_back(Code(lex->line, CompiledScript::pc_compare_ge)); break;
    case tk_l : block->codes.push_back(Code(lex->line, CompiledScript::pc_compare_l)); break;
    case tk_le: block->codes.push_back(Code(lex->line, CompiledScript::pc_compare_le)); break;
    case tk_ne: block->codes.push_back(Code(lex->line, CompiledScript::pc_compare_ne)); break;
    default   : std::unreachable();
    }
  }
}

auto Parser::parse_expression(CompiledScript::Block* block) -> void {
  Nesting guard{parse_depth};
  if (parse_depth > nesting_limit) return fail(L"Script nesting limit exceeded", lex->line);
  parse_binary(block);
  if (error || lex->next != tk_query) return;
  if (!advance()) return;
  block->codes.emplace_back(lex->line, CompiledScript::pc_case_begin);
  block->codes.emplace_back(lex->line, CompiledScript::pc_case_if_not);
  parse_expression(block);
  if (lex->next != tk_colon) return fail(L"Missing ':' in conditional expression", lex->line);
  if (!advance()) return;
  block->codes.emplace_back(lex->line, CompiledScript::pc_case_next);
  parse_expression(block);
  block->codes.emplace_back(lex->line, CompiledScript::pc_case_end);
}

auto Parser::parse_arguments(CompiledScript::Block* block) -> int {
  int result = 0;
  if (lex->next == tk_open_par) {
    if (!advance()) return 0;
    while (lex->next != tk_close_par) {
      ++result;
      parse_expression(block);
      if (error) return 0;
      if (lex->next != tk_comma) break;
      if (!advance()) return 0;
    }
    if (lex->next != tk_close_par) {
      constexpr std::wstring_view diagnostic{L"\")\" is nessasary.\r\n"
                                             L"(\")\"が必要です)"};
      fail(diagnostic, lex->line);
      return 0;
    }
    if (!advance()) return 0;
  }
  return result;
}

auto Parser::convert(CompiledScript::Block* block, Declaration const& type) -> void {
  if (error || !type.cast) return;
  if (type.cast == Operation{"as_void"}) return fail(L"Invalid void value", lex->line);
  if (!type.rank) write_operation(block, type.cast, 1);
  else {
    constexpr auto arrays = [] consteval {
      std::array<Operation, operation_names.size()> table{};
      table[Operation{"as_int"}.index]    = Operation{"$array_as_int"};
      table[Operation{"as_float"}.index]  = Operation{"$array_as_float"};
      table[Operation{"as_bool"}.index]   = Operation{"$array_as_bool"};
      table[Operation{"as_char"}.index]   = Operation{"$array_as_char"};
      table[Operation{"as_string"}.index] = Operation{"$array_as_string"};
      return table;
    }();
    block->codes.emplace_back(lex->line, CompiledScript::pc_push_value, ScriptValue::integer(type.rank));
    write_operation(block, arrays[type.cast.index], 2);
  }
}

auto Parser::parse_declaration(CompiledScript::Block* block) -> void {
  auto type = declaration(*lex);
  if (type.cast == Operation{"as_void"}) return fail(L"Variable cannot be void", lex->line);
  for (;;) {
    if (lex->next != tk_word) return fail(L"Expected variable name", lex->line);
    auto& scope_now = frame.back();
    auto [it, added] =
      scope_now.try_emplace(lex->word, Symbol{static_cast<int>(block->level), nullptr, scope_now.slots, type});
    if (added) ++scope_now.slots;
    auto const slot = it->second.variable;
    if (slot < 0) return fail(L"Name already used by a routine", lex->line);
    if (!advance()) return;
    if (lex->next == tk_assign) {
      if (!advance()) return;
      parse_expression(block);
      convert(block, type);
      if (error) return;
      block->codes.emplace_back(
        lex->line,
        CompiledScript::pc_assign,
        Code::VariableAddress{static_cast<int>(block->level), static_cast<unsigned>(slot)}
      );
    } else if (type.fixed) return fail(L"A constant requires an initializer", lex->line);
    if (lex->next != tk_comma || !advance()) return;
  }
}

auto Parser::parse_assignment(CompiledScript::Block* block, Symbol const& target) -> void {
  if (target.declaration.fixed) return fail(L"Cannot assign to a constant", lex->line);
  auto const addr    = Code::VariableAddress{target.level, static_cast<unsigned>(target.variable)};
  auto       type    = target.declaration;
  bool const indexed = lex->next == tk_open_bra;
  unsigned   depth{};
  if (indexed) block->codes.emplace_back(lex->line, CompiledScript::pc_push_variable_writable, addr);
  while (lex->next == tk_open_bra) {
    if (depth++) {
      block->codes.emplace_back(lex->line, CompiledScript::pc_dup2);
      write_operation(block, Operation{"index_"}, 2);
    }
    if (!advance()) return;
    parse_expression(block);
    if (lex->next != tk_close_bra) return fail(L"Expected ']'", lex->line);
    if (!advance()) return;
    block->codes.emplace_back(lex->line, CompiledScript::pc_check_index);
    if (type.rank) --type.rank;
    else type.cast = type.cast == Operation{"as_string"} ? Operation{"as_char"} : Operation{};
  }
  auto      op = lex->next;
  Operation name{};
  switch (op) {
  case tk_assign          : break;
  case tk_inc             : name = Operation{"successor"}; break;
  case tk_dec             : name = Operation{"predecessor"}; break;
  case tk_add_assign      : name = Operation{"add"}; break;
  case tk_subtract_assign : name = Operation{"subtract"}; break;
  case tk_multiply_assign : name = Operation{"multiply"}; break;
  case tk_divide_assign   : name = Operation{"divide"}; break;
  case tk_quotient_assign : name = Operation{"quotient"}; break;
  case tk_remainder_assign: name = Operation{"remainder"}; break;
  case tk_power_assign    : name = Operation{"power"}; break;
  case tk_concat_assign   : name = Operation{"concatenate"}; break;
  case tk_left_assign     : name = Operation{"left"}; break;
  case tk_right_assign    : name = Operation{"right"}; break;
  case tk_and_assign      : name = Operation{"and"}; break;
  case tk_or_assign       : name = Operation{"or"}; break;
  default                 : return fail(L"Expected assignment", lex->line);
  }
  if (!advance()) return;
  if (name) {
    if (indexed) {
      block->codes.emplace_back(lex->line, CompiledScript::pc_dup2);
      write_operation(block, Operation{"index_"}, 2);
    } else block->codes.emplace_back(lex->line, CompiledScript::pc_push_variable, addr);
  }
  auto const unary = op == tk_inc || op == tk_dec;
  if (!unary) parse_expression(block);
  if (error) return;
  if (name) write_operation(block, name, unary ? 1 : 2);
  convert(block, type);
  // Rebuild nested arrays from the innermost COW copy outwards. Index
  // expressions were evaluated exactly once, before the right-hand side.
  for (unsigned i = 1; i < depth; ++i) write_operation(block, Operation{"replace"}, 3);
  block->codes.emplace_back(lex->line, indexed ? CompiledScript::pc_assign_writable : CompiledScript::pc_assign, addr);
}

auto Parser::parse_each(CompiledScript::Block* parent) -> void {
  if (!advance() || lex->next != tk_open_par || !advance()) return fail(L"Expected '(' after each", lex->line);
  bool const pair = lex->next == tk_open_par;
  if (pair && !advance()) return;
  std::vector<SymbolId>    names;
  std::vector<Declaration> types;
  for (;;) {
    types.push_back(declaration(*lex));
    if (types.back().fixed || lex->next != tk_word || names.size() >= 2)
      return fail(L"Invalid iteration variable", lex->line);
    names.push_back(lex->word);
    if (!advance()) return;
    if (lex->next != tk_comma) break;
    if (!advance()) return;
  }
  if (pair && (lex->next != tk_close_par || !advance())) return fail(L"Expected ')' after counters", lex->line);
  if (lex->next != tk_in && lex->next != tk_colon) return fail(L"Expected 'in' or ':'", lex->line);
  if (!advance()) return;
  bool const by_ref = lex->next == tk_word && spelling(lex->word) == "ref";
  if (by_ref && !advance()) return;

  // Retain the evaluated array in a private frame. The counter stays on the
  // stack across the body call, including continue and task suspension.
  auto const level = static_cast<int>(parent->level) + 1;
  auto*      block = engine->new_block(level, CompiledScript::bk_normal);
  enter(block->kind);
  auto const array = Code::VariableAddress{level, 0};
  parse_expression(block);
  if (error) return;
  if (lex->next != tk_close_par || !advance()) return fail(L"Expected ')' after array", lex->line);
  if (lex->next == tk_loop && !advance()) return;
  auto& ops = block->codes;
  if (!by_ref) write_operation(block, Operation{"$unique"}, 1);
  ops.emplace_back(lex->line, CompiledScript::pc_assign, array);
  ops.emplace_back(lex->line, CompiledScript::pc_push_value, ScriptValue::integer(0));
  auto const ip = static_cast<int>(ops.size());
  ops.emplace_back(lex->line, CompiledScript::pc_dup);
  ops.emplace_back(lex->line, CompiledScript::pc_push_variable, array);
  write_operation(block, Operation{"length"}, 1);
  write_operation(block, Operation{"compare"}, 2);
  ops.emplace_back(lex->line, CompiledScript::pc_compare_l);
  ops.emplace_back(lex->line, CompiledScript::pc_loop_if);
  if (names.size() == 2) ops.emplace_back(lex->line, CompiledScript::pc_dup);
  ops.emplace_back(lex->line, CompiledScript::pc_dup);
  ops.emplace_back(lex->line, CompiledScript::pc_push_variable, array);
  ops.emplace_back(lex->line, CompiledScript::pc_swap);
  write_operation(block, Operation{"index_"}, 2);
  auto* body       = engine->new_block(level + 1, CompiledScript::bk_loop);
  parameters[body] = std::move(types);
  parse_block(body, &names, false);
  if (error) return;
  ops.emplace_back(lex->line, CompiledScript::pc_call, body, static_cast<int>(names.size()));
  write_operation(block, Operation{"successor"}, 1);
  ops.emplace_back(lex->line, CompiledScript::pc_loop_back, ip);
  ops.emplace_back(lex->line, CompiledScript::pc_pop);
  leave();
  parent->codes.emplace_back(lex->line, CompiledScript::pc_call, block, 0);
}

auto Parser::parse_for(CompiledScript::Block* parent) -> void {
  if (!advance()) return;
  if (lex->next == tk_each) return parse_each(parent);
  if (lex->next != tk_open_par || !advance()) return fail(L"Expected '(' after for", lex->line);
  auto* block = engine->new_block(static_cast<int>(parent->level) + 1, CompiledScript::bk_normal);
  enter(block->kind);
  if (lex->next == tk_semicolon) advance();
  else parse_statements(block, true);
  if (error) return;
  int ip = static_cast<int>(block->codes.size());
  if (lex->next != tk_semicolon) {
    parse_expression(block);
    if (lex->next != tk_semicolon) return fail(L"Expected ';' after condition", lex->line);
    block->codes.emplace_back(lex->line, CompiledScript::pc_loop_if);
  }
  if (!advance()) return;
  auto const start = block->codes.size();
  if (lex->next != tk_close_par) {
    for (;;) {
      parse_statements(block, true);
      if (error || lex->next != tk_comma) break;
      if (!advance()) return;
    }
  }
  if (lex->next != tk_close_par || !advance()) return fail(L"Expected ')' after for step", lex->line);
  auto const step_end = block->codes.size();
  parse_inline_block(block, CompiledScript::bk_loop);
  if (error) return;
  auto tail = std::span{block->codes}.subspan(start);
  std::ranges::rotate(tail, tail.begin() + static_cast<std::ptrdiff_t>(step_end - start));
  block->codes.emplace_back(lex->line, CompiledScript::pc_loop_back, ip);
  leave();
  parent->codes.emplace_back(lex->line, CompiledScript::pc_call, block, 0);
}

auto Parser::parse_statements(CompiledScript::Block* block, bool single) -> void {
  Nesting guard{parse_depth};
  if (parse_depth > nesting_limit) return fail(L"Script nesting limit exceeded", lex->line);
  while (true) {
    bool need_semicolon = true;

    if (lex->syntax.typed_declarations && declares(lex->next)) {
      parse_declaration(block);
    } else if (lex->next == tk_for) {
      parse_for(block);
      need_semicolon = false;
    } else if (lex->next == tk_continue) {
      auto enclosing = std::ranges::find_if(frame | std::views::reverse, [](auto const& item) {
        return item.kind != CompiledScript::bk_normal;
      });
      if (enclosing == frame.rend() || enclosing->kind != CompiledScript::bk_loop)
        return fail(L"continue outside loop", lex->line);
      block->codes.emplace_back(lex->line, CompiledScript::pc_continue);
      if (!advance()) return;
    } else if (lex->next == tk_async) {
      if (!advance()) return;
      if (lex->next != tk_open_cur) return fail(L"Expected block after async", lex->line);
      parse_inline_block(block, CompiledScript::bk_microthread);
      need_semicolon = false;
    } else if (lex->next == tk_wait) {
      if (!advance()) return;
      parse_parentheses(block);
      if (error) return;
      write_operation(block, Operation{"as_int"}, 1);
      int ip = static_cast<int>(block->codes.size());
      block->codes.emplace_back(lex->line, CompiledScript::pc_loop_count);
      block->codes.emplace_back(lex->line, CompiledScript::pc_yield);
      block->codes.emplace_back(lex->line, CompiledScript::pc_loop_back, ip);
      block->codes.emplace_back(lex->line, CompiledScript::pc_pop);
    } else if (lex->syntax.typed_declarations && lex->next == tk_open_cur) {
      parse_inline_block(block, CompiledScript::bk_normal);
      need_semicolon = false;
    } else if (lex->next == tk_word) {
      Symbol* s = reference(true);
      if (s == nullptr) {
        std::wstring diagnostic;
        diagnostic += diagnostic_name(lex->word) + L" is not defined.\r\n";
        diagnostic += L"(" + diagnostic_name(lex->word) + L"は未定義の識別子です)";
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;
      if (
        s->sub
        && (lex->next == tk_assign || lex->next == tk_open_bra || lex->next == tk_inc || lex->next == tk_dec || lex->next == tk_add_assign || lex->next == tk_subtract_assign || lex->next == tk_multiply_assign || lex->next == tk_divide_assign || lex->next == tk_remainder_assign || lex->next == tk_power_assign)
      )
        return fail(L"Cannot assign to a routine", lex->line);
      if (lex->syntax.typed_declarations && !s->sub) {
        parse_assignment(block, *s);
      } else switch (lex->next) {
        case tk_assign:
          if (!advance()) return;
          parse_expression(block);
          if (error) return;
          block->codes.push_back(Code(
            lex->line, CompiledScript::pc_assign, Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
          ));
          break;

        case tk_open_bra:
          block->codes.push_back(Code(
            lex->line,
            CompiledScript::pc_push_variable_writable,
            Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
          ));
          if (!advance()) return;
          parse_expression(block);
          if (error) return;
          if (lex->next != tk_close_bra) {
            constexpr std::wstring_view diagnostic{L"\"]\" is nessasary.\r\n"
                                                   L"(\"]\"が必要です)"};
            return fail(diagnostic, lex->line);
          }
          if (!advance()) return;
          block->codes.push_back(Code(lex->line, CompiledScript::pc_check_index));
          if (lex->next != tk_assign) {
            constexpr std::wstring_view diagnostic{L"\"=\" is nessasary.\r\n"
                                                   L"(\"=\"が必要です)"};
            return fail(diagnostic, lex->line);
          }
          if (!advance()) return;
          parse_expression(block);
          if (error) return;
          block->codes.push_back(Code(
            lex->line,
            CompiledScript::pc_assign_writable,
            Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
          ));
          break;

        case tk_add_assign      :
        case tk_subtract_assign :
        case tk_multiply_assign :
        case tk_divide_assign   :
        case tk_remainder_assign:
        case tk_power_assign    : {
          Operation f;
          switch (lex->next) {
          case tk_add_assign      : f = Operation{"add"}; break;
          case tk_subtract_assign : f = Operation{"subtract"}; break;
          case tk_multiply_assign : f = Operation{"multiply"}; break;
          case tk_divide_assign   : f = Operation{"divide"}; break;
          case tk_remainder_assign: f = Operation{"remainder"}; break;
          case tk_power_assign    : f = Operation{"power"}; break;
          default                 : std::unreachable();
          }
          if (!advance()) return;

          block->codes.push_back(Code(
            lex->line,
            CompiledScript::pc_push_variable,
            Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
          ));

          parse_expression(block);
          if (error) return;
          write_operation(block, f, 2);
          if (error) return;

          block->codes.push_back(Code(
            lex->line, CompiledScript::pc_assign, Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
          ));
        } break;

        case tk_inc:
        case tk_dec: {
          auto const f = (lex->next == tk_inc) ? Operation{"successor"} : Operation{"predecessor"};
          if (!advance()) return;

          block->codes.push_back(Code(
            lex->line,
            CompiledScript::pc_push_variable,
            Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
          ));
          write_operation(block, f, 1);
          if (error) return;
          block->codes.push_back(Code(
            lex->line, CompiledScript::pc_assign, Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
          ));
        } break;
        default:
          if (s->sub == nullptr) {
            constexpr std::wstring_view diagnostic{
              L"You cannot call a variable as if it were a function or a subroutine.\r\n"
              L"(変数は関数やsubのようには呼べません)"
            };
            return fail(diagnostic, lex->line);
          }

          int argc = parse_arguments(block);
          if (error) return;

          auto* target = resolve(s->sub, argc);
          if (!target) {
            std::wstring diagnostic;
            diagnostic +=
              to_wide(s->sub->name)
              + L" incorrect number of parameters. Check to make sure you have the correct number of parameters.\r\n";
            diagnostic += L"(" + to_wide(s->sub->name) + L"の引数の数が違います)";
            return fail(diagnostic, lex->line);
          }

          block->codes.push_back(Code(lex->line, CompiledScript::pc_call, target, static_cast<unsigned>(argc)));
        }
    } else if (lex->next == tk_let || lex->next == tk_real_keyword) {
      if (!advance()) return;

      if (lex->next != tk_word) {
        constexpr std::wstring_view diagnostic{L"Symbol name is nessasary.\r\n"
                                               L"(識別子が必要です)"};
        return fail(diagnostic, lex->line);
      }

      Symbol* s = search(lex->word);
      if (!s || s->sub || s->variable < 0) return fail(L"Invalid variable declaration", lex->line);

      if (!advance()) return;
      if (lex->next == tk_assign) {
        if (!advance()) return;
        parse_expression(block);
        if (error) return;
        block->codes.push_back(Code(
          lex->line, CompiledScript::pc_assign, Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
        ));
      }
    } else if (lex->next == tk_local) {
      if (!advance()) return;
      parse_inline_block(block, CompiledScript::bk_normal);
      if (error) return;
      need_semicolon = false;
    } else if (lex->next == tk_loop) {
      if (!advance()) return;
      if (lex->next == tk_open_par) {
        parse_parentheses(block);
        if (error) return;
        int ip = static_cast<int>(block->codes.size());
        block->codes.push_back(Code(lex->line, CompiledScript::pc_loop_count));
        parse_inline_block(block, CompiledScript::bk_loop);
        if (error) return;
        block->codes.push_back(Code(lex->line, CompiledScript::pc_loop_back, ip));
        block->codes.push_back(Code(lex->line, CompiledScript::pc_pop));
      } else {
        int ip = static_cast<int>(block->codes.size());
        parse_inline_block(block, CompiledScript::bk_loop);
        if (error) return;
        block->codes.push_back(Code(lex->line, CompiledScript::pc_loop_back, ip));
      }
      need_semicolon = false;
    } else if (lex->next == tk_times) {
      if (!advance()) return;
      parse_parentheses(block);
      if (error) return;
      int ip = static_cast<int>(block->codes.size());
      if (lex->next == tk_loop) {
        if (!advance()) return;
      }
      block->codes.push_back(Code(lex->line, CompiledScript::pc_loop_count));
      parse_inline_block(block, CompiledScript::bk_loop);
      if (error) return;
      block->codes.push_back(Code(lex->line, CompiledScript::pc_loop_back, ip));
      block->codes.push_back(Code(lex->line, CompiledScript::pc_pop));
      need_semicolon = false;
    } else if (lex->next == tk_while) {
      if (!advance()) return;
      int ip = static_cast<int>(block->codes.size());
      parse_parentheses(block);
      if (error) return;
      if (lex->next == tk_loop) {
        if (!advance()) return;
      }
      block->codes.push_back(Code(lex->line, CompiledScript::pc_loop_if));
      parse_inline_block(block, CompiledScript::bk_loop);
      if (error) return;
      block->codes.push_back(Code(lex->line, CompiledScript::pc_loop_back, ip));
      need_semicolon = false;
    } else if (lex->next == tk_ascent || lex->next == tk_descent) {
      bool back = lex->next == tk_descent;
      if (!advance()) return;

      if (lex->next != tk_open_par) {
        constexpr std::wstring_view diagnostic{L"\"(\" is nessasary.\r\n"
                                               L"(\"(\"が必要です)"};
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;

      Declaration counter_type;
      if (lex->syntax.typed_declarations) {
        counter_type = declaration(*lex);
        if (counter_type.fixed) return fail(L"Loop counter cannot be const", lex->line);
      } else if (lex->next == tk_let || lex->next == tk_real_keyword) {
        if (!advance()) return;
      }

      if (lex->next != tk_word) {
        constexpr std::wstring_view diagnostic{L"The symbol name is nessasary.\r\n"
                                               L"(識別子が必要です)"};
        return fail(diagnostic, lex->line);
      }

      auto const s = lex->word;

      if (!advance()) return;

      if (lex->next != tk_in && !(lex->syntax.typed_declarations && lex->next == tk_colon)) {
        constexpr std::wstring_view diagnostic{L"\"in\" is nessasary.\r\n"
                                               L"(inが必要です)"};
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;

      parse_expression(block);
      if (error) return;

      if (lex->next != tk_range) {
        constexpr std::wstring_view diagnostic{L"\"..\" is nessasary.\r\n"
                                               L"(\"..\"が必要です)"};
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;

      parse_expression(block);
      if (error) return;

      if (lex->next != tk_close_par) {
        constexpr std::wstring_view diagnostic{L"\")\" is nessasary.\r\n"
                                               L"(\")\"が必要です)"};
        return fail(diagnostic, lex->line);
      }
      if (!advance()) return;

      if (lex->next == tk_loop) {
        if (!advance()) return;
      }

      if (!back) { block->codes.push_back(Code(lex->line, CompiledScript::pc_swap)); }

      int ip = static_cast<int>(block->codes.size());

      block->codes.push_back(Code(lex->line, CompiledScript::pc_dup2));
      write_operation(block, Operation{"compare"}, 2);
      if (error) return;

      block->codes.push_back(Code(lex->line, back ? CompiledScript::pc_loop_descent : CompiledScript::pc_loop_ascent));

      if (back) {
        write_operation(block, Operation{"predecessor"}, 1);
        if (error) return;
      }

      CompiledScript::Block* b = engine->new_block(static_cast<int>(block->level) + 1, CompiledScript::bk_loop);
      std::vector<SymbolId>  counter;
      counter.push_back(s);
      if (lex->syntax.typed_declarations) parameters[b] = {counter_type};
      parse_block(b, &counter, false);
      if (error) return;
      block->codes.push_back(Code(lex->line, CompiledScript::pc_dup));
      block->codes.push_back(Code(lex->line, CompiledScript::pc_call, b, 1));

      if (!back) {
        write_operation(block, Operation{"successor"}, 1);
        if (error) return;
      }

      block->codes.push_back(Code(lex->line, CompiledScript::pc_loop_back, ip));
      block->codes.push_back(Code(lex->line, CompiledScript::pc_pop));
      block->codes.push_back(Code(lex->line, CompiledScript::pc_pop));

      need_semicolon = false;
    } else if (lex->next == tk_if) {
      if (!advance()) return;
      block->codes.push_back(Code(lex->line, CompiledScript::pc_case_begin));

      parse_parentheses(block);
      if (error) return;
      block->codes.push_back(Code(lex->line, CompiledScript::pc_case_if_not));
      parse_inline_block(block, CompiledScript::bk_normal);
      if (error) return;
      while (lex->next == tk_else) {
        if (!advance()) return;
        block->codes.push_back(Code(lex->line, CompiledScript::pc_case_next));
        if (lex->next == tk_if) {
          if (!advance()) return;
          parse_parentheses(block);
          if (error) return;
          block->codes.push_back(Code(lex->line, CompiledScript::pc_case_if_not));
          parse_inline_block(block, CompiledScript::bk_normal);
          if (error) return;
        } else {
          parse_inline_block(block, CompiledScript::bk_normal);
          if (error) return;
          break;
        }
      }

      block->codes.push_back(Code(lex->line, CompiledScript::pc_case_end));
      need_semicolon = false;
    } else if (lex->next == tk_alternative) {
      if (!advance()) return;
      parse_parentheses(block);
      if (error) return;
      block->codes.push_back(Code(lex->line, CompiledScript::pc_case_begin));
      while (lex->next == tk_case) {
        if (!advance()) return;

        if (lex->next != tk_open_par) {
          constexpr std::wstring_view diagnostic{L"\"(\" is nessasary.\r\n"
                                                 L"(\"(\"が必要です)"};
          return fail(diagnostic, lex->line);
        }
        block->codes.push_back(Code(lex->line, CompiledScript::pc_case_begin));
        do {
          if (!advance()) return;

          block->codes.push_back(Code(lex->line, CompiledScript::pc_dup));
          parse_expression(block);
          if (error) return;
          write_operation(block, Operation{"compare"}, 2);
          if (error) return;
          block->codes.push_back(Code(lex->line, CompiledScript::pc_compare_e));
          block->codes.push_back(Code(lex->line, CompiledScript::pc_dup));
          block->codes.push_back(Code(lex->line, CompiledScript::pc_case_if));
          block->codes.push_back(Code(lex->line, CompiledScript::pc_pop));

        } while (lex->next == tk_comma);
        block->codes.push_back(
          Code(lex->line, CompiledScript::pc_push_value, ScriptValue(engine->get_boolean_type(), false))
        );
        block->codes.push_back(Code(lex->line, CompiledScript::pc_case_end));
        if (lex->next != tk_close_par) {
          constexpr std::wstring_view diagnostic{L"\")\" is nessasary.\r\n"
                                                 L"(\")\"が必要です)"};
          return fail(diagnostic, lex->line);
        }
        if (!advance()) return;

        block->codes.push_back(Code(lex->line, CompiledScript::pc_case_if_not));
        block->codes.push_back(Code(lex->line, CompiledScript::pc_pop));
        parse_inline_block(block, CompiledScript::bk_normal);
        if (error) return;
        block->codes.push_back(Code(lex->line, CompiledScript::pc_case_next));
      }
      if (lex->next == tk_others) {
        if (!advance()) return;
        block->codes.push_back(Code(lex->line, CompiledScript::pc_pop));
        parse_inline_block(block, CompiledScript::bk_normal);
        if (error) return;
      } else {
        block->codes.push_back(Code(lex->line, CompiledScript::pc_pop));
      }
      block->codes.push_back(Code(lex->line, CompiledScript::pc_case_end));
      need_semicolon = false;
    } else if (lex->next == tk_break) {
      auto enclosing = std::ranges::find_if(frame | std::views::reverse, [](auto const& item) {
        return item.kind != CompiledScript::bk_normal;
      });
      // Classic Script.cpp resolves break on the executing call chain.
      // ph3sx Parser::scan_final rejects an unlinked loop jump instead.
      if (lex->syntax.typed_declarations && (enclosing == frame.rend() || enclosing->kind != CompiledScript::bk_loop))
        return fail(L"break outside loop", lex->line);
      if (!advance()) return;
      block->codes.push_back(Code(lex->line, CompiledScript::pc_break_loop));
    } else if (lex->next == tk_return) {
      if (!advance()) return;
      switch (lex->next) {
      case tk_end      :
      case tk_invalid  :
      case tk_semicolon:
      case tk_close_cur: break;
      default:
        parse_expression(block);
        if (error) return;
        Symbol* s = search_result();
        if (s == nullptr) {
          constexpr std::wstring_view diagnostic{L"\"return\" can call in function only.\r\n"
                                                 L"(ここはfunctionの中ではありません)"};
          return fail(diagnostic, lex->line);
        }

        convert(block, s->declaration);
        block->codes.push_back(Code(
          lex->line, CompiledScript::pc_assign, Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)}
        ));
      }
      block->codes.push_back(Code(lex->line, CompiledScript::pc_break_routine));
    } else if (lex->next == tk_yield) {
      if (!advance()) return;
      block->codes.push_back(Code(lex->line, CompiledScript::pc_yield));
    } else if (lex->syntax.typed_declarations && routines.contains(lex->index)) {
      bool const event  = lex->next == tk_at;
      auto*      target = routines.at(lex->index);
      auto       sig    = signature(*lex);
      if (error) return;
      if (event && target->level > 1) return fail(L"Events must be declared at top level", lex->line);
      if (event) events[target->name] = target;
      if (target->level > 1) target->lexical_parent = block;
      parse_block(target, &sig.args, target->kind == CompiledScript::bk_function);
      if (error) return;
      need_semicolon = false;
    } else if (lex->next == tk_at || lex->next == tk_sub || lex->next == tk_function || lex->next == tk_task) {
      bool is_event = lex->next == tk_at;

      if (!advance()) return;
      if (lex->next != tk_word) {
        constexpr std::wstring_view diagnostic{L"Symbol name is nessasary.\r\n"
                                               L"(識別子が必要です)"};
        return fail(diagnostic, lex->line);
      }

      Symbol* s = search(lex->word);
      if (!s || !s->sub) return fail(L"Invalid routine declaration", lex->line);

      if (is_event) {
        if (s->sub->level > 1) {
          constexpr std::wstring_view diagnostic{L"\"@\" cannot use in inner function and task.\r\n"
                                                 L"(イベントを深い階層に記述することはできません)"};
          return fail(diagnostic, lex->line);
        }
        events[s->sub->name] = s->sub;
      }

      if (!advance()) return;

      std::vector<SymbolId> args;
      if (s->sub->kind != CompiledScript::bk_sub) {
        if (lex->next == tk_open_par) {
          if (!advance()) return;
          while (lex->next == tk_word || lex->next == tk_let || lex->next == tk_real_keyword) {
            if (lex->next == tk_let || lex->next == tk_real_keyword) {
              if (!advance()) return;
              if (lex->next != tk_word) {
                constexpr std::wstring_view diagnostic{L"Function parameter is nessasary.\r\n"
                                                       L"(仮引数が必要です)"};
                return fail(diagnostic, lex->line);
              }
            }
            args.push_back(lex->word);
            if (!advance()) return;
            if (lex->next != tk_comma) break;
            if (!advance()) return;
          }
          if (lex->next != tk_close_par) {
            constexpr std::wstring_view diagnostic{L"\")\" is nessasary.\r\n"
                                                   L"(\")\"が必要です)"};
            return fail(diagnostic, lex->line);
          }
          if (!advance()) return;
        }
      } else {
        // 互換性のため空の括弧だけ許す
        if (lex->next == tk_open_par) {
          if (!advance()) return;
          if (lex->next != tk_close_par) {
            constexpr std::wstring_view diagnostic{L"\")\" is nessasary.\r\n"
                                                   L"(\")\"が必要…というか\"(\"要らんです)"};
            return fail(diagnostic, lex->line);
          }
          if (!advance()) return;
        }
      }
      if (s->sub->level > 1) s->sub->lexical_parent = block;
      parse_block(s->sub, &args, s->sub->kind == CompiledScript::bk_function);
      if (error) return;
      need_semicolon = false;
    }

    if (error) return;
    // セミコロンが無いと継続しない
    if (need_semicolon && lex->next != tk_semicolon) break;

    if (lex->next == tk_semicolon) {
      if (!advance()) return;
    }
    if (single) break;
  }
}

auto Parser::parse_inline_block(CompiledScript::Block* block, CompiledScript::BlockKind kind) -> void {
  CompiledScript::Block* b = engine->new_block(static_cast<int>(block->level) + 1, kind);
  parse_block(b, nullptr, false);
  if (error) return;
  block->codes.push_back(Code(lex->line, CompiledScript::pc_call, b, 0));
}

auto Parser::parse_block(CompiledScript::Block* block, std::vector<SymbolId> const* args, bool adding_result) -> void {
  bool const single = lex->syntax.typed_declarations
                   && lex->next != tk_open_cur
                   && (block->kind == CompiledScript::bk_normal || block->kind == CompiledScript::bk_loop);
  if (!single && lex->next != tk_open_cur) {
    constexpr std::wstring_view diagnostic{L"\"{\" is nessasary.\r\n"
                                           L"(\"{\"が必要です)"};
    return fail(diagnostic, lex->line);
  }
  if (!single && !advance()) return;

  enter(block->kind);
  if (!single) scan_current_scope(static_cast<int>(block->level), args, adding_result);
  else if (args) {
    auto& local = frame.back();
    for (auto const& name: *args)
      local.try_emplace(name, Symbol{static_cast<int>(block->level), nullptr, local.slots++});
  }
  if (error) return;

  if (adding_result && returns.contains(block)) frame.back().find(result_key)->declaration = returns.at(block);
  if (args != nullptr) {
    block->arguments = static_cast<int>(args->size());
    for (unsigned i = 0; i < args->size(); ++i) {
      Symbol* s = search((*args)[i]);
      if (!s || s->sub || s->variable < 0) return fail(L"Invalid parameter", lex->line);
      if (parameters.contains(block)) {
        s->declaration = parameters.at(block).at(i);
        convert(block, s->declaration);
      }
      block->codes.push_back(
        Code(lex->line, CompiledScript::pc_assign, Code::VariableAddress{s->level, static_cast<unsigned>(s->variable)})
      );
    }
  }
  auto start = lex->index;
  parse_statements(block, single);
  if (error) return;
  leave();
  if (single) {
    if (start == lex->index && lex->next != tk_end) fail(L"Expected statement", lex->line);
    return;
  }

  if (lex->next != tk_close_cur) {
    constexpr std::wstring_view diagnostic{L"\"}\" is nessasary.\r\n"
                                           L"(\"}\"が必要です)"};
    return fail(diagnostic, lex->line);
  }
  if (!advance()) return;
}

auto CompiledScript::parse(std::span<char const> source, std::span<NativeFunction const> functions, bool cached)
  -> void {
  NativeLease base{
    Installation::active_ ? &Installation::active_->parser_ : nullptr, dialect_.enabled, functions, cached
  };
  TokenStream stream{
    source,
    dialect_.syntax,
    base,
    dialect_.semantics.legacy_multiline_string_line_offset ? &program.literal_newlines : nullptr,
    cached
  };
  TokenCursor lex{stream};
  Parser      parser(this, &lex, static_cast<int>(functions.size()), functions.data(), cached);
  error_ = parser.error;
  if (error_) {
    error_line_ = parser.error_line;
  } else if (!cached) events = std::move(parser.events);
}
}  // namespace engine::script
