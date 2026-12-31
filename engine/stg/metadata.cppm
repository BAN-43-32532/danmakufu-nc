export module dnc.engine.stg.metadata;
import std;

namespace ranges = std::ranges;

export namespace engine::stg {
enum class ScriptType : std::uint8_t { unknown, player, single, plural, stage, package };

struct MetadataSource {
  std::string_view           path, archive;
  std::span<std::byte const> bytes;
  bool                       require_header{true}, extended{};
};

struct ScriptMetadata {
  ScriptType  type{};
  std::string path, archive, id, title, text, image, system{"DEFAULT"}, background{"DEFAULT"}, bgm{"DEFAULT"},
    replay_name;
  std::vector<std::string> players;
};

struct MetadataError {
  std::size_t line{};
  std::string message;
};

struct PlayerPaths {
  std::string_view             script, module;
  std::span<std::string const> names;
};

[[nodiscard]] auto parse_metadata(MetadataSource source) -> std::expected<ScriptMetadata, MetadataError>;
[[nodiscard]] auto excluded_extension(std::string_view extension, bool extended = false) noexcept -> bool;
[[nodiscard]] auto scan_metadata(std::string const& path, bool require_header, bool extended = false)
  -> std::vector<ScriptMetadata>;
[[nodiscard]] auto find_players(std::string const& root, bool extended = false) -> std::vector<ScriptMetadata>;
[[nodiscard]] auto player_paths(PlayerPaths source) -> std::vector<std::string>;

template<class Range, class Projection, class Compare = ranges::less>
auto sort_players(Range& players, Projection path, Compare less = {}) -> void {
  ranges::sort(players, less, path);
}
}  // namespace engine::stg
