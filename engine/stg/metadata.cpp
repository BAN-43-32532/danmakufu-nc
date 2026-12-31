module dnc.engine.stg.metadata;
import std;
import dnc.engine.core.directory;
import dnc.engine.asset.unicode;
import dnc.engine.core.vfs;
import dnc.engine.core.type;

namespace engine::stg {
namespace {
using Word = std::string_view;

constexpr auto digit(char ch) -> bool { return ch >= '0' && ch <= '9'; }

constexpr auto letter(char ch) -> bool {
  return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_' || static_cast<unsigned char>(ch) >= 128;
}

constexpr auto newline(char ch) -> bool { return ch == '\r' || ch == '\n'; }

struct Scanner {
  Word        input;
  std::size_t pos{};
  std::string error{};
  enum class Kind : std::uint8_t { other, string, integral, real, identifier, line };
  Kind kind{};

  auto peek() const -> char { return pos < input.size() ? input[pos] : '\0'; }

  auto fail(std::string message) -> void {
    if (error.empty()) error = std::move(message);
  }

  auto more() const -> bool { return error.empty() && peek() != 0; }

  auto skip() -> void {
    while (more()) {
      if (peek() == ' ' || peek() == '\t') {
        ++pos;
        continue;
      }
      if (input.substr(pos).starts_with("//")) {
        while (peek() && !newline(peek())) ++pos;
      } else if (input.substr(pos).starts_with("/*")) {
        auto const end = input.find("*/", pos + 2);
        if (end == Word::npos) {
          pos = input.size();
          fail("Scanner: End-of-file already reached.");
          return;
        }
        pos = end + 2;
      } else break;
    }
  }

  auto next() -> Word {
    kind = Kind::other;
    if (!more()) {
      fail("Scanner::Next: End-of-file already reached.");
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
    } else if (ch == '"') {
      kind = Kind::string;
      while (peek() && (peek() != '"' || input[pos - 1] == '\\')) ++pos;
      if (!peek()) {
        pos = begin;
        fail("Scanner::Next: End-of-file already reached. -> " + std::string(input.substr(begin)));
        return {};
      }
      ++pos;
    } else if (digit(ch) || ((ch == '+' || ch == '-') && digit(peek()))) {
      kind = Kind::integral;
      while (digit(peek())) ++pos;
      if (peek() == '.') {
        kind = Kind::real;
        ++pos;
        while (digit(peek())) ++pos;
      }
      if (peek() == 'E' || peek() == 'e') {
        kind = Kind::real;
        ++pos;
        while (digit(peek()) || peek() == '-') ++pos;
      }
    }
    return input.substr(begin, pos - begin);
  }

  auto expect(Word wanted) -> void {
    auto got = next();

    if (got != wanted) fail("CheckType error[" + std::string(got) + "]:");
  }

  auto string_value(Word token) const -> std::string {
    if (kind != Kind::string) return "DEFAULT";
    std::string result;
    token = token.substr(1, token.size() - 2);
    while (!token.empty()) {
      if (token.starts_with("\\\"")) token.remove_prefix(1);
      result += token.front();
      token.remove_prefix(1);
    }
    return result;
  }

  auto parse_field() -> std::string {
    expect("[");
    auto item = string_value(next());
    expect("]");
    return item;
  }

  auto player_list() -> std::vector<std::string> {
    expect("[");
    std::vector<std::string> players;
    while (error.empty()) {
      auto token = next();
      if (token == "]") break;
      if (kind == Kind::string) players.emplace_back(string_value(token));
    }
    return players;
  }
};

auto directory(Word path) -> std::string {
  auto parts = vfs::split_path(path);
  return std::string{parts.drive} + std::string{parts.dir};
}

constexpr std::array<Word, 6> types{"", "Player", "Single", "Plural", "Stage", "Package"};

struct Directive {
  Word        name;
  std::string ScriptMetadata::* field;
};

constexpr auto directives = std::to_array<Directive>({
  {        "ID",          &ScriptMetadata::id},
  {     "Title",       &ScriptMetadata::title},
  {      "Text",        &ScriptMetadata::text},
  {    "System",      &ScriptMetadata::system},
  {"Background",  &ScriptMetadata::background},
  {       "BGM",         &ScriptMetadata::bgm},
  {     "Image",       &ScriptMetadata::image},
  {"ReplayName", &ScriptMetadata::replay_name}
});
}  // namespace

auto parse_metadata(MetadataSource source) -> std::expected<ScriptMetadata, MetadataError> {
  auto decoded = text::decode_script_text(source.bytes);
  if (!decoded) return std::unexpected(MetadataError{1, "Invalid text encoding"});
  auto utf8 = text::to_utf8(decoded->text);
  if (!utf8) return std::unexpected(MetadataError{1, "Invalid script text"});
  Scanner        scanner{.input = *utf8};
  ScriptMetadata data;
  bool           found = !source.require_header;
  if (!found) data.type = ScriptType::single;
  while (scanner.more()) {
    if (scanner.next() != "#") continue;
    auto       key           = scanner.next();
    // GBK translations can retain the original CP932 bytes of the directive.
    // Recognize that spelling only for ANSI input, never reinterpret string values.
    auto const legacy_header = decoded->encoding == text::Encoding::cp936 && key == "搶曽抏枊晽";
    if (key == "東方弾幕風" || key == "TouhouDanmakufu" || legacy_header) {
      found = true;
      if (scanner.next() != "[") continue;
      auto name = scanner.next();
      if (scanner.next() != "]") {
        scanner.fail("Invalid script header");
        break;
      }
      auto match = std::ranges::find(types, name);
      if (match != types.end() && match != types.begin()) data.type = static_cast<ScriptType>(match - types.begin());
      else if (!source.require_header) {
        scanner.fail("Unknown script type");
        break;
      }
    } else if (key == "Player") data.players = scanner.player_list();
    else if (key == "BGM" && source.extended) continue;
    else if (auto it = std::ranges::find(directives, key, &Directive::name); it != std::ranges::end(directives))
      data.*(it->field) = scanner.parse_field();
  }
  if (!scanner.error.empty()) {
    auto lines = std::ranges::count(scanner.input.substr(0, scanner.pos), '\n');
    return std::unexpected(MetadataError{static_cast<std::size_t>(lines) + 1, std::move(scanner.error)});
  }
  if (!found || (source.extended && data.title.empty())) return std::unexpected(MetadataError{});
  data.path    = source.path;
  data.archive = source.archive;
  if (data.id.empty()) data.id = vfs::split_path(source.path).name;
  if (!source.extended && data.replay_name.empty()) {
    // The classic limit is eight UTF-16 code units. A split surrogate at
    // the UTF-8 boundary is represented by the replacement character.
    unsigned units{};
    for (char c: data.id) {
      auto const lead = static_cast<unsigned char>(c);
      if ((lead & 0xc0u) != 0x80u) {
        if (units == 8) break;
        units += lead >= 0xf0u ? 2u : 1u;
        if (units > 8) {
          data.replay_name += "\xef\xbf\xbd";
          break;
        }
      }
      data.replay_name += c;
    }
  }
  if (data.image.size() > 2 && (data.image.starts_with("./") || data.image.starts_with(".\\")))
    data.image = directory(source.path) + data.image.substr(2);
  return data;
}

auto excluded_extension(Word extension, bool extended) noexcept -> bool {
  if (extended) {
    constexpr auto extensions =
      std::to_array<Word>({".dat",  ".ttf",  ".otf", ".mid",  ".wav", ".mp3", ".ogg", ".opus",
                           ".flac", ".webp", ".glb", ".gltf", ".dxt", ".bmp", ".jpg", ".jpeg",
                           ".tga",  ".png",  ".ppm", ".dib",  ".hdr", ".pfm", ".mqo", ".elem"});
    return std::ranges::contains(extensions, extension);
  }
  // The original extension table contains "jpg" without a leading dot.
  constexpr auto excluded = std::to_array<Word>(
    {".dat",
     ".mid",
     ".wav",
     ".mp3",
     ".ogg",
     ".opus",
     ".flac",
     ".webp",
     ".glb",
     ".gltf",
     ".bmp",
     ".png",
     "jpg",
     ".mqo",
     ".elem"}
  );
  return std::ranges::contains(excluded, extension);
}

auto scan_metadata(std::string const& path, bool require_header, bool extended) -> std::vector<ScriptMetadata> {
  std::vector<ScriptMetadata>         result;
  constexpr std::string_view          magic = "ArchiveFile";
  std::array<std::byte, magic.size()> header{};
  auto                                file = io::File::reader(io::native_path(path));
  if (!file || !file->read_exact(0, header) || !file->close()) return result;
  auto collect = [&](MetadataSource src) {
    src.extended = extended;
    if (auto data = parse_metadata(src)) result.emplace_back(std::move(*data));
  };
  if (std::ranges::equal(header, std::as_bytes(std::span(magic)))) {
    auto entries = vfs::index_archive(path);
    if (!entries) return result;
    std::ranges::stable_sort(*entries, {}, &vfs::Entry::name);
    auto base = directory(path);
    for (auto const& entry: *entries) {
      auto name = base + entry.directory + entry.name;
      if (excluded_extension(vfs::split_path(name).ext, extended) || entry.size > std::numeric_limits<int>::max())
        continue;
      if (!std::in_range<std::size_t>(entry.size)) return {};
      std::vector<std::byte> source(static_cast<std::size_t>(entry.size));
      if (entry.read(source)) collect({name, path, source, require_header});
    }
  } else if (!excluded_extension(vfs::split_path(path).ext, extended)) {
    if (auto source = vfs::read_file_bytes(path)) collect({path, {}, *source, require_header});
  }
  return result;
}

auto find_players(std::string const& root, bool extended) -> std::vector<ScriptMetadata> {
  std::vector<ScriptMetadata> result;
  auto                        visit = [&](this auto&& self, std::string prefix, unsigned depth) -> void {
    auto entries = io::list_directory(prefix);
    if (!entries) return;
    if (!prefix.ends_with('/') && !prefix.ends_with('\\')) prefix += '/';
    for (auto const& entry: *entries) {
      if (entry.is_reparse_point) continue;
      auto path = prefix + entry.name;
      if (entry.is_directory) {
        if (depth < 128) self(std::move(path), depth + 1);
        continue;
      }
      if (!entry.is_regular_file) continue;
      for (auto& meta: scan_metadata(path, true, extended))
        if (meta.type == ScriptType::player) result.emplace_back(std::move(meta));
    }
  };
  visit(root, 0);
  return result;
}

auto player_paths(PlayerPaths source) -> std::vector<std::string> {
  std::vector<std::string> paths;
  auto                     base = directory(source.script);
  for (auto name: source.names) {
    std::ranges::replace(name, '\\', '/');
    if (name.starts_with("./")) name.replace(0, 2, base);
    if (vfs::split_path(name).drive.empty() && !name.starts_with('/')) name.insert(0, source.module);
    paths.emplace_back(std::move(name));
  }
  return paths;
}
}  // namespace engine::stg
