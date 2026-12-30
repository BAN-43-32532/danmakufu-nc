module dnc.engine.core.directory;
import std;
import dnc.vendor.sdl;
import dnc.engine.asset.unicode;

namespace ranges = std::ranges;

namespace engine::io {
auto native_path(std::wstring_view path) -> Path { return native_path(utf8_path(path)); }

auto wide_path(std::string_view path) -> std::wstring { return text::from_utf8(path).value_or(L""); }

auto utf8_path(std::wstring_view path) -> std::string {
  if (path.contains(L'\0')) return {};
  return text::to_utf8(path).value_or("");
}

namespace fs = std::filesystem;

auto fold_path(Path key) -> std::string {
  for (auto& c: key) {
    if (c == '/') c = '\\';
    else if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  }
  return key;
}

auto resolved(Path const& path, bool directory) -> Path {
  if (path.empty()) return {};
  std::error_code ec;
  auto            target = fs::path{path}.lexically_normal();
  directory             |= !target.has_filename();
  if (!target.has_filename() && target.has_relative_path()) target = target.parent_path();
  if (directory ? fs::is_directory(target, ec) : fs::exists(target, ec)) return target.native();
  auto       cur      = target.has_root_path() ? target.root_path() : fs::path{"."};
  auto const relative = target.relative_path();
  for (auto it = relative.begin(); it != relative.end(); ++it) {
    bool const need_dir = directory || std::next(it) != relative.end();
    auto const matches  = [&](fs::path const& name) {
      return need_dir ? fs::is_directory(name, ec) : fs::exists(name, ec);
    };
    auto next = cur / *it;
    if (!matches(next)) {
      auto const wanted = fold_path(it->native());
      ec.clear();
      bool found{};
      for (fs::directory_iterator entry{cur, ec}; !ec && entry != fs::directory_iterator{}; entry.increment(ec)) {
        auto const actual = fold_path(entry->path().filename().native());
        if ((actual == wanted || SDL_strcasecmp(actual.c_str(), wanted.c_str()) == 0) && matches(entry->path())) {
          next  = entry->path();
          found = true;
          break;
        }
        ec.clear();
      }
      if (!found) return path;
    }
    cur = std::move(next);
  }
  return cur.lexically_normal().native();
}

auto list_directory(std::string_view path) -> result<std::vector<DirEntry>> {
  auto const root = native_path(path);
  if (root.empty()) return std::unexpected(error::invalid_argument);
  std::error_code ec;
  fs::path const        dir{resolved(root, true)};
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
  ranges::sort(entries, {}, &DirEntry::name);
  return entries;
}
}  // namespace engine::io
