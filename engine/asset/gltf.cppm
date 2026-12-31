export module dnc.engine.asset.gltf;
import std;
import dnc.engine.core.callback;
export import dnc.engine.asset.elfreina;

export namespace engine::mesh {
using BufferRead = FunctionRef<std::expected<std::vector<std::byte>, std::string_view>(std::string const&)>;
[[nodiscard]] auto is_gltf(std::span<std::byte const> data) noexcept -> bool;
[[nodiscard]] auto parse_gltf(std::span<std::byte const> data, BufferRead read) -> std::expected<Elfreina, ParseError>;
}  // namespace engine::mesh
