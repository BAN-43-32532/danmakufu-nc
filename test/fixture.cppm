export module dnc.test.fixture;
import std;

export namespace test_files {
inline constexpr std::string_view pixel_backend{"d3d11"};
inline constexpr bool             native_jit = true;

[[nodiscard]] auto process_id() noexcept -> unsigned long;
[[nodiscard]] auto read_at(std::filesystem::path const& path, std::uint64_t offset, std::span<std::byte> bytes) -> bool;
[[nodiscard]] auto try_read(std::filesystem::path const& path) -> std::expected<std::string, std::errc>;
[[nodiscard]] auto read(std::filesystem::path const& path) -> std::string;

struct Close {
  auto operator()(void* handle) const noexcept -> void;
};

using File = std::unique_ptr<void, Close>;

class Writer {
  File handle_;

 public:
  explicit Writer(std::filesystem::path const& path);

  [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(handle_); }

  auto append(std::span<std::byte const> bytes) const -> void;

  auto append(std::string_view text) const -> void { append(std::as_bytes(std::span{text})); }
};

inline auto write(std::filesystem::path const& path, std::string_view data) -> void { Writer{path}.append(data); }

inline auto write(std::filesystem::path const& path, std::span<std::byte const> data) -> void {
  Writer{path}.append(data);
}
}  // namespace test_files
