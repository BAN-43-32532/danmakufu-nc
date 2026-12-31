module dnc.engine.session.dx;
import std;
import dnc.engine.core.math;
import dnc.engine.sim.world;
import dnc.engine.session.render_session;
import dnc.engine.script.vm;
import dnc.engine.script.file;
import dnc.engine.audio.sound;

namespace ranges = std::ranges;

namespace engine::dx {
namespace {
auto vertex_color(Objects& table, int id, int index) -> std::uint32_t {
  auto read = [index](auto vertices) {
    return index >= 0 && std::cmp_less(index, vertices.size()) ? vertices[static_cast<std::size_t>(index)].diffuse_color
                                                               : 0xffffffffu;
  };
  if (table.is_sprite_slot(static_cast<unsigned>(id)))
    return read(table.sprite_row(static_cast<unsigned>(id)).vertices());
  auto* obj{table.get_object_pointer(static_cast<unsigned>(id))};
  auto* primitive{obj ? obj->prim_part() : nullptr};
  if (!primitive) return 0xffffffffu;
  if (primitive->flat()) return read(static_cast<Plane&>(*primitive).buffer.vertices());
  return read(static_cast<Space&>(*primitive).buffer.vertices());
}

// Script coordinates and the arc table use doubles, unlike the render vertex buffers.
struct Vector3 {
  double x{}, y{}, z{};

  auto operator+(Vector3 v) const -> Vector3 { return {x + v.x, y + v.y, z + v.z}; }

  auto operator-(Vector3 v) const -> Vector3 { return {x - v.x, y - v.y, z - v.z}; }

  auto operator*(double k) const -> Vector3 { return {x * k, y * k, z * k}; }

  auto dot(Vector3 v) const -> double { return x * v.x + y * v.y + z * v.z; }

  auto length() const -> double { return std::sqrt(dot(*this)); }
};

template<class T>
auto read_at(std::vector<T> const& values, int index) -> T {
  if (values.empty()) return {};
  return values[ranges::min(static_cast<std::size_t>(index), values.size() - 1)];
}

template<class T>
auto set_at(std::vector<T>& values, int index, T value) -> void {
  if (index >= 0 && std::cmp_less(index, values.size())) values[static_cast<std::size_t>(index)] = value;
  else values.push_back(value);
}

template<class T>
auto remove_at(std::vector<T>& values, int index) -> bool {
  if (index < 0 || std::cmp_greater_equal(index, values.size())) return false;
  values.erase(values.begin() + index);
  return true;
}

struct SplineNode {
  Vector3 position, tangent;

  auto components() const -> std::vector<double> {
    return {position.x, position.y, position.z, tangent.x, tangent.y, tangent.z};
  }
};

struct Spline {
  static constexpr auto   kind{Class::spline};
  static constexpr auto   type{DxScript::OBJ_SPLINE};
  std::vector<SplineNode> nodes;
  std::vector<double>     arc;

  auto set(int index, SplineNode node) -> void {
    set_at(nodes, index, node);
    arc.clear();
  }

  auto align() -> void {
    if (nodes.size() < 2) return;
    arc.clear();
    if (nodes.size() == 2) {
      nodes.front().tangent = nodes.back().tangent = nodes.back().position - nodes.front().position;
      return;
    }
    auto const last{nodes.size() - 1};
    auto       endpoint = [&](std::size_t a, std::size_t b, std::size_t c) -> Vector3 {
      auto const start{nodes[a].position};
      return (nodes[b].position - start) * 2. - (nodes[c].position - start) * .5;
    };
    nodes.front().tangent = endpoint(0, 1, 2);
    nodes.back().tangent  = endpoint(last, last - 1, last - 2) * -1.;
    for (std::size_t i{1}; i < last; ++i) nodes[i].tangent = (nodes[i + 1].position - nodes[i - 1].position) * .5;
  }

  static auto parameter(double t) -> double { return std::isnan(t) ? 0. : ranges::clamp(t, 0., 1.); }

  auto sample(double t) const -> SplineNode {
    if (nodes.empty()) return {};
    auto const  span{parameter(t) * static_cast<double>(nodes.size() - 1)};
    auto const  index{static_cast<std::size_t>(span)};
    auto const& a{nodes[index]};
    auto const  u{span - static_cast<double>(index)};
    if (u == 0.) return a;
    auto const& b{nodes[index + 1]};
    // Cubic Hermite position and its derivative with respect to the local segment parameter.
    auto const  u2{u * u};
    auto const  u3{u2 * u};
    return {
      .position = a.position * (2 * u3 - 3 * u2 + 1)
                + b.position * (-2 * u3 + 3 * u2)
                + a.tangent * (u3 - 2 * u2 + u)
                + b.tangent * (u3 - u2),
      .tangent  = a.position * (6 * u2 - 6 * u)
                + b.position * (-6 * u2 + 6 * u)
                + a.tangent * (3 * u2 - 4 * u + 1)
                + b.tangent * (3 * u2 - 2 * u)
    };
  }

  auto build_arc() -> void {
    if (!arc.empty() || nodes.size() < 2) return;
    constexpr std::size_t precision{20};
    auto const            count{(nodes.size() - 1) * precision};
    auto const            increment{1. / static_cast<double>(count)};
    arc.reserve(count + 1);
    arc.push_back(0.);
    auto previous{nodes.front().position};
    for (std::size_t i{1}; i <= count; ++i) {
      auto const current{sample(static_cast<double>(i) * increment).position};
      arc.push_back(arc.back() + (current - previous).length());
      previous = current;
    }
  }

  auto length(double t) -> double {
    build_arc();
    if (arc.empty()) return 0.;
    auto const span{parameter(t) * static_cast<double>(arc.size() - 1)};
    auto const i{static_cast<std::size_t>(span)};
    if (i == arc.size() - 1) return arc.back();
    return arc[i] + (arc[i + 1] - arc[i]) * (span - static_cast<double>(i));
  }

  auto sample_arc(double t) -> SplineNode {
    build_arc();
    if (arc.empty() || !std::isfinite(arc.back())) return sample(0.);
    auto const distance{parameter(t) * arc.back()};
    auto const high{ranges::lower_bound(arc, distance)};
    if (high == arc.begin()) return sample(0.);
    auto const low{high - 1};
    auto const index{static_cast<double>(low - arc.begin()) + (distance - *low) / (*high - *low)};
    return sample(index / static_cast<double>(arc.size() - 1));
  }
};

struct MassNode {
  Vector3 position, velocity;
  double  mass{1.};
  bool    movable{true};
  Vector3 force{};
};

struct Spring {
  int    a{}, b{};
  double stiffness{1.}, damping{1.}, rest{};
};

struct ContactPlane {
  Vector3 position, normal{1., 0., 0.};
  double  stiffness{1.}, damping{1.}, epsilon{};
};

struct SpringSystem {
  static constexpr auto     kind{Class::spring_mass_system};
  static constexpr auto     type{DxScript::OBJ_SPRING_MASS_SYSTEM};
  Vector3                   gravity{};
  double                    drag{};
  std::vector<MassNode>     nodes;
  std::vector<Spring>       springs;
  std::vector<ContactPlane> planes;

  auto remove_node(int index) -> void {
    if (!remove_at(nodes, index)) return;
    std::erase_if(springs, [index](Spring const& s) -> bool { return s.a == index || s.b == index; });
    for (auto& s: springs) {
      if (s.a > index) --s.a;
      if (s.b > index) --s.b;
    }
  }

  auto set_spring(int index, Spring spring) -> void {
    if (
      spring.a < 0
      || spring.b < 0
      || std::cmp_greater_equal(spring.a, nodes.size())
      || std::cmp_greater_equal(spring.b, nodes.size())
    )
      return;
    if (spring.rest < 0.)
      spring.rest =
        (nodes[static_cast<std::size_t>(spring.b)].position - nodes[static_cast<std::size_t>(spring.a)].position)
          .length();
    set_at(springs, index, spring);
  }

  auto set_plane(int index, ContactPlane plane) -> void {
    auto const length{plane.normal.length()};
    if (!(length > 0.) || !std::isfinite(length)) return;
    plane.normal = plane.normal * (1. / length);
    set_at(planes, index, plane);
  }

  // zlabel scales the spring and plane contributions only. Gravity and drag are per frame.
  static auto spring_force(Vector3 delta, Vector3 velocity, double stiffness, double damping, double rest) -> Vector3 {
    constexpr double frame_step{1. / 60.};
    auto const       length{delta.length()};
    auto const       divisor{ranges::max(length, .001)};
    auto const       direction{delta * (1. / divisor)};
    auto const       elastic{delta * (stiffness * (rest - length) / divisor)};
    return (elastic - direction * (damping * velocity.dot(direction))) * frame_step;
  }

  auto step() -> void {
    for (auto& node: nodes) {
      if (!node.movable) continue;
      node.force = gravity * node.mass - node.velocity * drag;
      for (auto const& plane: planes) {
        auto const distance{(node.position - plane.position).dot(plane.normal)};
        if (distance >= plane.epsilon) continue;
        auto const projection{node.position + plane.normal * (plane.epsilon - distance)};
        node.force =
          node.force + spring_force(node.position - projection, node.velocity, plane.stiffness, plane.damping, 0.);
      }
    }
    for (auto const& spring: springs) {
      auto&      a{nodes[static_cast<std::size_t>(spring.a)]};
      auto&      b{nodes[static_cast<std::size_t>(spring.b)]};
      auto const force{
        spring_force(a.position - b.position, a.velocity - b.velocity, spring.stiffness, spring.damping, spring.rest)
      };
      if (a.movable) a.force = a.force + force;
      if (b.movable) b.force = b.force - force;
    }
    for (auto& node: nodes) {
      if (!node.movable || node.mass == 0.) continue;
      node.velocity = node.velocity + node.force * (1. / node.mass);
      node.position = node.position + node.velocity;
    }
  }
};

template<class State>
struct Simulation final: Object {
  State state;

  Simulation(): Object{State::kind} { type_object_ = State::type; }
};

template<class State>
auto simulation(Object* obj) -> State* {
  if (!obj || obj->is_deleted() || obj->kind != State::kind) return nullptr;
  return &static_cast<Simulation<State>*>(obj)->state;
}

template<class State>
auto copy_simulation(Ports const& ports, Object& source) -> Entry {
  auto copy{dx_create<Simulation<State>>(ports)};
  copy->state = static_cast<Simulation<State>&>(source).state;
  return copy;
}

auto sprite_animation(Object* obj) -> SpriteAnimation* {
  auto* primitive{obj && !obj->is_deleted() ? obj->prim_part() : nullptr};
  return primitive ? primitive->animation.get() : nullptr;
}

auto copy_object(Ports const& ports, Object& source) -> Entry {
  Entry result;
  switch (source.kind) {
  case Class::spline            : result = copy_simulation<Spline>(ports, source); break;
  case Class::spring_mass_system: result = copy_simulation<SpringSystem>(ports, source); break;
  case Class::basic             : result = dx_create<Object>(ports); break;
  case Class::plane             : result = dx_create<Plane>(ports); break;
  case Class::space             : result = dx_create<Space>(ports); break;
  case Class::billboard         : result = dx_create<Billboard>(ports); break;
  case Class::effect            : result = dx_create<EffectObject>(ports); break;
  case Class::list              : {
    auto  list{dx_create<List>(ports)};
    auto& old{static_cast<List&>(source)};
    list->previous   = old.previous;
    list->auto_clear = old.auto_clear;
    result           = list;
    break;
  }
  case Class::trail: {
    auto trail{dx_create<Trail>(ports)};
    trail->trail = static_cast<Trail&>(source).trail;
    result       = trail;
    break;
  }
  case Class::mesh: {
    auto  mesh{dx_create<Model>(ports)};
    auto& old{static_cast<Model&>(source)};
    mesh->lighting         = old.lighting;
    mesh->anime_           = old.anime_;
    mesh->time_            = old.time_;
    mesh->color_           = old.color_;
    mesh->b_coordinate_2d_ = old.b_coordinate_2d_;
    if (old.mesh_) mesh->mesh_ = std::make_unique<Mesh>(*old.mesh_);
    result = mesh;
    break;
  }
  case Class::label: {
    auto  text{dx_create<Text>(ports)};
    auto& old{static_cast<Text&>(source)};
    text->text_          = old.text_;
    text->center_        = old.center_;
    text->b_auto_center_ = old.b_auto_center_;
    text->charset        = old.charset;
    result               = text;
    break;
  }
  case Class::sound: {
    auto  sound{dx_create<Sound>(ports)};
    auto& old{static_cast<Sound&>(source)};
    if (old.player_ && !sound->load(old.player_->get_path())) return {};
    sound->style_ = old.style_;
    result        = sound;
    break;
  }
  case Class::lines: {
    auto lines{dx_create<Lines>(ports)};
    lines->file_ = static_cast<Lines&>(source).file_;
    result       = lines;
    break;
  }
  case Class::binary: {
    auto file{dx_create<Binary>(ports)};
    file->file = static_cast<Binary&>(source).file;
    file->code = static_cast<Binary&>(source).code;
    result     = file;
    break;
  }
  }
  return result;
}
}  // namespace

auto DxScript::clone_shell(Object& source, Entry const& result) -> int {
  if (!result) return ID_INVALID;
  auto& dest{*result};
  dest.type_object_                         = source.type_object_;
  dest.requires_tick_                       = source.requires_tick_;
  dest.b_visible_                           = source.b_visible_;
  dest.pri_render_                          = source.pri_render_;
  static_cast<script::DxRenderState&>(dest) = static_cast<script::DxRenderState const&>(source);
  dest.render_target                        = source.render_target;
  dest.filters                              = source.filters;
  dest.vertex_shader                        = source.vertex_shader;
  dest.default_transform                    = source.default_transform;
  dest.render_tint                          = source.render_tint;
  if (source.shader) dest.set_shader(std::make_unique<Shader>(*source.shader));
  if (auto* from{source.prim_part()}) {
    auto& to{*dest.prim_part()};
    to.image    = from->image;
    to.topology = from->topology;
    to.indices  = from->indices;
    if (from->particles) to.particles = std::make_unique<ParticleList>(*from->particles);
    if (from->animation) to.animation = std::make_unique<SpriteAnimation>(*from->animation);
    if (from->flat()) {
      auto& a{static_cast<Plane&>(*from)};
      auto& b{static_cast<Plane&>(to)};
      b.buffer     = a.buffer;
      b.camera     = a.camera;
      b.actor      = a.actor;
      b.item_quads = a.item_quads;
    } else {
      static_cast<Space&>(to).buffer    = static_cast<Space&>(*from).buffer;
      static_cast<Space&>(to).billboard = static_cast<Space&>(*from).billboard;
    }
  }
  auto const id = add_object(result, source.b_active_);
  if (id != ID_INVALID) dest.id_script_ = source.id_script_;
  return id;
}

auto DxScript::sprite_start_animation(int id, int animation, bool reversed, int loops) -> void {
  if (auto* state{sprite_animation(get_object_pointer(id))}) {
    bool const found{state->sequences.contains(animation)};
    state->play = {.id = found ? animation : -1, .limit = loops, .reversed = reversed, .active = found};
  }
}

auto DxScript::sprite_start_animation(int id, int animation, bool reversed) -> void {
  sprite_start_animation(id, animation, reversed, 0);
}

auto DxScript::sprite_pause_animation(int id) -> void {
  if (auto* state{sprite_animation(get_object_pointer(id))}) state->play.active = false;
}

auto DxScript::sprite_resume_animation(int id) -> void {
  if (auto* state{sprite_animation(get_object_pointer(id))}; state && state->play.id >= 0) state->play.active = true;
}

auto DxScript::sprite_stop_animation(int id) -> void {
  if (auto* state{sprite_animation(get_object_pointer(id))}) state->play = {};
}

auto DxScript::sprite_clear_animation(int id, int animation) -> void {
  if (auto* state{sprite_animation(get_object_pointer(id))}; state && animation >= 0) {
    if (state->play.id == animation) state->play = {};
    state->sequences.erase(animation);
  }
}

auto DxScript::sprite_clear_all_animation(int id) -> void {
  if (auto* state{sprite_animation(get_object_pointer(id))}) {
    if (state->play.id >= 0) state->play = {};
    state->sequences.clear();
  }
}

auto DxScript::sprite_get_animation_id(int id) -> int {
  auto const* state{sprite_animation(get_object_pointer(id))};
  return state ? state->play.id : 0;
}

auto DxScript::sprite_is_reversed_animation(int id) -> bool {
  auto const* state{sprite_animation(get_object_pointer(id))};
  return state && state->play.reversed;
}

auto DxScript::sprite_add_animation_frame(int id, int animation, int length, int left, int top, int right, int bottom)
  -> void {
  if (auto* state{sprite_animation(get_object_pointer(id))}; state && animation >= 0) {
    session::Rect const source{
      static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
    };
    state->sequences[animation].push_back({.length = length, .source = source});
  }
}

auto DxScript::sprite_add_animation_frame(int id, int animation, int length, ScriptValue const& rect) -> void {
  if (!sprite_animation(get_object_pointer(id))) return;
  if (!rect.owns_array() || rect.length_as_array() != 4)
    return report_script_error(L"Incorrect value type. (Expected array of size 4)");
  auto at = [&](unsigned i) -> int { return static_cast<int>(rect.index_as_array(i).as_int()); };
  sprite_add_animation_frame(id, animation, length, at(0), at(1), at(2), at(3));
}

auto DxScript::sprite_is_complete_animation(int id) -> bool {
  auto const* state{sprite_animation(get_object_pointer(id))};
  // zlabel reports completion when all playback counters are at their initial values.
  return state && state->play.loops == 0 && state->play.complete_loop();
}

auto DxScript::sprite_is_complete_loop(int id) -> bool {
  auto const* state{sprite_animation(get_object_pointer(id))};
  return state && state->play.complete_loop();
}

auto DxScript::sprite_is_complete_frame(int id) -> bool {
  auto const* state{sprite_animation(get_object_pointer(id))};
  return state && state->play.elapsed == 0;
}

auto DxScript::sprite_is_animating(int id) -> bool {
  auto const* state{sprite_animation(get_object_pointer(id))};
  return state && state->play.active;
}

auto DxScript::spline_create() -> int {
  if (!check_run_in_main_thread()) return ID_INVALID;
  return add_object(dx_create<Simulation<Spline>>(ports_));
}

auto DxScript::spline_add_node(int id, double x, double y) -> void { spline_add_node(id, x, y, 0., 0., 0., 0.); }

auto DxScript::spline_add_node(int id, double x, double y, double z) -> void {
  spline_add_node(id, x, y, z, 0., 0., 0.);
}

auto DxScript::spline_add_node(int id, double x, double y, double dx, double dy) -> void {
  spline_add_node(id, x, y, 0., dx, dy, 0.);
}

auto DxScript::spline_add_node(int id, double x, double y, double z, double dx, double dy, double dz) -> void {
  spline_set_node(id, -1, x, y, z, dx, dy, dz);
}

auto DxScript::spline_set_node(int id, int index, double x, double y, double z, double dx, double dy, double dz)
  -> void {
  if (auto* curve{simulation<Spline>(get_object_pointer(id))})
    curve->set(
      index,
      {
        .position = { x,  y,  z},
          .tangent = {dx, dy, dz}
    }
    );
}

auto DxScript::spline_get_node(int id, int index) -> std::vector<double> {
  auto* curve{simulation<Spline>(get_object_pointer(id))};
  return (curve ? read_at(curve->nodes, index) : SplineNode{}).components();
}

auto DxScript::spline_get_node_count(int id) -> int {
  auto* curve{simulation<Spline>(get_object_pointer(id))};
  return curve ? static_cast<int>(curve->nodes.size()) : 0;
}

auto DxScript::spline_get_arc_length(int id, double t) -> double {
  auto* curve{simulation<Spline>(get_object_pointer(id))};
  return curve ? curve->length(t) : 0.;
}

auto DxScript::spline_align(int id) -> void {
  if (auto* curve{simulation<Spline>(get_object_pointer(id))}) curve->align();
}

auto DxScript::spline_lerp(int id, double t) -> std::vector<double> {
  auto* curve{simulation<Spline>(get_object_pointer(id))};
  return (curve ? curve->sample(t) : SplineNode{}).components();
}

auto DxScript::spline_lerp_arc(int id, double t) -> std::vector<double> {
  auto* curve{simulation<Spline>(get_object_pointer(id))};
  return (curve ? curve->sample_arc(t) : SplineNode{}).components();
}

auto DxScript::spring_create() -> int {
  if (!check_run_in_main_thread()) return ID_INVALID;
  return add_object(dx_create<Simulation<SpringSystem>>(ports_));
}

auto DxScript::spring_step(int id) -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))}) system->step();
}

auto DxScript::spring_set_gravity(int id, double x, double y, double z) -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))}) system->gravity = {x, y, z};
}

auto DxScript::spring_set_global_drag(int id, double drag) -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))}) system->drag = drag;
}

auto DxScript::spring_add_node(
  int    id,
  double x,
  double y,
  double z,
  double vx,
  double vy,
  double vz,
  double mass,
  bool   movable
) -> void {
  spring_set_node(id, -1, x, y, z, vx, vy, vz, mass, movable);
}

auto DxScript::spring_set_node(
  int    id,
  int    index,
  double x,
  double y,
  double z,
  double vx,
  double vy,
  double vz,
  double mass,
  bool   movable
) -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))})
    set_at(
      system->nodes,
      index,
      MassNode{
        .position = { x,  y,  z},
          .velocity = {vx, vy, vz},
          .mass = mass, .movable = movable
    }
    );
}

auto DxScript::spring_get_node(int id, int index) -> std::vector<double> {
  auto*      system{simulation<SpringSystem>(get_object_pointer(id))};
  auto const node{system ? read_at(system->nodes, index) : MassNode{}};
  return {
    node.position.x, node.position.y, node.position.z, node.velocity.x, node.velocity.y, node.velocity.z, node.mass
  };
}

auto DxScript::spring_remove_node(int id, int index) -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))}) system->remove_node(index);
}

auto DxScript::spring_add_spring(int id, int a, int b, double stiffness, double damping, double rest) -> void {
  spring_set_spring(id, -1, a, b, stiffness, damping, rest);
}

auto DxScript::spring_set_spring(int id, int index, int a, int b, double stiffness, double damping, double rest)
  -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))})
    system->set_spring(index, {.a = a, .b = b, .stiffness = stiffness, .damping = damping, .rest = rest});
}

auto DxScript::spring_get_spring(int id, int index) -> std::vector<double> {
  auto*      system{simulation<SpringSystem>(get_object_pointer(id))};
  auto const s{system ? read_at(system->springs, index) : Spring{}};
  // GetSpring returns kd before ks, unlike AddSpring and SetSpring.
  return {static_cast<double>(s.a), static_cast<double>(s.b), s.damping, s.stiffness, s.rest};
}

auto DxScript::spring_remove_spring(int id, int index) -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))}) remove_at(system->springs, index);
}

auto DxScript::spring_add_plane(
  int    id,
  double x,
  double y,
  double z,
  double nx,
  double ny,
  double nz,
  double stiffness,
  double damping,
  double epsilon
) -> void {
  spring_set_plane(id, -1, x, y, z, nx, ny, nz, stiffness, damping, epsilon);
}

auto DxScript::spring_set_plane(int id, int index, double x, double y, double z, double nx, double ny, double nz)
  -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))}) {
    auto plane{read_at(system->planes, index)};
    plane.position = {x, y, z};
    plane.normal   = {nx, ny, nz};
    system->set_plane(index, plane);
  }
}

auto DxScript::spring_set_plane(
  int    id,
  int    index,
  double x,
  double y,
  double z,
  double nx,
  double ny,
  double nz,
  double stiffness,
  double damping,
  double epsilon
) -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))})
    system->set_plane(
      index,
      {
        .position = { x,  y,  z},
          .normal = {nx, ny, nz},
          .stiffness = stiffness, .damping = damping, .epsilon = epsilon
    }
    );
}

auto DxScript::spring_get_plane(int id, int index) -> std::vector<double> {
  auto*      system{simulation<SpringSystem>(get_object_pointer(id))};
  auto const p{system ? read_at(system->planes, index) : ContactPlane{}};
  return {
    p.position.x, p.position.y, p.position.z, p.normal.x, p.normal.y, p.normal.z, p.stiffness, p.damping, p.epsilon
  };
}

auto DxScript::spring_remove_plane(int id, int index) -> void {
  if (auto* system{simulation<SpringSystem>(get_object_pointer(id))}) remove_at(system->planes, index);
}

auto DxScript::clone_plain(int id) -> int {
  auto source = get_object(id);
  if (!source || source->stg_tag != Object::StgTag::none) return ID_INVALID;
  return clone_shell(*source, copy_object(ports_, *source));
}

auto DxScript::Obj_Clone(int id) -> int {
  if (
    !check_run_in_main_thread()
    || !obj_manager_
    || id < 0
    || !object_table().is_existing_object(static_cast<unsigned>(id))
  )
    return ID_INVALID;
  auto const result = clone_stage_ ? clone_stage_(*this, id) : clone_plain(id);
  if (result == ID_INVALID) return result;
  auto& table = object_table();
  if (auto it = table.slot_targets.find(id); it != table.slot_targets.end())
    table.slot_targets.emplace(result, it->second);
  if (auto it = table.sprite_filters.find(id); it != table.sprite_filters.end())
    table.sprite_filters.emplace(result, it->second);
  if (table.untransformed.contains(id)) table.untransformed.insert(result);
  auto&      frames{object_table().exist_frames};
  auto const age{Obj_GetExistFrame(id)};
  if (std::cmp_greater_equal(result, frames.size())) frames.resize(static_cast<std::size_t>(result) + 1);
  frames[static_cast<std::size_t>(result)] = age;
  Obj_CopyValueTable(result, id, 0);
  Obj_CopyValueTableI(result, id, 0);
  return result;
}

auto DxScript::Obj_CopyValueTable(int dest, int source, int mode) -> std::int64_t {
  auto& table{object_table()};
  if (
    !table.is_existing_object(static_cast<unsigned>(dest)) || !table.is_existing_object(static_cast<unsigned>(source))
  )
    return 0;
  auto const& from  = table.property_set_index(static_cast<unsigned>(source));
  auto&       store = table.properties_;
  auto const  size  = store.count(from);
  // The original mode 1 and 2 lookups consult the source itself.
  if (!mode) store.replace({.destination = table.property_set_index(static_cast<unsigned>(dest)), .source = from});
  return size;
}

auto DxScript::Obj_CopyValueTableI(int dest, int source, int mode) -> std::int64_t {
  auto& table{object_table()};
  if (
    !table.is_existing_object(static_cast<unsigned>(dest)) || !table.is_existing_object(static_cast<unsigned>(source))
  )
    return 0;
  auto&      maps = table.integer_properties;
  auto const it   = maps.find(static_cast<unsigned>(source));
  auto const size = it == maps.end() ? 0 : static_cast<std::int64_t>(it->second.size());
  if (!mode) {
    if (dest == source || it == maps.end()) maps.erase(static_cast<unsigned>(dest));
    else maps.insert_or_assign(static_cast<unsigned>(dest), it->second);
  }
  return size;
}

auto DxScript::Obj_GetExistFrame(int id) -> std::int64_t {
  auto& table{object_table()};
  return table.is_existing_object(static_cast<unsigned>(id)) && std::cmp_less(id, table.exist_frames.size())
         ? table.exist_frames[static_cast<std::size_t>(id)]
         : 0;
}

auto DxScript::Obj_SetParentScriptID(int id) -> void { Obj_SetParentScriptID(id, get_script_id()); }

auto DxScript::Obj_SetParentScriptID(int id, std::int64_t owner) -> void {
  auto&      table{object_table()};
  auto const slot{table.resolve_slot(static_cast<unsigned>(id))};
  if (slot.body()) table.body_columns(slot).owner[slot.row] = owner;
  else if (slot.kind() == world::Kind::sprite) table.sprites_.owner[slot.row] = owner;
  else if (auto* obj{get_object_pointer(id)}) obj->id_script_ = owner;
}

auto DxScript::Obj_GetParentScriptID(int id) -> std::int64_t {
  auto&      table{object_table()};
  auto const slot{table.resolve_slot(static_cast<unsigned>(id))};
  if (slot.body()) return table.body_columns(slot).owner[slot.row];
  if (slot.kind() == world::Kind::sprite) return table.sprites_.owner[slot.row];
  auto* obj{get_object_pointer(id)};
  return obj ? obj->id_script_ : ID_SCRIPT_FREE;
}

auto DxScript::ObjParticleList_ClearInstance(int id) -> void {
  if (auto* list{particle(id)}) {
    list->instances.clear();
    list->previous.clear();
  }
}

auto DxScript::ObjParticleList_SetAutoClearInstance(int id, bool enable) -> void {
  if (auto* list{particle(id)}) list->auto_clear = enable;
}

auto DxScript::ObjPrim_GetPrimitiveType(int id) -> int {
  auto& table{object_table()};
  if (table.is_sprite_slot(static_cast<unsigned>(id)))
    return table.sprites_.primitive[table.row_index(static_cast<unsigned>(id))];
  auto* obj{get_object_pointer(id)};
  auto* prim{obj ? obj->prim_part() : nullptr};
  return prim ? static_cast<int>(prim->topology) : 0;
}

auto DxScript::ObjPrim_GetTexture(int id) -> std::string {
  auto&               table{object_table()};
  runtime::TextureRef texture;
  if (table.is_sprite_slot(static_cast<unsigned>(id)))
    texture = table.sprites_.texture[table.row_index(static_cast<unsigned>(id))];
  else if (auto* obj{get_object_pointer(id)}) {
    if (auto* prim{obj->prim_part()}; prim && prim->image) texture = prim->image->data;
  }
  return texture ? texture->get_name() : std::string{};
}

auto DxScript::ObjPrim_GetVertexAlpha(int id, int index) -> double {
  auto const color{vertex_color(object_table(), id, index)};
  return session::get_color_a(color);
}

auto DxScript::ObjPrim_GetVertexColorHex(int id, int index) -> int {
  auto const color{vertex_color(object_table(), id, index)};
  return static_cast<int>(color & 0xffffffu);
}

auto DxScript::ObjPrim_GetVertexColor(int id, int index) -> ScriptValue {
  auto const color{vertex_color(object_table(), id, index)};
  return ColorHexToARGB(color, COLOR_PERMUTE_RGB);
}

auto DxScript::ObjRender_GetColor(int id) -> ScriptValue {
  return ColorHexToARGB(object_table().renderable(id) ? render_color(id) : 0xffffffffu, COLOR_PERMUTE_RGB);
}

auto DxScript::ObjRender_Render(int id) -> void {
  auto& table{object_table()};
  if (!check_run_in_main_thread()) return;
  if (table.is_sprite_slot(static_cast<unsigned>(id)))
    return table.draw_slot(id, [&] { table.draw_sprite(static_cast<unsigned>(id)); });
  if (auto* obj{table.render_at(id)}) obj->render_frame();
}

auto DxScript::ObjRender_SetEnableDefaultTransformMatrix(int id, bool enable) -> void {
  auto& table{object_table()};
  if (auto* obj{table.render_at(id)}) obj->default_transform = enable;
  else if (enable) table.untransformed.erase(id);
  else if (table.renderable(id)) table.untransformed.insert(id);
}

auto DxScript::ObjRender_SetRelativeObject(int id, int parent) -> void {
  if (auto* obj{object_table().render_at(id)}; obj && parent != id && object_table().renderable(parent))
    obj->set_relative_object(parent, {});
}

auto DxScript::ObjRender_SetTextureFilter(int id, int min, int mag, int mip) -> void {
  set_filter(id, 0, min);
  set_filter(id, 1, mag);
  set_filter(id, 2, mip);
}

auto DxScript::ObjText_GetText(int id) -> std::string {
  auto* obj{dx_cast<Text>(ports_, get_object_pointer(id))};
  return obj ? obj->text_.get_text() : std::string{};
}

auto DxScript::ObjText_SetFixedWidth(int id, int width) -> void {
  if (auto* obj{dx_cast<Text>(ports_, get_object_pointer(id))}) obj->set_fixed_width(width);
}

auto DxScript::ObjText_SetVerticalAlignment(int id, int alignment) -> void {
  if (auto* obj{dx_cast<Text>(ports_, get_object_pointer(id))}) {
    if (alignment == SX_ALIGNMENT_CENTER) obj->set_vertical_alignment(ALIGNMENT_CENTER);
    else if (alignment == ALIGNMENT_TOP || alignment == ALIGNMENT_BOTTOM) obj->set_vertical_alignment(alignment - 1);
  }
}

auto DxScript::ObjText_SetVertexColor(int id, std::int64_t color) -> void {
  if (auto* obj{dx_cast<Text>(ports_, get_object_pointer(id))}) obj->set_vertex_tint(static_cast<std::uint32_t>(color));
}

auto DxScript::ObjMesh_SetColor(int id, std::int64_t color) -> void {
  auto const c{static_cast<std::uint32_t>(color)};
  if (auto* obj{dx_cast<Model>(ports_, get_object_pointer(id))})
    obj->set_rgb_components(session::get_color_r(c), session::get_color_g(c), session::get_color_b(c));
}

auto DxScript::ObjFileB_GetLastRead(int id) -> std::int64_t {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj ? static_cast<std::int64_t>(obj->file.last_read_size()) : 0;
}

auto DxScript::ObjFileB_WriteBoolean(int id, bool value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_bool(value) ? 1 : 0;
}

auto DxScript::ObjFileB_WriteByte(int id, int value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_u8(static_cast<std::uint8_t>(value)) ? 1 : 0;
}

auto DxScript::ObjFileB_WriteShort(int id, int value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_i16(static_cast<std::int16_t>(value)) ? 2 : 0;
}

auto DxScript::ObjFileB_WriteInteger(int id, int value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_i32(value) ? 4 : 0;
}

auto DxScript::ObjFileB_WriteLong(int id, std::int64_t value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_i64(value) ? 8 : 0;
}

auto DxScript::ObjFileB_WriteFloat(int id, double value) -> double {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_f32(static_cast<float>(value)) ? 4 : 0;
}

auto DxScript::ObjFileB_WriteDouble(int id, double value) -> double {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_f64(value) ? 8 : 0;
}
}  // namespace engine::dx
