export module dnc.engine.core.parse;
import std;

export namespace engine::parse {
namespace meta = std::meta;

enum class Error : std::uint8_t { none, number, delimiter, string, duplicate };

struct Failure {
  Error       code{};
  std::size_t remaining{};
};

// A branch borrows the same immutable source and owns its error slot.
// Discard a speculative branch on mismatch. Commit only a selected production.
struct Cursor {
  std::string_view rest;
  Failure          failure{};

  explicit constexpr Cursor(std::string_view source) noexcept: rest{source} {}

  [[nodiscard]] constexpr auto branch() const noexcept -> Cursor { return *this; }

  [[nodiscard]] constexpr auto valid() const noexcept -> bool { return failure.code == Error::none; }

  constexpr auto commit(Cursor const& selected) noexcept -> bool {
    if (valid()) *this = selected;
    return valid();
  }

  [[gnu::cold]] constexpr auto reject(Error error) noexcept -> bool {
    if (valid()) failure = {.code = error, .remaining = rest.size()};
    return false;
  }

  constexpr auto trim(std::string_view whitespace) noexcept -> void {
    while (!rest.empty() && whitespace.contains(rest.front())) rest.remove_prefix(1);
  }

  constexpr auto take(char c) noexcept -> bool {
    if (!rest.starts_with(c)) return false;
    rest.remove_prefix(1);
    return true;
  }

  template<class T>
  auto number(T& value) noexcept -> bool {
    if (rest.empty()) return reject(Error::number);
    auto const [end, ec] = std::from_chars(rest.data(), rest.data() + rest.size(), value);
    if (ec != std::errc{}) return reject(Error::number);
    rest.remove_prefix(static_cast<std::size_t>(end - rest.data()));
    return true;
  }
};

// Validate and optionally consume UTF-8 scalars. The wire format excludes
// overlong encodings, surrogates and code points beyond U+10FFFF.
template<class Emit>
[[nodiscard]] auto utf8(std::string_view text, Emit emit) -> bool {
  for (std::size_t i = 0; i < text.size();) {
    auto const b0 = static_cast<unsigned char>(text[i]);
    if (b0 < 0x80u) {
      emit(static_cast<char32_t>(b0));
      ++i;
      continue;
    }
    char32_t cp{};
    if (b0 >= 0xc2u && b0 <= 0xdfu) {
      if (i + 1 >= text.size()) return false;
      auto const b1 = static_cast<unsigned char>(text[i + 1]);
      if ((b1 & 0xc0u) != 0x80u) return false;
      cp = (char32_t{b0 & 0x1fu} << 6u) | char32_t{b1 & 0x3fu};
      i += 2;
    } else if (b0 >= 0xe0u && b0 <= 0xefu) {
      if (i + 2 >= text.size()) return false;
      auto const b1 = static_cast<unsigned char>(text[i + 1]);
      auto const b2 = static_cast<unsigned char>(text[i + 2]);
      if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u || (b0 == 0xe0u && b1 < 0xa0u) || (b0 == 0xedu && b1 >= 0xa0u))
        return false;
      cp = (char32_t{b0 & 0x0fu} << 12u) | (char32_t{b1 & 0x3fu} << 6u) | char32_t{b2 & 0x3fu};
      i += 3;
    } else if (b0 >= 0xf0u && b0 <= 0xf4u) {
      if (i + 3 >= text.size()) return false;
      auto const b1 = static_cast<unsigned char>(text[i + 1]);
      auto const b2 = static_cast<unsigned char>(text[i + 2]);
      auto const b3 = static_cast<unsigned char>(text[i + 3]);
      if (
        (b1 & 0xc0u) != 0x80u
        || (b2 & 0xc0u) != 0x80u
        || (b3 & 0xc0u) != 0x80u
        || (b0 == 0xf0u && b1 < 0x90u)
        || (b0 == 0xf4u && b1 >= 0x90u)
      )
        return false;
      cp = (char32_t{b0 & 0x07u} << 18u)
         | (char32_t{b1 & 0x3fu} << 12u)
         | (char32_t{b2 & 0x3fu} << 6u)
         | char32_t{b3 & 0x3fu};
      i += 4;
    } else {
      return false;
    }

    emit(cp);
  }
  return true;
}

// Reflect only public wire fields. Splices are consumed at instantiation,
// leaving no meta::info in exported objects, runtime tables or signatures.
template<class Schema, class Visitor>
[[nodiscard]] constexpr auto field(Schema& schema, std::string_view key, Visitor visit) -> bool {
  static constexpr auto members =
    std::define_static_array(meta::nonstatic_data_members_of(^^Schema, meta::access_context::unprivileged()));
  std::size_t index{};
  template for (constexpr auto member: members) {
    constexpr std::string_view name{std::define_static_string(meta::identifier_of(member))};
    if (key == name) {
      visit(schema.[:member:], index);
      return true;
    }
    ++index;
  }
  return false;
}
}  // namespace engine::parse
