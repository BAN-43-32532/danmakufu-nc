module;
#ifdef _WIN32
#  include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#  include <windows.h>
// MinGW needs the CRT declarations outside the SDK header linkage block.
#  include <pathcch.h>
#else
#  include <fcntl.h>
#  include <sys/errno.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif
module dnc.engine.core.types;
import std;

namespace engine::io {
auto diagnostic(std::string_view text) noexcept -> void {
#ifdef _WIN32
  auto const output = GetStdHandle(STD_ERROR_HANDLE);
  if (!output || output == INVALID_HANDLE_VALUE) return;
  auto const send = [output](std::string_view part) {
    while (!part.empty()) {
      auto const n = static_cast<DWORD>(std::min<std::size_t>(part.size(), MAXDWORD));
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
#else
  while (!text.empty()) {
    auto const count = std::min(text.size(), static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
    auto const sent  = ::write(STDERR_FILENO, text.data(), count);
    if (sent < 0 && errno == EINTR) continue;
    if (sent <= 0) return;
    text.remove_prefix(static_cast<std::size_t>(sent));
  }
#endif
}

auto extended_path(Path const& path) -> Path {
#ifdef _WIN32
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
    std::ranges::replace(full, L'/', L'\\');
  }
  // Keep short names (including DOS devices) in the caller's namespace.
  if (full.size() < 240) return path;
  if (special(full)) return full;
  if (full.starts_with(L"\\\\")) return L"\\\\?\\UNC\\" + full.substr(2);
  if (full[1] == L':' && full[2] == L'\\') return L"\\\\?\\" + full;
  return full;
#else
  return path;
#endif
}

auto file_size(Path const& path) noexcept -> std::expected<std::uint64_t, Error> {
#ifdef _WIN32
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (
    !GetFileAttributesExW(extended_path(path).c_str(), GetFileExInfoStandard, &info)
    || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
  )
    return std::unexpected(Error::size);
  return (std::uint64_t{info.nFileSizeHigh} << 32u) | info.nFileSizeLow;
#else
  struct stat info{};
  if (::stat(path.c_str(), &info) != 0 || S_ISDIR(info.st_mode) || info.st_size < 0)
    return std::unexpected(Error::size);
  return static_cast<std::uint64_t>(info.st_size);
#endif
}

auto directories(Path const& path) -> bool {
  if (path.empty()) return false;
#ifdef _WIN32
  auto const physical = extended_path(path);
#endif
  auto const is_dir = [&] {
#ifdef _WIN32
    auto const attr = GetFileAttributesW(physical.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat info{};
    return ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
#endif
  };
  if (is_dir()) return true;
#ifdef _WIN32
  auto parent = path;
  std::ranges::replace(parent, L'/', L'\\');
  if (FAILED(PathCchRemoveFileSpec(parent.data(), parent.size() + 1))) return false;
  parent.resize(std::char_traits<wchar_t>::length(parent.c_str()));
#else
  auto const parent = std::filesystem::path(path).parent_path().native();
#endif
  if (parent == path || (!parent.empty() && !directories(parent))) return false;
#ifdef _WIN32
  return CreateDirectoryW(physical.c_str(), nullptr) || (GetLastError() == ERROR_ALREADY_EXISTS && is_dir());
#else
  return ::mkdir(path.c_str(), 0777) == 0 || (errno == EEXIST && is_dir());
#endif
}

auto replace(Path const& from, Path const& to, bool durable) noexcept -> Status {
#ifdef _WIN32
  auto const flags = MOVEFILE_REPLACE_EXISTING | (durable ? MOVEFILE_WRITE_THROUGH : 0);
  if (!MoveFileExW(extended_path(from).c_str(), extended_path(to).c_str(), flags))
    return std::unexpected(Error::replace);
#else
  std::error_code ec;
  std::filesystem::rename(from, to, ec);
  if (ec) return std::unexpected(Error::replace);
  if (durable) {
    // The staged file is already synced. Persist its new directory entry too.
    auto const parent = std::filesystem::path(to).parent_path();
    auto const dir    = ::open(parent.empty() ? "." : parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) return std::unexpected(Error::flush);
    auto const synced = ::fsync(dir);
    if (::close(dir) != 0 || synced != 0) return std::unexpected(Error::flush);
  }
#endif
  return {};
}

auto atomic_write(
  Path const&                                         path,
  Bytes                                               data,
  bool                                                durable,
  Bytes                                               prefix,
  std::optional<std::function_ref<bool(Path const&)>> verify
) -> Status {
  // Create a sibling exclusively so concurrent writers cannot share a staging file.
  for (auto attempt = 0; attempt < 4; ++attempt) {
    auto const tick = std::chrono::steady_clock::now().time_since_epoch().count();
#ifdef _WIN32
    auto temp = path;
    temp     += L"."
              + std::to_wstring(GetCurrentProcessId())
              + L"."
              + std::to_wstring(GetCurrentThreadId())
              + L"."
              + std::to_wstring(tick)
              + L"."
              + std::to_wstring(attempt)
              + L".tmp";
#else
    auto const thread = std::hash<std::thread::id>{}(std::this_thread::get_id());
    auto const temp   = Path(path + std::format(".{}.{}.{}.{}.tmp", ::getpid(), thread, tick, attempt));
#endif
    auto file = File::create(temp);
    if (!file) continue;
    auto result = file->write(0, prefix);
    if (result) result = file->write(prefix.size(), data);
    if (result && durable) result = file->flush();
    auto const closed = file->close();
    if (result && !closed) result = closed;
    if (result && verify && !(*verify)(temp)) result = std::unexpected(Error::read);
    if (result) {
      result = replace(temp, path, durable);
      if (result || result.error() == Error::flush) return result;
    }
#ifdef _WIN32
    DeleteFileW(extended_path(temp).c_str());
#else
    ::unlink(temp.c_str());
#endif
    return result;
  }
  return std::unexpected(Error::open);
}
}  // namespace engine::io
