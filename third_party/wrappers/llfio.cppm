export module dnc.vendor.llfio;
import std;

export namespace engine::io::bridge {
struct Handle;
enum class Access { read, append, exclusive };
using Size = unsigned long long;
[[nodiscard]] auto open(std::filesystem::path::value_type const* path, Access mode) noexcept -> Handle*;
auto               destroy(Handle* handle) noexcept -> void;
[[nodiscard]] auto close(Handle* handle) noexcept -> bool;
[[nodiscard]] auto extent(Handle& handle, Size& value) noexcept -> bool;
[[nodiscard]] auto read(Handle& handle, Size offset, void* dest, Size length, Size& actual) noexcept -> bool;
[[nodiscard]] auto write(Handle& handle, Size offset, void const* src, Size length) noexcept -> bool;
[[nodiscard]] auto flush(Handle& handle) noexcept -> bool;
}  // namespace engine::io::bridge
