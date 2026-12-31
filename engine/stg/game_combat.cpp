module dnc.engine.stg.game;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.script;

namespace ranges = std::ranges;
namespace views  = std::views;

namespace engine::stg::game {
auto StgIntersectionTarget::as_player_target() noexcept -> StgIntersectionTarget_Player* {
  return player_target_ ? static_cast<StgIntersectionTarget_Player*>(this) : nullptr;
}

auto StgIntersectionObject::as_dx_object() noexcept -> DxScriptObjectBase* {
  switch (kind_) {
  case Kind::enemy : return as_enemy();
  case Kind::player: return static_cast<StgPlayerObject*>(this);
  case Kind::spell : return as_player_spell();
  default          : return nullptr;
  }
}

auto StgIntersectionObject::as_enemy() noexcept -> StgEnemyObject* {
  return kind_ == Kind::enemy ? static_cast<StgEnemyObject*>(this) : nullptr;
}

auto StgIntersectionObject::as_shot_contact() noexcept -> ShotContact* {
  return kind_ == Kind::shot ? static_cast<ShotContact*>(this) : nullptr;
}

auto StgIntersectionObject::as_player_spell() noexcept -> StgPlayerSpellObject* {
  return kind_ == Kind::spell ? static_cast<StgPlayerSpellObject*>(this) : nullptr;
}

auto StgIntersectionObject::dispatch_hit(StgIntersectionTarget* own, StgIntersectionTarget* other) -> void {
  switch (kind_) {
  case Kind::silent  : return;
  case Kind::observer: return static_cast<ContactObserver*>(this)->on_contact(own, other);
  case Kind::enemy   : return static_cast<StgEnemyObject*>(this)->handle_intersection(own, other);
  case Kind::shot    : return static_cast<ShotContact*>(this)->handle_intersection(own, other);
  case Kind::spell   : return static_cast<StgPlayerSpellObject*>(this)->handle_intersection(own, other);
  case Kind::player  : return static_cast<StgPlayerObject*>(this)->handle_intersection(own, other);
  }
}

StgIntersectionManager::StgIntersectionManager(int width, int height):
  space_(
    [&] {
      auto* graphics = &context();
      return collision::Extent{
        static_cast<double>(width ? width : graphics->get_screen_width()),
        static_cast<double>(height ? height : graphics->get_screen_height())
      };
    }(),
    context().client.dialect && context().client.dialect->semantics.typed_int64 ? collision::Geometry::ph3sx_obb
                                                                                : collision::Geometry::classic_capsule
  ) {}

namespace {
using Target = std::shared_ptr<StgIntersectionTarget>;

auto extended_combat() -> bool {
  auto const& dialect{context().client.dialect};
  return dialect && dialect->semantics.typed_int64;
}

auto direct_damage_rates() -> bool {
  auto const& client{context().client};
  return client.dialect && client.dialect->semantics.direct_damage_rate;
}

auto geometry(Target const& t) -> collision::Circle {
  auto& c = static_cast<StgIntersectionTarget_Circle*>(t.get())->get_circle();
  return {c.x_value(), c.y_value(), c.get_r()};
}

auto segment(Target const& t) -> collision::Segment {
  auto& l = static_cast<StgIntersectionTarget_Line*>(t.get())->get_line();
  return {
    {l.get_x1(), l.get_y1()},
    {l.get_x2(), l.get_y2()},
    l.get_width()
  };
}

auto identity(StgIntersectionTarget* t, StgIntersectionObject* obj) -> std::uint64_t {
  if (t->normal >= 0)
    return (static_cast<std::uint64_t>(t->generation.generation) << 32U) | static_cast<unsigned>(t->normal);
  if (auto* shell = obj ? obj->as_dx_object() : nullptr)
    return (static_cast<std::uint64_t>(shell->trace_generation) << 32U) | static_cast<unsigned>(shell->get_object_id());
  return ~std::uint64_t{};
}

auto deliver(StgIntersectionTarget* target_a, StgIntersectionTarget* target_b) -> void {
  auto* tap  = context().trace;
  auto  live = [](StgIntersectionTarget* target) {
    auto* world = target->world;
    return !world
        || (world->matches_generation(static_cast<unsigned>(target->normal), target->generation) && world->is_shot_slot(static_cast<unsigned>(target->normal)));
  };
  if (!live(target_a) || !live(target_b)) return;
  auto       right     = target_b->get_object();
  // live_endpoint has already checked the generation and pinned receivers for this pass.
  auto*      world     = target_a->world;
  auto const id        = target_a->normal;
  bool const enemy_hit = target_b->get_target_type() == StgIntersectionTarget::TYPE_ENEMY
                      && target_a->get_target_type() == StgIntersectionTarget::TYPE_PLAYER_SHOT;
  bool const direct    = enemy_hit && world && !world->shot_extras().contacts.find(static_cast<unsigned>(id));
  auto       left      = direct ? nullptr : target_a->get_object();
  auto const a = identity(target_a, left.get()), b = identity(target_b, right.get());
  auto const left_id  = id >= 0 ? id : left ? left->get_dx_script_object_id() : -1;
  auto const right_id = right ? right->get_dx_script_object_id() : -1;
  auto       record   = [&](auto& obj, bool first) {
    if (tap) {
      // The archive's event stream contains only enemy IDs. The identity stream carries both handles.
      auto const enemy = right && right->as_enemy() ? right_id : -1;
      tap->observe(Trace::hit, first ? a : b, first ? b : a);
      tap->mark(
        Trace::hit, static_cast<std::uint64_t>(first ? -1 : enemy), static_cast<std::uint64_t>(first ? enemy : -1)
      );
    }
    auto const other = first ? right_id : left_id;
    obj.set_intersected();
    if (other >= 0) obj.add_intersected_id(other, static_cast<unsigned>((first ? b : a) >> 32U));
  };
  auto*       contact = left ? left->as_shot_contact() : nullptr;
  auto const* style   = world ? world->shot_extras().styles.find(static_cast<unsigned>(id)) : nullptr;
  bool const  cooling =
    enemy_hit
    && right
    && ((style && style->cooldown.contains(b)) || (!world && contact && !contact->accept_hit(b, false)));
  if (direct) {
    if (!cooling) ShotView{*world, id}.handle_intersection(target_a, target_b);
    if (live(target_a)) {
      // A delete callback can have looked up the contact since the direct path was chosen.
      if (auto current = world->hit_target(id, false)) record(*current, true);
      else record(world->shot_extras().records.get(static_cast<unsigned>(id)), true);
    }
  } else if (left) {
    if (!cooling) left->dispatch_hit(target_a, target_b);
    record(*left, true);
  }
  if (!right || !live(target_b)) return;
  if (!cooling) {
    right->dispatch_hit(target_b, target_a);
    if (enemy_hit) {
      if (world && live(target_a)) {
        if (
          auto* current = world->shot_extras().styles.find(static_cast<unsigned>(id));
          current && current->hit_interval > 0
        )
          current->cooldown.try_emplace(b, current->hit_interval);
      } else if (contact) contact->accept_hit(b, true);
    }
  }
  record(*right, false);
}
}  // namespace

auto StgIntersectionManager::pin_live(Slot& entry) -> void {
  auto object = entry.object.lock();
  if (auto* shell = object ? object->as_dx_object() : nullptr; shell && !shell->is_deleted())
    entry.retained = std::move(object);
}

auto StgIntersectionManager::begin_objects() -> void {
  phase_ = Phase::objects;
  for (auto& entry: std::span(slots_).first(used_)) pin_live(entry);
}

auto StgIntersectionManager::end_objects() -> void {
  phase_ = Phase::after_objects;
  for (auto& entry: std::span(slots_).first(used_))
    if (entry.retained && !entry.retained->as_dx_object()->is_deleted()) entry.retained.reset();
}

auto StgIntersectionManager::retain_shot(StgStageScriptObjectManager& objects, unsigned id) -> bool {
  if (phase_ != Phase::objects || world != &objects) return false;
  auto it = manual_shots_.find(key(id, objects.slot_ticket(id).generation));
  if (it == manual_shots_.end()) return false;
  it->second = objects.hit_target(static_cast<int>(id), true);
  return true;
}

auto StgIntersectionManager::run_frame_step() -> void {
  ++collision_tick_;
  // Both absolute and translated relative circles have reached the collision index.
  // Keep just the envelope on the live owner, stamped before any hit callback can recycle its ID.
  for (auto const& entry: slots_ | views::take(used_)) {
    auto const pin   = entry.object.lock();
    auto*      enemy = pin ? pin->as_enemy() : nullptr;
    if (!enemy || enemy->contact_tick_ == collision_tick_) continue;
    enemy->contact_tick_       = collision_tick_;
    enemy->contact_generation_ = enemy->trace_generation;
    enemy->contact_radius_     = 0.;
    auto const id              = static_cast<unsigned>(enemy->get_object_id());
    auto const it              = enemy_circles_.find(key(id, enemy->trace_generation));
    if (it == enemy_circles_.end()) continue;
    for (auto const& [circle, flags]: it->second) {
      if (!(flags & collision::enemy_to_player)) continue;
      auto const offset      = std::hypot(circle.x - enemy->get_position_x(), circle.y - enemy->get_position_y());
      enemy->contact_radius_ = ranges::max(enemy->contact_radius_, offset + circle.r);
    }
  }
  // A script can register an absolute enemy circle, then close its boss
  // before collision work. The circle still consumes player shots this
  // frame. Detach the retired receiver, never resolve a recycled object ID.
  for (auto& entry: slots_ | views::take(used_)) {
    if (entry.detached && !entry.retained) {
      auto const pin = entry.object.lock();
      if (auto* enemy = pin ? pin->as_enemy() : nullptr; enemy && enemy->is_deleted()) entry.object.reset();
    }
    entry.detached = entry.detached && entry.object.expired();
  }
  using enum collision::OwnerKind;
  auto retired = [&](Owner owner) -> std::shared_ptr<StgIntersectionObject> {
    auto it = manual_shots_.find(key(owner.id, owner.generation));
    return it == manual_shots_.end() ? nullptr : it->second;
  };
  auto valid = [&](Owner owner) {
    auto attached = [](auto& target) { return target->get_object() != nullptr; };
    auto resolve  = [](auto& object) { return object ? object->as_dx_object() : nullptr; };
    return engine::stg::live_endpoint(owner, world, std::span(slots_).first(used_), attached, resolve, retired);
  };
  // A slot retains each relative target until the pass ends, even if a hit
  // callback clears its source or grows slots_. Absolute hits borrow one
  // view per side only for this synchronous delivery.
  std::array<StgIntersectionTarget_Circle, 2> views{};
  auto                                        view = [&](Owner owner, unsigned side) -> StgIntersectionTarget* {
    if (owner.kind == legacy_slot && slots_[owner.slot].relative) return slots_[owner.slot].relative.get();
    auto* t = &views[side];
    t->set_target_type(static_cast<int>(owner.target_type));
    t->obj_ = Weak{};
    if (owner.kind == legacy_slot) t->obj_ = slots_[owner.slot].object;
    t->world      = owner.kind == world_shot ? world : nullptr;
    t->normal     = owner.kind == world_shot ? static_cast<int>(owner.id) : -1;
    t->generation = {owner.generation};
    if (t->world && !world->matches_generation(owner.id, t->generation)) {
      // Deliver through the ordinary contact path. Never construct a ShotView for a recycled row.
      t->obj_  = retired(owner);
      t->world = nullptr;
    }
    return t;
  };
  auto revision = [&] { return StgIntersectionTarget::revision + (world ? world->collision_revision() : 0); };
  auto hit      = [&](Owner a, Owner b, engine::stg::TargetKind) {
    auto before = StgIntersectionTarget::revision;
    deliver(view(a, 0), view(b, 1));
    if (before == StgIntersectionTarget::revision) return;
    for (unsigned i = 0; i < used_; ++i) {
      auto& slot = slots_[i];
      auto& t    = slot.relative;
      if (t == nullptr) continue;
      for (auto index: slot.indices) {
        auto changed = t->get_shape() == StgIntersectionTarget::SHAPE_CIRCLE ? space_.update(index, geometry(t))
                                                                             : space_.update(index, segment(t));
        if (!changed) continue;
      }
    }
  };
  auto* ctx   = context().jobs ? &context() : nullptr;
  auto  stats = space_.check_target_list(ctx ? ctx->plan : fallback_, hit, valid, revision);
  if (auto* profile = context().profile) {
    profile->candidates += stats.candidates;
    profile->batches    += stats.batches;
  }
  if (observing) registrations = stats.registrations;
  for (unsigned i = 0; i < used_; ++i) {
    slots_[i].retained.reset();
    slots_[i].relative = nullptr;
    slots_[i].object   = Weak{};
    slots_[i].indices.clear();
  }
  used_ = 0;
  manual_shots_.clear();
  manual_shapes_.clear();
  enemy_circles_.clear();
  std::swap(display_, pending_display_);
  pending_display_.clear();
  phase_ = Phase::scripts;
}

auto StgIntersectionManager::draw_visualization() -> void {
  if (!visualize || !context().services.graphics) return;
  auto const                              matrix{context().plane().matrix(true)};
  std::vector<session::TransformedVertex> vertices;
  auto                                    point = [&](double x, double y) {
    vertices.push_back(
      {.position      = math::mul(math::Vec4{static_cast<float>(x), static_cast<float>(y), 0, 1}, matrix),
       .diffuse_color = 0xccff5050u}
    );
  };
  for (auto const& c: display_.circles) {
    for (int i{}; i < 32; ++i)
      for (int j: {i, i + 1}) {
        double const a{j * std::numbers::pi / 16.};
        point(c.x + std::cos(a) * c.r, c.y + std::sin(a) * c.r);
      }
  }
  for (auto const& line: display_.lines) {
    auto const angle{std::atan2(line.v - line.y, line.u - line.x)};
    auto const dx{std::sin(angle) * line.width * .5}, dy{-std::cos(angle) * line.width * .5};
    for (double side: {-1., 1.}) {
      point(line.x + side * dx, line.y + side * dy);
      point(line.u + side * dx, line.v + side * dy);
      point(line.u + side * dx, line.v + side * dy);
      point(line.u - side * dx, line.v - side * dy);
    }
    point(line.x + dx, line.y + dy);
    point(line.x - dx, line.y - dy);
  }
  if (!vertices.empty())
    context().draw(
      {session::Primitive::lines, static_cast<int>(vertices.size() / 2), vertices.data(), {}, 0, false, false},
      nullptr,
      {}
    );
}

auto StgIntersectionManager::add_target(Target const& target) -> void {
  if (!target) return;
  auto     type  = target->get_target_type();
  unsigned flags = collision::enemy_to_player | collision::enemy_to_shot;
  auto     object{target->get_object()};
  if (auto* player{target->as_player_target()}) {
    flags = player->is_graze_hit() ? collision::player_graze : 0;
  } else if (type == StgIntersectionTarget::TYPE_PLAYER_SHOT || type == StgIntersectionTarget::TYPE_PLAYER_SPELL) {
    flags = collision::enemy_to_shot;
    auto* shot{object ? object->as_shot_contact() : nullptr};
    auto* spell{object ? object->as_player_spell() : nullptr};
    if ((shot && shot->is_erase_shot()) || (spell && spell->is_erase_shot())) flags |= collision::erase_shot;
  }
  auto owner{slot(object, type, flags, target)};
  if (target->get_shape() == StgIntersectionTarget::SHAPE_CIRCLE) add_target(geometry(target), owner);
  else add_target(segment(target), owner);
}

auto StgIntersectionManager::get_all_enemy_target_point(bool positions)
  -> std::vector<engine::stg::IntersectionPoint> const* {
  auto const& points = space_.points();
  if (!world || !context().client.dialect || !context().client.dialect->semantics.typed_int64) return &points;
  enabled_points.clear();
  for (auto const& point: points) {
    auto  obj   = world->get_object_pointer(static_cast<unsigned>(point.get_object_id()));
    auto* enemy = as_stg<StgEnemyObject>(obj);
    if (enemy && enemy->trace_generation == point.generation && (!positions || enemy->fetch_position))
      enabled_points.push_back(point);
  }
  return &enabled_points;
}

auto StgIntersectionManager::add_enemy_target_to_shot(collision::Circle c, Weak const& obj) -> void {
  add_target(c, obj, StgIntersectionTarget::TYPE_ENEMY, collision::enemy_to_shot);
}

auto StgIntersectionManager::add_enemy_target_to_player(collision::Circle c, Weak const& obj) -> void {
  add_target(c, obj, StgIntersectionTarget::TYPE_ENEMY, collision::enemy_to_player);
}

auto StgIntersectionManager::has_intersection(StgShapes const& a, StgShapes const& b) -> bool {
  return engine::stg::IntersectionSpace::is_intersected(
    a, b, extended_combat() ? collision::Geometry::ph3sx_obb : collision::Geometry::classic_capsule
  );
}

auto StgIntersectionObject::clear_intersection_relative_target() -> void {
  auto* data = boxes_.find_state();
  if (!data) return;
  for (auto& target: data->targets) target->set_object({});
  data->targets.clear();
  data->clear();
}

auto StgIntersectionObject::add_intersection_relative_target(std::shared_ptr<StgIntersectionTarget> const& target)
  -> void {
  if (!target) return;
  auto* data = &boxes_.require_state();
  data->targets.push_back(target);
  int shape = target->get_shape();
  if (shape == StgIntersectionTarget::SHAPE_CIRCLE) {
    data->circles.push_back(geometry(target));
  } else if (shape == StgIntersectionTarget::SHAPE_LINE) {
    data->lines.push_back(segment(target));
  }
}

namespace {
auto translate_targets(StgHitboxes* data, double x, double y) -> void {
  if (!data) return;
  std::size_t circles{}, lines{};
  bool const  extended = extended_combat();
  for (auto& target: data->targets) {
    if (target->get_shape() == StgIntersectionTarget::SHAPE_CIRCLE) {
      auto* shape  = static_cast<StgIntersectionTarget_Circle*>(target.get());
      auto  origin = data->circles[circles++];
      auto  circle = shape->get_circle();
      if (extended) {
        circle.set_x_value(number<float>(origin.x) + number<float>(x));
        circle.set_y_value(number<float>(origin.y) + number<float>(y));
      } else {
        circle.set_x_value(number<float>(number<int>(origin.x + number<int>(x))));
        circle.set_y_value(number<float>(number<int>(origin.y + number<int>(y))));
      }
      shape->set_circle(circle);
    } else if (target->get_shape() == StgIntersectionTarget::SHAPE_LINE && extended) {
      auto const& source = data->lines[lines++];
      auto const  dx = number<float>(x), dy = number<float>(y);
      DxWidthLine line{
        number<float>(source.x) + dx,
        number<float>(source.y) + dy,
        number<float>(source.u) + dx,
        number<float>(source.v) + dy,
        source.width
      };
      static_cast<StgIntersectionTarget_Line*>(target.get())->set_line(line);
    }
  }
}
}  // namespace

auto StgIntersectionObject::update_intersection_relative_target(double pos_x, double pos_y, double) -> void {
  translate_targets(boxes_.find_state(), pos_x, pos_y);
}

auto StgIntersectionObject::regist_intersection_relative_target(StgIntersectionManager* manager) -> void {
  if (auto* data = boxes_.find_state())
    for (auto& target: data->targets) manager->add_target(target);
}

auto StgIntersectionObject::get_dx_script_object_id() -> int {
  if (auto* obj = as_dx_object()) return obj->get_object_id();
  if (auto* shot = as_shot_contact()) return shot->get_object_id();
  return DxScript::ID_INVALID;
}

auto StgIntersectionTarget::get_object() -> std::shared_ptr<StgIntersectionObject> {
  if (!world) return obj_.lock();
  if (!world->matches_generation(static_cast<unsigned>(normal), generation)) return {};
  return world->hit_target(normal, true);
}

StgEnemyManager::StgEnemyManager(StgStageController* stage_controller) { stage_controller_ = stage_controller; }

StgEnemyManager::~StgEnemyManager() {
  for (auto& obj: roster_.entries)
    if (obj != nullptr) obj->clear_enemy_object();
}

auto StgEnemyManager::run_frame_step() -> void {
  roster_.sweep([](auto& obj) { return obj->is_deleted(); }, [](auto& obj) { obj->clear_enemy_object(); });
}

auto StgEnemyManager::regist_intersection_target() -> void {
  roster_.each([](auto& obj) { return obj->is_deleted(); }, [](auto& obj) {
    obj->clear_intersected_id_list();
    obj->regist_intersection_target();
  });
}

auto StgEnemyManager::set_boss_scene_object(std::shared_ptr<StgEnemyBossSceneObject> obj) -> bool {
  return engine::stg::assign_boss(obj_boss_scene_, obj);
}

auto StgEnemyManager::get_boss_scene_object() -> std::shared_ptr<StgEnemyBossSceneObject> {
  if (engine::stg::active_boss(obj_boss_scene_)) return obj_boss_scene_;
  return nullptr;
}

StgEnemyObject::~StgEnemyObject() = default;

StgEnemyObject::StgEnemyObject(StgStageController* stage_controller):
  DxScriptPrimitiveObject2D(Shape::sprite),
  StgMoveObject(stage_controller),
  StgIntersectionObject(Kind::enemy),
  core_{.direct_rates = direct_damage_rates()} {
  actor = true;
  axis.emplace([this](bool y, double v) { (y ? pos_y_ : pos_x_) = v; });
  tick.emplace([this] { simulate(); });
  stg_tag           = StgTag::enemy;
  type_object_      = StgStageScript::OBJ_ENEMY;
  stage_controller_ = stage_controller;
  set_render_priority(0.40);
}

auto StgEnemyObject::simulate() -> void {
  clear_intersected();
  core_.begin_frame();
  stage_move();
  if (delete_frame && stage_controller_) {
    if (*delete_frame <= 0) {
      stage_controller_->get_main_object_manager()->delete_object(id_object_);
      return;
    }
    --*delete_frame;
  }
  if (auto_delete && stage_controller_) {
    auto r                                 = stage_controller_->get_stage_information()->get_stg_frame_rect();
    auto const& [left, top, right, bottom] = stage_controller_->get_enemy_manager()->delete_clip;
    if (pos_x_ < left || pos_x_ > r.right - r.left + right || pos_y_ < top || pos_y_ > r.bottom - r.top + bottom)
      stage_controller_->get_main_object_manager()->delete_object(id_object_);
  }
}

auto StgEnemyObject::stage_move() -> void {
  StgMoveObject::stage_move();
  set_x_value(pos_x_);
  set_y_value(pos_y_);
}

auto StgEnemyObject::stage_add_relative_intersection() -> void {
  StgIntersectionManager* intersection_manager_ref = stage_controller_->get_intersection_manager();
  translate_targets(boxes_.find_state(), pos_x_, pos_y_);
  regist_intersection_relative_target(intersection_manager_ref);
}

auto StgEnemyObject::activate_now() -> void {}

auto StgEnemyObject::handle_intersection(StgIntersectionTarget*, StgIntersectionTarget* other_target) -> void {
  double damage = 0;
  if (other_target->get_target_type() == StgIntersectionTarget::TYPE_PLAYER_SHOT) {
    auto*  w  = other_target->world;
    int    id = other_target->normal;
    bool   spell{};
    int    shot_data_id{};
    double reduction{};
    if (w) {
      if (
        !w->matches_generation(static_cast<unsigned>(id), other_target->generation)
        || !w->is_shot_slot(static_cast<unsigned>(id))
      )
        return;
      auto row          = w->row_index(static_cast<unsigned>(id));
      damage            = w->shots_.damage[row];
      spell             = w->shots_.rules[row].spell;
      shot_data_id      = w->shots_.image[row];
      auto const* style = w->shot_extras().styles.find(static_cast<unsigned>(id));
      reduction         = style ? style->damage_reduction_rate : 0.;
    } else {
      auto  target = other_target->get_object();
      auto* shot   = target ? target->as_shot_contact() : nullptr;
      if (!shot) return;
      damage       = shot->get_damage();
      spell        = shot->is_spell_factor();
      shot_data_id = shot->get_shot_data_id();
      reduction    = shot->get_damage_reduction_rate();
    }
    using Hit = engine::stg::EnemyCore::Hit;
    core_.apply_hit(
      spell ? Hit::spell_shot : Hit::shot, {.amount = damage, .shot_data_id = shot_data_id, .reduction_rate = reduction}
    );
  } else if (other_target->get_target_type() == StgIntersectionTarget::TYPE_PLAYER_SPELL) {
    auto  target = other_target->get_object();
    auto* spell  = target ? target->as_player_spell() : nullptr;
    core_.apply_hit(engine::stg::EnemyCore::Hit::spell, {.amount = spell ? spell->get_damage() : 0});
  } else core_.apply_hit(engine::stg::EnemyCore::Hit::other, {.amount = 0});
}

auto StgEnemyObject::regist_intersection_target() -> void { stage_add_relative_intersection(); }

auto StgEnemyObject::get_own_object() -> std::shared_ptr<StgEnemyObject> {
  return as_stg_shared<StgEnemyObject>(stage_controller_->get_main_render_object(id_object_));
}

StgEnemyBossObject::~StgEnemyBossObject() = default;

StgEnemyBossObject::StgEnemyBossObject(StgStageController* stage_controller): StgEnemyObject(stage_controller) {
  type_object_ = StgStageScript::OBJ_ENEMY_BOSS;
}

StgEnemyBossSceneObject::StgEnemyBossSceneObject(StgStageController* stage_controller) {
  stg_tag           = StgTag::boss_scene;
  stage_controller_ = stage_controller;
  tick.emplace([this] { simulate(); });
  type_object_ = StgStageScript::OBJ_ENEMY_BOSS_SCENE;
  b_visible_   = false;
}

auto StgEnemyBossSceneObject::stage_next_step() -> bool {
  auto* scripts = stage_controller_->get_script_manager_p();
  using Event   = engine::stg::BossEvent;
  return scene_.next([&](Event e) {
    scripts->request_event_all(
      e == Event::end ? stage_event(StgStageScript::EV_END_BOSS_STEP) : stage_event(StgStageScript::EV_START_BOSS_STEP)
    );
  }, [&](auto const& old, auto i, auto life) {
    auto obj = scene_.active->get_enemy_object_list()[i];
    obj->set_life(life);
    if (old != nullptr && i < old->get_enemy_object_list().size()) {
      auto prev = old->get_enemy_object_list()[i];
      obj->set_position_x(prev->get_position_x());
      obj->set_position_y(prev->get_position_y());
    }
    stage_controller_->get_main_object_manager()->set_object_active(obj->get_object_id(), true);
  }, [&](auto id) { scripts->start_loaded_script(id); });
}

auto StgEnemyBossSceneObject::simulate() -> void {
  using Event  = engine::stg::BossEvent;
  auto enemies = [&]() -> auto& { return scene_.active->get_enemy_object_list(); };
  scene_.work(
    {[&](Event e) {
    stage_controller_->get_script_manager_p()->request_event_all(
      e == Event::timeout ? stage_event(StgStageScript::EV_TIMEOUT) : stage_event(StgStageScript::EV_GAIN_SPELL)
    );
  },
     [&] {
    for (auto& obj: enemies()) obj->set_life(0);
  },
     [&] {
    auto alive = [](auto& obj) { return obj->get_life() > 0; };
    if (enemies().empty()) return false;
    return scene_.active->require_all_down ? ranges::any_of(enemies(), alive) : ranges::all_of(enemies(), alive);
  },
     [&] { return ranges::any_of(enemies(), [](auto& obj) { return !obj->is_deleted(); }); }},
    [&] { return stage_next_step(); },
    [&] {
    auto* manager = stage_controller_->get_enemy_manager();
    if (auto* system = stage_controller_->get_system_controller(); unload_cache && system) {
      if (auto* cache = system->get_script_engine_cache().get())
        for (auto const& path: loaded_paths) cache->unload(path);
    }
    stage_controller_->get_main_object_manager()->delete_object(id_object_);
    manager->set_boss_scene_object(nullptr);
  }
  );
}

auto StgEnemyBossSceneObject::activate_now() -> void {
  if (!scene_.loaded) load_all_script_in_thread();
  StgStageScriptManager*                       script_manager = stage_controller_->get_script_manager_p();
  std::shared_ptr<StgStageScriptObjectManager> object_manager = stage_controller_->get_main_object_manager();
  for (int i_step = 0; std::cmp_less(i_step, scene_.steps.size()); i_step++) {
    for (int i_data = 0; std::cmp_less(i_data, scene_.steps[static_cast<std::size_t>(i_step)].size()); i_data++) {
      auto*        data      = scene_.steps[static_cast<std::size_t>(i_step)][static_cast<std::size_t>(i_data)].get();
      std::int64_t id_script = data->get_script_id();
      std::shared_ptr<ManagedScript> script = script_manager->await_script(id_script);
      if (script == nullptr)
        return script_manager->record_error(std::format("Script not loaded: {}", data->get_path().c_str()));
      if (stage_controller_->get_system_information()->is_error()) return;
      loaded_paths.push_back(data->get_path());
      std::vector<double> list_life;
      value               v_life   = script->request_event(StgStageScript::EV_REQUEST_LIFE);
      bool                extended = context().client.dialect && context().client.dialect->semantics.typed_int64;
      if (script->is_real_value(v_life) || (extended && v_life.is_integer())) {
        double life = v_life.as_real();
        list_life.push_back(life);
      } else if (
        script->is_real_array_value(v_life)
        || (extended && v_life.owns_array() && v_life.length_as_array() && v_life.index_as_array(0).is_integer())
      ) {
        if (!std::in_range<int>(v_life.length_as_array())) return;
        int count = static_cast<int>(v_life.length_as_array());
        list_life.reserve(v_life.length_as_array());
        for (int i_life = 0; i_life < count; i_life++) {
          double life = v_life.index_as_array(static_cast<unsigned>(i_life)).as_real();
          list_life.push_back(life);
        }
      }
      if (list_life.empty())
        return script_manager->record_error(
          std::format("EV_REQUEST_LIFE must return a value. ({})", data->get_path().c_str())
        );
      data->set_life_list(std::move(list_life));
      value v_timer = script->request_event(StgStageScript::EV_REQUEST_TIMER);
      if (script->is_real_value(v_timer) || (extended && v_timer.is_integer())) {
        data->set_original_spell_timer(
          number<int>(v_timer.as_real() * (extended ? context().standard_fps : STANDARD_FPS))
        );
      }
      value v_spell = script->request_event(StgStageScript::EV_REQUEST_IS_SPELL);
      if (script->is_boolean_value(v_spell)) { data->set_spell_card(v_spell.as_boolean()); }
      {
        value v_score = script->request_event(stage_event(StgStageScript::EV_REQUEST_SPELL_SCORE));
        if (extended && v_score.is_integer()) data->set_spell_score(v_score.as_int());
        else if (script->is_real_value(v_score)) data->set_spell_score(number<std::int64_t>(v_score.as_real()));
        value v_last = script->request_event(StgStageScript::EV_REQUEST_IS_LAST_SPELL);
        if (script->is_boolean_value(v_last)) data->set_last_spell(v_last.as_boolean());
        value v_durable = script->request_event(StgStageScript::EV_REQUEST_IS_DURABLE_SPELL);
        if (script->is_boolean_value(v_durable)) data->set_durable(v_durable.as_boolean());
      }
      if (extended) {
        auto all = script->request_event(std::to_underlying(StgStageConstant::EV_REQUEST_REQUIRE_ALL_DOWN));
        if (all.has_data()) data->require_all_down = all.as_boolean();
      }
      std::vector<std::shared_ptr<StgEnemyBossObject>> list_enemy_object;
      list_enemy_object.reserve(data->get_life_list().size());
      for ([[maybe_unused]] auto life: data->get_life_list()) {
        std::shared_ptr<StgEnemyBossObject> obj = std::make_unique<StgEnemyBossObject>(stage_controller_);
        if (object_manager->add_object(obj, false) < 0) return script_manager->record_error("Object pool exhausted");
        list_enemy_object.push_back(std::move(obj));
      }
      data->set_enemy_object_list(std::move(list_enemy_object));
    }
  }
  stage_next_step();
}

auto StgEnemyBossSceneObject::add_data(int step, std::unique_ptr<StgEnemyBossSceneData> data) -> void {
  if (step < 0 || !stage_controller_) return;
  auto const& objects = stage_controller_->get_main_object_manager();
  // Each populated group must be able to activate at least one boss object.
  if (!objects || step >= objects->get_max_object())
    return stage_controller_->get_system_information()->record_error("Boss step exceeds object capacity");
  scene_.add(static_cast<std::size_t>(step), std::move(data));
}

auto StgEnemyBossSceneObject::load_all_script_in_thread() -> void {
  auto*      scripts = stage_controller_->get_script_manager_p();
  auto const type    = extended_combat() ? StgStageScript::TYPE_STAGE : StgStageScript::TYPE_SYSTEM;
  scene_.load([&](auto const& path) { return scripts->load_script_in_thread(io::wide_path(path), type); });
}

auto StgEnemyBossSceneData::get_enemy_boss_id_in_create() -> int {
  if (count_create_ >= list_enemy_object_.size()) { return -1; }
  return list_enemy_object_[count_create_++]->get_object_id();
}

StgPlayerObject::~StgPlayerObject() = default;

StgPlayerObject::StgPlayerObject(StgStageController* stage_controller):
  DxScriptPrimitiveObject2D(Shape::sprite),
  StgMoveObject(stage_controller),
  StgIntersectionObject(Kind::player),
  core_{.extended = extended_combat()} {
  auto const system{stage_controller->get_system_information()};
  if (core_.extended && system && system->is_package_mode()) core_.enable_state_end = false;
  actor = true;
  axis.emplace([this](bool y, double v) { (y ? pos_y_ : pos_x_) = v; });
  tick.emplace([this] { simulate(); });
  stg_tag           = StgTag::player;
  stage_controller_ = stage_controller;
  type_object_      = StgStageScript::OBJ_PLAYER;
  info_player_      = std::make_unique<StgPlayerInformation>();
  RECT rc_stg_frame = stage_controller_->get_stage_information()->get_stg_frame_rect();
  int  stg_width    = rc_stg_frame.right - rc_stg_frame.left;
  int  stg_height   = rc_stg_frame.bottom - rc_stg_frame.top;
  set_render_priority(0.30);
  core_.clip = {0, 0, stg_width, stg_height};
  stage_initialize_rebirth();
}

auto StgPlayerObject::stage_initialize_rebirth() -> void {
  RECT rc_stg_frame = stage_controller_->get_stage_information()->get_stg_frame_rect();
  int  stg_width    = rc_stg_frame.right - rc_stg_frame.left;

  auto const center = core_.extended ? stg_width / 2. : static_cast<double>(stg_width / 2);
  if (rebirth_position) {
    set_x_value(rebirth_position->x == -99999 ? center : rebirth_position->x);
    set_y_value(rebirth_position->y == -99999 ? rc_stg_frame.bottom - 48 : rebirth_position->y);
    return;
  }
  set_x_value(center);
  set_y_value(rc_stg_frame.bottom - 48);
}

auto StgPlayerObject::send_hit_event(int id) -> void {
  auto const script = get_player_script();
  if (!script) return;
  script->request_event_lazy(StgStagePlayerScript::EV_HIT, [&] {
    return std::array{core_.extended ? value::integer(id) : script->create_real_value(id)};
  }, 1);
}

auto StgPlayerObject::kill(int id) -> void {
  if (info_player_ && core_.begin_hit(*info_player_)) send_hit_event(id);
}

auto ShotContact::graze_payload(ScriptClientBase& client, std::span<std::shared_ptr<ShotContact> const> contacts)
  -> std::array<value, 3> {
  bool const         typed{extended_combat()};
  auto*              types{client.get_default_script_type_manager()};
  auto*              type{types->get_array_type(typed ? types->get_int_type() : types->get_real_type())};
  auto               ids{value::from_cell(script::Value::sequence(type))};
  std::vector<value> positions;
  positions.reserve(contacts.size());
  for (auto const& contact: contacts) {
    int const id{contact->get_object_id()};
    ids.append(type, typed ? value::integer(id) : client.create_real_value(id));
    auto const xy{
      std::array{contact->get_position_x(), contact->get_position_y()}
    };
    positions.push_back(client.create_real_array_value(xy));
  }
  auto count{
    typed ? value::integer(static_cast<std::int64_t>(contacts.size()))
          : client.create_real_value(static_cast<double>(contacts.size()))
  };
  return {count, ids, client.create_value_array_value(positions)};
}

auto StgPlayerObject::send_graze_event() -> void {
  if (list_grazed_shot_.empty()) return;
  if (core_.extended) {
    if (auto info = stage_controller_->get_stage_information())
      info->add_graze(static_cast<std::int64_t>(list_grazed_shot_.size()));
    std::erase_if(list_grazed_shot_, [](auto const& shot) { return !shot->live(); });
  }
  auto const script = get_player_script();
  if (!script || list_grazed_shot_.empty()) {
    list_grazed_shot_.clear();
    return;
  }
  auto const payload = ShotContact::graze_payload(*script, list_grazed_shot_);
  if (core_.extended) list_grazed_shot_.clear();
  auto const build = [&]() -> std::span<value const> { return payload; };
  script->request_event_lazy(StgStagePlayerScript::EV_GRAZE, build, 3);
  if (auto item = stage_controller_->get_script_manager_r()->get_item_script())
    item->request_event_lazy(StgStagePlayerScript::EV_GRAZE, build, 3);
  if (!core_.extended) list_grazed_shot_.clear();
}

auto StgPlayerObject::simulate() -> void {
  auto* input{&context()};
  auto* scripts{stage_controller_->get_script_manager_p()};
  clear_intersected();
  core_.tick(
    *info_player_,
    {.hit           = [&](int id) { send_hit_event(id); },
     .graze         = [&] { send_graze_event(); },
     .bomb          = [&] { return input->get_virtual_key_state(EDirectInput::KEY_BOMB) == KEY_PUSH; },
     .cast          = [&] { call_spell(); },
     .register_hits = [&] { stage_add_intersection(); },
     .last_spell =
       [&] {
    auto boss{stage_controller_->get_enemy_manager()->get_boss_scene_object()};
    if (!boss) return false;
    boss->add_player_shoot_down_count();
    auto active{boss->get_active_data()};
    return active && active->is_final_spell();
  },
     .shot_down = [&] { scripts->request_event_all(stage_event(StgStageScript::EV_PLAYER_SHOOTDOWN)); },
     .visible   = [&](bool visible) { b_visible_ = visible; },
     .respawn   = [&] { stage_initialize_rebirth(); },
     .rebirth   = [&] { scripts->request_event_all(stage_event(StgStageScript::EV_PLAYER_REBIRTH)); }},
    notify_shootdown
  );
  if (!core_.extended) list_grazed_shot_.clear();
}

auto StgPlayerObject::apply_movement() -> void {
  if (core_.movable() && process_movement) stage_move();
  else {
    set_speed_value(0.);
    set_position_x(pos_x_);
    set_position_y(pos_y_);
    update_dependents();
  }
}

auto StgPlayerObject::stage_move() -> void {
  auto* input = &context();
  auto  key   = [&](int id) {
    auto state = input->get_virtual_key_state(id);
    return state == KEY_PUSH || state == KEY_HOLD;
  };
  PlayerInput const keys{
    key(EDirectInput::KEY_LEFT),
    key(EDirectInput::KEY_RIGHT),
    key(EDirectInput::KEY_UP),
    key(EDirectInput::KEY_DOWN),
    key(EDirectInput::KEY_SLOWMOVE)
  };
  auto const pos = core_.move({pos_x_, pos_y_}, keys);
  if (core_.extended) {
    auto const speed = keys.slow ? core_.slow_speed : core_.fast_speed;
    auto const dx = speed * (keys.right - keys.left), dy = speed * (keys.down - keys.up);
    set_speed_value(dx != 0 || dy != 0 ? speed : 0.);
    if (dx != 0 || dy != 0) {
      auto const angle = std::atan2(dy, dx) * 180. / std::numbers::pi;
      set_direction_angle(angle < 0 ? angle + 360. : angle);
    }
  }
  set_x_value(pos.x);
  set_y_value(pos.y);
  if (!dependents.empty()) {
    set_position_x(pos.x);
    set_position_y(pos.y);
    update_dependents();
  }
}

auto StgPlayerObject::stage_add_intersection() -> void {
  StgIntersectionManager* intersection_manager_ref = stage_controller_->get_intersection_manager();
  translate_targets(boxes_.find_state(), pos_x_, pos_y_);
  regist_intersection_relative_target(intersection_manager_ref);
}

auto StgPlayerObject::preview_radius() noexcept -> double {
  auto* boxes = boxes_.find_state();
  if (!boxes || core_.invincibility_frame > 0) return 0.;
  auto radius = 0.;
  auto index  = 0uz;
  for (auto const& target: boxes->targets) {
    if (target->get_shape() != StgIntersectionTarget::SHAPE_CIRCLE) continue;
    auto const& c = boxes->circles[index++];
    if (auto* own = target->as_player_target(); own && own->is_graze_hit()) continue;
    radius = ranges::max(radius, std::hypot(static_cast<double>(c.x), static_cast<double>(c.y)) + c.r);
  }
  // Classic registration truncates both coordinates, at most one pixel per axis.
  return radius > 0. && !core_.extended ? radius + std::numbers::sqrt2 : radius;
}

auto StgPlayerObject::stage_is_valid_spell() -> bool {
  return core_.can_cast() && (obj_spell_ == nullptr || obj_spell_->is_deleted());
}

auto StgPlayerObject::call_spell() -> void {
  if (!stage_is_valid_spell()) return;
  auto const script = get_player_script();
  if (!script || !is_permit_spell()) return;
  std::shared_ptr<StgStageScriptObjectManager> object_manager = stage_controller_->get_main_object_manager();
  obj_spell_                                                  = std::make_unique<StgPlayerSpellManageObject>();
  int   id_spell                                              = object_manager->add_object(obj_spell_);
  value v_use = script->request_event(StgStagePlayerScript::EV_REQUEST_SPELL);
  if (!script->is_boolean_value(v_use))
    return stage_controller_->get_system_information()->record_error(
      "@Event(EV_REQUEST_SPELL) must return a boolean value."
    );
  bool in_use = v_use.as_boolean();
  if (!in_use) {
    obj_spell_ = nullptr;
    object_manager->delete_object(id_spell);
    return;
  }
  core_.accept_spell(*info_player_);
  StgEnemyManager*                         enemy_manager  = stage_controller_->get_enemy_manager();
  std::shared_ptr<StgEnemyBossSceneObject> obj_boss_scene = enemy_manager->get_boss_scene_object();
  if (obj_boss_scene != nullptr) { obj_boss_scene->add_player_spell_count(); }
  StgStageScriptManager* script_manager = stage_controller_->get_script_manager_p();
  script_manager->request_event_all(stage_event(StgStageScript::EV_PLAYER_SPELL));
}

auto StgPlayerObject::handle_intersection(StgIntersectionTarget* own_target, StgIntersectionTarget* other_target)
  -> void {
  auto* own{own_target ? own_target->as_player_target() : nullptr};
  if (!own || !other_target) return;
  auto       other{other_target->get_object()};
  auto const type{other_target->get_target_type()};
  if (type == StgIntersectionTarget::TYPE_ENEMY) {
    auto* enemy{other ? other->as_enemy() : nullptr};
    if (!enemy || own->is_graze_hit()) return;
    if (core_.extended) kill(enemy->get_object_id());
    else core_.hit_id = enemy->get_object_id();
    return;
  }
  if (type != StgIntersectionTarget::TYPE_ENEMY_SHOT) return;
  auto* shot{other ? other->as_shot_contact() : nullptr};
  if (own->is_graze_hit()) {
    if (!core_.enable_graze_invincible && core_.invincibility_frame > 0) return;
    if (!shot || !shot->is_valid_graze()) return;
    list_grazed_shot_.push_back(std::static_pointer_cast<ShotContact>(other));
    if (!core_.extended && stage_controller_)
      if (auto info = stage_controller_->get_stage_information()) info->add_graze(1);
    return;
  }
  if (!core_.extended) {
    if (shot) core_.hit_id = shot->get_object_id();
    return;
  }
  int const id{shot ? shot->get_object_id() : DxScript::ID_INVALID};
  kill(id);
  // EV_HIT may convert the shot to an item or recycle its slot.
  if (!erase_on_contact || !shot || !shot->live()) return;
  auto world{stage_controller_->get_main_object_manager()};
  if (!world || !world->is_shot_slot(static_cast<unsigned>(id))) return;
  ShotView view{*world, id};
  if (view.form() == ShotView::Beam::normal && !view.resistant()) view.delete_immediate(true);
}

auto StgPlayerObject::get_own_object() -> std::shared_ptr<StgPlayerObject> {
  return as_stg_shared<StgPlayerObject>(stage_controller_->get_main_render_object(id_object_));
}

auto StgPlayerObject::is_permit_shot() -> bool { return !core_.forbid_shot; }

auto StgPlayerObject::is_permit_spell() -> bool {
  return engine::stg::permit_spell(stage_controller_->get_enemy_manager()->get_boss_scene_object(), core_.forbid_spell);
}

auto StgPlayerObject::is_wait_last_spell() -> bool {
  bool res = is_permit_spell() && get_state() == STATE_HIT;
  return res;
}

StgPlayerSpellObject::StgPlayerSpellObject(StgStageController* stage_controller): StgIntersectionObject(Kind::spell) {
  requires_tick_    = true;
  stg_tag           = StgTag::player_spell;
  stage_controller_ = stage_controller;
  tick.emplace([this] { simulate(); });
  damage_     = 0;
  erase_shot_ = true;
  life_       = 256 * 256 * 256;
}

auto StgPlayerSpellObject::simulate() -> void {
  clear_intersected();
  if (is_deleted()) return;
  if (life_ <= 0) {
    std::shared_ptr<StgStageScriptObjectManager> object_manager = stage_controller_->get_main_object_manager();
    object_manager->delete_object(id_object_);
  }
}

auto StgPlayerSpellObject::handle_intersection(StgIntersectionTarget*, StgIntersectionTarget* other_target) -> void {
  double damage     = 0;
  int    other_type = other_target->get_target_type();
  switch (other_type) {
  case StgIntersectionTarget::TYPE_ENEMY     :
  case StgIntersectionTarget::TYPE_ENEMY_SHOT: damage = 1; break;
  default                                    : break;
  }
  life_ -= damage;
  life_  = ranges::max(life_, 0.);
}
}  // namespace engine::stg::game
