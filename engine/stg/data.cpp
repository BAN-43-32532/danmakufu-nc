module dnc.engine.stg.data;
import std;
import dnc.engine.assets.unicode;

namespace engine::stg {
auto AnimatedEntry::rect_at(int frame) const noexcept -> RectI {
  if (!total_frames) return rect;
  // Woo counts the boundary sample in the earlier frame.
  auto const   phase = static_cast<std::int64_t>(frame) % total_frames;
  std::int64_t elapsed{};
  for (auto const& image: frames) {
    elapsed += image.frame;
    if (elapsed >= phase) return image.rect;
  }
  return rect;
}

namespace {
using Word = std::wstring_view;

constexpr auto digit(wchar_t ch) -> bool { return ch >= L'0' && ch <= L'9'; }

constexpr auto letter(wchar_t ch) -> bool {
  return (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') || ch == L'_' || ch >= 128;
}

constexpr auto newline(wchar_t ch) -> bool { return ch == L'\r' || ch == L'\n'; }

// Rectangle and collision arguments take the signed decimal prefix, even for real tokens.
auto integer(Word value) -> int {
  bool const negative = value.starts_with(L'-');
  if (negative || value.starts_with(L'+')) value.remove_prefix(1);
  constexpr int maximum = std::numeric_limits<int>::max();
  int           magnitude{};
  for (auto c: value) {
    if (!digit(c)) break;
    int d = c - L'0';
    if (magnitude > (maximum - d) / 10) return negative ? std::numeric_limits<int>::min() : maximum;
    magnitude = magnitude * 10 + d;
  }
  return negative ? -magnitude : magnitude;
}

// Keep more significant digits than any binary64 rounding midpoint needs.
// A final sticky digit distinguishes an exact tie from a nonzero tail.
auto decimal(Word token) -> double {
  bool const negative = token.starts_with(L'-');
  if (negative || token.starts_with(L'+')) token.remove_prefix(1);
  constexpr std::size_t            precision = 800;
  std::array<char, precision + 32> ascii;
  std::size_t                      count{};
  std::int64_t                     scale{};
  bool                             fraction{}, sticky{};
  for (; !token.empty(); token.remove_prefix(1)) {
    auto c = token.front();
    if (c == L'.') {
      fraction = true;
      continue;
    }
    if (!digit(c)) break;
    if (fraction) --scale;
    if (!count && c == L'0') continue;
    if (count < precision) ascii[count++] = static_cast<char>(c);
    else {
      ++scale;
      sticky |= c != L'0';
    }
  }
  if (!count) return negative ? -0. : 0.;
  if (sticky) {
    ascii[count++] = '1';
    --scale;
  }
  if (token.starts_with(L'e') || token.starts_with(L'E')) {
    token.remove_prefix(1);
    bool const minus = token.starts_with(L'-');
    if (minus || token.starts_with(L'+')) token.remove_prefix(1);
    std::int64_t exponent{};
    for (auto c: token) {
      if (!digit(c)) break;
      if (exponent > std::numeric_limits<std::int64_t>::max() / 100) return 0.;
      exponent = exponent * 10 + (c - L'0');
    }
    scale += minus ? -exponent : exponent;
  }
  ascii[count++] = 'e';
  auto   last    = std::to_chars(ascii.data() + count, ascii.data() + ascii.size(), scale);
  double value{};
  if (std::from_chars(ascii.data(), last.ptr, value).ec != std::errc{}) return 0.;
  return negative ? -value : value;
}

struct Scanner {
  Word         input;
  std::size_t  pos{};
  std::wstring error{};
  enum class Kind : std::uint8_t { other, string, integral, real, identifier, line };
  Kind kind{};

  auto peek() const -> wchar_t { return pos < input.size() ? input[pos] : L'\0'; }

  void fail(std::wstring message) {
    if (error.empty()) error = std::move(message);
  }

  auto more() const -> bool { return error.empty() && peek() != 0; }

  void skip() {
    while (more()) {
      if (peek() == L' ' || peek() == L'\t') {
        ++pos;
        continue;
      }
      if (input.substr(pos).starts_with(L"//")) {
        while (peek() && !newline(peek())) ++pos;
      } else if (input.substr(pos).starts_with(L"/*")) {
        auto const end = input.find(L"*/", pos + 2);
        if (end == Word::npos) {
          pos = input.size();
          fail(L"Scanner: End-of-file already reached.");
          return;
        }
        pos = end + 2;
      } else break;
    }
  }

  auto next() -> Word {
    kind = Kind::other;
    if (!more()) {
      fail(L"Scanner::Next: End-of-file already reached.");
      return {};
    }
    skip();
    if (!more()) return {};
    auto const begin = pos;
    auto const ch    = input[pos++];
    if (letter(ch)) {
      kind = Kind::identifier;
      while (letter(peek()) || digit(peek())) ++pos;
    } else if (newline(ch)) {
      kind = Kind::line;
      while (newline(peek())) ++pos;
    } else if (ch == L'"') {
      kind = Kind::string;
      while (peek() && (peek() != L'"' || input[pos - 1] == L'\\')) ++pos;
      if (!peek()) {
        pos = begin;
        fail(L"Scanner::Next: End-of-file already reached. -> " + std::wstring(input.substr(begin)));
        return {};
      }
      ++pos;
    } else if (digit(ch) || ((ch == L'+' || ch == L'-') && digit(peek()))) {
      kind = Kind::integral;
      while (digit(peek())) ++pos;
      if (peek() == L'.') {
        kind = Kind::real;
        ++pos;
        while (digit(peek())) ++pos;
      }
      if (peek() == L'E' || peek() == L'e') {
        kind = Kind::real;
        ++pos;
        while (digit(peek()) || peek() == L'-') ++pos;
      }
    }
    return input.substr(begin, pos - begin);
  }

  void expect(Word wanted) {
    auto got = next();
    if (wanted == L"{" && kind == Kind::line) got = next();
    if (got != wanted) fail(L"CheckType error[" + std::wstring(got) + L"]:");
  }

  auto number(Word token) -> double {
    if (kind != Kind::integral && kind != Kind::real) fail(L"Token::GetReal: Incorrect token type");
    return decimal(token);
  }

  auto scalar() -> int {
    expect(L"=");
    auto const val = next();
    if (kind != Kind::integral) fail(L"Token::GetInterger: Incorrect token type");
    return integer(val);
  }

  struct Arguments {
    std::array<int, 5> values{};
    std::size_t        count{};

    auto rect(std::size_t i = 0) const -> RectI { return {values[i], values[i + 1], values[i + 2], values[i + 3]}; }
  };

  auto args(std::size_t minimum = 0) -> Arguments {
    Arguments result;
    expect(L"=");
    auto const value = next();
    if (value != L"(") {
      result.values[0] = integer(value);
      result.count     = 1;
    } else {
      while (error.empty()) {
        auto token = next();
        if (token == L")") break;
        if (token == L",") continue;
        if (result.count < result.values.size()) result.values[result.count] = integer(token);
        ++result.count;
      }
    }
    if (result.count < minimum) fail(L"Invalid argument count");
    return result;
  }

  auto color() -> std::uint32_t {
    auto const v = args(3).values;
    return 0xff000000u
         | ((static_cast<unsigned>(v[0]) & 255u) << 16u)
         | ((static_cast<unsigned>(v[1]) & 255u) << 8u)
         | (static_cast<unsigned>(v[2]) & 255u);
  }

  void animation(AnimatedEntry& entry) {
    expect(L"{");
    while (error.empty()) {
      auto const key = next();
      if (key == L"}") break;
      if (key != L"animation_data") continue;
      auto const row = args();
      if (row.count != 5) continue;
      auto const duration = row.values[0];
      auto const total    = static_cast<std::int64_t>(entry.total_frames) + duration;
      if (!std::in_range<int>(total)) {
        fail(L"Invalid animation duration");
        return;
      }
      entry.total_frames = static_cast<int>(total);
      entry.frames.push_back({row.rect(1), duration});
    }
  }

  auto blend(bool shot, int fallback) -> int {
    expect(L"=");
    auto const mode = next();
    if (mode == L"ADD" || mode == L"ADD_RGB") return 2;
    if (mode == L"ADD_ARGB") return 3;
    if (!shot) return fallback;
    if (mode == L"MULTIPLY") return 4;
    if (mode == L"SUBTRACT") return 5;
    if (mode == L"INV_DESTRGB") return 7;
    return 1;
  }

  void shot_field(Word key, ShotDataEntry& entry) {
    if (key == L"delay_color") entry.delay_color = color();
    else if (key == L"delay_rect") entry.delay_rect = args(4).rect();
    else if (key == L"delay_render") entry.delay_render_blend = blend(true, 1);
    else if (key == L"fixed_angle") {
      expect(L"=");
      entry.fixed_angle = next() == L"true";
    } else if (key == L"collision") {
      auto const row    = args();
      auto&      circle = entry.collisions.emplace_back();
      if (row.count == 1 || row.count == 3) circle.radius = static_cast<float>(row.values[0]);
      if (row.count == 3) {
        circle.dx = static_cast<float>(row.values[1]);
        circle.dy = static_cast<float>(row.values[2]);
      }
    } else if (key == L"angular_velocity") {
      expect(L"=");
      auto const value = next();
      if (value == L"rand") {
        expect(L"(");
        entry.angular_velocity_rand_min = number(next());
        expect(L",");
        entry.angular_velocity_rand_max = number(next());
        expect(L")");
      } else {
        entry.angular_velocity          = number(value);
        entry.angular_velocity_rand_min = entry.angular_velocity_rand_max = entry.angular_velocity;
      }
    }
  }

  template<class Entry>
  auto block(Entry& entry) -> int {
    constexpr bool shot = std::same_as<Entry, ShotDataEntry>;
    int            id   = -1;
    expect(L"{");
    while (error.empty()) {
      auto const key = next();
      if (key == L"}") break;
      if (key == L"id") id = scalar();
      else if (key == L"rect") entry.rect = args(4).rect();
      else if (key == L"alpha") {
        entry.alpha        = scalar();
        entry.is_alpha_set = true;
      } else if (key == L"render") entry.render_blend = blend(shot, entry.render_blend);
      else if (key == L"AnimationData") animation(entry);
      else if constexpr (shot) shot_field(key, entry);
      else if (key == L"type") entry.type_item = scalar();
      else if (key == L"out") entry.out_rect = args(4).rect();
    }
    if constexpr (shot) {
      if (entry.collisions.empty()) {
        auto r = entry.rect;
        auto w = std::abs(static_cast<std::int64_t>(r.right) - r.left);
        auto h = std::abs(static_cast<std::int64_t>(r.bottom) - r.top);
        entry.collisions.push_back({static_cast<double>(std::max<std::int64_t>(3, std::min(w, h) / 3 - 3))});
      }
    } else if (entry.type_item < 0) entry.type_item = id;
    return id;
  }
};

template<class Entry>
auto parse(std::span<char const> bytes, Word source_path, DataTable<Entry>& out, ResolveTexture resolve)
  -> ParseResult {
  constexpr bool shot = std::same_as<Entry, ShotDataEntry>;
  out.updated.clear();
  out.error_line = 1;
  auto decoded   = text::decode_text(std::as_bytes(bytes), text::script_codepage());
  if (!decoded) return std::unexpected(L"Invalid text encoding");
  Scanner                      scan{decoded->text};
  auto                         defaults = out.defaults;
  std::wstring                 image;
  RectI                        delay{-1, -1, -1, -1};
  std::map<std::size_t, Entry> pending;
  while (scan.more()) {
    auto const key = scan.next();
    if (scan.kind != Scanner::Kind::identifier) continue;
    if (key == (shot ? L"ShotData" : L"ItemData")) {
      auto entry = defaults;
      int  id    = scan.block(entry);
      if (id >= 0) pending.insert_or_assign(static_cast<std::size_t>(id), std::move(entry));
    } else if (key == (shot ? L"shot_image" : L"item_image")) {
      scan.expect(L"=");
      auto const token = scan.next();
      if (scan.kind != Scanner::Kind::string || token.size() < 2) scan.fail(L"Token::GetString: Incorrect token type");
      else image = text::replace_all({token.substr(1, token.size() - 2), L"\\\"", L"\""});
    } else if constexpr (shot) {
      if (key == L"delay_color") defaults.delay_color = scan.color();
      else if (key == L"delay_rect") delay = scan.args(4).rect();
    }
    // The top-level reader consumes the separator after each identifier.
    if (scan.more()) scan.next();
  }
  out.error_line += static_cast<int>(std::ranges::count(scan.input.substr(0, scan.pos), L'\n'));
  if (!scan.error.empty()) return std::unexpected(std::move(scan.error));
  if (image.empty()) return std::unexpected(shot ? L"Shot texture must be set." : L"Item texture must be set.");
  auto const directory = source_path.substr(0, source_path.find_last_of(L"/\\") + 1);
  // Only expand a leading relative marker. Replacing all would corrupt nested segments.
  auto       path      = (image.starts_with(L"./") || image.starts_with(L".\\"))
                           ? std::wstring(directory).append(image.substr(2))
                           : image;
  int const  index     = resolve(path);
  if (index < 0)
    return std::unexpected(
      shot ? L"Failed to load the specified shot texture." : L"Failed to load the specified item texture."
    );
  auto texture = static_cast<std::size_t>(index);
  if (out.textures.size() <= texture) out.textures.resize(texture + 1);
  out.textures[texture] = std::move(path);
  out.defaults          = std::move(defaults);
  if (!pending.empty() && out.entries.size() <= pending.rbegin()->first)
    out.entries.resize(pending.rbegin()->first + 1);
  for (auto& [id, entry]: pending) {
    if constexpr (shot)
      if (entry.delay_rect.left < 0) entry.delay_rect = delay;
    entry.texture_index = index;
    // Avoid the duplicate make_shared tag emitted by MinGW for named modules and the logging TU.
    out.entries[id]     = std::make_unique<Entry const>(std::move(entry));
    out.updated.push_back(id);
  }
  return {};
}
}  // namespace

auto parse_shot_data(std::span<char const> bytes, Word path, ShotDataTable& out, ResolveTexture resolve)
  -> ParseResult {
  return parse(bytes, path, out, resolve);
}

auto parse_item_data(std::span<char const> bytes, Word path, ItemDataTable& out, ResolveTexture resolve)
  -> ParseResult {
  return parse(bytes, path, out, resolve);
}
}  // namespace engine::stg
