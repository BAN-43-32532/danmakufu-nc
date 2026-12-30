module dnc.engine.core.directory;
import std;
import dnc.engine.asset.unicode;

namespace engine::io {
auto native_path(std::wstring_view path) -> Path { return native_path(utf8_path(path)); }

auto wide_path(std::string_view path) -> std::wstring { return text::from_utf8(path).value_or(L""); }

auto utf8_path(std::wstring_view path) -> std::string {
  if (path.contains(L'\0')) return {};
  return text::to_utf8(path).value_or("");
}

auto native_path(std::string_view path) -> Path {
  if (path.contains('\0')) return {};
  auto result = std::string{path};
  std::ranges::replace(result, '\\', '/');
  return result;
}

namespace {
namespace fs = std::filesystem;

auto fold_ascii(std::string value) -> std::string {
  for (auto& c: value)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  return value;
}

auto resolve_dir_case_insensitive(fs::path const& target) -> std::optional<fs::path> {
  std::error_code       ec;
  auto                  cur = target.lexically_normal();
  std::vector<fs::path> missing;
  while (!cur.empty()) {
    if (fs::is_directory(cur, ec) && !ec) break;
    ec.clear();
    auto const parent = cur.parent_path();
    if (parent == cur) return std::nullopt;
    auto const name = cur.filename();
    if (name.empty()) return std::nullopt;
    missing.push_back(name);
    cur = parent;
  }
  if (cur.empty()) {
    cur = ".";
    if (!fs::is_directory(cur, ec) || ec) return std::nullopt;
  }
  for (auto it = missing.rbegin(); it != missing.rend(); ++it) {
    auto const direct = cur / *it;
    ec.clear();
    if (fs::exists(direct, ec) && !ec) {
      cur = direct;
      continue;
    }
    auto const wanted = fold_ascii(it->native());
    bool       found{};
    ec.clear();
    for (fs::directory_iterator dir{cur, ec}; !ec && dir != fs::directory_iterator{}; dir.increment(ec)) {
      if (fold_ascii(dir->path().filename().native()) == wanted) {
        cur   = dir->path();
        found = true;
        break;
      }
    }
    if (!found) return std::nullopt;
  }
  return cur;
}
}  // namespace

auto list_directory(std::string_view path) -> result<std::vector<DirEntry>> {
  auto const root = native_path(path);
  if (root.empty()) return std::unexpected(error::invalid_argument);
  std::error_code ec;
  fs::path        dir{root};
  if (!fs::is_directory(dir, ec) || ec) {
    auto const actual = resolve_dir_case_insensitive(dir);
    if (!actual) return std::unexpected(error::read_failed);
    dir = *actual;
    ec.clear();
  }
  std::vector<DirEntry> entries;
  for (fs::directory_iterator it{dir, ec}; !ec && it != fs::directory_iterator{}; it.increment(ec)) {
    auto const type = it->symlink_status(ec);
    if (ec) break;
    auto name = it->path().filename().native();
    if (!text::from_utf8(name)) return std::unexpected(error::read_failed);
    entries.push_back(
      {.name             = std::move(name),
       .is_directory     = fs::is_directory(type),
       .is_regular_file  = fs::is_regular_file(type),
       .is_reparse_point = fs::is_symlink(type)}
    );
  }
  if (ec) return std::unexpected(error::read_failed);
  std::ranges::sort(entries, {}, &DirEntry::name);
  return entries;
}
}  // namespace engine::io
