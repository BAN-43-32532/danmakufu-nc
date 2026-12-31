module dnc.engine.script.host;
import std;
import dnc.engine.asset.unicode;
import dnc.engine.script;
import dnc.engine.script.dialect;

namespace engine::script {
auto LineMap::add(std::wstring path, int line_add, int line_count) -> bool {
  constexpr auto limit = std::numeric_limits<int>::max();
  if (line_add < 1 || line_count < 1 || line_add > limit - (line_count - 1)) return false;
  Entry replacement{line_add, line_add + (line_count - 1), 1, line_count, std::move(path)};
  if (entries_.empty()) {
    root_ = replacement.path;
    entries_.push_back(std::move(replacement));
    return true;
  }
  auto it = std::ranges::lower_bound(entries_, line_add, {}, &Entry::line_end);
  if (it == entries_.end() || it->line_start > line_add || entries_.back().line_end > limit - (line_count - 1))
    return false;
  auto const old      = *it;
  auto const original = old.line_start_original + (line_add - old.line_start);
  *it                 = std::move(replacement);
  for (auto& row: std::span(it + 1, entries_.end())) {
    row.line_start += line_count - 1;
    row.line_end   += line_count - 1;
  }
  if (line_add < old.line_end) {
    auto const index = it - entries_.begin();
    entries_.insert(
      it + 1,
      Entry{line_add + line_count, old.line_end + (line_count - 1), original + 1, old.line_end_original, old.path}
    );
    it = entries_.begin() + index;
  }
  if (old.line_start < line_add)
    entries_.insert(it, Entry{old.line_start, line_add - 1, old.line_start_original, original - 1, old.path});
  return true;
}

auto LineMap::find(int line) const noexcept -> Entry const* {
  if (entries_.empty()) return nullptr;
  auto const it = std::ranges::lower_bound(entries_, line, {}, &Entry::line_end);
  return it == entries_.end() || it->line_start > line ? &entries_.back() : &*it;
}

auto LineMap::lookup(int line) const -> Entry {
  auto const* row = find(line);
  return row ? *row : Entry{};
}

auto LineMap::path_at(int line) const noexcept -> std::wstring_view {
  auto const* row = find(line);
  return row ? std::wstring_view(row->path) : std::wstring_view{};
}

namespace {
auto hash_include(std::uint64_t seed, std::wstring const& path, IncludeInput const& file) -> std::uint64_t {
  auto const h = fingerprint(std::as_bytes(std::span(path)), seed);
  return fingerprint(std::as_bytes(std::span(&file.digest, 1)), h ^ file.size);
}

auto encode(std::wstring_view text) -> std::vector<char> {
  std::vector<char> bytes(2 + engine::text::utf16_unit_count(text) * 2);
  bytes[0] = static_cast<char>(0xff);
  bytes[1] = static_cast<char>(0xfe);
  if constexpr (sizeof(wchar_t) == 2) {
    std::ranges::copy(std::as_bytes(std::span{text}), std::as_writable_bytes(std::span{bytes}).subspan(2).begin());
  } else {
    auto const units = engine::text::utf16_units(text);
    std::ranges::copy(std::as_bytes(std::span{units}), std::as_writable_bytes(std::span{bytes}).subspan(2).begin());
  }
  return bytes;
}

// The callback contract is BOM-prefixed UTF-16LE. Keep the expanded source
// in its final wire representation and index it in code units. Never alias a
// char allocation as wchar_t (which is 32 bits on Linux).
constexpr auto unit_bytes = sizeof(char16_t);

auto unit_at(std::span<char const> bytes, std::size_t i) noexcept -> wchar_t {
  auto const offset = i * unit_bytes;
  auto const lo     = static_cast<unsigned char>(bytes[offset]);
  auto const hi     = static_cast<unsigned char>(bytes[offset + 1]);
  return static_cast<wchar_t>(lo | (static_cast<unsigned>(hi) << 8u));
}

auto valid_le(std::span<char const> bytes) noexcept -> bool {
  if (bytes.size() % unit_bytes || bytes.size() < unit_bytes || unit_at(bytes, 0) != 0xfeff) return false;
  for (std::size_t i = 1; i < bytes.size() / unit_bytes; ++i) {
    auto const high = unit_at(bytes, i);
    if (high < 0xd800 || high >= 0xe000) continue;
    if (high >= 0xdc00 || ++i == bytes.size() / unit_bytes) return false;
    auto const low = unit_at(bytes, i);
    if (low < 0xdc00 || low >= 0xe000) return false;
  }
  return true;
}

auto splice(std::vector<char>& bytes, std::size_t start, std::size_t end, std::span<char const> replacement) -> void {
  // Account for the BOM outside the scanner view. Move the suffix once.
  auto const first = (start + 1) * unit_bytes;
  auto const after = (end + 1) * unit_bytes;
  auto const next  = first + replacement.size();
  auto const size  = bytes.size();
  auto const total = size - after + next;
  if (next > after) {
    bytes.resize(total);
    std::ranges::move_backward(std::span{bytes}.subspan(after, size - after), bytes.end());
  } else if (next < after) {
    std::ranges::move(std::span{bytes}.subspan(after), bytes.data() + next);
    bytes.resize(total);
  }
  std::ranges::copy(replacement, bytes.data() + first);
}

auto count_lines(std::span<char const> bytes) -> int {
  int lines = 1;
  for (std::size_t i = 2; i + 1 < bytes.size(); i += 2) lines += bytes[i] == '\n' && bytes[i + 1] == 0;
  return lines;
}

// Woo counted BOM-stripped UTF-16 bytes with its Shift-JIS scanner.
auto legacy_count_lines_utf16_as_cp932(std::span<char const> normalized) noexcept -> int {
  int lines{1};
  for (std::size_t i{2}; i < normalized.size();) {
    auto const b = static_cast<unsigned char>(normalized[i]);
    lines       += b == 0x0a;
    i           += (b >= 0x81 && b <= 0x9f) || (b >= 0xe0 && b <= 0xfc) ? 2 : 1;
  }
  return lines;
}

// Only restart on a newline reached outside a string or block comment.
struct Scanner {
  std::span<char> text;
  std::size_t     cursor{};
  int             line{1};

  explicit Scanner(std::vector<char>& body, std::size_t start = 0, int row = 1):
    text{std::span{body}.subspan(unit_bytes)}, cursor{start}, line{row} {}

  auto peek(std::size_t offset = 0) const noexcept -> wchar_t {
    return cursor + offset < text.size() / unit_bytes ? unit_at(text, cursor + offset) : 0;
  }

  auto slice(std::size_t first, std::size_t count = std::dynamic_extent) const -> std::wstring {
    auto bytes = std::as_bytes(text).subspan(first * unit_bytes);
    if (count != std::dynamic_extent) bytes = bytes.first(count * unit_bytes);
    return engine::text::read_utf16(bytes);
  }

  auto starts_with(std::wstring_view needle) const noexcept -> bool {
    for (std::size_t i{}; i < needle.size(); ++i)
      if (peek(i) != needle[i]) return false;
    return true;
  }

  auto ordinary() noexcept -> void {
    while (cursor < text.size() / unit_bytes) {
      auto const ch = unit_at(text, cursor);
      if (!ch || ch == '/' || ch == '#' || ch == '\'' || ch == '"' || ch == '\r' || ch == '\n') break;
      ++cursor;
    }
  }

  auto advance() noexcept -> void {
    if (peek() == L'\n') ++line;
    ++cursor;
  }

  auto comment() const noexcept -> bool { return peek() == L'/' && (peek(1) == L'*' || peek(1) == L'/'); }

  auto skip_comment() noexcept -> void {
    if (peek(1) == L'/') {
      skip_line();
      return;
    }
    cursor += 2;
    while (peek() && !(peek() == L'*' && peek(1) == L'/')) advance();
    if (peek()) cursor += 2;
  }

  auto spaces(bool comments) -> void {
    while (true) {
      if (peek() == L' ' || peek() == L'\t') advance();
      else if (comments && comment()) skip_comment();
      else return;
    }
  }

  auto quoted() -> bool {
    ++cursor;
    while (peek()) {
      if (peek() == L'\\' && peek(1)) {
        advance();
        advance();
        continue;
      }
      if (peek() == L'"') {
        ++cursor;
        return true;
      }
      advance();
    }
    return false;
  }

  auto word() -> std::wstring {
    auto const first = cursor;
    while ((peek() >= L'a' && peek() <= L'z')
           || (peek() >= L'A' && peek() <= L'Z')
           || (peek() >= L'0' && peek() <= L'9')
           || peek() == L'_'
           || peek() >= 0x80)
      advance();
    return slice(first, cursor - first);
  }

  auto skip_line() noexcept -> void {
    while (peek() && peek() != L'\r' && peek() != L'\n') advance();
  }
};

// Includes are spliced at the scanner cursor. Share definitions in source order,
// but require each file to balance its own conditionals.
struct Conditionals {
  struct Branch {
    int  line;
    bool parent, selected, alternate{};
  };

  std::set<std::wstring, std::less<>> macros;
  std::vector<Branch>                 branches;
  std::size_t                         excluded{};

  auto active() const noexcept -> bool { return branches.empty() || branches.back().selected; }

  auto consume(Scanner& scan, LineMap const& lines, std::size_t start) -> std::expected<bool, std::wstring> {
    auto       next      = scan;
    auto const directive = next.word();
    bool const enabled   = active();
    if (directive == L"define" || directive == L"ifdef" || directive == L"ifndef") {
      next.spaces(false);
      auto const name = next.word();
      if (name.empty()) return std::unexpected(L"Missing macro name after #" + std::wstring{directive});
      if (directive == L"define") {
        if (enabled) macros.emplace(name);
        next.skip_line();
      } else {
        bool const match = macros.contains(name) == (directive == L"ifdef");
        branches.push_back({.line = scan.line, .parent = enabled, .selected = enabled && match});
      }
    } else if (directive == L"else" || directive == L"endif") {
      if (branches.empty() || lines.path_at(branches.back().line) != lines.path_at(scan.line))
        return std::unexpected(L"Unmatched #" + std::wstring{directive});
      auto& branch = branches.back();
      if (directive == L"else") {
        if (branch.alternate) return std::unexpected(L"Duplicate #else directive");
        branch.alternate = true;
        branch.selected  = branch.parent && !branch.selected;
      } else branches.pop_back();
    } else return false;

    next.spaces(true);
    if (next.peek() && next.peek() != L'\r' && next.peek() != L'\n')
      return std::unexpected(L"Unexpected text after #" + std::wstring{directive});

    auto const first = enabled ? start : excluded;

    for (auto i = first; i < next.cursor; ++i) {
      auto const ch = unit_at(scan.text, i);
      if (ch != '\r' && ch != '\n') {
        scan.text[i * unit_bytes]     = ' ';
        scan.text[i * unit_bytes + 1] = 0;
      }
    }
    excluded = next.cursor;
    scan     = next;
    return true;
  }
};
}  // namespace

auto IncludeExpander::normalize(std::span<char const> bytes) -> std::vector<char> {
  if (valid_le(bytes)) return {bytes.begin(), bytes.end()};
  auto decoded = text::decode_script_text(std::as_bytes(std::span(bytes)));
  if (!decoded) return {};
  return encode(decoded->text);
}

auto IncludeExpander::verify_expansion(
  IncludeCallbacks callbacks,
  std::uint64_t    seed,
  Expansion const& saved,
  int              root_lines
) -> bool {
  auto lines = static_cast<std::uint64_t>(root_lines);
  for (auto const& dep: saved.inputs) {
    if (!dep.line || !dep.count || dep.line > lines || lines + dep.count > std::numeric_limits<int>::max())
      return false;
    lines    += dep.count - 1;
    auto file = callbacks.read(dep.path, dep.size);
    if (!file || file->size != dep.size) return false;
    seed = hash_include(seed, dep.path, *file);
  }
  return saved.digest == seed;
}

auto IncludeExpander::expand(
  IncludeCallbacks      callbacks,
  std::wstring const&   path,
  std::span<char const> source,
  LineMap&              lines,
  Cache                 cache,
  DialectProfile const& profile,
  bool                  force_text,
  bool                  converted_root,
  IncludeScope          scope
) -> std::expected<Expanded, IncludeError> {
  Expanded       out;
  auto const     key            = cache.directory.empty() || path.empty() ? path : callbacks.disk_name(path);
  // Version the decoder policy as well as the resolved ANSI page. Even an
  // explicit CP932 session now reads valid UTF-8 verbatim.
  constexpr auto decoder_policy = std::string_view{"utf8-first/session-ansi-v1"};
  auto const     policy         = fingerprint(std::as_bytes(std::span{decoder_policy}), profile.fingerprint(cache.key));
  out.seed = fingerprint(std::as_bytes(std::span{key}), policy ^ std::to_underlying(text::script_codepage()));
  if (scope != IncludeScope::global && matches(profile.enabled, Dialect::ph3sx))
    out.seed = fingerprint(std::as_bytes(std::span{&scope, 1}), out.seed);
  cache.key                       = out.seed;
  cache.manifest                  = true;
  auto&                  manifest = out.dependencies;
  std::string_view const bytes(source.data(), source.size());
  bool const             le = bytes.starts_with("\xff\xfe") && bytes.size() % 2 == 0;
  bool const narrow = !le && !bytes.starts_with("\xfe\xff") && !bytes.starts_with("\xff\xfe") && !bytes.contains('\0');
  std::vector<char> decoded;
  if (!narrow && !le) {
    decoded = normalize(source);
    if (decoded.empty()) return std::unexpected(IncludeError{L"Invalid text encoding: " + path, 0, {}});
    source = decoded;
  }
  out.root_lines = narrow ? 1 + static_cast<int>(std::ranges::count(source, '\n')) : count_lines(source);
  lines.clear();
  if (!lines.add(path, 1, out.root_lines)) return std::unexpected(IncludeError{L"Invalid root line count", 0, {}});
  if (!force_text && !cache.directory.empty() && !path.empty() && cache.read(manifest)) {
    {
      CacheTimer timer(cache.times, 7);
      out.manifest_hit = verify_expansion(callbacks, out.seed, manifest, out.root_lines);
    }
    if (out.manifest_hit) {
      CacheTimer timer(cache.times, 13);
      for (auto const& dep: manifest.inputs)
        if (!lines.add(dep.path, static_cast<int>(dep.line), static_cast<int>(dep.count)))
          return std::unexpected(IncludeError{L"Invalid include line: " + dep.path, 0, {}});
      return out;
    }
  }
  manifest        = {};
  manifest.digest = out.seed;

  auto& body = out.source;
  if (!decoded.empty()) body = std::move(decoded);
  else body = normalize(source);
  if (body.empty()) return std::unexpected(IncludeError{L"Invalid text encoding: " + path, 0, {}});
  std::set<std::wstring> seen;
  Scanner                scan{body};
  std::size_t            restart{};
  int                    restart_line = 1;
  auto const             error        = [&](int line, std::wstring message) {
    return std::unexpected(IncludeError{std::move(message), line, std::move(body)});
  };
  bool                   utf16_active = le && !converted_root;
  std::optional<LineMap> legacy_lines;
  if (profile.semantics.legacy_utf16_include_line_count) legacy_lines = lines;
  auto const&  syntax = profile.syntax;
  Conditionals conditions{};
  if (matches(profile.enabled, Dialect::ph3sx)) {
    conditions.macros.emplace(L"_DNH_PH3SX_");
    if (scope == IncludeScope::stage) conditions.macros.emplace(L"SCRIPT_STAGE");
    if (scope == IncludeScope::package) conditions.macros.emplace(L"SCRIPT_PACKAGE");
    if (matches(profile.enabled, Dialect::zlabel)) {
      conditions.macros.emplace(L"_DNH_PH3SX_ZLABEL_");
      conditions.macros.emplace(L"_DNH_ZLABEL_");
    }
  }
  while (scan.peek()) {
    auto const start = scan.cursor;
    auto const line  = scan.line;
    if (scan.comment()) {
      if (!syntax.slash_comments) return error(line, L"Slash comments disabled");
      scan.skip_comment();
      continue;
    }
    // A quote in a character literal cannot start a string. Only skip
    // complete literals. The language scanner diagnoses malformed ones.
    if (scan.peek() == L'\'') {
      auto const ch    = scan.peek(1);
      auto const width = ch == L'\\' || (ch >= 0xd800 && ch <= 0xdbff) ? 2u : 1u;
      if (ch && ch != L'\n' && ch != L'\r' && scan.peek(width + 1) == L'\'') {
        for (unsigned i = 0; i < width + 2; ++i) scan.advance();
        continue;
      }
    }
    if (scan.peek() == L'"') {
      if (!conditions.active()) {
        scan.skip_line();
        continue;
      }
      if (!scan.quoted()) return error(line, L"Scanner::Next: End-of-file already reached. -> " + scan.slice(start));
      continue;
    }
    if (scan.peek() != L'#') {
      bool const newline = scan.peek() == L'\n' || scan.peek() == L'\r';
      scan.advance();
      if (!newline) scan.ordinary();
      if (newline) {
        restart      = scan.cursor;
        restart_line = scan.line;
      }
      continue;
    }
    scan.advance();
    scan.spaces(syntax.slash_comments);
    if (matches(profile.enabled, Dialect::ph3sx)) {
      auto const handled = conditions.consume(scan, lines, start);
      if (!handled) return error(line, handled.error());
      if (*handled) continue;
      if (!conditions.active()) {
        scan.skip_line();
        continue;
      }
    }
    if (!scan.starts_with(L"include")) continue;
    scan.cursor  += 7;
    auto const ch = scan.peek();
    if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') || ch == L'_' || (ch >= L'0' && ch <= L'9')) continue;
    if (!syntax.include_directive) return error(line, L"#include disabled");
    scan.spaces(syntax.slash_comments);
    auto const first = scan.cursor;
    if (scan.peek() != L'"') return error(line, L"Invalid #include path");
    if (!scan.quoted()) return error(line, L"Scanner::Next: End-of-file already reached. -> " + scan.slice(first));
    auto const end = scan.cursor;
    scan.spaces(syntax.slash_comments);
    if (scan.peek() != L'\n' && scan.peek() != L'\r' && scan.peek())
      return error(line, L"New line is not found after #include.\r\n(#include後に改行がありません)");
    auto name = scan.slice(first + 1, end - first - 2);
    for (auto pos = name.find(L"\\\""); pos != name.npos; pos = name.find(L"\\\"", pos + 1)) name.erase(pos, 1);
    auto const module_dir = callbacks.module_directory;
    auto const parent     = name.starts_with(L"../") || name.starts_with(L"..\\");
    auto const dot_rel    = name.starts_with(L"./") || name.starts_with(L".\\");
    auto const local      = dot_rel || parent;
    auto const owner      = lines.path_at(line);
    auto       resolve    = [&](std::wstring_view origin, std::wstring_view suffix) {
      auto const   sep    = origin.find_last_of(L"/\\");
      auto const   dir    = origin.substr(0, sep == origin.npos ? 0 : sep + 1);
      bool const   rooted = (dir.size() >= 2 && dir[1] == L':') || dir.starts_with(L'/') || dir.starts_with(L'\\');
      std::wstring base   = rooted ? std::wstring(dir) : std::wstring(module_dir).append(dir);
      return callbacks.canonical(base.append(suffix));
    };
    auto const suffix   = std::wstring_view(name).substr(dot_rel ? 2 : 0);
    auto       resolved = local ? resolve(owner, suffix) : callbacks.canonical(std::wstring(module_dir).append(name));
    std::vector<char> replacement;
    if (!seen.contains(resolved)) {
      auto file    = callbacks.read(resolved, std::nullopt);
      // Older ph3 treated the first parent prefix like "./". Try that
      // spelling only on a missing file, never on an encoding or I/O error.
      auto missing = [&] { return !file && file.error() == ReadError::missing; };
      auto retry   = [&](std::wstring candidate) {
        // Positive dependencies cannot express the absence of a higher priority file.
        out.used_fallback = true;
        cache.directory.clear();
        if (seen.contains(candidate)) return true;
        auto alternate = callbacks.read(candidate, std::nullopt);
        if (alternate || alternate.error() != ReadError::missing) {
          resolved = std::move(candidate);
          file     = std::move(alternate);
        }
        return false;
      };
      bool duplicate = parent && missing() && retry(resolve(owner, suffix.substr(3)));
      if (!duplicate && local && missing() && utf16_active && legacy_lines) {
        auto const legacy_owner = legacy_lines->path_at(line);
        if (!legacy_owner.empty() && legacy_owner != owner) duplicate = retry(resolve(legacy_owner, suffix));
      }
      if (duplicate) {
        splice(body, start, end, {});
        scan = Scanner{body, restart, restart_line};
        continue;
      }
      name = std::move(resolved);
      seen.insert(name);
      if (!file && file.error() == ReadError::missing)
        return error(
          line,
          std::wstring(L"#Include file is not found[")
            .append(name)
            .append(L"].\r\n(#includeで置換するファイル[")
            .append(name)
            .append(L"]が見つかりません)")
        );
      if (!file || file->normalized.size() < 2 || file->normalized.size() % 2)
        return error(line, L"Invalid text encoding: " + name);
      manifest.digest  = hash_include(manifest.digest, name, *file);
      auto const count = count_lines(file->normalized);
      if (!lines.add(name, line, count)) return error(line, L"Invalid include line");
      utf16_active |= file->utf16_source;
      if (legacy_lines) {
        // Replacing the last line of an interval leaves the next line with its parent.
        auto const legacy_count = utf16_active ? legacy_count_lines_utf16_as_cp932(file->normalized) : count;
        if (!legacy_lines->add(name, line, legacy_count)) legacy_lines.reset();
      }
      manifest.inputs.push_back({name, static_cast<unsigned>(line), static_cast<unsigned>(count), file->size});

      if (valid_le(file->normalized)) replacement = std::move(file->normalized);
      else if (auto alternate = text::decode_text(std::as_bytes(std::span{file->normalized})))
        replacement = encode(alternate->text);
    }
    splice(
      body,
      start,
      end,
      replacement.empty() ? std::span<char const>{} : std::span<char const>{replacement}.subspan(unit_bytes)
    );
    scan = Scanner{body, restart, restart_line};
  }
  if (!conditions.branches.empty()) return error(conditions.branches.back().line, L"Missing #endif");
  body.resize(body.size() + unit_bytes);
  if (!cache.directory.empty() && !path.empty() && !manifest.inputs.empty()) {
    CacheTimer timer(cache.times, 14);
    cache.write(manifest);
  }
  return out;
}

namespace {
// The on-disk tags predate Kind. In particular, character precedes boolean.
// Classic tags are four-byte ordinals. Typed records use one-byte flags.
enum class Tag : std::uint8_t { real, character, boolean, array, integer };
constexpr auto typed_tags = std::to_array<std::uint8_t>({2, 4, 8, 16, 1});

struct Decoder {
  bool                       typed{};
  std::span<std::byte const> bytes;

  template<class T>
  auto take() -> T {
    T value{};
    std::ranges::copy(bytes.first(sizeof(T)), std::as_writable_bytes(std::span{&value, 1}).begin());
    bytes = bytes.subspan(sizeof(T));
    return value;
  }

  auto read(unsigned depth, RecordTypes const& types) -> Value {
    if (depth > 128 || bytes.size() < (typed ? 1uz : sizeof(std::int32_t))) return {};
    Tag tag{};
    if (typed) {
      auto const it = std::ranges::find(typed_tags, take<std::uint8_t>());
      if (it == typed_tags.end()) return {};
      tag = static_cast<Tag>(it - typed_tags.begin());
    } else {
      auto const raw = take<std::int32_t>();
      if (raw < 0 || raw > std::to_underlying(Tag::array)) return {};
      tag = static_cast<Tag>(raw);
    }
    if (tag == Tag::integer && bytes.size() >= sizeof(std::int64_t)) return Value{take<std::int64_t>()};
    if (tag == Tag::real && bytes.size() >= sizeof(double)) return Value(take<double>());
    if (tag == Tag::boolean && !bytes.empty()) {
      auto const bit = take<std::uint8_t>();
      if (bit <= 1) return Value(bit != 0);
    }
    if (tag == Tag::character && bytes.size() >= 2) {
      auto const high = take<std::uint16_t>();
      if (!depth && high >= 0xd800 && high <= 0xdbff && bytes.size() == 2) {
        auto const low = take<std::uint16_t>();
        if (low < 0xdc00 || low > 0xdfff) return {};
        return Value(static_cast<char32_t>(0x10000 + (high - 0xd800) * 1024 + low - 0xdc00));
      }
      return Value(static_cast<char32_t>(high));
    }
    if (tag != Tag::array || bytes.size() < 4) return {};
    auto const count = take<std::uint32_t>();
    if (count > bytes.size() / (typed ? 2uz : 5uz)) return {};
    if (!count && typed) return Value::sequence(types.array_type(Value{}));
    Value        array;
    std::wstring units;
    for (std::uint32_t i = 0; i < count; ++i) {
      auto item = read(depth + 1, types);
      if (item.kind() == Kind::empty) return {};
      if (item.kind() == Kind::character) {
        if (array.is_array()) return {};
        units += static_cast<wchar_t>(item.scalar());
      } else {
        if (!units.empty()) return {};
        array.append(types.array_type(item), item);
      }
    }
    return array.is_array() ? std::move(array) : Value::string(types.string_type, units);
  }
};

struct Encoder {
  bool                   typed{};
  std::vector<std::byte> bytes;

  auto put(auto value) -> void {
    auto const data = std::as_bytes(std::span(&value, 1));
    bytes.insert(bytes.end(), data.begin(), data.end());
  }

  // Both record dialects use UTF-16 code units, including separate tags for surrogate pairs in arrays.
  auto characters(std::wstring_view text, bool array) -> void {
    if (array) put(static_cast<std::uint32_t>(engine::text::utf16_unit_count(text)));
    auto const emit = [&](auto const& units) {
      for (auto unit: units) {
        if (array) tag(Tag::character);
        put(unit);
      }
    };
    if constexpr (sizeof(wchar_t) == 2) emit(text);
    else emit(engine::text::utf16_units(text));
  }

  auto tag(Tag kind) -> void {
    if (typed) put(typed_tags[std::to_underlying(kind)]);
    else put(static_cast<std::int32_t>(kind));
  }

  auto write(Value const& item, unsigned depth = 0) -> bool {
    if (depth > 128) return false;
    switch (item.kind()) {
    case Kind::integer:
      if (!typed) return false;
      tag(Tag::integer);
      put(item.integer());
      break;
    case Kind::empty: return false;
    case Kind::real:
      tag(Tag::real);
      put(item.real());
      break;
    case Kind::boolean:
      tag(Tag::boolean);
      put(static_cast<std::uint8_t>(item.scalar()));
      break;
    case Kind::character: {
      tag(Tag::character);
      std::wstring units;
      text::append_point(units, static_cast<char32_t>(item.scalar()));
      characters(units, false);
      break;
    }
    case Kind::array:
      tag(Tag::array);
      if (item.element_kind() == Kind::character) {
        std::wstring units;
        for (auto cp: item.points()) text::append_point(units, cp);
        characters(units, true);
      } else {
        put(static_cast<std::uint32_t>(item.size()));
        for (std::size_t i = 0; i < item.size(); ++i)
          if (!write(item.at(i), depth + 1)) return false;
      }
      break;
    }
    return true;
  }
};
}  // namespace

auto encode_record(Value const& item, bool typed) -> std::vector<std::byte> {
  Encoder encoder{.typed = typed, .bytes = {}};
  if (!encoder.write(item)) return {};
  return std::move(encoder.bytes);
}

auto decode_record(std::span<std::byte const> bytes, RecordTypes types, bool typed) -> Value {
  Decoder decoder{.typed = typed, .bytes = bytes};
  auto    result = decoder.read(0, types);
  if (!decoder.bytes.empty()) return {};
  return result;
}
}  // namespace engine::script
