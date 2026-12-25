export module dnc.engine.core.vfs;
import std;
export import dnc.engine.core.type;

export namespace engine::vfs {
struct PathParts {
  std::wstring_view drive, dir, name, ext;
};

[[nodiscard]] auto split_path(std::wstring_view path) noexcept -> PathParts;
[[nodiscard]] auto module_path() -> std::wstring;
[[nodiscard]] auto canonicalize_path(std::wstring_view path) -> std::wstring;
[[nodiscard]] auto create_directories(std::wstring_view path) -> bool;
[[nodiscard]] auto write_file_atomic(std::wstring_view path, std::span<std::byte const> bytes, bool durable = true)
  -> bool;
[[nodiscard]] auto read_file_bytes(std::wstring_view path, std::size_t min_size = 0) -> result<std::vector<std::byte>>;
[[nodiscard]] auto inflate_zlib(std::span<std::byte const> src, std::optional<std::size_t> exact_output = std::nullopt)
  -> result<std::vector<std::byte>>;

struct Entry {
  std::wstring       path, directory, name;
  std::uint64_t      offset{}, size{}, packed{};
  bool               compressed{};
  [[nodiscard]] auto read(std::span<std::byte> target) const -> status;
  [[nodiscard]] auto open() const -> result<ByteSource>;
};

[[nodiscard]] auto index_archive(std::wstring const& path) -> result<std::vector<Entry>>;

// Explicit index decoding for authoring tools, independent of the game's script preference.
enum class IndexEncoding { automatic, utf16, cp932, cp936, utf8 };
struct ArchiveIndex {
  IndexEncoding encoding{};
  bool compressed_table{};
  std::vector<Entry> entries;
};
[[nodiscard]] auto inspect_index(std::wstring const& path, IndexEncoding encoding) -> result<ArchiveIndex>;

class FileSystem {
  std::mutex                                              mutex_;
  std::map<std::wstring, std::vector<Entry>, std::less<>> by_name_;

  struct Mount {
    std::vector<std::wstring> names;
    bool                      narrow{};
  };

  std::map<std::wstring, Mount>       mounts_;
  std::size_t                         narrow_count_{};
  std::atomic<bool>                   narrow_only_{};
  std::set<std::wstring, std::less<>> mounted_paths_;

 public:
  [[nodiscard]] bool narrow_archives_only() const noexcept { return narrow_only_.load(); }

  [[nodiscard]] auto is_mounted(std::wstring_view path) -> bool;
  [[nodiscard]] auto mount(std::wstring const& path, std::wstring* conflict = nullptr) -> result<bool>;
  auto               clear() -> bool;
  auto               unmount(std::wstring const& path) -> bool;
  [[nodiscard]] auto resolve(std::wstring const& path, std::wstring_view module = {}) -> result<Entry>;
  [[nodiscard]] auto open(std::wstring const& path, std::wstring_view module = {}) -> result<ByteSource>;
};
}  // namespace engine::vfs
