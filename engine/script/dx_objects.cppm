export module dnc.engine.script.dx_objects;
import std;
import dnc.engine.math;
import dnc.engine.scene;
import dnc.engine.render_types;
import dnc.engine.world;
import dnc.engine.runtime.sound;
import dnc.engine.script.file;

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
