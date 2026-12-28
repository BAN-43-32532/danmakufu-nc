export module dnc.engine.asset.mesh;
import std;
export import dnc.engine.core.type;
export import dnc.engine.core.math;

export namespace engine::mesh {
struct Color {
  float r{}, g{}, b{}, a{};
};

struct Surface {
  Color diffuse, ambient, specular, emissive;
  float power{};
};

struct Material {
  std::wstring name, texture;
  Surface      surface;
};

struct Vertex {
  math::Vec3 position, normal;
  math::Vec2 uv;
};

struct Batch {
  std::int32_t        material{-1};
  std::vector<Vertex> vertices;
};

struct Model {
  std::vector<Material> materials;
  std::vector<Batch>    batches;
};

enum class MqoMode : std::uint8_t { classic, extended };

[[nodiscard]] auto parse_mqo(std::span<std::byte const> bytes, MqoMode mode = MqoMode::extended) -> result<Model>;
}  // namespace engine::mesh
