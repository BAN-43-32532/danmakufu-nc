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
    else vertices[i].position = {value.x - .5f, value.y - .5f, value.z};
  }

  [[nodiscard]] auto position(int i) const noexcept -> math::Vec3 {
    if (!valid(i)) return {};
    auto const& p = vertices[i].position;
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

  void set_render_priority(double priority) noexcept { pri_render_ = priority; }
};

struct DxRenderState {
  bool         b_z_write_{}, b_z_test_{}, b_fog_enable_{};
  int          mode_culling_{1}, type_blend_{1}, id_relative_{-1};
  math::Vec3   position_{}, angle_{}, scale_{1, 1, 1};
  std::string name_relative_bone_;

  math::Vec3 angle_value() { return angle_; }

  math::Vec3 get_scale() { return scale_; }

  void set_position(math::Vec3 pos) { position_ = pos; }

  void set_rotation_vector(math::Vec3 angle) { angle_ = angle; }

  void set_scale(math::Vec3 scale) { scale_ = scale; }

  int get_blend_type() { return type_blend_; }

  void set_relative_object(int id, std::string bone) {
    id_relative_        = id;
    name_relative_bone_ = std::move(bone);
  }
};

template<class Mesh>
struct DxMeshState {
  Mesh          mesh_{};
  int           time_{};
  std::string  anime_;
  std::uint32_t color_{0xffffffffu};
  bool          b_coordinate_2d_{};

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
  bool          b_change_{true}, b_auto_center_{true};
  std::uint64_t atlas_epoch{};
  float         raster_scale{};
  Text          text_{};
  Info          text_info_{};
  Renderer      obj_render_{};
  math::Vec2    center_{};

  void update_text(std::uint64_t epoch, float scale) {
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

  void tint(std::array<int, 3> channels) {
    auto c = session::set_color_r(text_.get_vertex_color(), channels[0]);
    text_.set_vertex_tint(session::set_color_b(session::set_color_g(c, channels[1]), channels[2]));
  }

  void set_text(std::string text) {
    text_.set_text(std::move(text));
    b_change_ = true;
  }

  std::string get_text() { return text_.get_text(); }

  void set_font_type(std::string const& type) {
    text_.set_font_type(type.c_str());
    b_change_ = true;
  }

  void set_font_size(int size) {
    text_.set_font_size(size);
    b_change_ = true;
  }

  void set_font_bold(bool b_bold) {
    text_.set_font_bold(b_bold);
    b_change_ = true;
  }

  void set_font_italic(bool b_italic) {
    text_.set_font_italic(b_italic);
    b_change_ = true;
  }

  void set_font_under_line(bool b_line) {
    text_.set_font_under_line(b_line);
    b_change_ = true;
  }

  void set_font_color_top(int r, int g, int b) {
    text_.set_font_color_top(opaque({r, g, b}));
    b_change_ = true;
  }

  void set_font_color_bottom(int r, int g, int b) {
    text_.set_font_color_bottom(opaque({r, g, b}));
    b_change_ = true;
  }

  void set_font_border_width(int width) {
    text_.set_font_border_width(width);
    b_change_ = true;
  }

  void set_font_border_type(int type) {
    text_.set_font_border_type(type);
    b_change_ = true;
  }

  void set_font_border_color(int r, int g, int b) {
    text_.set_font_border_color(opaque({r, g, b}));
    b_change_ = true;
  }

  void set_max_width(int width) {
    text_.set_max_width(width);
    b_change_ = true;
  }

  void set_max_height(int height) {
    text_.set_max_height(height);
    b_change_ = true;
  }

  void set_line_pitch(int pitch) {
    text_.set_line_pitch(pitch);
    b_change_ = true;
  }

  void set_side_pitch(int pitch) {
    text_.set_side_pitch(pitch);
    b_change_ = true;
  }

  void set_horizontal_alignment(int value) {
    text_.set_horizontal_alignment(value);
    b_change_ = true;
  }

  void set_vertical_alignment(int value) {
    text_.set_vertical_alignment(value);
    b_change_ = true;
  }

  void set_permit_camera(bool b_permit) { text_.set_permit_camera(b_permit); }

  void set_syntactic_analysis(bool b_enable) {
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

  bool load(std::string path, auto acquire) {
    // A reload replaces the binding. Only destroying a binding stops the current player.
    player_ = path.empty() ? runtime::Player{} : acquire(std::move(path));
    return player_ != nullptr;
  }

  void stop_binding() {
    if (player_ && !player_->mark_for_deletion()) player_.reset();
  }

  [[nodiscard]] auto play() -> bool { return player_ && player_->start_voice_playback(style_); }
};

struct DxTextFileState {
  ScriptTextFile file_;

  [[nodiscard]] auto get_line_count() const -> int {
    return static_cast<int>(std::min<std::size_t>(file_.line_count(), std::numeric_limits<int>::max()));
  }

  [[nodiscard]] auto get_line(int index) const -> std::wstring { return std::wstring(file_.line(index)); }

  void append_text_line(std::wstring line) { file_.add_line(std::move(line)); }

  void clear_line() { file_.clear_lines(); }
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
    if (!player) return false;
    auto it{map_reserved_sound_.find(player->reservation_key())};
    return it != map_reserved_sound_.end() && it->second.player == player;
  }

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

    int get_vertex_count() const { return vertex_count(); }

    void resize_vertices(int n) { set_vertex_count(n); }

    void set_primitive_kind(int t) { set_primitive_type(t); }

    auto get_texture() const -> TextureRef const& { return cols.texture[row]; }

    void set_texture_data(TextureRef data) { cols.texture[row] = std::move(data); }

    void set_texture(auto const& t) { set_texture_data(t != nullptr ? t->shared_data() : nullptr); }

    void set_vertex_coordinates(int i, float x, float y, float z = 1) { set_vertex_position(i, x, y, z); }

    void set_vertex_texcoord(int i, float u, float v) { set_vertex_uv(i, u, v); }

    math::Vec3 get_vertex_position(int i) const { return vertex_position(i); }

    void set_vertex_tint(int i, int r, int g, int b) { set_vertex_color(i, r, g, b); }

    void set_vertex_opacity(int i, int a) { set_vertex_alpha({.index = i, .alpha = a}); }

    void set_opacity(int a) { set_alpha(a); }

    void set_rgb_components(int r, int g, int b) { set_color(r, g, b); }

    void set_source_rectangle(auto const& r) {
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

    void set_destination_rect(auto const& r) { set_dest_rect(r.left, r.top, r.right, r.bottom); }

    void set_destination_center() {
      if (auto* image = get_texture().get(); image && image->get_width() > 0 && image->get_height() > 0)
        set_dest_center(image->get_width(), image->get_height(), image->asset().get());
    }
  };

  using Slot = engine::world::Slot;

  Slot resolve_slot(unsigned id) { return world_.resolve(id); }

  SpriteRow sprite_row(Slot slot) {
    return {
      View{sprites_, slot.row}
    };
  }

  bool is_sprite_slot(unsigned id) const { return world_.kind(id) == engine::world::Kind::sprite; }

  SpriteRow sprite_row(unsigned id) { return sprite_row(resolve_slot(id)); }

  bool is_existing_object(unsigned id) const { return this->exists(id); }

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

  void activate_object(unsigned id, bool active) {
    if (world_.kind(id) != world::Kind::legacy) return this->activate(id, active);
    auto obj = acquire(id);
    if (obj == nullptr || obj->is_deleted() || obj->is_active() == active) return;
    obj->b_active_ = active;
    this->activate(id, active, obj->requires_tick_);
  }

  void erase_object(unsigned id, auto retire) {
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

  void work_active(bool trace, auto visit) {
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
      if (shader != nullptr) shader->begin_effect();
      draw(priority);
      if (shader != nullptr) shader->end_effect();
    }
  }

  void reset_table() {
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

  [[nodiscard]] int get_max_object() const noexcept { return this->limit_; }

  void set_max_object(int max) { this->set_limit(max); }

  [[nodiscard]] int get_alive_object_count() const noexcept {
    return static_cast<int>(world_.capacity() - world_.unused());
  }

  void ensure_slot_capacity() { this->ensure_space(); }

  [[nodiscard]] auto get_valid_object_identifier() { return this->valid_ids(); }

  [[nodiscard]] auto get_object(int id) const -> Entry {
    return id < 0 ? Entry{} : this->acquire(static_cast<unsigned>(id));
  }

  [[nodiscard]] auto slot_object(unsigned id, Slot slot) const -> Pointer {
    if (slot.kind() != world::Kind::legacy || id >= legacy_.size()) return nullptr;
    return legacy_[id].operator->();
  }

  [[nodiscard]] auto get_object_pointer(unsigned id) -> Pointer { return slot_object(id, resolve_slot(id)); }

  [[nodiscard]] bool is_shot_slot(unsigned id) const { return world_.kind(id) == world::Kind::shot; }

  [[nodiscard]] bool is_item_slot(unsigned id) const { return world_.kind(id) == world::Kind::item; }

  [[nodiscard]] bool is_body_slot(unsigned id) const { return is_item_slot(id) || is_shot_slot(id); }

  [[nodiscard]] unsigned row_index(unsigned id) const { return world_.row(id); }

  [[nodiscard]] int shot_type(int id) const {
    if (id < 0 || !is_shot_slot(static_cast<unsigned>(id))) return -1;
    return shot_code + static_cast<int>(this->shots_.form(row_index(static_cast<unsigned>(id))));
  }

  auto& body_columns(Slot slot) { return this->draw_data(slot); }

  auto& body_columns(unsigned id) { return body_columns(resolve_slot(id)); }

  auto& body_color(Slot slot) { return body_columns(slot).color[slot.row]; }

  void body_alpha(Slot slot, int a) { body_color(slot) = session::set_color_a(body_color(slot), a); }

  unsigned& property_set_index(unsigned id) { return props_[id]; }

  auto* render_at(int id) {
    if (id < 0) return static_cast<decltype(std::declval<Pointer>()->render_part())>(nullptr);
    auto* obj = get_object_pointer(static_cast<unsigned>(id));
    return obj ? obj->render_part() : nullptr;
  }

  bool renderable(int id) {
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

  void set_object_shader(int id, Shader shader) {
    if (id < 0) return;
    auto s = resolve_slot(static_cast<unsigned>(id));
    if (s.body()) body_columns(s).shader[s.row] = shader;
    else if (s.kind() == world::Kind::sprite) sprites_.shader[s.row] = shader;
    else if (auto* render = render_at(id)) render->set_shader(shader);
  }

  void apply_primitive(int id, auto&& apply) {
    if (id < 0) return;
    if (is_sprite_slot(static_cast<unsigned>(id))) {
      auto sprite = this->sprite_row(static_cast<unsigned>(id));
      apply(&sprite);
    } else if (auto* obj = get_object_pointer(static_cast<unsigned>(id)))
      if (auto* prim = obj->prim_part()) apply(prim);
  }

  void detach(unsigned id) {
    if (id < shells_.size())
      if (auto* old = std::exchange(shells_[id], nullptr)) old->set_object_manager(nullptr);
  }

  void disconnect() {
    for (auto* obj: shells_)
      if (obj) obj->set_object_manager(nullptr);
    shells_.clear();
  }

  void recycle(Pointer object) {
    if (!object || object->id_object_ < 0) return;
    auto id = static_cast<unsigned>(object->id_object_);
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
    object->id_object_       = static_cast<int>(id);
    object->trace_generation = world_.current(id).generation;
    object->set_object_manager(host);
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

  void set_object_active(int id, bool active) { this->activate_object(id, active); }

  void erase_owned(std::int64_t script_id, auto remove) {
    if (script_id != -1)
      this->delete_by_script_id(script_id, [](Entry const& obj) { return obj->get_script_id(); }, remove);
  }

  void release_all(auto& host, auto stop) {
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

  [[nodiscard]] bool update(auto& host, auto active) {
    this->compact([](Entry& obj) {
      if (obj == nullptr) return false;
      obj = Entry{};
      return true;
    });
    host.compact_motion_bodies();
    active();
    return this->flush_sounds();
  }

  int get_render_bucket_capacity() const { return static_cast<int>(buckets_.size()); }

  void set_render_bucket_capacity(int count) {
    if (count > 0) buckets_.resize(static_cast<std::size_t>(count));
  }

  void clear_render_object() { buckets_.clear_buckets(); }

  void set_shader(Shader shader, double start, double end) { buckets_.set_shader_range(shader, start, end); }

  void reset_shader() { buckets_.reset_all_shaders(); }

  void reset_shader(double start, double end) { buckets_.reset_shader_range(start, end); }

  auto get_shader(int index) -> Shader { return buckets_.shader_at(index); }

  void reserve_sound(Player const& player, SoundPlayerState::PlayStyle const& style) { this->reserve(player, style); }

  void delete_reserved_sound(Player const& player) { this->cancel(player); }

  auto set_fog_enable(bool enabled) -> void { buckets_.fog_enabled_ = enabled; }

  void set_fog_param(bool enabled, std::uint32_t color, float start, float end) {
    buckets_.set_fog(enabled, color, {start, end});
  }

  [[nodiscard]] std::int64_t get_total_object_create_count() const noexcept { return this->total_object_create_count_; }

  [[nodiscard]] bool is_fog_enable() const noexcept { return buckets_.fog_enabled_; }

  [[nodiscard]] auto get_fog_color() const { return buckets_.fog_color_; }

  [[nodiscard]] float get_fog_start() const { return buckets_.fog_start_; }

  [[nodiscard]] float get_fog_end() const { return buckets_.fog_end_; }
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

  [[nodiscard]] int get_width() const { return data ? data->get_width() : 0; }

  [[nodiscard]] int get_height() const { return data ? data->get_height() : 0; }

  [[nodiscard]] session::Extent extent() const { return {get_width(), get_height()}; }

  bool request(std::string const&, ImageRequest);

  bool create_from_file(std::string const& path) { return request(path, ImageRequest::file); }

  bool create_from_file_in_load_thread(std::string const& path) { return request(path, ImageRequest::background); }

  bool create_target_texture(std::string const& name) { return request(name, ImageRequest::target); }
};

using Image = std::shared_ptr<Texture>;

struct Shader: runtime::ShaderHost {
  std::string path;
  Device*                             device{};
  std::shared_ptr<preload::GpuEffect> effect;
  bool                                create_from_file(std::string const&);
  void                                begin_effect(int pass = 0);
  void                                end_effect();

  void set_technique(std::string name) { technique(std::move(name)); }

  void set_texture(std::string name, Image const& image) { texture(std::move(name), image ? image->data : nullptr); }

  void set_scalar_parameter(std::string key, float value) { set(std::move(key), value); }

  void set_matrix(std::string key, math::Mat4 const& value) { set(std::move(key), value); }

  void set_matrix_array(std::string key, std::vector<math::Mat4> value) { set(std::move(key), std::move(value)); }

  void set_vector(std::string key, math::Vec4 value) { set(std::move(key), value); }

  std::map<std::string, std::vector<float>, std::less<>> float_arrays;

  void set_float_array(std::string key, std::vector<float> value) {
    float_arrays[key] = value;
    set(std::move(key), std::move(value));
  }
};

using Effect = std::shared_ptr<Shader>;

struct Mesh: runtime::MeshInstance {
  Device*      device{};
  bool         skinned{};
  std::string path_;
  Effect       shader_, skin;
  bool         create_from_file(std::string const&);
};

struct Camera {
  session::Camera3D* projection{};
  session::Camera2D* plane{};

  [[nodiscard]] math::Vec2 transform_coordinate_to_2d(math::Vec3 p) const {
    return projection ? projection->project(p) : math::Vec2{};
  }

  void reset() {
    if (plane && projection) plane->reset(projection->screen);
  }
};

struct TextGeometry {
  text::TextInfo     info;
  runtime::TextBatch batch;
};

struct Device {
  std::map<std::string, Effect, std::less<>> shaders;
  std::array<double, 2> invalid_position{};
  std::array<double, 3> division_rates{100, 100, 100};
  std::optional<Callback<int(std::string_view)>>                                        units;
  runtime::Services                                                                      services{};
  runtime::ClientServices                                                                client{};
  Camera                                                                                 camera{};
  Image                                                                                  target;
  shader::PassStack<Shader*>                                                             passes;
  std::optional<Callback<runtime::TextureRef(std::string const&, ImageRequest)>>        image;
  std::optional<Callback<runtime::Player(std::string const&, bool)>>                    sound;
  std::optional<Callback<bool(Mesh&, std::string const&)>>                              model;
  std::optional<Callback<bool(Shader&, std::string const&)>>                            program;
  std::optional<Callback<std::string()>>                                                last_error;
  std::optional<Callback<bool(std::string const&)>>                                     font;
  std::optional<Callback<TextGeometry(std::string const&, text::LayoutOptions const&)>> layout;
  std::optional<Callback<input::VirtualKey*(int)>>                                       key;
  std::optional<Callback<math::Vec2()>>                                                  mouse;
  std::optional<Callback<void(Texture*, std::string const&, Rectangle const&)>>         save;
  std::optional<Callback<void(session::VertexStream)>>                                   observe;
  std::optional<Callback<void(std::string const&)>>                                     failure;
  std::optional<Callback<void(Image const&)>>                                            select;

  [[nodiscard]] runtime::TextureRef acquire_canonical(std::string const& path) const {
    return image ? (*image)(path, ImageRequest::canonical) : nullptr;
  }

  [[nodiscard]] auto version() const noexcept -> std::uint64_t {
    return services.textures ? services.textures->version() : 0;
  }

  [[nodiscard]] auto get_texture_data(std::string const& path) const -> runtime::TextureRef {
    return services.textures ? services.textures->find(path) : nullptr;
  }

  [[nodiscard]] Image get_texture(std::string const& path);

  [[nodiscard]] runtime::Player get_player(std::string const& path, bool create = false) const {
    return sound ? (*sound)(path, create) : nullptr;
  }

  [[nodiscard]] auto shader_error() const -> std::string { return last_error ? (*last_error)() : std::string{}; }

  [[nodiscard]] bool add_font_from_file(std::string const& path) const { return font && (*font)(path); }

  [[nodiscard]] auto get_virtual_key(int id) const -> input::VirtualKey* { return key ? (*key)(id) : nullptr; }

  [[nodiscard]] int get_virtual_key_state(int id) const {
    auto* k = get_virtual_key(id);
    return k ? k->get_key_state() : 0;
  }

  [[nodiscard]] auto get_mouse_position() const -> math::Vec2 { return mouse ? (*mouse)() : math::Vec2{}; }

  [[nodiscard]] int get_screen_width() const { return services.graphics ? services.graphics->width : 0; }

  [[nodiscard]] int get_screen_height() const { return services.graphics ? services.graphics->height : 0; }

  [[nodiscard]] bool rendering() const { return services.graphics && services.graphics->active(); }

  [[nodiscard]] bool is_pixel_shader_supported(int major, int minor) const {
    return rendering() && (major < 3 || (major == 3 && minor == 0));
  }

  [[nodiscard]] auto get_camera() -> Camera* {
    camera = {services.camera, services.camera2d};
    return &camera;
  }

  [[nodiscard]] auto get_camera_2d() -> Camera* { return get_camera(); }

  [[nodiscard]] Image get_render_target() const { return target; }

  bool allow_target_change{true};
  auto set_allow_render_target_change(bool allow) -> void { allow_target_change = allow; }
  [[nodiscard]] auto is_allow_render_target_change() const -> bool { return allow_target_change; }

  void set_render_target(Image const&);
  auto with_render_target(Image const& image, std::function_ref<void()> render) -> void;
  void clear_render_target();

  void save_surface(Texture* texture, std::string const& path, Rectangle const* rect) {
    if (save && rect) (*save)(texture, path, *rect);
  }

  auto draw(session::VertexStream, runtime::TextureEntry const*, Effect const&, runtime::VertexContext = {}) -> void;
  void activate(Shader*, int);
};

struct Label {
  text::LayoutOptions options{};
  std::string        text;
  std::uint32_t       color{0xffffffffu};
  bool                camera{true};
  Label();

  auto set_fixed_width(int value) -> void { options.fixed_width = value; }
  [[nodiscard]] auto get_fixed_width() const -> int { return options.fixed_width; }

  void set_text(std::string s) { text = std::move(s); }

  [[nodiscard]] auto get_text() const -> std::string const& { return text; }

  void set_font_type(std::string_view name);

  void set_font_size(int size) { options.font.height = size; }

  void set_font_bold(bool value) { options.font.weight = value ? 700 : 400; }

  void set_font_italic(bool value) { options.font.italic = value; }

  void set_font_under_line(bool value) { options.font.underline = value; }

  void set_font_color_top(std::uint32_t value) { options.font.top = value; }

  void set_font_color_bottom(std::uint32_t value) { options.font.bottom = value; }

  void set_font_border_width(int value) { options.font.thickness = value; }

  void set_font_border_type(int value) { options.font.border = static_cast<text::Border>(value); }

  void set_font_border_color(std::uint32_t value) { options.font.edge = value; }

  void set_vertex_tint(std::uint32_t value) { color = value; }

  [[nodiscard]] auto get_vertex_color() const { return color; }

  void set_permit_camera(bool value) { camera = value; }

  void set_syntactic_analysis(bool value) { options.markup = value; }

  void set_max_width(int value) { options.width = value; }

  void set_max_height(int value) { options.height = value; }

  void set_line_pitch(int value) { options.leading = value; }

  void set_side_pitch(int value) { options.spacing = value; }

  void set_horizontal_alignment(int value) { options.horizontal = static_cast<text::Align>(value); }

  void set_vertical_alignment(int value) { options.vertical = static_cast<text::Align>(value); }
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
  binary,
  spline,
  spring_mass_system
};

class Object: public script::DxObjectState, public script::DxRenderState {
 public:
  explicit Object(Class type = Class::basic);
  ~Object();
  Object(Object const&)            = delete;
  Object(Object&&)                 = delete;
  Object& operator=(Object const&) = delete;
  Object& operator=(Object&&)      = delete;
  enum class StgTag : std::uint8_t { none, enemy, boss_scene, player, player_spell };
  Class const                                 kind;
  StgTag                                      stg_tag{StgTag::none};
  Objects*                                    manager_{};
  Device*                                     device{};
  Image                                       render_target;
  std::array<int, 3>                          filters{-1, -1, -1};
  bool                                        vertex_shader{}, default_transform{true};
  std::uint32_t                               render_tint{0xffffffffu};
  Effect                                      shader;
  std::optional<Callback<void()>>             tick;
  std::optional<Callback<void(bool, double)>> axis;

  void initialize_state() noexcept {}

  void set_object_manager(Objects*);

  [[nodiscard]] Object* render_part() { return render_part_ ? this : nullptr; }

  [[nodiscard]] Primitive* prim_part() noexcept;
  [[nodiscard]] int        get_render_priority_i() const;

  [[nodiscard]] math::Vec3 get_position() const { return position_; }

  [[nodiscard]] double raw_z() const { return position_.z; }

  void                 set_x_value(double);
  void                 set_y_value(double);
  void                 set_z(double);
  void                 set_angle_x(double);
  void                 set_angle_y(double);
  void                 set_angle_z(double);
  void                 set_scale_x(double);
  void                 set_scale_y(double);
  void                 set_scale_z(double);
  void                 set_rgb_components(int r, int g, int b);
  void                 set_opacity(int);
  [[nodiscard]] Effect get_shader() const;
  void                 set_shader(Effect);
  void                 run_frame_step();
  void                 render_frame();
  auto                 draw_object() -> void;
  void                 set_render_state();

  [[nodiscard]] session::Transform3D transform() const { return {position_, angle_, scale_}; }
};

struct ParticleInstance {
  session::Transform3D pose{};
  std::uint32_t        color{0xffffffffu};
  math::Vec3           extra{};
};

struct ParticleList {
  bool auto_clear{true};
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

  [[nodiscard]] bool flat() const noexcept { return kind == Class::plane || kind == Class::list; }

  void set_texture(Image texture) { image = std::move(texture); }

  [[nodiscard]] Image get_texture() const { return image; }

  [[nodiscard]] session::Extent extent() const { return image ? image->extent() : session::Extent{}; }

  void                     set_primitive_kind(int type);
  void                     resize_vertices(int count);
  [[nodiscard]] int        get_vertex_count() const;
  void                     set_vertex_coordinates(int index, float x, float y, float z);
  void                     set_vertex_texcoord(int index, float u, float v);
  void                     set_vertex_tint(int index, int r, int g, int b);
  void                     set_vertex_opacity(int index, int alpha);
  [[nodiscard]] math::Vec3 get_vertex_position(int);
  void                     set_source_rectangle(session::Rect);
  void                     set_destination_rect(session::Rect);
};

struct Plane: Primitive {
  enum class Shape : std::uint8_t { primitive, sprite, list };
  explicit Plane(Shape shape = Shape::primitive);
  session::SpriteList2DBuffer buffer{};
  bool                        camera{true}, actor{}, item_quads{};

  [[nodiscard]] Plane* actor_sprite() { return actor ? this : nullptr; }

  void set_destination_center();

  void set_permit_camera(bool permit) { camera = permit; }
};

struct List: Plane {
  bool auto_clear{};
  session::SpriteList2DBuffer previous;
  List(): Plane(Shape::list) {}

  [[nodiscard]] List* get_sprite_pointer() { return this; }

  void append_vertex();
  void freeze_vertices();

  void reset_vertex_count() { buffer.clear_vertex_count(); }
};

struct Space: Primitive {
  explicit Space(Class type = Class::space);
  session::Sprite3DBuffer buffer{};
  bool                    billboard{};
};

struct Billboard: Space {
  Billboard();

  [[nodiscard]] Billboard* get_sprite_pointer() { return this; }

  auto set_source_dest_rect(session::Rect rect, bool inset) -> void {
    auto const destination{session::centered(rect)};
    if (inset) {
      rect = {std::trunc(rect.left), std::trunc(rect.top), std::trunc(rect.right) - 1, std::trunc(rect.bottom) - 1};
    }
    set_source_rectangle(rect);
    set_destination_rect(destination);
  }

  void set_billboard_enable(bool enabled) { billboard = enabled; }
};

struct Trail: Space {
  Trail();
  session::Trajectory3DBuffer trail{};

  [[nodiscard]] Trail* get_object_pointer() { return this; }

  void set_first_line(math::Vec3 a, math::Vec3 b) { trail.set_initial_line(a, b); }

  void set_alpha_variation(int value) { trail.decay = value; }

  void set_complement_count(int count) { trail.subdivisions = count; }
};

struct DirectionalLightingState {
  std::optional<bool>                enabled, specular;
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

  void measure();

  [[nodiscard]] int get_total_width() {
    measure();
    return text_info_.width;
  }

  [[nodiscard]] int get_total_height() {
    measure();
    return text_info_.height;
  }

  [[nodiscard]] std::vector<int> get_text_count_cu();
};

struct Sound: Object, script::DxSoundState {
  Sound();

  ~Sound() { stop_binding(); }

  Sound(Sound const&)            = delete;
  Sound(Sound&&)                 = delete;
  Sound& operator=(Sound const&) = delete;
  Sound& operator=(Sound&&)      = delete;
  bool   load(std::string path);
};

struct EffectObject: Object {
  EffectObject();
};

struct FileObject: Object {
  explicit FileObject(Class type): Object(type) { requires_tick_ = false; }

  bool               open_r(std::string const& path);
  bool               open_w(std::string const& path);
  bool               store();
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

  void release_shot(unsigned id) {
    if (retire_shot) (*retire_shot)(id);
  }

  void release_item(unsigned row) {
    if (retire_item) (*retire_item)(row);
  }

  void compact_motion_bodies(bool all = false) {
    if (compact_bodies) (*compact_bodies)(all);
  }

  double body_axis_ref(int id, bool y, std::optional<double> set = {}) {
    return body_axis ? (*body_axis)(id, y, set) : 0;
  }

  [[nodiscard]] bool object_position(int id, math::Vec3& pos);
  int                insert_sprite(std::int64_t owner);
  int                add_object(Entry const&, bool active = true);
  void               add_object(int, Entry const&, bool active = true);
  void               delete_object(int);
  void               delete_object_by_script_id(std::int64_t);
  void               clear_object();
  void               work_object();
  void               advance_active();
  void               drain_transient();
  void               clear_render_object() {
    dx::Table::clear_render_object();
    drain_transient();
  }
  std::unordered_map<int, std::array<int, 3>> sprite_filters;
  std::unordered_map<int, Image> slot_targets;
  std::unordered_set<int> untransformed;
  std::vector<std::int64_t> exist_frames;
  unsigned last_property_key{};
  auto advance_frames() -> void;
  auto draw_slot(int id, std::function_ref<void()> draw) -> void;
  void               prepare_render_object();
  void               draw_priority_bucket(int, bool* cleared = nullptr);
  void               draw_sprite(unsigned);
  void               render_object();
};
}  // namespace engine::dx
