export module dnc.engine.assets.mesh;
import std;
export import dnc.engine.core.types;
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

[[nodiscard]] auto parse_mqo(std::span<std::byte const> bytes) -> result<Model>;
}  // namespace engine::mesh
