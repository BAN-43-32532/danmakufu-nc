export module dnc.engine.session.entities;
import std;
import dnc.engine.core.math;
export import dnc.engine.session.render_session;
import dnc.engine.session.render_types;
export import dnc.engine.sim.world;
import dnc.engine.audio.sound;
import dnc.engine.script.file;
export import dnc.engine.script.client;
export import dnc.engine.platform.input_map;
export import dnc.engine.core.callback;

// --- merged from engine/script/dx_objects.cppm ---

export namespace engine::script {
// Script TLX positions use pixel centers. Lit 3D vertices are already in model coordinates.
template<class Vertex>
struct DxVertices {
  std::span<Vertex> vertices;

  [[nodiscard]] auto valid(int index) const noexcept -> bool {
    return static_cast<std::size_t>(index) < vertices.size();
  }

  void tint(std::array<int, 3> rgb, std::optional<int> index = {}) const noexcept {
    auto color = [&](Vertex& v) {
      v.diffuse_color =
        session::set_color_b(session::set_color_g(session::set_color_r(v.diffuse_color, rgb[0]), rgb[1]), rgb[2]);
    };
    if (!index) std::ranges::for_each(vertices, color);
    else if (valid(*index)) color(vertices[*index]);
  }

  void alpha(int a, std::optional<int> index = {}) const noexcept {
    auto apply = [&](Vertex& v) { v.diffuse_color = session::set_color_a(v.diffuse_color, a); };
    if (!index) std::ranges::for_each(vertices, apply);
    else if (valid(*index)) apply(vertices[*index]);
  }

  void uv(int i, math::Vec2 value) const noexcept {
    if (valid(i)) vertices[i].texcoord = value;
  }

  void position(int i, math::Vec3 value) const noexcept {
    if (!valid(i)) return;
    if constexpr (std::same_as<Vertex, session::TransformedVertex>)
      vertices[i].position = {value.x - .5f, value.y - .5f, value.z, 1.f};
    else vertices[i].position = value;
  }

  [[nodiscard]] auto position(int i) const noexcept -> math::Vec3 {
    if (!valid(i)) return {};
    auto const& p = vertices[i].position;
    if constexpr (std::same_as<Vertex, session::TransformedVertex>) return {p.x + .5f, p.y + .5f, 0};
    else return p;
  }
};

template<class Buffer>
auto edit_vertices(Buffer& buffer) {
  using Vertex = std::remove_pointer_t<decltype(buffer.GetVertex(0))>;
  auto  count  = buffer.GetVertexCount();
  auto* ptr    = count > 0 ? buffer.GetVertex(0) : nullptr;
  return DxVertices<Vertex>{
    {ptr, ptr ? static_cast<std::size_t>(count) : 0u}
  };
}

struct DxObjectState {
  bool               requiresTick_{true}, bVisible_{true}, bDeleted_{}, bActive_{}, render_part_{}, primitive_part_{};
  int                idObject_{-1}, typeObject_{-1};
  unsigned           trace_generation{};
  std::int64_t       idScript_{-1};
  double             priRender_{.5};
  [[nodiscard]] auto priority_index(std::size_t count) const noexcept -> int;

  [[nodiscard]] auto GetObjectID() const noexcept -> int { return idObject_; }

  [[nodiscard]] auto GetObjectType() const noexcept -> int { return typeObject_; }

  [[nodiscard]] auto GetScriptID() const noexcept -> std::int64_t { return idScript_; }

  [[nodiscard]] auto IsDeleted() const noexcept -> bool { return bDeleted_; }

  [[nodiscard]] auto IsActive() const noexcept -> bool { return bActive_; }

  [[nodiscard]] auto IsVisible() const noexcept -> bool { return bVisible_; }

  [[nodiscard]] auto GetRenderPriority() const noexcept -> double { return priRender_; }

  void SetRenderPriority(double priority) noexcept { priRender_ = priority; }
};

struct DxRenderState {
  bool         bZWrite_{}, bZTest_{}, bFogEnable_{};
  int          modeCulling_{1}, typeBlend_{1}, idRelative_{-1};
  math::Vec3   position_{}, angle_{}, scale_{1, 1, 1};
  std::wstring nameRelativeBone_;

  math::Vec3 GetAngle() { return angle_; }

  math::Vec3 GetScale() { return scale_; }

  void SetPosition(math::Vec3 pos) { position_ = pos; }

  void SetAngle(math::Vec3 angle) { angle_ = angle; }

  void SetScale(math::Vec3 scale) { scale_ = scale; }

  int GetBlendType() { return typeBlend_; }

  void SetRelativeObject(int id, std::wstring bone) {
    idRelative_       = id;
    nameRelativeBone_ = std::move(bone);
  }
};

template<class Mesh>
struct DxMeshState {
  Mesh          mesh_{};
  int           time_{};
  std::wstring  anime_;
  std::uint32_t color_{0xffffffffu};
  bool          bCoordinate2D_{};

  void update_mesh(DxRenderState const& pose) {
    if (mesh_ == nullptr) return;
    mesh_->position_ = pose.position_;
    mesh_->angle_    = pose.angle_;
    mesh_->scale_    = pose.scale_;
    mesh_->color     = color_;
  }
};

template<class Shader>
struct DxShaderState {
  Shader shader_{};
};

template<class Text, class Info, class Renderer>
struct DxTextState {
  bool          bChange_{true}, bAutoCenter_{true};
  std::uint64_t atlas_epoch{};
  float         raster_scale{};
  Text          text_{};
  Info          textInfo_{};
  Renderer      objRender_{};
  math::Vec2    center_{};

  void update_text(std::uint64_t epoch, float scale) {
    if (!bChange_ && atlas_epoch == epoch && raster_scale == scale) return;
    textInfo_ = text_.GetTextInfo();
    if (textInfo_ == nullptr) {
      objRender_ = {};
      bChange_   = true;
      return;
    }
    objRender_   = text_.CreateRenderObject(textInfo_);
    atlas_epoch  = epoch;
    raster_scale = scale;
    bChange_     = objRender_ == nullptr;
  }

  void tint(std::array<int, 3> channels) {
    auto c = session::set_color_r(text_.GetVertexColor(), channels[0]);
    text_.SetVertexColor(session::set_color_b(session::set_color_g(c, channels[1]), channels[2]));
  }

  void SetText(std::wstring text) {
    text_.SetText(std::move(text));
    bChange_ = true;
  }

  std::wstring GetText() { return text_.GetText(); }

  void SetFontType(std::wstring const& type) {
    text_.SetFontType(type.c_str());
    bChange_ = true;
  }

  void SetFontSize(int size) {
    text_.SetFontSize(size);
    bChange_ = true;
  }

  void SetFontBold(bool bBold) { text_.SetFontBold(bBold); }

  void SetFontItalic(bool bItalic) {
    text_.SetFontItalic(bItalic);
    bChange_ = true;
  }

  void SetFontUnderLine(bool bLine) {
    text_.SetFontUnderLine(bLine);
    bChange_ = true;
  }

  void SetFontColorTop(int r, int g, int b) {
    text_.SetFontColorTop(opaque({r, g, b}));
    bChange_ = true;
  }

  void SetFontColorBottom(int r, int g, int b) {
    text_.SetFontColorBottom(opaque({r, g, b}));
    bChange_ = true;
  }

  void SetFontBorderWidth(int width) {
    text_.SetFontBorderWidth(width);
    bChange_ = true;
  }

  void SetFontBorderType(int type) {
    text_.SetFontBorderType(type);
    bChange_ = true;
  }

  void SetFontBorderColor(int r, int g, int b) {
    text_.SetFontBorderColor(opaque({r, g, b}));
    bChange_ = true;
  }

  void SetMaxWidth(int width) {
    text_.SetMaxWidth(width);
    bChange_ = true;
  }

  void SetMaxHeight(int height) {
    text_.SetMaxHeight(height);
    bChange_ = true;
  }

  void SetLinePitch(int pitch) {
    text_.SetLinePitch(pitch);
    bChange_ = true;
  }

  void SetSidePitch(int pitch) {
    text_.SetSidePitch(pitch);
    bChange_ = true;
  }

  void SetHorizontalAlignment(int value) {
    text_.SetHorizontalAlignment(value);
    bChange_ = true;
  }

  void SetVerticalAlignment(int value) {
    text_.SetVerticalAlignment(value);
    bChange_ = true;
  }

  void SetPermitCamera(bool bPermit) { text_.SetPermitCamera(bPermit); }

  void SetSyntacticAnalysis(bool bEnable) { text_.SetSyntacticAnalysis(bEnable); }

  static auto opaque(std::array<int, 3> rgb) noexcept -> std::uint32_t {
    return 0xff000000u
         | ((static_cast<unsigned>(rgb[0]) & 255U) << 16U)
         | ((static_cast<unsigned>(rgb[1]) & 255U) << 8U)
         | (static_cast<unsigned>(rgb[2]) & 255U);
  }
};

struct DxSoundState {
  runtime::Player                      player_;
  runtime::SoundPlayerState::PlayStyle style_{};

  [[nodiscard]] auto GetPlayer() const -> runtime::Player { return player_; }

  auto GetStyle() noexcept -> runtime::SoundPlayerState::PlayStyle& { return style_; }

  bool load(std::wstring path, auto acquire) {
    // A reload replaces the binding. Only destroying a binding stops the current player.
    player_ = path.empty() ? runtime::Player{} : acquire(std::move(path));
    return player_ != nullptr;
  }

  void stop_binding() {
    if (player_ && !player_->Delete()) player_.reset();
  }

  [[nodiscard]] auto play() -> bool { return player_ && player_->Play(style_); }
};

struct DxTextFileState {
  ScriptTextFile file_;

  [[nodiscard]] auto GetLineCount() const -> int {
    return static_cast<int>(std::min<std::size_t>(file_.line_count(), std::numeric_limits<int>::max()));
  }

  [[nodiscard]] auto GetLine(int index) const -> std::string { return std::string(file_.line(index)); }

  void AddLine(std::string line) { file_.add_line(std::move(line)); }

  void ClearLine() { file_.clear_lines(); }
};

struct DxBinaryFileState {
  ScriptBinaryFile file;
  unsigned         code{};

  [[nodiscard]] auto IsReadableSize(int n) const noexcept -> bool {
    return n >= 0 && file.readable(static_cast<std::size_t>(n));
  }
};

class SoundReservations {
  struct Pending {
    runtime::Player                      player;
    runtime::SoundPlayerState::PlayStyle style{};
  };

 protected:
  std::map<std::wstring, Pending> mapReservedSound_;

 public:
  void               reserve(runtime::Player const& player, runtime::SoundPlayerState::PlayStyle const& style);
  void               cancel(runtime::Player const& player);
  [[nodiscard]] auto flush_sounds() -> bool;
};

template<class Entry, class TextureRef, class ShaderRef>
class DxObjectTable: public session::ScenePool<Entry, TextureRef, ShaderRef>, public SoundReservations {
  using Base = session::ScenePool<Entry, TextureRef, ShaderRef>;
  std::vector<world::Handle> tickets_;
  std::uint64_t              revision_{};

 public:
  using Base::Base;
  using Base::buckets_;
  using Base::legacy_;
  using Base::properties_;
  using Base::props_;
  using Base::sprites_;
  using Base::world_;
  using View    = typename Base::View;
  using Columns = typename Base::Columns;

  struct SpriteRow: View {
    using View::cols;
    using View::row;
    using View::set_alpha;
    using View::set_color;
    using View::set_dest_center;
    using View::set_dest_rect;
    using View::set_primitive_type;
    using View::set_source_rect;
    using View::set_vertex_alpha;
    using View::set_vertex_color;
    using View::set_vertex_count;
    using View::set_vertex_position;
    using View::set_vertex_uv;
    using View::vertex_count;
    using View::vertex_position;

    int GetVertexCount() const { return vertex_count(); }

    void SetVertexCount(int n) { set_vertex_count(n); }

    void SetPrimitiveType(int t) { set_primitive_type(t); }

    auto GetTexture() const -> TextureRef const& { return cols.texture[row]; }

    void SetTextureData(TextureRef data) { cols.texture[row] = std::move(data); }

    void SetTexture(auto const& t) { SetTextureData(t != nullptr ? t->SharedData() : nullptr); }

    void SetVertexPosition(int i, float x, float y, float z = 1) { set_vertex_position(i, x, y, z); }

    void SetVertexUV(int i, float u, float v) { set_vertex_uv(i, u, v); }

    math::Vec3 GetVertexPosition(int i) const { return vertex_position(i); }

    void SetVertexColor(int i, int r, int g, int b) { set_vertex_color(i, r, g, b); }

    void SetVertexAlpha(int i, int a) { set_vertex_alpha(i, a); }

    void SetAlpha(int a) { set_alpha(a); }

    void SetColor(int r, int g, int b) { set_color(r, g, b); }

    void SetSourceRect(auto const& r) {
      if (auto* image = GetTexture().get(); image && image->GetWidth() > 0 && image->GetHeight() > 0)
        set_source_rect(
          r.left,
          r.top,
          r.right,
          r.bottom,
          static_cast<float>(image->GetWidth()),
          static_cast<float>(image->GetHeight())
        );
    }

    void SetDestinationRect(auto const& r) { set_dest_rect(r.left, r.top, r.right, r.bottom); }

    void SetDestinationCenter() {
      if (auto* image = GetTexture().get(); image && image->GetWidth() > 0 && image->GetHeight() > 0)
        set_dest_center(image->GetWidth(), image->GetHeight());
    }
  };

  using Slot = engine::world::Slot;

  Slot Resolve(unsigned id) { return world_.resolve(id); }

  SpriteRow Row(Slot slot) {
    return {
      View{sprites_, slot.row}
    };
  }

  bool Sprite(unsigned id) const { return world_.kind(id) == engine::world::Kind::sprite; }

  SpriteRow Row(unsigned id) { return Row(Resolve(id)); }

  bool Exists(unsigned id) const { return this->exists(id); }

  [[nodiscard]] auto acquire(unsigned id) const -> Entry {
    return world_.kind(id) == world::Kind::legacy ? legacy_[id] : Entry{};
  }

  auto insert_object(Entry const& obj, bool active, auto attach) -> int {
    if (obj == nullptr) return -1;
    auto id = this->add_legacy(obj);
    attach(obj, static_cast<int>(id));
    if (active && world_.kind(id) == world::Kind::legacy) {
      obj->bActive_ = true;
      world_.activate(id, obj->requiresTick_);
    }
    return static_cast<int>(id);
  }

  void activate_object(unsigned id, bool active) {
    if (world_.kind(id) != world::Kind::legacy) return this->activate(id, active);
    auto obj = acquire(id);
    if (obj == nullptr || obj->IsDeleted() || obj->IsActive() == active) return;
    obj->bActive_ = active;
    this->activate(id, active, obj->requiresTick_);
  }

  void erase_object(unsigned id, auto retire) {
    if (!this->exists(id)) return;
    auto slot  = world_.resolve(id);
    auto token = world_.current(id);
    properties_.release(props_[id]);
    auto keep = acquire(id);
    if (keep != nullptr) {
      if (keep->bDeleted_) return;
      keep->bDeleted_ = true;
    }
    if (slot.kind() == world::Kind::sprite) sprites_.erase(slot.row);
    else retire(slot, keep);
    if (!world_.valid(id, token)) return;
    if (world_.erase(id)) {
      if (slot.kind() == world::Kind::legacy) legacy_[id] = Entry{};
      else world_.recycle(id);
    }
  }

  void work_active(bool trace, auto visit) {
    for (std::size_t row = 0; row < world_.count(trace); ++row) {
      auto id = world_.ordered(world_.work(row, trace));
      if (!this->exists(id)) continue;
      auto keep = acquire(id);
      if (keep != nullptr && keep->IsDeleted()) continue;
      visit(id, world_.current(id), world_.kind(id), keep);
    }
  }

  auto prepare_render() -> std::optional<double> {
    ++revision_;
    auto invalid = this->prepare([](Entry& e) { return e != nullptr && e->IsVisible(); }, [](Entry& e) {
      return e->GetRenderPriority();
    });
    if (invalid) return invalid;
    // An earlier render callback can recycle a future id without rebuilding the priority buckets.
    for (auto const& bucket: buckets_.buckets())
      for (auto id: bucket) {
        if (id >= tickets_.size()) tickets_.resize(world_.capacity());
        tickets_[id] = world_.current(id);
      }
    return {};
  }

  void draw_bucket(std::size_t index, auto draw) {
    auto start = revision_;
    for (std::size_t row = 0; revision_ == start && index < buckets_.size() && row < buckets_.bucket(index).size();
         ++row) {
      auto id = buckets_.bucket(index)[row];
      if (id >= tickets_.size() || !world_.valid(id, tickets_[id])) continue;
      auto keep = acquire(id);
      draw(id, world_.kind(id), keep);
    }
    if (start == revision_ && index < buckets_.size()) buckets_.bucket(index).clear();
  }

  void draw_passes(auto draw) {
    for (std::size_t i = 0; i < buckets_.size(); ++i) {
      auto priority = static_cast<int>(i);
      auto shader   = buckets_.shader_at(priority);
      if (shader != nullptr) shader->Begin();
      draw(priority);
      if (shader != nullptr) shader->End();
    }
  }

  void reset_table() {
    ++revision_;
    tickets_.clear();
    mapReservedSound_.clear();
    legacy_.clear();
    this->reset_columns();
  }
};
}  // namespace engine::script

// --- merged from engine/runtime/objects.cppm ---

export namespace engine::runtime {
template<class Entry, class Texture, class Shader>
class DxObjectManager: public script::DxObjectTable<Entry, Texture, Shader> {
  using Table   = script::DxObjectTable<Entry, Texture, Shader>;
  using Pointer = decltype(std::declval<Entry const&>().operator->());
  // A detached object can keep a vacant id reserved until its last external owner goes away.
  std::vector<Pointer> shells_;

 public:
  using Table::buckets_;
  using Table::legacy_;
  using Table::props_;
  using Table::Resolve;
  using Table::Sprite;
  using Table::sprites_;
  using Table::Table;
  using Table::world_;
  using Slot = world::Slot;
  int item_code{}, shot_code{};

  [[nodiscard]] int GetMaxObject() const noexcept { return this->limit_; }

  void SetMaxObject(int max) { this->set_limit(max); }

  [[nodiscard]] int GetAliveObjectCount() const noexcept {
    return static_cast<int>(world_.capacity() - world_.unused());
  }

  void EnsureSpace() { this->ensure_space(); }

  [[nodiscard]] auto GetValidObjectIdentifier() { return this->valid_ids(); }

  [[nodiscard]] auto GetObject(int id) const -> Entry {
    return id < 0 ? Entry{} : this->acquire(static_cast<unsigned>(id));
  }

  [[nodiscard]] auto Legacy(unsigned id, Slot slot) const -> Pointer {
    if (slot.kind() != world::Kind::legacy || id >= legacy_.size()) return nullptr;
    return legacy_[id].operator->();
  }

  [[nodiscard]] auto GetObjectPointer(unsigned id) -> Pointer { return Legacy(id, Resolve(id)); }

  [[nodiscard]] bool Shot(unsigned id) const { return world_.kind(id) == world::Kind::shot; }

  [[nodiscard]] bool Item(unsigned id) const { return world_.kind(id) == world::Kind::item; }

  [[nodiscard]] bool Body(unsigned id) const { return Item(id) || Shot(id); }

  [[nodiscard]] unsigned Index(unsigned id) const { return world_.row(id); }

  [[nodiscard]] int shot_type(int id) const {
    if (id < 0 || !Shot(static_cast<unsigned>(id))) return -1;
    return shot_code + static_cast<int>(this->shots_.form(Index(static_cast<unsigned>(id))));
  }

  auto& DrawData(Slot slot) { return this->draw_data(slot); }

  auto& DrawData(unsigned id) { return DrawData(Resolve(id)); }

  auto& BodyColor(Slot slot) { return DrawData(slot).color[slot.row]; }

  void BodyAlpha(Slot slot, int a) { BodyColor(slot) = session::set_color_a(BodyColor(slot), a); }

  unsigned& Props(unsigned id) { return props_[id]; }

  auto* RenderAt(int id) {
    if (id < 0) return static_cast<decltype(std::declval<Pointer>()->RenderPart())>(nullptr);
    auto* obj = GetObjectPointer(static_cast<unsigned>(id));
    return obj ? obj->RenderPart() : nullptr;
  }

  bool Renderable(int id) {
    if (id < 0) return false;
    auto s = Resolve(static_cast<unsigned>(id));
    return s.body() || s.kind() == world::Kind::sprite || RenderAt(id);
  }

  auto ShaderAt(int id) -> Shader {
    if (id < 0) return {};
    auto s = Resolve(static_cast<unsigned>(id));
    if (s.body()) return DrawData(s).shader[s.row];
    if (s.kind() == world::Kind::sprite) return sprites_.shader[s.row];
    auto* render = RenderAt(id);
    return render ? render->GetShader() : Shader{};
  }

  void SetObjectShader(int id, Shader shader) {
    if (id < 0) return;
    auto s = Resolve(static_cast<unsigned>(id));
    if (s.body()) DrawData(s).shader[s.row] = shader;
    else if (s.kind() == world::Kind::sprite) sprites_.shader[s.row] = shader;
    else if (auto* render = RenderAt(id)) render->SetShader(shader);
  }

  void Primitive(int id, auto&& apply) {
    if (id < 0) return;
    if (Sprite(static_cast<unsigned>(id))) {
      auto sprite = this->Row(static_cast<unsigned>(id));
      apply(&sprite);
    } else if (auto* obj = GetObjectPointer(static_cast<unsigned>(id)))
      if (auto* prim = obj->PrimPart()) apply(prim);
  }

  void detach(unsigned id) {
    if (id < shells_.size())
      if (auto* old = std::exchange(shells_[id], nullptr)) old->SetObjectManager(nullptr);
  }

  void disconnect() {
    for (auto* obj: shells_)
      if (obj) obj->SetObjectManager(nullptr);
    shells_.clear();
  }

  void recycle(Pointer object) {
    if (!object || object->idObject_ < 0) return;
    auto id = static_cast<unsigned>(object->idObject_);
    if (id < shells_.size() && shells_[id] == object) {
      shells_[id] = nullptr;
      world_.recycle(id);
    }
  }

  void attach(auto* host, Pointer object, unsigned id) {
    if (!object || id >= world_.capacity()) return;
    if (id >= shells_.size()) shells_.resize(static_cast<std::size_t>(id) + 1);
    if (shells_[id] != object) detach(id);
    shells_[id]              = object;
    object->idObject_        = static_cast<int>(id);
    object->trace_generation = world_.current(id).generation;
    object->SetObjectManager(host);
  }

  auto insert(auto* host, Entry const& entry, bool active) -> int {
    return this->insert_object(entry, active, [&](Entry const& obj, int id) {
      if (id >= 0) attach(host, obj.operator->(), static_cast<unsigned>(id));
    });
  }

  void assign(auto& host, unsigned id, Entry const& obj, bool active) {
    if (obj == nullptr) return;
    if (!world_.capacity()) this->grow(this->limit_);
    if (id >= world_.capacity()) return;
    this->properties_.release(Props(id));
    if (Sprite(id)) sprites_.erase(Index(id));
    if (Shot(id)) host.ReleaseShot(id);
    else if (Item(id)) host.ReleaseItem(Index(id));
    if (world_.assign(id)) ++this->totalObjectCreateCount_;
    legacy_[id] = obj;
    attach(&host, obj.operator->(), id);
    if (active) {
      obj->bActive_ = true;
      world_.activate(id, obj->requiresTick_);
    }
  }

  void ActivateObject(int id, bool active) { this->activate_object(id, active); }

  void erase_owned(std::int64_t script_id, auto remove) {
    if (script_id != -1)
      this->delete_by_script_id(script_id, [](Entry const& obj) { return obj->GetScriptID(); }, remove);
  }

  void release_all(auto& host, auto stop) {
    disconnect();
    for (unsigned id = 0; id < world_.capacity(); ++id) {
      if (Shot(id)) host.ReleaseShot(id);
      else if (Item(id)) host.ReleaseItem(Index(id));
    }
    this->mapReservedSound_.clear();
    for (auto const& obj: legacy_)
      if (obj != nullptr) stop(obj);
    host.CompactBodies(true);
    this->reset_table();
  }

  [[nodiscard]] bool update(auto& host, auto active) {
    this->compact([](Entry& obj) {
      if (obj == nullptr) return false;
      obj = Entry{};
      return true;
    });
    host.CompactBodies();
    active();
    return this->flush_sounds();
  }

  int GetRenderBucketCapacity() const { return static_cast<int>(buckets_.size()); }

  void SetRenderBucketCapacity(int count) {
    if (count > 0) buckets_.resize(static_cast<std::size_t>(count));
  }

  void ClearRenderObject() { buckets_.clear_buckets(); }

  void SetShader(Shader shader, double start, double end) { buckets_.set_shader_range(shader, start, end); }

  void ResetShader() { buckets_.reset_all_shaders(); }

  void ResetShader(double start, double end) { buckets_.reset_shader_range(start, end); }

  auto GetShader(int index) -> Shader { return buckets_.shader_at(index); }

  void ReserveSound(Player const& player, SoundPlayerState::PlayStyle const& style) { this->reserve(player, style); }

  void DeleteReservedSound(Player const& player) { this->cancel(player); }

  void SetFogParam(bool enabled, std::uint32_t color, float start, float end) {
    buckets_.set_fog(enabled, color, start, end);
  }

  [[nodiscard]] std::int64_t GetTotalObjectCreateCount() const noexcept { return this->totalObjectCreateCount_; }

  [[nodiscard]] bool IsFogEnable() const noexcept { return buckets_.fog_enabled_; }

  [[nodiscard]] auto GetFogColor() const { return buckets_.fog_color_; }

  [[nodiscard]] float GetFogStart() const { return buckets_.fog_start_; }

  [[nodiscard]] float GetFogEnd() const { return buckets_.fog_end_; }
};
}  // namespace engine::runtime

// --- merged from engine/runtime/drawables.cppm ---

export namespace engine::dx {
struct Device;

struct Rectangle {
  int left{}, top{}, right{}, bottom{};
};
enum class ImageRequest : std::uint8_t { file, background, target, named, canonical };

struct Texture {
  Device*             device{};
  runtime::TextureRef data;

  [[nodiscard]] auto SharedData() const -> runtime::TextureRef { return data; }

  [[nodiscard]] int GetWidth() const { return data ? data->GetWidth() : 0; }

  [[nodiscard]] int GetHeight() const { return data ? data->GetHeight() : 0; }

  [[nodiscard]] session::Extent extent() const { return {GetWidth(), GetHeight()}; }

  bool request(std::wstring const&, ImageRequest);

  bool CreateFromFile(std::wstring const& path) { return request(path, ImageRequest::file); }

  bool CreateFromFileInLoadThread(std::wstring const& path) { return request(path, ImageRequest::background); }

  bool CreateRenderTarget(std::wstring const& name) { return request(name, ImageRequest::target); }
};

using Image = std::shared_ptr<Texture>;

struct Shader: runtime::ShaderHost {
  Device*                             device{};
  std::shared_ptr<preload::GpuEffect> effect;
  bool                                CreateFromFile(std::wstring const&);
  void                                Begin(int pass = 0);
  void                                End();

  void SetTechnique(std::string name) { technique(std::move(name)); }

  void SetTexture(std::string name, Image const& image) { texture(std::move(name), image ? image->data : nullptr); }

  void SetFloat(std::string key, float value) { set(std::move(key), value); }

  void SetMatrix(std::string key, math::Mat4 const& value) { set(std::move(key), value); }

  void SetMatrixArray(std::string key, std::vector<math::Mat4> const& value) { set(std::move(key), value); }

  void SetVector(std::string key, math::Vec4 value) { set(std::move(key), value); }

  void SetFloatArray(std::string key, std::vector<float> const& value) { set(std::move(key), value); }
};

using Effect = std::shared_ptr<Shader>;

struct Mesh: runtime::MeshInstance {
  Device*      device{};
  bool         skinned{};
  std::wstring path_;
  Effect       shader_, skin;
  bool         CreateFromFile(std::wstring const&);
};

struct Camera {
  session::Camera3D* projection{};
  session::Camera2D* plane{};

  [[nodiscard]] math::Vec2 TransformCoordinateTo2D(math::Vec3 p) const {
    return projection ? projection->project(p) : math::Vec2{};
  }

  void Reset() {
    if (plane && projection) plane->reset(projection->screen);
  }
};

struct TextGeometry {
  text::TextInfo     info;
  runtime::TextBatch batch;
};

struct Device {
  std::optional<Callback<int(std::wstring_view)>>                                        units;
  runtime::Services                                                                      services{};
  runtime::ClientServices                                                                client{};
  Camera                                                                                 camera{};
  Image                                                                                  target;
  shader::PassStack<Shader*>                                                             passes;
  std::optional<Callback<runtime::TextureRef(std::wstring const&, ImageRequest)>>        image;
  std::optional<Callback<runtime::Player(std::wstring const&, bool)>>                    sound;
  std::optional<Callback<bool(Mesh&, std::wstring const&)>>                              model;
  std::optional<Callback<bool(Shader&, std::wstring const&)>>                            program;
  std::optional<Callback<std::wstring()>>                                                last_error;
  std::optional<Callback<bool(std::wstring const&)>>                                     font;
  std::optional<Callback<TextGeometry(std::wstring const&, text::LayoutOptions const&)>> layout;
  std::optional<Callback<input::VirtualKey*(int)>>                                       key;
  std::optional<Callback<math::Vec2()>>                                                  mouse;
  std::optional<Callback<void(Texture*, std::wstring const&, Rectangle const&)>>         save;
  std::optional<Callback<void(session::VertexStream)>>                                   observe;
  std::optional<Callback<void(std::wstring const&)>>                                     failure;
  std::optional<Callback<void(Image const&)>>                                            select;

  [[nodiscard]] runtime::TextureRef AcquireCanonical(std::wstring const& path) const {
    return image ? (*image)(path, ImageRequest::canonical) : nullptr;
  }

  [[nodiscard]] auto Version() const noexcept -> std::uint64_t {
    return services.textures ? services.textures->version() : 0;
  }

  [[nodiscard]] auto GetTextureData(std::wstring const& path) const -> runtime::TextureRef {
    return services.textures ? services.textures->find(path) : nullptr;
  }

  [[nodiscard]] Image GetTexture(std::wstring const& path);

  [[nodiscard]] runtime::Player GetPlayer(std::wstring const& path, bool create = false) const {
    return sound ? (*sound)(path, create) : nullptr;
  }

  [[nodiscard]] auto GetLastError() const -> std::wstring { return last_error ? (*last_error)() : std::wstring{}; }

  [[nodiscard]] bool AddFontFromFile(std::wstring const& path) const { return font && (*font)(path); }

  [[nodiscard]] auto GetVirtualKey(int id) const -> input::VirtualKey* { return key ? (*key)(id) : nullptr; }

  [[nodiscard]] int GetVirtualKeyState(int id) const {
    auto* k = GetVirtualKey(id);
    return k ? k->GetKeyState() : 0;
  }

  [[nodiscard]] auto GetMousePosition() const -> math::Vec2 { return mouse ? (*mouse)() : math::Vec2{}; }

  [[nodiscard]] int GetScreenWidth() const { return services.graphics ? services.graphics->width : 0; }

  [[nodiscard]] int GetScreenHeight() const { return services.graphics ? services.graphics->height : 0; }

  [[nodiscard]] bool rendering() const { return services.graphics && services.graphics->active(); }

  [[nodiscard]] bool IsPixelShaderSupported(int major, int minor) const {
    return rendering() && (major < 3 || (major == 3 && minor == 0));
  }

  [[nodiscard]] auto GetCamera() -> Camera* {
    camera = {services.camera, services.camera2d};
    return &camera;
  }

  [[nodiscard]] auto GetCamera2D() -> Camera* { return GetCamera(); }

  [[nodiscard]] Image GetRenderTarget() const { return target; }

  void SetRenderTarget(Image const&);
  void ClearRenderTarget();

  void save_surface(Texture* texture, std::wstring const& path, Rectangle const* rect) {
    if (save && rect) (*save)(texture, path, *rect);
  }

  void draw(session::VertexStream, runtime::TextureEntry const*, Effect const&);
  void activate(Shader*, int);
};

struct Label {
  text::LayoutOptions options{};
  std::wstring        text;
  std::uint32_t       color{0xffffffffu};
  bool                camera{true};
  Label();

  void SetText(std::wstring s) { text = std::move(s); }

  [[nodiscard]] auto GetText() const -> std::wstring const& { return text; }

  void SetFontType(std::wstring_view name);

  void SetFontSize(int size) { options.font.height = size; }

  void SetFontBold(bool value) { options.font.weight = value ? 700 : 400; }

  void SetFontItalic(bool value) { options.font.italic = value; }

  void SetFontUnderLine(bool value) { options.font.underline = value; }

  void SetFontColorTop(std::uint32_t value) { options.font.top = value; }

  void SetFontColorBottom(std::uint32_t value) { options.font.bottom = value; }

  void SetFontBorderWidth(int value) { options.font.thickness = value; }

  void SetFontBorderType(int value) { options.font.border = static_cast<text::Border>(value); }

  void SetFontBorderColor(std::uint32_t value) { options.font.edge = value; }

  void SetVertexColor(std::uint32_t value) { color = value; }

  [[nodiscard]] auto GetVertexColor() const { return color; }

  void SetPermitCamera(bool value) { camera = value; }

  void SetSyntacticAnalysis(bool value) { options.markup = value; }

  void SetMaxWidth(int value) { options.width = value; }

  void SetMaxHeight(int value) { options.height = value; }

  void SetLinePitch(int value) { options.leading = value; }

  void SetSidePitch(int value) { options.spacing = value; }

  void SetHorizontalAlignment(int value) { options.horizontal = static_cast<text::Align>(value); }

  void SetVerticalAlignment(int value) { options.vertical = static_cast<text::Align>(value); }
};
}  // namespace engine::dx

// --- merged from engine/runtime/entities.cppm ---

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
