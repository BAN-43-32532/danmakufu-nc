export module dnc.engine.runtime.mesh_host;
import std;
export import dnc.engine.runtime.render_host;
export import dnc.engine.session.render_objects;
export import dnc.engine.mesh.elfreina;
import dnc.engine.math;

export namespace engine::runtime {
enum class MeshKind : std::uint8_t { plain, skinned };

struct MeshSource {
  std::span<std::byte const> bytes;
  std::wstring_view          directory;
  MeshKind                   kind{};
};

struct MeshDraw {
  RenderHost  host;
  mesh::Pose  pose;
  ShaderHost* shader{};
};

struct MeshAsset {
  struct Surface {
    session::Material material{};
    TextureRef        texture;
  };

  struct Part {
    int                                material{-1};
    std::vector<session::NormalVertex> vertices;
    session::SkinBatch                 skin;
  };

  std::vector<Surface>          surfaces;
  std::vector<Part>             parts;
  std::optional<mesh::Elfreina> model;
};

using MeshRef    = std::shared_ptr<MeshAsset const>;
using MeshResult = std::expected<MeshRef, mesh::ParseError>;
[[nodiscard]] auto parse_mesh(MeshSource source, std::function_ref<TextureRef(std::wstring const&)> texture)
  -> MeshResult;

class MeshCatalog {
  std::map<std::wstring, std::weak_ptr<MeshAsset const>> assets_;
  std::mutex                                             mutex_;

 public:
  [[nodiscard]] auto acquire(std::wstring const& path, std::function_ref<MeshResult()> load) -> MeshResult;
};

struct MeshInstance: session::Transform3D {
  MeshRef              asset;
  session::PackedColor color{0xffffffffu};
  bool                 screen{};
  [[nodiscard]] auto   bone(mesh::Pose pose, std::wstring_view name) const -> math::Mat4;
  void draw(MeshDraw draw, std::function_ref<void(session::VertexStream, TextureEntry const*)> submit) const;
};
}  // namespace engine::runtime
