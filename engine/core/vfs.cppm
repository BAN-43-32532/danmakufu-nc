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

struct Entry {
  std::string       path, directory, name;
  std::uint64_t      offset{}, size{}, packed{};
  bool               compressed{};
  [[nodiscard]] auto read(std::span<std::byte> target) const -> status;
  [[nodiscard]] auto open() const -> result<ByteSource>;
};

[[nodiscard]] auto index_archive(std::string const& path) -> result<std::vector<Entry>>;

// Explicit index decoding for authoring tools, independent of the game's script preference.
enum class IndexEncoding { automatic, utf16, cp932, cp936, utf8 };
struct ArchiveIndex {
  IndexEncoding encoding{};
  bool compressed_table{};
  std::vector<Entry> entries;
};
[[nodiscard]] auto inspect_index(std::string const& path, IndexEncoding encoding) -> result<ArchiveIndex>;

class FileSystem {
  std::mutex                                              mutex_;
  std::map<std::string, std::vector<Entry>, std::less<>> by_name_;

  struct Mount {
    std::vector<std::string> names;
    bool                      narrow{};
  };

  std::map<std::string, Mount>       mounts_;
  std::size_t                         narrow_count_{};
  std::atomic<bool>                   narrow_only_{};
  std::set<std::string, std::less<>> mounted_paths_;

 public:
  [[nodiscard]] bool narrow_archives_only() const noexcept { return narrow_only_.load(); }

  [[nodiscard]] auto is_mounted(std::string_view path) -> bool;
  [[nodiscard]] auto mount(std::string const& path, std::string* conflict = nullptr) -> result<bool>;
  auto               clear() -> bool;
  auto               unmount(std::string const& path) -> bool;
  [[nodiscard]] auto resolve(std::string const& path, std::string_view module = {}) -> result<Entry>;
  [[nodiscard]] auto open(std::string const& path, std::string_view module = {}) -> result<ByteSource>;
};
}  // namespace engine::vfs
