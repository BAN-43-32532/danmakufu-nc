export module dnc.test.fixture;
import std;

export namespace test_files {
inline constexpr std::string_view pixel_backend{"vulkan"};
inline constexpr bool             native_jit = false;

auto read_at(std::filesystem::path const& path, std::uint64_t offset, std::span<std::byte> bytes) -> bool {
  if (!std::in_range<std::streamoff>(offset) || !std::in_range<std::streamsize>(bytes.size())) return false;
  std::ifstream file{path, std::ios::binary};
  return file.seekg(static_cast<std::streamoff>(offset))
      && file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

auto read(std::filesystem::path const& path) -> std::string {
  std::ifstream file{path, std::ios::binary};
  if (!file) std::terminate();
  return std::string{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

auto write(std::filesystem::path const& path, std::span<std::byte const> bytes) -> void {
  std::ofstream file{path, std::ios::binary};
  if (
    !std::in_range<std::streamsize>(bytes.size())
    || !file.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))
  )
    std::terminate();
  file.close();
  if (!file) std::terminate();
}

auto write(std::filesystem::path const& path, std::string_view data) -> void {
  write(path, std::as_bytes(std::span{data}));
}
}  // namespace test_files
