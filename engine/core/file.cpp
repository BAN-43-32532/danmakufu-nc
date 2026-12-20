module;
#include <stdlib.h>
#include <windows.h>
module dnc.engine.file;
import std;

namespace engine::io {
auto diagnostic(std::string_view text) noexcept -> void {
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
}

auto file_size(Path const& path) noexcept -> std::expected<std::uint64_t, Error> {
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (
    !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)
    || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
  )
    return std::unexpected(Error::size);
  return (std::uint64_t{info.nFileSizeHigh} << 32) | info.nFileSizeLow;
}

auto directories(Path const& path) -> bool {
  if (path.empty()) return false;
  auto const is_dir = [&] {
    auto const attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
  };
  if (is_dir()) return true;
  auto const parent = path.parent_path();
  if (parent == path || (!parent.empty() && !directories(parent))) return false;
  return CreateDirectoryW(path.c_str(), nullptr) || (GetLastError() == ERROR_ALREADY_EXISTS && is_dir());
}

auto replace(Path const& from, Path const& to, bool durable) noexcept -> Status {
  auto const flags = MOVEFILE_REPLACE_EXISTING | (durable ? MOVEFILE_WRITE_THROUGH : 0);
  if (!MoveFileExW(from.c_str(), to.c_str(), flags)) return std::unexpected(Error::replace);
  return {};
}

auto atomic_write(Path const& path, Bytes data, bool durable, Bytes prefix) -> Status {
  // Create a sibling exclusively so concurrent writers cannot share a staging file.
  for (auto attempt = 0; attempt < 4; ++attempt) {
    auto const tick = std::chrono::steady_clock::now().time_since_epoch().count();
    auto const temp = Path(
      path.native() + std::format(L".{}.{}.{}.{}.tmp", GetCurrentProcessId(), GetCurrentThreadId(), tick, attempt)
    );
    auto file = File::create(temp);
    if (!file) continue;
    auto result = file->write(0, prefix);
    if (result) result = file->write(prefix.size(), data);
    if (result && durable) result = file->flush();
    auto const closed = file->close();
    if (result && !closed) result = closed;
    if (result) result = replace(temp, path, durable);
    if (!result) DeleteFileW(temp.c_str());
    return result;
  }
  return std::unexpected(Error::open);
}
}  // namespace engine::io
