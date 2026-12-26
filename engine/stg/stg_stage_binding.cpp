module dnc.engine.stg.game;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;

namespace engine::stg::game {
using script::common_key;

namespace {
template<class T>
std::shared_ptr<T> stg_make(auto&&... args) {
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
  if (!world.is_shot_slot(id)) return as_stg<StgIntersectionObject>(world.get_object_pointer(id));
  if (auto* hit = world.hit_target(id, false).get()) return hit;
  return world.shot_extras().records.find(id);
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
// Never reorder the intersection list. A tie, including saturated distances,
// keeps the first registered enemy as in the general insertion path.
constexpr auto nearest_target(std::span<IntersectionPoint const> points, TargetPosition origin) noexcept
  -> IntersectionPoint const* {
  IntersectionPoint const* best{};
  std::int64_t             distance{};
  for (auto const& point: points) {
    auto const next = squared_distance({point.x, point.y}, origin);
    if (!best || next < distance) {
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
      && nearest_target(targets, {-far, -far})->id == 0;
}());
}  // namespace

auto target_distance(TargetPosition point, TargetPosition origin) noexcept -> std::int64_t {
  return squared_distance(point, origin);
}

double StgStageScript::create_normal_shot(StgStageScript* script, double const* args) {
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
    obj->set_owner_type(type_owner);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);
  }

  return id;
}

int StgStageScript::create_item(ItemRequest request) {
  using StgMovePattern                     = stg::MovePattern;
  auto [custom, type, x, y, score, target] = request;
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
    objects->items_.score[objects->row_index(id)] = score;
    auto dest = target ? POINT{(*target)[0], (*target)[1]} : POINT{x, number<int>(double(y) - 128)};
    mover->get_pattern()->set_to_position({double(dest.x), double(dest.y)});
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
  if (!stage_controller_) return {};
  std::shared_ptr<StgStageInformation> info_stage = stage_controller_->get_stage_information();
  if (info_stage == nullptr) return {};
  std::shared_ptr<ReplayInformation::StageData> replay_stage_data   = info_stage->get_replay_data();
  ScriptCommonDataManager*                      common_data_manager = get_common_data_manager();
  if (common_data_manager == nullptr) return {};

  if (info_stage->is_replay()) {
    report_script_error(L"call only in normal play (not replay)");
    return {};
  }

  std::string                       area          = common_key(script::to_script_text(name));
  std::shared_ptr<ScriptCommonData> common_data_o = common_data_manager->get_data(area);
  if (common_data_o == nullptr) return false;

  std::shared_ptr<ScriptCommonData> common_data_s = std::make_unique<ScriptCommonData>();
  if (common_data_s == nullptr) return {};
  common_data_s->copy_from(common_data_o);
  replay_stage_data->set_common_data(area, common_data_s);

  return true;
}

auto StgStageScript::Func_LoadCommonDataAreaFromReplayFile(std::string const& name) -> bool {
  if (!stage_controller_) return {};
  std::shared_ptr<StgStageInformation> info_stage = stage_controller_->get_stage_information();
  if (info_stage == nullptr) return {};
  std::shared_ptr<ReplayInformation::StageData> replay_stage_data   = info_stage->get_replay_data();
  ScriptCommonDataManager*                      common_data_manager = get_common_data_manager();
  if (common_data_manager == nullptr) return {};

  if (!info_stage->is_replay()) {
    report_script_error(L"call only in replay");
    return {};
  }

  std::string                       area          = common_key(script::to_script_text(name));
  std::shared_ptr<ScriptCommonData> common_data_s = replay_stage_data->get_common_data(area);
  if (common_data_s == nullptr) return false;

  std::shared_ptr<ScriptCommonData> common_data_o = std::make_unique<ScriptCommonData>();
  if (common_data_o == nullptr) return {};
  common_data_o->copy_from(common_data_s);
  common_data_manager->set_data(area, common_data_o);

  return true;
}

auto StgStageScript::Func_GetMainStgScriptPath() -> std::string {
  if (!stage_controller_) return {};
  auto const stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  std::shared_ptr<ScriptInformation> info_main = stage_info->get_main_script_information();
  if (info_main == nullptr) return {};

  std::string path = info_main->get_script_path();
  path              = PathProperty::get_unique(path);

  return path;
}

auto StgStageScript::Func_GetMainStgScriptDirectory() -> std::string {
  if (!stage_controller_) return {};
  auto const stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  std::shared_ptr<ScriptInformation> info_main = stage_info->get_main_script_information();
  if (info_main == nullptr) return {};

  std::string path = info_main->get_script_path();
  path              = PathProperty::get_unique(path);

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

  std::shared_ptr<StgStageInformation> stage_details = stage_controller_->get_stage_information();
  if (stage_details == nullptr) return;
  stage_details->set_stg_frame_rect(rect);
  stage_details->set_stg_frame_min_priority(min);
  stage_details->set_stg_frame_max_priority(max);
}

bool StgStageScript::valid_priority(int priority) {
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

auto StgStageScript::Func_GetStgFrameRenderPriorityMinI() -> double {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  double res = stage_info->get_stg_frame_min_priority();
  return res;
}

auto StgStageScript::Func_GetStgFrameRenderPriorityMaxI() -> double {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  double res = stage_info->get_stg_frame_max_priority();
  return res;
}

auto StgStageScript::Func_GetItemRenderPriorityI() -> double {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  double res = stage_info->get_item_object_priority();
  return res;
}

auto StgStageScript::Func_GetShotRenderPriorityI() -> double {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  double res = stage_info->get_shot_object_priority();
  return res;
}

auto StgStageScript::Func_GetPlayerRenderPriorityI() -> double {
  if (obj_manager_ == nullptr) return {};
  std::shared_ptr<StgStageScriptObjectManager> object_manager = get_stg_object_manager();
  if (object_manager == nullptr) return {};
  int id_obj_player = object_manager->get_player_object_id();

  double           res = 30;
  StgPlayerObject* obj = as_stg<StgPlayerObject>(get_object_pointer(id_obj_player));
  if (obj != nullptr) {
    double pri    = obj->get_render_priority();
    int    vacket = object_manager->get_render_bucket_capacity();
    res           = pri * (vacket - 1);
  }
  return res;
}

auto StgStageScript::Func_GetCameraFocusPermitPriorityI() -> double {
  if (!stage_controller_) return {};
  auto const& stage_info = stage_controller_->get_stage_information();
  if (stage_info == nullptr) return {};
  double res = stage_info->get_camera_focus_permit_priority();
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
  std::shared_ptr<StgStageInformation> info_stage = stage_controller_->get_stage_information();
  if (info_stage == nullptr) return {};

  int fps = 0;
  if (info_stage->is_replay()) {
    std::shared_ptr<ReplayInformation::StageData> replay_stage_data = info_stage->get_replay_data();
    int                                           frame             = info_stage->get_current_frame();
    if (replay_stage_data) fps = number<int>(replay_stage_data->get_frame_per_second(frame));
  }

  return number<double>(fps);
}

auto StgStageScript::Func_GetPlayerObjectID() -> double {
  std::shared_ptr<StgStageScriptObjectManager> object_manager = get_stg_object_manager();
  if (object_manager == nullptr) return {};
  double res = object_manager->get_player_object_id();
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
  auto& [left, top, right, bottom]                            = params;
  std::shared_ptr<StgStageScriptObjectManager> object_manager = get_stg_object_manager();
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

auto StgStageScript::Func_SetForbidPlayerShot(bool b_forbid) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_forbid_shot(b_forbid);
}

auto StgStageScript::Func_SetForbidPlayerSpell(bool b_forbid) -> void {
  if (!stage_controller_) return;
  auto* obj = stage_controller_->borrow_player();
  if (obj == nullptr) return;

  obj->set_forbid_spell(b_forbid);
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

auto StgStageScript::Func_GetPlayerState() -> double {
  if (!stage_controller_) return {};
  auto*  obj = stage_controller_->borrow_player();
  double res = obj != nullptr ? obj->get_state() : StgPlayerObject::STATE_END;
  return res;
}

auto StgStageScript::Func_GetPlayerSpeed() -> std::vector<double> {
  if (!stage_controller_) return {};
  auto* obj = stage_controller_->borrow_player();

  std::vector<double> list_value;
  list_value.push_back(obj->get_fast_speed());
  list_value.push_back(obj->get_slow_speed());

  return list_value;
}

auto StgStageScript::Func_GetPlayerClip() -> std::vector<double> {
  if (!stage_controller_) return {};
  auto* obj = stage_controller_->borrow_player();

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

auto StgStageScript::Func_GetPlayerInvincibilityFrame() -> double {
  if (!stage_controller_) return {};
  auto*  obj = stage_controller_->borrow_player();
  double res = obj != nullptr ? obj->get_invincibility_frame() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerDownStateFrame() -> double {
  if (!stage_controller_) return {};
  auto*  obj = stage_controller_->borrow_player();
  double res = obj != nullptr ? obj->get_down_state_frame() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerRebirthFrame() -> double {
  if (!stage_controller_) return {};
  auto*  obj = stage_controller_->borrow_player();
  double res = obj != nullptr ? obj->get_rebirth_frame() : 0;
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
  if (!object_table().object_position(id, pos)) return -1.0;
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
  if (!stage_controller_) return {};
  bool                             res        = false;
  std::shared_ptr<StgPlayerObject> obj_player = stage_controller_->get_player_object();
  if (obj_player != nullptr) {
    std::shared_ptr<StgPlayerSpellManageObject> obj_spell = obj_player->get_spell_manage_object();
    res                                                   = (obj_spell != nullptr && !obj_spell->is_deleted());
  }
  return res;
}

auto StgStageScript::Func_GetPlayerScriptID() -> double {
  if (!stage_controller_) return {};
  StgStageScriptManager* script_manager = stage_controller_->get_script_manager_p();

  std::int64_t res = script_manager->get_player_script_id();
  return static_cast<double>(res);
}

auto StgStageScript::Func_GetEnemyBossSceneObjectID() -> double {
  if (!stage_controller_) return {};
  StgEnemyManager* enemy_manager = stage_controller_->get_enemy_manager();

  int                                      res = ID_INVALID;
  std::shared_ptr<StgEnemyBossSceneObject> obj = enemy_manager->get_boss_scene_object();
  if (obj != nullptr && !obj->is_deleted()) res = obj->get_object_id();

  return res;
}

auto StgStageScript::Func_GetEnemyBossObjectID() -> std::vector<double> {
  if (!stage_controller_) return {};
  StgEnemyManager*                         enemy_manager = stage_controller_->get_enemy_manager();
  std::shared_ptr<StgEnemyBossSceneObject> scene         = enemy_manager->get_boss_scene_object();

  std::vector<double> list_ld;
  if (scene != nullptr) {
    std::shared_ptr<StgEnemyBossSceneData> data = scene->get_active_data();
    if (data != nullptr) {
      std::vector<std::shared_ptr<StgEnemyBossObject>> list_enemy = data->get_enemy_object_list();
      for (int i_enemy = 0; std::cmp_less(i_enemy, list_enemy.size()); i_enemy++) {
        auto const& obj = list_enemy[i_enemy];
        if (obj->is_deleted()) continue;
        int id = obj->get_object_id();
        list_ld.push_back(id);
      }
    }
  }

  return list_ld;
}

auto StgStageScript::Func_GetAllEnemyID() -> std::vector<double> {
  if (!stage_controller_) return {};
  StgEnemyManager* enemy_manager = stage_controller_->get_enemy_manager();

  auto& list_enemy = enemy_manager->get_enemy_list();

  std::vector<double> list_ld;
  auto                itr = list_enemy.begin();
  for (; itr != list_enemy.end(); itr++) {
    auto const& obj = (*itr);
    if (obj->is_deleted()) continue;
    int id = obj->get_object_id();
    list_ld.push_back(id);
  }

  return list_ld;
}

auto StgStageScript::Func_GetIntersectionRegistedEnemyID() -> std::vector<double> {
  if (!stage_controller_) return {};
  StgIntersectionManager* hit_manager = stage_controller_->get_intersection_manager();
  if (hit_manager == nullptr) return {};

  std::vector<double> list_ld;
  auto const*         list_point = hit_manager->get_all_enemy_target_point();
  list_ld.reserve(list_point->size());
  for (std::size_t i_point = 0; std::cmp_less(i_point, list_point->size()); i_point++) {
    auto const& target = list_point->at(i_point);
    int         id     = target.get_object_id();
    list_ld.push_back(id);
  }

  return list_ld;
}

auto StgStageScript::Func_GetAllEnemyIntersectionPosition() -> std::vector<ScriptValue> {
  if (!stage_controller_) return {};
  StgIntersectionManager* hit_manager = stage_controller_->get_intersection_manager();
  if (hit_manager == nullptr) return {};

  std::vector<ScriptValue> list_v;
  auto const*              list_point = hit_manager->get_all_enemy_target_point();
  for (std::size_t i_point = 0; std::cmp_less(i_point, list_point->size()); i_point++) {
    auto const&         target = list_point->at(i_point);
    POINT               pos{target.x, target.y};
    std::vector<double> list_ld;
    list_ld.push_back(pos.x);
    list_ld.push_back(pos.y);
    ScriptValue v = create_real_array_value(list_ld);
    list_v.push_back(v);
  }
  return list_v;
}

auto StgStageScript::Func_GetEnemyIntersectionPosition(GetEnemyIntersectionPositionArgs params)
  -> std::vector<ScriptValue> {
  auto& [x, y, count_res] = params;
  if (!stage_controller_) return {};
  StgIntersectionManager* intersection_manager_ref = stage_controller_->get_intersection_manager();
  if (intersection_manager_ref == nullptr) return {};

  if (count_res == 1) {
    auto const* nearest =
      nearest_target(*intersection_manager_ref->get_all_enemy_target_point(), {number<int>(x), number<int>(y)});
    if (!nearest) return {};
    return {create_real_array_value(std::array{static_cast<double>(nearest->x), static_cast<double>(nearest->y)})};
  }

  struct SortDistance {
    static std::vector<POINT>
    Sort(int pos_x, int pos_y, std::vector<std::int64_t>& list_dist, std::vector<POINT>& list_res) {
      if (list_dist.size() < 2) return list_res;
      std::ranges::sort(list_dist);
      std::vector<POINT>        list_res_copy  = list_res;
      std::vector<std::int64_t> list_dist_copy = list_dist;

      for (int i_res = 0; std::cmp_less(i_res, list_res_copy.size()); i_res++) {
        POINT&       pos  = list_res_copy[i_res];
        std::int64_t dist = target_distance({pos.x, pos.y}, {pos_x, pos_y});
        for (int i_dist = 0; std::cmp_less(i_dist, list_dist_copy.size()); i_dist++) {
          if (dist == list_dist_copy[i_dist]) {
            list_res[i_dist]       = pos;
            list_dist_copy[i_dist] = -1;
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
    auto const cap = std::min<std::size_t>(list_point->size(), count_res);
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
        if (dist < list_dist[i_dist]) {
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
    list_v.push_back(create_real_array_value(std::array{double(pos.x), double(pos.y)}));
  }
  return list_v;
}

auto StgStageScript::Func_GetEnemyIntersectionPositionByIdA1(int id) -> std::vector<ScriptValue> {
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

    for (auto const& pos: map_pos | std::views::values) {
      std::vector<double> list_ld;
      list_ld.push_back(pos.x);
      list_ld.push_back(pos.y);
      ScriptValue v = create_real_array_value(list_ld);
      list_v.push_back(v);
    }
  }

  return list_v;
}

auto StgStageScript::Func_GetEnemyIntersectionPositionByIdA2(GetEnemyIntersectionPositionByIdA2Args params)
  -> std::vector<ScriptValue> {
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

    for (auto const& pos: map_pos | std::views::values) {
      std::vector<double> list_ld;
      list_ld.push_back(pos.x);
      list_ld.push_back(pos.y);
      ScriptValue v = create_real_array_value(list_ld);
      list_v.push_back(v);
    }
  }

  return list_v;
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

auto StgStageScript::Func_DeleteShotAll(DeleteShotAllArgs params) -> void {
  auto& [type_del, type_to] = params;
  using ShotView            = ShotViewType;
  if (!stage_controller_) return;
  switch (type_del) {
  case TYPE_ALL  : type_del = StgShotManager::DEL_TYPE_ALL; break;
  case TYPE_SHOT : type_del = StgShotManager::DEL_TYPE_SHOT; break;
  case TYPE_CHILD: type_del = StgShotManager::DEL_TYPE_CHILD; break;
  default        : break;
  }

  switch (type_to) {
  case TYPE_IMMEDIATE: type_to = StgShotManager::TO_TYPE_IMMEDIATE; break;
  case TYPE_FADE     : type_to = StgShotManager::TO_TYPE_FADE; break;
  case TYPE_ITEM     : type_to = StgShotManager::TO_TYPE_ITEM; break;
  default            : break;
  }

  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return;
  manager->delete_in_circle({type_del, type_to, ShotView::OWNER_ENEMY, 0, 0, 256 * 256});
}

auto StgStageScript::Func_DeleteShotInCircle(DeleteShotInCircleArgs params) -> void {
  auto& [type_del, type_to, pos_x, pos_y, radius] = params;
  using ShotView                                  = ShotViewType;
  if (!stage_controller_) return;
  switch (type_del) {
  case TYPE_ALL  : type_del = StgShotManager::DEL_TYPE_ALL; break;
  case TYPE_SHOT : type_del = StgShotManager::DEL_TYPE_SHOT; break;
  case TYPE_CHILD: type_del = StgShotManager::DEL_TYPE_CHILD; break;
  default        : break;
  }

  switch (type_to) {
  case TYPE_IMMEDIATE: type_to = StgShotManager::TO_TYPE_IMMEDIATE; break;
  case TYPE_FADE     : type_to = StgShotManager::TO_TYPE_FADE; break;
  case TYPE_ITEM     : type_to = StgShotManager::TO_TYPE_ITEM; break;
  default            : break;
  }

  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return;
  manager->delete_in_circle({type_del, type_to, ShotView::OWNER_ENEMY, pos_x, pos_y, radius});
}

auto StgStageScript::Func_CreateShotA1(CreateShotA1Args params) -> double {
  auto& [x, y, speed, angle, shot, delay] = params;

  auto const args = std::to_array<double>({x, y, speed, angle, shot, delay});
  return create_normal_shot(this, args.data());
}

auto StgStageScript::Func_CreateShotA2(CreateShotA2Args params) -> double {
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
    obj->set_owner_type(type_owner);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);

    auto* obj_move = obj.motion();
    auto* pattern  = obj_move->get_pattern();
    pattern->set_acceleration(accele);
    pattern->set_max_speed(speed_limit_value);
  }

  return id;
}

auto StgStageScript::Func_CreateShotOA1(CreateShotOA1Args params) -> double {
  if (obj_manager_ == nullptr) return {};
  auto& [t_id, speed, angle, id_shot, delay] = params;
  using ShotView                             = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  math::Vec3 target;
  if (!object_table().object_position(t_id, target)) return number<double>(ID_INVALID);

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
    obj->set_owner_type(type_owner);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);
  }

  return id;
}

auto StgStageScript::Func_CreateShotB1(CreateShotB1Args params) -> double {
  if (obj_manager_ == nullptr) return {};
  auto& [pos_x, pos_y, speed_x, speed_y, id_shot, delay] = params;
  using ShotView                                         = ShotViewType;
  using StgMovePattern                                   = stg::MovePattern;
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
    obj->set_owner_type(type_owner);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);

    StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
    pattern.set_speed_x(speed_x);
    pattern.set_speed_y(speed_y);
    obj.motion()->set_pattern(pattern);
  }

  return id;
}

auto StgStageScript::Func_CreateShotB2(CreateShotB2Args params) -> double {
  if (obj_manager_ == nullptr) return {};
  auto& [pos_x, pos_y, speed_x, speed_y, accel_x, accel_y, max_speed_x, max_speed_y, id_shot, delay] = params;
  using ShotView                                                                                     = ShotViewType;
  using StgMovePattern                                                                               = stg::MovePattern;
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
    obj->set_owner_type(type_owner);
    obj->set_shot_data_id(id_shot);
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

auto StgStageScript::Func_CreateShotOB1(CreateShotOB1Args params) -> double {
  if (obj_manager_ == nullptr) return {};
  auto& [t_id, speed_x, speed_y, id_shot, delay] = params;
  using ShotView                                 = ShotViewType;
  using StgMovePattern                           = stg::MovePattern;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return ID_INVALID;
  math::Vec3 target;
  if (!object_table().object_position(t_id, target)) return number<double>(ID_INVALID);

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
    obj->set_owner_type(type_owner);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);

    StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
    pattern.set_speed_x(speed_x);
    pattern.set_speed_y(speed_y);
    obj.motion()->set_pattern(pattern);
  }

  return id;
}

auto StgStageScript::Func_CreateLooseLaserA1(CreateLooseLaserA1Args params) -> double {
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
    obj.data.lasers.set_width(obj.slot(), width);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);
    obj->set_owner_type(type_owner);
  }

  return id;
}

auto StgStageScript::Func_CreateStraightLaserA1(CreateStraightLaserA1Args params) -> double {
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
    obj.data.lasers.set_width(obj.slot(), width);
    obj->set_auto_delete_frame(delete_frame);
    obj->set_shot_data_id(id_shot);
    obj->set_delay(delay);
    obj->set_owner_type(type_owner);
  }
  return id;
}

auto StgStageScript::Func_CreateCurveLaserA1(CreateCurveLaserA1Args params) -> double {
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
    obj.data.lasers.set_width(obj.slot(), width);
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
    collision::Circle{double(px), double(py), double(radius)},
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
    collision::Segment({double(px1), double(py1)}, {double(px2), double(py2)}, double(width)),
    {0, 0, collision::OwnerKind::detached, static_cast<collision::TargetType>(type_target)}
  );
}

auto StgStageScript::Func_GetShotIdInCircleA1(GetShotIdInCircleA1Args params) -> std::vector<double> {
  auto& [px, py, radius] = params;
  using ShotView         = ShotViewType;
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};
  int type_owner = get_script_type() == TYPE_PLAYER ? ShotView::OWNER_ENEMY : ShotView::OWNER_PLAYER;

  std::vector<int> list_id = shot_manager->get_shot_id_in_circle(type_owner, px, py, radius);
  return list_id | std::ranges::to<std::vector<double>>();
}

auto StgStageScript::Func_GetShotIdInCircleA2(GetShotIdInCircleA2Args params) -> std::vector<double> {
  auto& [px, py, radius, target] = params;
  using ShotView                 = ShotViewType;
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};

  int type_owner = ShotView::OWNER_NULL;
  switch (target) {
  case TARGET_ALL   : type_owner = ShotView::OWNER_NULL; break;
  case TARGET_PLAYER: type_owner = ShotView::OWNER_PLAYER; break;
  case TARGET_ENEMY : type_owner = ShotView::OWNER_ENEMY; break;
  default           : break;
  }

  std::vector<int> list_id = shot_manager->get_shot_id_in_circle(type_owner, px, py, radius);
  return list_id | std::ranges::to<std::vector<double>>();
}

auto StgStageScript::Func_GetShotDelayRenderBlendType() -> int { return stage_controller_ ? delay_blend() : 0; }

auto StgStageScript::Func_SetShotDelayRenderBlendType(int blend) -> void {
  if (stage_controller_) delay_blend() = blend;
}

auto StgStageScript::Func_ObjShot_SetGrazeInvalidFrame(ObjShot_SetGrazeInvalidFrameArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, frames] = params;
  using ShotView     = ShotViewType;

  auto& world = object_table();
  if (world.is_shot_slot(id) && world.shots_.form(world.row_index(id)) == ShotView::Beam::normal)
    world.shots_.interval[world.row_index(id)] = std::max(1, frames);
}

auto StgStageScript::Func_GetShotCount(int target) -> double {
  using ShotView = ShotViewType;
  if (!stage_controller_) return {};
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};

  int type_owner = ShotView::OWNER_NULL;
  switch (target) {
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
  std::shared_ptr<StgStageInformation> info_stage = stage_controller_->get_stage_information();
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
  if (!stage_controller_) return {};
  std::shared_ptr<StgStageInformation> info_stage = stage_controller_->get_stage_information();
  if (info_stage == nullptr) return {};

  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return {};
  StgShotDataList* data_list =
    (target == TARGET_PLAYER) ? shot_manager->get_player_shot_data_list() : shot_manager->get_enemy_shot_data_list();

  std::shared_ptr<StgShotData> shot_data = nullptr;
  if (data_list != nullptr) shot_data = data_list->get_data(id_shot);

  if (
    type == std::to_underlying(StgStageConstant::INFO_PATH) && vm.get_engine()->dialect_profile().semantics.typed_int64
  ) {
    auto image = shot_data ? shot_data->get_texture() : nullptr;
    return ScriptValue(
      vm.get_engine()->get_string_type(),
      image && image->data ? std::string_view{image->data->name} : std::string_view{}
    );
  }
  if (shot_data == nullptr) {
    report_script_error(script::to_script_text(ErrorUtility::error_message_text(ErrorUtility::ERROR_OUTOFRANGE_INDEX)));
    return {};
  }

  ScriptValue res;
  switch (type) {
  case INFO_RECT: {
    RECT                rect = shot_data->get_rect(0);
    std::vector<double> list;
    list.push_back(rect.left);
    list.push_back(rect.top);
    list.push_back(rect.right);
    list.push_back(rect.bottom);
    res = create_real_array_value(list);
    break;
  }

  case INFO_DELAY_COLOR: {
    D3DCOLOR color   = shot_data->get_delay_color();
    int      color_r = ColorAccess::red_component(color);
    int      color_g = ColorAccess::green_component(color);
    int      color_b = ColorAccess::blue_component(color);

    std::vector<double> list;
    list.push_back(color_r);
    list.push_back(color_g);
    list.push_back(color_b);
    res = create_real_array_value(list);
    break;
  }

  case INFO_BLEND: {
    int blend_type = shot_data->get_render_type();
    res            = ScriptValue(vm.get_engine()->get_real_type(), number<double>(blend_type));
    break;
  }

  case INFO_COLLISION: {
    double      radius      = 0;
    auto const* list_circle = shot_data->get_intersection_circle_list();
    if (list_circle->size() > 0) { radius = list_circle->at(0).radius; }
    res = ScriptValue(vm.get_engine()->get_real_type(), number<double>(radius));
    break;
  }

  case INFO_COLLISION_LIST: {
    auto const*              list_circle = shot_data->get_intersection_circle_list();
    std::vector<ScriptValue> list_value;
    for (int i_circle = 0; std::cmp_less(i_circle, list_circle->size()); i_circle++) {
      auto const&         circle = list_circle->at(i_circle);
      std::vector<double> list;
      list.push_back(circle.radius);
      list.push_back(circle.dx);
      list.push_back(circle.dy);
      ScriptValue val = create_real_array_value(list);
      list_value.push_back(val);
    }
    res = create_value_array_value(list_value);
    break;
  }
  default: break;
  }

  return res;
}

auto StgStageScript::Func_StartShotScript(std::string path) -> void {
  if (!stage_controller_) return;
  StgStageScriptManager* script_manager = stage_controller_->get_script_manager_p();

  if (script_manager->get_shot_script_id() != StgControlScriptManager::ID_INVALID)
    return report_script_error(L"already started shot script");

  path = PathProperty::get_unique(path);

  std::int64_t id_script = script_manager->load_script_file(io::native_path(path), TYPE_SHOT);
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
    false, type, x, y, score, std::array{tx, ty}
  });
}

auto StgStageScript::Func_CreateItemU1(CreateItemU1Args params) -> int {
  auto& [type, x, y, score] = params;

  return create_item({true, type, x, y, score});
}

auto StgStageScript::Func_CreateItemU2(CreateItemU2Args params) -> int {
  auto& [type, x, y, tx, ty, score] = params;
  return create_item({
    true, type, x, y, score, std::array{tx, ty}
  });
}

auto StgStageScript::Func_CreateItemScore(CreateItemScoreArgs params) -> double {
  auto& [input_score, x, y] = params;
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
  objects->items_.score[objects->row_index(id)] = number<std::int64_t>(input_score);
  return double(id);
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

  if (script_manager->get_item_script_id() != StgControlScriptManager::ID_INVALID)
    return report_script_error(L"already started item script");

  path = PathProperty::get_unique(path);

  std::int64_t id_script = script_manager->load_script_file(io::native_path(path), TYPE_ITEM);
  script_manager->start_loaded_script(id_script);
  if (script_manager->is_error()) return report_script_error(script_manager->load_error());
  script_manager->set_item_script_id(id_script);
}

auto StgStageScript::Func_SetDefaultBonusItemEnable(bool b_enable) -> void {
  if (!stage_controller_) return;
  StgItemManager* item_manager = stage_controller_->get_item_manager();
  if (item_manager == nullptr) return;

  item_manager->set_default_bonus_item_enable(b_enable);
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
  auto& [selector, fps] = params;
  if (!stage_controller_) return;
  (void) selector;

  int slow_target = PseudoSlowInformation::TARGET_ALL;
  int type_owner =
    get_script_type() == TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER : PseudoSlowInformation::OWNER_ENEMY;

  std::shared_ptr<PseudoSlowInformation> info_slow = stage_controller_->get_slow_information();
  info_slow->add_slow(fps, type_owner, slow_target);
}

auto StgStageScript::Func_StopSlow(double selector) -> void {
  if (!stage_controller_) return;
  (void) selector;

  int slow_target = PseudoSlowInformation::TARGET_ALL;
  int type_owner =
    get_script_type() == TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER : PseudoSlowInformation::OWNER_ENEMY;

  std::shared_ptr<PseudoSlowInformation> info_slow = stage_controller_->get_slow_information();
  info_slow->remove_slow(type_owner, slow_target);
}

auto StgStageScript::Func_IsIntersected_Line_Circle(IsIntersected_Line_CircleArgs params) -> bool {
  auto& [x1, y1, x2, y2, width, x, y, radius] = params;
  DxWidthLine line(x1, y1, x2, y2, width);

  DxCircle circle(x, y, radius);

  bool res = DxMath::has_intersection(circle, line);
  return res;
}

auto StgStageScript::Func_IsIntersected_Obj_Obj(IsIntersected_Obj_ObjArgs params) -> bool {
  if (obj_manager_ == nullptr) return {};
  auto& [id1, id2] = params;
  using ShotView   = ShotViewType;
  ShotView obj1(stage_objects(), id1);
  if (!obj1.valid()) return false;

  ShotView obj2(stage_objects(), id2);
  if (!obj2.valid()) return false;

  StgShapes a, b;
  obj1.get_intersection_target_list(a);
  obj2.get_intersection_target_list(b);
  return StgIntersectionManager::has_intersection(a, b);
}

auto StgStageScript::Func_ObjMove_SetX(ObjMove_SetXArgs params) -> void {
  auto& [id, x] = params;
  move_write<true, false>(id, {x, 0});
}

auto StgStageScript::Func_ObjMove_SetY(ObjMove_SetYArgs params) -> void {
  auto& [id, y] = params;
  move_write<false, true>(id, {0, y});
}

auto StgStageScript::Func_ObjMove_SetPosition(ObjMove_SetPositionArgs params) -> void {
  auto& [id, x, y] = params;
  move_write<true, true>(id, {x, y});
}

auto StgStageScript::Func_ObjMove_SetSpeed(ObjMove_SetSpeedArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, speed] = params;

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->set_speed_value(speed);
}

auto StgStageScript::Func_ObjMove_SetAngle(ObjMove_SetAngleArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, angle] = params;

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->set_direction_angle(angle);
}

auto StgStageScript::Func_ObjMove_SetAcceleration(ObjMove_SetAccelerationArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, param] = params;

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->angle_pattern()->set_acceleration(param);
}

auto StgStageScript::Func_ObjMove_SetMaxSpeed(ObjMove_SetMaxSpeedArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, param] = params;

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->angle_pattern()->set_max_speed(param);
}

auto StgStageScript::Func_ObjMove_SetAngularVelocity(ObjMove_SetAngularVelocityArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, param] = params;

  auto* obj = stage_objects().movement_at(id);
  if (obj) obj->angle_pattern()->set_angular_velocity(param);
}

auto StgStageScript::Func_ObjMove_SetDestAtSpeed(ObjMove_SetDestAtSpeedArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, tx, ty, speed] = params;
  using StgMovePattern      = stg::MovePattern;

  auto* obj = stage_objects().movement_at(id);
  if (obj == nullptr) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.set_at_speed({tx, ty}, speed);
  obj->set_pattern(pattern);
}

auto StgStageScript::Func_ObjMove_SetDestAtFrame(ObjMove_SetDestAtFrameArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, tx, ty, frame] = params;
  using StgMovePattern      = stg::MovePattern;

  auto* obj = stage_objects().movement_at(id);
  if (obj == nullptr) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.set_at_frame({tx, ty}, frame);
  obj->set_pattern(pattern);
}

auto StgStageScript::Func_ObjMove_SetDestAtWeight(ObjMove_SetDestAtWeightArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, tx, ty, weight, speed_limit_value] = params;
  using StgMovePattern                          = stg::MovePattern;

  auto* obj = stage_objects().movement_at(id);
  if (obj == nullptr) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.set_at_wait({tx, ty}, {.weight = weight, .max_speed = speed_limit_value});
  obj->set_pattern(pattern);
}

auto StgStageScript::Func_ObjMove_AddPatternA1(ObjMove_AddPatternA1Args params) -> void {
  auto& [id, delay, speed, angle] = params;
  plan_motion<false, 1>({id, delay, speed, angle});
}

auto StgStageScript::Func_ObjMove_AddPatternA2(ObjMove_AddPatternA2Args params) -> void {
  auto& [id, delay, speed, angle, acceleration, angular, limit] = params;
  plan_motion<false, 2>({id, delay, speed, angle, acceleration, angular, limit});
}

auto StgStageScript::Func_ObjMove_AddPatternA3(ObjMove_AddPatternA3Args params) -> void {
  auto& [id, delay, speed, angle, acceleration, angular, limit, shot] = params;
  plan_motion<false, 3>({id, delay, speed, angle, acceleration, angular, limit, 0, shot});
}

auto StgStageScript::Func_ObjMove_AddPatternA4(ObjMove_AddPatternA4Args params) -> void {
  auto& [id, delay, speed, angle, acceleration, angular, limit, relative, shot] = params;
  plan_motion<false, 4>({id, delay, speed, angle, acceleration, angular, limit, static_cast<double>(relative), shot});
}

auto StgStageScript::Func_ObjMove_AddPatternB1(ObjMove_AddPatternB1Args params) -> void {
  auto& [id, delay, vx, vy] = params;
  plan_motion<true, 1>({id, delay, vx, vy});
}

auto StgStageScript::Func_ObjMove_AddPatternB2(ObjMove_AddPatternB2Args params) -> void {
  auto& [id, delay, vx, vy, ax, ay, max_x, max_y] = params;
  plan_motion<true, 2>({id, delay, vx, vy, ax, ay, max_x, max_y});
}

auto StgStageScript::Func_ObjMove_AddPatternB3(ObjMove_AddPatternB3Args params) -> void {
  auto& [id, delay, vx, vy, ax, ay, max_x, max_y, shot] = params;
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

auto StgStageScript::Func_ObjEnemy_Create(int type) -> double {
  if (!stage_controller_) return {};
  if (obj_manager_ == nullptr) return {};
  StgEnemyManager* enemy_manager = stage_controller_->get_enemy_manager();

  std::shared_ptr<DxScriptObjectBase> obj;
  if (type == OBJ_ENEMY) {
    obj = stg_make<StgEnemyObject>(stage_controller_);
    if (obj == nullptr) return {};
  } else if (type == OBJ_ENEMY_BOSS) {
    std::shared_ptr<StgEnemyBossSceneObject> obj_scene = enemy_manager->get_boss_scene_object();
    if (obj_scene == nullptr) {
      report_script_error(L"ObjEnemyBossScene has not been created.");
      return ID_INVALID;
    }

    std::shared_ptr<StgEnemyBossSceneData> data = obj_scene->get_active_data();
    int                                    id   = data != nullptr ? data->get_enemy_boss_id_in_create() : ID_INVALID;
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
    enemy_manager->add_enemy(obj_enemy);
    obj_enemy->activate_now();

    set_object_active(obj_enemy->get_object_id(), true);
  }
}

auto StgStageScript::Func_ObjEnemy_GetInfo(ObjEnemy_GetInfoArgs params) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto& [vm, id, type] = params;
  StgEnemyObject* obj  = as_stg<StgEnemyObject>(get_object_pointer(id));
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
  auto const& obj            = as_stg_shared<StgEnemyObject>(object_table().acquire(id));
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

  auto const& obj = as_stg_shared<StgEnemyObject>(object_table().acquire(id));
  if (obj == nullptr) return;

  std::weak_ptr<StgEnemyObject> weak = obj;
  intersection_manager_ref->add_enemy_target_to_shot({double(px), double(py), radius}, weak);
}

auto StgStageScript::Func_ObjEnemy_SetIntersectionCircleToPlayer(ObjEnemy_SetIntersectionCircleToPlayerArgs params)
  -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px, py, radius] = params;
  if (!stage_controller_) return;
  StgIntersectionManager* intersection_manager_ref = stage_controller_->get_intersection_manager();
  if (intersection_manager_ref == nullptr) return;

  auto const& obj = as_stg_shared<StgEnemyObject>(object_table().acquire(id));
  if (obj == nullptr) return;

  std::weak_ptr<StgEnemyObject> weak = obj;
  intersection_manager_ref->add_enemy_target_to_player({double(px), double(py), radius}, weak);
}

auto StgStageScript::Func_ObjEnemyBossScene_Create() -> double {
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

  std::shared_ptr<StgEnemyBossSceneData> data = stg_make<StgEnemyBossSceneData>();
  if (data == nullptr) return;
  data->set_path(path);
  obj->add_data(step, data);
}

auto StgStageScript::Func_ObjEnemyBossScene_LoadInThread(int id) -> void {
  if (obj_manager_ == nullptr) return;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(get_object_pointer(id));
  if (obj == nullptr) return;

  obj->load_all_script_in_thread();
}

auto StgStageScript::Func_ObjEnemyBossScene_GetInfo(ObjEnemyBossScene_GetInfoArgs params) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto& [vm, id, type]         = params;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(get_object_pointer(id));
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

  std::shared_ptr<StgEnemyBossSceneData> scene_data = obj->get_active_data();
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
        int const seconds = timer / 60;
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
      for (int i_life = 0; std::cmp_less(i_life, list_life.size()); i_life++) { res += list_life[i_life]; }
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
  std::shared_ptr<StgEnemyBossSceneData> scene_data = obj->get_active_data();
  if (scene_data == nullptr) return;

  scene_data->set_spell_timer(timer);
}

auto StgStageScript::Func_ObjEnemyBossScene_StartSpell(int id) -> void {
  if (obj_manager_ == nullptr) return;
  if (!script_manager_) return;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(get_object_pointer(id));
  if (obj == nullptr) return;
  std::shared_ptr<StgEnemyBossSceneData> scene_data = obj->get_active_data();
  if (scene_data == nullptr) return;

  scene_data->set_spell_card(true);
  ScriptManager* script_manager = script_manager_;
  script_manager->request_event_all(stage_event(EV_START_BOSS_SPELL));
}

auto StgStageScript::Func_ObjShot_Create(int type) -> double {
  if (obj_manager_ == nullptr) return {};
  using ShotView = ShotViewType;

  if (!check_run_in_main_thread()) return {};

  int id = ID_INVALID;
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
      if (obj_player != nullptr && !obj_player->is_permit_shot()) return;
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
  auto& [id, b_regist] = params;
  using ShotView       = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  double life = obj->get_life();
  if (b_regist) {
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
  manager->add_target(collision::Circle{double(px), double(py), double(radius)}, obj.register_target());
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
  manager->add_target(collision::Circle{double(px), double(py), double(radius)}, obj.register_target());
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
    collision::Segment({double(px1), double(py1)}, {double(px2), double(py2)}, double(width)), obj.register_target()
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
  return shot_read(vm, id, [](auto& shot) { return shot.get_delay(); });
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
  if (!obj.valid()) return ScriptValue();

  bool res = obj->get_life() == static_cast<double>(ShotView::LIFE_SPELL_REGIST);
  return ScriptValue(vm.get_engine()->get_boolean_type(), res);
}

auto StgStageScript::Func_ObjShot_GetImageID(VirtualMachine& vm, int id) -> ScriptValue {
  return shot_read(vm, id, [](auto& shot) { return shot.get_shot_data_id(); });
}

auto StgStageScript::Func_ObjLaser_SetLength(ObjLaser_SetLengthArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, length] = params;
  using ShotView     = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.set_length(obj.slot(), length);
}

auto StgStageScript::Func_ObjLaser_SetRenderWidth(ObjLaser_SetRenderWidthArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, width] = params;
  using ShotView    = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.set_width(obj.slot(), width);
}

auto StgStageScript::Func_ObjLaser_SetIntersectionWidth(ObjLaser_SetIntersectionWidthArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, diameter] = params;
  using ShotView       = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  int width                             = number<int>(diameter) / 2;
  obj.data.lasers.hit_width[obj.slot()] = width;
}

auto StgStageScript::Func_ObjLaser_SetInvalidLength(ObjLaser_SetInvalidLengthArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, start, end] = params;
  using ShotView         = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.trim_start[obj.slot()] = start;
  obj.data.lasers.trim_end[obj.slot()]   = end;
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

  obj.data.lasers.item_spacing[obj.slot()] = dist;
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
  auto& [id, b_enable] = params;
  using ShotView       = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return;

  obj.data.lasers.source[obj.slot()] = b_enable;
}

auto StgStageScript::Func_ObjCrLaser_SetTipDecrement(ObjCrLaser_SetTipDecrementArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, dec] = params;
  using ShotView  = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::curve) return;

  dec                             = std::min(dec, 1.0);
  dec                             = std::max(dec, 0.0);
  obj.data.lasers.tip[obj.slot()] = dec;
}

auto StgStageScript::Func_ObjItem_Create(int kind) -> double {
  if (!stage_controller_) return {};
  if (!check_run_in_main_thread()) return {};
  auto* const manager = stage_controller_->get_item_manager();
  if (!manager) return ID_INVALID;
  auto type = kind;
  int  id   = type == StgItemManager::ITEM_USER ? manager->spawn_item(type, get_script_id(), false) : ID_INVALID;
  return double(id);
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
  if (object_table().is_item_slot(id)) manager->set_image_ref({id, image});
}

auto StgStageScript::Func_ObjItem_SetRenderScoreEnable(ObjItem_SetRenderScoreEnableArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, enabled] = params;

  auto& manager = object_table();
  if (manager.is_item_slot(id)) manager.items_.flags[manager.row_index(id)].show_score = enabled;
}

auto StgStageScript::Func_ObjItem_SetAutoCollectEnable(ObjItem_SetAutoCollectEnableArgs params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, enabled] = params;

  auto& manager = object_table();
  if (manager.is_item_slot(id)) manager.items_.flags[manager.row_index(id)].permit = enabled;
}

auto StgStageScript::Func_ObjItem_SetDefinedMovePatternA1(ObjItem_SetDefinedMovePatternA1Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, pattern]  = params;
  using StgMovePattern = stg::MovePattern;

  auto& manager = stage_objects();
  if (manager.is_item_slot(id)) {
    auto*          mover = manager.movement_at(id);
    StgMovePattern move(mover, StgMovePattern::TYPE_OTHER);
    move.set_item_move_type(pattern);
    mover->set_pattern(move);
  }
}

auto StgStageScript::Func_ObjItem_GetInfo(ObjItem_GetInfoArgs params) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto& [vm, id, selector] = params;

  auto& manager = object_table();
  if (
    selector == std::to_underlying(StgStageConstant::INFO_ITEM_TYPE)
    && vm.get_engine()->dialect_profile().semantics.typed_int64
    && manager.is_item_slot(id)
  )
    return ScriptValue::integer(manager.items_.type[manager.row_index(id)]);
  if (selector != INFO_ITEM_SCORE) return {};
  return ScriptValue(
    vm.get_engine()->get_real_type(),
    manager.is_item_slot(id) ? double(manager.items_.score[manager.row_index(id)]) : 0.
  );
}

auto StgStageScript::Func_ObjPlayer_AddIntersectionCircleA1(ObjPlayer_AddIntersectionCircleA1Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px, py, r_hit, r_graze]   = params;
  std::shared_ptr<StgPlayerObject> obj = as_stg_shared<StgPlayerObject>(object_table().acquire(id));
  if (obj == nullptr) return;

  engine::stg::PlayerCore::circles({double(px), double(py)}, r_hit, r_graze, [&](auto shape, bool graze) {
    DxCircle                                      circle(shape.x, shape.y, shape.r);
    std::weak_ptr<StgPlayerObject>                weak   = obj;
    std::shared_ptr<StgIntersectionTarget_Player> target = stg_make<StgIntersectionTarget_Player>(graze);
    if (target == nullptr) return;
    target->set_object(weak);
    target->set_circle(circle);
    obj->add_intersection_relative_target(target);
  });
}

auto StgStageScript::Func_ObjPlayer_AddIntersectionCircleA2(ObjPlayer_AddIntersectionCircleA2Args params) -> void {
  if (obj_manager_ == nullptr) return;
  auto& [id, px, py, r_graze]          = params;
  std::shared_ptr<StgPlayerObject> obj = as_stg_shared<StgPlayerObject>(object_table().acquire(id));
  if (obj == nullptr) return;

  engine::stg::PlayerCore::circles({double(px), double(py)}, std::nullopt, r_graze, [&](auto shape, bool graze) {
    DxCircle                                      circle(shape.x, shape.y, shape.r);
    std::weak_ptr<StgPlayerObject>                weak   = obj;
    std::shared_ptr<StgIntersectionTarget_Player> target = stg_make<StgIntersectionTarget_Player>(graze);
    if (target == nullptr) return;
    target->set_object(weak);
    target->set_circle(circle);
    obj->add_intersection_relative_target(target);
  });
}

auto StgStageScript::Func_ObjPlayer_ClearIntersection(int id) -> void {
  if (obj_manager_ == nullptr) return;
  std::shared_ptr<StgPlayerObject> obj = as_stg_shared<StgPlayerObject>(object_table().acquire(id));
  if (obj == nullptr) return;
  obj->clear_intersection_relative_target();
}

auto StgStageScript::Func_ObjCol_IsIntersected(VirtualMachine& vm, int id) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto* state = collision_state(id);
  if (!state && !object_table().is_shot_slot(id)) return {};
  return ScriptValue(vm.get_engine()->get_boolean_type(), state && state->has_intersection());
}

auto StgStageScript::Func_ObjCol_GetListOfIntersectedEnemyID(int id) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto* state = collision_state(id);
  if (!state && !object_table().is_shot_slot(id)) return {};
  std::vector<double> ids;
  if (state)
    for (auto other: state->get_intersected_id_list())
      if (as_stg<StgEnemyObject>(object_table().get_object_pointer(other))) ids.push_back(other);
  return create_real_array_value(ids);
}

auto StgStageScript::Func_ObjCol_GetIntersectedCount(int id) -> double {
  auto* state = collision_state(id);
  return state ? double(state->get_intersected_id_list().size()) : 0.;
}

auto StgStageShotScript::Func_SetShotDeleteEventEnable(SetShotDeleteEventEnableArgs params) -> void {
  auto& [type, b_enable] = params;
  if (!stage_controller_) return;
  StgShotManager* shot_manager = stage_controller_->get_shot_manager();
  if (shot_manager == nullptr) return;
  shot_manager->set_delete_event_enable_by_type(type, b_enable);
}

auto StgStagePlayerScript::Func_CreatePlayerShotA1(CreatePlayerShotA1Args params) -> ScriptValue {
  if (obj_manager_ == nullptr) return {};
  auto& [vm, pos_x, pos_y, speed, angle, damage, life, id_shot] = params;
  using ShotView                                                = ShotViewType;
  if (!stage_controller_) return {};
  auto* const manager = stage_controller_->get_shot_manager();
  if (!manager) return {};
  std::shared_ptr<StgPlayerObject> obj_player = stage_controller_->get_player_object();
  if (obj_player != nullptr && !obj_player->is_permit_shot()) return ScriptValue();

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

auto StgStagePlayerScript::Func_GetSpellManageObject() -> double {
  if (!stage_controller_) return {};
  std::shared_ptr<StgPlayerObject> obj = stage_controller_->get_player_object();
  int                              id  = ID_INVALID;
  if (obj != nullptr) {
    std::shared_ptr<StgPlayerSpellManageObject> obj_manage = obj->get_spell_manage_object();
    if (obj_manage != nullptr) { id = obj_manage->get_object_id(); }
  }
  return id;
}

auto StgStagePlayerScript::Func_ObjSpell_Create() -> double {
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
  auto& [id, b_erase_shot] = params;
  if (!stage_controller_) return;
  std::shared_ptr<StgPlayerSpellObject> obj_spell =
    as_stg_shared<StgPlayerSpellObject>(stage_controller_->get_main_render_object(id));
  if (obj_spell == nullptr) return;

  obj_spell->set_erase_shot(b_erase_shot);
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
    collision::Circle{double(px), double(py), double(radius)},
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
    collision::Segment({double(px1), double(py1)}, {double(px2), double(py2)}, double(width)),
    weak,
    StgIntersectionTarget::TYPE_PLAYER_SPELL,
    obj_spell->is_erase_shot() ? collision::erase_shot : 0
  );
}

auto StgStageScript::api_GetPlayerPosition_0() -> std::vector<double> { return {Func_GetPlayerX(), Func_GetPlayerY()}; }

auto StgStageScript::api_GetPlayerAutoItemCollectLine_0() -> double {
  auto* p = stage_controller_ ? stage_controller_->borrow_player() : nullptr;
  return p ? p->get_auto_item_collect_y() : -1.;
}

auto StgStageScript::api_SetPlayerItemScope_1(double radius) -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->set_item_intersection_radius(radius);
}

auto StgStageScript::api_KillPlayer_0() -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->kill();
}

auto StgStageScript::api_GetAllItemID_0() -> std::vector<ScriptValue> {
  auto* items = stage_controller_ ? stage_controller_->get_item_manager() : nullptr;
  return items ? items->active_ids() : std::vector<ScriptValue>{};
}

auto StgStageScript::api_SetItemAutoDeleteClip_4(double l, double t, double r, double b) -> void {
  if (stage_controller_)
    if (auto* m = stage_controller_->get_item_manager()) m->clip.emplace(std::array{l, t, r, b});
}

auto StgStageScript::api_ObjItem_IsMoveToPlayer_1(int id) -> bool {
  if (!obj_manager_) return false;
  auto& m = object_table();
  return m.is_item_slot(id) && m.items_.flags[m.row_index(id)].attract;
}

auto StgStageScript::api_ObjItem_SetMoveToPlayer_2(int id, bool enable) -> void {
  if (!obj_manager_) return;
  auto& m = object_table();
  if (m.is_item_slot(id)) {
    m.items_.flags[m.row_index(id)].attract = enable;
    if (auto* move = stage_objects().movement_at(id)) move->refresh();
    if (stage_controller_) stage_controller_->get_item_manager()->notify_move(id, enable, enable ? 4 : 2);
  }
}

auto StgStageScript::api_ObjItem_SetAutoCollectEnableFlags_2(int id, int flags) -> void {
  if (!obj_manager_ || !stage_controller_) return;
  auto& m = object_table();
  if (m.is_item_slot(id)) {
    m.items_.flags[m.row_index(id)].permit                  = (flags & 15) != 0;
    stage_controller_->get_item_manager()->options(id).mask = flags & 15;
  }
}

auto StgStageScript::api_ObjItem_SetIntersectionEnable_2(int id, bool enable) -> void {
  if (stage_controller_ && obj_manager_ && object_table().is_item_slot(id))
    stage_controller_->get_item_manager()->options(id).intersection = enable;
}

auto StgStageScript::api_ObjMove_GetPosition_1(int id) -> std::vector<double> {
  return {Func_ObjMove_GetX(id), Func_ObjMove_GetY(id)};
}

auto StgStageScript::api_ObjMove_CancelMovement_1(int id) -> void {
  if (obj_manager_)
    if (auto* m = stage_objects().movement_at(id)) m->cancel_movement();
}

auto StgStageScript::api_ObjStLaser_GetPermitExpand_1(int id) -> bool {
  if (!obj_manager_) return false;
  ShotViewType shot(stage_objects(), id);
  return shot.form() == ShotViewType::Beam::straight && !stage_objects().fixed_laser.contains(id);
}

auto StgStageScript::api_ObjStLaser_SetPermitExpand_2(int id, bool enable) -> void {
  if (!obj_manager_) return;
  ShotViewType shot(stage_objects(), id);
  if (shot.form() != ShotViewType::Beam::straight) return;
  if (enable) stage_objects().fixed_laser.erase(id);
  else stage_objects().fixed_laser.insert(id);
}

auto StgStageScript::api_ObjItem_SetAutoDelete_2(int id, bool enable) -> void {
  if (stage_controller_ && obj_manager_ && object_table().is_item_slot(id))
    stage_controller_->get_item_manager()->options(id).auto_delete = enable;
}

auto StgStageScript::api_ObjShot_GetIntersectionEnable_1(int id) -> bool {
  if (!obj_manager_) return false;
  ShotViewType obj(stage_objects(), id);
  return obj.valid() && obj.data.rules[obj.row].collision;
}

auto StgStageScript::api_ObjShot_SetGrazeFrame_2(int id, int frame) -> void {
  if (!obj_manager_) return;
  ShotViewType obj(stage_objects(), id);
  if (obj.valid()) obj.data.graze[obj.row] = frame;
}

auto StgStageScript::api_ObjMove_SetSpeedXY_3(int id, double x, double y) -> void {
  if (!obj_manager_) return;
  if (auto* m = stage_objects().movement_at(id)) {
    auto* p = m->get_pattern();
    if (!p || p->type_code() != MovePattern::TYPE_XY) m->set_pattern({m, MovePattern::TYPE_XY});
    p = m->get_pattern();
    p->set_speed_x(x);
    p->set_speed_y(y);
  }
}

auto StgStageScript::api_ObjMove_SetSpeedX_2(int id, double x) -> void {
  api_ObjMove_SetSpeedXY_3(id, x, api_ObjMove_GetSpeedY_1(id));
}

auto StgStageScript::api_ObjMove_SetSpeedY_2(int id, double y) -> void {
  api_ObjMove_SetSpeedXY_3(id, api_ObjMove_GetSpeedX_1(id), y);
}

auto StgStageScript::api_ObjMove_GetSpeedX_1(int id) -> double {
  if (!obj_manager_) return 0;
  auto* m = stage_objects().movement_at(id);
  return m ? m->speed_value() * std::cos(m->get_direction_angle() * std::numbers::pi / 180.) : 0;
}

auto StgStageScript::api_ObjMove_GetSpeedY_1(int id) -> double {
  if (!obj_manager_) return 0;
  auto* m = stage_objects().movement_at(id);
  return m ? m->speed_value() * std::sin(m->get_direction_angle() * std::numbers::pi / 180.) : 0;
}

auto StgStageScript::api_SetPlayerRebirthPosition_2(double x, double y) -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->rebirth_position = Position{x, y};
}

auto StgStageScript::api_SetPlayerShootdownEventEnable_1(bool enable) -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->notify_shootdown = enable;
}

auto StgStageScript::api_SetPlayerIntersectionEraseShot_1(bool enable) -> void {
  if (stage_controller_)
    if (auto* p = stage_controller_->borrow_player()) p->erase_on_contact = enable;
}

auto StgStageScript::api_GetAllShotID_1(int target) -> std::vector<ScriptValue> {
  if (!stage_controller_) return {};
  int owner = target == TARGET_ENEMY  ? ShotViewType::OWNER_ENEMY
            : target == TARGET_PLAYER ? ShotViewType::OWNER_PLAYER
                                      : ShotViewType::OWNER_NULL;
  return stage_controller_->get_shot_manager()->shot_ids(owner);
}

auto StgStageScript::api_ObjEnemy_SetAutoDelete_2(int id, bool enable) -> void {
  if (obj_manager_)
    if (auto p = as_stg_shared<StgEnemyObject>(object_table().acquire(id))) p->auto_delete = enable;
}

auto StgStageScript::api_ObjEnemy_SetEnableIntersectionPositionFetching_2(int id, bool enable) -> void {
  if (obj_manager_)
    if (auto p = as_stg_shared<StgEnemyObject>(object_table().acquire(id))) p->fetch_position = enable;
}

auto StgStageScript::api_ObjEnemyBossScene_SetUnloadCache_2(int id, bool enable) -> void {
  if (obj_manager_)
    if (auto p = as_stg_shared<StgEnemyBossSceneObject>(object_table().acquire(id))) p->unload_cache = enable;
}

auto StgStageScript::api_ObjItem_SetDefaultCollectMovement_2(int id, bool enable) -> void {
  if (stage_controller_ && obj_manager_ && object_table().is_item_slot(id))
    stage_controller_->get_item_manager()->options(id).default_motion = enable;
}

auto StgStageScript::api_ObjMove_SetProcessMovement_2(int id, bool enable) -> void {
  if (obj_manager_)
    if (auto* m = stage_objects().movement_at(id)) m->process_movement = enable;
}

auto StgStageScript::api_CreateShotC1_7(double x, double y, double sx, double sy, double angle, int image, int delay)
  -> int {
  auto id = number<int>(Func_CreateShotB1({x, y, sx, sy, image, delay}));
  if (obj_manager_ && id >= 0)
    if (auto* m = stage_objects().movement_at(id)) m->rotation = angle;
  return id;
}

auto StgStageScript::api_CreateShotC2_12(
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
      m->rotation      = angle;
      m->rotation_rate = velocity;
    }
  return id;
}

auto StgStageScript::api_ObjShot_SetIntersectionScaleXY_2(int id, double scale) -> void {
  api_ObjShot_SetIntersectionScaleXY_3(id, scale, scale);
}

auto StgStageScript::api_ObjShot_SetSpinAngularVelocity_2(int id, double spin) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() == ShotViewType::Beam::normal) obj.data.spin[obj.row] = spin;
  });
}

auto StgStageScript::api_ObjStLaser_SetEndPosition_3(int id, double x, double y) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    double dx = x - obj.get_position_x(), dy = y - obj.get_position_y();
    auto&  beam                = obj.data.lasers;
    beam.direction[obj.slot()] = std::atan2(dy, dx) * 180. / std::numbers::pi;
    beam.set_length(obj.slot(), number<int>(std::hypot(dx, dy)));
    auto& style     = stage_objects().shot_extras().styles.get(id);
    style.extension = 0;
    style.limit     = 0;
    style.length    = -1;
  });
}

auto StgStageScript::api_ObjStLaser_GetEndPosition_1(int id) -> std::vector<double> {
  std::vector<double> point(2);
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    auto& beam = obj.data.lasers;
    auto  a    = beam.direction[obj.slot()] * std::numbers::pi / 180.;
    point[0]   = obj.get_position_x() + beam.length[obj.slot()] * std::cos(a);
    point[1]   = obj.get_position_y() + beam.length[obj.slot()] * std::sin(a);
  });
  return point;
}

auto StgStageScript::api_ObjShot_SetIntersectionScaleXY_3(int id, double x, double y) -> void {
  shot_call(id, [&](auto&) {
    auto& s   = stage_objects().shot_extras().styles.get(id);
    s.scale_x = x;
    s.scale_y = y;
  });
}

auto StgStageScript::api_ObjShot_SetFixedAngle_2(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(id);
    s.fixed = enable;
  });
}

auto StgStageScript::api_ObjShot_SetPositionRounding_2(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s    = stage_objects().shot_extras().styles.get(id);
    s.rounding = enable;
  });
}

auto StgStageScript::api_ObjShot_SetFrameDeleteType_2(int id, int type) -> void {
  shot_call(id, [&](auto&) {
    auto& s       = stage_objects().shot_extras().styles.get(id);
    s.expiry_type = type;
  });
}

auto StgStageScript::api_ObjShot_SetEnemyIntersectionInvalidFrame_2(int id, int frame) -> void {
  shot_call(id, [&](auto&) {
    auto& s        = stage_objects().shot_extras().styles.get(id);
    s.hit_interval = frame;
  });
}

auto StgStageScript::api_ObjShot_SetDelayAlphaParameter_4(int id, double x, double y, double z) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(id);
    s.alpha = {x, y, z, s.alpha.lerp};
  });
}

auto StgStageScript::api_ObjShot_SetDelayAngularVelocity_2(int id, double velocity) -> void {
  shot_call(id, [&](auto&) {
    auto& s    = stage_objects().shot_extras().styles.get(id);
    s.velocity = velocity;
  });
}

auto StgStageScript::api_ObjShot_SetDelayBlendType_2(int id, int blend) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(id);
    s.blend = blend;
  });
}

auto StgStageScript::api_ObjShot_SetDelayColor_2(int id, std::int64_t color) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(id);
    s.tint  = static_cast<unsigned>(color);
  });
}

auto StgStageScript::api_ObjShot_SetDelayColoringEnable_2(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s     = stage_objects().shot_extras().styles.get(id);
    s.color_mix = enable;
  });
}

auto StgStageScript::api_ObjShot_SetDelayGraphic_2(int id, int image) -> void {
  shot_call(id, [&](auto&) {
    auto& s   = stage_objects().shot_extras().styles.get(id);
    s.graphic = image;
  });
}

auto StgStageScript::api_ObjShot_SetDelayMode_4(int id, int mode, int scale, int alpha) -> void {
  shot_call(id, [&](auto&) {
    auto& s      = stage_objects().shot_extras().styles.get(id);
    s.mode       = mode;
    s.size.lerp  = scale;
    s.alpha.lerp = alpha;
  });
}

auto StgStageScript::api_ObjShot_SetDelayMotionEnable_2(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(id);
    s.move  = enable;
  });
}

auto StgStageScript::api_ObjShot_SetDelayScaleParameter_4(int id, double x, double y, double z) -> void {
  shot_call(id, [&](auto&) {
    auto& s = stage_objects().shot_extras().styles.get(id);
    s.size  = {x, y, z, s.size.lerp};
  });
}

auto StgStageScript::api_ObjShot_SetDelayScalingEnable_2(int id, bool enable) -> void {
  shot_call(id, [&](auto&) {
    auto& s     = stage_objects().shot_extras().styles.get(id);
    s.scale_mix = enable;
  });
}

auto StgStageScript::api_ObjLaser_SetExtendRate_2(int id, double rate) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() == ShotViewType::Beam::normal) return;
    auto& s     = stage_objects().shot_extras().styles.get(id);
    s.extension = rate;
  });
}

auto StgStageScript::api_ObjLaser_SetMaxLength_2(int id, int limit) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() == ShotViewType::Beam::normal) return;
    auto& s = stage_objects().shot_extras().styles.get(id);
    s.limit = limit;
  });
}

auto StgStageScript::api_ObjStLaser_SetEnd_2(int id, bool enable) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    auto& s = stage_objects().shot_extras().styles.get(id);
    s.end   = enable;
  });
}

auto StgStageScript::api_ObjStLaser_SetEndGraphic_2(int id, int image) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    auto& s       = stage_objects().shot_extras().styles.get(id);
    s.end_graphic = image;
  });
}

auto StgStageScript::api_ObjStLaser_SetDelayScale_3(int id, double x, double y) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() != ShotViewType::Beam::straight) return;
    auto& s    = stage_objects().shot_extras().styles.get(id);
    s.source_x = x;
    s.source_y = y;
  });
}

auto StgStageScript::pattern_shot(int id) -> ShotPattern* {
  if (!obj_manager_) return nullptr;
  auto& patterns = stage_objects().patterns;
  auto  it       = patterns.find(id);
  if (it == patterns.end()) return nullptr;
  auto owner = it->second.owner.lock();
  if (!owner || object_table().get_object(id) != owner) {
    patterns.erase(it);
    return nullptr;
  }
  return it->second.pattern.get();
}

auto StgStageScript::api_ObjPatternShot_Create_0() -> int {
  if (!obj_manager_) return ID_INVALID;
  int id = api_Obj_Create_0();
  if (id >= 0) stage_objects().patterns[id] = {object_table().get_object(id), std::make_unique<ShotPattern>()};
  return id;
}

auto StgStageScript::api_ObjPatternShot_FireReturn_1(int id) -> std::vector<ScriptValue> {
  std::vector<ScriptValue> ids;
  auto*                    p = pattern_shot(id);
  if (!p || p->image < 0 || p->way <= 0 || p->stack <= 0 || !stage_controller_) return ids;
  auto   pattern = *p;
  double x = Func_ObjMove_GetX(pattern.parent), y = Func_ObjMove_GetY(pattern.parent);
  auto   base = pattern.angle;
  if (pattern.kind % 2) base += std::atan2(Func_GetPlayerY() - y, Func_GetPlayerX() - x) * 180 / std::numbers::pi;
  for (int i{}; i < pattern.way; ++i)
    for (int j{}; j < pattern.stack; ++j) {
      if (ids.size() >= 65536) return ids;
      double speed =
        pattern.stack > 1 ? std::lerp(pattern.speed, pattern.last, double(j) / (pattern.stack - 1)) : pattern.speed;
      double angle = base
                   + (pattern.kind < 2 ? (i - (pattern.way - 1) * .5) * pattern.spread
                                       : 360. * i / pattern.way + j * pattern.spread);
      double r     = angle * std::numbers::pi / 180;
      auto   px = x + pattern.radius * std::cos(r), py = y + pattern.radius * std::sin(r);
      auto   shot = number<int>(Func_CreateShotA1({px, py, speed, angle, double(pattern.image), 0.}));
      if (shot < 0) return ids;
      Func_ObjRender_SetBlendType({shot, pattern.blend});
      ids.push_back(ScriptValue::integer(shot));
    }
  return ids;
}

auto StgStageScript::api_ObjPatternShot_SetAngle_3(int id, double angle, double spread) -> void {
  if (auto* p = pattern_shot(id)) {
    p->angle  = angle;
    p->spread = spread;
  }
}

auto StgStageScript::api_ObjPatternShot_SetGraphic_2(int id, int image) -> void {
  if (auto* p = pattern_shot(id)) { p->image = image; }
}

auto StgStageScript::api_ObjPatternShot_SetInitialBlendMode_2(int id, int blend) -> void {
  if (auto* p = pattern_shot(id)) { p->blend = blend; }
}

auto StgStageScript::api_ObjPatternShot_SetParentObject_2(int id, int parent) -> void {
  if (auto* p = pattern_shot(id)) { p->parent = parent; }
}

auto StgStageScript::api_ObjPatternShot_SetPatternType_2(int id, int kind) -> void {
  if (auto* p = pattern_shot(id)) { p->kind = kind; }
}

auto StgStageScript::api_ObjPatternShot_SetShootRadius_2(int id, double radius) -> void {
  if (auto* p = pattern_shot(id)) { p->radius = radius; }
}

auto StgStageScript::api_ObjPatternShot_SetShotCount_3(int id, int way, int stack) -> void {
  if (auto* p = pattern_shot(id)) {
    p->way   = way;
    p->stack = stack;
  }
}

auto StgStageScript::api_ObjPatternShot_SetShotType_2(int id, int type) -> void {
  if (auto* p = pattern_shot(id)) { p->shot = type; }
}

auto StgStageScript::api_ObjPatternShot_SetSpeed_3(int id, double speed, double last) -> void {
  if (auto* p = pattern_shot(id)) {
    p->speed = speed;
    p->last  = last;
  }
}

auto StgStageScript::api_ObjCrLaser_SetTipCapping_2(int id, bool enable) -> void {
  shot_call(id, [&](auto& obj) {
    if (obj.form() == ShotViewType::Beam::curve) stage_objects().shot_extras().styles.get(id).cap = enable;
  });
}

auto StgStageScript::api_CreateShotA2_9(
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

auto StgStageScript::api_ObjMove_SetDestAtFrame_5(int id, double x, double y, int frames, int mode) -> void {
  if (!obj_manager_) return;
  if (auto* obj = stage_objects().movement_at(id)) {
    stg::MovePattern pattern(obj, stg::MovePattern::TYPE_LINE);
    pattern.set_at_frame({x, y}, frames, mode);
    obj->set_pattern(pattern);
  }
}
}  // namespace engine::stg::game
