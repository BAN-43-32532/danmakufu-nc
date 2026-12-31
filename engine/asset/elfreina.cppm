export module dnc.engine.asset.elfreina;
import std;
import dnc.engine.core.type;
import dnc.engine.core.math;

export namespace engine::mesh {
struct Influence {
  std::uint8_t bone{};
  float        weight{};
};

struct ElfreinaVertex {
  math::Vec3               position{}, normal{};
  math::Vec2               uv{};
  std::array<Influence, 4> weights{};
  math::Vec4               color{1, 1, 1, 1};
};

enum class AlphaMode : std::uint8_t { opaque, mask, blend };

struct ElfreinaMaterial {
  std::wstring           name, texture;
  math::Vec4             diffuse{}, ambient{}, emissive{}, specular{};
  float                  sharpness{};
  std::vector<std::byte> embedded{};
  AlphaMode              alpha{};
  float                  cutoff{0.5f};
  bool                   double_sided{};
};

struct Part {
  std::wstring                name;
  std::vector<ElfreinaVertex> vertices;
  std::vector<std::uint16_t>  indices;
  std::size_t                 material{}, depth_bone{};
};

struct Bone {
  std::wstring name;
  int          parent{-1};
  math::Mat4   offset{math::identity()}, rest{math::identity()};
};

struct Track {
  std::vector<float>      times;
  std::vector<math::Vec3> translation, scale;
  std::vector<math::Vec4> rotation;
  [[nodiscard]] auto      valid() const noexcept -> bool;
};

enum class Interpolation : std::uint8_t { step, linear, cubic };

struct Curve {
  Interpolation           interpolation{};
  std::vector<float>      times;
  std::vector<math::Vec4> values;
};

struct NodeTrack {
  Curve      translation, rotation, scale;
  math::Vec4 position{}, orientation{0, 0, 0, 1}, size{1, 1, 1, 0};
};

struct Animation {
  int                    duration{}, fps{};
  bool                   loop{};
  std::vector<Track>     tracks;
  std::vector<NodeTrack> nodes{};
  [[nodiscard]] auto     time(double frame) const noexcept -> int;
};

struct Pose {
  std::wstring_view animation;
  double            frame{};
};

struct Placement {
  math::Vec3 scale{1, 1, 1}, angles{}, position{};
};

struct Elfreina {
  std::vector<Part>                              parts;
  std::vector<ElfreinaMaterial>                  materials;
  std::vector<Bone>                              bones;
  std::map<std::wstring, Animation, std::less<>> animations;
  [[nodiscard]] auto                             matrices(Pose pose) const -> result<std::vector<math::Mat4>>;
  [[nodiscard]] auto bone_matrix(Pose pose, std::wstring_view name, Placement transform) const
    -> std::optional<math::Mat4>;
};

struct ParseError {
  int          line{};
  std::wstring message;
};

[[nodiscard]] auto parse_elfreina(std::string_view source) -> std::expected<Elfreina, ParseError>;
[[nodiscard]] auto parse_elfreina(std::span<std::byte const> source) -> std::expected<Elfreina, ParseError>;
}  // namespace engine::mesh
