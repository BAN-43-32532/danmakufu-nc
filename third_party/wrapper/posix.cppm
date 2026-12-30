module;
#include <cerrno>
export module dnc.vendor.posix;

export namespace engine::posix {
[[nodiscard]] inline auto interrupted() noexcept -> bool { return errno == EINTR; }
[[nodiscard]] inline auto exists() noexcept -> bool { return errno == EEXIST; }
}  // namespace engine::posix
