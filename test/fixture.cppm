module;
#include <cstddef>
#include <windows.h>
export module dnc.test.fixture;
import std;

// Keep the fixture reader independent of the VFS and atomic writer under test.
namespace test_files {
export auto process_id() noexcept -> unsigned long { return GetCurrentProcessId(); }

struct Close {
  void operator()(void* handle) const noexcept {
    if (!CloseHandle(handle)) std::terminate();
  }
};

using File = std::unique_ptr<void, Close>;

[[nodiscard]] auto open(std::filesystem::path const& path, bool writing) -> File {
  auto handle = CreateFileW(
    path.c_str(),
    writing ? GENERIC_WRITE : GENERIC_READ,
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
    nullptr,
    writing ? CREATE_ALWAYS : OPEN_EXISTING,
    FILE_ATTRIBUTE_NORMAL,
    nullptr
  );
  return File(handle == INVALID_HANDLE_VALUE ? nullptr : handle);
}

[[nodiscard]] auto read_into(void* handle, std::span<std::byte> bytes) -> bool {
  while (!bytes.empty()) {
    DWORD      got{};
    auto const chunk = static_cast<DWORD>(std::ranges::min(bytes.size(), std::size_t{MAXDWORD}));
    if (!ReadFile(handle, bytes.data(), chunk, &got, nullptr) || got == 0) return false;
    bytes = bytes.subspan(got);
  }
  return true;
}

export [[nodiscard]] auto read_at(std::filesystem::path const& path, std::uint64_t offset, std::span<std::byte> bytes)
  -> bool {
  auto const file = open(path, false);
  if (!file || !std::in_range<LONGLONG>(offset)) return false;
  LARGE_INTEGER pos{};
  pos.QuadPart = static_cast<LONGLONG>(offset);
  return SetFilePointerEx(file.get(), pos, nullptr, FILE_BEGIN) && read_into(file.get(), bytes);
}

export [[nodiscard]] auto try_read(std::filesystem::path const& path) -> std::expected<std::string, std::errc> {
  auto const    file = open(path, false);
  LARGE_INTEGER length{};
  if (!file || !GetFileSizeEx(file.get(), &length) || !std::in_range<std::size_t>(length.QuadPart))
    return std::unexpected{std::errc::io_error};
  std::string data;
  if (std::cmp_greater(length.QuadPart, data.max_size())) return std::unexpected{std::errc::file_too_large};
  data.resize(static_cast<std::size_t>(length.QuadPart));
  if (!read_into(file.get(), std::as_writable_bytes(std::span(data)))) return std::unexpected{std::errc::io_error};
  return data;
}

export [[nodiscard]] auto read(std::filesystem::path const& path) -> std::string {
  auto data = try_read(path);
  if (!data) std::terminate();
  return std::move(*data);
}

export class Writer {
  File handle_;

 public:
  explicit Writer(std::filesystem::path const& path): handle_(open(path, true)) {}

  [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(handle_); }

  void append(std::span<std::byte const> bytes) const {
    if (!handle_) std::terminate();
    while (!bytes.empty()) {
      DWORD      written{};
      auto const chunk = static_cast<DWORD>(std::ranges::min(bytes.size(), std::size_t{MAXDWORD}));
      if (!WriteFile(handle_.get(), bytes.data(), chunk, &written, nullptr) || written == 0) std::terminate();
      bytes = bytes.subspan(written);
    }
  }

  void append(std::string_view text) const { append(std::as_bytes(std::span(text))); }
};

export void write(std::filesystem::path const& path, std::string_view data) { Writer(path).append(data); }

export void write(std::filesystem::path const& path, std::span<std::byte const> data) { Writer(path).append(data); }
}  // namespace test_files
