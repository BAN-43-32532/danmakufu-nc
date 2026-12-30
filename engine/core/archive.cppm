export module dnc.engine.core.archive;
import std;
import dnc.engine.core.callback;
export import dnc.engine.core.directory;

export namespace engine::archive {
enum class Format : std::uint8_t { auto_detect, classic_utf16, classic_cp932, classic_cp936, utf8, ph3sx, ph3sx_sp };
enum class Compression : std::uint8_t { none, zlib };

struct EntryInfo {
  std::string   directory, name;
  std::uint64_t size{}, packed{}, offset{};
  Compression   compression{Compression::none};
};

struct ArchiveSummary {
  Format                 format{Format::classic_utf16};
  bool                   compressed_table{};
  std::vector<EntryInfo> entries;
  std::uint64_t          total_raw_bytes{}, total_stored_bytes{};
};

struct PackInput {
  std::string   source_path, directory, name;
  std::uint64_t size{};
};

struct Progress {
  std::uint64_t completed_items{}, total_items{}, completed_bytes{}, total_bytes{};
};

// function_ref itself has no empty state. Callbacks run serially and are never retained.
using progress_callback = engine::FunctionRef<void(Progress const&)>;

inline auto ignore_progress(Progress const&) noexcept -> void {}

struct PackOptions {
  Format        format{Format::classic_utf16};
  int           compression_level{6};
  bool          compress_table{};
  bool          skip_media_compression{true};
  unsigned      threads{};
  std::string   key{};
  std::uint64_t read_offset{};
};

struct UnpackOptions {
  Format        format{Format::auto_detect};
  bool          overwrite{true};
  unsigned      threads{};
  std::string   key{};
  std::uint64_t read_offset{};
};

struct VerifyReport {
  std::size_t   checked_entries{};
  std::uint64_t checked_bytes{};
};

// Invariant Windows case mapping shared by path uniqueness and archive search.
[[nodiscard]] auto folded(std::string const& name) -> std::string;
[[nodiscard]] auto inspect(
  std::string const& archive_path,
  Format             format      = Format::auto_detect,
  std::string_view   key         = {},
  std::uint64_t      read_offset = 0
) -> result<ArchiveSummary>;
[[nodiscard]] auto
collect_inputs(std::span<std::string const> paths, std::vector<PackInput>& out, std::size_t* skipped = nullptr)
  -> status;
[[nodiscard]] auto pack(
  std::string const&         output_path,
  std::span<PackInput const> inputs,
  PackOptions const&         options,
  std::stop_token            stop        = {},
  progress_callback          on_progress = ignore_progress
) -> status;

struct Extraction {
  std::string const& archive;
  std::string const& directory;
};

[[nodiscard]] auto unpack(
  Extraction                   source,
  std::span<std::size_t const> selected_indices,
  UnpackOptions const&         options,
  std::stop_token              stop        = {},
  progress_callback            on_progress = ignore_progress
) -> status;
[[nodiscard]] auto verify(
  std::string const& archive_path,
  Format             format       = Format::auto_detect,
  unsigned           threads      = 0,
  std::stop_token    stop         = {},
  progress_callback  on_progress  = ignore_progress,
  std::string*       failed_entry = nullptr,
  std::string_view   key          = {},
  std::uint64_t      read_offset  = 0
) -> result<VerifyReport>;
}  // namespace engine::archive

namespace engine::archive {
enum class Kind : std::uint8_t { missing, file, directory, link, failed };
auto kind(io::Path const& path) -> Kind;

struct Close {
  auto operator()(void* handle) const noexcept -> void;
};

struct Unmap {
  std::size_t size{};
  auto        operator()(void* view) const noexcept -> void;
};

using file_owner = std::unique_ptr<void, Close>;
auto pin_directory(io::Path const& path) -> file_owner;
auto publish(io::Path const& temp, io::Path const& to, bool overwrite, bool durable) -> bool;

struct Mapping {
  file_owner                   owner;
  std::unique_ptr<void, Unmap> view;
  io::Bytes                    data;
};

auto map_input(io::Path const& path, std::uint64_t expected) -> Mapping;
}  // namespace engine::archive
