module;
#ifdef _WIN32
#include <llfio/llfio.hpp>
#include <windows.h>
#endif

module dnc.vendor.llfio;
#ifndef _WIN32
import std;
import dnc.vendor.native_file;
#endif

namespace engine::io::bridge {
#ifdef _WIN32
using Native = LLFIO_V2_NAMESPACE::file_handle;
#endif
struct Handle {
  Native file;
};

auto open(std::filesystem::path::value_type const* path, Access mode) noexcept -> Handle* {
  if (mode == Access::append) {
#ifdef _WIN32
    // LLFIO's append mode also requests DELETE. Ordinary Windows log readers
    // do not share deletion. Adopt a narrow append handle so they can tail it.
    using Raw = LLFIO_V2_NAMESPACE::native_handle_type;
    using D = Raw::disposition;
    auto const h = CreateFileW(path, GENERIC_READ | FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    auto const flags = D::file | D::kernel_handle | D::writable | D::append_only | D::seekable;
    auto file = Native(Raw(flags, h), Native::flag::none);
    return new (std::nothrow) Handle{std::move(file)};
#else
    auto file = Native::file({}, path, Native::mode::append, Native::creation::if_needed);
    if (!file) return nullptr;
    return new (std::nothrow) Handle{std::move(file).assume_value()};
#endif
  }
  auto const access = mode == Access::read ? Native::mode::read : Native::mode::write;
  auto const creation = mode == Access::read ? Native::creation::open_existing : Native::creation::only_if_not_exist;
  auto file = Native::file({}, path, access, creation);
  if (!file) return nullptr;
  return new (std::nothrow) Handle{std::move(file).assume_value()};
}

auto destroy(Handle* handle) noexcept -> void { delete handle; }

auto close(Handle* handle) noexcept -> bool {
  auto file = std::unique_ptr<Handle>(handle);
  return !file || file->file.close().has_value();
}

auto extent(Handle& handle, Size& value) noexcept -> bool {
  auto const result = handle.file.maximum_extent();
  if (!result) return false;
  value = result.assume_value();
  return true;
}

auto read(Handle& handle, Size offset, void* dest, Size length, Size& actual) noexcept -> bool {
#ifdef _WIN32
  // Use the completed byte count, including short transfers. File slices can
  // share a handle, so supply the offset on the read rather than seeking.
  auto const file = handle.file.native_handle().h;
  OVERLAPPED request{};
  request.Offset = static_cast<DWORD>(offset);
  request.OffsetHigh = static_cast<DWORD>(offset >> 32u);
  auto const count = static_cast<DWORD>(length > MAXDWORD ? MAXDWORD : length);
  DWORD transferred{};
  if (!ReadFile(file, dest, count, &transferred, &request)) {
    auto const error = GetLastError();
    if (error == ERROR_HANDLE_EOF) {
      actual = 0;
      return true;
    }
    if (error != ERROR_IO_PENDING || !GetOverlappedResult(file, &request, &transferred, TRUE)) return false;
  }
  actual = transferred;
  return actual <= count;
#else
  auto result = handle.file.read(offset, {{static_cast<std::byte*>(dest), length}});
  if (!result) return false;
  actual = result.assume_value();
  return true;
#endif
}

auto write(Handle& handle, Size offset, void const* src, Size length) noexcept -> bool {
  auto const* data = static_cast<std::byte const*>(src);
  while (length) {
    auto result = handle.file.write(offset, {{data, length}});
    if (!result || !result.assume_value()) return false;
    auto const n = result.assume_value();
    data += n;
    offset += n;
    length -= n;
  }
  return true;
}

auto flush(Handle& handle) noexcept -> bool {
  return handle.file.barrier(Native::barrier_kind::wait_all).has_value();
}
}
