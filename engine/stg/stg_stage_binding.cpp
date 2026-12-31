module dnc.engine.stg.game;
import std;
import dnc.engine.simd;
import dnc.engine.core.math;
import dnc.engine.core.directory;
import dnc.engine.core.type;

namespace ranges = std::ranges;
namespace views  = std::views;

namespace engine::stg::game {
using script::common_key;

namespace {
// TypeObject is an unsigned byte in both extended engines. Only the ten
// contiguous Player through CurveLaser codes are valid here, before ShotPattern.
[[nodiscard]] constexpr auto classic_stage_type(int code) noexcept -> int {
  constexpr int player = StgStageScript::OBJ_PLAYER;
  constexpr int first  = dx::extended_stage_type(player);
  constexpr int last   = dx::extended_stage_type(StgStageScript::OBJ_CURVE_LASER);
  auto const    tag    = static_cast<std::uint8_t>(code);
  return tag >= first && tag <= last ? player + (tag - first) : -1;
}

auto shot_owner(int target) -> int {
  if (target == stage_selector(StgStageScript::TARGET_PLAYER)) return ShotView::OWNER_PLAYER;
  if (target == stage_selector(StgStageScript::TARGET_ENEMY)) return ShotView::OWNER_ENEMY;
  return ShotView::OWNER_NULL;
}

template<class T>
auto stg_make(auto&&... args) -> std::shared_ptr<T> {
  if constexpr (std::same_as<T, VirtualKey>) return std::make_unique<T>(input::Binding{args...});
  else {
    auto obj = std::make_unique<T>(std::forward<decltype(args)>(args)...);
    if constexpr (std::same_as<T, Texture>) obj->device = &context();
    return obj;
  }
}
}  // namespace

auto StgStageScript::collision_state(int id) -> stg::IntersectionState* {
  if (obj_manager_ == nullptr) return nullptr;
  auto& world = static_cast<StgStageScriptObjectManager&>(object_table());
  if (!world.is_shot_slot(static_cast<unsigned>(id)))
    return as_stg<StgIntersectionObject>(world.get_object_pointer(static_cast<unsigned>(id)));
  if (auto* hit = world.hit_target(id, false).get()) return hit;
  return world.shot_extras().records.find(static_cast<unsigned>(id));
}

namespace {
constexpr auto squared_distance(TargetPosition point, TargetPosition origin) noexcept -> std::int64_t {
  auto square = [](std::int64_t delta) noexcept {
    auto value = static_cast<std::uint64_t>(delta < 0 ? -delta : delta);
    return value * value;
  };
  auto           x     = square(static_cast<std::int64_t>(point.x) - origin.x);
  auto           y     = square(static_cast<std::int64_t>(point.y) - origin.y);
  constexpr auto limit = std::numeric_limits<std::int64_t>::max();
  if (x > limit || y > static_cast<std::uint64_t>(limit) - x) return limit;
  return static_cast<std::int64_t>(x + y);
}

// A single requested target needs one scan and no scratch list. Larger requests use the general path.
// The combined d38801c vs d04fb82 DLW P-core run CIs include zero (round 3).
// Woo keeps the first registration on ties. The extended map overwrites it.
template<bool latest = false>
constexpr auto nearest_target(std::span<IntersectionPoint const> points, TargetPosition origin) noexcept
  -> IntersectionPoint const* {
  IntersectionPoint const* best{};
  std::int64_t             distance{};
  for (auto const& point: points) {
    auto const next = squared_distance({point.x, point.y}, origin);
    if (!best || next < distance || (latest && next == distance)) {
      best     = &point;
      distance = next;
    }
  }
  return best;
}

static_assert([] {
  constexpr auto                             far = std::numeric_limits<int>::max();
  constexpr std::array<IntersectionPoint, 3> targets{
    {{0, far, far}, {1, 4, 3}, {2, 3, 4}}
  };
  return !nearest_target({}, {})
      && nearest_target(targets, {})->id == 1
      && nearest_target<true>(targets, {})->id == 2
      && nearest_target(targets, {-far, -far})->id == 0;
}());
}  // namespace

auto target_distance(TargetPosition point, TargetPosition origin) noexcept -> std::int64_t {
  return squared_distance(point, origin);
}

auto StgStageScript::create_normal_shot(StgStageScript* script, double const* args) -> int {
  using ShotView = ShotViewType;
  if (!script || !args || !script->stage_controller_ || script->obj_manager_ == nullptr) return ID_INVALID;
  StgStageController* stage_controller = script->stage_controller_;

  auto* shots = stage_controller->get_shot_manager();
  if (!shots) return ID_INVALID;
  auto&    world = static_cast<StgStageScriptObjectManager&>(script->object_table());
  int      id    = world.add_normal(script->get_script_id());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    shots->add_shot(obj);
    double pos_x      = args[0];
    double pos_y      = args[1];
    double speed      = args[2];
    double angle      = args[3];
    int    id_shot    = number<int>(args[4]);
    int    delay      = number<int>(args[5]);
    int    type_owner = script->get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj.motion()->set_speed_value(speed);
    obj.motion()->set_direction_angle(angle);
    obj->set_shot_data_id(id_shot);
    obj->set_owner_type(type_owner);
    obj->set_delay(delay);
  }

  return id;
}

auto StgStageScript::create_item(ItemRequest request) -> int {
  auto [custom, type, x, y, score, target] = request;
  if (!typed_stage()) {
    x = number<int>(x);
    y = number<int>(y);
    if (target) {
      target->x = number<int>(target->x);
      target->y = number<int>(target->y);
    }
  }
  if (!stage_controller_) return ID_INVALID;
  if (!check_run_in_main_thread()) return ID_INVALID;
  auto* items = stage_controller_->get_item_manager();
  if (!items) return ID_INVALID;
  auto id = items->spawn_item(custom ? StgItemManager::ITEM_USER : type, get_script_id());
  if (id != ID_INVALID) {
    auto objects = stage_controller_->get_main_object_manager();
    if (objects == nullptr) return ID_INVALID;
    auto* mover = objects->movement_at(id);
    if (!mover) return ID_INVALID;
    if (!mover->get_pattern()) return ID_INVALID;
    mover->set_position_x(x);
    mover->set_position_y(y);
    objects->items_.score[objects->row_index(static_cast<unsigned>(id))] = score;
    mover->get_pattern()->set_to_position(target.value_or(Position{x, y - 128.}));
    if (custom) {
      items->set_image_ref({id, type});
      mover = objects->movement_at(id);
      if (!mover || !mover->get_pattern()) return ID_INVALID;
      mover->get_pattern()->set_item_move_type(StgMovePattern::MOVE_TOPOSITION_A);
    }
  }
  return id;
}

auto StgStageScript::Func_SaveCommonDataAreaToReplayFile(std::string const& name) -> bool {
  if (!stage_controller_) return false;
  auto const& stage  = stage_controller_->get_stage_information();
  auto*       common = get_common_data_manager();
  if (!stage || !common) return false;
  if (stage->is_replay()) {
    report_script_error(
      typed_script() ? L"This function can only be called outside of replays."
                     : L"call only in normal play (not replay)"
    );
    return false;
  }
  auto const area   = common_key(script::to_script_text(name));
  auto       source = common->get_data(area);
  auto       record = stage->get_replay_data();
  if (!source || !record) return false;
  record->set_common_data(area, source.get());
  return true;
}

auto StgStageScript::Func_LoadCommonDataAreaFromReplayFile(std::string const& name) -> bool {
  if (!stage_controller_) return false;
  auto const& stage  = stage_controller_->get_stage_information();
  auto*       common = get_common_data_manager();
  if (!stage || !common) return false;
  if (!stage->is_replay()) {
    report_script_error(typed_script() ? L"This function can only be called during replays." : L"call only in replay");
    return false;
  }
  auto record = stage->get_replay_data();
  if (!record) return false;
  auto const area = common_key(script::to_script_text(name));
  common->set_data(area, record->get_common_data(area));
  return true;
}

auto StgStageScript::Func_GetMainStgScriptPath() -> std::string {
  if (!stage_controller_) return {};
  auto const stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  std::shared_ptr<ScriptInformation const> info_main = stage_info->get_main_script_information();
  if (info_main == nullptr) return {};

  std::string path = info_main->get_script_path();
  path             = PathProperty::get_unique(path);

  return path;
}

auto StgStageScript::Func_GetMainStgScriptDirectory() -> std::string {
  if (!stage_controller_) return {};
  auto const stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  std::shared_ptr<ScriptInformation const> info_main = stage_info->get_main_script_information();
  if (info_main == nullptr) return {};

  std::string path = info_main->get_script_path();
  path             = PathProperty::get_unique(path);

  std::string dir = PathProperty::get_file_directory(path);

  return dir;
}

auto StgStageScript::Func_SetStgFrame(SetStgFrameArgs params) -> void {
  auto& [left, top, right, bottom, min, max] = params;
  if (!stage_controller_) return;
  RECT rect{};
  rect.left   = number<int>(left);
  rect.top    = number<int>(top);
  rect.right  = number<int>(right);
  rect.bottom = number<int>(bottom);

  auto const& stage_details = stage_controller_->get_stage_information();
  if (stage_details == nullptr) return;
  stage_details->set_stg_frame_rect(rect);
  stage_details->set_stg_frame_min_priority(min);
  stage_details->set_stg_frame_max_priority(max);
}

auto StgStageScript::valid_priority(int priority) -> bool {
  if (priority < 0 || obj_manager_ == nullptr) return false;
  return priority < obj_manager_->get_render_bucket_capacity();
}

auto StgStageScript::Func_SetItemRenderPriorityI(int pri) -> void {
  if (!stage_controller_) return;
  auto const& info = stage_controller_->get_stage_information();
  if (info == nullptr) return;

  if (valid_priority(pri)) info->set_item_object_priority(pri);
}

auto StgStageScript::Func_SetShotRenderPriorityI(int pri) -> void {
  if (!stage_controller_) return;
  auto const& info = stage_controller_->get_stage_information();
  if (info == nullptr) return;

  if (valid_priority(pri)) info->set_shot_object_priority(pri);
}

auto StgStageScript::Func_GetStgFrameRenderPriorityMinI() -> int {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  int res = stage_info->get_stg_frame_min_priority();
  return res;
}

auto StgStageScript::Func_GetStgFrameRenderPriorityMaxI() -> int {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  int res = stage_info->get_stg_frame_max_priority();
  return res;
}

auto StgStageScript::Func_GetItemRenderPriorityI() -> int {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  int res = stage_info->get_item_object_priority();
  return res;
}

auto StgStageScript::Func_GetShotRenderPriorityI() -> int {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  int res = stage_info->get_shot_object_priority();
  return res;
}

auto StgStageScript::Func_GetPlayerRenderPriorityI() -> ScriptValue {
  if (!obj_manager_) return {};
  auto* player = stage_controller_ ? stage_controller_->borrow_player() : nullptr;
  if (typed_stage()) return ScriptValue::integer(player ? player->get_render_priority_i() : 30);
  auto objects = get_stg_object_manager();
  if (!objects) return {};
  auto* obj = as_stg<StgPlayerObject>(get_object_pointer(objects->get_player_object_id()));
  return create_real_value(obj ? obj->get_render_priority() * (objects->get_render_bucket_capacity() - 1) : 30.);
}

auto StgStageScript::Func_GetCameraFocusPermitPriorityI() -> int {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  int res = stage_info->get_camera_focus_permit_priority();
  return res;
}

auto StgStageScript::Func_CloseStgScene() -> void {
  if (!stage_controller_) return;

  auto const& info = stage_controller_->get_stage_information();
  if (info == nullptr) return;
  info->set_end();
}

auto StgStageScript::Func_GetReplayFps() -> double {
  if (!stage_controller_) return {};
  auto const& info_stage = stage_controller_->get_stage_information();
  if (info_stage == nullptr) return {};

  int fps = 0;
  if (info_stage->is_replay()) {
    std::shared_ptr<ReplayInformation::StageData> replay_stage_data = info_stage->get_replay_data();
    int                                           frame             = info_stage->get_current_frame();
    if (replay_stage_data) fps = number<int>(replay_stage_data->get_frame_per_second(frame));
  }

  return number<double>(fps);
}

auto StgStageScript::Func_GetPlayerObjectID() -> int {
  auto* object_manager = get_stg_object_manager();
  if (object_manager == nullptr) return {};
  int res = object_manager->get_player_object_id();
  return res;
}

auto StgStageScript::Func_SetPlayerSpeed(SetPlayerSpeedArgs params) -> void {
  auto& [speed_fast, speed_slow] = params;
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_fast_speed(speed_fast);
  obj->set_slow_speed(speed_slow);
}

auto StgStageScript::Func_SetPlayerClip(SetPlayerClipArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [left, top, right, bottom] = params;
  auto* object_manager             = get_stg_object_manager();
  if (object_manager == nullptr) return;
  int id_obj_player = object_manager->get_player_object_id();

  StgPlayerObject* obj = as_stg<StgPlayerObject>(get_object_pointer(id_obj_player));
  if (obj == nullptr) return;

  RECT rect{};
  rect.left   = number<int>(left);
  rect.top    = number<int>(top);
  rect.right  = number<int>(right);
  rect.bottom = number<int>(bottom);
  obj->set_clip(rect);
}

auto StgStageScript::Func_SetPlayerLife(double life) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_life(life);
}

auto StgStageScript::Func_SetPlayerSpell(double spell) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_spell(spell);
}

auto StgStageScript::Func_SetPlayerPower(double power) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_power(power);
}

auto StgStageScript::Func_SetPlayerInvincibilityFrame(int invi) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_invincibility_frame(invi);
}

auto StgStageScript::Func_SetPlayerDownStateFrame(int frame) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_down_state_frame(frame);
}

auto StgStageScript::Func_SetPlayerRebirthFrame(int frame) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_rebirth_frame(frame);
  obj->set_rebirth_frame_max(frame);
}

auto StgStageScript::Func_SetPlayerRebirthLossFrame(int frame) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_rebirth_loss_frame(frame);
}

auto StgStageScript::Func_SetPlayerAutoItemCollectLine(int pos_y) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_auto_item_collect_y(pos_y);
}

auto StgStageScript::Func_SetForbidPlayerShot(bool forbidden) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_forbid_shot(forbidden);
}

auto StgStageScript::Func_SetForbidPlayerSpell(bool forbidden) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_forbid_spell(forbidden);
}

auto StgStageScript::Func_GetPlayerX() -> double {
  if (!stage_controller_) return {};
  auto*  obj = stage_controller_->borrow_player();
  double res = obj != nullptr ? obj->x_value() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerY() -> double {
  if (!stage_controller_) return {};
  auto*  obj = stage_controller_->borrow_player();
  double res = obj != nullptr ? obj->y_value() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerState() -> int {
  if (!stage_controller_) return {};
  auto* obj = stage_controller_->borrow_player();
  int   res = obj != nullptr ? obj->get_state() : StgPlayerObject::STATE_END;
  return res;
}

auto StgStageScript::Func_GetPlayerSpeed() -> std::vector<double> {
  auto* obj = stage_controller_ ? stage_controller_->borrow_player() : nullptr;
  if (!obj) return {0., 0.};

  std::vector<double> list_value;
  list_value.push_back(obj->get_fast_speed());
  list_value.push_back(obj->get_slow_speed());

  return list_value;
}

auto StgStageScript::Func_GetPlayerClip() -> std::vector<double> {
  auto* obj = stage_controller_ ? stage_controller_->borrow_player() : nullptr;
  if (!obj) return {0., 0., 0., 0.};

  RECT                clip = obj->get_clip();
  std::vector<double> list_value;
  list_value.push_back(clip.left);
  list_value.push_back(clip.top);
  list_value.push_back(clip.right);
  list_value.push_back(clip.bottom);

  return list_value;
}

auto StgStageScript::Func_GetPlayerLife() -> double {
  if (!stage_controller_) return {};
  auto*  obj = stage_controller_->borrow_player();
  double res = obj != nullptr ? obj->get_life() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerSpell() -> double {
  if (!stage_controller_) return {};
  auto*  obj = stage_controller_->borrow_player();
  double res = obj != nullptr ? obj->get_spell() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerPower() -> double {
  if (!stage_controller_) return {};
  auto*  obj = stage_controller_->borrow_player();
  double res = obj != nullptr ? obj->get_power() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerInvincibilityFrame() -> int {
  if (!stage_controller_) return {};
  auto* obj = stage_controller_->borrow_player();
  int   res = obj != nullptr ? obj->get_invincibility_frame() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerDownStateFrame() -> int {
  if (!stage_controller_) return {};
  auto* obj = stage_controller_->borrow_player();
  int   res = obj != nullptr ? obj->get_down_state_frame() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerRebirthFrame() -> int {
  if (!stage_controller_) return {};
  auto* obj = stage_controller_->borrow_player();
  int   res = obj != nullptr ? obj->get_rebirth_frame() : 0;
  return res;
}

auto StgStageScript::Func_GetAngleToPlayer(int id) -> double {
  if (obj_manager_ == nullptr) return {};
  if (!stage_controller_) return {};
  auto* obj_player = stage_controller_->borrow_player();
  if (obj_player == nullptr) return -1.0;
  double px = obj_player->get_position_x();
  double py = obj_player->get_position_y();

  math::Vec3 pos;
  if (!object_table().object_position(id, pos)) return typed_stage() ? 0. : -1.;
  double tx = pos.x;
  double ty = pos.y;

  double angle = ::engine::math::atan2(py - ty, px - tx) * 180 / std::numbers::pi;
  return number<double>(angle);
}

auto StgStageScript::Func_IsPermitPlayerShot() -> bool {
  if (!stage_controller_) return {};
  auto* obj = stage_controller_->borrow_player();
  bool  res = obj != nullptr ? obj->is_permit_shot() : false;
  return res;
}

auto StgStageScript::Func_IsPermitPlayerSpell() -> bool {
  if (!stage_controller_) return {};
  auto* obj = stage_controller_->borrow_player();
  bool  res = obj != nullptr ? obj->is_permit_spell() : false;
  return res;
}

auto StgStageScript::Func_IsPlayerLastSpellWait() -> bool {
  if (!stage_controller_) return {};
  auto* obj = stage_controller_->borrow_player();
  bool  res = obj != nullptr ? obj->is_wait_last_spell() : false;
  return res;
}

auto StgStageScript::Func_IsPlayerSpellActive() -> bool {
  auto* player = stage_controller_ ? stage_controller_->borrow_player() : nullptr;
  auto* spell  = player ? player->get_spell_manage_object() : nullptr;
  return spell && !spell->is_deleted();
}

auto StgStageScript::Func_GetPlayerScriptID() -> std::int64_t {
  if (!stage_controller_) return {};
  StgStageScriptManager* script_manager = stage_controller_->get_script_manager_p();
  if (!script_manager) return {};

  std::int64_t res = script_manager->get_player_script_id();
  return res;
}

auto StgStageScript::Func_GetEnemyBossSceneObjectID() -> int {
  if (!stage_controller_) return {};
  StgEnemyManager* enemy_manager = stage_controller_->get_enemy_manager();
  if (!enemy_manager) return {};

  int                                      res = ID_INVALID;
  std::shared_ptr<StgEnemyBossSceneObject> obj = enemy_manager->get_boss_scene_object();
  if (obj != nullptr && !obj->is_deleted()) res = obj->get_object_id();

  return res;
}

auto StgStageScript::typed_stage() const -> bool {
  if (machine_) return machine_->get_engine()->dialect_profile().semantics.typed_int64;
  auto const& profile = context().client.dialect;
  return profile && profile->semantics.typed_int64;
}

auto StgStageScript::early_ph3sx_patterns() const -> bool {
  if (machine_ && machine_->get_engine()->dialect_profile().semantics.early_ph3sx_pattern_args) return true;
  auto const& client{context().client};
  return client.dialect && client.dialect->semantics.early_ph3sx_pattern_args;
}

auto StgStageScript::object_ids(std::span<int const> ids) -> ScriptValue {
  if (!typed_stage()) return create_real_array_value(ids | ranges::to<std::vector<double>>());
  auto* types  = get_default_script_type_manager();
  auto* type   = types->get_array_type(types->get_int_type());
  auto  result = ScriptValue::from_cell(script::Value::sequence(type));
  for (auto id: ids) result.append(type, ScriptValue::integer(id));
  return result;
}

auto StgStageScript::Func_GetEnemyBossObjectID() -> ScriptValue {
  if (!stage_controller_) return {};
  StgEnemyManager* enemy_manager = stage_controller_->get_enemy_manager();
  if (!enemy_manager) return {};
  std::shared_ptr<StgEnemyBossSceneObject> scene = enemy_manager->get_boss_scene_object();

  std::vector<int> list_ld;
  if (scene != nullptr) {
    auto* data = scene->get_active_data();
    if (data != nullptr) {
      auto const& list_enemy = data->get_enemy_object_list();
      list_ld.reserve(list_enemy.size());
      for (int i_enemy = 0; std::cmp_less(i_enemy, list_enemy.size()); i_enemy++) {
        auto const& obj = list_enemy[static_cast<std::size_t>(i_enemy)];
        if (obj->is_deleted()) continue;
        int id = obj->get_object_id();
        list_ld.push_back(id);
      }
    }
  }

  return object_ids(list_ld);
}

auto StgStageScript::Func_GetAllEnemyID() -> ScriptValue {
  if (!stage_controller_) return {};
  StgEnemyManager* enemy_manager = stage_controller_->get_enemy_manager();
  if (!enemy_manager) return {};

  auto& list_enemy = enemy_manager->get_enemy_list();

  std::vector<int> list_ld;
  auto             itr = list_enemy.begin();
  for (; itr != list_enemy.end(); itr++) {
    auto const& obj = (*itr);
    if (obj->is_deleted()) continue;
    int id = obj->get_object_id();
    list_ld.push_back(id);
  }

  return object_ids(list_ld);
}

auto StgStageScript::Func_GetIntersectionRegistedEnemyID() -> ScriptValue {
  if (!stage_controller_) return {};
  StgIntersectionManager* hit_manager = stage_controller_->get_intersection_manager();
  if (hit_manager == nullptr) return {};

  std::vector<int> list_ld;
  auto const*      list_point = hit_manager->get_all_enemy_target_point(false);
  list_ld.reserve(list_point->size());
  for (std::size_t i_point = 0; std::cmp_less(i_point, list_point->size()); i_point++) {
    auto const& target = list_point->at(i_point);
    int         id     = target.get_object_id();
    list_ld.push_back(id);
  }

  return object_ids(list_ld);
}

auto StgStageScript::Func_GetAllEnemyIntersectionPosition() -> ScriptValue {
  if (!stage_controller_) return {};
  StgIntersectionManager* hit_manager = stage_controller_->get_intersection_manager();
  if (hit_manager == nullptr) return {};

  auto const&              points = *hit_manager->get_all_enemy_target_point();
  std::vector<ScriptValue> positions;
  positions.reserve(points.size());
  for (auto const& point: points)
    positions.push_back(
      create_real_array_value(std::array{static_cast<double>(point.x), static_cast<double>(point.y)})
    );
  return create_value_array_value(positions);
}

auto StgStageScript::Func_GetEnemyIntersectionPosition(GetEnemyIntersectionPositionArgs params) -> ScriptValue {
  auto& [x, y, count_res] = params;
  if (!stage_controller_) return {};
  StgIntersectionManager* intersection_manager_ref = stage_controller_->get_intersection_manager();
  if (intersection_manager_ref == nullptr) return {};

  if (count_res == 1) {
    auto const&          points = *intersection_manager_ref->get_all_enemy_target_point();
    TargetPosition const origin{number<int>(x), number<int>(y)};
    auto const* nearest = typed_stage() ? nearest_target<true>(points, origin) : nearest_target(points, origin);
    std::vector<ScriptValue> result;
    if (nearest)
      result.push_back(
        create_real_array_value(std::array{static_cast<double>(nearest->x), static_cast<double>(nearest->y)})
      );
    return create_value_array_value(result);
  }
  if (typed_stage()) {
    std::vector<ScriptValue> result;
    if (count_res <= 0) return create_value_array_value(result);
    std::map<std::int64_t, POINT> points;
    auto const                    px = number<int>(x), py = number<int>(y);
    for (auto const& target: *intersection_manager_ref->get_all_enemy_target_point()) {
      auto const distance = target_distance({target.x, target.y}, {px, py});
      points[distance]    = {target.x, target.y};
    }
    result.reserve(ranges::min(points.size(), static_cast<std::size_t>(count_res)));
    for (auto const& pos: points | views::values | views::take(count_res))
      result.push_back(create_real_array_value(std::array{static_cast<double>(pos.x), static_cast<double>(pos.y)}));
    return create_value_array_value(result);
  }

  struct SortDistance {
    static auto Sort(int pos_x, int pos_y, std::vector<std::int64_t>& list_dist, std::vector<POINT>& list_res)
      -> std::vector<POINT> {
      if (list_dist.size() < 2) return list_res;
      ranges::sort(list_dist);
      std::vector<POINT>        list_res_copy  = list_res;
      std::vector<std::int64_t> list_dist_copy = list_dist;

      for (int i_res = 0; std::cmp_less(i_res, list_res_copy.size()); i_res++) {
        POINT&       pos  = list_res_copy[static_cast<std::size_t>(i_res)];
        std::int64_t dist = target_distance({pos.x, pos.y}, {pos_x, pos_y});
        for (int i_dist = 0; std::cmp_less(i_dist, list_dist_copy.size()); i_dist++) {
          if (dist == list_dist_copy[static_cast<std::size_t>(i_dist)]) {
            list_res[static_cast<std::size_t>(i_dist)]       = pos;
            list_dist_copy[static_cast<std::size_t>(i_dist)] = -1;
            break;
          }
        }
      }

      return list_res;
    }
  };

  int pos_x = number<int>(x);
  int pos_y = number<int>(y);

  auto const*               list_point = intersection_manager_ref->get_all_enemy_target_point();
  std::vector<POINT>        list_res;
  std::vector<std::int64_t> list_dist;
  if (count_res > 0) {
    auto const cap = ranges::min(list_point->size(), static_cast<std::size_t>(count_res));
    list_res.reserve(cap + 1);
    list_dist.reserve(cap + 1);
  }
  std::size_t i_point = 0;
  for (i_point = 0; std::cmp_less(i_point, list_point->size()) && count_res > 0; i_point++) {
    auto const& target = list_point->at(i_point);
    POINT       pos{target.x, target.y};
    if (std::cmp_less(list_res.size(), count_res)) {
      list_res.push_back(pos);
      list_dist.push_back(target_distance({pos.x, pos.y}, {pos_x, pos_y}));

      if (std::cmp_equal(list_res.size(), count_res) && count_res > 1) {
        list_res = SortDistance::Sort(pos_x, pos_y, list_dist, list_res);
      }
    } else {
      std::int64_t dist  = target_distance({pos.x, pos.y}, {pos_x, pos_y});
      std::int64_t worst = list_dist.back();
      if (dist >= worst) continue;

      for (int i_dist = 0; std::cmp_less(i_dist, list_dist.size()); i_dist++) {
        if (dist < list_dist[static_cast<std::size_t>(i_dist)]) {
          list_res.insert(list_res.begin() + i_dist, pos);
          list_res.pop_back();
          list_dist.insert(list_dist.begin() + i_dist, dist);
          list_dist.pop_back();
        }
      }
    }
  }

  std::vector<ScriptValue> list_v;
  if (list_res.size() > 1) list_res = SortDistance::Sort(pos_x, pos_y, list_dist, list_res);
  list_v.reserve(list_res.size());
  for (i_point = 0; std::cmp_less(i_point, list_res.size()); i_point++) {
    auto const& pos = list_res[i_point];
    list_v.push_back(create_real_array_value(std::array{static_cast<double>(pos.x), static_cast<double>(pos.y)}));
  }
  return create_value_array_value(list_v);
}

auto StgStageScript::Func_GetEnemyIntersectionPositionByIdA1(int id) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  if (!stage_controller_) return {};

  StgEnemyObject* obj = as_stg<StgEnemyObject>(get_object_pointer(id));

  std::vector<ScriptValue> list_v;
  if (obj != nullptr) {
    std::map<std::int64_t, POINT> map_pos;
    int                           enemy_x = number<int>(obj->get_position_x());
    int                           enemy_y = number<int>(obj->get_position_y());

    StgIntersectionManager* hit_manager = stage_controller_->get_intersection_manager();
    if (hit_manager == nullptr) return {};
    auto const* list_point = hit_manager->get_all_enemy_target_point();
    for (std::size_t i_point = 0; std::cmp_less(i_point, list_point->size()); i_point++) {
      auto const& target = list_point->at(i_point);
      if (target.get_object_id() != id) continue;

      POINT        pos{target.x, target.y};
      std::int64_t dist = target_distance({pos.x, pos.y}, {enemy_x, enemy_y});
      map_pos[dist]     = pos;
    }

    list_v.reserve(map_pos.size());
    for (auto const& pos: map_pos | views::values)
      list_v.push_back(create_real_array_value(std::array{static_cast<double>(pos.x), static_cast<double>(pos.y)}));
  }

  return create_value_array_value(list_v);
}

auto StgStageScript::Func_GetEnemyIntersectionPositionByIdA2(GetEnemyIntersectionPositionByIdA2Args params)
  -> ScriptValue {
  auto& [id, t_x, t_y] = params;
  if (!stage_controller_) return {};

  StgEnemyObject* obj = as_stg<StgEnemyObject>(get_object_pointer(id));

  std::vector<ScriptValue> list_v;
  if (obj != nullptr) {
    std::map<std::int64_t, POINT> map_pos;

    StgIntersectionManager* hit_manager = stage_controller_->get_intersection_manager();
    if (hit_manager == nullptr) return {};
    auto const* list_point = hit_manager->get_all_enemy_target_point();
    for (std::size_t i_point = 0; std::cmp_less(i_point, list_point->size()); i_point++) {
      auto const& target = list_point->at(i_point);
      if (target.get_object_id() != id) continue;

      POINT        pos{target.x, target.y};
      std::int64_t dist = target_distance({pos.x, pos.y}, {t_x, t_y});
      map_pos[dist]     = pos;
    }

    list_v.reserve(map_pos.size());
    for (auto const& pos: map_pos | views::values)
      list_v.push_back(create_real_array_value(std::array{static_cast<double>(pos.x), static_cast<double>(pos.y)}));
  }

  return create_value_array_value(list_v);
}

auto StgStageScript::Func_LoadEnemyShotData(std::string path) -> bool {
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};

  path = PathProperty::get_unique(path);

  bool res = shot_manager->load_enemy_shot_data(path);

  return res;
}

auto StgStageScript::Func_ReloadEnemyShotData(std::string path) -> bool {
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};

  path = PathProperty::get_unique(path);

  bool res = shot_manager->load_enemy_shot_data(path, true);

  return res;
}

namespace {
auto deletion_type(int type) -> int {
  switch (type) {
  case StgStageScript::TYPE_ALL  : return StgShotManager::DEL_TYPE_ALL;
  case StgStageScript::TYPE_SHOT : return StgShotManager::DEL_TYPE_SHOT;
  case StgStageScript::TYPE_CHILD: return StgShotManager::DEL_TYPE_CHILD;
  default                        : return type;
  }
}

auto deletion_action(int action) -> int {
  switch (action) {
  case StgStageScript::TYPE_IMMEDIATE: return StgShotManager::TO_TYPE_IMMEDIATE;
  case StgStageScript::TYPE_FADE     : return StgShotManager::TO_TYPE_FADE;
  case StgStageScript::TYPE_ITEM     : return StgShotManager::TO_TYPE_ITEM;
  default                            : return action;
  }
}

auto clear_shots(StgStageController* stage, StgShotManager::AreaRequest request) -> ScriptValue {
  auto*      manager = stage ? stage->get_shot_manager() : nullptr;
  auto const count   = manager ? manager->delete_in_circle(request) : 0;
  return request.count ? ScriptValue::integer(count) : ScriptValue{};
}
}  // namespace

auto StgStageScript::Func_DeleteShotAll(DeleteShotAllArgs params) -> ScriptValue {
  return clear_shots(
    stage_controller_,
    {.type      = deletion_type(params.type_del),
     .action    = deletion_action(params.type_to),
     .owner     = ShotView::OWNER_ENEMY,
     .radius    = 256 * 256,
     .unbounded = typed_stage(),
     .count     = script::matches(profile_.enabled, script::Dialect::zlabel)}
  );
}

auto StgStageScript::Func_DeleteShotInCircle(DeleteShotInCircleArgs params) -> ScriptValue {
  return clear_shots(
    stage_controller_,
    {.type   = deletion_type(params.type_del),
     .action = deletion_action(params.type_to),
     .owner  = ShotView::OWNER_ENEMY,
     .cx     = params.pos_x,
     .cy     = params.pos_y,
     .radius = typed_stage() ? number<int>(params.radius) : params.radius,
     .count  = script::matches(profile_.enabled, script::Dialect::zlabel)}
  );
}

auto StgStageScript::Func_CreateShotA1(CreateShotA1Args params) -> int {
  auto& [x, y, speed, angle, shot, delay] = params;

  auto const args = std::to_array<double>({x, y, speed, angle, shot, delay});
  return create_normal_shot(this, args.data());
}

auto StgStageScript::Func_CreateShotA2(CreateShotA2Args params) -> int {
  if (obj_manager_ == nullptr) return {};
  auto& [pos_x, pos_y, speed, angle, accele, speed_limit_value, id_shot, delay] = params;
  using ShotView                                                                = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.add_normal(get_script_id());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->add_shot(obj);
    int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj.motion()->set_speed_value(speed);
    obj.motion()->set_direction_angle(angle);
    obj->set_shot_data_id(id_shot);
    obj->set_owner_type(type_owner);
    obj->set_delay(delay);

    auto* obj_move = obj.motion();
    auto* pattern  = obj_move->get_pattern();
    pattern->set_acceleration(accele);
    pattern->set_max_speed(speed_limit_value);
  }

  return id;
}

auto StgStageScript::Func_CreateShotOA1(CreateShotOA1Args params) -> int {
  if (obj_manager_ == nullptr) return {};
  auto& [t_id, speed, angle, id_shot, delay] = params;
  using ShotView                             = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  math::Vec3 target;
  if (!object_table().object_position(t_id, target)) return ID_INVALID;

  double pos_x = target.x;
  double pos_y = target.y;

  auto&    world = stage_objects();
  int      id    = world.add_normal(get_script_id());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->add_shot(obj);
    int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj.motion()->set_speed_value(speed);
    obj.motion()->set_direction_angle(angle);
    obj->set_shot_data_id(id_shot);
    obj->set_owner_type(type_owner);
    obj->set_delay(delay);
  }

  return id;
}

auto StgStageScript::Func_CreateShotB1(CreateShotB1Args params) -> int {
  if (obj_manager_ == nullptr) return {};
  auto& [pos_x, pos_y, speed_x, speed_y, id_shot, delay] = params;
  using ShotView                                         = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.add_normal(get_script_id());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->add_shot(obj);
    int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj->set_shot_data_id(id_shot);
    obj->set_owner_type(type_owner);
    obj->set_delay(delay);

    StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
    pattern.set_speed_x(speed_x);
    pattern.set_speed_y(speed_y);
    obj.motion()->set_pattern(pattern);
  }

  return id;
}

auto StgStageScript::Func_CreateShotB2(CreateShotB2Args params) -> int {
  if (obj_manager_ == nullptr) return {};
  auto& [pos_x, pos_y, speed_x, speed_y, accel_x, accel_y, max_speed_x, max_speed_y, id_shot, delay] = params;
  using ShotView                                                                                     = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.add_normal(get_script_id());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->add_shot(obj);
    int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj->set_shot_data_id(id_shot);
    obj->set_owner_type(type_owner);
    obj->set_delay(delay);

    StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
    pattern.set_speed_x(speed_x);
    pattern.set_speed_y(speed_y);
    pattern.set_acceleration_x(accel_x);
    pattern.set_acceleration_y(accel_y);
    pattern.set_max_speed_x(max_speed_x);
    pattern.set_max_speed_y(max_speed_y);
    obj.motion()->set_pattern(pattern);
  }

  return id;
}

auto StgStageScript::Func_CreateShotOB1(CreateShotOB1Args params) -> int {
  if (obj_manager_ == nullptr) return {};
  auto& [t_id, speed_x, speed_y, id_shot, delay] = params;
  using ShotView                                 = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  math::Vec3 target;
  if (!object_table().object_position(t_id, target)) return ID_INVALID;

  double pos_x = target.x;
  double pos_y = target.y;

  auto&    world = stage_objects();
  int      id    = world.add_normal(get_script_id());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->add_shot(obj);
    int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj->set_shot_data_id(id_shot);
    obj->set_owner_type(type_owner);
    obj->set_delay(delay);

    StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
    pattern.set_speed_x(speed_x);
    pattern.set_speed_y(speed_y);
    obj.motion()->set_pattern(pattern);
  }

  return id;
}

auto StgStageScript::Func_CreateLooseLaserA1(CreateLooseLaserA1Args params) -> int {
  if (obj_manager_ == nullptr) return {};
  auto& [pos_x, pos_y, speed, angle, length, width, id_shot, delay] = params;
  using ShotView                                                    = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.add_normal(get_script_id(), true, ShotView::Beam::loose);
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->add_shot(obj);
    int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj.motion()->set_speed_value(speed);
    obj.motion()->set_direction_angle(angle);
    obj.data.lasers.set_length(obj.slot(), length);
    obj.data.lasers.set_width(obj.slot(), typed_stage() ? ranges::max(width, 0) : width);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);
    obj->set_owner_type(type_owner);
  }

  return id;
}

auto StgStageScript::Func_CreateStraightLaserA1(CreateStraightLaserA1Args params) -> int {
  if (obj_manager_ == nullptr) return {};
  auto& [pos_x, pos_y, angle, length, width, delete_frame, id_shot, delay] = params;
  using ShotView                                                           = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.add_normal(get_script_id(), true, ShotView::Beam::straight);
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->add_shot(obj);
    int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj.data.lasers.direction[obj.slot()] = angle;
    obj.data.lasers.set_length(obj.slot(), length);
    obj.data.lasers.set_width(obj.slot(), typed_stage() ? ranges::max(width, 0) : width);
    obj->set_auto_delete_frame(delete_frame);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);
    obj->set_owner_type(type_owner);
  }
  return id;
}

auto StgStageScript::Func_CreateCurveLaserA1(CreateCurveLaserA1Args params) -> int {
  if (obj_manager_ == nullptr) return {};
  auto& [pos_x, pos_y, speed, angle, length, width, id_shot, delay] = params;
  using ShotView                                                    = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.add_normal(get_script_id(), true, ShotView::Beam::curve);
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->add_shot(obj);
    int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj.motion()->set_speed_value(speed);
    obj.motion()->set_direction_angle(angle);
    obj.data.lasers.set_length(obj.slot(), length);
    obj.data.lasers.set_width(obj.slot(), typed_stage() ? ranges::max(width, 0) : width);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);
    obj->set_owner_type(type_owner);
  }

  return id;
}

auto StgStageScript::Func_StgStraightLaserA1(StgStraightLaserA1Args params) -> double {
  auto& [pos_x, pos_y, angle, length, width, delete_frame, id_shot, delay] = params;
  return Func_CreateStraightLaserA1({pos_x, pos_y, angle, length, width, delete_frame, id_shot, delay});
}

auto StgStageScript::Func_SetShotIntersectionCircle(SetShotIntersectionCircleArgs params) -> void {
  auto& [px, py, radius] = params;
  if (!stage_controller_) return;
  int type_target =
    get_script_type() == TYPE_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT : StgIntersectionTarget::TYPE_ENEMY_SHOT;

  auto* const manager = stage_controller_->get_intersection_manager();
  if (!manager) return;
  manager->add_target(
    collision::Circle{static_cast<double>(px), static_cast<double>(py), static_cast<double>(radius)},
    {0, 0, collision::OwnerKind::detached, static_cast<collision::TargetType>(type_target)}
  );
}

auto StgStageScript::Func_SetShotIntersectionLine(SetShotIntersectionLineArgs params) -> void {
  auto& [px1, py1, px2, py2, width] = params;
  if (!stage_controller_) return;
  int type_target =
    get_script_type() == TYPE_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT : StgIntersectionTarget::TYPE_ENEMY_SHOT;

  auto* const manager = stage_controller_->get_intersection_manager();
  if (!manager) return;
  manager->add_target(
    collision::Segment(
      {static_cast<double>(px1), static_cast<double>(py1)},
      {static_cast<double>(px2), static_cast<double>(py2)},
      static_cast<double>(width)
    ),
    {0, 0, collision::OwnerKind::detached, static_cast<collision::TargetType>(type_target)}
  );
}

auto StgStageScript::Func_GetShotIdInCircleA1(GetShotIdInCircleA1Args params) -> ScriptValue {
  auto& [px, py, radius] = params;
  using ShotView         = ShotViewType;
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};
  int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_ENEMY : ShotView::OWNER_PLAYER;

  std::vector<int> list_id = shot_manager->get_shot_id_in_circle(type_owner, px, py, radius);
  return object_ids(list_id);
}

auto StgStageScript::Func_GetShotIdInCircleA2(GetShotIdInCircleA2Args params) -> ScriptValue {
  auto& [px, py, radius, target] = params;
  using ShotView                 = ShotViewType;
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};

  int type_owner = ShotView::OWNER_NULL;
  switch (typed_stage() ? static_cast<std::int64_t>(target) - 2 : target) {
  case TARGET_ALL   : type_owner = ShotView::OWNER_NULL; break;
  case TARGET_PLAYER: type_owner = ShotView::OWNER_PLAYER; break;
  case TARGET_ENEMY : type_owner = ShotView::OWNER_ENEMY; break;
  default           : break;
  }

  std::vector<int> list_id = shot_manager->get_shot_id_in_circle(type_owner, px, py, radius);
  return object_ids(list_id);
}

auto StgStageScript::Func_GetShotDelayRenderBlendType() -> int {
  return stage_controller_ && stage_controller_->get_shot_manager() ? delay_blend() : 0;
}

auto StgStageScript::Func_SetShotDelayRenderBlendType(int blend) -> void {
  if (stage_controller_ && stage_controller_->get_shot_manager()) delay_blend() = blend;
}

auto StgStageScript::Func_ObjShot_SetGrazeInvalidFrame(ObjShot_SetGrazeInvalidFrameArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, frames] = params;
  auto& world        = object_table();
  if (world.is_shot_slot(static_cast<unsigned>(id)))
    world.shots_.interval[world.row_index(static_cast<unsigned>(id))] = frames;
}

auto StgStageScript::Func_GetShotCount(int target) -> double {
  using ShotView = ShotViewType;
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};

  int type_owner = ShotView::OWNER_NULL;
  switch (typed_stage() ? static_cast<std::int64_t>(target) - 2 : target) {
  case TARGET_ALL   : type_owner = ShotView::OWNER_NULL; break;
  case TARGET_PLAYER: type_owner = ShotView::OWNER_PLAYER; break;
  case TARGET_ENEMY : type_owner = ShotView::OWNER_ENEMY; break;
  default           : break;
  }

  int res = shot_manager->get_shot_count(type_owner);
  return res;
}

auto StgStageScript::Func_SetShotAutoDeleteClip(SetShotAutoDeleteClipArgs params) -> void {
  auto& [left, top, right, bottom] = params;
  if (!stage_controller_) return;
  auto const& info_stage = stage_controller_->get_stage_information();
  if (info_stage == nullptr) return;

  RECT rect{};
  rect.left   = number<int>(-left);
  rect.top    = number<int>(-top);
  rect.right  = number<int>(right);
  rect.bottom = number<int>(bottom);
  info_stage->set_shot_auto_delete_clip(rect);
}

auto StgStageScript::Func_GetShotDataInfoA1(GetShotDataInfoA1Args params) -> ScriptValue {
  auto& [vm, id_shot, target, type] = params;
  bool const extended{vm.get_engine()->dialect_profile().semantics.typed_int64};
  if (extended) {
    target = target == stage_selector(TARGET_PLAYER) ? TARGET_PLAYER : TARGET_ENEMY;
    type   = classic_info(type);
  }
  if (!stage_controller_) return {};
  auto const& info_stage = stage_controller_->get_stage_information();
  if (info_stage == nullptr) return {};

  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};
  StgShotDataList* data_list =
    (target == TARGET_PLAYER) ? shot_manager->get_player_shot_data_list() : shot_manager->get_enemy_shot_data_list();

  auto* shot_data = data_list ? data_list->get_data(id_shot) : nullptr;
  if (extended) {
    if (type == std::to_underlying(StgStageConstant::INFO_EXISTS)) return create_boolean_value(shot_data != nullptr);
    if (type == std::to_underlying(StgStageConstant::INFO_IS_FIXED_ANGLE))
      return create_boolean_value(!shot_data || shot_data->is_fixed_angle());
    if (type == std::to_underlying(StgStageConstant::INFO_PATH)) {
      if (shot_data) {
        auto const& image = shot_data->get_texture();
        if (image && image->data) return create_string_value(image->data->name);
      }
      return create_string_value(std::string{});
    }
  } else if (!shot_data) {
    report_script_error(script::to_script_text(ErrorUtility::error_message_text(ErrorUtility::ERROR_OUTOFRANGE_INDEX)));
    return {};
  }

  // sx keeps integer metadata even for a missing graphic. Intersection
  // geometry is always a float array, including the single fallback circle.
  switch (type) {
  case INFO_RECT: {
    auto const rect = shot_data ? shot_data->get_rect(0) : RECT{};
    return create_integer_array(std::array{rect.left, rect.top, rect.right, rect.bottom});
  }
  case INFO_DELAY_COLOR: {
    auto const color = shot_data ? shot_data->get_delay_color() : 0xffffffffu;
    return create_integer_array(
      std::array{
        ColorAccess::red_component(color), ColorAccess::green_component(color), ColorAccess::blue_component(color)
      }
    );
  }
  case INFO_BLEND: {
    auto const blend = shot_data ? shot_data->get_render_type() : static_cast<int>(DirectGraphics::MODE_BLEND_NONE);
    return extended ? ScriptValue::integer(blend) : create_real_value(blend);
  }
  case INFO_COLLISION: {
    auto const* circles = shot_data ? shot_data->get_intersection_circle_list() : nullptr;
    return create_real_value(circles && !circles->empty() ? circles->front().radius : 0.);
  }
  case INFO_COLLISION_LIST: {
    std::vector<ScriptValue> values;
    if (shot_data) {
      auto const& circles = *shot_data->get_intersection_circle_list();
      values.reserve(circles.size());
      for (auto const& c: circles)
        values.push_back(create_real_array_value(std::array<double, 3>{c.radius, c.dx, c.dy}));
    } else values.push_back(create_real_array_value(std::array{0., 0., 0.}));
    return create_value_array_value(values);
  }
  default: return {};
  }
}

auto StgStageScript::Func_StartShotScript(std::string path) -> void {
  if (!stage_controller_) return;
  StgStageScriptManager* script_manager = stage_controller_->get_script_manager_p();
  if (!script_manager) return;

  if (script_manager->get_shot_script_id() != StgControlScriptManager::ID_INVALID)
    return report_script_error(L"already started shot script");

  path = PathProperty::get_unique(path);

  std::int64_t id_script = script_manager->load_script_file(io::wide_path(path), TYPE_SHOT);
  script_manager->start_loaded_script(id_script);
  if (script_manager->is_error()) return report_script_error(script_manager->load_error());
  script_manager->set_shot_script_id(id_script);
}

auto StgStageScript::Func_CreateItemA1(CreateItemA1Args params) -> int {
  auto& [type, x, y, score] = params;

  return create_item({false, type, x, y, score});
}

auto StgStageScript::Func_CreateItemA2(CreateItemA2Args params) -> int {
  auto& [type, x, y, tx, ty, score] = params;
  return create_item({
    false, type, x, y, score, Position{tx, ty}
  });
}

auto StgStageScript::Func_CreateItemU1(CreateItemU1Args params) -> int {
  auto& [type, x, y, score] = params;

  return create_item({true, type, x, y, score});
}

auto StgStageScript::Func_CreateItemU2(CreateItemU2Args params) -> int {
  auto& [type, x, y, tx, ty, score] = params;
  return create_item({
    true, type, x, y, score, Position{tx, ty}
  });
}

auto StgStageScript::Func_CreateItemScore(CreateItemScoreArgs params) -> int {
  auto& [input_score, x, y] = params;
  if (!typed_stage()) {
    x = number<int>(x);
    y = number<int>(y);
  }
  if (!stage_controller_) return {};
  if (!check_run_in_main_thread()) return {};
  auto* stage   = stage_controller_;
  auto  objects = stage->get_main_object_manager();
  auto* items   = stage->get_item_manager();
  if (objects == nullptr || !items) return ID_INVALID;
  int id = items->spawn_item(StgItemManager::ITEM_SCORE, get_script_id());
  if (id == ID_INVALID) return id;
  auto* move = objects->movement_at(id);
  if (!move) return ID_INVALID;
  move->set_position_x(x);
  move->set_position_y(y);
  objects->items_.score[objects->row_index(static_cast<unsigned>(id))] = input_score;
  return id;
}

auto StgStageScript::Func_CollectAllItems() -> void {
  if (!stage_controller_) return;
  StgItemManager* item_manager = stage_controller_->get_item_manager();
  if (item_manager == nullptr) return;
  item_manager->collect_items_all();
}

auto StgStageScript::Func_CollectItemsByType(int type) -> void {
  if (!stage_controller_) return;
  StgItemManager* item_manager = stage_controller_->get_item_manager();
  if (item_manager == nullptr) return;

  item_manager->collect_items_by_type(type);
}

auto StgStageScript::Func_CollectItemsInCircle(CollectItemsInCircleArgs params) -> void {
  auto& [cx, cy, cr] = params;
  if (!typed_stage()) {
    cx = number<int>(cx);
    cy = number<int>(cy);
    cr = number<int>(cr);
  }
  if (!stage_controller_) return;
  StgItemManager* item_manager = stage_controller_->get_item_manager();
  if (item_manager == nullptr) return;

  DxCircle circle(cx, cy, cr);
  item_manager->collect_items_in_circle(circle);
}

auto StgStageScript::Func_CancelCollectItems() -> void {
  if (!stage_controller_) return;
  StgItemManager* item_manager = stage_controller_->get_item_manager();
  if (item_manager == nullptr) return;

  item_manager->cancel_collect_items();
}

auto StgStageScript::Func_StartItemScript(std::string path) -> void {
  if (!stage_controller_) return;
  StgStageScriptManager* script_manager = stage_controller_->get_script_manager_p();
  if (!script_manager) return;

  if (script_manager->get_item_script_id() != StgControlScriptManager::ID_INVALID)
    return report_script_error(L"already started item script");

  path = PathProperty::get_unique(path);

  std::int64_t id_script = script_manager->load_script_file(io::wide_path(path), TYPE_ITEM);
  script_manager->start_loaded_script(id_script);
  if (script_manager->is_error()) return report_script_error(script_manager->load_error());
  script_manager->set_item_script_id(id_script);
}

auto StgStageScript::Func_SetDefaultBonusItemEnable(bool enabled) -> void {
  if (!stage_controller_) return;
  StgItemManager* item_manager = stage_controller_->get_item_manager();
  if (item_manager == nullptr) return;

  item_manager->set_default_bonus_item_enable(enabled);
}

auto StgStageScript::Func_LoadItemData(std::string path) -> bool {
  if (!stage_controller_) return {};
  StgItemManager* item_manager = stage_controller_->get_item_manager();
  if (item_manager == nullptr) return {};

  path = PathProperty::get_unique(path);

  bool res = item_manager->load_item_data(path);
  return res;
}

auto StgStageScript::Func_ReloadItemData(std::string path) -> bool {
  if (!stage_controller_) return {};
  StgItemManager* item_manager = stage_controller_->get_item_manager();
  if (item_manager == nullptr) return {};

  path = PathProperty::get_unique(path);

  bool res = item_manager->load_item_data(path, true);
  return res;
}

auto StgStageScript::Func_StartSlow(StartSlowArgs params) -> void {
  auto const fps{params.fps};
  if (!stage_controller_) return;

  int slow_target = PseudoSlowInformation::TARGET_ALL;
  int type_owner =
    get_script_type() == TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER : PseudoSlowInformation::OWNER_ENEMY;

  auto* info_slow = stage_controller_->get_slow_information();
  if (!info_slow) return;
  info_slow->add_slow(fps, type_owner, slow_target);
}

auto StgStageScript::Func_StopSlow([[maybe_unused]] double selector) -> void {
  if (!stage_controller_) return;

  int slow_target = PseudoSlowInformation::TARGET_ALL;
  int type_owner =
    get_script_type() == TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER : PseudoSlowInformation::OWNER_ENEMY;

  auto* info_slow = stage_controller_->get_slow_information();
  if (!info_slow) return;
  info_slow->remove_slow(type_owner, slow_target);
}

auto StgStageScript::Func_IsIntersected_Line_Circle(IsIntersected_Line_CircleArgs params) -> bool {
  auto& [x1, y1, x2, y2, width, x, y, radius] = params;
  if (typed_stage()) return IsIntersected_Line_Circle(x1, y1, x2, y2, width, x, y, radius);
  return collision::intersect(
    collision::Circle{
      x, y, radius
  },
    collision::Segment{{x1, y1}, {x2, y2}, width}
  );
}

auto StgStageScript::Func_IsIntersected_Obj_Obj(IsIntersected_Obj_ObjArgs params) -> bool {
  if (obj_manager_ == nullptr) return {};
  auto& [id1, id2] = params;
  return intersect_objects(id1, id2, false);
}

auto StgStageScript::intersect_objects(int id1, int id2, bool all) -> bool {
  if (!obj_manager_) return false;
  auto shapes = [&](int id, StgShapes& out) {
    if (id < 0) return false;
    auto* manager = stage_controller_ ? stage_controller_->get_intersection_manager() : nullptr;
    if (object_table().is_shot_slot(static_cast<unsigned>(id))) {
      ShotViewType{stage_objects(), id}.get_intersection_target_list(out, typed_stage());
      if (manager)
        manager->append_manual(
          static_cast<unsigned>(id), stage_objects().slot_ticket(static_cast<unsigned>(id)).generation, out
        );
      return true;
    }
    auto obj = as_stg_shared<StgIntersectionObject>(object_table().acquire(static_cast<unsigned>(id)));
    if (!obj) return false;
    if (auto* shell = obj->as_dx_object(); manager && shell)
      manager->append_manual(static_cast<unsigned>(id), shell->trace_generation, out);
    if (auto* move = stage_objects().movement_at(id))
      obj->update_intersection_relative_target(move->get_position_x(), move->get_position_y(), 0.);
    for (int i{}; i < obj->get_intersection_relative_target_count(); ++i) {
      auto* target = obj->get_intersection_relative_target(i);
      if (!target) continue;
      if (target->get_shape() == StgIntersectionTarget::SHAPE_CIRCLE) {
        auto const& c = static_cast<StgIntersectionTarget_Circle*>(target)->get_circle();
        out.circles.push_back({c.x, c.y, c.radius});
      } else {
        auto const& line = static_cast<StgIntersectionTarget_Line*>(target)->get_line();
        out.lines.push_back({
          {line.x, line.y},
          {line.u, line.v},
          line.width
        });
      }
    }
    return true;
  };
  StgShapes a, b;
  if (!shapes(id1, a) || !shapes(id2, b)) return false;
  if (!all) return StgIntersectionManager::has_intersection(a, b);
  auto covered = [](StgShapes const& source, StgShapes const& other) {
    StgShapes one;
    for (auto const& circle: source.circles) {
      one.circles.push_back(circle);
      if (!StgIntersectionManager::has_intersection(one, other)) return false;
      one.clear();
    }
    for (auto const& line: source.lines) {
      one.lines.push_back(line);
      if (!StgIntersectionManager::has_intersection(one, other)) return false;
      one.clear();
    }
    return true;
  };
  return covered(a, b) && covered(b, a);
}

auto StgStageScript::Func_ObjMove_SetX(ObjMove_SetXArgs params) -> void {
  auto& [id, x] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  move_write<true, false>(id, {x, 0});
}

auto StgStageScript::Func_ObjMove_SetY(ObjMove_SetYArgs params) -> void {
  auto& [id, y] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  move_write<false, true>(id, {0, y});
}

auto StgStageScript::Func_ObjMove_SetPosition(ObjMove_SetPositionArgs params) -> void {
  auto& [id, x, y] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  move_write<true, true>(id, {x, y});
}

auto StgStageScript::Func_ObjMove_SetSpeed(ObjMove_SetSpeedArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, speed] = params;
  if (obj_manager_) stage_objects().mark_written(id);

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->set_speed_value(speed);
}

auto StgStageScript::Func_ObjMove_SetAngle(ObjMove_SetAngleArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, angle] = params;
  if (obj_manager_) stage_objects().mark_written(id);

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->set_direction_angle(angle);
}

auto StgStageScript::Func_ObjMove_SetAcceleration(ObjMove_SetAccelerationArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, param] = params;
  if (obj_manager_) stage_objects().mark_written(id);

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->set_acceleration(param);
}

auto StgStageScript::Func_ObjMove_SetMaxSpeed(ObjMove_SetMaxSpeedArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, param] = params;
  if (obj_manager_) stage_objects().mark_written(id);

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->set_max_speed(param);
}

auto StgStageScript::Func_ObjMove_SetAngularVelocity(ObjMove_SetAngularVelocityArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, param] = params;
  if (obj_manager_) stage_objects().mark_written(id);

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->set_turn(param);
}

auto StgStageScript::Func_ObjMove_SetDestAtSpeed(ObjMove_SetDestAtSpeedArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, tx, ty, speed] = params;
  if (obj_manager_) stage_objects().mark_written(id);

  auto* obj = stage_objects().movement_at(id);
  if (obj == nullptr) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.extended(typed_stage());
  pattern.set_at_speed({tx, ty}, speed);
  obj->set_pattern(pattern);
}

auto StgStageScript::Func_ObjMove_SetDestAtFrame(ObjMove_SetDestAtFrameArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, tx, ty, frame] = params;
  if (obj_manager_) stage_objects().mark_written(id);

  auto* obj = stage_objects().movement_at(id);
  if (obj == nullptr) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  if (typed_stage())
    pattern.set_at_frame({tx, ty}, {.frames = static_cast<double>(ranges::max(1, frame)), .easing = -1});
  else pattern.set_at_frame({tx, ty}, {.frames = static_cast<double>(frame)});
  obj->set_pattern(pattern);
}

auto StgStageScript::Func_ObjMove_SetDestAtWeight(ObjMove_SetDestAtWeightArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, tx, ty, weight, speed_limit_value] = params;
  if (obj_manager_) stage_objects().mark_written(id);

  auto* obj = stage_objects().movement_at(id);
  if (obj == nullptr) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.extended(typed_stage());
  pattern.set_at_wait({tx, ty}, {.weight = weight, .max_speed = speed_limit_value});
  obj->set_pattern(pattern);
}

auto StgStageScript::Func_ObjMove_AddPatternA1(ObjMove_AddPatternA1Args params) -> void {
  auto& [id, delay, speed, angle] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  plan_motion<false, 1>({id, delay, speed, angle});
}

auto StgStageScript::Func_ObjMove_AddPatternA2(ObjMove_AddPatternA2Args params) -> void {
  auto& [id, delay, speed, angle, acceleration, angular, limit] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  // ph3sx v1.30–v1.31 keeps (accel, angular, max_speed); v1.32a+ swaps max_speed and angular.
  if (typed_stage()) {
    bool const early = early_ph3sx_patterns();
    return ObjMove_AddPatternA5(
      id,
      delay,
      speed,
      angle,
      acceleration,
      early ? limit : angular,
      early ? angular : limit,
      0,
      0,
      stg::MovePattern::NO_CHANGE,
      -1
    );
  }
  plan_motion<false, 2>({id, delay, speed, angle, acceleration, angular, limit});
}

auto StgStageScript::Func_ObjMove_AddPatternA3(ObjMove_AddPatternA3Args params) -> void {
  auto& [id, delay, speed, angle, acceleration, angular, limit, shot] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  if (typed_stage()) {
    bool const early = early_ph3sx_patterns();
    return ObjMove_AddPatternA5(
      id, delay, speed, angle, acceleration, early ? limit : angular, early ? angular : limit, 0, 0, shot, -1
    );
  }
  plan_motion<false, 3>({id, delay, speed, angle, acceleration, angular, limit, 0, shot});
}

auto StgStageScript::Func_ObjMove_AddPatternA4(ObjMove_AddPatternA4Args params) -> void {
  auto& [id, delay, speed, angle, acceleration, angular, limit, relative, shot] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  // ph3sx v1.30–v1.31 keeps (accel, angular, max_speed, relative, shot); v1.32a+ swaps both pairs.
  if (typed_stage()) {
    bool const early = early_ph3sx_patterns();
    return ObjMove_AddPatternA5(
      id,
      delay,
      speed,
      angle,
      acceleration,
      early ? limit : angular,
      early ? angular : limit,
      0,
      0,
      early ? shot : relative,
      early ? relative : shot
    );
  }
  plan_motion<false, 4>({id, delay, speed, angle, acceleration, angular, limit, static_cast<double>(relative), shot});
}

auto StgStageScript::Func_ObjMove_AddPatternB1(ObjMove_AddPatternB1Args params) -> void {
  auto& [id, delay, vx, vy] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  plan_motion<true, 1>({id, delay, vx, vy});
}

auto StgStageScript::Func_ObjMove_AddPatternB2(ObjMove_AddPatternB2Args params) -> void {
  auto& [id, delay, vx, vy, ax, ay, max_x, max_y] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  plan_motion<true, 2>({id, delay, vx, vy, ax, ay, max_x, max_y});
}

auto StgStageScript::Func_ObjMove_AddPatternB3(ObjMove_AddPatternB3Args params) -> void {
  auto& [id, delay, vx, vy, ax, ay, max_x, max_y, shot] = params;
  if (obj_manager_) stage_objects().mark_written(id);
  plan_motion<true, 3>({id, delay, vx, vy, ax, ay, max_x, max_y, shot});
}

namespace {
auto move_read(StgStageScript& self, int id, auto getter) -> double {
  if (self.get_object_manager() == nullptr) return {};
  auto* motion = static_cast<StgStageScriptObjectManager&>(self.object_table()).movement_at(id);
  return motion ? getter(*motion) : 0.;
}
}  // namespace

auto StgStageScript::Func_ObjMove_GetX(int id) -> double {
  using MotionState = MotionStateType;
  return move_read(*this, id, [](MotionState& body) { return body.get_position_x(); });
}

auto StgStageScript::Func_ObjMove_GetY(int id) -> double {
  using MotionState = MotionStateType;
  return move_read(*this, id, [](MotionState& body) { return body.get_position_y(); });
}

auto StgStageScript::Func_ObjMove_GetSpeed(int id) -> double {
  using MotionState = MotionStateType;
  return move_read(*this, id, [](MotionState& body) { return body.speed_value(); });
}

auto StgStageScript::Func_ObjMove_GetAngle(int id) -> double {
  using MotionState = MotionStateType;
  return move_read(*this, id, [](MotionState& body) { return body.get_direction_angle(); });
}

auto StgStageScript::Func_ObjEnemy_Create(int type) -> int {
  if (!stage_controller_) return {};
  if (obj_manager_ == nullptr) return {};
  StgEnemyManager* enemy_manager = stage_controller_->get_enemy_manager();
  if (!enemy_manager) return {};

  std::shared_ptr<DxScriptObjectBase> obj;
  if (typed_stage()) type = classic_stage_type(type);
  if (type == OBJ_ENEMY) {
    obj = stg_make<StgEnemyObject>(stage_controller_);
    if (obj == nullptr) return {};
  } else if (type == OBJ_ENEMY_BOSS) {
    std::shared_ptr<StgEnemyBossSceneObject> obj_scene = enemy_manager->get_boss_scene_object();
    if (obj_scene == nullptr) {
      report_script_error(L"ObjEnemyBossScene has not been created.");
      return ID_INVALID;
    }

    auto* data = obj_scene->get_active_data();
    int   id   = data != nullptr ? data->get_enemy_boss_id_in_create() : ID_INVALID;
    if (id < 0) report_script_error(L"Cannot create any more ObjEnemyBoss objects.");
    return id;
  }

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->set_object_manager(obj_manager_.get());
    id = add_object(obj, false);
  }
  return id;
}

auto StgStageScript::Func_ObjEnemy_Regist(int id) -> void {
  if (!stage_controller_) return;
  std::shared_ptr<StgEnemyObject> obj_enemy =
    as_stg_shared<StgEnemyObject>(stage_controller_->get_main_render_object(id));
  if (obj_enemy != nullptr) {
    StgEnemyManager* enemy_manager = stage_controller_->get_enemy_manager();
    if (!enemy_manager) return;
    enemy_manager->add_enemy(obj_enemy);
    obj_enemy->activate_now();

    set_object_active(obj_enemy->get_object_id(), true);
  }
}

auto StgStageScript::Func_ObjEnemy_GetInfo(ObjEnemy_GetInfoArgs params) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto& [vm, id, type] = params;
  if (vm.get_engine()->dialect_profile().semantics.typed_int64) type = classic_info(type);
  StgEnemyObject* obj = as_stg<StgEnemyObject>(get_object_pointer(id));
  if (vm.get_engine()->dialect_profile().semantics.typed_int64) {
    if (type == std::to_underlying(StgStageConstant::INFO_MAXIMUM_DAMAGE))
      return ScriptValue{vm.get_engine()->get_real_type(), obj ? obj->maximum_damage() : 0.};
    if (type == std::to_underlying(StgStageConstant::INFO_DAMAGE_PREVIOUS_FRAME))
      return ScriptValue{vm.get_engine()->get_real_type(), obj ? obj->previous_damage() : 0.};
  }
  if (obj == nullptr) {
    switch (type) {
    case INFO_LIFE             :
    case INFO_DAMAGE_RATE_SHOT :
    case INFO_DAMAGE_RATE_SPELL:
    case INFO_SHOT_HIT_COUNT   : return ScriptValue(vm.get_engine()->get_real_type(), 0.0);
    default                    : break;
    }
    return ScriptValue();
  }

  switch (type) {
  case INFO_LIFE: return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->get_life()));
  case INFO_DAMAGE_RATE_SHOT:
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->get_shot_damage_rate()));
  case INFO_DAMAGE_RATE_SPELL:
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->get_spell_damage_rate()));
  case INFO_SHOT_HIT_COUNT:
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->get_intersected_player_shot_count()));
  default: break;
  }

  return ScriptValue();
}

auto StgStageScript::Func_ObjEnemy_SetLife(ObjEnemy_SetLifeArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, param]   = params;
  StgEnemyObject* obj = as_stg<StgEnemyObject>(get_object_pointer(id));
  if (obj == nullptr) return;

  obj->set_life(param);
}

auto StgStageScript::Func_ObjEnemy_AddLife(ObjEnemy_AddLifeArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, inc]     = params;
  StgEnemyObject* obj = as_stg<StgEnemyObject>(get_object_pointer(id));
  if (obj == nullptr) return;

  obj->increase_life(inc);
}

auto StgStageScript::Func_ObjEnemy_SetDamageRate(ObjEnemy_SetDamageRateArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, rate_shot, rate_spell] = params;
  StgEnemyObject* obj               = as_stg<StgEnemyObject>(get_object_pointer(id));
  if (obj == nullptr) return;

  obj->set_damage_rate({rate_shot, rate_spell});
}

auto StgStageScript::Func_ObjEnemy_AddIntersectionCircleA(ObjEnemy_AddIntersectionCircleAArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px, py, radius] = params;
  auto const& obj            = as_stg_shared<StgEnemyObject>(object_table().acquire(static_cast<unsigned>(id)));
  if (obj == nullptr) return;

  DxCircle circle(px, py, radius);

  std::weak_ptr<StgEnemyObject>                 w_obj  = obj;
  std::shared_ptr<StgIntersectionTarget_Circle> target = stg_make<StgIntersectionTarget_Circle>();
  if (target == nullptr) return;
  target->set_target_type(StgIntersectionTarget::TYPE_ENEMY);
  target->set_object(w_obj);
  target->set_circle(circle);
  obj->add_intersection_relative_target(target);
}

auto StgStageScript::Func_ObjEnemy_SetIntersectionCircleToShot(ObjEnemy_SetIntersectionCircleToShotArgs params)
  -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px, py, radius] = params;
  if (!stage_controller_) return;
  StgIntersectionManager* intersection_manager_ref = stage_controller_->get_intersection_manager();
  if (intersection_manager_ref == nullptr) return;

  auto const& obj = as_stg_shared<StgEnemyObject>(object_table().acquire(static_cast<unsigned>(id)));
  if (obj == nullptr) return;

  std::weak_ptr<StgEnemyObject> weak = obj;
  intersection_manager_ref->add_enemy_target_to_shot({static_cast<double>(px), static_cast<double>(py), radius}, weak);
}

auto StgStageScript::Func_ObjEnemy_SetIntersectionCircleToPlayer(ObjEnemy_SetIntersectionCircleToPlayerArgs params)
  -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px, py, radius] = params;
  if (!stage_controller_) return;
  StgIntersectionManager* intersection_manager_ref = stage_controller_->get_intersection_manager();
  if (intersection_manager_ref == nullptr) return;

  auto const& obj = as_stg_shared<StgEnemyObject>(object_table().acquire(static_cast<unsigned>(id)));
  if (obj == nullptr) return;

  std::weak_ptr<StgEnemyObject> weak = obj;
  intersection_manager_ref->add_enemy_target_to_player(
    {static_cast<double>(px), static_cast<double>(py), radius}, weak
  );
}

auto StgStageScript::Func_ObjEnemyBossScene_Create() -> int {
  if (!stage_controller_) return {};
  if (obj_manager_ == nullptr) return {};
  if (!check_run_in_main_thread()) return {};

  std::shared_ptr<DxScriptObjectBase> obj = stg_make<StgEnemyBossSceneObject>(stage_controller_);
  if (obj == nullptr) return {};

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->set_object_manager(obj_manager_.get());
    id = add_object(obj, false);
  }
  return id;
}

auto StgStageScript::Func_ObjEnemyBossScene_Regist(int id) -> void {
  if (!stage_controller_) return;
  StgEnemyManager* enemy_manager = stage_controller_->get_enemy_manager();
  if (!enemy_manager) return;

  std::shared_ptr<StgEnemyBossSceneObject> obj_scene =
    as_stg_shared<StgEnemyBossSceneObject>(stage_controller_->get_main_render_object(id));
  if (obj_scene != nullptr) {
    if (!enemy_manager->set_boss_scene_object(obj_scene))
      return report_script_error(L"ObjEnemyBossScene already exists.");
    obj_scene->activate_now();
    auto const system_info = stage_controller_->get_system_information();
    if (system_info == nullptr) return;
    if (system_info->is_error()) return report_script_error(script::to_script_text(system_info->error_message_text()));
    set_object_active(obj_scene->get_object_id(), true);
  }
}

auto StgStageScript::Func_ObjEnemyBossScene_Add(ObjEnemyBossScene_AddArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, step, path]       = params;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(get_object_pointer(id));
  if (obj == nullptr) return;

  path = PathProperty::get_unique(path);

  auto data = std::make_unique<StgEnemyBossSceneData>();
  data->set_path(std::move(path));
  obj->add_data(step, std::move(data));
}

auto StgStageScript::Func_ObjEnemyBossScene_LoadInThread(int id) -> void {
  if (obj_manager_ == nullptr) return;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(get_object_pointer(id));
  if (obj == nullptr) return;

  obj->load_all_script_in_thread();
}

auto StgStageScript::Func_ObjEnemyBossScene_GetInfo(ObjEnemyBossScene_GetInfoArgs params) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto& [vm, id, type] = params;
  if (vm.get_engine()->dialect_profile().semantics.typed_int64) type = classic_info(type);
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(get_object_pointer(id));
  if (
    vm.get_engine()->dialect_profile().semantics.typed_int64
    && type == std::to_underlying(StgStageConstant::INFO_IS_REQUIRE_ALL_DOWN)
  ) {
    auto data{obj ? obj->get_active_data() : nullptr};
    return create_boolean_value(data && data->require_all_down);
  }
  if (obj == nullptr) {
    switch (type) {
    case INFO_IS_SPELL                  :
    case INFO_IS_LAST_SPELL             :
    case INFO_IS_DURABLE_SPELL          :
    case INFO_IS_LAST_STEP              : return ScriptValue(vm.get_engine()->get_boolean_type(), false);
    case INFO_TIMER                     :
    case INFO_TIMERF                    :
    case INFO_ORGTIMERF                 :
    case INFO_SPELL_SCORE               :
    case INFO_REMAIN_STEP_COUNT         :
    case INFO_ACTIVE_STEP_LIFE_COUNT    :
    case INFO_ACTIVE_STEP_TOTAL_MAX_LIFE:
    case INFO_ACTIVE_STEP_TOTAL_LIFE    :
    case INFO_PLAYER_SHOOTDOWN_COUNT    :
    case INFO_PLAYER_SPELL_COUNT        :
    case INFO_CURRENT_LIFE              :
    case INFO_CURRENT_LIFE_MAX          : return ScriptValue(vm.get_engine()->get_real_type(), 0.0);
    case INFO_ACTIVE_STEP_LIFE_RATE_LIST: return create_real_array_value(std::vector<double>());
    default                             : break;
    }
    return ScriptValue();
  }

  auto* scene_data = obj->get_active_data();
  switch (type) {
  case INFO_IS_SPELL: {
    bool res = false;
    if (scene_data != nullptr) res = scene_data->is_spell_card();
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_IS_LAST_SPELL: {
    bool res = false;
    if (scene_data != nullptr) res = scene_data->is_final_spell();
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_IS_DURABLE_SPELL: {
    bool res = false;
    if (scene_data != nullptr) res = scene_data->is_durable();
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_TIMER: {
    double res = 0;
    if (scene_data != nullptr) {
      int timer = scene_data->get_spell_timer();
      if (timer < 0) res = 99;
      else {
        int const seconds = timer / (typed_script() ? context().standard_fps : STANDARD_FPS);
        res               = seconds;
      }
    }
    return create_real_value(res);
  }
  case INFO_TIMERF: {
    double res = 0;
    if (scene_data != nullptr) { res = scene_data->get_spell_timer(); }
    return create_real_value(res);
  }
  case INFO_ORGTIMERF: {
    double res = 0;
    if (scene_data != nullptr) { res = scene_data->get_original_spell_timer(); }
    return create_real_value(res);
  }
  case INFO_SPELL_SCORE: {
    double res = 0;
    if (scene_data != nullptr) { res = static_cast<double>(scene_data->get_current_spell_score()); }
    return create_real_value(res);
  }
  case INFO_REMAIN_STEP_COUNT         : return create_real_value(obj->get_remain_step_count());
  case INFO_ACTIVE_STEP_LIFE_COUNT    : return create_real_value(obj->get_active_step_life_count());
  case INFO_ACTIVE_STEP_TOTAL_MAX_LIFE: return create_real_value(obj->get_active_step_total_max_life());
  case INFO_ACTIVE_STEP_TOTAL_LIFE    : return create_real_value(obj->get_active_step_total_life());
  case INFO_ACTIVE_STEP_LIFE_RATE_LIST: {
    auto list_ld = obj->get_active_step_life_rate_list();
    return create_real_array_value(list_ld);
  }
  case INFO_IS_LAST_STEP: {
    bool res = obj->get_remain_step_count() == 0;
    res     &= (obj->get_active_step_total_life() == 0);
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_PLAYER_SHOOTDOWN_COUNT: {
    double res = 0;
    if (scene_data != nullptr) res = scene_data->get_player_shoot_down_count();
    return create_real_value(res);
  }
  case INFO_PLAYER_SPELL_COUNT: {
    double res = 0;
    if (scene_data != nullptr) res = scene_data->get_player_spell_count();
    return create_real_value(res);
  }
  case INFO_CURRENT_LIFE: {
    double res = 0;
    if (scene_data != nullptr) {
      int data_index = obj->get_data_index();
      res            = obj->get_active_step_life(data_index);
    }
    return create_real_value(res);
  }
  case INFO_CURRENT_LIFE_MAX: {
    double res = 0;
    if (scene_data != nullptr) {
      std::vector<double>& list_life = scene_data->get_life_list();
      for (int i_life = 0; std::cmp_less(i_life, list_life.size()); i_life++) {
        res += list_life[static_cast<std::size_t>(i_life)];
      }
    }
    return create_real_value(res);
  }
  default: break;
  }

  return ScriptValue();
}

auto StgStageScript::Func_ObjEnemyBossScene_SetSpellTimer(ObjEnemyBossScene_SetSpellTimerArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, timer]            = params;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(get_object_pointer(id));
  if (obj == nullptr) return;
  auto* scene_data = obj->get_active_data();
  if (scene_data == nullptr) return;

  scene_data->set_spell_timer(timer);
}

auto StgStageScript::Func_ObjEnemyBossScene_StartSpell(int id) -> void {
  if (obj_manager_ == nullptr) return;
  if (!script_manager_) return;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(get_object_pointer(id));
  if (obj == nullptr) return;
  auto* scene_data = obj->get_active_data();
  if (scene_data == nullptr) return;

  scene_data->set_spell_card(true);
  ScriptManager* script_manager = script_manager_;
  script_manager->request_event_all(stage_event(EV_START_BOSS_SPELL));
}

auto StgStageScript::Func_ObjShot_Create(int type) -> int {
  if (obj_manager_ == nullptr) return {};
  using ShotView = ShotViewType;

  if (!check_run_in_main_thread()) return {};

  int id = ID_INVALID;
  if (typed_stage()) type = classic_stage_type(type);
  if (type >= OBJ_SHOT && type <= OBJ_CURVE_LASER) {
    auto& world = stage_objects();
    id          = world.add_normal(get_script_id(), false, static_cast<ShotView::Beam>(type - OBJ_SHOT));
    if (id == ID_INVALID) return id;
    ShotView(world, id).set_owner_type(
      get_script_type() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY
    );
  }
  return id;
}

auto StgStageScript::Func_ObjShot_Regist(int id) -> void {
  if (obj_manager_ == nullptr) return;
  using ShotView = ShotViewType;
  if (!stage_controller_) return;
  ShotView obj_shot(stage_objects(), id);
  if (obj_shot.valid()) {
    if (get_script_type() == TYPE_PLAYER) {
      std::shared_ptr<StgPlayerObject> obj_player = stage_controller_->get_player_object();
      if (!typed_stage() && obj_player != nullptr && !obj_player->is_permit_shot()) return;
    }

    StgShotManager* shot_manager = stage_controller_->get_shot_manager();
    if (shot_manager == nullptr) return;
    shot_manager->add_shot(obj_shot);

    set_object_active(obj_shot->get_object_id(), true);
  }
}

auto StgStageScript::Func_ObjShot_SetAutoDelete(ObjShot_SetAutoDeleteArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_automatic_deletion(setting); });
}

auto StgStageScript::Func_ObjShot_FadeDelete(int id) -> void {
  shot_call(id, [](auto& shot) { shot.start_fade_delete(); });
}

auto StgStageScript::Func_ObjShot_SetDeleteFrame(ObjShot_SetDeleteFrameArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_auto_delete_frame(setting); });
}

auto StgStageScript::Func_ObjShot_SetDelay(ObjShot_SetDelayArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_delay(setting); });
}

auto StgStageScript::Func_ObjShot_SetSpellResist(ObjShot_SetSpellResistArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, register_object] = params;
  using ShotView              = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  if (typed_stage()) {
    obj.data.rules[obj.row].resist = register_object;
    return;
  }
  double life = obj->get_life();
  if (register_object) {
    life = ShotView::LIFE_SPELL_REGIST;
  } else {
    if (life >= static_cast<double>(ShotView::LIFE_SPELL_UNREGIST)) life = ShotView::LIFE_SPELL_UNREGIST;
  }
  obj->set_life(life);
}

auto StgStageScript::Func_ObjShot_SetGraphic(ObjShot_SetGraphicArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_shot_data_id(setting); });
}

auto StgStageScript::Func_ObjShot_SetSourceBlendType(ObjShot_SetSourceBlendTypeArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_source_blend_type(setting); });
}

auto StgStageScript::Func_ObjShot_SetDamage(ObjShot_SetDamageArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_damage(setting); });
}

auto StgStageScript::ObjShot_SetDamageReductionRate(int id, double rate) -> void {
  shot_call(id, [&](auto&) {
    stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).damage_reduction_rate = rate;
  });
}

auto StgStageScript::ObjShot_GetDamageReductionRate(int id) -> double {
  if (obj_manager_ == nullptr) return 0.;
  ShotViewType shot(stage_objects(), id);
  if (!shot.valid()) return 0.;
  auto const* style = stage_objects().shot_extras().styles.find(static_cast<unsigned>(id));
  return style ? style->damage_reduction_rate : 0.;
}

auto StgStageScript::Func_ObjShot_SetPenetration(ObjShot_SetPenetrationArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_life(setting); });
}

auto StgStageScript::Func_ObjShot_SetEraseShot(ObjShot_SetEraseShotArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_erase_shot(setting); });
}

auto StgStageScript::Func_ObjShot_SetSpellFactor(ObjShot_SetSpellFactorArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_spell_factor(setting); });
}

auto StgStageScript::Func_ObjShot_ToItem(int id) -> void {
  shot_call(id, [](auto& shot) { shot.convert_to_item(); });
}

auto StgStageScript::Func_ObjShot_AddShotA1(ObjShot_AddShotA1Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, id_shot, frame] = params;
  using ShotView             = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  obj->add_shot(frame, id_shot, 0, 0);
}

auto StgStageScript::Func_ObjShot_AddShotA2(ObjShot_AddShotA2Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, id_shot, frame, radius, angle] = params;
  using ShotView                            = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  obj->add_shot(frame, id_shot, number<int>(radius), number<int>(angle));
}

auto StgStageScript::Func_ObjShot_SetIntersectionCircleA1(ObjShot_SetIntersectionCircleA1Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, radius] = params;
  using ShotView     = ShotViewType;
  if (!stage_controller_) return;
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;
  if (obj->get_delay() > 0) return;

  obj->set_user_intersection_mode(true);
  int         px = number<int>(obj->get_position_x()), py = number<int>(obj->get_position_y());
  auto* const manager = stage_controller_->get_intersection_manager();
  if (!manager) return;
  manager->add_target(
    collision::Circle{static_cast<double>(px), static_cast<double>(py), static_cast<double>(radius)},
    obj.register_target()
  );
}

auto StgStageScript::Func_ObjShot_SetIntersectionCircleA2(ObjShot_SetIntersectionCircleA2Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px, py, radius] = params;
  using ShotView             = ShotViewType;
  if (!stage_controller_) return;
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;
  if (obj->get_delay() > 0) return;

  obj->set_user_intersection_mode(true);
  auto* const manager = stage_controller_->get_intersection_manager();
  if (!manager) return;
  manager->add_target(
    collision::Circle{static_cast<double>(px), static_cast<double>(py), static_cast<double>(radius)},
    obj.register_target()
  );
}

auto StgStageScript::Func_ObjShot_SetIntersectionLine(ObjShot_SetIntersectionLineArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px1, py1, px2, py2, width] = params;
  using ShotView                        = ShotViewType;
  if (!stage_controller_) return;
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;
  if (obj->get_delay() > 0) return;

  obj->set_user_intersection_mode(true);
  auto* const manager = stage_controller_->get_intersection_manager();
  if (!manager) return;
  manager->add_target(
    collision::Segment(
      {static_cast<double>(px1), static_cast<double>(py1)},
      {static_cast<double>(px2), static_cast<double>(py2)},
      static_cast<double>(width)
    ),
    obj.register_target()
  );
}

auto StgStageScript::Func_ObjShot_SetIntersectionEnable(ObjShot_SetIntersectionEnableArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_intersection_enable(setting); });
}

auto StgStageScript::Func_ObjShot_SetItemChange(ObjShot_SetItemChangeArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.set_item_change_enable(setting); });
}

auto StgStageScript::Func_ObjShot_GetDelay(VirtualMachine& vm, int id) -> ScriptValue {
  auto result = shot_read(vm, id, [](auto& shot) { return shot.get_delay(); });
  if (!result.has_data() && vm.get_engine()->dialect_profile().semantics.typed_int64) return create_real_value(0.);
  return result;
}

auto StgStageScript::Func_ObjShot_GetDamage(VirtualMachine& vm, int id) -> ScriptValue {
  return shot_read(vm, id, [](auto& shot) { return shot.get_damage(); });
}

auto StgStageScript::Func_ObjShot_GetPenetration(VirtualMachine& vm, int id) -> ScriptValue {
  return shot_read(vm, id, [](auto& shot) { return shot.get_life(); });
}

auto StgStageScript::Func_ObjShot_IsSpellResist(VirtualMachine& vm, int id) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (vm.get_engine()->dialect_profile().semantics.typed_int64)
    return ScriptValue(vm.get_engine()->get_boolean_type(), obj.valid() && obj.resistant());
  if (!obj.valid()) return ScriptValue();

  bool res = obj->get_life() == static_cast<double>(ShotView::LIFE_SPELL_REGIST);
  return ScriptValue(vm.get_engine()->get_boolean_type(), res);
}

auto StgStageScript::Func_ObjShot_GetImageID(VirtualMachine& vm, int id) -> ScriptValue {
  if (typed_stage()) {
    int image = -1;
    shot_call(id, [&](auto& shot) { image = shot.get_shot_data_id(); });
    return ScriptValue::integer(image);
  }
  return shot_read(vm, id, [](auto& shot) { return shot.get_shot_data_id(); });
}

auto StgStageScript::Func_ObjLaser_SetLength(ObjLaser_SetLengthArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, length] = params;
  using ShotView     = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.set_length(obj.slot(), length);
  if (auto* style = stage_objects().shot_extras().styles.find(static_cast<unsigned>(id)))
    style->length = static_cast<float>(length);
}

auto StgStageScript::Func_ObjLaser_SetRenderWidth(ObjLaser_SetRenderWidthArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, width] = params;
  using ShotView    = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.set_width(obj.slot(), typed_stage() ? ranges::max(width, 0) : width);
}

auto StgStageScript::Func_ObjLaser_SetIntersectionWidth(ObjLaser_SetIntersectionWidthArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, diameter] = params;
  using ShotView       = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  int width                             = number<int>(diameter) / 2;
  obj.data.lasers.hit_width[obj.slot()] = typed_stage() ? ranges::max(width, 0) : width;
}

auto StgStageScript::Func_ObjLaser_SetInvalidLength(ObjLaser_SetInvalidLengthArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, start, end] = params;
  using ShotView         = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  if (machine_ && machine_->get_engine()->dialect_profile().semantics.typed_int64) {
    auto& style       = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    style.custom_trim = true;
    style.trim_start  = start;
    style.trim_end    = end;
  } else {
    obj.data.lasers.trim_start[obj.slot()] = number<int>(start);
    obj.data.lasers.trim_end[obj.slot()]   = number<int>(end);
  }
}

auto StgStageScript::Func_ObjLaser_SetGrazeInvalidFrame(ObjLaser_SetGrazeInvalidFrameArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, frame] = params;
  using ShotView    = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.interval[obj.row] = frame > 0 ? frame : std::numeric_limits<int>::max();
}

auto StgStageScript::Func_ObjLaser_SetItemDistance(ObjLaser_SetItemDistanceArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, dist] = params;
  using ShotView   = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.item_spacing[obj.slot()] = typed_stage() ? ranges::max(static_cast<float>(dist), .1f) : dist;
}

auto StgStageScript::Func_ObjLaser_GetLength(int id) -> double {
  if (obj_manager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return 0;

  int length = obj.data.lasers.length[obj.slot()];
  return number<double>(length);
}

auto StgStageScript::Func_ObjLaser_GetRenderWidth(int id) -> double {
  if (obj_manager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return 0;

  int width = obj.data.lasers.width[obj.slot()];
  return number<double>(width);
}

auto StgStageScript::Func_ObjLaser_GetIntersectionWidth(int id) -> double {
  if (obj_manager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return 0;

  int width = obj.data.lasers.hit_width[obj.slot()];
  return number<double>(width);
}

auto StgStageScript::Func_ObjStLaser_SetAngle(ObjStLaser_SetAngleArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, angle] = params;
  using ShotView    = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return;

  obj.data.lasers.direction[obj.slot()] = angle;
}

auto StgStageScript::Func_ObjStLaser_GetAngle(int id) -> double {
  if (obj_manager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return 0;

  double angle = obj.data.lasers.direction[obj.slot()];
  return number<double>(angle);
}

auto StgStageScript::Func_ObjStLaser_SetSource(ObjStLaser_SetSourceArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, enabled] = params;
  using ShotView      = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return;

  obj.data.lasers.source[obj.slot()] = enabled;
}

auto StgStageScript::Func_ObjCrLaser_SetTipDecrement(ObjCrLaser_SetTipDecrementArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, dec] = params;
  using ShotView  = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::curve) return;

  dec                             = ranges::min(dec, 1.0);
  dec                             = ranges::max(dec, 0.0);
  obj.data.lasers.tip[obj.slot()] = dec;
}

auto StgStageScript::Func_ObjItem_Create(int kind) -> int {
  if (!stage_controller_) return {};
  if (!check_run_in_main_thread()) return {};
  auto* const manager = stage_controller_->get_item_manager();
  if (!manager) return ID_INVALID;
  auto type = kind;
  int  id   = type == StgItemManager::ITEM_USER ? manager->spawn_item(type, get_script_id(), false) : ID_INVALID;
  return id;
}

auto StgStageScript::Func_ObjItem_Regist(int id) -> void {
  if (!stage_controller_) return;
  if (!check_run_in_main_thread()) return;
  auto* const manager = stage_controller_->get_item_manager();
  if (!manager) return;
  manager->add_item(id);
}

auto StgStageScript::Func_ObjItem_SetItemID(ObjItem_SetItemIDArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, image] = params;
  if (!stage_controller_) return;
  auto* const manager = stage_controller_->get_item_manager();
  if (!manager) return;
  if (object_table().is_item_slot(static_cast<unsigned>(id))) manager->set_image_ref({id, image});
}

auto StgStageScript::Func_ObjItem_SetRenderScoreEnable(ObjItem_SetRenderScoreEnableArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, enabled] = params;

  auto& manager = object_table();
  if (manager.is_item_slot(static_cast<unsigned>(id)))
    manager.items_.flags[manager.row_index(static_cast<unsigned>(id))].show_score = enabled;
}

auto StgStageScript::Func_ObjItem_SetAutoCollectEnable(ObjItem_SetAutoCollectEnableArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, enabled] = params;

  auto& manager = object_table();
  if (manager.is_item_slot(static_cast<unsigned>(id)))
    manager.items_.flags[manager.row_index(static_cast<unsigned>(id))].permit = enabled;
}

auto StgStageScript::Func_ObjItem_SetDefinedMovePatternA1(ObjItem_SetDefinedMovePatternA1Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, pattern] = params;

  auto& manager = stage_objects();
  if (manager.is_item_slot(static_cast<unsigned>(id))) {
    auto*          mover = manager.movement_at(id);
    StgMovePattern move(mover, StgMovePattern::TYPE_OTHER);
    move.set_item_move_type(pattern);
    mover->set_pattern(move);
  }
}

auto StgStageScript::Func_ObjItem_GetInfo(ObjItem_GetInfoArgs params) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto& [vm, id, selector] = params;
  auto&      manager       = object_table();
  bool const typed         = vm.get_engine()->dialect_profile().semantics.typed_int64;
  bool const present       = manager.is_item_slot(static_cast<unsigned>(id));
  if (typed) {
    selector = classic_info(selector);
    if (selector == std::to_underlying(StgStageConstant::INFO_ITEM_MOVE_TYPE)) {
      auto* body = present ? stage_objects().movement_at(id) : nullptr;
      return ScriptValue::integer(body && body->get_pattern() ? body->get_pattern()->item_mode() : 0);
    }
    if (selector == std::to_underlying(StgStageConstant::INFO_ITEM_TYPE))
      return ScriptValue::integer(
        present ? manager.items_.type[manager.row_index(static_cast<unsigned>(id))] : std::numeric_limits<int>::min()
      );
  }
  if (selector != INFO_ITEM_SCORE) return {};
  auto const score = present ? manager.items_.score[manager.row_index(static_cast<unsigned>(id))] : 0;
  return typed ? ScriptValue::integer(score) : create_real_value(static_cast<double>(score));
}

auto StgStageScript::Func_ObjPlayer_AddIntersectionCircleA1(ObjPlayer_AddIntersectionCircleA1Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px, py, r_hit, r_graze] = params;
  std::shared_ptr<StgPlayerObject> obj =
    as_stg_shared<StgPlayerObject>(object_table().acquire(static_cast<unsigned>(id)));
  if (obj == nullptr) return;

  engine::stg::PlayerCore::circles(
    {static_cast<double>(px), static_cast<double>(py)}, r_hit, r_graze, [&](auto shape, bool graze) {
    DxCircle                                      circle(shape.x, shape.y, shape.r);
    std::weak_ptr<StgPlayerObject>                weak   = obj;
    std::shared_ptr<StgIntersectionTarget_Player> target = stg_make<StgIntersectionTarget_Player>(graze);
    if (target == nullptr) return;
    target->set_object(weak);
    target->set_circle(circle);
    obj->add_intersection_relative_target(target);
  }
  );
}

auto StgStageScript::Func_ObjPlayer_AddIntersectionCircleA2(ObjPlayer_AddIntersectionCircleA2Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px, py, r_graze] = params;
  std::shared_ptr<StgPlayerObject> obj =
    as_stg_shared<StgPlayerObject>(object_table().acquire(static_cast<unsigned>(id)));
  if (obj == nullptr) return;

  engine::stg::PlayerCore::circles(
    {static_cast<double>(px), static_cast<double>(py)}, std::nullopt, r_graze, [&](auto shape, bool graze) {
    DxCircle                                      circle(shape.x, shape.y, shape.r);
    std::weak_ptr<StgPlayerObject>                weak   = obj;
    std::shared_ptr<StgIntersectionTarget_Player> target = stg_make<StgIntersectionTarget_Player>(graze);
    if (target == nullptr) return;
    target->set_object(weak);
    target->set_circle(circle);
    obj->add_intersection_relative_target(target);
  }
  );
}

auto StgStageScript::Func_ObjPlayer_ClearIntersection(int id) -> void {
  if (obj_manager_ == nullptr) return;
  std::shared_ptr<StgPlayerObject> obj =
    as_stg_shared<StgPlayerObject>(object_table().acquire(static_cast<unsigned>(id)));
  if (obj == nullptr) return;
  obj->clear_intersection_relative_target();
}

auto StgStageScript::Func_ObjCol_IsIntersected(VirtualMachine& vm, int id) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto* state = collision_state(id);
  if (!state && !object_table().is_shot_slot(static_cast<unsigned>(id)) && !typed_stage()) return {};
  return ScriptValue(vm.get_engine()->get_boolean_type(), state && state->has_intersection());
}

auto StgStageScript::Func_ObjCol_GetListOfIntersectedEnemyID(int id) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto* state = collision_state(id);
  if (!state && !object_table().is_shot_slot(static_cast<unsigned>(id)) && !typed_stage()) return {};
  std::vector<int> ids;
  if (state)
    for (auto [other, generation]: state->get_intersected_id_list())
      if (
        auto* enemy = as_stg<StgEnemyObject>(object_table().get_object_pointer(static_cast<unsigned>(other)));
        enemy && (!typed_stage() || enemy->trace_generation == generation)
      )
        ids.push_back(other);
  return object_ids(ids);
}

auto StgStageScript::Func_ObjCol_GetIntersectedCount(int id) -> double {
  auto* state = collision_state(id);
  return state ? static_cast<double>(state->get_intersected_id_list().size()) : 0.;
}

auto StgStageScript::SetShotDeleteEventEnable(int type, bool enable) -> void {
  if (stage_controller_)
    if (auto* manager = stage_controller_->get_shot_manager()) manager->set_delete_event_enable_by_type(type, enable);
}

auto StgStageShotScript::Func_SetShotDeleteEventEnable(SetShotDeleteEventEnableArgs params) -> void {
  auto& [type, enabled] = params;
  if (!stage_controller_) return;
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return;
  shot_manager->set_delete_event_enable_by_type(type, enabled);
}

auto StgStagePlayerScript::Func_CreatePlayerShotA1(CreatePlayerShotA1Args params) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto& [vm, pos_x, pos_y, speed, angle, damage, life, id_shot] = params;
  using ShotView                                                = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return {};
  std::shared_ptr<StgPlayerObject> obj_player = stage_controller_->get_player_object();
  auto                             sx         = vm.get_engine()->dialect_profile().semantics.typed_int64;
  if (sx && !obj_player) return ScriptValue::integer(ID_INVALID);
  if (!sx && obj_player != nullptr && !obj_player->is_permit_shot()) return ScriptValue();

  auto&    world = stage_objects();
  int      id    = world.add_normal(get_script_id());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->add_shot(obj);

    obj->set_owner_type(ShotView::OWNER_PLAYER);
    obj->set_x_value(pos_x);
    obj->set_y_value(pos_y);
    obj.motion()->set_speed_value(speed);
    obj.motion()->set_direction_angle(angle);
    obj->set_life(life);
    obj->set_damage(damage);
    obj->set_shot_data_id(id_shot);
  }

  if (sx) return ScriptValue::integer(id);
  return ScriptValue(vm.get_engine()->get_real_type(), number<double>(id));
}

auto StgStagePlayerScript::Func_CallSpell() -> void {
  if (!stage_controller_) return;
  std::shared_ptr<StgPlayerObject> obj_player = stage_controller_->get_player_object();
  if (obj_player == nullptr) return;

  obj_player->call_spell();
}

auto StgStagePlayerScript::Func_LoadPlayerShotData(std::string path) -> bool {
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};

  path = PathProperty::get_unique(path);

  bool res = shot_manager->load_player_shot_data(path);
  return res;
}

auto StgStagePlayerScript::Func_ReloadPlayerShotData(std::string path) -> bool {
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};

  path = PathProperty::get_unique(path);

  bool res = shot_manager->load_player_shot_data(path, true);
  return res;
}

auto StgStagePlayerScript::Func_GetSpellManageObject() -> int {
  if (!stage_controller_) return {};
  auto* player = stage_controller_->borrow_player();
  auto* spell  = player ? player->get_spell_manage_object() : nullptr;
  return spell ? spell->get_object_id() : ID_INVALID;
}

auto StgStagePlayerScript::Func_ObjSpell_Create() -> int {
  if (!stage_controller_) return {};
  if (obj_manager_ == nullptr) return {};
  if (!check_run_in_main_thread()) return {};

  std::shared_ptr<StgPlayerSpellObject> obj = stg_make<StgPlayerSpellObject>(stage_controller_);
  if (obj == nullptr) return {};

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->set_object_manager(obj_manager_.get());
    id = add_object(obj, false);
  }
  return id;
}

auto StgStagePlayerScript::Func_ObjSpell_Regist(int id) -> void {
  if (!stage_controller_) return;
  std::shared_ptr<StgPlayerSpellObject> obj_spell =
    as_stg_shared<StgPlayerSpellObject>(stage_controller_->get_main_render_object(id));
  if (obj_spell != nullptr) { set_object_active(obj_spell->get_object_id(), true); }
}

auto StgStagePlayerScript::Func_ObjSpell_SetDamage(ObjSpell_SetDamageArgs params) -> void {
  auto& [id, damage] = params;
  if (!stage_controller_) return;
  std::shared_ptr<StgPlayerSpellObject> obj_spell =
    as_stg_shared<StgPlayerSpellObject>(stage_controller_->get_main_render_object(id));
  if (obj_spell == nullptr) return;

  obj_spell->set_damage(damage);
}

auto StgStagePlayerScript::Func_ObjSpell_SetPenetration(ObjSpell_SetPenetrationArgs params) -> void {
  auto& [id, life] = params;
  if (!stage_controller_) return;
  std::shared_ptr<StgPlayerSpellObject> obj_spell =
    as_stg_shared<StgPlayerSpellObject>(stage_controller_->get_main_render_object(id));
  if (obj_spell == nullptr) return;

  obj_spell->set_life(life);
}

auto StgStagePlayerScript::Func_ObjSpell_SetEraseShot(ObjSpell_SetEraseShotArgs params) -> void {
  auto& [id, erase_shot] = params;
  if (!stage_controller_) return;
  std::shared_ptr<StgPlayerSpellObject> obj_spell =
    as_stg_shared<StgPlayerSpellObject>(stage_controller_->get_main_render_object(id));
  if (obj_spell == nullptr) return;

  obj_spell->set_erase_shot(erase_shot);
}

auto StgStagePlayerScript::Func_ObjSpell_SetIntersectionCircle(ObjSpell_SetIntersectionCircleArgs params) -> void {
  auto& [id, px, py, radius] = params;
  if (!stage_controller_) return;
  std::shared_ptr<StgPlayerSpellObject> obj_spell =
    as_stg_shared<StgPlayerSpellObject>(stage_controller_->get_main_render_object(id));
  if (obj_spell == nullptr) return;

  std::weak_ptr<StgPlayerSpellObject> weak    = obj_spell;
  auto* const                         manager = stage_controller_->get_intersection_manager();
  if (!manager) return;
  manager->add_target(
    collision::Circle{static_cast<double>(px), static_cast<double>(py), static_cast<double>(radius)},
    weak,
    StgIntersectionTarget::TYPE_PLAYER_SPELL,
    obj_spell->is_erase_shot() ? collision::erase_shot : 0
  );
}

auto StgStagePlayerScript::Func_ObjSpell_SetIntersectionLine(ObjSpell_SetIntersectionLineArgs params) -> void {
  auto& [id, px1, py1, px2, py2, width] = params;
  if (!stage_controller_) return;
  std::shared_ptr<StgPlayerSpellObject> obj_spell =
    as_stg_shared<StgPlayerSpellObject>(stage_controller_->get_main_render_object(id));
  if (obj_spell == nullptr) return;

  std::weak_ptr<StgPlayerSpellObject> weak    = obj_spell;
  auto* const                         manager = stage_controller_->get_intersection_manager();
  if (!manager) return;
  manager->add_target(
    collision::Segment(
      {static_cast<double>(px1), static_cast<double>(py1)},
      {static_cast<double>(px2), static_cast<double>(py2)},
      static_cast<double>(width)
    ),
    weak,
    StgIntersectionTarget::TYPE_PLAYER_SPELL,
    obj_spell->is_erase_shot() ? collision::erase_shot : 0
  );
}

auto StgStageScript::GetPlayerPosition() -> std::vector<double> { return {Func_GetPlayerX(), Func_GetPlayerY()}; }

auto StgStageScript::GetPlayerAutoItemCollectLine() -> double {
  auto* p = stage_controller_ ? stage_controller_->borrow_player() : nullptr;
  return p ? p->get_auto_item_collect_y() : -1.;
}

auto StgStageScript::SetPlayerItemScope(double radius) -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->set_item_intersection_radius(radius);
}

auto StgStageScript::KillPlayer() -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->kill();
}

namespace {
auto inside_polygon(ShotView& shot, int x, int y, int radius, int edges, double angle) -> bool {
  if (edges < 3 || radius <= 0) return false;
  auto const dx{std::trunc(shot.get_position_x()) - x}, dy{std::trunc(shot.get_position_y()) - y};
  if (std::abs(dx) >= radius || std::abs(dy) >= radius) return false;
  auto const f    = std::numbers::pi / edges;
  auto const dist = std::hypot(dy, dx);
  if (!(dist <= radius)) return false;
  auto const apothem = radius * math::cos(f);
  if (dist <= apothem) return true;
  auto const direction = math::atan2(dy, dx);
  // zlabel normalizes the bearing before the rotation, retaining the signed remainder.
  auto const bearing{direction < 0. ? direction + 2. * std::numbers::pi : direction};
  auto const phase{std::fmod(bearing - math::to_radians(angle), 2. * f)};
  auto const projection{math::cos(phase - f)};
  return projection > 0. && dist * projection <= apothem;
}
}  // namespace

auto StgStageScript::enemy_circles(int id, bool player) -> ScriptValue {
  std::vector<ScriptValue> rows;
  auto*                    manager{stage_controller_ ? stage_controller_->get_intersection_manager() : nullptr};
  auto*                    enemy{obj_manager_ ? as_stg<StgEnemyObject>(get_object_pointer(id)) : nullptr};
  if (enemy && manager) {
    auto const key{manager->key(static_cast<unsigned>(id), enemy->trace_generation)};
    auto       it{manager->enemy_circles_.find(key)};
    auto       mask{player ? collision::enemy_to_player : collision::enemy_to_shot};
    if (it != manager->enemy_circles_.end())
      for (auto const& [circle, flags]: it->second)
        if (flags & mask) rows.push_back(create_real_array_value(std::array<double, 3>{circle.x, circle.y, circle.r}));
  }
  return create_value_array_value(rows);
}

auto StgStageScript::item_circle(int x, int y, int radius, std::optional<int> kind) -> ScriptValue {
  std::vector<int> ids;
  auto*            manager{stage_controller_ ? stage_controller_->get_item_manager() : nullptr};
  if (manager && obj_manager_ && radius > 0)
    for (int id: manager->active_ids()) {
      if (kind && *kind != object_table().items_.type[object_table().row_index(static_cast<unsigned>(id))]) continue;
      auto* body{stage_objects().movement_at(id)};
      if (!body) continue;
      auto dx{std::trunc(body->get_position_x()) - x}, dy{std::trunc(body->get_position_y()) - y};
      if (std::abs(dx) < radius && std::abs(dy) < radius && std::hypot(dx, dy) <= radius) ids.push_back(id);
    }
  return object_ids(ids);
}

auto StgStageScript::curve_node(int id, std::int64_t handle) -> engine::stg::ShotStyle::Node* {
  engine::stg::ShotStyle::Node* result{};
  if (handle > 0)
    shot_call(id, [&](auto& shot) {
      if (shot.form() != ShotViewType::Beam::curve) return;
      auto* style{stage_objects().shot_extras().styles.find(static_cast<unsigned>(id))};
      if (!style) return;
      auto index{style->find_node(handle)};
      if (index < style->nodes.size() && index < shot.history().size()) result = &style->nodes[index];
    });
  return result;
}

auto StgStageScript::SetStgFrame(int left, int top, int right, int bottom, int first, int last, int camera) -> void {
  Func_SetStgFrame(
    {static_cast<double>(left),
     static_cast<double>(top),
     static_cast<double>(right),
     static_cast<double>(bottom),
     first,
     last}
  );
  if (stage_controller_)
    if (auto info{stage_controller_->get_stage_information()})
      info->set_camera_focus_permit_priority(camera == std::numeric_limits<int>::min() ? camera : camera - 1);
}

auto StgStageScript::ObjShot_Create(int type, int owner) -> int {
  if (!stage_controller_ || !obj_manager_) return ID_INVALID;
  auto* manager{stage_controller_->get_shot_manager()};
  if (!manager || manager->get_shot_count_all() >= StgShotManager::shot_max) return ID_INVALID;
  auto const id{number<int>(Func_ObjShot_Create(type))};
  if (id >= 0)
    ObjShot_SetOwnerType(id, owner == ShotView::OWNER_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY);
  return id;
}

auto StgStageScript::CreateShotOC1(int id, double x, double y, double angle, int image, int delay) -> int {
  math::Vec3 pos{};
  if (!obj_manager_ || !object_table().object_position(id, pos)) return ID_INVALID;
  return CreateShotC1(pos.x, pos.y, x, y, angle, image, delay);
}

auto StgStageScript::GetItemIdInCircleA1(int x, int y, int radius) -> ScriptValue {
  return item_circle(x, y, radius, {});
}

auto StgStageScript::GetItemIdInCircleA2(int x, int y, int radius, int type) -> ScriptValue {
  return item_circle(x, y, radius, type);
}

auto StgStageScript::GetPlayerItemScope() -> double {
  auto* player{stage_controller_ ? stage_controller_->borrow_player() : nullptr};
  return player ? player->get_item_intersection_radius() : -1.;
}

auto StgStageScript::IsIntersected_Obj_Obj_All(int first, int second) -> bool {
  return intersect_objects(first, second, true);
}

auto StgStageScript::ObjCol_GetListOfIntersectedShotID(int id, int owner) -> ScriptValue {
  std::vector<int> ids;
  if (auto* state{collision_state(id)})
    for (auto [other, generation]: state->get_intersected_id_list())
      if (stage_objects().matches_generation(static_cast<unsigned>(other), {generation}))
        shot_call(other, [&](auto& shot) {
          if (!shot.is_deleted() && shot.get_owner_type() == owner) ids.push_back(other);
        });
  return object_ids(ids);
}

auto StgStageScript::ObjEnemyBossScene_EndSpell(int id) -> void {
  if (!obj_manager_ || !stage_controller_) return;
  auto* boss{as_stg<StgEnemyBossSceneObject>(get_object_pointer(id))};
  if (auto data{boss ? boss->get_active_data() : nullptr}) {
    data->set_spell_card(false);
    if (auto* scripts{stage_controller_->get_script_manager_p()})
      scripts->request_event_all(stage_event(EV_START_BOSS_SPELL) + 1);
  }
}

auto StgStageScript::ObjEnemy_AddLifeEx(int id, double amount) -> void {
  if (obj_manager_)
    if (auto* enemy{as_stg<StgEnemyObject>(get_object_pointer(id))}) enemy->adjust_life(amount);
}

auto StgStageScript::ObjEnemy_GetIntersectionCircleListToPlayer(int id) -> ScriptValue {
  return enemy_circles(id, true);
}

auto StgStageScript::ObjEnemy_GetIntersectionCircleListToShot(int id) -> ScriptValue {
  return enemy_circles(id, false);
}

auto StgStageScript::ObjEnemy_SetDeleteFrame(int id, int frame) -> void {
  if (obj_manager_)
    if (auto* enemy{as_stg<StgEnemyObject>(get_object_pointer(id))}) enemy->delete_frame = frame;
}

auto StgStageScript::ObjItem_Collect(int id) -> void {
  if (
    stage_controller_
    && obj_manager_
    && object_table().is_item_slot(static_cast<unsigned>(id))
    && stage_controller_->borrow_player()
  )
    if (auto* items{stage_controller_->get_item_manager()}) items->collect_pickup(id);
}

auto StgStageScript::ObjItem_GetIntersectionEnable(int id) -> bool {
  if (stage_controller_ && obj_manager_ && object_table().is_item_slot(static_cast<unsigned>(id)))
    if (auto* items{stage_controller_->get_item_manager()}) return items->options(id).intersection;
  return false;
}

auto StgStageScript::ObjItem_SetIntersectionRadius(int id, double radius) -> void {
  if (stage_controller_ && obj_manager_ && object_table().is_item_slot(static_cast<unsigned>(id)))
    if (auto* items{stage_controller_->get_item_manager()}) items->options(id).radius = std::abs(std::round(radius));
}

auto StgStageScript::ObjItem_SetPositionRounding(int id, bool enable) -> void {
  if (stage_controller_ && obj_manager_ && object_table().is_item_slot(static_cast<unsigned>(id)))
    if (auto* items{stage_controller_->get_item_manager()}) items->options(id).rounding = stg::override_with(enable);
}

auto StgStageScript::ObjMove_AddPatternC1(int id, int frame, double x, double y, double angle) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  ObjMove_AddPatternC4(
    id,
    frame,
    x,
    y,
    0.,
    0.,
    -StgMovePattern::NO_CHANGE,
    -StgMovePattern::NO_CHANGE,
    angle,
    0.,
    0.,
    -StgMovePattern::NO_CHANGE,
    StgMovePattern::NO_CHANGE
  );
}

auto StgStageScript::ObjMove_AddPatternC2(
  int    id,
  int    frame,
  double x,
  double y,
  double ax,
  double ay,
  double mx,
  double my,
  double angle,
  double turn
) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  ObjMove_AddPatternC3(id, frame, x, y, ax, ay, mx, my, angle, turn, StgMovePattern::NO_CHANGE);
}

auto StgStageScript::ObjMove_AddPatternC3(
  int    id,
  int    frame,
  double x,
  double y,
  double ax,
  double ay,
  double mx,
  double my,
  double angle,
  double turn,
  int    image
) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  ObjMove_AddPatternC4(
    id, frame, x, y, ax, ay, mx, my, angle, turn, StgMovePattern::NO_CHANGE, StgMovePattern::NO_CHANGE, image
  );
}

auto StgStageScript::ObjMove_AddPatternC4(
  int    id,
  int    frame,
  double x,
  double y,
  double ax,
  double ay,
  double mx,
  double my,
  double angle,
  double turn,
  double ramp,
  double cap,
  int    image
) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  auto* body{obj_manager_ ? stage_objects().movement_at(id) : nullptr};
  if (!body) return;
  StgMovePattern pattern{body, StgMovePattern::TYPE_XY};
  pattern.extended();
  pattern.set_speed_x(x);
  pattern.set_speed_y(y);
  pattern.set_acceleration_x(ax);
  pattern.set_acceleration_y(ay);
  pattern.set_max_speed_x(mx);
  pattern.set_max_speed_y(my);
  pattern.set_rotation({.angle = angle, .velocity = turn});
  pattern.set_rotation_ramp({.acceleration = ramp, .limit = cap});
  pattern.set_shot_data_id(image);
  body->add_pattern(frame, pattern);
}

auto StgStageScript::ObjMove_AddPatternD1(int id, int frame, double x, double y, double speed) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  auto* body{obj_manager_ ? stage_objects().movement_at(id) : nullptr};
  if (!body) return;
  StgMovePattern pattern{body, StgMovePattern::TYPE_LINE};
  pattern.extended();
  pattern.reserve_speed({x, y}, speed);
  body->add_pattern(frame, pattern);
}

auto StgStageScript::ObjMove_AddPatternD3(int id, int frame, double x, double y, double weight, double limit) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  auto* body{obj_manager_ ? stage_objects().movement_at(id) : nullptr};
  if (!body) return;
  StgMovePattern pattern{body, StgMovePattern::TYPE_LINE};
  pattern.extended();
  pattern.reserve_weight({x, y}, {.weight = weight, .max_speed = limit});
  body->add_pattern(frame, pattern);
}

auto StgStageScript::ObjMove_GetMoveFrame(int id) -> int {
  auto* body{obj_manager_ ? stage_objects().movement_at(id) : nullptr};
  return body ? body->move_frame() : 0;
}

auto StgStageScript::ObjMove_GetMovementType(int id) -> int {
  auto* body{obj_manager_ ? stage_objects().movement_at(id) : nullptr};
  return body && body->get_pattern() ? body->get_pattern()->movement_type() : 0;
}

auto StgStageScript::ObjMove_GetProcessMovement(int id) -> bool {
  auto* body{obj_manager_ ? stage_objects().movement_at(id) : nullptr};
  return !body || body->process_movement;
}

auto StgStageScript::ObjMove_SetAngularAcceleration(int id, double accel) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (auto* body{obj_manager_ ? stage_objects().movement_at(id) : nullptr}) {
    auto* current{body->get_pattern()};
    auto* pattern{
      current && current->movement_type() == std::to_underlying(StgStageConstant::MOVE_XY_ANGLE) ? current
                                                                                                 : body->angle_pattern()
    };
    pattern->set_turn_acceleration(accel);
    body->refresh();
  }
}

auto StgStageScript::ObjMove_SetAngularMaxVelocity(int id, double limit) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (auto* body{obj_manager_ ? stage_objects().movement_at(id) : nullptr}) {
    auto* current{body->get_pattern()};
    auto* pattern{
      current && current->movement_type() == std::to_underlying(StgStageConstant::MOVE_XY_ANGLE) ? current
                                                                                                 : body->angle_pattern()
    };
    pattern->set_turn_limit(limit);
    body->refresh();
  }
}

auto StgStageScript::ObjShot_IsValidGraze(int id) -> bool {
  bool valid{};
  shot_call(id, [&](auto& shot) { valid = shot.data.graze[shot.row] <= 0; });
  return valid;
}

auto StgStageScript::ObjShot_SetOwnerType(int id, int owner) -> void {
  shot_call(id, [&](auto& shot) { shot.set_owner_type(owner); });
}

auto StgStageScript::SetIntersectionVisualization(bool enable) -> void {
  if (stage_controller_)
    if (auto* manager{stage_controller_->get_intersection_manager()}) manager->visualize = enable;
}

auto StgStageScript::SetIntersectionVisualizationRenderPriority(int priority) -> void {
  if (stage_controller_)
    if (auto* manager{stage_controller_->get_intersection_manager()}) manager->visualization_priority = priority;
}

auto StgStageScript::SetItemTextureFilter(int low, int high) -> void {
  if (stage_controller_)
    if (auto* items{stage_controller_->get_item_manager()})
      items->filter = TextureFilter{ranges::clamp(low, 0, 3), ranges::clamp(high, 0, 3)};
}

auto StgStageScript::SetPlayerStateEndEnable(bool enable) -> void {
  if (stage_controller_)
    if (auto* player{stage_controller_->borrow_player()}) player->enable_end(enable);
}

auto StgStageScript::SetShotTextureFilter(int low, int high) -> void {
  if (stage_controller_)
    if (auto* shots{stage_controller_->get_shot_manager()})
      shots->filter = TextureFilter{ranges::clamp(low, 0, 3), ranges::clamp(high, 0, 3)};
}

auto StgStageScript::GetAllLaserID(int target) -> ScriptValue {
  auto* manager{stage_controller_ ? stage_controller_->get_shot_manager() : nullptr};
  return manager ? object_ids(manager->shot_ids(shot_owner(target), true)) : object_ids({});
}

auto StgStageScript::ObjCrLaser_AddNode(int id, double x, double y, double angle, std::int64_t color) -> void {
  ObjCrLaser_AddNode(id, x, y, angle, color, 1.);
}

auto StgStageScript::ObjCrLaser_AddNode(int id, double x, double y, double angle, std::int64_t color, double width)
  -> void {
  shot_call(id, [&](auto& shot) {
    if (shot.form() != ShotViewType::Beam::curve || !std::isfinite(width)) return;
    auto& style{stage_objects().shot_extras().styles.get(static_cast<unsigned>(id))};
    auto& curve{shot.history()};
    style.track_nodes = true;
    while (style.nodes.size() < curve.size())
      style.nodes.push_back({.handle = ++stage_objects().node_serial, .angle = shot.motion()->get_direction_angle()});
    curve.push({x, y}, shot.data.lasers.length[shot.slot()]);
    style.nodes.push_front(
      {.handle = ++stage_objects().node_serial,
       .width  = static_cast<float>(width),
       .angle  = angle,
       .color  = static_cast<unsigned>(color)}
    );
    style.nodes.resize(curve.size());
  });
}

auto StgStageScript::ObjCrLaser_GetNodeAngle(int id, std::int64_t handle) -> double {
  auto* node{curve_node(id, handle)};
  return node ? node->angle.value_or(0.) : 0.;
}

auto StgStageScript::ObjCrLaser_GetNodeColor(int id, std::int64_t handle) -> ScriptValue {
  auto const color{ObjCrLaser_GetNodeColorHex(id, handle)};
  return object_ids(
    std::array{
      static_cast<int>((color >> 16) & 255), static_cast<int>((color >> 8) & 255), static_cast<int>(color & 255)
    }
  );
}

auto StgStageScript::ObjCrLaser_GetNodeColorHex(int id, std::int64_t handle) -> std::int64_t {
  auto* node{curve_node(id, handle)};
  return node ? node->color : 0xffffffffu;
}

auto StgStageScript::ObjCrLaser_GetNodePointer(int id, int index) -> std::int64_t {
  if (index < 0) return 0;
  auto list{ObjCrLaser_GetNodePointerList(id)};
  auto i{static_cast<unsigned>(index)};
  return i < list.length_as_array() ? list.index_as_array(i).as_int() : 0;
}

auto StgStageScript::ObjCrLaser_GetNodeWidthScale(int id, std::int64_t handle) -> double {
  auto* node{curve_node(id, handle)};
  return node ? node->width : 0.;
}

auto
StgStageScript::ObjCrLaser_SetNode(int id, std::int64_t handle, double x, double y, double angle, std::int64_t color)
  -> void {
  ObjCrLaser_SetNode(id, handle, x, y, angle, color, 1.);
}

auto StgStageScript::ObjCrLaser_SetNode(
  int          id,
  std::int64_t handle,
  double       x,
  double       y,
  double       angle,
  std::int64_t color,
  double       width
) -> void {
  if (auto* node{curve_node(id, handle)}; node && std::isfinite(width)) {
    node->angle = angle;
    node->color = static_cast<unsigned>(color);
    node->width = static_cast<float>(width);
    ObjCrLaser_SetNodePosition(id, handle, x, y);
  }
}

auto StgStageScript::ObjCrLaser_SetNodeAngle(int id, std::int64_t handle, double angle) -> void {
  if (auto* node{curve_node(id, handle)}) node->angle = angle;
}

auto StgStageScript::ObjCrLaser_SetNodeColor(int id, std::int64_t handle, std::int64_t color) -> void {
  if (auto* node{curve_node(id, handle)}) node->color = static_cast<unsigned>(color);
}

auto StgStageScript::GetShotIdInRegularPolygonA1(int x, int y, int radius, int edges, double angle) -> ScriptValue {
  return GetShotIdInRegularPolygonA2(
    x, y, radius, edges, angle, stage_selector(get_script_type() == TYPE_PLAYER ? TARGET_PLAYER : TARGET_ENEMY)
  );
}

auto StgStageScript::GetShotIdInRegularPolygonA2(int x, int y, int radius, int edges, double angle, int target)
  -> ScriptValue {
  std::vector<int> ids;
  auto*            manager{stage_controller_ ? stage_controller_->get_shot_manager() : nullptr};
  if (manager && obj_manager_)
    for (int id: manager->shot_ids(shot_owner(target))) {
      ShotViewType shot{stage_objects(), id};
      if (inside_polygon(shot, x, y, radius, edges, angle)) ids.push_back(id);
    }
  return object_ids(ids);
}

auto StgStageScript::DeleteShotInRegularPolygon(int type, int to, int x, int y, int radius, int edges, double angle)
  -> std::int64_t {
  auto* manager = stage_controller_ ? stage_controller_->get_shot_manager() : nullptr;
  if (!manager || !obj_manager_) return 0;
  auto&        world   = stage_objects();
  auto const   protect = deletion_type(type) == StgShotManager::DEL_TYPE_SHOT;
  auto const   action  = deletion_action(to);
  std::int64_t count{};
  // A delete event can register more shots. Read one ticket at a time.
  for (std::size_t i = 0; i < manager->list_obj_.size(); ++i) {
    auto const entry = manager->list_obj_[i];
    if (!world.matches_generation(static_cast<unsigned>(entry.id), entry.ticket)) continue;
    ShotViewType shot{world, entry.id};
    if (shot.is_deleted() || shot.get_owner_type() != ShotViewType::OWNER_ENEMY) continue;
    if (protect && shot.resistant()) continue;
    if (!inside_polygon(shot, x, y, radius, edges, angle)) continue;
    count += shot.removal_weight();
    switch (action) {
    case StgShotManager::TO_TYPE_IMMEDIATE: shot.delete_immediate(); break;
    case StgShotManager::TO_TYPE_FADE     : shot.start_fade_delete(); break;
    case StgShotManager::TO_TYPE_ITEM     : shot.convert_to_item(); break;
    default                               : break;
    }
  }
  return count;
}

auto StgStageScript::ObjShot_SetAngleRounding(int id, double angle) -> void {
  shot_call(id, [&](auto&) {
    stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).angle_rounding = angle;
  });
}

auto StgStageScript::ObjShot_SetIntersectionScaleX(int id, double scale) -> void {
  shot_call(id, [&](auto&) { stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).scale_x = scale; });
}

auto StgStageScript::ObjShot_SetIntersectionScaleY(int id, double scale) -> void {
  shot_call(id, [&](auto&) { stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).scale_y = scale; });
}

auto StgStageScript::ObjShot_SetPenetrateShotEnable(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).penetrate_shot = enable;
  });
}

auto StgStageScript::ObjCrLaser_SetAngleSmoothness(int id, int amount) -> void {
  shot_call(id, [&](auto& shot) {
    if (shot.form() != ShotViewType::Beam::curve) return;
    stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).smooth = amount;
  });
}

auto StgStageScript::ObjCrLaser_SetTipConnecting(int id, bool enable) -> void {
  shot_call(id, [&](auto& shot) {
    if (shot.form() != ShotViewType::Beam::curve) return;
    stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).tip_connect = enable;
  });
}

auto StgStageScript::ObjCrLaser_SetUniformMotionEnable(int id, bool enable) -> void {
  shot_call(id, [&](auto& shot) {
    if (shot.form() != ShotViewType::Beam::curve) return;
    stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).uniform_motion = enable;
  });
}

auto StgStageScript::ObjStLaser_SetAngularVelocity(int id, double turn) -> void {
  shot_call(id, [&](auto& shot) {
    if (shot.form() != ShotViewType::Beam::straight) return;
    stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).laser_turn = turn;
  });
}

auto StgStageScript::GetAllItemID() -> ScriptValue {
  auto* items{stage_controller_ ? stage_controller_->get_item_manager() : nullptr};
  return items ? object_ids(items->active_ids()) : object_ids({});
}

auto StgStageScript::SetEnemyAutoDeleteClip(int l, int t, int r, int b) -> void {
  if (stage_controller_)
    if (auto* m = stage_controller_->get_enemy_manager())
      m->delete_clip = {
        -static_cast<double>(l), -static_cast<double>(t), static_cast<double>(r), static_cast<double>(b)
      };
}

auto StgStageScript::SetItemAutoDeleteClip(double l, double t, double r, double b) -> void {
  if (stage_controller_)
    if (auto* m = stage_controller_->get_item_manager()) m->clip.emplace(l, t, r, b);
}

auto StgStageScript::ObjItem_IsMoveToPlayer(int id) -> bool {
  if (!obj_manager_) return false;
  auto& m = object_table();
  return m.is_item_slot(static_cast<unsigned>(id)) && m.items_.flags[m.row_index(static_cast<unsigned>(id))].attract;
}

auto StgStageScript::ObjItem_SetMoveToPlayer(int id, bool enable) -> void {
  if (!obj_manager_) return;
  auto& m = object_table();
  if (m.is_item_slot(static_cast<unsigned>(id))) {
    m.items_.flags[m.row_index(static_cast<unsigned>(id))].attract = enable;
    if (auto* move = stage_objects().movement_at(id)) move->refresh();
    if (auto* manager = stage_controller_ ? stage_controller_->get_item_manager() : nullptr)
      manager->notify_move(id, enable, enable ? 4 : 2);
  }
}

auto StgStageScript::ObjItem_SetAutoCollectEnableFlags(int id, int flags) -> void {
  if (!obj_manager_ || !stage_controller_) return;
  auto& m = object_table();
  if (m.is_item_slot(static_cast<unsigned>(id))) {
    m.items_.flags[m.row_index(static_cast<unsigned>(id))].permit = (flags & 15) != 0;
    if (auto* items = stage_controller_->get_item_manager()) items->options(id).mask = flags & 15;
  }
}

auto StgStageScript::ObjItem_SetIntersectionEnable(int id, bool enable) -> void {
  if (stage_controller_ && obj_manager_ && object_table().is_item_slot(static_cast<unsigned>(id)))
    if (auto* items = stage_controller_->get_item_manager()) items->options(id).intersection = enable;
}

auto StgStageScript::ObjMove_GetPosition(int id) -> std::vector<double> {
  return {Func_ObjMove_GetX(id), Func_ObjMove_GetY(id)};
}

auto StgStageScript::ObjMove_CancelMovement(int id) -> void {
  if (obj_manager_)
    if (auto* m = stage_objects().movement_at(id)) m->cancel_movement();
}

auto StgStageScript::ObjStLaser_GetPermitExpand(int id) -> bool {
  if (!obj_manager_) return false;
  ShotViewType shot(stage_objects(), id);
  return shot.form() == ShotViewType::Beam::straight && !stage_objects().fixed_laser.contains(id);
}

auto StgStageScript::ObjStLaser_SetPermitExpand(int id, bool enable) -> void {
  if (!obj_manager_) return;
  ShotViewType shot(stage_objects(), id);
  if (shot.form() != ShotViewType::Beam::straight) return;
  if (enable) stage_objects().fixed_laser.erase(id);
  else stage_objects().fixed_laser.insert(id);
}

auto StgStageScript::ObjItem_SetAutoDelete(int id, bool enable) -> void {
  if (stage_controller_ && obj_manager_ && object_table().is_item_slot(static_cast<unsigned>(id)))
    if (auto* items = stage_controller_->get_item_manager()) items->options(id).auto_delete = enable;
}

auto StgStageScript::ObjShot_GetIntersectionEnable(int id) -> bool {
  if (!obj_manager_) return false;
  ShotViewType obj(stage_objects(), id);
  return obj.valid() && obj.data.rules[obj.row].collision;
}

auto StgStageScript::ObjShot_SetGrazeFrame(int id, int frame) -> void {
  if (!obj_manager_) return;
  ShotViewType obj(stage_objects(), id);
  if (obj.valid()) obj.data.graze[obj.row] = frame;
}

auto StgStageScript::ObjMove_SetSpeedXY(int id, double x, double y) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (!obj_manager_) return;
  if (auto* m = stage_objects().movement_at(id)) {
    auto* p = m->get_pattern();
    if (p && p->type_code() == MovePattern::TYPE_ANGLE) {
      p->set_speed_value(std::hypot(x, y));
      p->set_direction_angle(math::atan2(y, x) * 180. / std::numbers::pi);
      return;
    }
    if (!p || p->type_code() != MovePattern::TYPE_XY) m->set_pattern({m, MovePattern::TYPE_XY});
    p = m->get_pattern();
    p->set_speed_x(x);
    p->set_speed_y(y);
  }
}

auto StgStageScript::ObjMove_SetSpeedX(int id, double x) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (!obj_manager_) return;
  if (auto* m = stage_objects().movement_at(id)) {
    if (auto* p = m->get_pattern(); p && p->type_code() == MovePattern::TYPE_XY) return p->set_speed_x(x);
    ObjMove_SetSpeedXY(id, x, ObjMove_GetSpeedY(id));
  }
}

auto StgStageScript::ObjMove_SetSpeedY(int id, double y) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (!obj_manager_) return;
  if (auto* m = stage_objects().movement_at(id)) {
    if (auto* p = m->get_pattern(); p && p->type_code() == MovePattern::TYPE_XY) return p->set_speed_y(y);
    ObjMove_SetSpeedXY(id, ObjMove_GetSpeedX(id), y);
  }
}

auto StgStageScript::ObjMove_GetSpeedX(int id) -> double {
  if (!obj_manager_) return 0;
  auto* m = stage_objects().movement_at(id);
  return m && m->get_pattern() ? m->get_pattern()->velocity().x : 0.;
}

auto StgStageScript::ObjMove_GetSpeedY(int id) -> double {
  if (!obj_manager_) return 0;
  auto* m = stage_objects().movement_at(id);
  return m && m->get_pattern() ? m->get_pattern()->velocity().y : 0.;
}

auto StgStageScript::SetPlayerRebirthPosition(double x, double y) -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->rebirth_position = Position{x, y};
}

auto StgStageScript::SetPlayerShootdownEventEnable(bool enable) -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->notify_shootdown = enable;
}

auto StgStageScript::SetPlayerInvincibleGraze(bool enable) -> void {
  if (stage_controller_)
    if (auto* player{stage_controller_->borrow_player()}) player->set_invincible_graze(enable);
}

auto StgStageScript::SetPlayerIntersectionEraseShot(bool enable) -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->erase_on_contact = enable;
}

auto StgStageScript::GetAllShotID(int target) -> ScriptValue {
  auto* manager{stage_controller_ ? stage_controller_->get_shot_manager() : nullptr};
  return manager ? object_ids(manager->shot_ids(shot_owner(target))) : object_ids({});
}

auto StgStageScript::ObjEnemy_SetDamageRateByShotDataID(int id, int data_id, double rate) -> void {
  if (obj_manager_)
    if (auto* enemy{as_stg<StgEnemyObject>(get_object_pointer(id))}) enemy->set_shot_data_rate(data_id, rate);
}

auto StgStageScript::ObjEnemy_SetMaximumDamage(int id, double damage) -> void {
  if (obj_manager_)
    if (auto* enemy{as_stg<StgEnemyObject>(get_object_pointer(id))}) enemy->set_maximum_damage(damage);
}

auto StgStageScript::ObjEnemy_SetAutoDelete(int id, bool enable) -> void {
  if (obj_manager_)
    if (auto p = as_stg_shared<StgEnemyObject>(object_table().acquire(static_cast<unsigned>(id))))
      p->auto_delete = enable;
}

auto StgStageScript::ObjEnemy_SetEnableIntersectionPositionFetching(int id, bool enable) -> void {
  if (obj_manager_)
    if (auto p = as_stg_shared<StgEnemyObject>(object_table().acquire(static_cast<unsigned>(id))))
      p->fetch_position = enable;
}

auto StgStageScript::ObjEnemyBossScene_SetUnloadCache(int id, bool enable) -> void {
  if (obj_manager_)
    if (auto p = as_stg_shared<StgEnemyBossSceneObject>(object_table().acquire(static_cast<unsigned>(id))))
      p->unload_cache = enable;
}

auto StgStageScript::ObjItem_SetDefaultCollectMovement(int id, bool enable) -> void {
  if (stage_controller_ && obj_manager_ && object_table().is_item_slot(static_cast<unsigned>(id)))
    if (auto* items = stage_controller_->get_item_manager()) items->options(id).default_motion = enable;
}

auto StgStageScript::ObjMove_SetProcessMovement(int id, bool enable) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (obj_manager_)
    if (auto* m = stage_objects().movement_at(id)) m->process_movement = enable;
}

auto StgStageScript::CreateShotC1(double x, double y, double sx, double sy, double angle, int image, int delay) -> int {
  auto id = number<int>(Func_CreateShotB1({x, y, sx, sy, image, delay}));
  if (obj_manager_ && id >= 0)
    if (auto* m = stage_objects().movement_at(id))
      if (auto* p = m->get_pattern()) {
        p->set_rotation({.angle = angle});
        m->refresh();
      }
  return id;
}

auto StgStageScript::CreateShotC2(
  double x,
  double y,
  double sx,
  double sy,
  double ax,
  double ay,
  double mx,
  double my,
  double angle,
  double velocity,
  int    image,
  int    delay
) -> int {
  auto id = number<int>(Func_CreateShotB2({x, y, sx, sy, ax, ay, mx, my, image, delay}));
  if (obj_manager_ && id >= 0)
    if (auto* m = stage_objects().movement_at(id)) {
      if (auto* p = m->get_pattern()) {
        p->set_rotation({.angle = angle, .velocity = velocity});
        m->refresh();
      }
    }
  return id;
}

auto StgStageScript::ObjShot_SetIntersectionScaleXY(int id, double scale) -> void {
  ObjShot_SetIntersectionScaleXY(id, scale, scale);
}

auto StgStageScript::ObjShot_SetSpinAngularVelocity(int id, double spin) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() == ShotViewType::Beam::normal) obj.data.spin[obj.row] = spin;
  });
}

auto StgStageScript::ObjStLaser_SetEndPosition(int id, double x, double y) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    double dx = x - obj.get_position_x(), dy = y - obj.get_position_y();
    auto&  beam                = obj.data.lasers;
    beam.direction[obj.slot()] = math::atan2(dy, dx) * 180. / std::numbers::pi;
    beam.set_length(obj.slot(), number<int>(std::hypot(dx, dy)));
    auto& style     = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    style.extension = 0;
    style.limit     = 0;
    style.length    = -1;
  });
}

auto StgStageScript::ObjStLaser_GetEndPosition(int id) -> std::vector<double> {
  std::vector<double> point(2);
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    auto& beam                = obj.data.lasers;
    auto  a                   = beam.direction[obj.slot()] * std::numbers::pi / 180.;
    auto const [sine, cosine] = simd::sincos(a);
    point[0]                  = obj.get_position_x() + beam.length[obj.slot()] * cosine;
    point[1]                  = obj.get_position_y() + beam.length[obj.slot()] * sine;
  });
  return point;
}

auto StgStageScript::ObjShot_SetIntersectionScaleXY(int id, double x, double y) -> void {
  shot_call(id, [&](auto&) {
    auto& s   = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.scale_x = x;
    s.scale_y = y;
  });
}

auto StgStageScript::ObjShot_SetFixedAngle(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.fixed = stg::override_with(enable);
  });
}

auto StgStageScript::ObjShot_SetPositionRounding(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s    = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.rounding = stg::override_with(enable);
  });
}

auto StgStageScript::ObjShot_SetFrameDeleteType(int id, int type) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    using enum stg::Removal;
    if (type == TYPE_IMMEDIATE) s.expiry = immediate;
    if (type == TYPE_ITEM) s.expiry = to_item;
    if (type == TYPE_FADE) s.expiry = fade;
  });
}

auto StgStageScript::ObjShot_SetEnemyIntersectionInvalidFrame(int id, int frame) -> void {
  shot_call(id, [&](auto&) {
    auto& s        = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.hit_interval = frame;
  });
}

auto StgStageScript::ObjShot_SetDelayAlphaParameter(int id, double x, double y, double z) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.alpha = {x, y, z, s.alpha.lerp};
  });
}

auto StgStageScript::ObjShot_SetDelayAngularVelocity(int id, double velocity) -> void {
  shot_call(id, [&](auto&) {
    auto& s       = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.custom_spin = true;
    s.velocity    = velocity;
  });
}

auto StgStageScript::ObjShot_SetDelayBlendType(int id, int blend) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.blend = blend;
  });
}

auto StgStageScript::ObjShot_SetDelayColor(int id, std::int64_t color) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.tint  = static_cast<unsigned>(color);
  });
}

auto StgStageScript::ObjShot_SetDelayColoringEnable(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s     = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.color_mix = enable;
  });
}

auto StgStageScript::ObjShot_SetDelayGraphic(int id, int image) -> void {
  shot_call(id, [&](auto&) {
    auto& s   = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.graphic = image;
  });
}

auto StgStageScript::ObjShot_SetDelayMode(int id, int mode, int scale, int alpha) -> void {
  shot_call(id, [&](auto&) {
    auto& s      = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.mode       = mode;
    s.size.lerp  = scale;
    s.alpha.lerp = alpha;
  });
}

auto StgStageScript::ObjShot_SetDelayMotionEnable(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.move  = enable;
  });
}

auto StgStageScript::ObjShot_SetDelayScaleParameter(int id, double x, double y, double z) -> void {
  shot_call(id, [&](auto&) {
    auto& s       = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.custom_size = true;
    s.size        = {.start = x, .end = y, .rate = z, .lerp = s.size.lerp};
  });
}

auto StgStageScript::ObjShot_SetDelayScalingEnable(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s     = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.scale_mix = enable;
  });
}

auto StgStageScript::ObjLaser_SetExtendRate(int id, double rate) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() == ShotViewType::Beam::normal) return;
    auto& s     = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.extension = static_cast<float>(rate);
  });
}

auto StgStageScript::ObjLaser_SetMaxLength(int id, int limit) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() == ShotViewType::Beam::normal) return;
    auto& s = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.limit = limit;
  });
}

auto StgStageScript::ObjStLaser_SetEnd(int id, bool enable) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    auto& s = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.end   = enable;
  });
}

auto StgStageScript::ObjStLaser_SetEndGraphic(int id, int image) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    auto& s       = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.end_graphic = image;
  });
}

auto StgStageScript::ObjStLaser_SetDelayScale(int id, double x, double y) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    auto& s    = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    s.source_x = x;
    s.source_y = y;
  });
}

auto StgStageScript::pattern_shot(int id) -> ShotPattern* {
  if (!obj_manager_) return nullptr;
  auto& patterns = stage_objects().patterns;
  auto  it       = patterns.find(id);
  if (it == patterns.end()) return nullptr;
  if (
    !object_table().is_existing_object(static_cast<unsigned>(id))
    || !stage_objects().valid_ticket(static_cast<unsigned>(id), it->second.ticket)
  ) {
    patterns.erase(it);
    return nullptr;
  }
  return &it->second.pattern;
}

auto StgStageScript::ObjPatternShot_Fire(int id) -> void { ObjPatternShot_FireReturn(id); }

auto StgStageScript::ObjPatternShot_SetShotParent(int id, int value) -> void {
  if (auto* p = pattern_shot(id)) p->shot_parent = value;
}

auto StgStageScript::ObjPatternShot_SetAutoDelete(int id, bool value) -> void {
  if (auto* p = pattern_shot(id)) p->auto_delete = value;
}

auto StgStageScript::ObjPatternShot_SetDelay(int id, int value) -> void {
  if (auto* p = pattern_shot(id)) p->delay = value;
}

auto StgStageScript::ObjPatternShot_SetExtraData(int id, double value) -> void {
  if (auto* p = pattern_shot(id)) p->extra = value;
}

auto StgStageScript::ObjPatternShot_SetBasePoint(int id, double x, double y) -> void {
  if (auto* p = pattern_shot(id)) {
    p->x = x;
    p->y = y;
  }
}

auto StgStageScript::ObjPatternShot_SetBasePointOffset(int id, double x, double y) -> void {
  if (auto* p = pattern_shot(id)) {
    p->offset_x = x;
    p->offset_y = y;
  }
}

auto StgStageScript::ObjPatternShot_SetBasePointOffsetCircle(int id, double angle, double radius) -> void {
  auto a                    = angle * std::numbers::pi / 180.;
  auto const [sine, cosine] = simd::sincos(a);
  ObjPatternShot_SetBasePointOffset(id, radius * cosine, radius * sine);
}

auto StgStageScript::ObjPatternShot_SetLaserParameter(int id, int width, int length) -> void {
  if (auto* p = pattern_shot(id)) {
    p->width  = width;
    p->length = length;
  }
}

auto StgStageScript::ObjPatternShot_AddTransform(int id, int act, double first, std::span<ScriptValue const> args)
  -> void {
  if (auto* p = pattern_shot(id))
    ObjPatternShot_SetTransform(id, static_cast<int>(p->transforms.size()), act, first, args);
}

auto
StgStageScript::ObjPatternShot_SetTransform(int id, int slot, int act, double first, std::span<ScriptValue const> args)
  -> void {
  auto* p = pattern_shot(id);
  if (!p || slot < 0 || slot >= StgShotManager::shot_max) return;
  auto index = static_cast<std::size_t>(slot);
  if (index >= p->transforms.size()) p->transforms.resize(index + 1);
  auto& t = p->transforms[index];
  t       = {.act = act, .params = {first}};
  for (std::size_t i{}; i < args.size() && i + 1 < t.params.size(); ++i) t.params[i + 1] = args[i].as_real(true);
}

auto StgStageScript::ObjPatternShot_Create() -> int {
  if (!obj_manager_) return ID_INVALID;
  int id = Obj_Create();
  if (id >= 0) {
    auto object                  = object_table().get_object(id);
    object->type_object_         = std::to_underlying(StgStageConstant::OBJ_SHOT_PATTERN);
    stage_objects().patterns[id] = {.ticket = stage_objects().slot_ticket(static_cast<unsigned>(id)), .pattern = {}};
  }
  return id;
}

auto StgStageScript::ObjPatternShot_FireReturn(int id) -> ScriptValue {
  std::vector<int> ids;
  auto*            p = pattern_shot(id);
  if (!p || p->image < 0 || p->way <= 0 || p->stack <= 0 || !stage_controller_) return object_ids(ids);
  auto const pattern = *p;
  int        kind    = pattern.kind;
  if (kind < 0 || kind > 16) return object_ids(ids);
  auto* manager = stage_controller_->get_shot_manager();
  auto  info    = stage_controller_->get_stage_information();
  if (!manager || !info) return object_ids(ids);
  auto rng = info->get_mersenne_twister();
  auto x   = (pattern.x == ShotPattern::reset ? Func_ObjMove_GetX(pattern.parent) : pattern.x) + pattern.offset_x;
  auto y   = (pattern.y == ShotPattern::reset ? Func_ObjMove_GetY(pattern.parent) : pattern.y) + pattern.offset_y;
  constexpr double rad  = std::numbers::pi / 180;
  double           base = pattern.angle;
  if (stage_controller_->borrow_player() && ((kind < 10 && kind % 2) || kind == 14 || kind == 16))
    base += math::atan2(Func_GetPlayerY() - y, Func_GetPlayerX() - x) / rad;
  int  ways = pattern.way, stacks = pattern.stack;
  bool stack_first = kind == 4 || kind == 5 || kind >= 15;
  int  count       = kind == 8 || kind == 9 ? 1 : stacks;
  for (int outer{}; outer < (stack_first ? count : ways); ++outer)
    for (int inner{}; inner < (stack_first ? ways : count); ++inner) {
      if (manager->get_shot_count_all() >= StgShotManager::shot_max) return object_ids(ids);
      int    i = stack_first ? inner : outer, j = stack_first ? outer : inner;
      double u      = stacks > 1 ? static_cast<double>(j) / (stacks - 1) : 0.;
      double speed  = pattern.speed + (pattern.last - pattern.speed) * u;
      double spoke  = 360. * i / ways;
      double angle  = base + spoke + j * pattern.spread;
      double radius = pattern.radius;
      if (kind <= 1) angle = base + (i - (ways - 1) * .5) * pattern.spread;
      else if (kind == 4 || kind == 5) {
        double shift = j - (stacks - 1) * .5;
        angle        = base + spoke + shift * pattern.spread;
        // The original odd arrow can extend beyond last at the outermost pair.
        double delta = stacks <= 2 ? 0. : std::floor(std::abs(shift)) / ranges::max(1, stacks / 2 - 1);
        speed        = pattern.speed + (pattern.last - pattern.speed) * delta;
      } else if (kind == 6 || kind == 7) {
        double     end      = spoke + 360. * std::round(pattern.spread) / ways;
        auto const first    = simd::sincos(spoke * rad);
        auto const last     = simd::sincos(end * rad);
        auto const fraction = static_cast<double>(j) / stacks;
        auto const dx       = std::lerp(first.cosine, last.cosine, fraction);
        auto const dy       = std::lerp(first.sine, last.sine, fraction);
        angle               = base - math::atan2(dy, dx) / rad;
        radius             *= std::hypot(dx, dy);
        speed               = pattern.speed * std::hypot(dx, dy);
      } else if (kind == 8 || kind == 9) {
        if (pattern.speed == 0) return object_ids(ids);
        double t              = (spoke + pattern.spread) * rad;
        auto const [sine, dx] = simd::sincos(t);
        auto const dy         = pattern.last / pattern.speed * sine;
        angle                 = base + math::atan2(dy, dx) / rad;
        radius               *= std::hypot(dx, dy);
        speed                 = pattern.speed * std::hypot(dx, dy);
      } else if (kind >= 10 && kind <= 12) {
        if (kind != 10 || stacks == 1) speed = pattern.speed + (pattern.last - pattern.speed) * rng->get_real(0., 1.);
        if (kind != 11) angle = base + rng->get_real(-pattern.spread, pattern.spread);
      } else if (kind == 13 || kind == 14) {
        double t              = pattern.spread * rad * .5;
        auto const [sine, dx] = simd::sincos(t);
        auto const dy         = sine * (ways > 1 ? 1. - 2. * i / (ways - 1) : 0.);
        angle                 = base + math::atan2(dy, dx) / rad;
        radius               *= std::hypot(dx, dy);
        speed                *= std::hypot(dx, dy);
      } else if (kind >= 15) {
        speed = pattern.speed + (pattern.last - pattern.speed) * math::sin(std::numbers::pi * j / stacks);
        angle = base + spoke + 360. * j * std::round(pattern.spread) / ways / stacks;
      }
      auto const [sine, cosine] = simd::sincos(angle * rad);
      auto const px = x + radius * cosine, py = y + radius * sine;
      int        shot{};
      switch (classic_stage_type(pattern.shot)) {
      case OBJ_SHOT:
        shot = number<int>(Func_CreateShotA1(
          {px, py, speed, angle, static_cast<double>(pattern.image), static_cast<double>(pattern.delay)}
        ));
        break;
      case OBJ_LOOSE_LASER:
        shot = number<int>(
          Func_CreateLooseLaserA1({px, py, speed, angle, pattern.length, pattern.width, pattern.image, pattern.delay})
        );
        break;
      case OBJ_STRAIGHT_LASER:
        shot = number<int>(Func_CreateStraightLaserA1(
          {px, py, 0., pattern.length, pattern.width, std::numeric_limits<int>::max(), pattern.image, pattern.delay}
        ));
        if (shot >= 0) {
          Func_ObjMove_SetSpeed({shot, speed});
          Func_ObjMove_SetAngle({shot, angle});
        }
        break;
      case OBJ_CURVE_LASER:
        shot = number<int>(
          Func_CreateCurveLaserA1({px, py, speed, angle, pattern.length, pattern.width, pattern.image, pattern.delay})
        );
        break;
      default: return object_ids(ids);
      }
      if (shot < 0) return object_ids(ids);
      Func_ObjRender_SetBlendType({shot, pattern.blend});
      if (pattern.shot_parent >= 0) ObjMoveParent_AddChild(pattern.shot_parent, shot);
      if (!pattern.transforms.empty())
        stage_objects().shot_extras().styles.get(static_cast<unsigned>(shot)).transforms = pattern.transforms;
      ids.push_back(shot);
    }
  return object_ids(ids);
}

auto StgStageScript::ObjPatternShot_SetAngle(int id, double angle, double spread) -> void {
  if (auto* p = pattern_shot(id)) {
    p->angle  = angle;
    p->spread = spread;
  }
}

auto StgStageScript::ObjPatternShot_SetGraphic(int id, int image) -> void {
  if (auto* p = pattern_shot(id)) { p->image = image; }
}

auto StgStageScript::ObjPatternShot_SetInitialBlendMode(int id, int blend) -> void {
  if (auto* p = pattern_shot(id)) { p->blend = blend; }
}

auto StgStageScript::ObjPatternShot_SetParentObject(int id, int parent) -> void {
  if (auto* p = pattern_shot(id)) { p->parent = parent; }
}

auto StgStageScript::ObjPatternShot_SetPatternType(int id, int kind) -> void {
  if (auto* p = pattern_shot(id)) { p->kind = kind; }
}

auto StgStageScript::ObjPatternShot_SetShootRadius(int id, double radius) -> void {
  if (auto* p = pattern_shot(id)) { p->radius = radius; }
}

auto StgStageScript::ObjPatternShot_SetShotCount(int id, int way, int stack) -> void {
  if (auto* p = pattern_shot(id)) {
    p->way   = way;
    p->stack = stack;
  }
}

auto StgStageScript::ObjPatternShot_SetShotType(int id, int type) -> void {
  if (auto* p = pattern_shot(id)) { p->shot = type; }
}

auto StgStageScript::ObjPatternShot_SetSpeed(int id, double speed, double last) -> void {
  if (auto* p = pattern_shot(id)) {
    p->speed = speed;
    p->last  = last;
  }
}

auto StgStageScript::ObjCrLaser_SetTipCapping(int id, bool enable) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() == ShotViewType::Beam::curve)
      stage_objects().shot_extras().styles.get(static_cast<unsigned>(id)).cap = enable;
  });
}

auto StgStageScript::CreateShotA2(
  double x,
  double y,
  double speed,
  double angle,
  double accel,
  double limit,
  double turn,
  int    image,
  int    delay
) -> int {
  auto id = number<int>(Func_CreateShotA2({x, y, speed, angle, accel, limit, image, delay}));
  if (id != ID_INVALID) Func_ObjMove_SetAngularVelocity({id, turn});
  return id;
}

auto StgStageScript::ObjMove_SetDestAtFrame(int id, double x, double y, int frames, int mode) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (!obj_manager_) return;
  if (auto* obj = stage_objects().movement_at(id)) {
    stg::MovePattern pattern(obj, stg::MovePattern::TYPE_LINE);
    pattern.set_at_frame(
      {x, y}, {.frames = static_cast<double>(ranges::max(1, frames)), .easing = mode == 0 ? -1 : mode}
    );
    obj->set_pattern(pattern);
  }
}

auto StgStageScript::ObjMove_AddPatternA5(
  int    id,
  int    frame,
  double speed,
  double angle,
  double accel,
  double limit,
  double turn,
  double ramp,
  double cap,
  int    image,
  int    relative
) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (!obj_manager_) return;
  auto* body = stage_objects().movement_at(id);
  if (!body) return;
  StgMovePattern p(body, StgMovePattern::TYPE_ANGLE);
  p.set_speed_value(speed);
  p.set_direction_angle(angle);
  p.set_acceleration(accel);
  p.set_max_speed(limit);
  p.set_angular_velocity(turn);
  p.set_angular_ramp({.acceleration = ramp, .limit = cap});
  p.set_shot_data_id(image);
  if (frame && relative >= 0 && stage_objects().movement_at(relative)) {
    p.set_relative_object_id(relative);
    p.set_relative_generation(stage_objects().slot_ticket(static_cast<unsigned>(relative)).generation);
  }
  p.extended();
  body->add_pattern(frame, p);
  if (!frame && relative >= 0) {
    if (auto* other = stage_objects().movement_at(relative)) {
      double const dx = other->get_position_x() - body->get_position_x();
      double const dy = other->get_position_y() - body->get_position_y();
      body->set_direction_angle(body->get_direction_angle() + math::atan2(dy, dx) * 180. / std::numbers::pi);
    }
  }
}

auto StgStageScript::ObjMove_AddPatternD2(int id, int frame, double x, double y, double duration) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  ObjMove_AddPatternD2(id, frame, x, y, duration, 0);
}

auto StgStageScript::ObjMove_AddPatternD2(int id, int frame, double x, double y, double duration, int mode) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (!obj_manager_) return;
  auto* body = stage_objects().movement_at(id);
  if (!body) return;
  StgMovePattern p(body, StgMovePattern::TYPE_LINE);
  p.reserve_line({x, y}, {.frames = duration, .easing = mode});
  p.extended();
  body->add_pattern(frame, p);
}

auto StgStageScript::ObjCrLaser_GetNodePointerList(int id) -> ScriptValue {
  auto* types{get_default_script_type_manager()};
  auto* type{types->get_array_type(types->get_int_type())};
  auto  ids{ScriptValue::from_cell(script::Value::sequence(type))};
  shot_call(id, [&](auto& beam) {
    if (beam.form() != ShotViewType::Beam::curve) return;
    auto& extra       = stage_objects().shot_extras().styles.get(static_cast<unsigned>(id));
    extra.track_nodes = true;
    while (extra.nodes.size() < beam.history().size())
      extra.nodes.push_back({.handle = ++stage_objects().node_serial, .angle = beam.motion()->get_direction_angle()});
    for (auto const& n: extra.nodes) ids.append(type, ScriptValue::integer(n.handle));
  });
  return ids;
}

auto StgStageScript::ObjCrLaser_GetNodePosition(int id, std::int64_t handle) -> std::vector<double> {
  auto invalid = object_table().device ? object_table().device->invalid_position : std::array<double, 2>{};
  std::vector<double> out{invalid[0], invalid[1]};
  shot_call(id, [&](auto& beam) {
    if (beam.form() != ShotViewType::Beam::curve) return;
    auto* style = stage_objects().shot_extras().styles.find(static_cast<unsigned>(id));
    if (!style) return;
    auto index = style->find_node(handle);
    if (index >= style->nodes.size() || index >= beam.history().size()) return;
    auto pos = beam.history()[index];
    out      = {pos.x, pos.y};
  });
  return out;
}

auto StgStageScript::ObjCrLaser_SetNodePosition(int id, std::int64_t handle, double x, double y) -> void {
  shot_call(id, [&](auto& beam) {
    if (beam.form() != ShotViewType::Beam::curve) return;
    auto* style = stage_objects().shot_extras().styles.find(static_cast<unsigned>(id));
    if (!style) return;
    auto index = style->find_node(handle);
    if (index >= style->nodes.size() || index >= beam.history().size()) return;
    beam.history()[index] = {.x = x, .y = y};
  });
}

auto StgStageScript::ObjCrLaser_SetNodeWidthScale(int id, std::int64_t handle, double width) -> void {
  shot_call(id, [&](auto& beam) {
    if (beam.form() != ShotViewType::Beam::curve) return;
    auto* style = stage_objects().shot_extras().styles.find(static_cast<unsigned>(id));
    if (!style) return;
    auto index = style->find_node(handle);
    if (index >= style->nodes.size() || index >= beam.history().size()) return;
    if (std::isfinite(width)) style->nodes[index].width = static_cast<float>(width);
  });
}

auto StgStageScript::ObjMove_GetParent(int id) -> int {
  if (!obj_manager_) return ID_INVALID;
  auto& w     = stage_objects();
  auto* child = w.resolve_motion(w.motion_key(id));
  return child && w.find_parent(child->parent_id) ? child->parent_id : ID_INVALID;
}

auto StgStageScript::ObjMove_GetDistanceFromParent(int id) -> double {
  if (!obj_manager_) return 0.;
  auto& w     = stage_objects();
  auto* child = w.resolve_motion(w.motion_key(id));
  if (!child) return 0.;
  auto x = child->get_position_x(), y = child->get_position_y();
  if (auto* p = w.find_parent(child->parent_id)) {
    auto* target = w.resolve_motion(p->target);
    x           -= (target ? target->get_position_x() : 0.) + p->offset.x;
    y           -= (target ? target->get_position_y() : 0.) + p->offset.y;
  }
  return std::hypot(x, y);
}

auto StgStageScript::ObjMove_GetAngleFromParent(int id) -> double {
  if (!obj_manager_) return 0.;
  auto& w     = stage_objects();
  auto* child = w.resolve_motion(w.motion_key(id));
  if (!child) return 0.;
  auto x = child->get_position_x(), y = child->get_position_y();
  if (auto* p = w.find_parent(child->parent_id)) {
    auto* target = w.resolve_motion(p->target);
    x           -= (target ? target->get_position_x() : 0.) + p->offset.x;
    y           -= (target ? target->get_position_y() : 0.) + p->offset.y;
  }
  return std::fmod(360. + math::atan2(y, x) * 180. / std::numbers::pi, 360.);
}

auto StgStageScript::ObjMoveParent_GetParentObject(int id) -> int {
  if (!obj_manager_) return ID_INVALID;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  return p && w.resolve_motion(p->target) ? p->target.id : ID_INVALID;
}

auto StgStageScript::ObjMoveParent_GetTransformScaleX(int id) -> double {
  if (obj_manager_)
    if (auto* p = stage_objects().find_parent(id)) return p->scale_x;
  return 0.;
}

auto StgStageScript::ObjMoveParent_SetTransformScaleX(int id, double scale) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->scale_x = scale;
}

auto StgStageScript::ObjMoveParent_GetTransformScaleY(int id) -> double {
  if (obj_manager_)
    if (auto* p = stage_objects().find_parent(id)) return p->scale_y;
  return 0.;
}

auto StgStageScript::ObjMoveParent_SetTransformScaleY(int id, double scale) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->scale_y = scale;
}

auto StgStageScript::ObjMoveParent_SetTransformAngularVelocity(int id, double value) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->velocity = value;
}

auto StgStageScript::ObjMoveParent_SetTransformAngularAcceleration(int id, double value) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->acceleration = value;
}

auto StgStageScript::ObjMoveParent_SetTransformAngularMaxVelocity(int id, double value) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->limit = value;
}

auto StgStageScript::ObjMoveParent_SetChildMotionEnable(int id, bool enable) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->move_child = enable;
}

auto StgStageScript::ObjMoveParent_ResetTransformation(int id) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->angle   = 0.;
  p->scale_x = p->scale_y = 1.;
}

auto StgStageScript::ObjMoveParent_SetPositionOffsetCircle(int id, double angle, double radius) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  auto a                    = angle * std::numbers::pi / 180.;
  auto const [sine, cosine] = simd::sincos(a);
  p->offset                 = {radius * cosine, radius * sine};
}

auto StgStageScript::ObjMoveParent_TransferChildren(int id, int to) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  if (id == to || !w.find_parent(to)) return;
  auto const children = p->children;
  for (auto key: children)
    if (w.resolve_motion(key)) ObjMoveParent_AddChild(to, key.id);
}

auto StgStageScript::ObjMoveParent_Create() -> int {
  if (!obj_manager_ || !check_run_in_main_thread()) return ID_INVALID;
  int id = Obj_Create();
  if (id < 0) return id;
  auto& w = stage_objects();
  if (auto* obj = get_object_pointer(id)) obj->type_object_ = std::to_underlying(StgStageConstant::OBJ_MOVE_PARENT);
  auto& p = w.parents[id];
  if (auto* old = w.resolve_motion(p.target)) std::erase(old->dependents, id);
  w.clear_children(p);
  p       = {};
  p.owner = w.motion_key(id);
  return id;
}

auto StgStageScript::ObjMoveParent_AddChild(int id, int child) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  auto  key  = w.motion_key(child);
  auto* body = w.resolve_motion(key);
  if (
    !body || (stage_controller_ && child == w.get_player_object_id()) || child == p->target.id || body->parent_id == id
  )
    return;
  w.remove_parent(child);
  body->parent_id = id;
  p->children.push_back(key);
  w.set_relative(*p, *body);
}

auto StgStageScript::ObjMoveParent_RemoveChildren(int id) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  w.clear_children(*p);
}

auto StgStageScript::ObjMoveParent_GetChildren(int id) -> ScriptValue {
  std::vector<int> result;
  if (obj_manager_) {
    auto& w = stage_objects();
    if (auto* p = w.find_parent(id))
      for (auto key: p->children)
        if (w.resolve_motion(key)) result.push_back(key.id);
  }
  return object_ids(result);
}

auto StgStageScript::ObjMoveParent_SetParentObject(int id, int target) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  if (!w.resolve_motion(w.motion_key(target))) return;
  if (auto* old = w.resolve_motion(p->target)) std::erase(old->dependents, id);
  p->target   = w.motion_key(target);
  p->position = {};
  if (auto* body = w.resolve_motion(p->target)) {
    if (body->parent_id == id) w.remove_parent(target);
    std::erase(body->dependents, id);
    body->dependents.push_back(id);
    p->position = {body->get_position_x(), body->get_position_y()};
  }
}

auto StgStageScript::ObjMoveParent_SetPositionOffset(int id, double x, double y) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->offset = {x, y};
}

auto StgStageScript::ObjMoveParent_SetAutoDelete(int id, bool enable) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->auto_delete = enable;
}

auto StgStageScript::ObjMoveParent_SetAutoDeleteChildren(int id, bool enable) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->delete_children = enable;
}

auto StgStageScript::ObjMoveParent_SetTransformScale(int id, double scale) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->scale_x = p->scale_y = scale;
}

auto StgStageScript::ObjMoveParent_SetTransformScale(int id, double x, double y) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->scale_x = x;
  p->scale_y = y;
}

auto StgStageScript::ObjMoveParent_SetTransformOrder(int id, int order) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->order = order;
}

auto StgStageScript::ObjMoveParent_SetChildAngleMode(int id, int mode, double arg) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->mode = mode;
  p->arg  = arg;
}

auto StgStageScript::ObjMoveParent_SetLaserRotationEnable(int id, bool enable) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->rotate_laser = enable;
}

auto StgStageScript::ObjMoveParent_SetTransformAngle(int id, double angle) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  if (p->mode == 1) {
    auto delta = (angle - p->angle) * p->arg;
    for (auto key: p->children)
      if (auto* child = w.resolve_motion(key)) w.rotate_child(key.id, *child, delta, p->rotate_laser, true);
  }
  p->angle = std::fmod(angle, 360.);
  if (p->angle < 0) p->angle += 360.;
}

auto StgStageScript::ObjMoveParent_GetTransformAngle(int id) -> double {
  if (obj_manager_)
    if (auto* p = stage_objects().find_parent(id)) return p->angle;
  return 0.;
}

auto StgStageScript::ObjMoveParent_ApplyTransformation(int id) -> void {
  if (!obj_manager_) return;
  auto& w = stage_objects();
  auto* p = w.find_parent(id);
  if (!p) return;
  p->scale_x = p->scale_y = 1;
  p->angle                = 0;
  for (auto key: p->children)
    if (auto* child = w.resolve_motion(key)) w.set_relative(*p, *child);
}

auto StgStageScript::ObjMove_RemoveParent(int id) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (obj_manager_) stage_objects().remove_parent(id);
}

auto StgStageScript::ObjMove_SetRelativePosition(int id, double x, double y) -> void {
  if (obj_manager_) stage_objects().mark_written(id);
  if (obj_manager_)
    if (auto* body = stage_objects().movement_at(id)) body->relative = {x, y};
}
}  // namespace engine::stg::game
