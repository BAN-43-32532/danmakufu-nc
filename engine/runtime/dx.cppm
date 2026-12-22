export module dnc.engine.runtime.dx;
import std;
export import dnc.engine.runtime.entities;
export import dnc.engine.runtime.manager;
export import dnc.engine.script.dx_bindings;
import dnc.engine.script.vm;
import dnc.engine.math;
import dnc.engine.script.adapter;

export namespace engine::dx {
struct Ports {
  using DxBinaryFileObject         = Binary;
  using DxFileObject               = FileObject;
  using DxMesh                     = Mesh;
  using DxScriptMeshObject         = Model;
  using DxScriptObjectBase         = Object;
  using DxScriptObjectManager      = dx::Objects;
  using DxScriptPrimitiveObject    = Primitive;
  using DxScriptPrimitiveObject2D  = Plane;
  using DxScriptPrimitiveObject3D  = Space;
  using DxScriptRenderObject       = Object;
  using DxScriptShaderObject       = EffectObject;
  using DxScriptSpriteListObject2D = List;
  using DxScriptSpriteObject3D     = Billboard;
  using DxScriptTextObject         = Text;
  using DxScriptTrajectoryObject3D = Trail;
  using DxSoundObject              = Sound;
  using DxTextFileObject           = Lines;
  using RECT                       = Rectangle;
  using RECT_D                     = session::Rect;
  using Shader                     = dx::Shader;
  using Texture                    = dx::Texture;
  using ShaderRef                  = Effect;
  using TextureRef                 = Image;
  using MeshRef                    = std::shared_ptr<Mesh>;
  template<class T>
  using Entry = std::shared_ptr<T>;
  Device*           graphics{};
  Device*           keys{};
  Device*           sounds{};
  Device*           textures{};
  Device*           fonts{};
  Device*           shaders{};
  runtime::Services services{};
};

template<class T>
auto dx_create(Ports const& ports) -> std::shared_ptr<T> {
  auto obj    = std::make_unique<T>();
  obj->device = ports.graphics;
  return obj;
}

template<class T>
T* dx_cast(Ports const&, Object* obj) {
  if (!obj) return nullptr;
  if constexpr (std::same_as<T, Object>) return obj->RenderPart();
  else if constexpr (std::same_as<T, FileObject>) {
    if (obj->kind != Class::lines && obj->kind != Class::binary) return nullptr;
  } else if constexpr (std::same_as<T, Plane>) {
    if (obj->kind != Class::plane && obj->kind != Class::list) return nullptr;
  } else {
    constexpr Class tag = [] {
      if constexpr (std::same_as<T, List>) return Class::list;
      else if constexpr (std::same_as<T, Billboard>) return Class::billboard;
      else if constexpr (std::same_as<T, Trail>) return Class::trail;
      else if constexpr (std::same_as<T, Model>) return Class::mesh;
      else if constexpr (std::same_as<T, Text>) return Class::label;
      else if constexpr (std::same_as<T, Sound>) return Class::sound;
      else if constexpr (std::same_as<T, Lines>) return Class::lines;
      else if constexpr (std::same_as<T, Binary>) return Class::binary;
      else static_assert(false, "unmapped DX class");
    }();
    if (obj->kind != tag) return nullptr;
  }
  return static_cast<T*>(obj);
}

[[nodiscard]] auto dx_pointer(Ports const&, auto const& ref) { return ref.get(); }

[[nodiscard]] Image                 dx_texture(Ports const&, runtime::TextureRef);
[[nodiscard]] Effect                dx_shader(Ports const&);
[[nodiscard]] std::shared_ptr<Mesh> dx_mesh(Ports const&, bool);
[[nodiscard]] bool                  dx_directory(Ports const&, std::wstring const&);
[[nodiscard]] int                   dx_text_width(Ports const&, std::wstring const&);

class DxScript: public runtime::ScriptClientBase, public script::DxBindings<DxScript, Ports> {
  friend script::DxAdapter;

 public:
  explicit DxScript(runtime::ClientServices services = {});
  explicit DxScript(Device& context);
  ~DxScript() override;
  DxScript(DxScript const&)            = delete;
  DxScript(DxScript&&)                 = delete;
  DxScript& operator=(DxScript const&) = delete;
  DxScript& operator=(DxScript&&)      = delete;
  void      connect(Device&);

  void SetObjectManager(std::shared_ptr<dx::Objects> manager) {
    if (manager) objManager_ = std::move(manager);
  }

  [[nodiscard]] auto GetObjectManager() const { return objManager_; }

  [[nodiscard]] auto& Objects() { return *objManager_; }

  void SetMaxObject(int max) { Objects().SetMaxObject(max); }

  void SetRenderBucketCapacity(int n) { Objects().SetRenderBucketCapacity(n); }

  int AddObject(Entry const&, bool active = true);

  void ActivateObject(int id, bool active) {
    if (id >= 0) Objects().ActivateObject(id, active);
  }

  [[nodiscard]] Entry GetObject(int id) { return Objects().GetObject(id); }

  [[nodiscard]] Object* GetObjectPointer(int id) {
    return id < 0 ? nullptr : Objects().GetObjectPointer(static_cast<unsigned>(id));
  }

  void DeleteObject(int id) { Objects().DeleteObject(id); }

  void ClearObject() { Objects().ClearObject(); }

  void WorkObject() { Objects().WorkObject(); }

  void RenderObject() { Objects().RenderObject(); }

  void AddMeshResource(std::wstring name, std::shared_ptr<Mesh> mesh) {
    mapMesh_.insert_or_assign(std::move(name), std::move(mesh));
  }

 protected:
  std::shared_ptr<dx::Objects> objManager_ = std::make_unique<dx::Objects>();
};

[[nodiscard]] auto dx_functions() noexcept -> std::span<script::NativeFunction const>;
}  // namespace engine::dx
