module;
#include <version>
#include <windows.h>
// MinGW needs the CRT declarations outside the SDK header linkage block.
#include <pathcch.h>
module dnc.engine.core.type;
import std;
import dnc.engine.asset.unicode;
namespace ranges = std::ranges;

namespace engine::io {
auto native_path(std::string_view path) -> Path {
  if (path.contains('\0')) return {};
  return text::from_utf8(path).value_or(Path{});
}

auto diagnostic(std::string_view text) noexcept -> void {
  auto const output = GetStdHandle(STD_ERROR_HANDLE);
  if (!output || output == INVALID_HANDLE_VALUE) return;
  auto const send = [output](std::string_view part) {
    while (!part.empty()) {
      auto const n = static_cast<DWORD>(ranges::min(part.size(), static_cast<std::size_t>(MAXDWORD)));
      DWORD      sent{};
      if (!WriteFile(output, part.data(), n, &sent, nullptr) || !sent) return false;
      part.remove_prefix(sent);
    }
    return true;
  };
  // Preserve the Windows text stream's LF translation for redirected stderr.
  while (!text.empty()) {
    auto const line = text.find('\n');
    if (!send(text.substr(0, line)) || line == text.npos || !send("\r\n")) return;
    text.remove_prefix(line + 1);
  }
}

auto extended_path(Path const& path) -> Path {
  if (path.empty()) return {};
  auto const special = [](std::wstring_view name) noexcept {
    return name.starts_with(L"\\\\?\\") || name.starts_with(L"\\\\.\\");
  };
  if (special(path)) return path;
  Path full;
  auto size = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
  while (size) {
    full.resize(size);
    auto const used = GetFullPathNameW(path.c_str(), size, full.data(), nullptr);
    if (used < size) {
      full.resize(used);
      break;
    }
    size = used;
  }
  if (full.empty()) {
    full = path;
    ranges::replace(full, L'/', L'\\');
  }
  // Keep short names (including DOS devices) in the caller's namespace.
  // Leave space below MAX_PATH for a directory suffix.
  constexpr auto short_limit = 240uz;
  if (full.size() < short_limit) return path;
  if (special(full)) return full;
  if (full.starts_with(L"\\\\")) return L"\\\\?\\UNC\\" + full.substr(2);
  if (full[1] == L':' && full[2] == L'\\') return L"\\\\?\\" + full;
  return full;
}

auto file_size(Path const& path) noexcept -> std::expected<std::uint64_t, Error> {
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (
    !GetFileAttributesExW(extended_path(path).c_str(), GetFileExInfoStandard, &info)
    || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
  )
    return std::unexpected(Error::size);
  return (std::uint64_t{info.nFileSizeHigh} << 32u) | info.nFileSizeLow;
}

auto directories(Path const& path) -> bool {
  if (path.empty()) return false;
  auto const physical = extended_path(path);
  auto const is_dir   = [&] {
    auto const attr = GetFileAttributesW(physical.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
  };
  if (is_dir()) return true;
  auto parent = path;
  ranges::replace(parent, L'/', L'\\');
  if (FAILED(PathCchRemoveFileSpec(parent.data(), parent.size() + 1))) return false;
  parent.resize(std::char_traits<wchar_t>::length(parent.c_str()));
  if (parent == path || (!parent.empty() && !directories(parent))) return false;
  return CreateDirectoryW(physical.c_str(), nullptr) || (GetLastError() == ERROR_ALREADY_EXISTS && is_dir());
}

auto replace(Path const& from, Path const& to, bool durable) noexcept -> Status {
  auto const flags = MOVEFILE_REPLACE_EXISTING | (durable ? MOVEFILE_WRITE_THROUGH : 0);
  if (!MoveFileExW(extended_path(from).c_str(), extended_path(to).c_str(), flags))
    return std::unexpected(Error::replace);
  return {};
}

auto discard(Path const& path) noexcept -> void { DeleteFileW(extended_path(path).c_str()); }

namespace {
auto position(std::uint64_t offset) noexcept -> OVERLAPPED {
  OVERLAPPED at{};
  at.Offset     = static_cast<DWORD>(offset);
  at.OffsetHigh = static_cast<DWORD>(offset >> std::numeric_limits<DWORD>::digits);
  return at;
}

auto chunk(std::size_t length) noexcept -> DWORD {
  return static_cast<DWORD>(ranges::min(length, std::size_t{MAXDWORD}));
}
}  // namespace

auto File::open(Path const& path, Access mode) noexcept -> std::expected<File, Error> {
  auto const reading  = mode == Access::read;
  auto const tail     = mode == Access::append;
  // Append-only access lets log viewers with no delete sharing follow this file.
  auto const access   = reading ? GENERIC_READ : tail ? GENERIC_READ | FILE_APPEND_DATA : GENERIC_WRITE;
  auto const creation = reading ? OPEN_EXISTING : tail ? OPEN_ALWAYS : CREATE_NEW;
  auto const share    = FILE_SHARE_READ | FILE_SHARE_WRITE | (reading ? FILE_SHARE_DELETE : 0);
  auto const file =
    CreateFileW(extended_path(path).c_str(), access, share, nullptr, creation, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return std::unexpected(Error::open);
  File result;
  result.handle_ = std::bit_cast<std::intptr_t>(file);
  result.append_ = tail;
  return result;
}

auto File::close() noexcept -> Status {
  if (*this && !CloseHandle(std::bit_cast<HANDLE>(std::exchange(handle_, -1)))) return std::unexpected(Error::close);
  return {};
}

auto File::size() const noexcept -> std::expected<std::uint64_t, Error> {
  LARGE_INTEGER value{};
  if (!*this || !GetFileSizeEx(std::bit_cast<HANDLE>(handle_), &value) || value.QuadPart < 0)
    return std::unexpected(Error::size);
  return static_cast<std::uint64_t>(value.QuadPart);
}

auto File::read(std::uint64_t offset, std::span<std::byte> data) const noexcept -> std::expected<std::size_t, Error> {
  if (!*this) return std::unexpected(Error::read);
  if (data.empty()) return 0uz;
  auto  at = position(offset);
  DWORD n{};
  if (!ReadFile(std::bit_cast<HANDLE>(handle_), data.data(), chunk(data.size()), &n, &at)) {
    if (GetLastError() == ERROR_HANDLE_EOF) return 0uz;
    return std::unexpected(Error::read);
  }
  return n;
}

auto File::write(std::uint64_t offset, Bytes data) noexcept -> Status {
  if (!*this) return std::unexpected(Error::write);
  while (!data.empty()) {
    auto  at = position(append_ ? std::numeric_limits<std::uint64_t>::max() : offset);
    DWORD n{};
    if (!WriteFile(std::bit_cast<HANDLE>(handle_), data.data(), chunk(data.size()), &n, &at) || !n)
      return std::unexpected(Error::write);
    offset += n;
    data    = data.subspan(n);
  }
  return {};
}

auto File::flush() noexcept -> Status {
  if (!*this || !FlushFileBuffers(std::bit_cast<HANDLE>(handle_))) return std::unexpected(Error::flush);
  return {};
}
}  // namespace engine::io
