module;
#include <version>  // Load GCC configuration before the Win32 SDK enters extern C.
#include <windows.h>
module dnc.engine.core.archive;
import std;

namespace engine::archive {
namespace {
struct Close {
  auto operator()(void* value) const noexcept -> void { CloseHandle(value); }
};
}  // namespace

auto children(std::wstring const& path) -> result<std::vector<std::wstring>> {
  std::vector<std::wstring> names;
  WIN32_FIND_DATAW          item{};
  auto                      pattern = io::extended_path(path + L"\\*");
  auto                      first   = FindFirstFileW(pattern.c_str(), &item);
  if (first == INVALID_HANDLE_VALUE) {
    if (GetLastError() == ERROR_FILE_NOT_FOUND) return names;
    return std::unexpected(error::read_failed);
  }
  std::unique_ptr<void, decltype(&FindClose)> handle(first, FindClose);
  do {
    std::wstring_view name(item.cFileName);
    if (name != L"." && name != L"..") names.emplace_back(name);
  } while (FindNextFileW(first, &item));
  if (GetLastError() != ERROR_NO_MORE_FILES) return std::unexpected(error::read_failed);
  std::ranges::sort(names);
  return names;
}

auto kind(std::wstring const& path) -> Kind {
  auto const attrs = GetFileAttributesW(io::extended_path(path).c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES) {
    auto const code = GetLastError();
    return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ? Kind::missing : Kind::failed;
  }
  if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return Kind::link;
  return attrs & FILE_ATTRIBUTE_DIRECTORY ? Kind::directory : Kind::file;
}

auto folded(std::wstring const& name) -> std::wstring {
  auto const n = static_cast<int>(name.size());
  auto const length =
    LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, name.data(), n, nullptr, 0, nullptr, nullptr, 0);
  std::wstring result(static_cast<std::size_t>(length), L'\0');
  if (
    length
    && LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, name.data(), n, result.data(), length, nullptr, nullptr, 0)
  )
    return result;
  return {};
}

// Pin each parent without delete sharing until publication. Never follow a junction.
auto pin_directory(std::wstring const& path) -> std::shared_ptr<void> {
  auto handle = CreateFileW(
    io::extended_path(path).c_str(),
    FILE_READ_ATTRIBUTES,
    FILE_SHARE_READ | FILE_SHARE_WRITE,
    nullptr,
    OPEN_EXISTING,
    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
    nullptr
  );
  if (handle == INVALID_HANDLE_VALUE) return {};
  std::shared_ptr<void>      pin(handle, Close{});
  BY_HANDLE_FILE_INFORMATION info{};
  if (
    !GetFileInformationByHandle(handle, &info)
    || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != FILE_ATTRIBUTE_DIRECTORY
  )
    return {};
  return pin;
}

auto publish(std::wstring const& temp, std::wstring const& to, bool overwrite, bool durable) -> bool {
  DWORD flags{};
  if (overwrite) flags |= MOVEFILE_REPLACE_EXISTING;
  if (durable) flags |= MOVEFILE_WRITE_THROUGH;
  return MoveFileExW(io::extended_path(temp).c_str(), io::extended_path(to).c_str(), flags) != FALSE;
}

auto map_input(std::wstring const& path, std::uint64_t expected) -> Mapping {
  auto handle = CreateFileW(
    io::extended_path(path).c_str(),
    GENERIC_READ,
    FILE_SHARE_READ,
    nullptr,
    OPEN_EXISTING,
    FILE_FLAG_OPEN_REPARSE_POINT,
    nullptr
  );
  if (handle == INVALID_HANDLE_VALUE) return {};
  std::shared_ptr<void>      file(handle, Close{});
  LARGE_INTEGER              length{};
  BY_HANDLE_FILE_INFORMATION info{};
  if (
    !GetFileInformationByHandle(handle, &info)
    || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
    || !GetFileSizeEx(handle, &length)
    || !std::cmp_equal(length.QuadPart, expected)
  )
    return {};
  if (!expected) return {file, {}};
  std::unique_ptr<void, Close> mapping(CreateFileMappingW(handle, nullptr, PAGE_READONLY, 0, 0, nullptr));
  if (!mapping) return {};
  auto view = MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, 0);
  if (!view) return {};
  // Keep the non-shared write/delete handle alive as long as the bytes are in use.
  auto release = [file](void* data) { UnmapViewOfFile(data); };
  return {std::shared_ptr<void>(view, release), {static_cast<std::byte const*>(view), expected}};
}
}  // namespace engine::archive
