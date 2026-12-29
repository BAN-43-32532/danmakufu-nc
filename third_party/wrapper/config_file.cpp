module;
#include <version>
#include <windows.h>
module dnc.vendor.llfio;
import std;

// The Win32 settings utility needs synchronous local files only. Supply the
// same opaque handle interface without pulling LLFIO's static implementation.
namespace engine::io::bridge {
struct Handle {
  HANDLE value;
  ~Handle() {
    if (value != INVALID_HANDLE_VALUE) CloseHandle(value);
  }
};

auto open(std::filesystem::path::value_type const* path, Access mode) noexcept -> Handle* {
  auto const append = mode == Access::append;
  auto const read_only = mode == Access::read;
  auto const rights = read_only ? GENERIC_READ : append ? GENERIC_READ | FILE_APPEND_DATA : GENERIC_WRITE;
  auto const create = read_only ? OPEN_EXISTING : append ? OPEN_ALWAYS : CREATE_NEW;
  auto const share = FILE_SHARE_READ | FILE_SHARE_WRITE | (read_only ? FILE_SHARE_DELETE : 0);
  auto const file = CreateFileW(path, rights, share, nullptr, create, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return nullptr;
  auto* handle = new (std::nothrow) Handle{file};
  if (!handle) CloseHandle(file);
  return handle;
}

auto destroy(Handle* handle) noexcept -> void { delete handle; }

auto close(Handle* handle) noexcept -> bool {
  auto const owner = std::unique_ptr<Handle>(handle);
  return !owner || CloseHandle(std::exchange(owner->value, INVALID_HANDLE_VALUE)) != 0;
}

auto extent(Handle& handle, Size& value) noexcept -> bool {
  LARGE_INTEGER length{};
  if (!GetFileSizeEx(handle.value, &length) || length.QuadPart < 0) return false;
  value = static_cast<Size>(length.QuadPart);
  return true;
}

namespace {
[[nodiscard]] auto position(Size offset) noexcept -> OVERLAPPED {
  OVERLAPPED at{};
  at.Offset = static_cast<DWORD>(offset);
  at.OffsetHigh = static_cast<DWORD>(offset >> 32);
  return at;
}
}  // namespace

auto read(Handle& handle, Size offset, void* dest, Size length, Size& actual) noexcept -> bool {
  auto at = position(offset);
  DWORD count{};
  auto const size = static_cast<DWORD>(std::ranges::min(length, Size{MAXDWORD}));
  if (!ReadFile(handle.value, dest, size, &count, &at) && GetLastError() != ERROR_HANDLE_EOF) return false;
  actual = count;
  return true;
}

auto write(Handle& handle, Size offset, void const* src, Size length) noexcept -> bool {
  auto const* data = static_cast<std::byte const*>(src);
  while (length) {
    auto at = position(offset);
    DWORD count{};
    auto const size = static_cast<DWORD>(std::ranges::min(length, Size{MAXDWORD}));
    if (!WriteFile(handle.value, data, size, &count, &at) || !count) return false;
    data += count;
    length -= count;
    offset += count;
  }
  return true;
}

auto flush(Handle& handle) noexcept -> bool { return FlushFileBuffers(handle.value) != 0; }
}  // namespace engine::io::bridge
