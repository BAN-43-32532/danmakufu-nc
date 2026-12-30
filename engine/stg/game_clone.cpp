module dnc.engine.stg.game;
import std;

namespace engine::stg::game {
auto StgIntersectionObject::clone_hits(std::shared_ptr<StgIntersectionObject> const& receiver) -> void {
  static_cast<IntersectionState&>(*receiver) = *this;
  auto const* source                         = boxes_.find_state();
  if (!source) return;
  // require_state may relocate the sparse table. A cloned relative shape
  // must follow the new object even after the original has been removed.
  StgHitboxes copy = *source;
  for (auto& target: copy.targets) {
    auto const type = target->get_target_type();
    if (target->get_shape() == StgIntersectionTarget::SHAPE_CIRCLE) {
      auto shape = std::make_unique<StgIntersectionTarget_Circle>();
      shape->set_circle(static_cast<StgIntersectionTarget_Circle&>(*target).get_circle());
      target = std::move(shape);
    } else {
      auto shape = std::make_unique<StgIntersectionTarget_Line>();
      shape->set_line(static_cast<StgIntersectionTarget_Line&>(*target).get_line());
      target = std::move(shape);
    }
    target->set_object(receiver);
    target->set_target_type(type);
  }
  receiver->boxes_.require_state() = std::move(copy);
}

namespace {
auto copy_movement(MotionState const& source, MotionState& destination) -> void {
  destination.copy_motion(source);
  destination.process_movement = source.process_movement;
}
}  // namespace

auto StgStageScript::clone_body(int id) -> int {
  auto&      world = stage_objects();
  auto const row   = world.row_index(static_cast<unsigned>(id));
  auto&      data  = world.body_columns(static_cast<unsigned>(id));
  auto const owner = data.owner[row];
  int        result{ID_INVALID};
  if (world.is_shot_slot(static_cast<unsigned>(id))) {
    auto& shots = world.shots_;
    result      = world.insert_shot(owner, false, shots.priority[row], shots.form(row));
    if (result < 0) return ID_INVALID;
    shots.copy_row(row, world.row_index(static_cast<unsigned>(result)));
    if (world.fixed_laser.contains(id)) world.fixed_laser.insert(result);
    auto& extras    = world.shot_extras();
    auto  duplicate = [&](auto& table) {
      if (!table.find(static_cast<unsigned>(id))) return;
      auto& destination = table.get(static_cast<unsigned>(result));
      destination       = *table.find(static_cast<unsigned>(id));
    };
    duplicate(extras.styles);
    duplicate(extras.curves);
    if (auto hit = world.hit_target(id, false)) hit->clone_hits(world.hit_target(result, true));
    else duplicate(extras.records);
  } else {
    auto* manager = stage_controller_->get_item_manager();
    if (!manager || !data.flags[row].user) return ID_INVALID;
    result = world.add_item(StgItemManager::ITEM_USER, owner);
    if (result < 0) return ID_INVALID;
    world.items_.copy_row(row, world.row_index(static_cast<unsigned>(result)));
    auto& options = manager->collection_.options;
    if (auto it = options.find(id); it != options.end()) options.emplace(result, it->second);
  }
  copy_movement(*world.movement_at(id), *world.movement_at(result));
  if (auto& shader = data.shader[world.row_index(static_cast<unsigned>(result))])
    shader = std::make_unique<Shader>(*shader);
  world.set_object_active(result, data.flags[row].active);
  return result;
}

auto StgStageScript::clone_stage_object(int id) -> int {
  if (!stage_controller_ || stage_controller_->get_main_object_manager() != obj_manager_) return clone_plain(id);
  auto& world = stage_objects();
  if (world.is_body_slot(static_cast<unsigned>(id))) return clone_body(id);
  auto source = get_object(id);
  if (!source) return ID_INVALID;
  auto reject = [this](std::wstring message) {
    report_script_error(message);
    return ID_INVALID;
  };
  using Tag = dx::Object::StgTag;
  switch (source->stg_tag) {
  case Tag::player    : return reject(L"Object cannot be cloned: ObjPlayer");
  case Tag::boss_scene: return reject(L"Object cannot be cloned: ObjEnemyBossScene");
  case Tag::enemy     : {
    if (source->type_object_ == OBJ_ENEMY_BOSS) return reject(L"Object cannot be cloned: ObjEnemyBoss");
    auto&                           enemy  = static_cast<StgEnemyObject&>(*source);
    std::shared_ptr<StgEnemyObject> copy   = std::make_unique<StgEnemyObject>(stage_controller_);
    int const                       result = clone_shell(enemy, copy);
    if (result == ID_INVALID) return result;
    copy->copy_enemy(enemy);
    copy_movement(enemy, *copy);
    enemy.clone_hits(copy);
    return result;
  }
  case Tag::player_spell: {
    auto&                                 spell  = static_cast<StgPlayerSpellObject&>(*source);
    std::shared_ptr<StgPlayerSpellObject> copy   = std::make_unique<StgPlayerSpellObject>(stage_controller_);
    int const                             result = clone_shell(spell, copy);
    if (result == ID_INVALID) return result;
    copy->set_damage(spell.get_damage());
    copy->set_life(spell.get_life());
    copy->set_erase_shot(spell.is_erase_shot());
    spell.clone_hits(copy);
    return result;
  }
  case Tag::none: break;
  }
  auto const result = clone_plain(id);
  if (result == ID_INVALID) return result;
  if (auto* pattern = pattern_shot(id))
    world.patterns.insert_or_assign(
      result,
      StgStageScriptObjectManager::PatternOwner{
        .ticket = world.slot_ticket(static_cast<unsigned>(result)), .pattern = *pattern
      }
    );
  if (auto* parent = world.find_parent(id)) {
    auto& copy = world.parents[result];
    if (auto* old = world.resolve_motion(copy.target)) std::erase(old->dependents, result);
    world.clear_children(copy);
    copy       = *parent;
    copy.owner = world.motion_key(result);
    copy.children.clear();
    copy.updating = false;
    copy.target   = {};
    if (world.resolve_motion(parent->target)) ObjMoveParent_SetParentObject(result, parent->target.id);
  }
  return result;
}
}  // namespace engine::stg::game
