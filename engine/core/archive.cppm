export module dnc.engine.core.archive;
import std;
export import dnc.engine.core.type;

export namespace engine::archive {
enum class Format : std::uint8_t { auto_detect, classic_utf16, classic_cp932, classic_cp936, utf8 };
enum class Compression : std::uint8_t { none, zlib };

struct EntryInfo {
  std::wstring  directory, name;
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
  std::wstring  source_path, directory, name;
  std::uint64_t size{};
};

struct Progress {
  std::uint64_t completed_items{}, total_items{}, completed_bytes{}, total_bytes{};
};

// function_ref itself has no empty state. Callbacks run serially and are never retained.
using ProgressCallback = std::function_ref<void(Progress const&)>;

struct PackOptions {
  Format   format{Format::classic_utf16};
  int      compression_level{6};
  bool     compress_table{};
  bool     skip_media_compression{true};
  unsigned threads{};
};

struct UnpackOptions {
  Format   format{Format::auto_detect};
  bool     overwrite{true};
  unsigned threads{};
};

struct VerifyReport {
  std::size_t   checked_entries{};
  std::uint64_t checked_bytes{};
};

// Invariant Windows case mapping shared by path uniqueness and archive search.
[[nodiscard]] auto folded(std::wstring const& name) -> std::wstring;
[[nodiscard]] auto inspect(std::wstring const& archive_path, Format format = Format::auto_detect)
  -> result<ArchiveSummary>;
[[nodiscard]] auto
collect_inputs(std::span<std::wstring const> paths, std::vector<PackInput>& out, std::size_t* skipped = nullptr)
  -> status;
[[nodiscard]] auto pack(
  std::wstring const&             output_path,
  std::span<PackInput const>      inputs,
  PackOptions const&              options,
  std::stop_token                 stop        = {},
  std::optional<ProgressCallback> on_progress = {}
) -> status;
[[nodiscard]] auto unpack(
  std::wstring const&             archive_path,
  std::wstring const&             output_dir,
  std::span<std::size_t const>    selected_indices,
  UnpackOptions const&            options,
  std::stop_token                 stop        = {},
  std::optional<ProgressCallback> on_progress = {}
) -> status;
[[nodiscard]] auto verify(
  std::wstring const&             archive_path,
  Format                          format       = Format::auto_detect,
  unsigned                        threads      = 0,
  std::stop_token                 stop         = {},
  std::optional<ProgressCallback> on_progress  = {},
  std::wstring*                   failed_entry = nullptr
) -> result<VerifyReport>;
}  // namespace engine::archive

namespace engine::archive {
enum class Kind { missing, file, directory, link, failed };
auto children(std::wstring const& path) -> result<std::vector<std::wstring>>;
auto kind(std::wstring const& path) -> Kind;
auto pin_directory(std::wstring const& path) -> std::shared_ptr<void>;
auto publish(std::wstring const& temp, std::wstring const& to, bool overwrite, bool durable) -> bool;

struct Mapping {
  std::shared_ptr<void> owner;
  io::Bytes             data;
};

auto map_input(std::wstring const& path, std::uint64_t expected) -> Mapping;
}  // namespace engine::archive
