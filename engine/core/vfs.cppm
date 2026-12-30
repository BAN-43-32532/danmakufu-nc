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
  for (char c: value) {
    hash ^= static_cast<unsigned char>(c);
    hash *= 16777619u;
  }
  return hash;
}

constexpr auto shift_block(std::span<std::byte> data, std::uint8_t& base, std::uint8_t step) -> void {
  for (auto& byte: data) {
    byte ^= std::byte{base};
    base  = static_cast<std::uint8_t>(base + step);
  }
}

enum class Cipher : std::uint8_t { none, linear, nonlinear_sp };

constexpr auto shift_block_sp(std::span<std::byte> data, std::uint8_t& base, std::uint8_t step) noexcept -> void {
  auto const stride{static_cast<unsigned>(step)};
  auto const mask{(stride << 4u) & (stride >> 3u)};
  for (auto& byte: data) {
    byte ^= std::byte{base};
    base  = static_cast<std::uint8_t>(mask ^ (base + stride) ^ 0x99u);
  }
}

constexpr auto transform_block(std::span<std::byte> data, std::uint8_t& base, std::uint8_t step, Cipher cipher)
  -> void {
  if (cipher == Cipher::nonlinear_sp) shift_block_sp(data, base, step);
  else if (cipher == Cipher::linear) shift_block(data, base, step);
}

struct ArchiveKeys {
  std::uint8_t base{}, step{};
};

constexpr auto ph3sx_keys(std::string_view key) -> ArchiveKeys {
  auto hash = fnv1a(key.empty() ? "Mima for Touhou 18" : key);
  return {static_cast<std::uint8_t>((hash & 0xffu) ^ 0x55u), static_cast<std::uint8_t>(((hash >> 8u) & 0xffu) ^ 0xc8u)};
}

// Versionless 1.30 archives derive keys from the FNV-1a-32 hash bytes (th_sp.exe 0x529b80).
constexpr auto v130_keys(std::string_view key) noexcept -> ArchiveKeys {
  constexpr std::string_view default_key{"\x3f\x1a\x36\xe2\xeb\x1c\x43\x2d", 8};
  auto const                 h  = fnv1a(key.empty() ? default_key : key);
  auto const                 b0 = h & 0xffu;
  auto const                 b1 = (h >> 8u) & 0xffu;
  auto const                 b2 = (h >> 16u) & 0xffu;
  auto const                 b3 = (h >> 24u) & 0xffu;
  return {
    .base = static_cast<std::uint8_t>(
      b0
      ^ b1
      ^ (b3 & 0x66u)
      ^ (b2 | 0x3cu)
      ^ ((h >> 20u) & 0xffu)
      ^ (((h >> 12u) & 0xffu) | 0x7bu)
      ^ (((h >> 4u) & 0xffu) & 0xe4u)
      ^ 0xcau
    ),
    .step = static_cast<std::uint8_t>(b0 ^ b3 ^ (b2 | 0x68u) ^ (b1 & 0xaau) ^ 0x37u)
  };
}

static_assert(v130_keys({}).base == 0x1bu && v130_keys({}).step == 0xfeu);
static_assert(v130_keys(std::string_view{"\x3f\x1a\x36\xe2\xeb\x1c\x43\x2d", 8}).base == 0x1bu);
static_assert(v130_keys(std::string_view{"\x3f\x1a\x36\xe2\xeb\x1c\x43\x2d", 8}).step == 0xfeu);

struct Entry {
  std::string        path, directory{}, name{};
  std::uint64_t      offset{}, size{}, packed{};
  bool               compressed{};
  Cipher             cipher{};
  std::uint8_t       key_base{}, key_step{};
  bool               plain_table{};
  [[nodiscard]] auto decompress(std::span<std::byte const> input, std::span<std::byte> target) const -> status;
  [[nodiscard]] auto read(std::span<std::byte> target) const -> status;
  [[nodiscard]] auto open() const -> result<ByteSource>;
};

[[nodiscard]] auto index_archive(std::string const& path) -> result<std::vector<Entry>>;

// Explicit index decoding for authoring tools, independent of the game's script preference.
enum class IndexEncoding : std::uint8_t { automatic, utf16, cp932, cp936, utf8, ph3sx, ph3sx_sp };

struct ArchiveIndex {
  IndexEncoding      encoding{};
  bool               compressed_table{};
  std::vector<Entry> entries;
};

[[nodiscard]] auto
inspect_index(std::string const& path, IndexEncoding encoding, std::string_view key = {}, std::uint64_t read_offset = 0)
  -> result<ArchiveIndex>;

class FileSystem {
  std::mutex mutex_;

  struct Mount {
    std::vector<std::string>           names;
    std::vector<std::string>           full_paths;
    std::vector<std::string>           entry_paths;
    std::string                        base_dir;
    std::set<std::string, std::less<>> directories;
    std::string                        external_base;
    bool                               narrow{}, early_sx{};
  };

  struct MountedEntry: Entry {
    Mount const* mount{};
  };

  std::map<std::string, std::vector<MountedEntry>, std::less<>> by_name_;
  std::map<std::string, Mount>                                  mounts_;
  std::set<std::string, std::less<>>                            mounted_entries_;
  std::size_t                                                   narrow_count_{};
  std::atomic<bool>                                             narrow_only_{};

 public:
  [[nodiscard]] auto narrow_archives_only() const noexcept -> bool { return narrow_only_.load(); }

  [[nodiscard]] auto has_v130_archive() -> bool;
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

namespace engine::vfs {
struct Mapping {
  void*       file{};
  void*       mapping{};
  void*       data{};
  std::size_t size{};

  Mapping()                                  = default;
  Mapping(Mapping const&)                    = delete;
  Mapping(Mapping&&)                         = delete;
  auto operator=(Mapping const&) -> Mapping& = delete;
  auto operator=(Mapping&&) -> Mapping&      = delete;
  ~Mapping();
  auto view(std::string const& path) -> io::Bytes;
};

auto fold_path(io::Path key) -> std::string;
auto mount_key(std::string const& input) -> std::string;
}  // namespace engine::vfs
