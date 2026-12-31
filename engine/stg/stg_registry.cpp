module dnc.engine.stg.game;
import std;
import dnc.engine.script.bind;
import dnc.engine.script.dialect;

namespace ranges = std::ranges;

namespace engine::stg::game {
namespace {
auto make_const = [](std::string_view name, auto n) { return script::dx_constant<decltype(n)::value>(name); };

constexpr std::array<script::BindingTrait, 20> stg_control_traits{
  {
   {"Func_GetScore", "", true},
   {"Func_AddScore", "", true},
   {"Func_GetGraze", "", true},
   {"Func_AddGraze", "", true},
   {"Func_GetPoint", "", true},
   {"Func_AddPoint", "", true},
   {"Func_IsReplay", "", true},
   {"Func_GetCurrentFps", "", true},
   {"Func_GetStageTime", "", true},
   {"Func_GetStageTimeF", "", true},
   {"Func_GetPackageTime", "", true},
   {"Func_GetStgFrameLeft", "", true},
   {"Func_GetStgFrameTop", "", true},
   {"Func_GetStgFrameWidth", "", true},
   {"Func_GetStgFrameHeight", "", true},
   {"Func_GetMainPackageScriptPath", "", true},
   {"Func_GetPlayerID", "", true},
   {"Func_GetPlayerReplayName", "", true},
   {"Func_GetFreePlayerScriptCount", "", true},
   {"Func_IsValidReplayIndex", "", true},
   }
};

constexpr std::array<script::BindingTrait, 1> stg_package_traits{
  {
   {"Func_GetStageSceneState", "", true},
   }
};

constexpr std::array<script::BindingTrait, 132> stg_stage_traits{
  {
   {"Func_GetStgFrameRenderPriorityMinI", "", true},
   {"Func_GetStgFrameRenderPriorityMaxI", "", true},
   {"Func_GetItemRenderPriorityI", "", true},
   {"Func_GetShotRenderPriorityI", "", true},
   {"Func_GetPlayerRenderPriorityI", "", true},
   {"Func_GetCameraFocusPermitPriorityI", "", true},
   {"Func_GetReplayFps", "", true},
   {"Func_GetPlayerObjectID", "", true},
   {"Func_SetPlayerSpeed", "", true},
   {"Func_SetPlayerClip", "", true},
   {"Func_SetPlayerLife", "", true},
   {"Func_SetPlayerSpell", "", true},
   {"Func_SetPlayerPower", "", true},
   {"Func_SetPlayerInvincibilityFrame", "", true},
   {"Func_SetPlayerDownStateFrame", "", true},
   {"Func_SetPlayerRebirthFrame", "", true},
   {"Func_SetPlayerRebirthLossFrame", "", true},
   {"Func_SetPlayerAutoItemCollectLine", "", true},
   {"Func_SetForbidPlayerShot", "", true},
   {"Func_SetForbidPlayerSpell", "", true},
   {"Func_GetPlayerX", "", true, script::NumericBinding::player_x},
   {"Func_GetPlayerY", "", true, script::NumericBinding::player_y},
   {"Func_GetPlayerState", "", true},
   {"Func_GetPlayerSpeed", "", true},
   {"Func_GetPlayerClip", "", true},
   {"Func_GetPlayerLife", "", true},
   {"Func_GetPlayerSpell", "", true},
   {"Func_GetPlayerPower", "", true},
   {"Func_GetPlayerInvincibilityFrame", "", true},
   {"Func_GetPlayerDownStateFrame", "", true},
   {"Func_GetPlayerRebirthFrame", "", true},
   {"Func_GetAngleToPlayer", "", true},
   {"Func_IsPermitPlayerShot", "", true},
   {"Func_IsPermitPlayerSpell", "", true},
   {"Func_IsPlayerLastSpellWait", "", true},
   {"Func_IsPlayerSpellActive", "", true},
   {"Func_GetPlayerScriptID", "", true},
   {"Func_GetEnemyBossSceneObjectID", "", true},
   {"Func_CreateShotA1", "", true, script::NumericBinding::shot_a1},
   {"Func_GetShotDelayRenderBlendType", "", true},
   {"Func_SetShotDelayRenderBlendType", "", true},
   {"Func_ObjShot_SetGrazeInvalidFrame", "", true},
   {"Func_GetShotCount", "", true},
   {"Func_SetShotAutoDeleteClip", "", true},
   {"Func_GetShotDataInfoA1", "", true},
   {"Func_CreateItemA1", "", true},
   {"Func_CreateItemA2", "", true},
   {"Func_CreateItemU1", "", true},
   {"Func_CreateItemU2", "", true},
   {"Func_CreateItemScore", "", true},
   {"Func_IsIntersected_Line_Circle", "", true},
   {"Func_IsIntersected_Obj_Obj", "", true},
   {"Func_ObjMove_SetX", "", true, script::NumericBinding::set_x},
   {"Func_ObjMove_SetY", "", true, script::NumericBinding::set_y},
   {"Func_ObjMove_SetPosition", "", true},
   {"Func_ObjMove_SetSpeed", "", true, script::NumericBinding::set_speed},
   {"Func_ObjMove_SetAngle", "", true, script::NumericBinding::set_angle},
   {"Func_ObjMove_SetAcceleration", "", true},
   {"Func_ObjMove_SetMaxSpeed", "", true},
   {"Func_ObjMove_SetAngularVelocity", "", true},
   {"Func_ObjMove_SetDestAtSpeed", "", true},
   {"Func_ObjMove_SetDestAtFrame", "", true},
   {"Func_ObjMove_SetDestAtWeight", "", true},
   {"Func_ObjMove_AddPatternA1", "", true},
   {"Func_ObjMove_AddPatternA2", "", true},
   {"Func_ObjMove_AddPatternA3", "", true},
   {"Func_ObjMove_AddPatternA4", "", true},
   {"Func_ObjMove_AddPatternB1", "", true},
   {"Func_ObjMove_AddPatternB2", "", true},
   {"Func_ObjMove_AddPatternB3", "", true},
   {"Func_ObjMove_GetX", "", true, script::NumericBinding::get_x},
   {"Func_ObjMove_GetY", "", true, script::NumericBinding::get_y},
   {"Func_ObjMove_GetSpeed", "", true, script::NumericBinding::get_speed},
   {"Func_ObjMove_GetAngle", "", true, script::NumericBinding::get_angle},
   {"Func_ObjEnemy_GetInfo", "", true},
   {"Func_ObjEnemy_SetLife", "", true},
   {"Func_ObjEnemy_AddLife", "", true},
   {"Func_ObjEnemy_SetDamageRate", "", true},
   {"Func_ObjEnemy_AddIntersectionCircleA", "", true},
   {"Func_ObjEnemy_SetIntersectionCircleToShot", "", true},
   {"Func_ObjEnemy_SetIntersectionCircleToPlayer", "", true},
   {"Func_ObjEnemyBossScene_GetInfo", "", true},
   {"Func_ObjEnemyBossScene_SetSpellTimer", "", true},
   {"Func_ObjShot_SetAutoDelete", "", true},
   {"Func_ObjShot_FadeDelete", "", true},
   {"Func_ObjShot_SetDeleteFrame", "", true},
   {"Func_ObjShot_SetDelay", "", true},
   {"Func_ObjShot_SetSpellResist", "", true},
   {"Func_ObjShot_SetGraphic", "", true},
   {"Func_ObjShot_SetSourceBlendType", "", true},
   {"Func_ObjShot_SetDamage", "", true},
   {"Func_ObjShot_SetPenetration", "", true},
   {"Func_ObjShot_SetEraseShot", "", true},
   {"Func_ObjShot_SetSpellFactor", "", true},
   {"Func_ObjShot_AddShotA1", "", true},
   {"Func_ObjShot_AddShotA2", "", true},
   {"Func_ObjShot_SetIntersectionCircleA1", "", true},
   {"Func_ObjShot_SetIntersectionCircleA2", "", true},
   {"Func_ObjShot_SetIntersectionLine", "", true},
   {"Func_ObjShot_SetIntersectionEnable", "", true},
   {"Func_ObjShot_SetItemChange", "", true},
   {"Func_ObjShot_GetDelay", "", true},
   {"Func_ObjShot_GetDamage", "", true},
   {"Func_ObjShot_GetPenetration", "", true},
   {"Func_ObjShot_IsSpellResist", "", true},
   {"Func_ObjShot_GetImageID", "", true},
   {"Func_ObjLaser_SetLength", "", true},
   {"Func_ObjLaser_SetRenderWidth", "", true},
   {"Func_ObjLaser_SetIntersectionWidth", "", true},
   {"Func_ObjLaser_SetInvalidLength", "", true},
   {"Func_ObjLaser_SetGrazeInvalidFrame", "", true},
   {"Func_ObjLaser_SetItemDistance", "", true},
   {"Func_ObjLaser_GetLength", "", true},
   {"Func_ObjLaser_GetRenderWidth", "", true},
   {"Func_ObjLaser_GetIntersectionWidth", "", true},
   {"Func_ObjStLaser_SetAngle", "", true},
   {"Func_ObjStLaser_GetAngle", "", true},
   {"Func_ObjStLaser_SetSource", "", true},
   {"Func_ObjCrLaser_SetTipDecrement", "", true},
   {"Func_ObjItem_Create", "", true},
   {"Func_ObjItem_Regist", "", true},
   {"Func_ObjItem_SetItemID", "", true},
   {"Func_ObjItem_SetRenderScoreEnable", "", true},
   {"Func_ObjItem_SetAutoCollectEnable", "", true},
   {"Func_ObjItem_SetDefinedMovePatternA1", "", true},
   {"Func_ObjItem_GetInfo", "", true},
   {"Func_ObjPlayer_AddIntersectionCircleA1", "", true},
   {"Func_ObjPlayer_AddIntersectionCircleA2", "", true},
   {"Func_ObjPlayer_ClearIntersection", "", true},
   {"Func_ObjCol_IsIntersected", "", true},
   {"Func_ObjCol_GetListOfIntersectedEnemyID", "", true},
   {"Func_ObjCol_GetIntersectedCount", "", true},
   }
};

constexpr std::array<script::BindingTrait, 0> stg_stageshot_traits{{}};

constexpr std::array<script::BindingTrait, 5> stg_stageplayer_traits{
  {
   {"Func_ObjSpell_SetDamage", "", true},
   {"Func_ObjSpell_SetPenetration", "", true},
   {"Func_ObjSpell_SetEraseShot", "", true},
   {"Func_ObjSpell_SetIntersectionCircle", "", true},
   {"Func_ObjSpell_SetIntersectionLine", "", true},
   }
};

constexpr auto ctrl_fns =
  script::collect_prefixed_bindings<StgControlScript, script::DxAdapter, "Func_", stg_control_traits>();
constexpr auto pkg_fns =
  script::collect_prefixed_bindings<StgPackageScript, script::DxAdapter, "Func_", stg_package_traits>();
constexpr auto stage_fns =
  script::collect_prefixed_bindings<StgStageScript, script::DxAdapter, "Func_", stg_stage_traits>();
constexpr auto shot_fns =
  script::collect_prefixed_bindings<StgStageShotScript, script::DxAdapter, "Func_", stg_stageshot_traits>();
constexpr auto player_fns =
  script::collect_prefixed_bindings<StgStagePlayerScript, script::DxAdapter, "Func_", stg_stageplayer_traits>();

enum class StageEvent : int {
  EV_REQUEST_SPELL_SCORE[[= script::ScriptConst{.dialects = sx_mask}]]               = extended_event(6),
  EV_REQUEST_REPLAY_TARGET_COMMON_AREA[[= script::ScriptConst{.dialects = sx_mask}]] = extended_event(7),
  EV_TIMEOUT[[= script::ScriptConst{.dialects = sx_mask}]]                           = extended_event(8),
  EV_START_BOSS_SPELL[[= script::ScriptConst{.dialects = sx_mask}]]                  = extended_event(9),
  EV_END_BOSS_SPELL[[= script::ScriptConst{.dialects = sx_mask}]]                    = extended_event(9) + 1,
  EV_GAIN_SPELL[[= script::ScriptConst{.dialects = sx_mask}]]                        = extended_event(10),
  EV_START_BOSS_STEP[[= script::ScriptConst{.dialects = sx_mask}]]                   = extended_event(11),
  EV_END_BOSS_STEP[[= script::ScriptConst{.dialects = sx_mask}]]                     = extended_event(12),
  EV_PLAYER_SHOOTDOWN[[= script::ScriptConst{.dialects = sx_mask}]]                  = extended_event(13),
  EV_PLAYER_SPELL[[= script::ScriptConst{.dialects = sx_mask}]]                      = extended_event(14),
  EV_PLAYER_REBIRTH[[= script::ScriptConst{.dialects = sx_mask}]]                    = extended_event(15),
  EV_PAUSE_ENTER[[= script::ScriptConst{.dialects = sx_mask}]]                       = extended_event(16),
  EV_PAUSE_LEAVE[[= script::ScriptConst{.dialects = sx_mask}]]                       = extended_event(17),
};
constexpr auto event_constants = script::collect_enum_constants<StageEvent, script::NativeFunction, make_const>();
enum class ShotEvent : int {
  EV_DELETE_SHOT_IMMEDIATE[[= script::ScriptConst{.dialects = sx_mask}]] = extended_event(18),
  EV_DELETE_SHOT_TO_ITEM[[= script::ScriptConst{.dialects = sx_mask}]]   = extended_event(19),
  EV_DELETE_SHOT_FADE[[= script::ScriptConst{.dialects = sx_mask}]]      = extended_event(20),
};
constexpr auto shot_events = script::collect_enum_constants<ShotEvent, script::NativeFunction, make_const>();
static_assert(event_constants.size() == 13 && shot_events.size() == 3);

constexpr auto ctrl_consts = script::collect_enum_constants<StgControlConstant, script::NativeFunction, make_const>();
constexpr auto ctrl_consts_tail =
  script::collect_enum_constants<StgControlConstantTail, script::NativeFunction, make_const>();
constexpr auto pkg_consts   = script::collect_enum_constants<StgPackageConstant, script::NativeFunction, make_const>();
constexpr auto stage_consts = script::collect_enum_constants<StgStageConstant, script::NativeFunction, make_const>();
constexpr std::array<script::EnumAlias, 1> sys_aliases{{{"stg_system_function_marker", "__stgSystemFunction__"}}};
constexpr auto                             sys_consts =
  script::collect_enum_constants<StgStageSystemConstant, script::NativeFunction, make_const, sys_aliases>();
constexpr auto item_consts = script::collect_enum_constants<StgStageItemConstant, script::NativeFunction, make_const>();
constexpr auto shot_consts = script::collect_enum_constants<StgStageShotConstant, script::NativeFunction, make_const>();
constexpr auto player_consts =
  script::collect_enum_constants<StgStagePlayerConstant, script::NativeFunction, make_const>();

constexpr std::array pause_marker{dx_constant<0>("__stgPauseFunction__")};
constexpr std::array end_marker{dx_constant<0>("__stgEndFunction__")};
constexpr std::array save_marker{dx_constant<0>("__stgReplaySaveFunction__")};

constexpr auto extended_constants = [] consteval {
  std::array<script::NativeFunction, stage_consts.size() - 2> table{};
  std::size_t                                                 index{};
  for (auto entry: stage_consts) {
    if (entry.name == "SCREEN_WIDTH" || entry.name == "SCREEN_HEIGHT") continue;
    if ((entry.name.starts_with("INFO_") && entry.number >= 111) || entry.name.starts_with("TARGET_"))
      entry.number = stage_selector(entry.number);
    else if (entry.name.starts_with("OBJ_")) entry.number = dx::extended_stage_type(entry.number);
    table[index++] = entry;
  }
  return table;
}();

static_assert(ctrl_fns.size() == 70);
static_assert(ctrl_consts.size() == 16 && ctrl_consts_tail.size() == 39);
static_assert(pkg_fns.size() == 12 && pkg_consts.size() == 4);
constexpr auto classic = [](auto const& entry) { return entry.dialects == std::to_underlying(script::Dialect::core); };
static_assert(ranges::count_if(stage_fns, classic) == 185);
static_assert(ranges::count_if(stage_consts, classic) == 82);
static_assert(stage_fns.size() == 372 && stage_consts.size() == 151);
static_assert(sys_consts.size() == 1 && item_consts.size() == 5);
static_assert(shot_fns.size() == 1 && shot_consts.size() == 3);
static_assert(player_fns.size() == 12 && player_consts.size() == 5);
}  // namespace

auto register_stg_control_bindings(StgControlScript& s) -> void {
  s.add_function<ctrl_consts>();
  s.add_function<ctrl_fns>();
  s.add_function<ctrl_consts_tail>();
}

auto register_stg_package_bindings(StgPackageScript& s) -> void {
  s.add_function<pkg_fns>();
  s.add_function<pkg_consts>();
}

auto register_stg_stage_bindings(StgStageScript& s) -> void {
  s.add_function<stage_fns>();
  if (s.typed_script()) s.add_function<extended_constants>();
  else s.add_function<stage_consts>();
  s.add_function<event_constants>();
}

auto register_stg_stagesystem_constants(StgStageSystemScript& s) -> void { s.add_function<sys_consts>(); }

auto register_stg_stageitem_constants(StgStageItemScript& s) -> void {
  s.add_function<item_consts>();
  s.add_function<shot_events>();
}

auto register_stg_stageshot_bindings(StgStageShotScript& s) -> void {
  s.add_function<shot_consts>();
  s.add_function<shot_events>();
  if (!s.typed_script()) s.add_function<shot_fns>();
}

auto register_stg_stageplayer_bindings(StgStagePlayerScript& s) -> void {
  s.add_function<player_fns>();
  s.add_function<player_consts>();
}

auto register_pause_marker(StgPauseSceneScript& s) -> void { s.add_function<pause_marker>(); }

auto register_end_marker(StgEndSceneScript& s) -> void { s.add_function<end_marker>(); }

auto register_save_marker(StgReplaySaveScript& s) -> void { s.add_function<save_marker>(); }
}  // namespace engine::stg::game
