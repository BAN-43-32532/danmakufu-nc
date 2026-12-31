export module dnc.engine.session.entity;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.math;
export import dnc.engine.session.render_session;
import dnc.engine.session.render_type;
export import dnc.engine.sim.world;
import dnc.engine.audio.sound;
import dnc.engine.script.file;
export import dnc.engine.script.client;
export import dnc.engine.platform.input_map;
export import dnc.engine.core.callback;

namespace ranges = std::ranges;

// --- merged from engine/script/dx_objects.cppm ---

export namespace engine::script {
// Script TLX positions use pixel centers. Lit 3D vertices are already in model coordinates.
template<class Vertex>
struct DxVertices {
  std::span<Vertex> vertices;

  [[nodiscard]] auto valid(int index) const noexcept -> bool {
    return static_cast<std::size_t>(index) < vertices.size();
  }

  auto tint(std::array<int, 3> rgb, std::optional<int> index = {}) const noexcept -> void {
    auto color = [&](Vertex& v) {
      v.diffuse_color =
        session::set_color_b(session::set_color_g(session::set_color_r(v.diffuse_color, rgb[0]), rgb[1]), rgb[2]);
    };
    if (!index) ranges::for_each(vertices, color);
    else if (valid(*index)) color(vertices[static_cast<unsigned>(*index)]);
  }

  auto alpha(int a, std::optional<int> index = {}) const noexcept -> void {
    auto apply = [&](Vertex& v) { v.diffuse_color = session::set_color_a(v.diffuse_color, a); };
    if (!index) ranges::for_each(vertices, apply);
    else if (valid(*index)) apply(vertices[static_cast<unsigned>(*index)]);
  }

  auto uv(int i, math::Vec2 value) const noexcept -> void {
    if (valid(i)) vertices[static_cast<unsigned>(i)].texcoord = value;
  }

  auto position(int i, math::Vec3 value) const noexcept -> void {
    if (!valid(i)) return;
    if constexpr (std::same_as<Vertex, session::TransformedVertex>)
      vertices[static_cast<unsigned>(i)].position = {value.x - .5f, value.y - .5f, value.z, 1.f};
    else vertices[static_cast<unsigned>(i)].position = {value.x - .5f, value.y - .5f, value.z};
  }

  [[nodiscard]] auto position(int i) const noexcept -> math::Vec3 {
    if (!valid(i)) return {};
    auto const& p = vertices[static_cast<unsigned>(i)].position;
    if constexpr (std::same_as<Vertex, session::TransformedVertex>) return {p.x + .5f, p.y + .5f, 0};
    else return {p.x + .5f, p.y + .5f, p.z};
  }
};

template<class Buffer>
auto edit_vertices(Buffer& buffer) {
  using Vertex = std::remove_pointer_t<decltype(buffer.get_vertex(0))>;
  auto  count  = buffer.get_vertex_count();
  auto* ptr    = count > 0 ? buffer.get_vertex(0) : nullptr;
  return DxVertices<Vertex>{
    {ptr, ptr ? static_cast<std::size_t>(count) : 0u}
  };
}

struct DxObjectState {
  bool         requires_tick_{true}, b_visible_{true}, b_deleted_{}, b_active_{}, render_part_{}, primitive_part_{};
  int          id_object_{-1}, type_object_{-1};
  unsigned     trace_generation{};
  std::int64_t id_script_{-1};
  double       pri_render_{.5};
  [[nodiscard]] auto priority_index(std::size_t count) const noexcept -> int;

  [[nodiscard]] auto get_object_id() const noexcept -> int { return id_object_; }

  [[nodiscard]] auto get_object_type() const noexcept -> int { return type_object_; }

  [[nodiscard]] auto get_script_id() const noexcept -> std::int64_t { return id_script_; }

  [[nodiscard]] auto is_deleted() const noexcept -> bool { return b_deleted_; }

  [[nodiscard]] auto is_active() const noexcept -> bool { return b_active_; }

  [[nodiscard]] auto is_visible() const noexcept -> bool { return b_visible_; }

  [[nodiscard]] auto get_render_priority() const noexcept -> double { return pri_render_; }

  auto set_render_priority(double priority) noexcept -> void { pri_render_ = priority; }
};

struct DxRenderState {
  bool        b_z_write_{}, b_z_test_{}, b_fog_enable_{};
  int         mode_culling_{1}, type_blend_{1}, id_relative_{-1};
  math::Vec3  position_{}, angle_{}, scale_{1, 1, 1};
  std::string name_relative_bone_;

  auto angle_value() -> math::Vec3 { return angle_; }

  auto get_scale() -> math::Vec3 { return scale_; }

  auto set_position(math::Vec3 pos) -> void { position_ = pos; }

  auto set_rotation_vector(math::Vec3 angle) -> void { angle_ = angle; }

  auto set_scale(math::Vec3 scale) -> void { scale_ = scale; }

  auto get_blend_type() -> int { return type_blend_; }

  auto set_relative_object(int id, std::string bone) -> void {
    id_relative_        = id;
    name_relative_bone_ = std::move(bone);
  }
};

template<class Mesh>
struct DxMeshState {
  Mesh          mesh_{};
  int           time_{};
  std::string   anime_;
  std::uint32_t color_{0xffffffffu};
  bool          b_coordinate_2d_{};

  auto update_mesh(DxRenderState const& pose) -> void {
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
  bool          b_change_{true}, b_auto_center_{true};
  std::uint64_t atlas_epoch{};
  float         raster_scale{};
  Text          text_{};
  Info          text_info_{};
  Renderer      obj_render_{};
  math::Vec2    center_{};

  auto update_text(std::uint64_t epoch, float scale) -> void {
    if (!b_change_ && atlas_epoch == epoch && raster_scale == scale) return;
    text_info_ = text_.get_text_info();
    if (text_info_ == nullptr) {
      obj_render_ = {};
      b_change_   = true;
      return;
    }
    obj_render_  = text_.create_render_object(text_info_);
    atlas_epoch  = epoch;
    raster_scale = scale;
    b_change_    = obj_render_ == nullptr;
  }

  auto tint(std::array<int, 3> channels) -> void {
    auto c = session::set_color_r(text_.get_vertex_color(), channels[0]);
    text_.set_vertex_tint(session::set_color_b(session::set_color_g(c, channels[1]), channels[2]));
  }

  auto set_text(std::string text) -> void {
    text_.set_text(std::move(text));
    b_change_ = true;
  }

  auto get_text() -> std::string { return text_.get_text(); }

  auto set_font_type(std::string const& type) -> void {
    text_.set_font_type(type.c_str());
    b_change_ = true;
  }

  auto set_font_size(int size) -> void {
    text_.set_font_size(size);
    b_change_ = true;
  }

  auto set_font_bold(bool b_bold) -> void {
    text_.set_font_bold(b_bold);
    b_change_ = true;
  }

  auto set_font_italic(bool b_italic) -> void {
    text_.set_font_italic(b_italic);
    b_change_ = true;
  }

  auto set_font_under_line(bool b_line) -> void {
    text_.set_font_under_line(b_line);
    b_change_ = true;
  }

  auto set_font_color_top(int r, int g, int b) -> void {
    text_.set_font_color_top(opaque({r, g, b}));
    b_change_ = true;
  }

  auto set_font_color_bottom(int r, int g, int b) -> void {
    text_.set_font_color_bottom(opaque({r, g, b}));
    b_change_ = true;
  }

  auto set_font_border_width(int width) -> void {
    text_.set_font_border_width(width);
    b_change_ = true;
  }

  auto set_font_border_type(int type) -> void {
    text_.set_font_border_type(type);
    b_change_ = true;
  }

  auto set_font_border_color(int r, int g, int b) -> void {
    text_.set_font_border_color(opaque({r, g, b}));
    b_change_ = true;
  }

  auto set_max_width(int width) -> void {
    text_.set_max_width(width);
    b_change_ = true;
  }

  auto set_max_height(int height) -> void {
    text_.set_max_height(height);
    b_change_ = true;
  }

  auto set_line_pitch(int pitch) -> void {
    text_.set_line_pitch(pitch);
    b_change_ = true;
  }

  auto set_side_pitch(int pitch) -> void {
    text_.set_side_pitch(pitch);
    b_change_ = true;
  }

  auto set_horizontal_alignment(int value) -> void {
    text_.set_horizontal_alignment(value);
    b_change_ = true;
  }

  auto set_vertical_alignment(int value) -> void {
    text_.set_vertical_alignment(value);
    b_change_ = true;
  }

  auto set_permit_camera(bool b_permit) -> void { text_.set_permit_camera(b_permit); }

  auto set_syntactic_analysis(bool b_enable) -> void {
    text_.set_syntactic_analysis(b_enable);
    b_change_ = true;
  }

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

  [[nodiscard]] auto get_player() const -> runtime::Player { return player_; }

  auto play_style_ref() noexcept -> runtime::SoundPlayerState::PlayStyle& { return style_; }

  auto load(std::string path, auto acquire) -> bool {
    // A reload replaces the binding. Only destroying a binding stops the current player.
    player_ = path.empty() ? runtime::Player{} : acquire(std::move(path));
    return player_ != nullptr;
  }

  auto stop_binding() -> void {
    if (player_ && !player_->mark_for_deletion()) player_.reset();
  }

  [[nodiscard]] auto play() -> bool { return player_ && player_->start_voice_playback(style_); }
};

struct DxTextFileState {
  ScriptTextFile file_;

  [[nodiscard]] auto get_line_count() const -> int {
    return static_cast<int>(ranges::min(
      static_cast<std::size_t>(file_.line_count()), static_cast<std::size_t>(std::numeric_limits<int>::max())
    ));
  }

  [[nodiscard]] auto get_line(int index) const -> std::wstring { return std::wstring(file_.line(index)); }

  auto append_text_line(std::wstring line) -> void { file_.add_line(std::move(line)); }

  auto clear_line() -> void { file_.clear_lines(); }
};

struct DxBinaryFileState {
  ScriptBinaryFile file;
  unsigned         code{};

  [[nodiscard]] auto is_readable_size(int n) const noexcept -> bool {
    return n >= 0 && file.readable(static_cast<std::size_t>(n));
  }
};

class SoundReservations {
  struct Pending {
    runtime::Player                      player;
    runtime::SoundPlayerState::PlayStyle style{};
  };

 protected:
  std::map<std::string, Pending> map_reserved_sound_;

 public:
  [[nodiscard]] auto reserved(runtime::Player const& player) const -> bool {
    return player && map_reserved_sound_.contains(player->reservation_key());
  }

  // Explicit SX Stop addresses the path. Destruction cancels only the owning player.
  auto cancel_path(runtime::Player const& player) -> void {
    if (player) map_reserved_sound_.erase(player->reservation_key());
  }

  auto               reserve(runtime::Player const& player, runtime::SoundPlayerState::PlayStyle const& style) -> void;
  auto               cancel(runtime::Player const& player) -> void;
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

  auto mark_written(int id, bool motion = true) noexcept -> void {
    world_.mark_written(static_cast<unsigned>(id), motion);
  }

  auto begin_writes() noexcept -> void { world_.begin_writes(); }

  [[nodiscard]] auto script_written(unsigned id, unsigned generation, bool motion_only = false) const noexcept -> bool {
    return world_.script_written(id, generation, motion_only);
  }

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

    auto get_vertex_count() const -> int { return vertex_count(); }

    auto resize_vertices(int n) -> void { set_vertex_count(n); }

    auto set_primitive_kind(int t) -> void { set_primitive_type(t); }

    auto get_texture() const -> TextureRef const& { return cols.texture[row]; }

    auto set_texture_data(TextureRef data) -> void { cols.texture[row] = std::move(data); }

    auto set_texture(auto const& t) -> void { set_texture_data(t != nullptr ? t->shared_data() : nullptr); }

    auto set_vertex_coordinates(int i, float x, float y, float z = 1) -> void { set_vertex_position(i, x, y, z); }

    auto set_vertex_texcoord(int i, float u, float v) -> void { set_vertex_uv(i, u, v); }

    auto get_vertex_position(int i) const -> math::Vec3 { return vertex_position(i); }

    auto set_vertex_tint(int i, int r, int g, int b) -> void { set_vertex_color(i, r, g, b); }

    auto set_vertex_opacity(int i, int a) -> void { set_vertex_alpha({.index = i, .alpha = a}); }

    auto set_opacity(int a) -> void { set_alpha(a); }

    auto set_rgb_components(int r, int g, int b) -> void { set_color(r, g, b); }

    auto set_source_rectangle(auto const& r) -> void {
      if (auto* image = get_texture().get(); image && image->get_width() > 0 && image->get_height() > 0)
        set_source_rect(
          r.left,
          r.top,
          r.right,
          r.bottom,
          static_cast<float>(image->get_width()),
          static_cast<float>(image->get_height())
        );
    }

    auto set_destination_rect(auto const& r) -> void { set_dest_rect(r.left, r.top, r.right, r.bottom); }

    auto set_destination_center(session::PivotSource* scratch = nullptr) -> void {
      if (auto* image = get_texture().get(); image && image->get_width() > 0 && image->get_height() > 0)
        set_dest_center(image->get_width(), image->get_height(), image->asset().get(), scratch);
    }
  };

  using Slot = engine::world::Slot;

  auto resolve_slot(unsigned id) -> Slot { return world_.resolve(id); }

  auto sprite_row(Slot slot) -> SpriteRow {
    return {
      View{sprites_, slot.row}
    };
  }

  auto is_sprite_slot(unsigned id) const -> bool { return world_.kind(id) == engine::world::Kind::sprite; }

  auto sprite_row(unsigned id) -> SpriteRow { return sprite_row(resolve_slot(id)); }

  auto is_existing_object(unsigned id) const -> bool { return this->exists(id); }

  [[nodiscard]] auto acquire(unsigned id) const -> Entry {
    return world_.kind(id) == world::Kind::legacy ? legacy_[id] : Entry{};
  }

  auto insert_object(Entry const& obj, bool active, auto attach) -> int {
    if (obj == nullptr) return -1;
    auto id = this->add_legacy(obj);
    attach(obj, static_cast<int>(id));
    if (active && world_.kind(id) == world::Kind::legacy) {
      obj->b_active_ = true;
      world_.activate(id, obj->requires_tick_);
    }
    return static_cast<int>(id);
  }

  auto activate_object(unsigned id, bool active) -> void {
    if (world_.kind(id) != world::Kind::legacy) return this->activate(id, active);
    auto obj = acquire(id);
    if (obj == nullptr || obj->is_deleted() || obj->is_active() == active) return;
    obj->b_active_ = active;
    this->activate(id, active, obj->requires_tick_);
  }

  auto erase_object(unsigned id, auto retire) -> void {
    if (!this->exists(id)) return;
    auto slot  = world_.resolve(id);
    auto token = world_.current(id);
    this->integer_properties.erase(id);
    properties_.release(props_[id]);
    auto keep = acquire(id);
    if (keep != nullptr) {
      if (keep->b_deleted_) return;
      keep->b_deleted_ = true;
    }
    if (slot.kind() == world::Kind::sprite) sprites_.erase(slot.row);
    else retire(slot, keep);
    if (!world_.valid(id, token)) return;
    if (world_.erase(id)) {
      if (slot.kind() == world::Kind::legacy) legacy_[id] = Entry{};
      else world_.recycle(id);
    }
  }

  auto work_active(bool trace, auto visit) -> void {
    for (std::size_t row = 0; row < world_.count(trace); ++row) {
      auto id = world_.ordered(world_.work(row, trace));
      if (!this->exists(id)) continue;
      auto keep = acquire(id);
      if (keep != nullptr && keep->is_deleted()) continue;
      visit(id, world_.current(id), world_.kind(id), keep);
    }
  }

  auto prepare_render() -> std::optional<double> {
    ++revision_;
    auto invalid = this->prepare([](Entry& e) { return e != nullptr && e->is_visible(); }, [](Entry& e) {
      return e->get_render_priority();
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

  auto draw_bucket(std::size_t index, auto draw) -> void {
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

  auto draw_passes(auto draw) -> void {
    for (std::size_t i = 0; i < buckets_.size(); ++i) {
      auto priority = static_cast<int>(i);
      auto shader   = buckets_.shader_at(priority);
      if (shader != nullptr) shader->begin_effect();
      draw(priority);
      if (shader != nullptr) shader->end_effect();
    }
  }

  auto reset_table() -> void {
    ++revision_;
    tickets_.clear();
    map_reserved_sound_.clear();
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
  using Table::is_sprite_slot;
  using Table::legacy_;
  using Table::props_;
  using Table::resolve_slot;
  using Table::sprites_;
  using Table::Table;
  using Table::world_;
  using Slot = world::Slot;
  int item_code{}, shot_code{};

  [[nodiscard]] auto get_max_object() const noexcept -> int { return this->limit_; }

  auto set_max_object(int max) -> void { this->set_limit(max); }

  [[nodiscard]] auto get_alive_object_count() const noexcept -> int {
    return static_cast<int>(world_.capacity() - world_.unused());
  }

  auto ensure_slot_capacity() -> void { this->ensure_space(); }

  [[nodiscard]] auto get_valid_object_identifier() { return this->valid_ids(); }

  [[nodiscard]] auto get_object(int id) const -> Entry {
    return id < 0 ? Entry{} : this->acquire(static_cast<unsigned>(id));
  }

  [[nodiscard]] auto slot_object(unsigned id, Slot slot) const -> Pointer {
    if (slot.kind() != world::Kind::legacy || id >= legacy_.size()) return nullptr;
    return legacy_[id].operator->();
  }

  [[nodiscard]] auto get_object_pointer(unsigned id) -> Pointer { return slot_object(id, resolve_slot(id)); }

  [[nodiscard]] auto is_shot_slot(unsigned id) const -> bool { return world_.kind(id) == world::Kind::shot; }

  [[nodiscard]] auto is_item_slot(unsigned id) const -> bool { return world_.kind(id) == world::Kind::item; }

  [[nodiscard]] auto is_body_slot(unsigned id) const -> bool { return is_item_slot(id) || is_shot_slot(id); }

  [[nodiscard]] auto row_index(unsigned id) const -> unsigned { return world_.row(id); }

  [[nodiscard]] auto shot_type(int id) const -> int {
    if (id < 0 || !is_shot_slot(static_cast<unsigned>(id))) return -1;
    return shot_code + static_cast<int>(this->shots_.form(row_index(static_cast<unsigned>(id))));
  }

  auto& body_columns(Slot slot) { return this->draw_data(slot); }

  auto& body_columns(unsigned id) { return body_columns(resolve_slot(id)); }

  auto& body_color(Slot slot) { return body_columns(slot).color[slot.row]; }

  auto body_alpha(Slot slot, int a) -> void { body_color(slot) = session::set_color_a(body_color(slot), a); }

  auto property_set_index(unsigned id) -> unsigned& { return props_[id]; }

  auto* render_at(int id) {
    if (id < 0) return static_cast<decltype(std::declval<Pointer>()->render_part())>(nullptr);
    auto* obj = get_object_pointer(static_cast<unsigned>(id));
    return obj ? obj->render_part() : nullptr;
  }

  auto renderable(int id) -> bool {
    if (id < 0) return false;
    auto s = resolve_slot(static_cast<unsigned>(id));
    return s.body() || s.kind() == world::Kind::sprite || render_at(id);
  }

  auto shader_slot_at(int id) -> Shader {
    if (id < 0) return {};
    auto s = resolve_slot(static_cast<unsigned>(id));
    if (s.body()) return body_columns(s).shader[s.row];
    if (s.kind() == world::Kind::sprite) return sprites_.shader[s.row];
    auto* render = render_at(id);
    return render ? render->get_shader() : Shader{};
  }

  auto set_object_shader(int id, Shader shader) -> void {
    if (id < 0) return;
    auto s = resolve_slot(static_cast<unsigned>(id));
    if (s.body()) body_columns(s).shader[s.row] = shader;
    else if (s.kind() == world::Kind::sprite) sprites_.shader[s.row] = shader;
    else if (auto* render = render_at(id)) render->set_shader(shader);
  }

  auto apply_primitive(int id, auto&& apply) -> void {
    if (id < 0) return;
    if (is_sprite_slot(static_cast<unsigned>(id))) {
      auto sprite = this->sprite_row(static_cast<unsigned>(id));
      apply(&sprite);
    } else if (auto* obj = get_object_pointer(static_cast<unsigned>(id)))
      if (auto* prim = obj->prim_part()) apply(prim);
  }

  auto detach(unsigned id) -> void {
    if (id < shells_.size())
      if (auto* old = std::exchange(shells_[id], nullptr)) old->set_object_manager(nullptr);
  }

  auto disconnect() -> void {
    for (auto* obj: shells_)
      if (obj) obj->set_object_manager(nullptr);
    shells_.clear();
  }

  auto recycle(Pointer object) -> void {
    if (!object || object->id_object_ < 0) return;
    auto id = static_cast<unsigned>(object->id_object_);
    if (id < shells_.size() && shells_[id] == object) {
      shells_[id] = nullptr;
      world_.recycle(id);
    }
  }

  auto attach(auto* host, Pointer object, unsigned id) -> void {
    if (!object || id >= world_.capacity()) return;
    if (id >= shells_.size()) shells_.resize(static_cast<std::size_t>(id) + 1);
    if (shells_[id] != object) detach(id);
    shells_[id]              = object;
    object->id_object_       = static_cast<int>(id);
    object->trace_generation = world_.current(id).generation;
    object->set_object_manager(host);
  }

  auto insert(auto* host, Entry const& entry, bool active) -> int {
    return this->insert_object(entry, active, [&](Entry const& obj, int id) {
      if (id >= 0) attach(host, obj.operator->(), static_cast<unsigned>(id));
    });
  }

  auto assign(auto& host, unsigned id, Entry const& obj, bool active) -> void {
    if (obj == nullptr) return;
    if (!world_.capacity()) this->grow(static_cast<std::size_t>(this->limit_));
    if (id >= world_.capacity()) return;
    this->integer_properties.erase(id);
    this->properties_.release(property_set_index(id));
    if (is_sprite_slot(id)) sprites_.erase(row_index(id));
    if (is_shot_slot(id)) host.release_shot(id);
    else if (is_item_slot(id)) host.release_item(row_index(id));
    if (world_.assign(id)) ++this->total_object_create_count_;
    legacy_[id] = obj;
    attach(&host, obj.operator->(), id);
    if (active) {
      obj->b_active_ = true;
      world_.activate(id, obj->requires_tick_);
    }
  }

  auto set_object_active(int id, bool active) -> void { this->activate_object(static_cast<unsigned>(id), active); }

  auto erase_owned(std::int64_t script_id, auto remove) -> void {
    if (script_id != -1)
      this->delete_by_script_id(script_id, [](Entry const& obj) { return obj->get_script_id(); }, remove);
  }

  auto release_all(auto& host, auto stop) -> void {
    disconnect();
    for (unsigned id = 0; id < world_.capacity(); ++id) {
      if (is_shot_slot(id)) host.release_shot(id);
      else if (is_item_slot(id)) host.release_item(row_index(id));
    }
    this->map_reserved_sound_.clear();
    for (auto const& obj: legacy_)
      if (obj != nullptr) stop(obj);
    host.compact_motion_bodies(true);
    this->reset_table();
  }

  [[nodiscard]] auto update(auto& host, auto active, bool extended = false) -> bool {
    this->compact([](Entry& obj) {
      if (obj == nullptr) return false;
      obj = Entry{};
      return true;
    });
    host.compact_motion_bodies();
    bool const started = !extended || this->flush_sounds();
    active();
    return extended ? started : this->flush_sounds();
  }

  auto get_render_bucket_capacity() const -> int { return static_cast<int>(buckets_.size()); }

  auto set_render_bucket_capacity(int count) -> void {
    if (count > 0) buckets_.resize(static_cast<std::size_t>(count));
  }

  auto clear_render_object() -> void { buckets_.clear_buckets(); }

  auto set_shader(Shader shader, double start, double end) -> void { buckets_.set_shader_range(shader, start, end); }

  auto reset_shader() -> void { buckets_.reset_all_shaders(); }

  auto reset_shader(double start, double end) -> void { buckets_.reset_shader_range(start, end); }

  auto get_shader(int index) -> Shader { return buckets_.shader_at(index); }

  auto reserve_sound(Player const& player, SoundPlayerState::PlayStyle const& style) -> void {
    this->reserve(player, style);
  }

  auto delete_reserved_sound(Player const& player) -> void { this->cancel(player); }

  auto set_fog_enable(bool enabled) -> void { buckets_.fog_enabled_ = enabled; }

  auto set_fog_param(bool enabled, std::uint32_t color, float start, float end) -> void {
    buckets_.set_fog(enabled, color, {start, end});
  }

  [[nodiscard]] auto get_total_object_create_count() const noexcept -> std::int64_t {
    return this->total_object_create_count_;
  }

  [[nodiscard]] auto is_fog_enable() const noexcept -> bool { return buckets_.fog_enabled_; }

  [[nodiscard]] auto get_fog_color() const { return buckets_.fog_color_; }

  [[nodiscard]] auto get_fog_start() const -> float { return buckets_.fog_start_; }

  [[nodiscard]] auto get_fog_end() const -> float { return buckets_.fog_end_; }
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

  [[nodiscard]] auto shared_data() const -> runtime::TextureRef { return data; }

  [[nodiscard]] auto get_width() const -> int { return data ? data->get_width() : 0; }

  [[nodiscard]] auto get_height() const -> int { return data ? data->get_height() : 0; }

  [[nodiscard]] auto extent() const -> session::Extent { return {get_width(), get_height()}; }

  auto request(std::string const&, ImageRequest) -> bool;

  auto create_from_file(std::string const& path) -> bool { return request(path, ImageRequest::file); }

  auto create_from_file_in_load_thread(std::string const& path) -> bool {
    return request(path, ImageRequest::background);
  }

  auto create_target_texture(std::string const& name) -> bool { return request(name, ImageRequest::target); }
};

using Image = std::shared_ptr<Texture>;

struct Shader: runtime::ShaderHost {
  std::string                         path;
  Device*                             device{};
  std::shared_ptr<preload::GpuEffect> effect;
  auto                                create_from_file(std::string const&) -> bool;
  auto                                begin_effect(int pass = 0) -> void;
  auto                                end_effect() -> void;

  auto set_technique(std::string name) -> void { technique(std::move(name)); }

  auto set_texture(std::string name, Image const& image) -> void {
    texture(std::move(name), image ? image->data : nullptr);
  }

  auto set_scalar_parameter(std::string key, float value) -> void { set(std::move(key), value); }

  auto set_matrix(std::string key, math::Mat4 const& value) -> void { set(std::move(key), value); }

  auto set_matrix_array(std::string key, std::vector<math::Mat4> value) -> void {
    set(std::move(key), std::move(value));
  }

  auto set_vector(std::string key, math::Vec4 value) -> void { set(std::move(key), value); }

  std::map<std::string, std::vector<float>, std::less<>> float_arrays;

  auto set_float_array(std::string key, std::vector<float> value) -> void {
    float_arrays[key] = value;
    set(std::move(key), std::move(value));
  }
};

using Effect = std::shared_ptr<Shader>;

struct Mesh: runtime::MeshInstance {
  Device*     device{};
  bool        skinned{};
  std::string path_;
  Effect      shader_, skin;
  auto        create_from_file(std::string const&) -> bool;
};

struct Camera {
  session::Camera3D* projection{};
  session::Camera2D* plane{};

  [[nodiscard]] auto transform_coordinate_to_2d(math::Vec3 p) const -> math::Vec2 {
    return projection ? projection->project(p) : math::Vec2{};
  }

  auto reset() -> void {
    if (plane && projection) plane->reset(projection->screen);
  }
};

struct TextGeometry {
  text::TextInfo     info;
  runtime::TextBatch batch;
};

struct Device {
  std::map<std::string, Effect, std::less<>>                             shaders;
  std::array<double, 2>                                                  invalid_position{};
  std::array<double, 3>                                                  division_rates{100, 100, 100};
  Callback<int(std::string_view)>                                        units;
  runtime::Services                                                      services{};
  runtime::ClientServices                                                client{};
  Camera                                                                 camera{};
  Image                                                                  target;
  shader::PassStack<Shader*>                                             passes;
  Callback<runtime::TextureRef(std::string const&, ImageRequest)>        image;
  Callback<runtime::Player(std::string const&, bool)>                    sound;
  Callback<bool(Mesh&, std::string const&)>                              model;
  Callback<bool(Shader&, std::string const&)>                            program;
  Callback<std::string()>                                                last_error;
  Callback<bool(std::string const&)>                                     font;
  Callback<TextGeometry(std::string const&, text::LayoutOptions const&)> layout;
  Callback<input::VirtualKey*(int)>                                      key;
  Callback<math::Vec2()>                                                 mouse;
  Callback<void(Texture*, std::string const&, Rectangle const&)>         save;
  Callback<void(session::VertexStream)>                                  observe;
  Callback<void(std::string const&)>                                     failure;
  Callback<void(Image const&)>                                           select;

  [[nodiscard]] auto acquire_canonical(std::string const& path) const -> runtime::TextureRef {
    return image ? image(path, ImageRequest::canonical) : nullptr;
  }

  [[nodiscard]] auto version() const noexcept -> std::uint64_t {
    return services.textures ? services.textures->version() : 0;
  }

  [[nodiscard]] auto get_texture_data(std::string const& path) const -> runtime::TextureRef {
    return services.textures ? services.textures->find(path) : nullptr;
  }

  [[nodiscard]] auto get_texture(std::string const& path) -> Image;

  [[nodiscard]] auto get_player(std::string const& path, bool create = false) const -> runtime::Player {
    return sound ? sound(path, create) : nullptr;
  }

  [[nodiscard]] auto shader_error() const -> std::string { return last_error ? last_error() : std::string{}; }

  [[nodiscard]] auto add_font_from_file(std::string const& path) const -> bool { return font && font(path); }

  [[nodiscard]] auto get_virtual_key(int id) const -> input::VirtualKey* { return key ? key(id) : nullptr; }

  [[nodiscard]] auto get_virtual_key_state(int id) const -> int {
    auto* k = get_virtual_key(id);
    return k ? k->get_key_state() : 0;
  }

  [[nodiscard]] auto get_mouse_position() const -> math::Vec2 { return mouse ? mouse() : math::Vec2{}; }

  [[nodiscard]] auto get_screen_width() const -> int { return services.graphics ? services.graphics->width : 0; }

  [[nodiscard]] auto get_screen_height() const -> int { return services.graphics ? services.graphics->height : 0; }

  [[nodiscard]] auto rendering() const -> bool { return services.graphics && services.graphics->active(); }

  [[nodiscard]] auto is_pixel_shader_supported(int major, int minor) const -> bool {
    return rendering() && (major < 3 || (major == 3 && minor == 0));
  }

  [[nodiscard]] auto get_camera() -> Camera* {
    camera = {services.camera, services.camera2d};
    return &camera;
  }

  [[nodiscard]] auto get_camera_2d() -> Camera* { return get_camera(); }

  [[nodiscard]] auto get_render_target() const -> Image { return target; }

  bool allow_target_change{true};

  auto set_allow_render_target_change(bool allow) -> void { allow_target_change = allow; }

  [[nodiscard]] auto is_allow_render_target_change() const -> bool { return allow_target_change; }

  auto set_render_target(Image const&) -> void;
  auto with_render_target(Image const& image, engine::FunctionRef<void()> render) -> void;
  auto clear_render_target() -> void;

  auto save_surface(Texture* texture, std::string const& path, Rectangle const* rect) -> void {
    if (save && rect) save(texture, path, *rect);
  }

  auto draw(session::VertexStream, runtime::TextureEntry const*, Effect const&, runtime::VertexContext = {}) -> void;
  auto activate(Shader*, int) -> void;
};

struct Label {
  text::LayoutOptions options{};
  std::string         text;
  std::uint32_t       color{0xffffffffu};
  bool                camera{true};
  Label();

  auto set_fixed_width(int value) -> void { options.fixed_width = value; }

  [[nodiscard]] auto get_fixed_width() const -> int { return options.fixed_width; }

  auto set_text(std::string s) -> void { text = std::move(s); }

  [[nodiscard]] auto get_text() const -> std::string const& { return text; }

  auto set_font_type(std::string_view name) -> void;

  auto set_font_size(int size) -> void { options.font.height = size; }

  auto set_font_bold(bool value) -> void { options.font.weight = value ? 700 : 400; }

  auto set_font_italic(bool value) -> void { options.font.italic = value; }

  auto set_font_under_line(bool value) -> void { options.font.underline = value; }

  auto set_font_color_top(std::uint32_t value) -> void { options.font.top = value; }

  auto set_font_color_bottom(std::uint32_t value) -> void { options.font.bottom = value; }

  auto set_font_border_width(int value) -> void { options.font.thickness = value; }

  auto set_font_border_type(int value) -> void { options.font.border = static_cast<text::Border>(value); }

  auto set_font_border_color(std::uint32_t value) -> void { options.font.edge = value; }

  auto set_vertex_tint(std::uint32_t value) -> void { color = value; }

  [[nodiscard]] auto get_vertex_color() const { return color; }

  auto set_permit_camera(bool value) -> void { camera = value; }

  auto set_syntactic_analysis(bool value) -> void { options.markup = value; }

  auto set_max_width(int value) -> void { options.width = value; }

  auto set_max_height(int value) -> void { options.height = value; }

  auto set_line_pitch(int value) -> void { options.leading = value; }

  auto set_side_pitch(int value) -> void { options.spacing = value; }

  auto set_horizontal_alignment(int value) -> void { options.horizontal = static_cast<text::Align>(value); }

  auto set_vertical_alignment(int value) -> void { options.vertical = static_cast<text::Align>(value); }
};
}  // namespace engine::dx

// --- merged from engine/runtime/entities.cppm ---

export namespace engine::dx {
struct Objects;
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
  binary,
  spline,
  spring_mass_system
};

class Object: public script::DxObjectState, public script::DxRenderState {
 public:
  explicit Object(Class type = Class::basic);
  ~Object();
  Object(Object const&)                    = delete;
  Object(Object&&)                         = delete;
  auto operator=(Object const&) -> Object& = delete;
  auto operator=(Object&&) -> Object&      = delete;
  enum class StgTag : std::uint8_t { none, enemy, boss_scene, player, player_spell };
  Class const                  kind;
  StgTag                       stg_tag{StgTag::none};
  Objects*                     manager_{};
  Device*                      device{};
  Image                        render_target;
  std::array<int, 3>           filters{-1, -1, -1};
  bool                         vertex_shader{}, default_transform{true};
  std::uint32_t                render_tint{0xffffffffu};
  Effect                       shader;
  Callback<void()>             tick;
  Callback<void(bool, double)> axis;

  auto initialize_state() noexcept -> void {}

  auto set_object_manager(Objects*) -> void;

  [[nodiscard]] auto render_part() -> Object* { return render_part_ ? this : nullptr; }

  [[nodiscard]] auto prim_part() noexcept -> Primitive*;
  [[nodiscard]] auto get_render_priority_i() const -> int;

  [[nodiscard]] auto get_position() const -> math::Vec3 { return position_; }

  [[nodiscard]] auto raw_z() const -> double { return position_.z; }

  auto               set_x_value(double) -> void;
  auto               set_y_value(double) -> void;
  auto               set_z(double) -> void;
  auto               set_angle_x(double) -> void;
  auto               set_angle_y(double) -> void;
  auto               set_angle_z(double) -> void;
  auto               set_scale_x(double) -> void;
  auto               set_scale_y(double) -> void;
  auto               set_scale_z(double) -> void;
  auto               set_rgb_components(int r, int g, int b) -> void;
  auto               set_opacity(int) -> void;
  [[nodiscard]] auto get_shader() const -> Effect;
  auto               set_shader(Effect) -> void;
  auto               run_frame_step() -> void;
  auto               render_frame() -> void;
  auto               draw_object() -> void;
  auto               set_render_state() -> void;

  [[nodiscard]] auto transform() const -> session::Transform3D { return {position_, angle_, scale_}; }
};

struct ParticleInstance {
  session::Transform3D pose{};
  std::uint32_t        color{0xffffffffu};
  math::Vec3           extra{};
};

struct ParticleList {
  bool                          auto_clear{true};
  ParticleInstance              next;
  std::vector<ParticleInstance> instances, previous;
};

struct SpriteAnimation {
  struct Frame {
    int           length{};
    session::Rect source{};
  };

  struct Playback {
    int         id{-1}, limit{}, elapsed{};
    std::size_t index{}, loops{};
    bool        reversed{}, active{};

    [[nodiscard]] auto complete_loop() const noexcept -> bool { return index == 0 && elapsed == 0; }
  };

  std::unordered_map<int, std::vector<Frame>> sequences;
  Playback                                    play;

  auto advance() -> session::Rect;
};

struct Primitive: Object {
  std::vector<std::uint16_t>       indices;
  std::unique_ptr<ParticleList>    particles;
  std::unique_ptr<SpriteAnimation> animation;
  explicit Primitive(Class);
  Image              image;
  session::Primitive topology{session::Primitive::triangles};

  [[nodiscard]] auto flat() const noexcept -> bool { return kind == Class::plane || kind == Class::list; }

  auto set_texture(Image texture) -> void { image = std::move(texture); }

  [[nodiscard]] auto get_texture() const -> Image { return image; }

  [[nodiscard]] auto extent() const -> session::Extent { return image ? image->extent() : session::Extent{}; }

  auto               set_primitive_kind(int type) -> void;
  auto               resize_vertices(int count) -> void;
  [[nodiscard]] auto get_vertex_count() const -> int;
  auto               set_vertex_coordinates(int index, float x, float y, float z) -> void;
  auto               set_vertex_texcoord(int index, float u, float v) -> void;
  auto               set_vertex_tint(int index, int r, int g, int b) -> void;
  auto               set_vertex_opacity(int index, int alpha) -> void;
  [[nodiscard]] auto get_vertex_position(int) -> math::Vec3;
  auto               set_source_rectangle(session::Rect) -> void;
  auto               set_destination_rect(session::Rect) -> void;
};

struct Plane: Primitive {
  enum class Shape : std::uint8_t { primitive, sprite, list };
  explicit Plane(Shape shape = Shape::primitive);
  session::SpriteList2DBuffer buffer{};
  bool                        camera{true}, actor{}, item_quads{};

  [[nodiscard]] auto actor_sprite() -> Plane* { return actor ? this : nullptr; }

  auto set_destination_center(session::PivotSource* scratch = nullptr) -> void;

  auto set_permit_camera(bool permit) -> void { camera = permit; }
};

struct List: Plane {
  bool                        auto_clear{};
  session::SpriteList2DBuffer previous;

  List(): Plane(Shape::list) {}

  [[nodiscard]] auto get_sprite_pointer() -> List* { return this; }

  auto append_vertex() -> void;
  auto freeze_vertices() -> void;

  auto reset_vertex_count() -> void { buffer.clear_vertex_count(); }
};

struct Space: Primitive {
  explicit Space(Class type = Class::space);
  session::Sprite3DBuffer buffer{};
  bool                    billboard{};
};

struct Billboard: Space {
  Billboard();

  [[nodiscard]] auto get_sprite_pointer() -> Billboard* { return this; }

  auto set_source_dest_rect(session::Rect rect, bool inset) -> void {
    auto const destination{session::centered(rect)};
    if (inset) {
      rect = {std::trunc(rect.left), std::trunc(rect.top), std::trunc(rect.right) - 1, std::trunc(rect.bottom) - 1};
    }
    set_source_rectangle(rect);
    set_destination_rect(destination);
  }

  auto set_billboard_enable(bool enabled) -> void { billboard = enabled; }
};

struct Trail: Space {
  Trail();
  session::Trajectory3DBuffer trail{};

  [[nodiscard]] auto get_object_pointer() -> Trail* { return this; }

  auto set_first_line(math::Vec3 a, math::Vec3 b) -> void { trail.set_initial_line(a, b); }

  auto set_alpha_variation(int value) -> void { trail.decay = value; }

  auto set_complement_count(int count) -> void { trail.subdivisions = count; }
};

struct DirectionalLightingState {
  struct Settings {
    bool enabled{}, specular{};
  };

  std::optional<Settings>            settings;
  std::optional<math::Vec3>          direction;
  std::optional<session::ColorValue> diffuse, ambient, highlight;
};

struct Model: Object, script::DxMeshState<std::shared_ptr<Mesh>> {
  DirectionalLightingState lighting;
  Model();

  [[nodiscard]] auto get_mesh() const { return mesh_; }

  [[nodiscard]] auto bone(std::string_view name) -> math::Mat4;
};

struct Text: Object, script::DxTextState<Label, text::TextInfo, runtime::TextBatch> {
  int charset{};
  Text();

  auto set_vertex_tint(std::uint32_t value) -> void { render_tint = text_.color = value; }

  auto set_fixed_width(int value) -> void {
    text_.set_fixed_width(value);
    b_change_ = true;
  }

  auto measure() -> void;

  [[nodiscard]] auto get_total_width() -> int {
    measure();
    return text_info_.width;
  }

  [[nodiscard]] auto get_total_height() -> int {
    measure();
    return text_info_.height;
  }

  [[nodiscard]] auto get_text_count_cu() -> std::vector<int>;
};

struct Sound: Object, script::DxSoundState {
  Sound();

  ~Sound() { stop_binding(); }

  Sound(Sound const&)                    = delete;
  Sound(Sound&&)                         = delete;
  auto operator=(Sound const&) -> Sound& = delete;
  auto operator=(Sound&&) -> Sound&      = delete;
  auto load(std::string path) -> bool;
};

struct EffectObject: Object {
  EffectObject();
};

struct FileObject: Object {
  explicit FileObject(Class type): Object(type) { requires_tick_ = false; }

  auto               open_r(std::string const& path, bool extended) -> bool;
  auto               open_w(std::string const& path, bool extended) -> bool;
  auto               store() -> bool;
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
  Device*                                            device{};
  Callback<void(unsigned)>                           retire_shot, retire_item;
  Callback<void(bool)>                               compact_bodies;
  Callback<void()>                                   active_step;
  Callback<double(int, bool, std::optional<double>)> body_axis;
  Callback<void(int)>                                deleted;
  Callback<void(int, int)>                           worked;
  Callback<void(Entry const&)>                       attached;

  explicit Objects(Device* context = nullptr, int capacity = 65536): dx::Table(capacity), device(context) {}

  ~Objects() { disconnect(); }

  Objects(Objects const&)                    = delete;
  Objects(Objects&&)                         = delete;
  auto operator=(Objects const&) -> Objects& = delete;
  auto operator=(Objects&&) -> Objects&      = delete;

  auto release_shot(unsigned id) -> void {
    if (retire_shot) retire_shot(id);
  }

  auto release_item(unsigned row) -> void {
    if (retire_item) retire_item(row);
  }

  auto compact_motion_bodies(bool all = false) -> void {
    if (compact_bodies) compact_bodies(all);
  }

  auto body_axis_ref(int id, bool y, std::optional<double> set = {}) -> double {
    return body_axis ? body_axis(id, y, set) : 0;
  }

  [[nodiscard]] auto object_position(int id, math::Vec3& pos) -> bool;
  auto               insert_sprite(std::int64_t owner) -> int;
  auto               add_object(Entry const&, bool active = true) -> int;
  auto               add_object(int, Entry const&, bool active = true) -> void;
  auto               delete_object(int) -> void;
  auto               delete_object_by_script_id(std::int64_t) -> void;
  auto               clear_object() -> void;
  auto               work_object() -> void;
  auto               advance_active() -> void;
  auto               drain_transient() -> void;

  auto clear_render_object() -> void {
    dx::Table::clear_render_object();
    drain_transient();
  }

  std::unordered_map<int, std::array<int, 3>> sprite_filters;
  std::unordered_map<int, Image>              slot_targets;
  std::unordered_set<int>                     untransformed;
  std::vector<std::int64_t>                   exist_frames;

  auto advance_frame(unsigned id, world::Handle ticket) -> void {
    if (!world_.valid(id, ticket)) return;
    if (id >= exist_frames.size()) exist_frames.resize(world_.capacity());
    ++exist_frames[id];
  }

  auto draw_slot(int id, engine::FunctionRef<void()> draw) -> void;
  auto prepare_render_object() -> void;
  auto draw_priority_bucket(int, bool* cleared = nullptr) -> void;
  auto draw_sprite(unsigned) -> void;
  auto render_object() -> void;
};
}  // namespace engine::dx
