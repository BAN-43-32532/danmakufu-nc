module;
#include <version>
#include <windows.h>
module dnc.engine.core.vfs;
import std;

namespace engine::vfs {
Mapping::~Mapping() {
  if (data) UnmapViewOfFile(data);
  if (mapping) CloseHandle(mapping);
  if (file && file != INVALID_HANDLE_VALUE) CloseHandle(file);
}

auto Mapping::view(std::string const& path) -> io::Bytes {
  file = CreateFileW(
    io::extended_path(io::native_path(path)).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr
  );
  LARGE_INTEGER length{};
  if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &length) || length.QuadPart < 20) return {};
  mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
  if (!mapping) return {};
  data = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
  if (!data) return {};
  return {static_cast<std::byte const*>(data), static_cast<std::size_t>(length.QuadPart)};
}

auto fold_path(std::wstring key) -> std::string {
  std::ranges::replace(key, L'/', L'\\');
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

auto mount_key(std::string const& input) -> std::string {
  auto const   path = io::native_path(input);
  // Use the same absolute Win32 spelling as file opening, including . and ..
  auto         size = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
  std::wstring key(size, L'\0');
  auto         used = size ? GetFullPathNameW(path.c_str(), size, key.data(), nullptr) : 0;
  if (used && used < size) key.resize(used);
  else key = path;
  return fold_path(std::move(key));
}

// Strip the module by components only for absolute paths. A relative archive
// name already lives in module space, independent of the current directory.
auto module_path() -> std::string {
  std::wstring path(MAX_PATH, L'\0');
  for (;;) {
    DWORD const n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (n == 0) return {};
    if (n < path.size()) {
      path.resize(n);
      return io::utf8_path(path);
    }
    if (path.size() >= 32768) return {};
    path.resize(path.size() * 2);
  }
}
}  // namespace engine::vfs
