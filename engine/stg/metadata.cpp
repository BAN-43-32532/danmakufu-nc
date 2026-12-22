module dnc.engine.stg.metadata;
import std;
import dnc.engine.assets.unicode;
import dnc.engine.core.vfs;
import dnc.engine.core.types;

namespace engine::stg {
namespace {
namespace fs = std::filesystem;
using Word   = std::wstring_view;

constexpr auto digit(wchar_t ch) -> bool { return ch >= L'0' && ch <= L'9'; }

constexpr auto letter(wchar_t ch) -> bool {
  return (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') || ch == L'_' || ch >= 128;
}

constexpr auto newline(wchar_t ch) -> bool { return ch == L'\r' || ch == L'\n'; }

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

    if (got != wanted) fail(L"CheckType error[" + std::wstring(got) + L"]:");
  }

  auto string_value(Word token) const -> std::wstring {
    if (kind != Kind::string) return L"DEFAULT";
    return text::replace_all({token.substr(1, token.size() - 2), L"\\\"", L"\""});
  }

  auto parse_field() -> std::wstring {
    expect(L"[");
    auto item = string_value(next());
    expect(L"]");
    return item;
  }

  auto player_list() -> std::vector<std::wstring> {
    expect(L"[");
    std::vector<std::wstring> players;
    while (error.empty()) {
      auto token = next();
      if (token == L"]") break;
      if (kind == Kind::string) players.emplace_back(string_value(token));
    }
    return players;
  }
};

auto directory(Word path) -> std::wstring {
  auto parts = vfs::split_path(path);
  return std::wstring(parts.drive) + std::wstring(parts.dir);
}

constexpr std::array<Word, 6> types{L"", L"Player", L"Single", L"Plural", L"Stage", L"Package"};

struct Directive {
  Word         name;
  std::wstring ScriptMetadata::* field;
};

constexpr Directive directives[]{
  {        L"ID",          &ScriptMetadata::id},
  {     L"Title",       &ScriptMetadata::title},
  {      L"Text",        &ScriptMetadata::text},
  {    L"System",      &ScriptMetadata::system},
  {L"Background",  &ScriptMetadata::background},
  {       L"BGM",         &ScriptMetadata::bgm},
  {     L"Image",       &ScriptMetadata::image},
  {L"ReplayName", &ScriptMetadata::replay_name}
};
}  // namespace

auto parse_metadata(MetadataSource source) -> std::expected<ScriptMetadata, MetadataError> {
  auto decoded = text::decode_text(source.bytes, text::script_codepage());
  if (!decoded) return std::unexpected(MetadataError{1, L"Invalid text encoding"});
  Scanner        scanner{decoded->text};
  ScriptMetadata data;
  bool           found = !source.require_header;
  if (!found) data.type = ScriptType::single;
  while (scanner.more()) {
    if (scanner.next() != L"#") continue;
    auto key = scanner.next();
    if (key == L"東方弾幕風" || key == L"TouhouDanmakufu") {
      found = true;
      if (scanner.next() != L"[") continue;
      auto name = scanner.next();
      if (scanner.next() != L"]") {
        scanner.fail(L"Invalid script header");
        break;
      }
      auto match = std::ranges::find(types, name);
      if (match != types.end() && match != types.begin()) data.type = static_cast<ScriptType>(match - types.begin());
      else if (!source.require_header) {
        scanner.fail(L"Unknown script type");
        break;
      }
    } else if (key == L"Player") data.players = scanner.player_list();
    else if (auto it = std::ranges::find(directives, key, &Directive::name); it != std::ranges::end(directives))
      data.*(it->field) = scanner.parse_field();
  }
  if (!scanner.error.empty()) {
    auto lines = std::ranges::count(scanner.input.substr(0, scanner.pos), L'\n');
    return std::unexpected(MetadataError{static_cast<std::size_t>(lines) + 1, std::move(scanner.error)});
  }
  if (!found) return std::unexpected(MetadataError{});
  data.path    = source.path;
  data.archive = source.archive;
  if (data.id.empty()) data.id = vfs::split_path(source.path).name;
  if (data.replay_name.empty()) data.replay_name = text::truncate_points(data.id, 8);
  if (data.image.size() > 2 && (data.image.starts_with(L"./") || data.image.starts_with(L".\\")))
    data.image = directory(source.path) + data.image.substr(2);
  return data;
}

auto excluded_extension(Word extension) noexcept -> bool {
  // The original extension table contains "jpg" without a leading dot.
  constexpr Word excluded[]{L".dat", L".mid", L".wav", L".mp3", L".ogg", L".bmp", L".png", L"jpg", L".mqo", L".elem"};
  return std::ranges::contains(excluded, extension);
}

auto scan_metadata(std::wstring const& path, bool require_header) -> std::vector<ScriptMetadata> {
  std::vector<ScriptMetadata>         result;
  constexpr std::string_view          magic = "ArchiveFile";
  std::array<std::byte, magic.size()> header{};
  auto                                file = io::File::reader(path);
  if (!file || !file->read_exact(0, header) || !file->close()) return result;
  auto collect = [&](MetadataSource src) {
    if (auto data = parse_metadata(src)) result.emplace_back(std::move(*data));
  };
  if (std::ranges::equal(header, std::as_bytes(std::span(magic)))) {
    auto entries = vfs::index_archive(path);
    if (!entries) return result;
    std::ranges::stable_sort(*entries, {}, &vfs::Entry::name);
    auto base = directory(path);
    for (auto const& entry: *entries) {
      auto name = base + entry.directory + entry.name;
      if (excluded_extension(vfs::split_path(name).ext) || entry.size > std::numeric_limits<int>::max()) continue;
      std::vector<std::byte> source(entry.size);
      if (entry.read(source)) collect({name, path, source, require_header});
    }
  } else if (!excluded_extension(vfs::split_path(path).ext)) {
    if (auto source = vfs::read_file_bytes(path)) collect({path, {}, *source, require_header});
  }
  return result;
}

auto find_players(std::wstring const& root) -> std::vector<ScriptMetadata> {
  std::vector<ScriptMetadata> result;
  std::error_code             ec;
  auto                        prefix = root;
  if (!prefix.empty() && !prefix.ends_with(L'/') && !prefix.ends_with(L'\\')) prefix += L'/';
  for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
       !ec && it != fs::recursive_directory_iterator{};
       it.increment(ec)) {
    if (it.depth() >= 128) it.disable_recursion_pending();
    std::error_code status;
    if (!it->is_regular_file(status)) continue;
    auto path = prefix + it->path().lexically_relative(root).wstring();
    for (auto& meta: scan_metadata(path, true))
      if (meta.type == ScriptType::player) result.emplace_back(std::move(meta));
  }
  return result;
}

auto player_paths(PlayerPaths source) -> std::vector<std::wstring> {
  std::vector<std::wstring> paths;
  auto                      base = directory(source.script);
  for (auto name: source.names) {
    std::ranges::replace(name, L'\\', L'/');
    if (name.starts_with(L"./")) name.replace(0, 2, base);
    if (vfs::split_path(name).drive.empty()) name.insert(0, source.module);
    paths.emplace_back(std::move(name));
  }
  return paths;
}
}  // namespace engine::stg
