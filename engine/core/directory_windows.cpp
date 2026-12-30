module;
#include <version>
#include <windows.h>
module dnc.engine.core.directory;
import std;
import dnc.engine.asset.unicode;

namespace ranges = std::ranges;

namespace engine::io {
auto resolved(Path const& path, bool) -> Path { return path; }
auto native_path(std::wstring_view path) -> Path { return std::wstring{path}; }

auto wide_path(std::string_view path) -> std::wstring { return native_path(path); }

auto utf8_path(std::wstring_view path) -> std::string {
  if (path.contains(L'\0')) return {};
  return text::to_utf8(path).value_or("");
}

auto fold_path(std::wstring key) -> std::string {
  ranges::replace(key, L'/', L'\\');
  if (!key.empty() && key.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    auto const src_len = static_cast<int>(key.size());
    auto const dst_len =
      LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, key.data(), src_len, nullptr, 0, nullptr, nullptr, 0);
    if (dst_len > 0) {
      std::wstring upper(static_cast<std::size_t>(dst_len), L'\0');
      if (
        LCMapStringEx(
          LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, key.data(), src_len, upper.data(), dst_len, nullptr, nullptr, 0
        )
        == dst_len
      )
        return io::utf8_path(upper);
    }
  }
  return io::utf8_path(key);
}

auto list_directory(std::string_view path) -> result<std::vector<DirEntry>> {
  auto wide = text::from_utf8(path);
  if (!wide || path.empty() || path.contains('\0')) return std::unexpected(error::invalid_argument);
  if (!wide->ends_with(L'\\') && !wide->ends_with(L'/')) *wide += L'\\';
  auto const       pattern = extended_path(*wide + L"*");
  WIN32_FIND_DATAW item{};
  auto             first = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &item, FindExSearchNameMatch, nullptr, 0);
  std::vector<DirEntry> entries;
  if (first == INVALID_HANDLE_VALUE) {
    if (GetLastError() == ERROR_FILE_NOT_FOUND) return entries;
    return std::unexpected(error::read_failed);
  }
  std::unique_ptr<void, decltype(&FindClose)> handle{first, FindClose};
  do {
    std::wstring_view const name{item.cFileName};
    if (name == L"." || name == L"..") continue;
    auto utf8 = text::to_utf8(name);
    if (!utf8) return std::unexpected(error::read_failed);
    auto const attrs = item.dwFileAttributes;
    entries.push_back(
      {.name             = std::move(*utf8),
       .is_directory     = static_cast<bool>(attrs & FILE_ATTRIBUTE_DIRECTORY),
       .is_regular_file  = !(attrs & (DWORD{FILE_ATTRIBUTE_DIRECTORY} | DWORD{FILE_ATTRIBUTE_DEVICE})),
       .is_reparse_point = static_cast<bool>(attrs & FILE_ATTRIBUTE_REPARSE_POINT)}
    );
  } while (FindNextFileW(first, &item));
  if (GetLastError() != ERROR_NO_MORE_FILES) return std::unexpected(error::read_failed);
  ranges::sort(entries, {}, &DirEntry::name);
  return entries;
}
}  // namespace engine::io
