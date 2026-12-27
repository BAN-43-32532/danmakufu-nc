module dnc.engine.stg.game;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;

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

void StgIntersectionObject::dispatch_hit(
  std::shared_ptr<StgIntersectionTarget> const& own,
  std::shared_ptr<StgIntersectionTarget> const& other
) {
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
  space_([&] {
    auto* graphics = &context();
    return collision::Extent{
      double(width ? width : graphics->get_screen_width()), double(height ? height : graphics->get_screen_height())
    };
  }()) {}

namespace {
using Target = std::shared_ptr<StgIntersectionTarget>;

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

auto identity(Target const& t) -> std::uint64_t {
  if (t->normal >= 0) return (std::uint64_t(t->generation.generation) << 32U) | unsigned(t->normal);
  auto obj = t->get_object();
  if (auto* shell = obj ? obj->as_dx_object() : nullptr)
    return (std::uint64_t(shell->trace_generation) << 32U) | unsigned(shell->get_object_id());
  return ~std::uint64_t{};
}

void deliver(Target const& target_a, Target const& target_b) {
  auto* tap = context().trace;
  auto  a = tap ? identity(target_a) : 0, b = tap ? identity(target_b) : 0;
  auto* world = target_a->world;
  auto  id    = target_a->normal;
  if (!world && target_a->get_target_type() == StgIntersectionTarget::TYPE_PLAYER_SHOT
      && target_b->get_target_type() == StgIntersectionTarget::TYPE_ENEMY) {
    auto object = target_a->get_object();
    auto* contact = object ? object->as_shot_contact() : nullptr;
    if (contact && !contact->accept_hit(identity(target_b))) return;
  }
  if (
    world
    && target_a->get_target_type() == StgIntersectionTarget::TYPE_PLAYER_SHOT
    && target_b->get_target_type() == StgIntersectionTarget::TYPE_ENEMY
    && world->matches_generation(id, target_a->generation)
    && world->is_shot_slot(id)
  ) {
    if (auto* style = world->shot_extras().styles.find(id); style && style->hit_interval > 0) {
      auto key = identity(target_b);
      if (!style->cooldown.try_emplace(key, style->hit_interval).second) return;
    }
  }
  if (
    world
    && target_a->get_target_type() == StgIntersectionTarget::TYPE_PLAYER_SHOT
    && target_b->get_target_type() == StgIntersectionTarget::TYPE_ENEMY
    && world->matches_generation(id, target_a->generation)
    && world->is_shot_slot(id)
    && !world->shot_extras().contacts.find(id)
  ) {
    auto enemy = target_b->get_object();
    int  other = enemy != nullptr ? enemy->get_dx_script_object_id() : -1;
    if (tap) {
      tap->observe(Trace::hit, a, b);
      context().trace->mark(Trace::hit, -1, other);
    }
    ShotView(*world, id).handle_intersection(target_a, target_b);
    auto& state = world->shot_extras().records.get(id);
    state.set_intersected();
    if (enemy != nullptr) {
      state.add_intersected_id(other);
      if (tap) {
        tap->observe(Trace::hit, b, a);
        context().trace->mark(Trace::hit, other, -1);
      }
      enemy->dispatch_hit(target_b, target_a);
      if (enemy != nullptr) {
        enemy->set_intersected();
        if (world->matches_generation(id, target_a->generation)) enemy->add_intersected_id(-1);
      }
    }
    return;
  }
  std::shared_ptr<StgIntersectionObject> obj_a = target_a->get_object();
  std::shared_ptr<StgIntersectionObject> obj_b = target_b->get_object();
  if (obj_a != nullptr) {
    if (tap) {
      tap->observe(Trace::hit, a, b);
      context().trace->mark(
        Trace::hit, obj_a->get_dx_script_object_id(), obj_b != nullptr ? obj_b->get_dx_script_object_id() : -1
      );
    }
    obj_a->dispatch_hit(target_a, target_b);
    if (obj_a != nullptr) obj_a->set_intersected();
    if (obj_a != nullptr && obj_b != nullptr) {
      int id_object = obj_b->get_dx_script_object_id();
      obj_a->add_intersected_id(id_object);
    }
  }
  if (obj_b != nullptr) {
    if (tap) {
      tap->observe(Trace::hit, b, a);
      context().trace->mark(
        Trace::hit, obj_b->get_dx_script_object_id(), obj_a != nullptr ? obj_a->get_dx_script_object_id() : -1
      );
    }
    obj_b->dispatch_hit(target_b, target_a);
    if (obj_b != nullptr) obj_b->set_intersected();
    if (obj_b != nullptr && obj_a != nullptr) {
      int id_object = !target_a->world && target_a->normal >= 0 ? target_a->normal : obj_a->get_dx_script_object_id();
      obj_b->add_intersected_id(id_object);
    }
  }
}
}  // namespace

void StgIntersectionManager::pin_live(Slot& entry) {
  auto object = entry.object.lock();
  if (auto* shell = object ? object->as_dx_object() : nullptr; shell && !shell->is_deleted())
    entry.retained = std::move(object);
}

void StgIntersectionManager::begin_objects() {
  phase_ = Phase::objects;
  for (auto& entry: std::span(slots_).first(used_)) pin_live(entry);
}

void StgIntersectionManager::end_objects() {
  phase_ = Phase::after_objects;
  for (auto& entry: std::span(slots_).first(used_))
    if (entry.retained && !entry.retained->as_dx_object()->is_deleted()) entry.retained.reset();
}

bool StgIntersectionManager::retain_shot(StgStageScriptObjectManager& objects, unsigned id) {
  if (phase_ != Phase::objects || world != &objects) return false;
  auto it = manual_shots_.find(key(id, objects.slot_ticket(id).generation));
  if (it == manual_shots_.end()) return false;
  it->second = objects.hit_target(int(id), true);
  return true;
}

void StgIntersectionManager::run_frame_step() {
  // A script can register an absolute enemy circle, then close its boss
  // before collision work. The circle still consumes player shots this
  // frame. Detach the retired receiver, never resolve a recycled object ID.
  for (auto& entry: slots_ | std::views::take(used_)) {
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
  auto view = [&](Owner owner, unsigned side) -> Target {
    if (owner.kind == legacy_slot && slots_[owner.slot].relative != nullptr) return slots_[owner.slot].relative;
    auto& t = views_[side];
    if (t == nullptr) t = std::make_unique<StgIntersectionTarget_Circle>();
    t->set_target_type(int(owner.target_type));
    t->obj_ = Weak{};
    if (owner.kind == legacy_slot) t->obj_ = slots_[owner.slot].object;
    t->world      = owner.kind == world_shot ? world : nullptr;
    t->normal     = owner.kind == world_shot ? int(owner.id) : -1;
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
  phase_ = Phase::scripts;
}

void StgIntersectionManager::add_target(Target const& target) {
  if (!target) return;
  auto     type  = target->get_target_type();
  unsigned flags = collision::enemy_to_player | collision::enemy_to_shot;
  if (auto* player = target ? target->as_player_target() : nullptr)
    flags = player->is_graze_hit() ? collision::player_graze : 0;
  auto owner = slot(target->get_object(), type, flags, target);
  if (target->get_shape() == StgIntersectionTarget::SHAPE_CIRCLE) add_target(geometry(target), owner);
  else add_target(segment(target), owner);
}

auto StgIntersectionManager::get_all_enemy_target_point() -> std::vector<engine::stg::IntersectionPoint> const* {
  auto const& points = space_.points();
  if (!world || !context().client.dialect || !context().client.dialect->semantics.typed_int64) return &points;
  enabled_points.clear();
  for (auto const& point: points) {
    auto obj = world->get_object_pointer(point.get_object_id());
    auto* enemy = as_stg<StgEnemyObject>(obj);
    if (!enemy || enemy->fetch_position) enabled_points.push_back(point);
  }
  return &enabled_points;
}

void StgIntersectionManager::add_enemy_target_to_shot(collision::Circle c, Weak const& obj) {
  add_target(c, obj, StgIntersectionTarget::TYPE_ENEMY, collision::enemy_to_shot);
}

void StgIntersectionManager::add_enemy_target_to_player(collision::Circle c, Weak const& obj) {
  add_target(c, obj, StgIntersectionTarget::TYPE_ENEMY, collision::enemy_to_player);
}

bool StgIntersectionManager::has_intersection(StgShapes const& a, StgShapes const& b) {
  return engine::stg::IntersectionSpace::is_intersected(a, b);
}

void StgIntersectionObject::clear_intersection_relative_target() {
  auto* data = boxes_.find_state();
  if (!data) return;
  for (auto& target: data->targets) target->set_object({});
  data->targets.clear();
}

void StgIntersectionObject::add_intersection_relative_target(std::shared_ptr<StgIntersectionTarget> const& target) {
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

void StgIntersectionObject::update_intersection_relative_target(int pos_x, int pos_y, double) {
  int   i_circle = 0;
  auto* data     = boxes_.find_state();
  if (!data) return;
  for (auto& target: data->targets) {
    if (target->get_shape() != StgIntersectionTarget::SHAPE_CIRCLE) continue;
    auto* shape  = static_cast<StgIntersectionTarget_Circle*>(target.get());
    auto  org    = data->relative(i_circle++, {pos_x, pos_y});
    auto  circle = shape->get_circle();
    circle.set_x_value(number<float>(org.x));
    circle.set_y_value(number<float>(org.y));
    shape->set_circle(circle);
  }
}

void StgIntersectionObject::regist_intersection_relative_target(StgIntersectionManager* manager) {
  if (auto* data = boxes_.find_state())
    for (auto& target: data->targets) manager->add_target(target);
}

int StgIntersectionObject::get_dx_script_object_id() {
  if (auto* obj_enemy = as_enemy()) return obj_enemy->get_object_id();
  return DxScript::ID_INVALID;
}

std::shared_ptr<StgIntersectionObject> StgIntersectionTarget::get_object() {
  if (!world) return obj_.lock();
  if (!world->matches_generation(normal, generation)) return {};
  return world->hit_target(normal, true);
}

StgEnemyManager::StgEnemyManager(StgStageController* stage_controller) { stage_controller_ = stage_controller; }

StgEnemyManager::~StgEnemyManager() {
  for (auto& obj: roster_.entries)
    if (obj != nullptr) obj->clear_enemy_object();
}

void StgEnemyManager::run_frame_step() {
  roster_.sweep([](auto& obj) { return obj->is_deleted(); }, [](auto& obj) { obj->clear_enemy_object(); });
}

void StgEnemyManager::regist_intersection_target() {
  roster_.each([](auto& obj) { return obj->is_deleted(); }, [](auto& obj) {
    obj->clear_intersected_id_list();
    obj->regist_intersection_target();
  });
}

bool StgEnemyManager::set_boss_scene_object(std::shared_ptr<StgEnemyBossSceneObject> obj) {
  return engine::stg::assign_boss(obj_boss_scene_, obj);
}

std::shared_ptr<StgEnemyBossSceneObject> StgEnemyManager::get_boss_scene_object() {
  if (engine::stg::active_boss(obj_boss_scene_)) return obj_boss_scene_;
  return nullptr;
}

StgEnemyObject::~StgEnemyObject() = default;

StgEnemyObject::StgEnemyObject(StgStageController* stage_controller):
  DxScriptPrimitiveObject2D(Shape::sprite), StgMoveObject(stage_controller), StgIntersectionObject(Kind::enemy) {
  actor = true;
  axis.emplace([this](bool y, double v) { (y ? pos_y_ : pos_x_) = v; });
  tick.emplace([this] { simulate(); });
  stg_tag           = StgTag::enemy;
  type_object_      = StgStageScript::OBJ_ENEMY;
  stage_controller_ = stage_controller;
  set_render_priority(0.40);
}

void StgEnemyObject::simulate() {
  clear_intersected();
  core_.intersected_player_shot_count = 0;
  stage_move();
  if (auto_delete && stage_controller_) {
    auto r = stage_controller_->get_stage_information()->get_stg_frame_rect();
    auto const& [left, top, right, bottom] = stage_controller_->get_enemy_manager()->delete_clip;
    if (pos_x_ < left || pos_x_ > r.right - r.left + right || pos_y_ < top || pos_y_ > r.bottom - r.top + bottom)
      stage_controller_->get_main_object_manager()->delete_object(id_object_);
  }
}

void StgEnemyObject::stage_move() {
  StgMoveObject::stage_move();
  set_x_value(pos_x_);
  set_y_value(pos_y_);
}

void StgEnemyObject::stage_add_relative_intersection() {
  StgIntersectionManager* intersection_manager_ref = stage_controller_->get_intersection_manager();
  update_intersection_relative_target(number<int>(pos_x_), number<int>(pos_y_), 0);
  regist_intersection_relative_target(intersection_manager_ref);
}

void StgEnemyObject::activate_now() {}

void StgEnemyObject::handle_intersection(
  std::shared_ptr<StgIntersectionTarget> const&,
  std::shared_ptr<StgIntersectionTarget> const& other_target
) {
  double damage = 0;
  if (other_target->get_target_type() == StgIntersectionTarget::TYPE_PLAYER_SHOT) {
    auto* w  = other_target->world;
    int   id = other_target->normal;
    bool  spell{};
    if (w) {
      if (!w->matches_generation(id, other_target->generation) || !w->is_shot_slot(id)) return;
      auto row = w->row_index(id);
      damage   = w->shots_.damage[row];
      spell    = w->shots_.rules[row].spell;
    } else {
      auto  target = other_target->get_object();
      auto* shot   = target ? target->as_shot_contact() : nullptr;
      if (!shot) return;
      damage = shot->get_damage();
      spell  = shot->is_spell_factor();
    }
    using Hit = engine::stg::EnemyCore::Hit;
    core_.apply_hit(spell ? Hit::spell_shot : Hit::shot, damage);
  } else if (other_target->get_target_type() == StgIntersectionTarget::TYPE_PLAYER_SPELL) {
    auto  target = other_target->get_object();
    auto* spell  = target ? target->as_player_spell() : nullptr;
    core_.apply_hit(engine::stg::EnemyCore::Hit::spell, spell ? spell->get_damage() : 0);
  } else core_.apply_hit(engine::stg::EnemyCore::Hit::other, 0);
}

void StgEnemyObject::regist_intersection_target() { stage_add_relative_intersection(); }

std::shared_ptr<StgEnemyObject> StgEnemyObject::get_own_object() {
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

bool StgEnemyBossSceneObject::stage_next_step() {
  auto* scripts = stage_controller_->get_script_manager_p();
  using Event   = engine::stg::BossEvent;
  return scene_.next([&](Event e) {
    if (e == Event::end && scene_.active && scene_.active->is_spell_card() &&
        context().client.dialect && context().client.dialect->semantics.typed_int64)
      scripts->request_event_all(extended_event(9) + 1);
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

void StgEnemyBossSceneObject::simulate() {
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
    return scene_.active->require_all_down ? std::ranges::any_of(enemies(), alive)
                                           : std::ranges::all_of(enemies(), alive);
  },
     [&] { return std::ranges::any_of(enemies(), [](auto& obj) { return !obj->is_deleted(); }); }},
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

void StgEnemyBossSceneObject::activate_now() {
  if (!scene_.loaded) load_all_script_in_thread();
  StgStageScriptManager*                       script_manager = stage_controller_->get_script_manager_p();
  std::shared_ptr<StgStageScriptObjectManager> object_manager = stage_controller_->get_main_object_manager();
  for (int i_step = 0; std::cmp_less(i_step, scene_.steps.size()); i_step++) {
    for (int i_data = 0; std::cmp_less(i_data, scene_.steps[i_step].size()); i_data++) {
      std::shared_ptr<StgEnemyBossSceneData> data      = scene_.steps[i_step][i_data];
      std::int64_t                           id_script = data->get_script_id();
      std::shared_ptr<ManagedScript>         script    = script_manager->await_script(id_script);
      if (script == nullptr)
        return script_manager->record_error(std::format("Script not loaded: {}", data->get_path().c_str()));
      if (stage_controller_->get_system_information()->is_error()) continue;
      loaded_paths.push_back(data->get_path());
      std::vector<double> list_life;
      value               v_life = script->request_event(StgStageScript::EV_REQUEST_LIFE);
      bool                extended = context().client.dialect && context().client.dialect->semantics.typed_int64;
      if (extended) {
        auto all = script->request_event(std::to_underlying(StgStageConstant::EV_REQUEST_REQUIRE_ALL_DOWN));
        if (all.has_data()) data->require_all_down = all.as_boolean();
      }
      if (script->is_real_value(v_life) || (extended && v_life.is_integer())) {
        double life = v_life.as_real();
        list_life.push_back(life);
      } else if (
        script->is_real_array_value(v_life)
        || (extended && v_life.owns_array() && v_life.length_as_array() && v_life.index_as_array(0).is_integer())
      ) {
        if (!std::in_range<int>(v_life.length_as_array())) return;
        int count = static_cast<int>(v_life.length_as_array());
        for (int i_life = 0; i_life < count; i_life++) {
          double life = v_life.index_as_array(i_life).as_real();
          list_life.push_back(life);
        }
      }
      if (list_life.size() == 0)
        return script_manager->record_error(
          std::format("EV_REQUEST_LIFE must return a value. ({})", data->get_path().c_str())
        );
      data->set_life_list(list_life);
      value v_timer = script->request_event(StgStageScript::EV_REQUEST_TIMER);
      if (script->is_real_value(v_timer) || (extended && v_timer.is_integer())) {
        data->set_original_spell_timer(number<int>(v_timer.as_real() * STANDARD_FPS));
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
      std::vector<std::shared_ptr<StgEnemyBossObject>> list_enemy_object;
      for (int i_enemy = 0; std::cmp_less(i_enemy, list_life.size()); i_enemy++) {
        std::shared_ptr<StgEnemyBossObject> obj = std::make_unique<StgEnemyBossObject>(stage_controller_);
        if (object_manager->add_object(obj, false) < 0) return script_manager->record_error("Object pool exhausted");
        list_enemy_object.push_back(obj);
      }
      data->set_enemy_object_list(list_enemy_object);
    }
  }
  stage_next_step();
}

void StgEnemyBossSceneObject::add_data(int step, std::shared_ptr<StgEnemyBossSceneData> data) {
  scene_.add(step, std::move(data));
}

void StgEnemyBossSceneObject::load_all_script_in_thread() {
  auto* scripts = stage_controller_->get_script_manager_p();
  scene_.load([&](auto const& path) { return scripts->load_script_in_thread(io::native_path(path), StgStageScript::TYPE_SYSTEM); });
}

int StgEnemyBossSceneData::get_enemy_boss_id_in_create() {
  if (count_create_ >= list_enemy_object_.size()) { return -1; }
  std::shared_ptr<StgEnemyBossObject> obj = list_enemy_object_[count_create_];
  count_create_++;
  return obj->get_object_id();
}

StgPlayerObject::~StgPlayerObject() = default;

StgPlayerObject::StgPlayerObject(StgStageController* stage_controller):
  DxScriptPrimitiveObject2D(Shape::sprite), StgMoveObject(stage_controller), StgIntersectionObject(Kind::player) {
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

void StgPlayerObject::stage_initialize_rebirth() {
  RECT rc_stg_frame = stage_controller_->get_stage_information()->get_stg_frame_rect();
  int  stg_width    = rc_stg_frame.right - rc_stg_frame.left;

  if (rebirth_position) {
    set_x_value(rebirth_position->x == -99999 ? stg_width / 2 : rebirth_position->x);
    set_y_value(rebirth_position->y == -99999 ? rc_stg_frame.bottom - 48 : rebirth_position->y);
    return;
  }
  auto const center = stg_width / 2;
  set_x_value(center);
  set_y_value(rc_stg_frame.bottom - 48);
}

void StgPlayerObject::kill() {
  if (core_.state != PlayerState::normal || core_.invincibility_frame > 0 || !info_player_) return;
  core_.state     = PlayerState::hit;
  core_.countdown = info_player_->get_rebirth_frame();
  if (script_) {
    script_->request_event_lazy(StgStagePlayerScript::EV_HIT, [&] {
      bool const typed = context().client.dialect && context().client.dialect->semantics.typed_int64;
      return std::array{typed ? value::integer(DxScript::ID_INVALID) : script_->create_real_value(DxScript::ID_INVALID)};
    }, 1);
  }
}

void StgPlayerObject::simulate() {
  auto* input   = &context();
  auto* scripts = stage_controller_->get_script_manager_p();
  clear_intersected();
  core_.tick(*info_player_, {[&](int id) {
    script_->request_event_lazy(StgStagePlayerScript::EV_HIT, [&] {
      bool const typed = input->client.dialect && input->client.dialect->semantics.typed_int64;
      return std::array{typed ? value::integer(id) : script_->create_real_value(id)};
    }, 1);
  }, [&] {
    if (list_grazed_shot_.empty()) return;
    std::optional<std::array<value, 3>> payload;
    auto build = [&]() -> std::span<value const> {
      if (!payload) payload = ShotContact::graze_payload(*script_, list_grazed_shot_);
      return *payload;
    };
    script_->request_event_lazy(StgStagePlayerScript::EV_GRAZE, build, 3);
    auto item = stage_controller_->get_script_manager_r()->get_item_script();
    if (item) item->request_event_lazy(StgStagePlayerScript::EV_GRAZE, build, 3);
  }, [&] { return input->get_virtual_key_state(EDirectInput::KEY_BOMB) == KEY_PUSH; }, [&] { call_spell(); }, [&] {
    stage_add_intersection();
  }, [&] {
    auto boss = stage_controller_->get_enemy_manager()->get_boss_scene_object();
    if (boss == nullptr) return false;
    boss->add_player_shoot_down_count();
    auto active = boss->get_active_data();
    return active && active->is_final_spell();
  }, [&] {
    if (notify_shootdown) scripts->request_event_all(stage_event(StgStagePlayerScript::EV_PLAYER_SHOOTDOWN));
  }, [&](bool visible) { b_visible_ = visible; }, [&] { stage_initialize_rebirth(); }, [&] {
    scripts->request_event_all(stage_event(StgStageScript::EV_PLAYER_REBIRTH));
  }}, notify_shootdown);
  list_grazed_shot_.clear();
}

void StgPlayerObject::apply_movement() {
  if (core_.movable()) stage_move();
}

void StgPlayerObject::stage_move() {
  auto* input = &context();
  auto  key   = [&](int id) {
    auto state = input->get_virtual_key_state(id);
    return state == KEY_PUSH || state == KEY_HOLD;
  };
  auto pos = core_.move(
    {pos_x_, pos_y_},
    {key(EDirectInput::KEY_LEFT),
     key(EDirectInput::KEY_RIGHT),
     key(EDirectInput::KEY_UP),
     key(EDirectInput::KEY_DOWN),
     key(EDirectInput::KEY_SLOWMOVE)}
  );
  set_x_value(pos.x);
  set_y_value(pos.y);
  if (!dependents.empty()) {
    set_position_x(pos.x);
    set_position_y(pos.y);
    update_dependents();
  }
}

void StgPlayerObject::stage_add_intersection() {
  StgIntersectionManager* intersection_manager_ref = stage_controller_->get_intersection_manager();
  update_intersection_relative_target(number<int>(pos_x_), number<int>(pos_y_), 0);
  regist_intersection_relative_target(intersection_manager_ref);
}

bool StgPlayerObject::stage_is_valid_spell() {
  return core_.can_cast() && (obj_spell_ == nullptr || obj_spell_->is_deleted());
}

void StgPlayerObject::call_spell() {
  if (!stage_is_valid_spell()) return;
  if (!is_permit_spell()) return;
  std::shared_ptr<StgStageScriptObjectManager> object_manager = stage_controller_->get_main_object_manager();
  obj_spell_                                                  = std::make_unique<StgPlayerSpellManageObject>();
  int   id_spell                                              = object_manager->add_object(obj_spell_);
  value v_use = script_->request_event(StgStagePlayerScript::EV_REQUEST_SPELL);
  if (!script_->is_boolean_value(v_use))
    return stage_controller_->get_system_information()->record_error(
      "@Event(EV_REQUEST_SPELL) must return a boolean value."
    );
  bool b_use = v_use.as_boolean();
  if (!b_use) {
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

void StgPlayerObject::handle_intersection(
  std::shared_ptr<StgIntersectionTarget> const& own_target,
  std::shared_ptr<StgIntersectionTarget> const& other_target
) {
  auto* own = own_target ? own_target->as_player_target() : nullptr;
  if (!own || !other_target) return;
  auto other = other_target->get_object();
  core_.contact(
    static_cast<collision::TargetType>(other_target->get_target_type()),
    own->is_graze_hit(),
    [&]() -> std::optional<int> {
    if (auto* shot = other ? other->as_shot_contact() : nullptr) {
      auto id = shot->get_object_id();
      if (
        erase_on_contact
        && stage_controller_
        && shot->live()
        && context().client.dialect
        && context().client.dialect->semantics.typed_int64
      ) {
        auto world = stage_controller_->get_main_object_manager();
        if (world && world->is_shot_slot(id)) {
          ShotView view(*world, id);
          if (view.form() == ShotView::Beam::normal && view.get_life() != engine::stg::spell_resist)
            view.delete_immediate();
        }
      }
      return id;
    }
    return {};
  },
    [&]() -> std::optional<int> {
    if (auto* enemy = other ? other->as_enemy() : nullptr) return enemy->get_object_id();
    return {};
  },
    [&] {
    auto* shot = other ? other->as_shot_contact() : nullptr;
    if (!shot || !shot->is_valid_graze()) return;
    auto info = stage_controller_ ? stage_controller_->get_stage_information() : nullptr;
    if (!info) return;
    list_grazed_shot_.push_back(std::static_pointer_cast<ShotContact>(other));
    info->add_graze(1);
  }
  );
}

std::shared_ptr<StgPlayerObject> StgPlayerObject::get_own_object() {
  return as_stg_shared<StgPlayerObject>(stage_controller_->get_main_render_object(id_object_));
}

bool StgPlayerObject::is_permit_shot() { return !core_.forbid_shot; }

bool StgPlayerObject::is_permit_spell() {
  return engine::stg::permit_spell(stage_controller_->get_enemy_manager()->get_boss_scene_object(), core_.forbid_spell);
}

bool StgPlayerObject::is_wait_last_spell() {
  bool res = is_permit_spell() && get_state() == STATE_HIT;
  return res;
}

StgPlayerSpellObject::StgPlayerSpellObject(StgStageController* stage_controller): StgIntersectionObject(Kind::spell) {
  requires_tick_    = true;
  stg_tag           = StgTag::player_spell;
  stage_controller_ = stage_controller;
  tick.emplace([this] { simulate(); });
  damage_       = 0;
  b_erase_shot_ = true;
  life_         = 256 * 256 * 256;
}

void StgPlayerSpellObject::simulate() {
  if (is_deleted()) return;
  if (life_ <= 0) {
    std::shared_ptr<StgStageScriptObjectManager> object_manager = stage_controller_->get_main_object_manager();
    object_manager->delete_object(id_object_);
  }
}

void StgPlayerSpellObject::handle_intersection(
  std::shared_ptr<StgIntersectionTarget> const&,
  std::shared_ptr<StgIntersectionTarget> const& other_target
) {
  double damage     = 0;
  int    other_type = other_target->get_target_type();
  switch (other_type) {
  case StgIntersectionTarget::TYPE_ENEMY     :
  case StgIntersectionTarget::TYPE_ENEMY_SHOT: damage = 1; break;
  default                                    : break;
  }
  life_ -= damage;
  life_  = std::max(life_, 0.);
}
}  // namespace engine::stg::game
