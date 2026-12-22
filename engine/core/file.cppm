export module dnc.engine.file;
import std;
import dnc.vendor.llfio;

export namespace engine::io {
using Path  = std::filesystem::path::string_type;
using Bytes = std::span<std::byte const>;
enum class Error : std::uint8_t { open, read, write, size, close, flush, replace };
using Status = std::expected<void, Error>;

class File {
  struct Close {
    auto operator()(bridge::Handle* handle) const noexcept -> void { bridge::destroy(handle); }
  };

  std::unique_ptr<bridge::Handle, Close> handle_;

  [[nodiscard]] static auto open(Path const& path, bridge::Access mode) noexcept -> std::expected<File, Error> {
    File file;
    file.handle_.reset(bridge::open(path.c_str(), mode));
    if (!file) return std::unexpected(Error::open);
    return file;
  }

 public:
  [[nodiscard]] static auto reader(Path const& path) noexcept -> std::expected<File, Error> {
    return open(path, bridge::Access::read);
  }

  [[nodiscard]] static auto append(Path const& path) noexcept -> std::expected<File, Error> {
    return open(path, bridge::Access::append);
  }

  [[nodiscard]] static auto create(Path const& path) noexcept -> std::expected<File, Error> {
    return open(path, bridge::Access::exclusive);
  }

  [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

  [[nodiscard]] auto size() const noexcept -> std::expected<std::uint64_t, Error> {
    bridge::Size value{};
    if (!handle_ || !bridge::extent(*handle_, value)) return std::unexpected(Error::size);
    return value;
  }

  [[nodiscard]] auto read(std::uint64_t offset, std::span<std::byte> data) const noexcept
    -> std::expected<std::size_t, Error> {
    bridge::Size actual{};
    if (!handle_ || (!data.empty() && !bridge::read(*handle_, offset, data.data(), data.size(), actual)))
      return std::unexpected(Error::read);
    return actual;
  }

  [[nodiscard]] auto read_exact(std::uint64_t offset, std::span<std::byte> data) const noexcept -> Status {
    while (!data.empty()) {
      auto const n = read(offset, data);
      if (!n || !*n) return std::unexpected(Error::read);
      offset += *n;
      data    = data.subspan(*n);
    }
    return {};
  }

  [[nodiscard]] auto write(std::uint64_t offset, Bytes data) noexcept -> Status {
    if (!handle_ || !bridge::write(*handle_, offset, data.data(), data.size())) return std::unexpected(Error::write);
    return {};
  }

  [[nodiscard]] auto flush() noexcept -> Status {
    if (!handle_ || !bridge::flush(*handle_)) return std::unexpected(Error::flush);
    return {};
  }

  [[nodiscard]] auto close() noexcept -> Status {
    if (!bridge::close(handle_.release())) return std::unexpected(Error::close);
    return {};
  }
};

auto               diagnostic(std::string_view text) noexcept -> void;
[[nodiscard]] auto file_size(Path const& path) noexcept -> std::expected<std::uint64_t, Error>;
[[nodiscard]] auto directories(Path const& path) -> bool;
[[nodiscard]] auto replace(Path const& from, Path const& to, bool durable = false) noexcept -> Status;
[[nodiscard]] auto atomic_write(
  Path const&                                         path,
  Bytes                                               data,
  bool                                                durable = false,
  Bytes                                               prefix  = {},
  std::optional<std::function_ref<bool(Path const&)>> verify  = {}
) -> Status;
}  // namespace engine::io
