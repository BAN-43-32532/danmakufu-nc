module dnc.engine.stg.game;
import std;
import dnc.engine.core.type;

namespace ranges = std::ranges;

namespace engine::stg::game {
namespace { thread_local Services* bound{}; }  // namespace

SessionScope::SessionScope(Services& service): previous(std::exchange(bound, &service)) {}

SessionScope::~SessionScope() { bound = previous; }

auto stage_event(int classic_id) -> int {
  auto const& profile = context().client.dialect;
  return profile && profile->semantics.typed_int64 ? extended_event(classic_id) : classic_id;
}

auto context() -> Services& {
  if (bound) return *bound;
  // Offline metadata/registry construction has no window, worker pool or device.
  thread_local Services offline;
  return offline;
}

ScriptManager::ScriptManager(): ScriptManagerCore(context().client) {}

auto fail(std::string const& message) -> void {
  if (auto& service = context().failure; service) service(message);
  else Logger::write_error(message);
}

auto Logger::write_top(std::string const& message) -> void {
  if (auto& service = context().info; service) service(message);
}

auto Logger::write_error(std::string const& message) -> void {
  if (auto const& error = context().client.error) error(script::to_script_text(message));
}

auto File::get_file_path_list(std::string const& directory) -> std::vector<std::string> {
  if (auto& service = context().list; service) return service(directory);
  return {};
}

auto Services::add_archive_file(std::string const& path, std::uint64_t* epoch) -> bool {
  if (mount) return mount(path, epoch);
  if (!client.files) return false;
  std::string conflict;
  return client.files->mount(path, conflict, epoch).has_value();
}

auto Services::get_file_reader(std::string const& path) -> engine::result<FileReader> {
  if (!client.files) return std::unexpected{engine::error::invalid_handle};
  return client.files->resolve(path).transform([](auto file) { return FileReader{std::move(file)}; });
}

auto watch(dx::Objects& objects) -> void {
  if (!context().trace) return;
  objects.deleted.emplace([](int id) {
    if (auto* tap = context().trace) tap->mark(Trace::erase, static_cast<std::uint64_t>(id));
  });
  objects.worked.emplace([](int id, int type) {
    if (auto* tap = context().trace)
      tap->mark(Trace::work, static_cast<std::uint64_t>(id), static_cast<std::uint64_t>(type));
  });
}

auto stg_files(StgControlScript&) -> FileManager* { return &context(); }

StgControlScript::StgControlScript(StgSystemController* system_controller): ManagedScript(context().client) {
  connect(context());
  system_controller_ = system_controller;
  script_manager_    = nullptr;
  register_stg_control_bindings(*this);
  loaded_             = false;
  ended_              = false;
  auto_delete_object_ = false;
  if (!system_controller) return;  // Offline compilation only builds the binding registry.
  set_script_engine_cache(system_controller->get_script_engine_cache());
  common_data_manager_ = system_controller->get_common_data_manager();
}

StgPackageScriptManager::StgPackageScriptManager(StgSystemController* controller) {
  system_controller_ = controller;
  make.emplace([this](int type) { return create_script(type); });
  object_manager_ = std::make_unique<DxScriptObjectManager>(&context());
  watch(*object_manager_);
}

StgPackageScriptManager::~StgPackageScriptManager() { group_.stop_loading(); }

auto StgPackageScriptManager::run_frame_step() -> void {
  if (!is_error()) StgControlScriptManager::run_all();
  if (is_error())
    return system_controller_->get_system_information()->record_error(script::from_script_text(load_error()));
  object_manager_->work_object();
}

auto StgPackageScriptManager::render_frame() -> void { object_manager_->render_object(); }

auto StgPackageScriptManager::create_script(int type) -> std::shared_ptr<ManagedScript> {
  std::shared_ptr<ManagedScript> res;
  switch (type) {
  case StgPackageScript::TYPE_PACKAGE_MAIN:
    res = std::make_unique<StgPackageScript>(system_controller_->get_package_controller());
    break;
  default: break;
  }
  if (res != nullptr) {
    res->set_object_manager(object_manager_);
    res->set_script_manager(this);
  }
  return res;
}

StgPackageScript::StgPackageScript(StgPackageController* package_controller):
  StgControlScript(package_controller ? package_controller->get_system_controller() : nullptr) {
  set_include_scope(IncludeScope::package);
  register_stg_package_bindings(*this);
  type_script_        = TYPE_PACKAGE_MAIN;
  package_controller_ = package_controller;
}

StgStageScriptManager::StgStageScriptManager(StgStageController* stage_controller) {
  stage_error.emplace([stage_controller] {
    auto info = stage_controller->get_system_information();
    return info && info->is_error();
  });
  stage_controller_ = stage_controller;
  obj_manager_      = stage_controller_->get_main_object_manager();
  make.emplace([this](int type) { return create_script(type); });
  on_error.emplace([this](auto const& error) { stage_controller_->get_system_information()->record_error(error); });
  id_player_script_ = ID_INVALID;
  id_item_script_   = ID_INVALID;
  id_shot_script_   = ID_INVALID;
}

StgStageScriptManager::~StgStageScriptManager() { group_.stop_loading(); }

auto StgStageScriptManager::create_script(int type) -> std::shared_ptr<ManagedScript> {
  std::shared_ptr<ManagedScript> res = nullptr;
  switch (type) {
  case StgStageScript::TYPE_STAGE : res = std::make_unique<StgStageScript>(stage_controller_); break;
  case StgStageScript::TYPE_SYSTEM: res = std::make_unique<StgStageSystemScript>(stage_controller_); break;
  case StgStageScript::TYPE_ITEM  : res = std::make_unique<StgStageItemScript>(stage_controller_); break;
  case StgStageScript::TYPE_SHOT  : res = std::make_unique<StgStageShotScript>(stage_controller_); break;
  case StgStageScript::TYPE_PLAYER: res = std::make_unique<StgStagePlayerScript>(stage_controller_); break;
  default                         : break;
  }
  if (res != nullptr) { res->set_script_manager(stage_controller_->get_script_manager_p()); }
  return res;
}

auto StgStageScriptManager::orphan_all_scripts() -> void {
  group_.stop_loading();
  auto scripts = group_.running();
  for (auto type:
       {StgStageScript::TYPE_STAGE,
        StgStageScript::TYPE_ITEM,
        StgStageScript::TYPE_SHOT,
        StgStageScript::TYPE_PLAYER,
        StgStageScript::TYPE_SYSTEM})
    close_script_on_type(type);
  for (auto& script: scripts)
    if (script) script->set_script_manager(nullptr);
  registry_.orphan();
}

auto StgStageScriptObjectManager::cleanup_stage() -> void {
  this->compact([](Entry& obj) {
    if (!obj) return false;
    obj.reset();
    return true;
  });
  compact_motion_bodies();
  for (auto it = patterns.begin(); it != patterns.end();) {
    auto& [id, entry] = *it;
    if (!is_existing_object(static_cast<unsigned>(id)) || !valid_ticket(static_cast<unsigned>(id), entry.ticket)) {
      it = patterns.erase(it);
      continue;
    }
    if (entry.pattern.auto_delete && !movement_at(entry.pattern.parent)) delete_object(id);
    ++it;
  }
}

auto StgStageScriptManager::get_item_script() -> std::shared_ptr<ManagedScript> {
  if (id_item_script_ == StgControlScriptManager::ID_INVALID) return {};
  auto res = get_script(id_item_script_);
  return res != nullptr && res->is_load() ? res : std::shared_ptr<ManagedScript>{};
}

auto StgStageScriptManager::get_shot_script() -> std::shared_ptr<ManagedScript> {
  if (id_shot_script_ == StgControlScriptManager::ID_INVALID) return {};
  auto res = get_script(id_shot_script_);
  return res != nullptr && res->is_load() ? res : std::shared_ptr<ManagedScript>{};
}

MotionState::MotionState(StgStageController* stage):
  MotionBody{stage && context().client.dialect && context().client.dialect->semantics.typed_int64}, stage_{stage} {}

auto MotionState::apply_image(int image) -> void {
  if (!stage_ || image == engine::stg::MovePattern::NO_CHANGE) return;
  auto world = stage_->get_main_object_manager();
  if (world && world->is_shot_slot(motion_id()) && world->movement_at(static_cast<int>(motion_id())) == this)
    ShotView{*world, static_cast<int>(motion_id())}.set_shot_data_id(image);
}

auto MotionState::add_pattern(int delay, engine::stg::MovePattern pattern, bool force) -> void {
  MotionBody::add_pattern(delay, pattern, force);
  if (!delay && !force && uses_extended_motion()) apply_image(pattern.get_shot_data_id());
}

auto MotionState::stage_move(bool selected) -> void {
  if (parent_id >= 0 && !moving_from_parent) return;
  if (!process_movement) {
    if (!moving_from_parent) update_dependents();
    return;
  }
  using Context = engine::stg::MotionContext;
  auto resolve  = [this](int id) -> Context::Point {
    if (!stage_ || !stage_->get_main_object_manager()) return {};
    auto* obj = stage_->get_main_object_manager()->movement_at(id);
    if (!obj) return {};
    return engine::stg::Position{obj->get_position_x(), obj->get_position_y()};
  };
  auto player = [this]() -> Context::Point {
    if (!stage_) return {};
    auto p = stage_->get_player_object();
    if (p == nullptr) return {};
    return engine::stg::Position{p->x_value(), p->y_value()};
  };
  auto attract = [this](unsigned id) {
    auto* items = stage_ ? stage_->get_item_manager() : nullptr;
    if (!items || !items->object_table().is_item_slot(id) || !items->default_motion(static_cast<int>(id))) return false;
    auto& objects = items->object_table();
    return objects.items_.flags[objects.row_index(id)].attract;
  };
  auto alive = [this] {
    auto* p = stage_ ? stage_->borrow_player() : nullptr;
    return p && p->get_state() == StgPlayerObject::STATE_NORMAL;
  };
  auto const& dialect = game::context().client.dialect;
  auto        image   = [this](int graphic) { apply_image(graphic); };
  auto        matches = [this](int id, unsigned generation) {
    auto world = stage_ ? stage_->get_main_object_manager() : nullptr;
    return world
        && world->is_existing_object(static_cast<unsigned>(id))
        && world->slot_ticket(static_cast<unsigned>(id)).generation == generation;
  };
  Context context{resolve, player, alive, attract, dialect && dialect->semantics.typed_int64, image, matches};
  if (selected) prepare_item(context);
  else step(context);
  if (!moving_from_parent) update_dependents();
}

auto MotionState::update_dependents() -> void {
  if (stage_ && !dependents.empty()) {
    auto       world   = stage_->get_main_object_manager();
    auto const pending = dependents;
    for (int id: pending)
      if (auto* group = world->find_parent(id); group && world->resolve_motion(group->target) == this)
        world->update_parent(*group);
  }
}

struct StgStageScriptObjectManager::Batch {
  ShotExtras   extras;
  MotionDomain plans, items;

  struct ItemMotion: MotionState {
    using MotionState::MotionState;
    bool render_x{}, render_y{};
  };

  engine::world::PagedRows<ItemMotion>  item_motion;
  engine::world::PagedRows<MotionState> shot_motion;
  bool                                  active{};
};

auto StgStageScriptObjectManager::shot_extras() -> ShotExtras& { return batch->extras; }

static_assert(StgStageScript::OBJ_LOOSE_LASER == StgStageScript::OBJ_SHOT + static_cast<int>(ShotView::Beam::loose));
static_assert(
  StgStageScript::OBJ_STRAIGHT_LASER == StgStageScript::OBJ_SHOT + static_cast<int>(ShotView::Beam::straight)
);
static_assert(StgStageScript::OBJ_CURVE_LASER == StgStageScript::OBJ_SHOT + static_cast<int>(ShotView::Beam::curve));

auto StgStageScriptObjectManager::add_normal(std::int64_t owner, bool active, ShotView::Beam form) -> int {
  auto const& dialect = context().client.dialect;
  if (dialect && dialect->semantics.typed_int64) {
    auto* shots = stage_controller_->get_shot_manager();
    if (!shots || shots->get_shot_count_all() >= StgShotManager::shot_max) return DxScript::ID_INVALID;
  }
  auto pri = engine::stg::normalized_layer(
    stage_controller_->get_stage_information()->get_shot_object_priority(), get_render_bucket_capacity()
  );
  return insert_shot(owner, active, pri, form);
}

auto StgStageScriptObjectManager::insert_shot(std::int64_t owner, bool active, double pri, ShotView::Beam form) -> int {
  ensure_slot_capacity();
  auto id = world_.insert(engine::world::Kind::shot);
  fixed_laser.erase(static_cast<int>(id));
  detach(id);
  legacy_[id] = nullptr;
  auto i      = shots_.append({id, owner, ShotView::OWNER_ENEMY, DirectGraphics::MODE_BLEND_NONE, pri, false}, form);
  if (auto const& dialect = context().client.dialect; dialect && dialect->semantics.typed_int64) {
    auto const laser       = form != ShotView::Beam::normal;
    shots_.life[i]         = laser ? 9999999. : 1.;
    shots_.rules[i].resist = laser;
    if (laser) {
      auto const slot               = shots_.laser_row[i];
      shots_.lasers.direction[slot] = 0.;
      if (form == ShotView::Beam::curve) {
        shots_.lasers.tip[slot]          = 0.;
        shots_.lasers.item_spacing[slot] = 6.;
      }
    } else shots_.interval[i] = -1;
  }
  world_.relocate(id, i);
  ++total_object_create_count_;
  batch->shot_motion.emplace_back(stage_controller_).bind_motion(batch->plans, id, form == ShotView::Beam::normal);
  if (active) set_object_active(static_cast<int>(id), true);
  return static_cast<int>(id);
}

auto StgStageScriptObjectManager::stage_release_shot(unsigned id) -> void {
  auto       i        = row_index(id);
  auto&      extras   = batch->extras;
  bool const retained = object_hits_ && object_hits_->retain_shot(*this, id);
  if (auto* ref = extras.contacts.find(id)) (*ref)->retire(retained);
  batch->shot_motion[i].detach_motion(true);
  shots_.erase(i);
  extras.contacts.erase(id);
  extras.records.erase(id);
  extras.curves.erase(id);
  extras.styles.erase(id);
  fixed_laser.erase(static_cast<int>(id));
  if (auto* children = extras.pending.find(id)) {
    auto remaining = std::move(*children);
    extras.pending.erase(id);
    if (!world_.pinned(id, slot_ticket(id)))
      remaining.remaining([&](auto const& v) {
        if (id != v.id && matches_generation(v.id, v.ticket)) delete_object(static_cast<int>(v.id));
      });
    else extras.retired.owners.push_back({id, slot_ticket(id), std::move(remaining)});
  }
}

auto StgStageScriptObjectManager::tick_shot(int id) -> void { ShotView(*this, id).run_frame_step(); }

auto StgStageScriptObjectManager::movement_at(int id, Slot slot) -> MotionState* {
  if (slot.kind() == engine::world::Kind::shot) return &batch->shot_motion[slot.row];
  if (slot.kind() == engine::world::Kind::item) return &batch->item_motion[slot.row];
  auto* base = slot_object(static_cast<unsigned>(id), slot);
  return as_stg<MotionState>(base);
}

auto StgStageScriptObjectManager::stage_body_axis(int id, bool y, std::optional<double> set) -> double {
  auto const slot     = resolve_slot(static_cast<unsigned>(id));
  auto*      movement = movement_at(id, slot);
  if (!movement) return 0.;
  auto& mover = *movement;
  if (set) set_axis(mover, slot, y, *set);
  // Classic CreateItemU2 initializes only the mover. StgItemObject::Work
  // publishes X/Y after moving. Both scalar and batched Work increment user
  // item age, even when the script changes the movement pattern on each frame.
  if (
    slot.kind() == engine::world::Kind::item
    && !mover.uses_extended_motion()
    && items_.flags[slot.row].user
    && !items_.age[slot.row]
  ) {
    auto& item      = batch->item_motion[slot.row];
    auto& published = y ? item.render_y : item.render_x;
    if (set) published = true;
    if (!published) return 0.;
  }
  return y ? mover.get_position_y() : mover.get_position_x();
}

auto StgStageScriptObjectManager::stage_compact_bodies(bool clear) -> void {
  if (clear) {
    batch->shot_motion.clear();
    batch->item_motion.clear();
    batch->extras = {};
    return;
  }
  sweep_deleted_shots(shot_extras().retired);
  items_.compact(world_, batch->item_motion);
  shots_.compact(world_, batch->shot_motion);
}

auto StgStageScriptObjectManager::add_item(int type, std::int64_t owner) -> int {
  ensure_slot_capacity();
  auto id = world_.insert(engine::world::Kind::item);
  if (auto* items = stage_controller_->get_item_manager()) items->reset_item(static_cast<int>(id));
  detach(id);
  legacy_[id]  = nullptr;
  auto&  mover = batch->item_motion.emplace_back(stage_controller_);
  auto   info  = stage_controller_->get_stage_information();
  double pri   = engine::stg::normalized_layer(info->get_item_object_priority(), get_render_bucket_capacity());
  auto   i = items_.append({id, owner, type, DirectGraphics::MODE_BLEND_ALPHA, pri, type == StgItemManager::ITEM_USER});
  world_.relocate(id, i);
  ++total_object_create_count_;
  auto pattern = StgMovePattern(&mover, StgMovePattern::TYPE_OTHER);
  if (type == StgItemManager::ITEM_BONUS) {
    pattern.set_item_move_type(StgMovePattern::MOVE_TOPLAYER);
    items_.score[i] = info->get_graze() / 40 * 10 + 300;
  } else if (type == StgItemManager::ITEM_SCORE) {
    pattern.set_item_move_type(StgMovePattern::MOVE_SCORE);
    items_.flags[i].permit = false;
  } else if (type != StgItemManager::ITEM_USER) {
    pattern.set_item_move_type(StgMovePattern::MOVE_TOPOSITION_A);
    if (type == StgItemManager::ITEM_POWER || type == StgItemManager::ITEM_POWER_S) items_.score[i] = 10;
  }
  mover.set_pattern(pattern);
  mover.bind_motion(batch->items, id, true);
  return static_cast<int>(id);
}

auto StgStageScriptObjectManager::stage_release_item(unsigned row) -> void {
  batch->item_motion[row].detach_motion(true);
  items_.erase(row);
}

auto StgStageScriptObjectManager::advance_item_slot(int id) -> void {
  if (auto* items = stage_controller_ ? stage_controller_->get_item_manager() : nullptr) items->advance_single_item(id);
}

auto StgStageScriptObjectManager::motion_key(int id) -> MotionKey {
  if (id < 0 || !is_existing_object(static_cast<unsigned>(id))) return {};
  return {id, slot_ticket(static_cast<unsigned>(id))};
}

auto StgStageScriptObjectManager::resolve_motion(MotionKey const& key) -> MotionState* {
  return key.id >= 0
          && is_existing_object(static_cast<unsigned>(key.id))
          && world_.valid(static_cast<unsigned>(key.id), key.ticket)
         ? movement_at(key.id)
         : nullptr;
}

auto StgStageScriptObjectManager::find_parent(int id) -> MoveParent* {
  auto it = parents.find(id);
  return it != parents.end()
          && is_existing_object(static_cast<unsigned>(id))
          && world_.valid(static_cast<unsigned>(id), it->second.owner.ticket)
         ? &it->second
         : nullptr;
}

auto StgStageScriptObjectManager::clear_children(MoveParent& parent) -> void {
  for (auto key: parent.children)
    if (auto* child = resolve_motion(key); child && child->parent_id == parent.owner.id) child->parent_id = -1;
  parent.children.clear();
}

auto StgStageScriptObjectManager::remove_parent(int id) -> void {
  if (auto* child = resolve_motion(motion_key(id))) {
    if (auto* group = find_parent(child->parent_id))
      std::erase_if(group->children, [&](auto key) { return key.id == id; });
    child->parent_id = -1;
  }
}

auto StgStageScriptObjectManager::rotate_child(int id, MotionState& child, double degrees, bool laser, bool delta)
  -> void {
  child.set_direction_angle(degrees + (delta ? child.get_direction_angle() : 0.));
  if (laser && is_shot_slot(static_cast<unsigned>(id))) {
    ShotView view(*this, id);
    if (view.form() == ShotView::Beam::straight) {
      auto& direction = view.data.lasers.direction[view.slot()];
      direction       = degrees + (delta ? direction : 0.);
    }
  }
}

auto StgStageScriptObjectManager::set_relative(MoveParent const& p, MotionState& child) -> void {
  double x = child.get_position_x() - p.position.x - p.offset.x;
  double y = child.get_position_y() - p.position.y - p.offset.y;
  double a = -p.angle * std::numbers::pi / 180.;
  double c = std::cos(a), s = std::sin(a);
  double kx = p.scale_x == 0 ? 1e-6 : p.scale_x, ky = p.scale_y == 0 ? 1e-6 : p.scale_y;
  // Match ver-tcl's asymmetric inverse for nonuniform scale.
  if (p.order == 1 && kx != ky) child.relative = {c * x / kx - s * y / ky, s * x / kx + c * y / ky};
  else child.relative = {(c * x - s * y) / kx, (s * x + c * y) / ky};
}

auto StgStageScriptObjectManager::update_parent(MoveParent& p) -> void {
  if (p.updating) return;
  p.updating          = true;
  auto  old           = p.position;
  auto* target        = resolve_motion(p.target);
  p.position          = {target ? target->get_position_x() : 0., target ? target->get_position_y() : 0.};
  auto const owner    = p.owner;
  auto const children = p.children;
  p.velocity         += p.acceleration;
  if (p.acceleration > 0.) p.velocity = ranges::min(p.velocity, p.limit);
  if (p.acceleration < 0.) p.velocity = ranges::max(p.velocity, p.limit);
  p.angle = std::fmod(p.angle + p.velocity, 360.);
  if (p.angle < 0.) p.angle += 360.;
  auto   a = p.angle * std::numbers::pi / 180.;
  double c = std::cos(a), s = std::sin(a);
  for (auto key: children) {
    auto* child = resolve_motion(key);
    if (!child || child->moving_from_parent || child->parent_id != p.owner.id) continue;
    auto   x0 = child->get_position_x(), y0 = child->get_position_y();
    auto   x = child->relative.x, y = child->relative.y;
    double dx = p.order == 1 ? c * x * p.scale_x - s * y * p.scale_y : (c * x - s * y) * p.scale_x;
    double dy = p.order == 1 ? s * x * p.scale_x + c * y * p.scale_y : (s * x + c * y) * p.scale_y;
    child->set_position_x(p.position.x + p.offset.x + dx);
    child->set_position_y(p.position.y + p.offset.y + dy);
    auto face = [&](double degrees) { rotate_child(key.id, *child, degrees + p.arg, p.rotate_laser, false); };
    if (p.mode == 0 && p.arg != StgMovePattern::NO_CHANGE) face(0);
    if (p.mode == 2) face(std::atan2(dy, dx) * 180 / std::numbers::pi);
    if (p.mode == 1 && p.velocity != 0.) rotate_child(key.id, *child, p.velocity * p.arg, p.rotate_laser, true);
    if (auto* source = resolve_motion(p.target); p.mode == 3 && source) face(source->get_direction_angle());
    if (is_shot_slot(static_cast<unsigned>(key.id))) {
      ShotView view{*this, key.id};
      if (view.form() == ShotView::Beam::loose) {
        view.data.lasers.tail_x[view.slot()] += child->get_position_x() - x0;
        view.data.lasers.tail_y[view.slot()] += child->get_position_y() - y0;
      }
    }
    child->moving_from_parent = true;
    bool const move           = p.move_child;
    child->update_dependents();
    child = resolve_motion(key);
    if (move && child && child->parent_id == owner.id && world_.valid(static_cast<unsigned>(owner.id), owner.ticket))
      child->stage_move();
    child = resolve_motion(key);
    if (child) child->moving_from_parent = false;
    if (!world_.valid(static_cast<unsigned>(owner.id), owner.ticket) || find_parent(owner.id) != &p) return;
    if (!child || child->parent_id != owner.id) continue;
    if (!resolve_slot(static_cast<unsigned>(key.id)).body()) {
      if (auto* obj = render_at(key.id)) {
        obj->set_x_value(child->get_position_x());
        obj->set_y_value(child->get_position_y());
      }
    }
    if (move && child->speed_value() != 0) set_relative(p, *child);
    if (p.mode == 4 || p.mode == 5) {
      auto vx = child->get_position_x() - x0, vy = child->get_position_y() - y0;
      if (p.mode == 5) {
        vx -= p.position.x - old.x;
        vy -= p.position.y - old.y;
      }
      if (vx != 0 || vy != 0) face(std::atan2(vy, vx) * 180 / std::numbers::pi);
    }
  }
  p.updating = false;
}

auto StgStageScriptObjectManager::maintain_parents() -> void {
  for (auto it = parents.begin(); it != parents.end();) {
    auto& p      = it->second;
    bool  alive  = find_parent(it->first) != nullptr;
    auto* target = resolve_motion(p.target);
    std::erase_if(p.children, [&](auto key) { return !resolve_motion(key); });
    if (!target && p.delete_children)
      for (auto key: p.children)
        if (resolve_motion(key)) delete_object(key.id);
    if (!alive || (!target && p.auto_delete)) {
      if (target) std::erase(target->dependents, it->first);
      clear_children(p);
      if (alive) delete_object(it->first);
      it = parents.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = patterns.begin(); it != patterns.end();) {
    bool const  alive       = is_existing_object(static_cast<unsigned>(it->first))
                           && valid_ticket(static_cast<unsigned>(it->first), it->second.ticket);
    auto const& p           = it->second.pattern;
    bool const  parent_gone = p.auto_delete && (p.parent < 0 || !is_existing_object(static_cast<unsigned>(p.parent)));
    if (!alive || parent_gone) {
      if (alive) delete_object(it->first);
      it = patterns.erase(it);
    } else {
      ++it;
    }
  }
}

auto StgStageScriptObjectManager::work_stage_objects(StgIntersectionManager& hits) -> void {
  object_hits_ = &hits;
  work_object();
  if (!parents.empty() || !patterns.empty()) maintain_parents();
  hits.end_objects();
  object_hits_ = nullptr;
}

auto StgStageScriptObjectManager::stage_work_active() -> void {
  // Objects::update has now compacted both the old active list and the motion pools.
  if (object_hits_) object_hits_->begin_objects();
  auto*      ctx      = context().jobs ? &context() : nullptr;
  auto*      manager  = stage_controller_ ? stage_controller_->get_shot_manager() : nullptr;
  auto*      tap      = context().trace;
  bool const extended = context().client.dialect && context().client.dialect->semantics.typed_int64;
  if (
    extended
    || !ctx
    || !manager
    || batch->active
    || !parents.empty()
    || !patterns.empty()
    || manager->events_enabled()
    || (tap && tap->scalar)
  ) {
    {
      bool const trace = context().trace != nullptr;
      work_active(
        extended || trace || !parents.empty() || !patterns.empty(),
        [&](unsigned id, engine::world::Handle ticket, engine::world::Kind kind, Entry& obj) {
        using K = engine::world::Kind;
        if (trace) {
          if (is_body_slot(id))
            context().trace->body(
              id,
              ticket.generation,
              {stage_body_axis(static_cast<int>(id), false), stage_body_axis(static_cast<int>(id), true)}
            );
          int code = kind == K::sprite ? DxScript::OBJ_SPRITE_2D
                   : kind == K::shot   ? shot_type(static_cast<int>(id))
                   : kind == K::item   ? item_code
                   : obj               ? obj->get_object_type()
                                       : -1;
          context().trace->mark(Trace::work, id, static_cast<std::uint64_t>(code));
        }
        if (kind == K::shot) tick_shot(static_cast<int>(id));
        else if (kind == K::item) advance_item_slot(static_cast<int>(id));
        else if (obj != nullptr) {
          if (
            auto* parent = find_parent(static_cast<int>(id));
            parent && !parent->auto_delete && !resolve_motion(parent->target)
          )
            update_parent(*parent);
          if (obj->requires_tick_) obj->run_frame_step();
        }
        if (extended) advance_frame(id, ticket);
      }
      );
    }

    return;
  }
  auto* profile = context().profile;
  auto  submit  = [&](engine::ecs::Motion& pool, bool item) {
    auto*                pending = &pool;
    auto                 n       = pending->selected();
    auto                 r       = manager->get_shot_auto_delete_clip_rect();
    engine::simd::Bounds bounds{
      static_cast<double>(r.left),
      static_cast<double>(r.top),
      static_cast<double>(r.right),
      static_cast<double>(r.bottom)
    };
    if (item) bounds = stage_controller_->get_item_manager()->clip_bounds();
    auto parallel = pending->run_selected(ctx->plan, bounds, ctx->jobs);
    if (profile) {
      profile->moved    += n;
      profile->parallel += parallel;
    }
    for (auto const& ev: pending->exceptions()) {
      if (item) {
        if (is_item_slot(ev.handle.id) && pending->slot(ev.handle))
          stage_controller_->get_item_manager()->apply_clip(static_cast<int>(ev.handle.id));
        continue;
      }
      if (is_shot_slot(ev.handle.id) && pending->slot(ev.handle))
        ShotView(*this, static_cast<int>(ev.handle.id)).check_end(ev.notified);
    }
  };
  auto fallback = [&](auto index, int type, bool motion, bool body) {
    if (profile) {
      ++profile->deferred;
      if (static_cast<unsigned>(type) < profile->slow_types.size())
        ++profile->slow_types[static_cast<std::size_t>(type)];
      if (motion) ++profile->motion_fallback;
    }
    if (!body) {
      auto keep = get_object(static_cast<int>(world_.ordered(index)));
      if (keep != nullptr && !keep->is_deleted()) keep->run_frame_step();
    }
  };
  auto mark = [&](auto id, int type, bool body) {
    context().trace->mark(Trace::work, id, static_cast<std::uint64_t>(type));
    if (body)
      tap->body(
        id,
        slot_ticket(id).generation,
        {stage_body_axis(static_cast<int>(id), false), stage_body_axis(static_cast<int>(id), true)}
      );
  };
  auto position = [](auto& moving) {
    context().trace->mark(
      Trace::position,
      std::bit_cast<std::uint64_t>(moving.get_position_x()),
      std::bit_cast<std::uint64_t>(moving.get_position_y())
    );
  };
  auto events = [&] { return manager->events_enabled(); };
  if (profile) profile->passive += world_.size() - world_.count(false);
  engine::stg::ObjectKinds kinds{DxScript::OBJ_SPRITE_2D, item_code, StgStageScript::OBJ_SHOT};
  auto                     walk = [&]<bool trace>() {
    engine::stg::advance_objects<trace>(world_, *this, *batch, kinds, events, submit, fallback, mark, position);
  };
  if (tap) walk.operator()<true>();
  else walk.operator()<false>();
}

StgStageScriptObjectManager::StgStageScriptObjectManager(StgStageController* stage_controller) {
  batch  = std::make_unique<Batch>();
  device = &context();
  watch(*this);
  retire_shot.emplace([this](unsigned id) { stage_release_shot(id); });
  retire_item.emplace([this](unsigned row) { stage_release_item(row); });
  compact_bodies.emplace([this](bool all) { stage_compact_bodies(all); });
  active_step.emplace([this] { stage_work_active(); });
  body_axis.emplace([this](int id, bool y, std::optional<double> v) { return stage_body_axis(id, y, v); });
  attached.emplace([this](Entry const& obj) {
    if (auto* move = as_stg<MotionState>(obj.get()))
      move->bind_motion(batch->plans, static_cast<unsigned>(obj->get_object_id()), false);
  });

  shot_code         = StgStageScript::OBJ_SHOT;
  item_code         = StgStageScript::OBJ_ITEM;
  stage_controller_ = stage_controller;
  set_max_object(256 * 256);
  id_obj_player_ = DxScript::ID_INVALID;
}

StgStageScriptObjectManager::~StgStageScriptObjectManager() {
  for (auto& ref: shot_extras().contacts.values())
    if (ref) ref->retire();
  if (id_obj_player_ != DxScript::ID_INVALID) {
    auto obj = as_stg_shared<StgPlayerObject>(get_object(id_obj_player_));
    if (obj != nullptr) obj->clear_contents();
  }
}

auto StgStageScriptObjectManager::create_player_object() -> int {
  std::shared_ptr<StgPlayerObject> obj_player = std::make_unique<StgPlayerObject>(stage_controller_);
  id_obj_player_                              = add_object(obj_player);
  return id_obj_player_;
}

StgStageScript::StgStageScript(StgStageController* stage_controller):
  StgControlScript(stage_controller ? stage_controller->get_system_controller() : nullptr) {
  stage_controller_ = stage_controller;
  type_script_      = TYPE_STAGE;
  set_include_scope(IncludeScope::stage);
  clone_stage_ = [](DxScript& script, int id) { return static_cast<StgStageScript&>(script).clone_stage_object(id); };
  register_stg_stage_bindings(*this);
  if (!stage_controller) return;
  std::shared_ptr<StgStageInformation> info = stage_controller_->get_stage_information();
  if (!info) return;
  mt_                                   = info->get_mersenne_twister();
  script_manager_                       = stage_controller_->get_script_manager_p();
  StgStageScriptManager* script_manager = static_cast<StgStageScriptManager*>(script_manager_);
  if (script_manager) set_object_manager(script_manager->get_object_manager());
}

auto StgStageScript::delay_blend() -> int& { return stage_controller_->get_shot_manager()->delay_blend; }

auto StgStageScript::get_stg_object_manager() -> StgStageScriptObjectManager* {
  auto* scripts = static_cast<StgStageScriptManager*>(script_manager_);
  return scripts ? scripts->get_object_manager().get() : nullptr;
}

StgStageSystemScript::StgStageSystemScript(StgStageController* stage_controller): StgStageScript(stage_controller) {
  type_script_ = TYPE_SYSTEM;
  register_stg_stagesystem_constants(*this);
}

StgStageItemScript::StgStageItemScript(StgStageController* stage_controller): StgStageScript(stage_controller) {
  type_script_ = TYPE_ITEM;
  register_stg_stageitem_constants(*this);
}

StgStageShotScript::StgStageShotScript(StgStageController* stage_controller): StgStageScript(stage_controller) {
  type_script_ = TYPE_SHOT;
  register_stg_stageshot_bindings(*this);
}

StgStagePlayerScript::StgStagePlayerScript(StgStageController* stage_controller): StgStageScript(stage_controller) {
  type_script_ = TYPE_PLAYER;
  register_stg_stageplayer_bindings(*this);
}

// Synchronous leaf reads only. No player yields null; calls that can reenter must retain the player.
// Saves one retain/release per lookup. DLW P-core run CIs include zero for d38801c vs d04fb82.
auto StgStageScript::player_for_leaf() const -> StgPlayerObject* {
  return stage_controller_ ? stage_controller_->borrow_player() : nullptr;
}

auto StgStageScript::cast_motion(dx::Object* obj) noexcept -> MotionState* { return as_stg<MotionState>(obj); }

auto object_leaf(NumericBinding binding, void* owner, double const* args, engine::world::SlotGuard* guard, unsigned tag)
  -> double {
  return object_leaf_dispatch<DxScript, StgStageScript, StgStageScriptObjectManager>(binding, owner, args, guard, tag);
}
}  // namespace engine::stg::game
