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

auto list_directory(std::string_view path) -> result<std::vector<DirEntry>> {
  namespace fs    = std::filesystem;
  auto const root = native_path(path);
  if (root.empty()) return std::unexpected(error::invalid_argument);
  std::error_code       ec;
  std::vector<DirEntry> entries;
  for (fs::directory_iterator it{root, ec}; !ec && it != fs::directory_iterator{}; it.increment(ec)) {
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
