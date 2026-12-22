export module dnc.engine.scene;
import std;
import dnc.engine.math;
import dnc.engine.render_types;
import dnc.engine.world;
import dnc.engine.script.vm;

export namespace engine::session {
[[nodiscard]] constexpr auto set_color_a(PackedColor color, int value) noexcept -> PackedColor {
  return (color & ~(PackedColor{255} << 24u)) | (static_cast<PackedColor>(std::clamp(value, 0, 255)) << 24u);
}

[[nodiscard]] constexpr auto get_color_a(PackedColor color) noexcept -> std::uint8_t {
  return static_cast<std::uint8_t>(color >> 24u);
}

[[nodiscard]] constexpr auto set_color_r(PackedColor color, int value) noexcept -> PackedColor {
  return (color & ~(PackedColor{255} << 16u)) | (static_cast<PackedColor>(std::clamp(value, 0, 255)) << 16u);
}

[[nodiscard]] constexpr auto get_color_r(PackedColor color) noexcept -> std::uint8_t {
  return static_cast<std::uint8_t>(color >> 16u);
}

[[nodiscard]] constexpr auto set_color_g(PackedColor color, int value) noexcept -> PackedColor {
  return (color & ~(PackedColor{255} << 8u)) | (static_cast<PackedColor>(std::clamp(value, 0, 255)) << 8u);
}

[[nodiscard]] constexpr auto get_color_g(PackedColor color) noexcept -> std::uint8_t {
  return static_cast<std::uint8_t>(color >> 8u);
}

[[nodiscard]] constexpr auto set_color_b(PackedColor color, int value) noexcept -> PackedColor {
  return (color & ~(PackedColor{255} << 0u)) | (static_cast<PackedColor>(std::clamp(value, 0, 255)) << 0u);
}

[[nodiscard]] constexpr auto get_color_b(PackedColor color) noexcept -> std::uint8_t {
  return static_cast<std::uint8_t>(color >> 0u);
}

[[nodiscard]] auto white_vertex() noexcept -> TransformedVertex;
void               set_rgb(std::span<TransformedVertex> vertices, int r, int g, int b);
void set_uv_rect(std::span<TransformedVertex> vertices, double l, double t, double r, double b, float w, float h);
void set_xy_rect(std::span<TransformedVertex> vertices, double l, double t, double r, double b);
void center_rect(std::span<TransformedVertex> vertices, int width, int height);

template<class TextureRef, class ShaderRef>
struct SpriteRowView {
  using Columns = world::SpriteColumns<math::Vec3, TransformedVertex, TextureRef, ShaderRef>;
  Columns& cols;
  unsigned row;

  static auto white_vertex() noexcept -> TransformedVertex { return session::white_vertex(); }

  auto vertices() const { return cols.vertices(row); }

  auto vertex_count() const -> int { return cols.vertex_count[row]; }

  void set_vertex_count(int count) {
    if (count < 0) return;
    cols.vertex_count[row] = count;
    cols.extra[row].resize(count > 4 ? static_cast<unsigned>(count) : 0u);
    std::ranges::fill(vertices(), white_vertex());
  }

  void set_primitive_type(int type) { cols.primitive[row] = type; }

  void set_vertex_position(int i, float x, float y, float z = 1.f) {
    if (auto span = vertices(); static_cast<unsigned>(i) < span.size()) span[i].position = {x - .5f, y - .5f, z, 1};
  }

  auto vertex_position(int i) const -> math::Vec3 {
    if (static_cast<unsigned>(i) >= vertices().size()) return {0, 0, 0};
    auto p = vertices()[i].position;
    return {p.x + .5f, p.y + .5f, 0};
  }

  void set_vertex_uv(int i, float u, float v) {
    if (auto span = vertices(); static_cast<unsigned>(i) < span.size()) span[i].texcoord = {u, v};
  }

  void set_vertex_color(int i, int r, int g, int b) {
    if (auto span = vertices(); static_cast<unsigned>(i) < span.size()) set_rgb(span.subspan(i, 1), r, g, b);
  }

  // Match the positional script interface.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void set_vertex_alpha(int index, int alpha) {
    if (auto span = vertices(); static_cast<unsigned>(index) < span.size()) {
      auto& v = span[index].diffuse_color;
      v       = set_color_a(v, alpha);
    }
  }

  void set_alpha(int a) {
    for (auto& v: vertices()) v.diffuse_color = set_color_a(v.diffuse_color, a);
  }

  void set_color(int r, int g, int b) { set_rgb(vertices(), r, g, b); }

  void set_source_rect(double l, double t, double r, double b, float w, float h) {
    set_uv_rect(vertices(), l, t, r, b, w, h);
  }

  void set_dest_rect(double l, double t, double r, double b) { set_xy_rect(vertices(), l, t, r, b); }

  void set_dest_center(int width, int height) { center_rect(vertices(), width, height); }
};

template<class ShaderRef>
class SceneBuckets {
  std::vector<std::vector<unsigned>> buckets_;
  std::vector<ShaderRef>             shaders_;

 public:
  bool        fog_enabled_{};
  PackedColor fog_color_{0xffffffffu};
  float       fog_start_{}, fog_end_{};

  explicit SceneBuckets(std::size_t n = 101): buckets_(n), shaders_(n) {}

  void resize(std::size_t n) {
    buckets_.resize(n);
    shaders_.resize(n);
  }

  auto size() const noexcept -> std::size_t { return buckets_.size(); }

  void clear_buckets() {
    for (auto& ids: buckets_) ids.clear();
  }

  void push(int priority, unsigned id) {
    if (static_cast<unsigned>(priority) < size()) buckets_[priority].push_back(id);
  }

  auto& bucket(std::size_t i) { return buckets_[i]; }

  auto const& buckets() const { return buckets_; }

  void set_shader_range(ShaderRef shader, double min_p, double max_p) {
    if (!size() || !std::isfinite(min_p) || !std::isfinite(max_p)) return;
    auto const last = static_cast<double>(size() - 1);
    auto const lo = std::trunc(min_p * last + .5), hi = std::trunc(max_p * last + .5);
    if (lo < 0 || lo > last || hi < lo) return;
    std::ranges::fill(
      shaders_.begin() + static_cast<std::ptrdiff_t>(lo),
      shaders_.begin() + static_cast<std::ptrdiff_t>(std::min(hi, last)) + 1,
      shader
    );
  }

  void reset_shader_range(double min_p, double max_p) { set_shader_range({}, min_p, max_p); }

  void reset_all_shaders() { std::ranges::fill(shaders_, ShaderRef{}); }

  auto shader_at(int priority) const -> ShaderRef {
    return static_cast<unsigned>(priority) < size() ? shaders_[priority] : ShaderRef{};
  }

  // Match the positional script interface.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void set_fog(bool enabled, PackedColor color, float start, float end) {
    fog_enabled_ = enabled;
    fog_color_   = color;
    fog_start_   = start;
    fog_end_     = end;
  }
};

template<class LegacyRef, class TextureRef, class ShaderRef>
class ScenePool {
 public:
  using View    = SpriteRowView<TextureRef, ShaderRef>;
  using Columns = typename View::Columns;
  using Draw    = world::DrawColumns<math::Vec3, ShaderRef>;
  world::SlotTable                          world_;
  std::vector<LegacyRef>                    legacy_;
  world::ObjPropStore<script::ScriptValue>  properties_;
  std::vector<unsigned>                     props_;
  Columns                                   sprites_;
  world::ItemColumns<math::Vec3, ShaderRef> items_;
  world::ShotColumns<math::Vec3, ShaderRef> shots_;
  SceneBuckets<ShaderRef>                   buckets_;
  std::int64_t                              totalObjectCreateCount_{};
  int                                       limit_;
  using Expansion = void                    (*)(int, int);
  Expansion                                 expanded{};

  explicit ScenePool(int initial = 65536): limit_(std::max(initial, 1)) {}

  void grow(std::size_t n) {
    world_.grow(n);
    legacy_.resize(world_.capacity());
    props_.resize(world_.capacity());
  }

  void set_limit(int n) {
    if (n > 0) {
      limit_ = n;
      if (world_.capacity()) grow(n);
    }
  }

  void ensure_space() {
    if (!world_.capacity()) grow(limit_);
    if (world_.unused() <= world_.capacity() / 2) {
      int old = limit_;
      set_limit(old + std::max(1, old / 2));
      if (expanded) expanded(old, limit_);
    }
  }

  auto add_sprite(std::int64_t owner, int blend = 1, int primitive = 5) -> unsigned {
    return add_sprite(owner, blend, primitive, [](unsigned) {});
  }

  auto add_sprite(std::int64_t owner, int blend, int primitive, auto detach) -> unsigned {
    ensure_space();
    auto id = world_.insert(world::Kind::sprite);
    detach(id);
    legacy_[id] = LegacyRef{};
    world_.relocate(id, sprites_.append({id, owner, blend, primitive, white_vertex()}));
    world_.activate(id, false);
    ++totalObjectCreateCount_;
    return id;
  }

  auto add_legacy(LegacyRef const& object) -> unsigned {
    ensure_space();
    auto id     = world_.insert();
    legacy_[id] = object;
    ++totalObjectCreateCount_;
    return id;
  }

  auto view(unsigned id) -> View { return {sprites_, world_.row(id)}; }

  auto exists(unsigned id) const -> bool { return world_.kind(id) != world::Kind::vacant; }

  auto draw_data(world::Slot slot) -> Draw& {
    return slot.kind() == world::Kind::shot ? static_cast<Draw&>(shots_) : static_cast<Draw&>(items_);
  }

  void activate(unsigned id, bool active, bool ticks = true) {
    auto slot = world_.resolve(id);
    if (slot.kind() == world::Kind::vacant) return;
    if (slot.body()) {
      if (std::exchange(draw_data(slot).flags[slot.row].active, active) == active) return;
    } else if (slot.kind() == world::Kind::sprite) {
      if (static_cast<bool>(std::exchange(sprites_.active[slot.row], active)) == active) return;
      ticks = false;
    }
    if (active) world_.activate(id, ticks);
    else world_.suspend(id);
  }

  auto valid_ids() const -> std::vector<int> {
    std::vector<int> ids;
    for (unsigned i = 0; i < world_.capacity(); ++i)
      if (exists(i)) ids.push_back(static_cast<int>(i));
    return ids;
  }

  void delete_by_script_id(std::int64_t owner, auto legacy_owner, auto remove) {
    for (unsigned id = 0; id < world_.capacity(); ++id) {
      auto slot = world_.resolve(id);
      if (slot.kind() == world::Kind::vacant) continue;
      auto script_id = slot.kind() == world::Kind::sprite ? sprites_.owner[slot.row]
                     : slot.body()                        ? draw_data(slot).owner[slot.row]
                                                          : legacy_owner(legacy_[id]);
      if (script_id == owner) remove(id);
    }
  }

  void erase_columns(unsigned id) {
    if (world_.kind(id) == world::Kind::sprite) sprites_.erase(world_.row(id));
    properties_.release(props_[id]);
    if (world_.erase(id)) world_.recycle(id);
  }

  void compact(auto release) {
    world_.compact([&](unsigned id) {
      if (!release(legacy_[id])) world_.recycle(id);
    });
    sprites_.compact(world_);
  }

  void reset_columns() {
    shots_      = {};
    items_      = {};
    sprites_    = {};
    properties_ = {};
    props_.assign(world_.capacity(), 0);
    buckets_.clear_buckets();
    world_.clear();
    legacy_.resize(world_.capacity());
  }

  auto prepare(auto visible, auto priority) -> std::optional<double> {
    buckets_.clear_buckets();
    for (std::size_t i = 0; i < world_.size(); ++i) {
      auto id   = world_.ordered(i);
      auto slot = world_.resolve(id);
      if (slot.kind() == world::Kind::vacant) continue;
      auto row    = slot.row;
      bool sprite = slot.kind() == world::Kind::sprite;
      if (!(sprite ? sprites_.visible[row] : slot.body() ? draw_data(slot).flags[row].visible : visible(legacy_[id])))
        continue;
      double pri = sprite      ? sprites_.priority[row]
                 : slot.body() ? draw_data(slot).priority[row]
                               : priority(legacy_[id]);
      if (!(pri >= 0 && pri <= 1)) return pri;
      if (!slot.body() && buckets_.size())
        buckets_.push(static_cast<int>(std::trunc(pri * static_cast<double>(buckets_.size() - 1) + .5)), id);
    }
    return {};
  }
};
}  // namespace engine::session
