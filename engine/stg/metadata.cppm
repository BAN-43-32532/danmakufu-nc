export module dnc.engine.stg.metadata;
import std;

export namespace engine::stg {
enum class ScriptType : std::uint8_t { unknown, player, single, plural, stage, package };

struct MetadataSource {
  std::wstring_view          path, archive;
  std::span<std::byte const> bytes;
  bool                       require_header{true};
};

struct ScriptMetadata {
  ScriptType   type{};
  std::wstring path, archive, id, title, text, image, system{L"DEFAULT"}, background{L"DEFAULT"}, bgm{L"DEFAULT"},
    replay_name;
  std::vector<std::wstring> players;
};

struct MetadataError {
  std::size_t  line{};
  std::wstring message;
};

struct PlayerPaths {
  std::wstring_view             script, module;
  std::span<std::wstring const> names;
};

[[nodiscard]] auto parse_metadata(MetadataSource source) -> std::expected<ScriptMetadata, MetadataError>;
[[nodiscard]] auto excluded_extension(std::wstring_view extension) noexcept -> bool;
[[nodiscard]] auto scan_metadata(std::wstring const& path, bool require_header) -> std::vector<ScriptMetadata>;
[[nodiscard]] auto find_players(std::wstring const& root) -> std::vector<ScriptMetadata>;
[[nodiscard]] auto player_paths(PlayerPaths source) -> std::vector<std::wstring>;

template<class Range, class Projection, class Compare = std::ranges::less>
auto sort_players(Range& players, Projection path, Compare less = {}) -> void {
  std::ranges::sort(players, less, path);
}
}  // namespace engine::stg
