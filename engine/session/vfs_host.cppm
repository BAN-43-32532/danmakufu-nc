export module dnc.engine.session.vfs_host;
import std;
import dnc.engine.core.job;
import dnc.engine.core.callback;
export import dnc.engine.session.content;

export namespace engine::runtime {
struct FileIdentity {
  std::uint64_t index{}, change{}, write{}, length{};
  std::uint32_t volume{};

  [[nodiscard]] auto valid() const noexcept -> bool { return index && change; }

  auto operator==(FileIdentity const&) const -> bool = default;
};

struct IncludeBatch {
  std::map<std::string, FileIdentity> archives;
  [[nodiscard]] auto                  inspect(std::string const& path, bool archived) -> FileIdentity;
};

class ResourceReader {
  vfs::Entry    entry_;
  ByteSource    bytes_;
  std::uint64_t ticket_{};

 public:
  explicit ResourceReader(vfs::Entry entry, std::uint64_t ticket = 0): entry_(std::move(entry)), ticket_(ticket) {}

  [[nodiscard]] auto open() -> bool;

  auto close() -> void { bytes_ = {}; }

  [[nodiscard]] auto size() const noexcept -> int;

  [[nodiscard]] auto read(std::span<std::byte> target) -> std::size_t { return bytes_.read(target); }

  [[nodiscard]] auto seek(int offset) -> bool { return offset >= 0 && bytes_.seek(static_cast<std::uint64_t>(offset)); }

  [[nodiscard]] auto position() const noexcept -> int { return static_cast<int>(bytes_.tell()); }

  [[nodiscard]] auto archived() const noexcept -> bool {
    return entry_.offset || entry_.compressed || !entry_.name.empty() || !entry_.directory.empty();
  }

  [[nodiscard]] auto compressed() const noexcept -> bool { return entry_.compressed; }

  [[nodiscard]] auto backing() const -> std::string { return entry_.path; }

  [[nodiscard]] auto ticket() const noexcept -> std::uint64_t { return ticket_; }
};

struct IncludeFile {
  unsigned          size{};
  std::uint64_t     hash{};
  std::vector<char> bytes;
  bool              utf16_source{};
};
enum class ReadMode : std::uint8_t { digest, raw, normalized };

class VfsHost {
  struct Registration {
    std::atomic<bool>          live{true};
    std::atomic<std::uint32_t> running{};
  };

  mutable std::mutex                                   gate_;
  std::map<void const*, std::shared_ptr<Registration>> listeners_;
  jobs::JobSystem*                                     jobs_{};
  bool                                                 closed_{};
  std::atomic<bool>                                    switching_{};
  jobs::JobSystem*                                     draining_{};
  vfs::FileSystem                                      standalone_;
  vfs::FileSystem*                                     files_{&standalone_};
  content::Catalog                                     local_;
  content::Catalog*                                    catalog_{&local_};
  std::atomic<std::uint64_t>                           epoch_{};
  std::string                                          root_;
  // A waiter may still borrow the pool across a bind. Keep its storage stable
  // and drain its jobs before destroying any of the host services they use.
  std::unique_ptr<jobs::JobSystem>                     fallback_;

  struct Mounts {
    vfs::FileSystem&  files;
    content::Catalog& catalog;
  };

  [[nodiscard]] auto resolve(Mounts target, std::string const& path) const -> result<ResourceReader>;

  [[nodiscard]] auto mounts() const -> Mounts {
    std::scoped_lock lock(gate_);
    return {*files_, *catalog_};
  }

 public:
  explicit VfsHost(std::string root = {}): root_(std::move(root)) {}

  auto bind(jobs::JobSystem& jobs, vfs::FileSystem& files, content::Catalog* catalog) -> void;

  [[nodiscard]] auto catalog() const noexcept -> content::Catalog& { return mounts().catalog; }

  [[nodiscard]] auto epoch() const noexcept -> std::uint64_t { return epoch_.load(); }

  [[nodiscard]] auto has_v130_archive() const -> bool { return mounts().files.has_v130_archive(); }
  [[nodiscard]] auto narrow_archives_only() const -> bool { return mounts().files.narrow_archives_only(); }

  [[nodiscard]] auto mounted(std::string_view path) const -> bool { return mounts().files.is_mounted(path); }

  [[nodiscard]] auto mount(
    std::string const& path,
    std::string&       conflict,
    std::uint64_t*     confirmed   = nullptr,
    std::uint64_t      read_offset = 0
  ) -> result<bool>;
  [[nodiscard]] auto archive_paths(std::string const& path, bool full) const -> std::vector<std::string>;
  auto               unmount(std::string const& path) -> void;
  auto               clear() -> void;
  [[nodiscard]] auto has_directory(std::string_view path) const -> bool;
  [[nodiscard]] auto resolve(std::string const& path) const -> result<ResourceReader>;
  [[nodiscard]] auto open(std::string const& path) const -> result<ByteSource>;
  [[nodiscard]] auto cached(std::string const& path, unsigned length, IncludeBatch& batch) const
    -> std::optional<std::uint64_t>;
  [[nodiscard]] auto include(std::string const& path, ReadMode mode, IncludeBatch& batch) const -> result<IncludeFile>;
  auto               subscribe(void const* key) -> void;
  auto               unsubscribe(void const* key) -> void;
  [[nodiscard]] auto post(void const* key, Callback<void()> const& action) -> bool;
  [[nodiscard]] auto idle() -> bool;
  auto               wait() -> void;

  [[nodiscard]] auto closed() const -> bool {
    std::scoped_lock lock(gate_);
    return closed_;
  }

  auto shutdown() -> void;
};
}  // namespace engine::runtime
