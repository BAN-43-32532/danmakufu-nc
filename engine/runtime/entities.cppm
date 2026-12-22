export module dnc.engine.runtime.entities;
import std;
export import dnc.engine.runtime.objects;
export import dnc.engine.world;
export import dnc.engine.runtime.drawables;
export import dnc.engine.script.dx_objects;
import dnc.engine.math;
import dnc.engine.render_types;

export namespace engine::dx {
class Objects;
struct Primitive;
enum class Class : std::uint8_t {
  basic,
  plane,
  list,
  space,
  billboard,
  trail,
  effect,
  mesh,
  label,
  sound,
  lines,
  binary
};

class Object: public script::DxObjectState, public script::DxRenderState {
 public:
  explicit Object(Class type = Class::basic);
  virtual ~Object();
  Object(Object const&)            = delete;
  Object(Object&&)                 = delete;
  Object& operator=(Object const&) = delete;
  Object& operator=(Object&&)      = delete;
  enum class StgTag : std::uint8_t { none, enemy, boss_scene, player, player_spell };
  Class const                                 kind;
  StgTag                                      stg_tag{StgTag::none};
  Objects*                                    manager_{};
  Device*                                     device{};
  Effect                                      shader;
  std::optional<Callback<void()>>             tick;
  std::optional<Callback<void(bool, double)>> axis;

  void Initialize() noexcept {}

  void SetObjectManager(Objects*);

  [[nodiscard]] Object* RenderPart() { return render_part_ ? this : nullptr; }

  [[nodiscard]] Primitive* PrimPart() noexcept;
  [[nodiscard]] int        GetRenderPriorityI() const;

  [[nodiscard]] math::Vec3 GetPosition() const { return position_; }

  [[nodiscard]] double RawZ() const { return position_.z; }

  void                 SetX(double);
  void                 SetY(double);
  void                 SetZ(double);
  void                 SetAngleX(double);
  void                 SetAngleY(double);
  void                 SetAngleZ(double);
  void                 SetScaleX(double);
  void                 SetScaleY(double);
  void                 SetScaleZ(double);
  void                 SetColor(int r, int g, int b);
  void                 SetAlpha(int);
  [[nodiscard]] Effect GetShader() const;
  void                 SetShader(Effect);
  void                 Work();
  void                 Render();
  void                 SetRenderState();

  [[nodiscard]] session::Transform3D transform() const { return {position_, angle_, scale_}; }
};

struct Primitive: Object {
  explicit Primitive(Class);
  Image              image;
  session::Primitive topology{session::Primitive::triangles};

  [[nodiscard]] bool flat() const noexcept { return kind == Class::plane || kind == Class::list; }

  void SetTexture(Image texture) { image = std::move(texture); }

  [[nodiscard]] Image GetTexture() const { return image; }

  [[nodiscard]] session::Extent extent() const { return image ? image->extent() : session::Extent{}; }

  void                     SetPrimitiveType(int type);
  void                     SetVertexCount(int count);
  [[nodiscard]] int        GetVertexCount() const;
  void                     SetVertexPosition(int index, float x, float y, float z);
  void                     SetVertexUV(int index, float u, float v);
  void                     SetVertexColor(int index, int r, int g, int b);
  void                     SetVertexAlpha(int index, int alpha);
  [[nodiscard]] math::Vec3 GetVertexPosition(int);
  void                     SetSourceRect(session::Rect);
  void                     SetDestinationRect(session::Rect);
};

struct Plane: Primitive {
  enum class Shape : std::uint8_t { primitive, sprite, list };
  explicit Plane(Shape shape = Shape::primitive);
  session::SpriteList2DBuffer buffer{};
  bool                        camera{true}, actor{}, item_quads{};

  [[nodiscard]] Plane* ActorSprite() { return actor ? this : nullptr; }

  void SetDestinationCenter();

  void SetPermitCamera(bool permit) { camera = permit; }
};

struct List: Plane {
  List(): Plane(Shape::list) {}

  [[nodiscard]] List* GetSpritePointer() { return this; }

  void AddVertex();
  void CloseVertex();

  void ClearVertexCount() { buffer.clear_vertex_count(); }
};

struct Space: Primitive {
  explicit Space(Class type = Class::space);
  session::Sprite3DBuffer buffer{};
  bool                    billboard{};
};

struct Billboard: Space {
  Billboard();

  [[nodiscard]] Billboard* GetSpritePointer() { return this; }

  void SetSourceDestRect(session::Rect rect) {
    SetSourceRect(rect);
    SetDestinationRect(session::centered(rect));
  }

  void SetBillboardEnable(bool enabled) { billboard = enabled; }
};

struct Trail: Space {
  Trail();
  session::Trajectory3DBuffer trail{};

  [[nodiscard]] Trail* GetObjectPointer() { return this; }

  void SetInitialLine(math::Vec3 a, math::Vec3 b) { trail.set_initial_line(a, b); }

  void SetAlphaVariation(int value) { trail.decay = value; }

  void SetComplementCount(int count) { trail.subdivisions = count; }
};

struct Model: Object, script::DxMeshState<std::shared_ptr<Mesh>> {
  Model();

  [[nodiscard]] auto GetMesh() const { return mesh_; }

  [[nodiscard]] auto bone(std::wstring_view name) -> math::Mat4;
};

struct Text: Object, script::DxTextState<Label, text::TextInfo, runtime::TextBatch> {
  Text();

  void SetVertexColor(std::uint32_t value) { text_.color = value; }

  void measure();

  [[nodiscard]] int GetTotalWidth() {
    measure();
    return textInfo_.width;
  }

  [[nodiscard]] int GetTotalHeight() {
    measure();
    return textInfo_.height;
  }

  [[nodiscard]] std::vector<int> GetTextCountCU();
};

struct Sound: Object, script::DxSoundState {
  Sound();

  ~Sound() { stop_binding(); }

  Sound(Sound const&)            = delete;
  Sound(Sound&&)                 = delete;
  Sound& operator=(Sound const&) = delete;
  Sound& operator=(Sound&&)      = delete;
  bool   Load(std::wstring path);
};

struct EffectObject: Object {
  EffectObject();
};

struct FileObject: Object {
  explicit FileObject(Class type): Object(type) { requiresTick_ = false; }

  bool               OpenR(std::wstring const& path);
  bool               OpenW(std::wstring const& path);
  bool               Store();
  [[nodiscard]] auto size() const -> std::uint64_t;
};

struct Lines: FileObject, script::DxTextFileState {
  Lines();
};

struct Binary: FileObject, script::DxBinaryFileState {
  Binary();
};

using Entry = std::shared_ptr<Object>;
using Table = runtime::DxObjectManager<Entry, runtime::TextureRef, Effect>;

struct Objects: Table {
  Device*                                                           device{};
  std::optional<Callback<void(unsigned)>>                           retire_shot, retire_item;
  std::optional<Callback<void(bool)>>                               compact_bodies;
  std::optional<Callback<void()>>                                   active_step;
  std::optional<Callback<double(int, bool, std::optional<double>)>> body_axis;
  std::optional<Callback<void(int)>>                                deleted;
  std::optional<Callback<void(int, int)>>                           worked;
  std::optional<Callback<void(Entry const&)>>                       attached;

  explicit Objects(Device* context = nullptr, int capacity = 65536): dx::Table(capacity), device(context) {}

  ~Objects() { disconnect(); }

  Objects(Objects const&)            = delete;
  Objects(Objects&&)                 = delete;
  Objects& operator=(Objects const&) = delete;
  Objects& operator=(Objects&&)      = delete;

  void ReleaseShot(unsigned id) {
    if (retire_shot) (*retire_shot)(id);
  }

  void ReleaseItem(unsigned row) {
    if (retire_item) (*retire_item)(row);
  }

  void CompactBodies(bool all = false) {
    if (compact_bodies) (*compact_bodies)(all);
  }

  double BodyAxis(int id, bool y, std::optional<double> set = {}) { return body_axis ? (*body_axis)(id, y, set) : 0; }

  [[nodiscard]] bool Position(int id, math::Vec3& pos);
  int                AddSprite(std::int64_t owner);
  int                AddObject(Entry const&, bool active = true);
  void               AddObject(int, Entry const&, bool active = true);
  void               DeleteObject(int);
  void               DeleteObjectByScriptID(std::int64_t);
  void               ClearObject();
  void               WorkObject();
  void               WorkActive();
  void               PrepareRenderObject();
  void               DrawBucket(int, bool* cleared = nullptr);
  void               DrawSprite(unsigned);
  void               RenderObject();
};
}  // namespace engine::dx
