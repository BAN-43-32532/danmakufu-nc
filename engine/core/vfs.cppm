export module dnc.engine.core.vfs;
import std;
export import dnc.engine.core.directory;

export namespace engine::vfs {
struct PathParts {
  std::string_view drive, dir, name, ext;
};

[[nodiscard]] auto split_path(std::string_view path) noexcept -> PathParts;
[[nodiscard]] auto module_path() -> std::string;
[[nodiscard]] auto canonicalize_path(std::string_view path) -> std::string;
[[nodiscard]] auto create_directories(std::string_view path) -> bool;
[[nodiscard]] auto write_file_atomic(std::string_view path, std::span<std::byte const> bytes, bool durable = true)
  -> bool;
[[nodiscard]] auto read_file_bytes(std::string_view path, std::size_t min_size = 0) -> result<std::vector<std::byte>>;
[[nodiscard]] auto inflate_zlib(std::span<std::byte const> src, std::optional<std::size_t> exact_output = std::nullopt)
  -> result<std::vector<std::byte>>;

constexpr auto fnv1a(std::string_view value) noexcept -> std::uint32_t {
  std::uint32_t hash = 2166136261u;
  for (unsigned char c: value) {
    hash ^= c;
    hash *= 16777619u;
  }
  return hash;
}

constexpr auto shift_block(std::span<std::byte> data, std::uint8_t& base, std::uint8_t step) -> void {
  for (auto& byte: data) {
    byte ^= std::byte{base};
    base = static_cast<std::uint8_t>(base + step);
  }
}

constexpr auto ph3sx_keys(std::string_view key) -> std::pair<std::uint8_t, std::uint8_t> {
  auto hash = fnv1a(key.empty() ? "Mima for Touhou 18" : key);
  return {
    static_cast<std::uint8_t>((hash & 0xffu) ^ 0x55u),
    static_cast<std::uint8_t>(((hash >> 8u) & 0xffu) ^ 0xc8u)
  };
}

struct Entry {
  std::string       path, directory, name;
  std::uint64_t      offset{}, size{}, packed{};
  bool               compressed{};
  bool               encrypted{};
  std::uint8_t       key_base{}, key_step{};
  [[nodiscard]] auto read(std::span<std::byte> target) const -> status;
  [[nodiscard]] auto open() const -> result<ByteSource>;
};

[[nodiscard]] auto index_archive(std::string const& path) -> result<std::vector<Entry>>;

// Explicit index decoding for authoring tools, independent of the game's script preference.
enum class IndexEncoding { automatic, utf16, cp932, cp936, utf8, ph3sx };
struct ArchiveIndex {
  IndexEncoding encoding{};
  bool compressed_table{};
  std::vector<Entry> entries;
};
[[nodiscard]] auto inspect_index(
  std::string const& path,
  IndexEncoding encoding,
  std::string_view key = {}
) -> result<ArchiveIndex>;

class FileSystem {
  std::mutex                                              mutex_;

  struct Mount {
    std::vector<std::string> names;
    std::vector<std::string> full_paths;
    std::vector<std::string> entry_paths;
    std::string              base_dir;
    std::set<std::string, std::less<>> directories;
    std::string                        external_base;
    bool                               narrow{};
  };

  struct MountedEntry: Entry {
    Mount const* mount{};
  };

  std::map<std::string, std::vector<MountedEntry>, std::less<>> by_name_;
  std::map<std::string, Mount>       mounts_;
  std::set<std::string, std::less<>>  mounted_entries_;
  std::size_t                         narrow_count_{};
  std::atomic<bool>                   narrow_only_{};

 public:
  [[nodiscard]] auto narrow_archives_only() const noexcept -> bool { return narrow_only_.load(); }

  [[nodiscard]] auto is_mounted(std::string_view path) -> bool;
  [[nodiscard]] auto mount(
    std::string const& path,
    std::string*       conflict    = nullptr,
    std::string_view   module      = {},
    std::uint64_t      read_offset = 0
  ) -> result<bool>;
  [[nodiscard]] auto archive_paths(std::string const& path, bool full) -> std::vector<std::string>;
  auto               clear() -> bool;
  auto               unmount(std::string const& path) -> bool;
  [[nodiscard]] auto has_directory(std::string_view path, std::string_view module = {}) -> bool;
  [[nodiscard]] auto resolve(std::string const& path, std::string_view module = {}) -> result<Entry>;
  [[nodiscard]] auto open(std::string const& path, std::string_view module = {}) -> result<ByteSource>;
};
}  // namespace engine::vfs
