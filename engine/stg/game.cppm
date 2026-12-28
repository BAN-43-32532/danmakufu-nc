export module dnc.engine.stg.game;
import std;
import dnc.engine.core.type;
export import dnc.engine.session.dx;
export import dnc.engine.stg.system;
export import dnc.engine.stg.actor;
export import dnc.engine.stg.shot;
export import dnc.engine.stg.data;
export import dnc.engine.stg.controller;
import dnc.engine.audio.sound;
import dnc.engine.session.vfs_host;
import dnc.engine.core.record;
import dnc.engine.core.utility;
import dnc.engine.sim.ecs;
import dnc.engine.core.job;
import dnc.engine.simd;
import dnc.engine.script.bind;
import dnc.engine.script.dialect;
import dnc.engine.script.vm;
import dnc.engine.script.client;
import dnc.engine.core.math;
import dnc.engine.stg.metadata;
import dnc.engine.session.render_session;
import dnc.engine.session.render_type;
import dnc.engine.core.vfs;

export namespace engine::stg::game {
static_assert(!std::is_polymorphic_v<runtime::ScriptClientBase>);
using ScriptCommonData        = runtime::ScriptCommonData;
using ScriptCommonDataManager = runtime::ScriptCommonDataManager;
using runtime::ScriptClientBase;
using runtime::value;
using script::dx_constant;
using script::DxAdapter;
using script::number;
using script::NumericBinding;
inline constexpr auto woo_mask = std::to_underlying(script::Dialect::ph3_woo);
inline constexpr auto sx_mask  = std::to_underlying(script::Dialect::ph3sx);
inline constexpr auto zl_mask  = std::to_underlying(script::Dialect::zlabel);
using script::Parameters;
using script::real_descriptor;
using script::ScriptValue;
using script::VirtualMachine;
double object_leaf(NumericBinding, void*, double const*, world::SlotGuard*, unsigned);

struct CounterUpdate {
  std::int64_t current{};
  double       amount{};
};

struct TargetPosition {
  int x{}, y{};
};

[[nodiscard]] auto bounded_increment(CounterUpdate update) noexcept -> std::int64_t;
[[nodiscard]] auto target_distance(TargetPosition point, TargetPosition origin) noexcept -> std::int64_t;

[[nodiscard]] auto read_player_source(auto& reader, std::string& source) -> bool {
  int const size = reader.get_file_size();
  if (size < 0) return false;
  source.resize(static_cast<std::size_t>(size));
  return size == 0 || reader.read_into(source.data(), static_cast<std::size_t>(size)) == static_cast<std::size_t>(size);
}

enum class StgControlConstant : std::int16_t {
  KEY_INVALID       = -1,
  VK_LEFT           = 0,
  VK_RIGHT          = 1,
  VK_UP             = 2,
  VK_DOWN           = 3,
  VK_SHOT           = 6,
  VK_BOMB           = 7,
  VK_SPELL          = 7,
  VK_SLOWMOVE       = 8,
  VK_USER1          = 9,
  VK_USER2          = 10,
  VK_OK             = 4,
  VK_CANCEL         = 5,
  VK_PAUSE          = 11,
  VK_USER_ID_STAGE  = 256,
  VK_USER_ID_PLAYER = 512,
};

enum class StgControlConstantTail : int {
  EV_APP_LOSE_FOCUS [[= script::ScriptConst{.dialects = sx_mask}]] = 10000,
  EV_APP_RESTORE_FOCUS [[= script::ScriptConst{.dialects = sx_mask}]] = 10001,
    EV_USER_COUNT       = 100000,
    EV_USER             = 1000000,
    EV_USER_SYSTEM      = 2000000,
    EV_USER_STAGE       = 3000000,
    EV_USER_PLAYER      = 4000000,
    EV_USER_PACKAGE     = 5000000,
    TYPE_SCRIPT_ALL     = -1,
  TYPE_SCRIPT_PLAYER            = 1,
  TYPE_SCRIPT_SINGLE            = 2,
  TYPE_SCRIPT_PLURAL            = 3,
  TYPE_SCRIPT_STAGE             = 4,
  TYPE_SCRIPT_PACKAGE           = 5,
  INFO_SCRIPT_TYPE              = 6,
  INFO_SCRIPT_PATH              = 7,
  INFO_SCRIPT_ID                = 8,
  INFO_SCRIPT_TITLE             = 9,
  INFO_SCRIPT_TEXT              = 10,
  INFO_SCRIPT_IMAGE             = 11,
  INFO_SCRIPT_REPLAY_NAME       = 12,
  REPLAY_FILE_PATH              = 13,
  REPLAY_DATE_TIME              = 14,
  REPLAY_USER_NAME              = 15,
  REPLAY_TOTAL_SCORE            = 16,
  REPLAY_FPS_AVERAGE            = 17,
  REPLAY_PLAYER_NAME            = 18,
  REPLAY_STAGE_INDEX_LIST       = 19,
  REPLAY_STAGE_START_SCORE_LIST = 20,
  REPLAY_STAGE_LAST_SCORE_LIST  = 21,
  REPLAY_COMMENT                = 22,
  REPLAY_INDEX_ACTIVE           = 0,
  REPLAY_INDEX_DIGIT_MIN        = 1,
  REPLAY_INDEX_DIGIT_MAX        = 99,
  REPLAY_INDEX_USER             = 100,
  RESULT_CANCEL                 = 23,
  RESULT_END                    = 24,
  RESULT_RETRY                  = 25,
  RESULT_SAVE_REPLAY            = 26,
};

enum class StgPackageConstant : std::uint8_t {
  STAGE_STATE_FINISHED     = 1,
  STAGE_RESULT_BREAK_OFF   = 1,
  STAGE_RESULT_PLAYER_DOWN = 2,
  STAGE_RESULT_CLEARED     = 3,
};

enum class StgStageConstant : int {
  DELAY_DEFAULT [[= script::ScriptConst{.dialects = sx_mask}]] = 0,
  EV_DELETE_SHOT_PLAYER [[= script::ScriptConst{.dialects = sx_mask}]] = 1003,
  INFO_EXISTS [[= script::ScriptConst{.dialects = sx_mask}]] = 36,
  INFO_IS_FIXED_ANGLE [[= script::ScriptConst{.dialects = sx_mask}]] = 43,
  INFO_IS_REQUIRE_ALL_DOWN [[= script::ScriptConst{.dialects = sx_mask}]] = 21,
  INFO_ITEM_MOVE_TYPE [[= script::ScriptConst{.dialects = sx_mask}]] = 34,
  ITEM_AUTOCOLLECT_COLLECT_ALL [[= script::ScriptConst{.dialects = sx_mask}]] = 2,
  ITEM_AUTOCOLLECT_COLLECT_CIRCLE [[= script::ScriptConst{.dialects = sx_mask}]] = 8,
  ITEM_AUTOCOLLECT_PLAYER_SCOPE [[= script::ScriptConst{.dialects = sx_mask}]] = 1,
  ITEM_AUTOCOLLECT_POC_LINE [[= script::ScriptConst{.dialects = sx_mask}]] = 4,
  ITEM_MOVE_SCORE [[= script::ScriptConst{.dialects = sx_mask}]] = 4,
  MOVE_ANGLE [[= script::ScriptConst{.dialects = sx_mask}]] = 1,
  MOVE_LINE [[= script::ScriptConst{.dialects = sx_mask}]] = 4,
  MOVE_OTHER [[= script::ScriptConst{.dialects = sx_mask}]] = -1,
  MOVE_XY [[= script::ScriptConst{.dialects = sx_mask}]] = 2,
  MOVE_XY_ANGLE [[= script::ScriptConst{.dialects = sx_mask}]] = 3,
  OWNER_PLAYER [[= script::ScriptConst{.dialects = sx_mask}]] = 0,
  TOPLAYER_CHANGE [[= script::ScriptConst{.dialects = sx_mask}]] = 16777216,
  TRANSFORM_WAIT [[= script::ScriptConst{.dialects = sx_mask}]] = 0,
  TRANSFORM_ADD_SPEED_ANGLE [[= script::ScriptConst{.dialects = sx_mask}]] = 1,
  TRANSFORM_ANGULAR_MOVE [[= script::ScriptConst{.dialects = sx_mask}]] = 2,
  TRANSFORM_N_DECEL_CHANGE [[= script::ScriptConst{.dialects = sx_mask}]] = 3,
  TRANSFORM_GRAPHIC_CHANGE [[= script::ScriptConst{.dialects = sx_mask}]] = 4,
  TRANSFORM_BLEND_CHANGE [[= script::ScriptConst{.dialects = sx_mask}]] = 5,
  TRANSFORM_TO_SPEED_ANGLE [[= script::ScriptConst{.dialects = sx_mask}]] = 6,
  TRANSFORM_ADDPATTERN_A1 [[= script::ScriptConst{.dialects = sx_mask}]] = 7,
  TRANSFORM_ADDPATTERN_A2 [[= script::ScriptConst{.dialects = sx_mask}]] = 8,
  TRANSFORM_ADDPATTERN_B1 [[= script::ScriptConst{.dialects = sx_mask}]] = 9,
  TRANSFORM_ADDPATTERN_B2 [[= script::ScriptConst{.dialects = sx_mask}]] = 10,
  TRANSFORM_ADDPATTERN_C1 [[= script::ScriptConst{.dialects = sx_mask}]] = 11,
  TRANSFORM_ADDPATTERN_C2 [[= script::ScriptConst{.dialects = sx_mask}]] = 12,
  SCREEN_WIDTH                         = 640,
  SCREEN_HEIGHT                        = 480,
  TYPE_ALL                             = 4,
  TYPE_SHOT                            = 5,
  TYPE_CHILD                           = 6,
  TYPE_IMMEDIATE                       = 7,
  TYPE_FADE                            = 8,
  TYPE_ITEM                            = 3,
  STATE_NORMAL                         = 0,
  STATE_HIT                            = 1,
  STATE_DOWN                           = 2,
  STATE_END                            = 3,
  ITEM_1UP                                                                  = -65536,
  ITEM_1UP_S                           = -65535,
  ITEM_SPELL                           = -65534,
  ITEM_SPELL_S                         = -65533,
  ITEM_POWER                           = -65532,
  ITEM_POWER_S                         = -65531,
  ITEM_POINT                           = -65530,
  ITEM_POINT_S                         = -65529,
    ITEM_USER = 0,
  ITEM_MOVE_DOWN                       = 2,
  ITEM_MOVE_TOPLAYER                   = 3,
    OBJ_PLAYER = 100,
  OBJ_SPELL_MANAGE                     = 101,
  OBJ_SPELL                            = 102,
  OBJ_ENEMY                            = 103,
  OBJ_ENEMY_BOSS                       = 104,
  OBJ_ENEMY_BOSS_SCENE                 = 105,
  OBJ_SHOT                             = 106,
  OBJ_LOOSE_LASER                      = 107,
  OBJ_STRAIGHT_LASER                   = 108,
  OBJ_CURVE_LASER                      = 109,
  OBJ_ITEM                             = 110,
  INFO_LIFE                            = 111,
  INFO_DAMAGE_RATE_SHOT                = 112,
  INFO_DAMAGE_RATE_SPELL               = 113,
  INFO_SHOT_HIT_COUNT                  = 114,
  INFO_TIMER                           = 115,
  INFO_TIMERF                          = 116,
  INFO_ORGTIMERF                       = 117,
  INFO_IS_SPELL                        = 118,
  INFO_IS_LAST_SPELL                   = 119,
  INFO_IS_DURABLE_SPELL                = 120,
  INFO_SPELL_SCORE                     = 121,
  INFO_REMAIN_STEP_COUNT               = 122,
  INFO_ACTIVE_STEP_LIFE_COUNT          = 123,
  INFO_ACTIVE_STEP_TOTAL_MAX_LIFE      = 124,
  INFO_ACTIVE_STEP_TOTAL_LIFE          = 125,
  INFO_ACTIVE_STEP_LIFE_RATE_LIST      = 126,
  INFO_IS_LAST_STEP                    = 127,
  INFO_PLAYER_SHOOTDOWN_COUNT          = 128,
  INFO_PLAYER_SPELL_COUNT              = 129,
  INFO_CURRENT_LIFE                    = 130,
  INFO_CURRENT_LIFE_MAX                = 131,
  INFO_ITEM_SCORE                      = 132,
  INFO_RECT                            = 133,
  INFO_DELAY_COLOR                     = 134,
  INFO_BLEND                           = 135,
  INFO_COLLISION                       = 136,
  INFO_COLLISION_LIST                  = 137,
    EV_REQUEST_LIFE = 1,
  EV_REQUEST_TIMER                     = 2,
  EV_REQUEST_IS_SPELL                  = 3,
  EV_REQUEST_IS_LAST_SPELL             = 4,
  EV_REQUEST_IS_DURABLE_SPELL          = 5,
  EV_REQUEST_SPELL_SCORE               = 6,
  EV_REQUEST_REPLAY_TARGET_COMMON_AREA = 7,
  EV_TIMEOUT                           = 8,
  EV_START_BOSS_SPELL                  = 9,
  EV_GAIN_SPELL                        = 10,
  EV_START_BOSS_STEP                   = 11,
  EV_END_BOSS_STEP                     = 12,
  EV_PLAYER_SHOOTDOWN                  = 13,
  EV_PLAYER_SPELL                      = 14,
  EV_PLAYER_REBIRTH                    = 15,
  EV_PAUSE_ENTER                       = 16,
  EV_PAUSE_LEAVE                       = 17,
  TARGET_ALL                           = 21,
  TARGET_ENEMY                         = 22,
  TARGET_PLAYER                        = 23,
  NO_CHANGE                            = -16777216,
  DELAY_LERP [[= script::ScriptConst{.dialects = sx_mask}]]                  = 1,
  EV_CANCEL_ITEM [[= script::ScriptConst{.dialects = sx_mask}]]              = 1102,
  EV_COLLECT_ITEM [[= script::ScriptConst{.dialects = sx_mask}]]             = 1101,
  EV_REQUEST_REQUIRE_ALL_DOWN [[= script::ScriptConst{.dialects = sx_mask}]] = 6,
  INFO_MAXIMUM_DAMAGE [[= script::ScriptConst{.dialects = sx_mask}]]          = 13,
  INFO_DAMAGE_PREVIOUS_FRAME [[= script::ScriptConst{.dialects = sx_mask}]]   = 14,
  INFO_ITEM_TYPE [[= script::ScriptConst{.dialects = sx_mask}]]              = 35,
  INFO_PATH [[= script::ScriptConst{.dialects = sx_mask}]]                   = 37,
  ITEM_AUTOCOLLECT_ALL [[= script::ScriptConst{.dialects = sx_mask}]]        = 15,
  OWNER_ENEMY [[= script::ScriptConst{.dialects = sx_mask}]]                 = 1,
  ANGLE_FOLLOW [[= script::ScriptConst{.dialects = zl_mask}]] = 3,
  OBJ_MOVE_PARENT [[= script::ScriptConst{.dialects = zl_mask}]] = 140,
  OBJ_SHOT_PATTERN [[= script::ScriptConst{.dialects = sx_mask}]] = 138,
  MOVE_NONE [[= script::ScriptConst{.dialects = sx_mask}]] = 0,
  UNCAPPED_MAX [[= script::ScriptConst{.dialects = sx_mask}]] = 16777216,
  REBIRTH_DEFAULT [[= script::ScriptConst{.dialects = sx_mask}]] = -99999,
  PATTERN_BASEPOINT_RESET [[= script::ScriptConst{.dialects = sx_mask}]] = -65536,
  PATTERN_FAN [[= script::ScriptConst{.dialects = sx_mask}]] = 0,
  PATTERN_FAN_AIMED [[= script::ScriptConst{.dialects = sx_mask}]] = 1,
  PATTERN_RING [[= script::ScriptConst{.dialects = sx_mask}]] = 2,
  PATTERN_RING_AIMED [[= script::ScriptConst{.dialects = sx_mask}]] = 3,
  PATTERN_ARROW [[= script::ScriptConst{.dialects = sx_mask}]] = 4,
  PATTERN_ARROW_AIMED [[= script::ScriptConst{.dialects = sx_mask}]] = 5,
  PATTERN_POLYGON [[= script::ScriptConst{.dialects = sx_mask}]] = 6,
  PATTERN_POLYGON_AIMED [[= script::ScriptConst{.dialects = sx_mask}]] = 7,
  PATTERN_ELLIPSE [[= script::ScriptConst{.dialects = sx_mask}]] = 8,
  PATTERN_ELLIPSE_AIMED [[= script::ScriptConst{.dialects = sx_mask}]] = 9,
  PATTERN_SCATTER_ANGLE [[= script::ScriptConst{.dialects = sx_mask}]] = 10,
  PATTERN_SCATTER_SPEED [[= script::ScriptConst{.dialects = sx_mask}]] = 11,
  PATTERN_SCATTER [[= script::ScriptConst{.dialects = sx_mask}]] = 12,
  PATTERN_LINE [[= script::ScriptConst{.dialects = sx_mask}]] = 13,
  PATTERN_LINE_AIMED [[= script::ScriptConst{.dialects = sx_mask}]] = 14,
  PATTERN_ROSE [[= script::ScriptConst{.dialects = sx_mask}]] = 15,
  PATTERN_ROSE_AIMED [[= script::ScriptConst{.dialects = sx_mask}]] = 16,
  ANGLE_ABSOLUTE [[= script::ScriptConst{.dialects = zl_mask}]]              = 4,
  ANGLE_CENTER [[= script::ScriptConst{.dialects = zl_mask}]]                = 2,
  ANGLE_FIXED [[= script::ScriptConst{.dialects = zl_mask}]]                 = 0,
  ANGLE_RELATIVE [[= script::ScriptConst{.dialects = zl_mask}]]              = 5,
  ANGLE_ROTATE [[= script::ScriptConst{.dialects = zl_mask}]]                = 1,
  ORDER_ANGLE_SCALE [[= script::ScriptConst{.dialects = zl_mask}]]           = 0,
  ORDER_SCALE_ANGLE [[= script::ScriptConst{.dialects = zl_mask}]]           = 1,
};

// The extended table inserts selectors between the classic groups. Keep one
// conversion for registration and dispatch, including raw numeric script input.
constexpr auto stage_selector(int classic) -> int {
  if (classic >= 21 && classic <= 23) return classic + 2;
  if (classic >= 111 && classic <= 114) return classic - 102;
  if (classic >= 115 && classic <= 120) return classic - 100;
  if (classic >= 121 && classic <= 132) return classic - 99;
  if (classic >= 133 && classic <= 137) return classic - 95;
  return classic;
}

constexpr auto classic_info(int selector) -> int {
  for (int i{111}; i <= 137; ++i)
    if (stage_selector(i) == selector) return i;
  return selector;
}

enum class StgStageSystemConstant : std::uint8_t {
  stg_system_function_marker = 0,
};

enum class StgStageItemConstant : std::uint16_t {
    EV_GET_ITEM = 1100,
  EV_DELETE_SHOT_TO_ITEM   = 19,
  EV_GRAZE         = 1001,
};

enum class StgStageShotConstant : std::uint8_t {
  EV_DELETE_SHOT_IMMEDIATE = 18,
  EV_DELETE_SHOT_TO_ITEM   = 19,
  EV_DELETE_SHOT_FADE      = 20,
};

enum class StgStagePlayerConstant : std::uint16_t {
    EV_REQUEST_SPELL = 1000,
  EV_GRAZE         = 1001,
  EV_HIT           = 1002,
    EV_GET_ITEM = 1100,
};

template<class Base, class Stage, class World>
auto
object_leaf_dispatch(NumericBinding binding, void* owner, double const* args, world::SlotGuard* guard, unsigned tag)
  -> double {
  if (!owner) return 0.;
  using enum NumericBinding;
  auto* script = static_cast<Base*>(owner);
  if (binding == shot_a1) {
    if (guard) guard->reset();
    return Stage::create_normal_shot(static_cast<Stage*>(owner), args);
  }
  if (binding == player_x || binding == player_y) {
    auto player = static_cast<Stage*>(owner)->player_for_leaf();
    return player == nullptr ? 0. : (binding == player_x ? player->x_value() : player->y_value());
  }
  if (!args || !DxAdapter::has_objects(*script)) return 0.;
  auto       id      = number<int>(args[0]);
  auto&      manager = script->object_table();
  auto const slot    = manager.resolve_slot(id);
  if (guard && !guard->accept(id, slot, (tag >> 8u) != 0)) return 0.;
  if (binding == deleted) return slot.kind() == engine::world::Kind::vacant;
  if (slot.kind() == engine::world::Kind::sprite) {
    auto  view = manager.sprite_row(slot);
    auto& cols = view.cols;
    auto  i    = view.row;
    switch (binding) {
    case render_x_set: cols.position[i].x = number<float>(args[1]); break;
    case render_y_set: cols.position[i].y = number<float>(args[1]); break;
    case render_z    : return cols.position[i].z;
    case alpha       : view.set_opacity(number<int>(args[1])); break;
    case scale:
      cols.scale[i] = math::Vec3(number<float>(args[1]), number<float>(args[2]), number<float>(args[3]));
      break;
    case position:
      cols.position[i] = math::Vec3(number<float>(args[1]), number<float>(args[2]), number<float>(args[3]));
      break;
    case priority:
      cols.priority[i] = std::clamp(
        static_cast<double>(number<int>(args[1] + .5)) / (std::max(2, manager.get_render_bucket_capacity()) - 1), 0., 1.
      );
      break;
    case vertex:
      view.set_vertex_coordinates(
        number<int>(args[1]), number<float>(args[2]), number<float>(args[3]), number<float>(args[4])
      );
      break;
    default: break;
    }
    return 0.;
  }
  if (slot.body()) {
    auto& items = manager.body_columns(slot);
    auto  i     = slot.row;
    auto& world = static_cast<World&>(manager);
    auto* move  = world.movement_at(id, slot);
    if (!move) return 0.;
    switch (binding) {
    case get_x       : return move->get_position_x();
    case get_y       : return move->get_position_y();
    case get_speed   : return move->speed_value();
    case get_angle   : return move->get_direction_angle();
    case set_speed   : move->set_speed_value(args[1]); break;
    case set_angle   : move->set_direction_angle(args[1]); break;
    case set_x       :
    case render_x_set: world.set_axis(*move, slot, false, args[1]); break;
    case set_y       :
    case render_y_set: world.set_axis(*move, slot, true, args[1]); break;
    case render_z    : return items.z[i];
    case alpha       : manager.body_alpha(slot, number<int>(args[1])); break;
    case scale:
      items.scale[i] = math::Vec3(number<float>(args[1]), number<float>(args[2]), number<float>(args[3]));
      break;
    case position:
      world.set_axis(*move, slot, false, args[1]);
      world.set_axis(*move, slot, true, args[2]);
      items.z[i] = number<float>(args[3]);
      break;
    case priority:
      items.priority[i] = std::clamp(
        static_cast<double>(number<int>(args[1] + .5)) / (std::max(2, manager.get_render_bucket_capacity()) - 1), 0., 1.
      );
      break;
    default: break;
    }
    return 0.;
  }
  auto* base = manager.slot_object(id, slot);
  if (!base) return 0.;
  auto* render = base->render_part();
  switch (binding) {
  case render_x_set:
    if (render) render->set_x_value(args[1]);
    break;
  case render_y_set:
    if (render) render->set_y_value(args[1]);
    break;
  case render_z: return render ? render->raw_z() : 0.;
  case alpha:
    if (render) render->set_opacity(number<int>(args[1]));
    break;
  case scale:
    if (render) {
      render->set_scale_x(args[1]);
      render->set_scale_y(args[2]);
      render->set_scale_z(args[3]);
    }
    break;
  case position:
    if (render) {
      render->set_x_value(args[1]);
      render->set_y_value(args[2]);
      render->set_z(args[3]);
    }
    break;
  case priority: {
    int const    pos   = number<int>(args[1] + .5);
    double const level = static_cast<double>(pos) / (std::max(2, manager.get_render_bucket_capacity()) - 1);
    base->set_render_priority(std::clamp(level, 0., 1.));
    break;
  }
  case vertex:
    if (auto* obj = base->prim_part())
      obj->set_vertex_coordinates(
        number<int>(args[1]), number<float>(args[2]), number<float>(args[3]), number<float>(args[4])
      );
    break;
  default: {
    auto* move = Stage::cast_motion(base);
    if (!move) return 0.;
    switch (binding) {
    case get_x    : return move->get_position_x();
    case get_y    : return move->get_position_y();
    case get_speed: return move->speed_value();
    case get_angle: return move->get_direction_angle();
    case set_speed: move->set_speed_value(args[1]); break;
    case set_angle: move->set_direction_angle(args[1]); break;
    case set_x:
      move->set_position_x(args[1]);
      if (render) render->set_x_value(args[1]);
      break;
    case set_y:
      move->set_position_y(args[1]);
      if (render) render->set_y_value(args[1]);
      break;
    default: break;
    }
  }
  }
  return 0.;
}

void register_stg_control_bindings(class StgControlScript&);
void register_stg_package_bindings(class StgPackageScript&);
void register_stg_stage_bindings(class StgStageScript&);
void register_stg_stagesystem_constants(class StgStageSystemScript&);
void register_stg_stageitem_constants(class StgStageItemScript&);
void register_stg_stageshot_bindings(class StgStageShotScript&);
void register_stg_stageplayer_bindings(class StgStagePlayerScript&);
void register_pause_marker(class StgPauseSceneScript&);
void register_end_marker(class StgEndSceneScript&);
void register_save_marker(class StgReplaySaveScript&);

struct Counters {
  std::uint64_t                  candidates{}, batches{}, moved{}, parallel{}, deferred{}, motion_fallback{}, passive{};
  std::array<std::uint64_t, 128> slow_types{};
};

void fail(std::string const&);
void watch(dx::Objects&);

using input::VirtualKey;
using record::RecordBuffer;
using runtime::ScriptEngineCache;
using runtime::ScriptRandom;
using PathProperty  = utility::PathProperty;
using EPathProperty = Paths;
using stg::ReplayInformation;
using stg::ReplayInformationManager;
using stg::ScriptInformation;
using DxScript                  = dx::DxScript;
using DxScriptObjectBase        = dx::Object;
using DxScriptRenderObject      = dx::Object;
using DxScriptPrimitiveObject2D = dx::Plane;
using DxScriptObjectManager     = dx::Objects;
using Shader                    = dx::Shader;
using Texture                   = dx::Texture;
using SpriteList2D              = dx::List;
using RECT                      = dx::Rectangle;
using RECT_D                    = session::Rect;
using D3DCOLOR                  = session::PackedColor;
using SoundPlayer               = runtime::SoundPlayerState;

struct POINT {
  int x{}, y{};
};

using engine::script::number;

struct FileReader {
  runtime::ResourceReader file;

  bool open_stream() { return file.open(); }

  int get_file_size() const { return file.size(); }

  std::size_t read_into(char* output, std::size_t count) {
    return file.read(std::as_writable_bytes(std::span(output, count)));
  }

  std::string read_all_string() {
    int n = get_file_size();
    if (n <= 0) return {};
    std::string result(static_cast<std::size_t>(n), '\0');
    if (read_into(result.data(), result.size()) != result.size()) return {};
    return result;
  }
};

struct File {
  std::string path;

  bool ensure_directory() const { return path.empty() || vfs::create_directories(path); }

  static std::vector<std::string> get_file_path_list(std::string const&);
};

struct ErrorUtility {
  static constexpr int ERROR_OUTOFRANGE_INDEX = 4;

  static std::string error_message_text(int) { return "Invalid index"; }

  static std::string get_file_not_found_error_message(std::string const& path) {
    return "Cannot open file \"" + PathProperty::reduce_module_directory(path) + "\"";
  }
};

struct DxCircle {
  double x{}, y{}, radius{};

  auto x_value() const { return x; }

  auto y_value() const { return y; }

  auto get_r() const { return radius; }

  void set_x_value(float v) { x = v; }

  void set_y_value(float v) { y = v; }

  void set_r(float v) { radius = v; }
};

struct DxWidthLine {
  double x{}, y{}, u{}, v{}, width{};

  auto get_x1() const { return x; }

  auto get_y1() const { return y; }

  auto get_x2() const { return u; }

  auto get_y2() const { return v; }

  auto get_width() const { return width; }
};

struct DxMath {
  static bool has_intersection(DxCircle c, DxWidthLine l) {
    return collision::intersect(
      collision::Circle{
        c.x, c.y, c.radius
    },
      collision::Segment{{l.x, l.y}, {l.u, l.v}, l.width}
    );
  }
};

struct ColorAccess {
  static int red_component(D3DCOLOR value) { return static_cast<int>((value >> 16U) & 255U); }

  static int green_component(D3DCOLOR value) { return static_cast<int>((value >> 8U) & 255U); }

  static int blue_component(D3DCOLOR value) { return static_cast<int>(value & 255U); }
};
enum class Action : std::uint8_t {
  reset_fpu,
  begin_clear,
  clear_keys,
  reset_keys,
  reset_input,
  reset_archives,
  clear_sounds,
  clear_shaders,
  begin,
  end,
  reset_view
};

struct Trace {
  enum Kind : std::uint8_t { stage = 3, pause = 4, replay = 6, work = 10, position = 11, erase = 12, hit = 13 };

  bool                                                                    scalar{};
  std::optional<Callback<void(bool, Kind, std::uint64_t, std::uint64_t)>> notify;

  void mark(Kind k, std::uint64_t a = 0, std::uint64_t b = 0) const {
    if (notify) (*notify)(false, k, a, b);
  }

  void observe(Kind k, std::uint64_t a, std::uint64_t b) const {
    if (notify) (*notify)(true, k, a, b);
  }

  void body(unsigned id, unsigned generation, Position p) const {
    auto [x, y] = p;
    observe(work, id, generation);
    observe(position, std::bit_cast<std::uint64_t>(x), std::bit_cast<std::uint64_t>(y));
  }
};
class PseudoSlowInformation;

enum class StageClear : std::uint8_t { priority, enter };

struct WindowSize {
  int width{}, height{};
};
struct KeyMapping {
  int key{-1}, button{-1};
};
struct TextureFilter {
  int minification{}, magnification{};
};
struct ControlHost {
  std::optional<Callback<bool(std::string const&, std::uint64_t)>> mount_at;
  std::optional<Callback<std::vector<std::string>(std::string const&, bool)>> archive_paths;
  std::optional<Callback<int()>> size_index;
  std::optional<Callback<std::vector<WindowSize>()>> window_sizes;
  std::optional<Callback<KeyMapping(int)>> key_mapping;
  std::optional<Callback<std::string()>> default_title;
  std::optional<Callback<void(std::string const&)>> set_title;
  std::optional<Callback<bool()>> focused, fast_mode;
  std::optional<Callback<void(bool)>> set_unfocused;
  std::optional<Callback<std::int64_t()>> update_time, render_time, milliseconds;
  std::optional<Callback<bool(std::string const&, RECT, int)>> snapshot;
  std::optional<Callback<float()>> render_fps;
  std::optional<Callback<void(std::string const&, int, int, bool)>> render_range;
  std::optional<Callback<void(std::string const&, int, bool)>> render_object;
  std::optional<Callback<void(std::optional<TextureFilter>)>> texture_filter;
  bool process_unfocused{}, previous_focus{true};

  auto focus_event() -> int {
    if (!process_unfocused || !focused) return 0;
    bool const current{(*focused)()};
    if (std::exchange(previous_focus, current) == current) return 0;
    return std::to_underlying(current ? StgControlConstantTail::EV_APP_RESTORE_FOCUS
                                      : StgControlConstantTail::EV_APP_LOSE_FOCUS);
  }
};

struct Services: dx::Device {
  ControlHost control;
  auto elapsed_clock() const -> std::int64_t {
    return control.milliseconds ? (*control.milliseconds)() : ticks();
  }
  StageClear stage_clear{StageClear::priority};

  [[nodiscard]] bool clear_at_entry(int priority, int invalid_min) const noexcept {
    return stage_clear == StageClear::enter || priority < invalid_min;
  }

  enum : std::uint8_t {
    KEY_LEFT,
    KEY_RIGHT,
    KEY_UP,
    KEY_DOWN,
    KEY_OK,
    KEY_CANCEL,
    KEY_SHOT,
    KEY_BOMB,
    KEY_SLOWMOVE,
    KEY_USER1,
    KEY_USER2,
    KEY_PAUSE
  };

  enum : std::uint8_t {
    MODE_BLEND_NONE,
    MODE_BLEND_ALPHA,
    MODE_BLEND_ADD_RGB,
    MODE_BLEND_ADD_ARGB,
    MODE_BLEND_MULTIPLY,
    MODE_BLEND_SUBTRACT,
    MODE_BLEND_SHADOW,
    MODE_BLEND_INV_DESTRGB,
    MODE_BLEND_ALPHA_INV
  };

  static constexpr auto                                              TARGET_TRANSITION = "__RENDERTARGET_TRANSITION__";
  simd::Plan                                                         plan{};
  jobs::JobSystem*                                                   jobs{};
  Trace*                                                             trace{};
  Counters*                                                          profile{};
  std::optional<Callback<void(std::string const&)>>                 info;
  std::optional<Callback<bool(std::string const&, std::uint64_t*)>> mount;
  session::Camera3D                                                  backup3{};
  session::Camera2D                                                  backup2{};
  std::optional<math::Vec2>                                          focus;

  auto& projection() { return services.camera ? *services.camera : backup3; }

  auto& plane() { return services.camera2d ? *services.camera2d : backup2; }

  void reset_plane() { plane().reset({get_screen_width(), get_screen_height()}, focus); }

  void clear_render_target(RECT r) {
    if (services.graphics) services.graphics->clear_area({r.left, r.top, r.right, r.bottom});
  }

  using Device::clear_render_target;

  void set_vertex_fog(bool enabled, D3DCOLOR color, float start, float end) {
    if (services.graphics) services.graphics->set_fog(enabled, color, {start, end});
  }

  void set_view_port(int x, int y, int width, int height) {
    if (services.graphics) services.graphics->set_viewport({x, y, width, height});
  }

  std::optional<Callback<void(Action)>>                                       action;
  std::optional<Callback<void(int, VirtualKey)>>                              map_key;
  std::optional<Callback<bool(int)>>                                          target_key;
  std::optional<Callback<float(bool)>>                                        fps;
  std::optional<Callback<void(int)>>                                          fast;
  std::optional<Callback<std::uint32_t(bool)>>                                clock;
  std::optional<Callback<ReplayDate()>>                                       date;
  std::optional<Callback<std::string()>>                                     error;
  std::optional<Callback<void(std::string const&)>>                          dialog;
  std::optional<Callback<void(bool, std::shared_ptr<PseudoSlowInformation>)>> slow;
  std::optional<Callback<void(int)>>                                          phase;
  std::optional<Callback<std::vector<std::string>(std::string const&)>>     list;
  int                                                                         pad{};

  void perform(Action op) {
    if (action) (*action)(op);
  }

  auto ticks(bool seed = false) const -> std::uint32_t { return clock ? (*clock)(seed) : 0u; }

  void reset_virtual_key_map() { perform(Action::reset_keys); }

  void reset_input_state() { perform(Action::reset_input); }

  void clear_key_state() { perform(Action::clear_keys); }

  bool is_target_key_code(int code) const { return target_key && (*target_key)(code); }

  int get_key_state(int code) const { return services.input ? services.input->key(code) : 0; }

  int get_pad_index() const { return pad; }

  void add_key_map(int id, std::shared_ptr<VirtualKey> const& binding) {
    if (map_key && binding) (*map_key)(id, *binding);
  }

  void set_fast_mode_key(int code) {
    if (fast) (*fast)(code);
  }

  float get_current_work_fps() const { return fps ? (*fps)(true) : 0.f; }

  float get_current_fps() const { return fps ? (*fps)(false) : 0.f; }

  std::uint64_t mount_epoch() const { return client.files ? client.files->epoch() : 0u; }

  bool is_archive_mounted(std::string_view path) const { return client.files && client.files->mounted(path); }

  bool                        add_archive_file(std::string const& path, std::uint64_t* epoch = nullptr);
  std::shared_ptr<FileReader> get_file_reader(std::string const& path);

  bool is_data_exists(std::string const& path) const { return get_texture_data(path) != nullptr; }

  std::string get_reserved_render_target_name(int index) const {
    return "__RESERVED_RENDER_TARGET__" + std::to_string(index);
  }

  void set_z_buffer_enable(bool enabled) {
    if (services.graphics) services.graphics->depth = enabled;
  }

  void set_z_write_enable(bool enabled) {
    if (services.graphics) services.graphics->write_depth = enabled;
  }

  void set_culling_mode(unsigned mode) {
    if (services.graphics) services.graphics->cull = mode;
  }

  void set_lighting_enable(bool enabled) {
    if (services.graphics) services.graphics->lighting = enabled;
  }

  void set_blend_mode(unsigned mode) {
    if (services.graphics) services.graphics->set_blend(mode);
  }

  void set_fog_enable(bool enabled) {
    if (services.graphics) services.graphics->fog.enabled = enabled;
  }

  bool is_fog_enable() const { return services.graphics && services.graphics->fog.enabled; }

  void reset_view_port() { perform(Action::reset_view); }

  void begin_scene(bool clear) { perform(clear ? Action::begin_clear : Action::begin); }

  void end_scene() { perform(Action::end); }
};

using DirectGraphics          = Services;
using EDirectInput            = Services;
using VirtualKeyManager       = Services;
using ETextureManager         = Services;
using TextureManager          = Services;
using EFpsController          = Services;
using FileManager             = Services;
inline constexpr int KEY_PUSH = 1, KEY_HOLD = 3, DIK_BACK = 14, DIK_LCONTROL = 29, D3DCULL_NONE = 1, STANDARD_FPS = 60;

struct Logger {
  static void write_top(std::string const& message);
  static void write_error(std::string const& message);
};

using ELogger = Logger;
class ScriptManager;
using ManagedScript = runtime::ManagedClient<DxScript, ScriptManager>;

class ScriptManager: public runtime::ScriptManagerCore<ManagedScript, ScriptManager> {
 public:
  using ScriptManagerCore::run_frame_step;
  ScriptManager();
  std::optional<Callback<std::shared_ptr<ManagedScript>(int)>> make;
  std::optional<Callback<void(std::string const&)>>           on_error;

  void run_all() { run_frame_step(ManagedScript::TYPE_ALL); }

  void record_error(std::string const& message) { record_error(script::to_script_text(message)); }

  void record_error(std::wstring message) {
    if (on_error) (*on_error)(script::from_script_text(message));
    registry_.set_error(std::move(message));
  }

  std::optional<Callback<bool()>> stage_error;

  [[nodiscard]] bool is_error() { return registry_.failed() || (stage_error && (*stage_error)()); }

  std::shared_ptr<ManagedScript> make_script(int type) { return make ? (*make)(type) : nullptr; }
};

// ph3sx inserted REQUIRE_ALL_DOWN and END_BOSS_SPELL in the stage event sequence.
constexpr int extended_event(int id) { return id + (id >= 6) + (id >= 10); }

int       stage_event(int classic_id);
Services& context();

struct SessionScope {
  Services* previous{};
  explicit SessionScope(Services&);
  ~SessionScope();
  SessionScope(SessionScope const&)            = delete;
  SessionScope(SessionScope&&)                 = delete;
  SessionScope& operator=(SessionScope const&) = delete;
  SessionScope& operator=(SessionScope&&)      = delete;
};

using Entry = dx::Entry;

struct RenderBatch {
  std::array<dx::Image, 1> texture_{};

  void set_texture(dx::Image const& tex) { texture_[0] = tex; }
};

class StgSystemController;
class StgStageController;
class StgStageInformation;
using StgStageStartData           = engine::stg::StageStartData<StgStageInformation>;
using StgPackageInformation       = engine::stg::PackageInformation<StgStageInformation>;
using StgPlayerInformation        = engine::stg::PlayerInformation;
using StgControlScriptInformation = engine::stg::ControlScriptInformation;
using StgSystemInformation        = engine::stg::SystemInformation;
class StgPackageController;
using StgMovePattern = engine::stg::MovePattern;
using MotionDomain   = engine::stg::MotionWorld;
template<class T>
using StgComponent = engine::stg::Component<T>;

class MotionState: public engine::stg::MotionBody {
  StgStageController* stage_{};

 public:
  int                   parent_id{-1};
  engine::stg::Position relative{};
  std::vector<int>      dependents;
  bool                  moving_from_parent{};
  bool   process_movement{true};
  void update_dependents();
  explicit MotionState(StgStageController* stage): stage_(stage) {}

  void stage_move(bool selected = false);
};

class StgMoveObject: public MotionState {
 public:
  using MotionState::MotionState;

  StgMoveObject(StgMoveObject const&)            = delete;
  StgMoveObject(StgMoveObject&&)                 = delete;
  StgMoveObject& operator=(StgMoveObject const&) = delete;
  StgMoveObject& operator=(StgMoveObject&&)      = delete;
  ~StgMoveObject()                               = default;
};

static_assert(!std::is_polymorphic_v<MotionState>);
class StgControlScript;

class StgControlScriptManager: public ScriptManager {};

FileManager* stg_files(StgControlScript&);

class StgControlScript: public ManagedScript {
  friend StgControlScriptManager;
  friend void register_stg_control_bindings(StgControlScript&);

 public:
  enum {
    EV_USER_COUNT       = 100000,
    EV_USER             = 1000000,
    EV_USER_SYSTEM      = 2000000,
    EV_USER_STAGE       = 3000000,
    EV_USER_PLAYER      = 4000000,
    EV_USER_PACKAGE     = 5000000,
    TYPE_SCRIPT_ALL     = -1,
    TYPE_SCRIPT_PLAYER  = ScriptInformation::TYPE_PLAYER,
    TYPE_SCRIPT_SINGLE  = ScriptInformation::TYPE_SINGLE,
    TYPE_SCRIPT_PLURAL  = ScriptInformation::TYPE_PLURAL,
    TYPE_SCRIPT_STAGE   = ScriptInformation::TYPE_STAGE,
    TYPE_SCRIPT_PACKAGE = ScriptInformation::TYPE_PACKAGE,
    INFO_SCRIPT_TYPE,
    INFO_SCRIPT_PATH,
    INFO_SCRIPT_ID,
    INFO_SCRIPT_TITLE,
    INFO_SCRIPT_TEXT,
    INFO_SCRIPT_IMAGE,
    INFO_SCRIPT_REPLAY_NAME,
    REPLAY_FILE_PATH,
    REPLAY_DATE_TIME,
    REPLAY_USER_NAME,
    REPLAY_TOTAL_SCORE,
    REPLAY_FPS_AVERAGE,
    REPLAY_PLAYER_NAME,
    REPLAY_STAGE_INDEX_LIST,
    REPLAY_STAGE_START_SCORE_LIST,
    REPLAY_STAGE_LAST_SCORE_LIST,
    REPLAY_COMMENT,
    RESULT_CANCEL,
    RESULT_END,
    RESULT_RETRY,
    RESULT_SAVE_REPLAY,
  };

 public:
  StgControlScript(StgSystemController* system_controller);

 protected:
  value                                                      archive_key_;
  std::uint64_t                                              archive_epoch_{~std::uint64_t{}};
  StgSystemController*                                       system_controller_{};
  std::map<std::string, std::shared_ptr<ScriptInformation>> map_script_info_;

 public:
  auto Func_SaveCommonDataAreaA1(std::string const& area) -> bool;

  auto Func_LoadCommonDataAreaA1(std::string const& area) -> bool;

  struct SaveCommonDataAreaA2Args {
    using Signature = Parameters<std::string, std::string>;
    std::string area_name{};
    std::string path_save{};
  };

  auto Func_SaveCommonDataAreaA2(SaveCommonDataAreaA2Args const& params) -> bool;

  struct LoadCommonDataAreaA2Args {
    using Signature = Parameters<std::string, std::string>;
    std::string area_name{};
    std::string path_save{};
  };

  auto Func_LoadCommonDataAreaA2(LoadCommonDataAreaA2Args const& params) -> bool;

  struct AddVirtualKeyArgs {
    using Signature = Parameters<int, int, int>;
    int id{};
    int key{};
    int gamepad_button{};
  };

  auto Func_AddVirtualKey(AddVirtualKeyArgs params) -> void;

  auto Func_AddReplayTargetVirtualKey(int id) -> void;

  auto Func_SetSkipModeKey(int id) -> void;

  auto Func_GetScore() -> double;

  auto Func_AddScore(double inc) -> void;

  auto Func_GetGraze() -> double;

  auto Func_AddGraze(double inc) -> void;

  auto Func_GetPoint() -> double;

  auto Func_AddPoint(double inc) -> void;

  auto Func_IsReplay() -> bool;

  auto Func_AddArchiveFile(ScriptValue const& path) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto AddArchiveFile(std::string const& path, std::int64_t offset) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetArchiveFilePathList(std::string const& path, bool full) -> std::vector<std::string>;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetConfigVirtualKeyMapping(int key) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetConfigWindowSizeIndex() -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetConfigWindowSizeList() -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetConfigWindowTitle() -> std::string;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetCurrentRenderFps() -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetCurrentUpdateFps() -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetLastFrameRenderSpeed() -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetLastFrameUpdateSpeed() -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsEngineFastMode() -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsWindowFocused() -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto RenderToTextureA2(std::string const& name, int first, int last, bool clear) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto RenderToTextureB2(std::string const& name, int id, bool clear) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SaveSnapShotA3(std::string const& path, int left, int top, int right, int bottom, int format) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetEnableUnfocusedProcessing(bool enable) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetGraze(std::int64_t amount) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetPoint(std::int64_t amount) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetScore(std::int64_t amount) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetWindowTitle(std::string const& title) -> void;

  auto Func_GetCurrentFps() -> double;

  auto Func_GetStageTime() -> ScriptValue;

  auto Func_GetStageTimeF() -> double;

  auto Func_GetPackageTime() -> ScriptValue;

  auto Func_GetStgFrameLeft() -> double;

  auto Func_GetStgFrameTop() -> double;

  auto Func_GetStgFrameWidth() -> double;

  auto Func_GetStgFrameHeight() -> double;

  auto Func_GetMainPackageScriptPath() -> std::string;

  struct GetScriptPathListArgs {
    using Signature = Parameters<std::string, int>;
    std::string dir{};
    int          type_script{};
  };

  auto Func_GetScriptPathList(GetScriptPathListArgs params) -> std::vector<std::string>;

  struct GetScriptInfoA1Args {
    using Signature = Parameters<std::string, int>;
    std::string path{};
    int          type{};
  };

  auto Func_GetScriptInfoA1(GetScriptInfoA1Args const& params) -> ScriptValue;

  auto Func_ClearInvalidRenderPriority() -> void;

  struct SetInvalidRenderPriorityA1Args {
    using Signature = Parameters<int, int>;
    int pri_min{};
    int pri_max{};
  };

  auto Func_SetInvalidRenderPriorityA1(SetInvalidRenderPriorityA1Args params) -> void;

  auto Func_GetReservedRenderTargetName(int index) -> std::string;

  struct RenderToTextureA1Args {
    using Signature = Parameters<std::string, int, int, bool>;
    std::string name{};
    int          pri_min{};
    int          pri_max{};
    bool         b_clear{};
  };

  auto Func_RenderToTextureA1(RenderToTextureA1Args const& params) -> void;

  struct RenderToTextureB1Args {
    using Signature = Parameters<std::string, int, bool>;
    std::string name{};
    int          id{};
    bool         b_clear{};
  };

  auto Func_RenderToTextureB1(RenderToTextureB1Args const& params) -> void;

  auto Func_SaveSnapShotA1(std::string const& path) -> ScriptValue;

  struct SaveSnapShotA2Args {
    using Signature = Parameters<std::string, int, int, int, int>;
    std::string path{};
    int          rc_left{};
    int          rc_top{};
    int          rc_right{};
    int          rc_bottom{};
  };

  auto Func_SaveSnapShotA2(SaveSnapShotA2Args const& params) -> ScriptValue;

  auto Func_GetPlayerID() -> std::string;

  auto Func_GetPlayerReplayName() -> std::string;

  auto Func_SetPauseScriptPath(std::string path) -> void;

  auto Func_SetEndSceneScriptPath(std::string path) -> void;

  auto Func_SetReplaySaveSceneScriptPath(std::string path) -> void;

  auto Func_GetLoadFreePlayerScriptList() -> double;

  auto Func_GetFreePlayerScriptCount() -> double;

  struct GetFreePlayerScriptInfoArgs {
    using Signature = Parameters<int, int>;
    int index{};
    int type{};
  };

  auto Func_GetFreePlayerScriptInfo(GetFreePlayerScriptInfoArgs params) -> ScriptValue;

  auto Func_LoadReplayList() -> void;

  auto Func_GetValidReplayIndices() -> std::vector<double>;

  auto Func_IsValidReplayIndex(int index) -> bool;

  struct GetReplayInfoArgs {
    using Signature = Parameters<int, int>;
    int index{};
    int type{};
  };

  auto Func_GetReplayInfo(GetReplayInfoArgs params) -> ScriptValue;

  struct SetReplayInfoArgs {
    using Signature = Parameters<int, ScriptValue const&>;
    int                type{};
    ScriptValue const& data;
  };

  auto Func_SetReplayInfo(SetReplayInfoArgs params) -> void;

  struct GetReplayUserDataArgs {
    using Signature = Parameters<int, std::string>;
    int          index{};
    std::string field{};
  };

  auto Func_GetReplayUserData(GetReplayUserDataArgs const& params) -> ScriptValue;

  struct SetReplayUserDataArgs {
    using Signature = Parameters<std::string, ScriptValue const&>;
    std::string       key_arg{};
    ScriptValue const& data;
  };

  auto Func_SetReplayUserData(SetReplayUserDataArgs const& params) -> void;

  struct IsReplayUserDataExistsArgs {
    using Signature = Parameters<int, std::string>;
    int          index{};
    std::string field{};
  };

  auto Func_IsReplayUserDataExists(IsReplayUserDataExistsArgs const& params) -> bool;

  struct SaveReplayArgs {
    using Signature = Parameters<int, std::string>;
    int          index{};
    std::string replay_user{};
  };

  auto Func_SaveReplay(SaveReplayArgs const& params) -> bool;
};
class StgPackageScript;

class StgPackageScriptManager: public StgControlScriptManager {
 public:
  StgPackageScriptManager(StgSystemController* controller);
  ~StgPackageScriptManager();
  StgPackageScriptManager(StgPackageScriptManager const&)                  = delete;
  StgPackageScriptManager(StgPackageScriptManager&&)                       = delete;
  StgPackageScriptManager&       operator=(StgPackageScriptManager const&) = delete;
  StgPackageScriptManager&       operator=(StgPackageScriptManager&&)      = delete;
  void                           run_frame_step();
  void                           render_frame();
  std::shared_ptr<ManagedScript> create_script(int type);

  std::shared_ptr<DxScriptObjectManager> get_object_manager() { return object_manager_; }

 protected:
  StgSystemController*                   system_controller_{};
  std::shared_ptr<DxScriptObjectManager> object_manager_;
};

class StgPackageScript: public StgControlScript {
  friend void register_stg_package_bindings(StgPackageScript&);

 public:
  enum : std::uint8_t {
    TYPE_PACKAGE_MAIN,
    STAGE_STATE_FINISHED,
  };

 public:
  StgPackageScript(StgPackageController* package_controller);

 public:
  [[nodiscard]] bool next_stage_ready();

  auto Func_ClosePackage() -> void;

  auto Func_InitializeStageScene() -> void;

  auto Func_FinalizeStageScene() -> void;

  auto Func_StartStageScene() -> void;

  auto Func_SetStageIndex(int stage_index) -> void;

  auto Func_SetStageMainScript(std::string const& path) -> void;

  auto Func_SetStagePlayerScript(std::string const& path) -> bool;

  auto Func_SetStageReplayFile(std::string const& path_replay) -> void;

  auto Func_GetStageSceneState() -> double;

  auto Func_GetStageSceneResult() -> double;

  auto Func_PauseStageScene(bool b_pause) -> void;

  auto Func_TerminateStageScene() -> void;

 private:
  StgPackageController* package_controller_{};
};
class StgIntersectionObject;
class StgIntersectionManager;
struct ShotExtras;
struct ShotView;
class StgStageScriptObjectManager;
class StgStageScript;

class StgStageScriptManager: public StgControlScriptManager {
 public:
  StgStageScriptManager(StgStageController* stage_controller);
  ~StgStageScriptManager();
  auto orphan_all_scripts() -> void;
  StgStageScriptManager(StgStageScriptManager const&)            = delete;
  StgStageScriptManager(StgStageScriptManager&&)                 = delete;
  StgStageScriptManager& operator=(StgStageScriptManager const&) = delete;
  StgStageScriptManager& operator=(StgStageScriptManager&&)      = delete;

  std::shared_ptr<StgStageScriptObjectManager> get_object_manager() { return obj_manager_; }

  std::shared_ptr<ManagedScript> create_script(int type);

  std::int64_t get_player_script_id() { return id_player_script_; }

  void set_player_script_id(std::int64_t id) { id_player_script_ = id; }

  std::int64_t get_item_script_id() { return id_item_script_; }

  void set_item_script_id(std::int64_t id) { id_item_script_ = id; }

  std::shared_ptr<ManagedScript> get_item_script();

  std::int64_t get_shot_script_id() { return id_shot_script_; }

  void set_shot_script_id(std::int64_t id) { id_shot_script_ = id; }

  std::shared_ptr<ManagedScript> get_shot_script();

 protected:
  StgStageController*                          stage_controller_{};
  std::shared_ptr<StgStageScriptObjectManager> obj_manager_;
  std::int64_t                                 id_player_script_{};
  std::int64_t                                 id_item_script_{};
  std::int64_t                                 id_shot_script_{};
};

struct ShotPattern;
class StgStageScriptObjectManager: public DxScriptObjectManager {
 public:
  struct MotionKey {
    int                   id{-1};
    engine::world::Handle ticket{};
  };

  struct MoveParent {
    MotionKey              owner{}, target{};
    std::vector<MotionKey> children;
    engine::stg::Position  position{}, offset{};
    double                 scale_x{1}, scale_y{1}, angle{}, arg{static_cast<double>(StgMovePattern::NO_CHANGE)};
    double                 velocity{}, acceleration{}, limit{};
    bool                   move_child{true};
    int                    order{}, mode{};
    bool                   auto_delete{}, delete_children{}, rotate_laser{}, updating{};
  };

  std::map<int, MoveParent> parents;
  MotionKey                 motion_key(int id);
  MotionState*              resolve_motion(MotionKey const& key);
  MoveParent*               find_parent(int id);
  void                      remove_parent(int child);
  void                      clear_children(MoveParent& parent);
  void                      rotate_child(int id, MotionState& child, double degrees, bool laser, bool delta);
  void                      set_relative(MoveParent const& parent, MotionState& child);
  void                      update_parent(MoveParent& parent);
  void                      maintain_parents();
  std::int64_t              node_serial{};
  struct PatternOwner {
    std::weak_ptr<dx::Object>    owner;
    std::shared_ptr<ShotPattern> pattern;
  };

  std::unordered_map<int, PatternOwner> patterns;
  std::unordered_set<int>               fixed_laser;
  StgStageScriptObjectManager(StgStageController* stage_controller);
  ~StgStageScriptObjectManager();
  StgStageScriptObjectManager(StgStageScriptObjectManager const&)            = delete;
  StgStageScriptObjectManager(StgStageScriptObjectManager&&)                 = delete;
  StgStageScriptObjectManager& operator=(StgStageScriptObjectManager const&) = delete;
  StgStageScriptObjectManager& operator=(StgStageScriptObjectManager&&)      = delete;

  using DxScriptObjectManager::add_object;

  void         work_stage_objects(StgIntersectionManager& hits);
  void         stage_work_active();
  auto cleanup_stage() -> void;
  MotionState* movement_at(int id, Slot slot);

  MotionState* movement_at(int id) { return movement_at(id, resolve_slot(id)); }

  void set_axis(MotionState& motion, Slot slot, bool y, double v) {
    if (y) motion.set_position_y(v);
    else motion.set_position_x(v);
    if (slot.kind() != engine::world::Kind::shot) return;
    auto const row = slot.row;
    if (shots_.form(row) == engine::world::Beam::loose)
      (y ? shots_.lasers.tail_y : shots_.lasers.tail_x)[shots_.laser_row[row]] = v;
  }

  int add_item(int type, std::int64_t owner);
  int add_normal(std::int64_t owner, bool active = true, engine::world::Beam form = engine::world::Beam::normal);
  int
  insert_shot(std::int64_t owner, bool active, double priority, engine::world::Beam form = engine::world::Beam::normal);

  auto stage_owner() const { return stage_controller_; }

  void        stage_release_shot(unsigned id);
  void        tick_shot(int id);
  ShotExtras& shot_extras();
  auto        hit_target(int id, bool create) -> std::shared_ptr<StgIntersectionObject>;

  auto collision_revision() const { return world_.revision(); }

  auto slot_ticket(unsigned id) const { return world_.current(id); }

  bool matches_generation(unsigned id, engine::world::Handle ticket) const {
    return is_shot_slot(id) && world_.valid(id, ticket);
  }

  void   stage_release_item(unsigned row);
  void   stage_compact_bodies(bool clear = false);
  double stage_body_axis(int id, bool y, std::optional<double> set = {});
  void   advance_item_slot(int id);

  auto retain_item(int id) { return world_.retain(id); }

  void drop_item(int id, engine::world::Handle h) { world_.drop(id, h); }

  void sweep_deleted_shots(engine::world::RetiredShots& retired) {
    retired.collect(world_, [&](auto id) { delete_object(id); });
  }

  bool current_item(int id, engine::world::Handle h) { return is_item_slot(id) && world_.valid(id, h); }
  struct Batch;
  std::unique_ptr<Batch> batch_;

  int get_player_object_id() { return id_obj_player_; }

  int create_player_object();

 private:
  StgStageController* stage_controller_{};
  StgIntersectionManager* object_hits_{};
  int                 id_obj_player_{};
};
class StgPlayerObject;

class StgStageScript: public StgControlScript {
  friend StgStageScriptManager;
  friend void register_stg_stage_bindings(StgStageScript&);

 public:
  enum : std::uint8_t {
    TYPE_SYSTEM,
    TYPE_STAGE,
    TYPE_PLAYER,
    TYPE_ITEM,
    TYPE_ALL,
    TYPE_SHOT,
    TYPE_CHILD,
    TYPE_IMMEDIATE,
    TYPE_FADE,
    OBJ_PLAYER = 100,
    OBJ_SPELL_MANAGE,
    OBJ_SPELL,
    OBJ_ENEMY,
    OBJ_ENEMY_BOSS,
    OBJ_ENEMY_BOSS_SCENE,
    OBJ_SHOT,
    OBJ_LOOSE_LASER,
    OBJ_STRAIGHT_LASER,
    OBJ_CURVE_LASER,
    OBJ_ITEM,
    INFO_LIFE,
    INFO_DAMAGE_RATE_SHOT,
    INFO_DAMAGE_RATE_SPELL,
    INFO_SHOT_HIT_COUNT,
    INFO_TIMER,
    INFO_TIMERF,
    INFO_ORGTIMERF,
    INFO_IS_SPELL,
    INFO_IS_LAST_SPELL,
    INFO_IS_DURABLE_SPELL,
    INFO_SPELL_SCORE,
    INFO_REMAIN_STEP_COUNT,
    INFO_ACTIVE_STEP_LIFE_COUNT,
    INFO_ACTIVE_STEP_TOTAL_MAX_LIFE,
    INFO_ACTIVE_STEP_TOTAL_LIFE,
    INFO_ACTIVE_STEP_LIFE_RATE_LIST,
    INFO_IS_LAST_STEP,
    INFO_PLAYER_SHOOTDOWN_COUNT,
    INFO_PLAYER_SPELL_COUNT,
    INFO_CURRENT_LIFE,
    INFO_CURRENT_LIFE_MAX,
    INFO_ITEM_SCORE,
    INFO_RECT,
    INFO_DELAY_COLOR,
    INFO_BLEND,
    INFO_COLLISION,
    INFO_COLLISION_LIST,
    EV_REQUEST_LIFE = 1,
    EV_REQUEST_TIMER,
    EV_REQUEST_IS_SPELL,
    EV_REQUEST_IS_LAST_SPELL,
    EV_REQUEST_IS_DURABLE_SPELL,
    EV_REQUEST_SPELL_SCORE,
    EV_REQUEST_REPLAY_TARGET_COMMON_AREA,
    EV_TIMEOUT,
    EV_START_BOSS_SPELL,
    EV_GAIN_SPELL,
    EV_START_BOSS_STEP,
    EV_END_BOSS_STEP,
    EV_PLAYER_SHOOTDOWN,
    EV_PLAYER_SPELL,
    EV_PLAYER_REBIRTH,
    EV_PAUSE_ENTER,
    EV_PAUSE_LEAVE,
    EV_DELETE_SHOT_IMMEDIATE,
    EV_DELETE_SHOT_TO_ITEM,
    EV_DELETE_SHOT_FADE,
    TARGET_ALL,
    TARGET_ENEMY,
    TARGET_PLAYER,
  };

 public:
  StgStageScript(StgStageController* stage_controller);
  std::shared_ptr<StgStageScriptObjectManager> get_stg_object_manager();
  [[nodiscard]] auto                           player_for_leaf() const -> StgPlayerObject*;

 protected:
  int& delay_blend();

  auto pattern_shot(int id) -> ShotPattern*;
  auto stage_objects() -> StgStageScriptObjectManager& {
    return static_cast<StgStageScriptObjectManager&>(object_table());
  }

 public:
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetStgFrame(int left, int top, int right, int bottom, int first, int last, int camera) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_Create(int type, int owner) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto CreateShotOC1(int id, double x, double y, double angle, int image, int delay) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetItemIdInCircleA1(int x, int y, int radius) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetItemIdInCircleA2(int x, int y, int radius, int type) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetPlayerItemScope() -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Obj_Obj_All(int first, int second) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCol_GetListOfIntersectedShotID(int id, int owner) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_AddNode(int id, double x, double y, double angle, std::int64_t color) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_AddNode(int id, double x, double y, double angle, std::int64_t color, double width) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodeAngle(int id, std::int64_t handle) -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodeColor(int id, std::int64_t handle) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodeColorHex(int id, std::int64_t handle) -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodePointer(int id, int index) -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodeWidthScale(int id, std::int64_t handle) -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_SetNode(int id, std::int64_t handle, double x, double y, double angle, std::int64_t color) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_SetNode(int id, std::int64_t handle, double x, double y, double angle, std::int64_t color, double width) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_SetNodeAngle(int id, std::int64_t handle, double angle) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_SetNodeColor(int id, std::int64_t handle, std::int64_t color) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemyBossScene_EndSpell(int id) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_AddLifeEx(int id, double amount) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_GetIntersectionCircleListToPlayer(int id) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_GetIntersectionCircleListToShot(int id) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_SetDeleteFrame(int id, int frame) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjItem_Collect(int id) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjItem_GetIntersectionEnable(int id) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjItem_SetIntersectionRadius(int id, double radius) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjItem_SetPositionRounding(int id, bool enable) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternC1(int id, int frame, double x, double y, double angle) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternC2(int id, int frame, double x, double y, double ax, double ay, double mx, double my, double angle, double turn) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternC3(int id, int frame, double x, double y, double ax, double ay, double mx, double my, double angle, double turn, int image) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternC4(int id, int frame, double x, double y, double ax, double ay, double mx, double my, double angle, double turn, double ramp, double cap, int image) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternD1(int id, int frame, double x, double y, double speed) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternD3(int id, int frame, double x, double y, double weight, double limit) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_GetMoveFrame(int id) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_GetMovementType(int id) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_GetProcessMovement(int id) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_SetAngularAcceleration(int id, double accel) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_SetAngularMaxVelocity(int id, double limit) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_IsValidGraze(int id) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetAngleRounding(int id, double angle) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetIntersectionScaleX(int id, double scale) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetIntersectionScaleY(int id, double scale) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetOwnerType(int id, int owner) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetPenetrateShotEnable(int id, bool enable) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetIntersectionVisualization(bool enable) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetIntersectionVisualizationRenderPriority(int priority) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetItemTextureFilter(int low, int high) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetPlayerStateEndEnable(bool enable) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetShotTextureFilter(int low, int high) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto DeleteShotInRegularPolygon(int type, int to, int x, int y, int radius, int edges, double angle) -> int;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto GetAllLaserID(int target) -> ScriptValue;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto GetShotIdInRegularPolygonA1(int x, int y, int radius, int edges, double angle) -> ScriptValue;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto GetShotIdInRegularPolygonA2(int x, int y, int radius, int edges, double angle, int target) -> ScriptValue;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjCrLaser_SetAngleSmoothness(int id, int amount) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjCrLaser_SetTipConnecting(int id, bool enable) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjCrLaser_SetUniformMotionEnable(int id, bool enable) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjStLaser_SetAngularVelocity(int id, double turn) -> void;
  auto item_circle(int x, int y, int radius, std::optional<int> kind) -> ScriptValue;
  auto intersect_objects(int first, int second, bool all) -> bool;
  auto enemy_circles(int id, bool player) -> ScriptValue;
  auto curve_node(int id, std::int64_t handle) -> engine::stg::ShotStyle::Node*;
  using ShotViewType    = ShotView;
  using MotionStateType = MotionState;
  static auto cast_motion(dx::Object* obj) noexcept -> MotionState*;

  template<bool X, bool Y>
  void move_write(int id, std::array<double, 2> coords) {
    if (obj_manager_ == nullptr) return;
    auto [x, y]       = coords;
    auto&      world  = stage_objects();
    auto const slot   = world.resolve_slot(id);
    auto*      motion = world.movement_at(id, slot);
    if (!motion) return;
    auto* render = slot.body() ? nullptr : world.render_at(id);
    if constexpr (X) {
      world.set_axis(*motion, slot, false, x);
      if (render) render->set_x_value(x);
    }
    if constexpr (Y) {
      world.set_axis(*motion, slot, true, y);
      if (render) render->set_y_value(y);
    }
    if (auto* group = world.find_parent(motion->parent_id)) world.set_relative(*group, *motion);
  }

  struct Pattern {
    int    id{}, delay{};
    double first{}, second{}, a{}, b{}, limit{}, extra{};
    int    shot{};
  };

  template<bool xy, int form>
  void plan_motion(Pattern input) {
    if (obj_manager_ == nullptr) return;
    auto [id, delay, first, second, a, b, limit, extra, shot] = input;
    auto* motion                                              = stage_objects().movement_at(id);
    if (!motion) return;
    stg::MovePattern pattern(motion, xy ? stg::MovePattern::TYPE_XY : stg::MovePattern::TYPE_ANGLE);
    if constexpr (xy) {
      pattern.set_speed_x(first);
      pattern.set_speed_y(second);
      if constexpr (form >= 2) {
        pattern.set_acceleration_x(a);
        pattern.set_acceleration_y(b);
        pattern.set_max_speed_x(limit);
        pattern.set_max_speed_y(extra);
      }
    } else {
      pattern.set_speed_value(first);
      pattern.set_direction_angle(second);
      if constexpr (form >= 2) {
        pattern.set_acceleration(a);
        pattern.set_angular_velocity(b);
        pattern.set_max_speed(limit);
      }
      if constexpr (form == 4) pattern.set_relative_object_id(number<int>(extra));
    }
    if constexpr (form >= 3) pattern.set_shot_data_id(shot);
    pattern.extended(machine_ && machine_->get_engine()->dialect_profile().semantics.typed_int64);
    motion->queue_pattern(delay, pattern);
  }

  template<class Action, class View = ShotViewType>
  void shot_call(int id, Action action) {
    if (obj_manager_ == nullptr) return;
    View shot(stage_objects(), id);
    if (shot.valid()) action(shot);
  }

  template<class Getter, class View = ShotViewType>
  auto shot_read(VirtualMachine& vm, int id, Getter get) -> ScriptValue {
    if (obj_manager_ == nullptr) return {};
    View shot(stage_objects(), id);
    if (!shot.valid()) return {};
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(number<int>(get(shot))));
  }

  static double create_normal_shot(StgStageScript* script, double const* args);

  struct ItemRequest {
    bool                              custom{};
    int type{};
    double x{}, y{};
    std::int64_t score{};
    std::optional<std::array<double, 2>> target{};
  };

  int create_item(ItemRequest request);

  auto collision_state(int id) -> stg::IntersectionState*;

  auto Func_SaveCommonDataAreaToReplayFile(std::string const& name) -> bool;

  auto Func_LoadCommonDataAreaFromReplayFile(std::string const& name) -> bool;

  auto Func_GetMainStgScriptPath() -> std::string;

  auto Func_GetMainStgScriptDirectory() -> std::string;

  struct SetStgFrameArgs {
    using Signature = Parameters<double, double, double, double, int, int>;
    double left{};
    double top{};
    double right{};
    double bottom{};
    int    min{};
    int    max{};
  };

  auto Func_SetStgFrame(SetStgFrameArgs params) -> void;

  [[nodiscard]] bool valid_priority(int priority);

  auto Func_SetItemRenderPriorityI(int pri) -> void;

  auto Func_SetShotRenderPriorityI(int pri) -> void;

  auto Func_GetStgFrameRenderPriorityMinI() -> double;

  auto Func_GetStgFrameRenderPriorityMaxI() -> double;

  auto Func_GetItemRenderPriorityI() -> double;

  auto Func_GetShotRenderPriorityI() -> double;

  auto Func_GetPlayerRenderPriorityI() -> double;

  auto Func_GetCameraFocusPermitPriorityI() -> double;

  auto Func_CloseStgScene() -> void;

  auto Func_GetReplayFps() -> double;

  auto Func_GetPlayerObjectID() -> double;

  struct SetPlayerSpeedArgs {
    using Signature = Parameters<double, double>;
    double speed_fast{};
    double speed_slow{};
  };

  auto Func_SetPlayerSpeed(SetPlayerSpeedArgs params) -> void;

  struct SetPlayerClipArgs {
    using Signature = Parameters<double, double, double, double>;
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_SetPlayerClip(SetPlayerClipArgs params) -> void;

  auto Func_SetPlayerLife(double life) -> void;

  auto Func_SetPlayerSpell(double spell) -> void;

  auto Func_SetPlayerPower(double power) -> void;

  auto Func_SetPlayerInvincibilityFrame(int invi) -> void;

  auto Func_SetPlayerDownStateFrame(int frame) -> void;

  auto Func_SetPlayerRebirthFrame(int frame) -> void;

  auto Func_SetPlayerRebirthLossFrame(int frame) -> void;

  auto Func_SetPlayerAutoItemCollectLine(int pos_y) -> void;

  auto Func_SetForbidPlayerShot(bool b_forbid) -> void;

  auto Func_SetForbidPlayerSpell(bool b_forbid) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternA5(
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
  ) -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjMove_AddPatternD2(int id, int frame, double x, double y, double duration) -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjMove_AddPatternD2(int id, int frame, double x, double y, double duration, int mode) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodePointerList(int id) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodePosition(int id, std::int64_t handle)
    -> std::vector<double>;
  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjCrLaser_SetNodePosition(int id, std::int64_t handle, double x, double y) -> void;
  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    ObjCrLaser_SetNodeWidthScale(int id, std::int64_t handle, double width) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMove_GetParent(int id) -> int;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMove_GetDistanceFromParent(int id) -> double;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMove_GetAngleFromParent(int id) -> double;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_GetParentObject(int id) -> int;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_GetTransformScaleX(int id) -> double;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetTransformScaleX(int id, double scale) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_GetTransformScaleY(int id) -> double;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetTransformScaleY(int id, double scale) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetTransformAngularVelocity(int id, double value) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetTransformAngularAcceleration(int id, double value) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetTransformAngularMaxVelocity(int id, double value) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetChildMotionEnable(int id, bool enable) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_ResetTransformation(int id) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetPositionOffsetCircle(int id, double angle, double radius) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_TransferChildren(int id, int to) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_Create() -> int;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_AddChild(int id, int child) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_RemoveChildren(int id) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_GetChildren(int id) -> ScriptValue;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetParentObject(int id, int target) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto
    ObjMoveParent_SetPositionOffset(int id, double x, double y) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto ObjMoveParent_SetAutoDelete(int id, bool enable)
    -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto
    ObjMoveParent_SetAutoDeleteChildren(int id, bool enable) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto ObjMoveParent_SetTransformScale(int id, double scale)
    -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto
    ObjMoveParent_SetTransformScale(int id, double x, double y) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto ObjMoveParent_SetTransformOrder(int id, int order)
    -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto
    ObjMoveParent_SetChildAngleMode(int id, int mode, double arg) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto
                                                   ObjMoveParent_SetLaserRotationEnable(int id, bool enable) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetTransformAngle(int id, double angle) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto ObjMoveParent_GetTransformAngle(int id) -> double;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto               ObjMoveParent_ApplyTransformation(int id) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto ObjMove_RemoveParent(int id) -> void;
  [[= script::ScriptFn{.dialects = zl_mask, .leaf = true}]] auto ObjMove_SetRelativePosition(int id, double x, double y)
    -> void;

  [[= script::ScriptFn{.dialects = zl_mask}]] auto GetPlayerPosition() -> std::vector<double>;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto GetPlayerAutoItemCollectLine() -> double;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto SetPlayerItemScope(double radius) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto KillPlayer() -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetAllItemID() -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    SetItemAutoDeleteClip(double l, double t, double r, double b) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto
    SetEnemyAutoDeleteClip(int l, int t, int r, int b) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjItem_IsMoveToPlayer(int id) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjItem_SetMoveToPlayer(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjItem_SetAutoCollectEnableFlags(int id, int flags)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjItem_SetIntersectionEnable(int id, bool enable)
    -> void;

  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMove_GetPosition(int id) -> std::vector<double>;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjMove_CancelMovement(int id) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjStLaser_GetPermitExpand(int id) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjStLaser_SetPermitExpand(int id, bool enable)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjItem_SetAutoDelete(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjShot_GetIntersectionEnable(int id) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjShot_SetGrazeFrame(int id, int frame) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjMove_SetSpeedXY(int id, double x, double y) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjMove_SetSpeedX(int id, double x) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjMove_SetSpeedY(int id, double y) -> void;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjMove_GetSpeedX(int id) -> double;

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto ObjMove_GetSpeedY(int id) -> double;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetPlayerRebirthPosition(double x, double y) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetPlayerShootdownEventEnable(bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetPlayerInvincibleGraze(bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetPlayerIntersectionEraseShot(bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetAllShotID(int target) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_SetDamageRateByShotDataID(int id, int data_id, double rate)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_SetMaximumDamage(int id, double damage) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_SetAutoDelete(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_SetEnableIntersectionPositionFetching(int id, bool enable)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemyBossScene_SetUnloadCache(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjItem_SetDefaultCollectMovement(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] void SetShotDeleteEventEnable(int type, bool enable);
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_SetProcessMovement(int id, bool enable) -> void;

  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto CreateShotC1(double x, double y, double sx, double sy, double angle, int image, int delay) -> int;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto CreateShotC2(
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
  ) -> int;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetIntersectionScaleXY(int id, double scale) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetSpinAngularVelocity(int id, double spin) -> void;

  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjStLaser_SetEndPosition(int id, double x, double y) -> void;

  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjStLaser_GetEndPosition(int id) -> std::vector<double>;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetIntersectionScaleXY(int id, double x, double y) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetFixedAngle(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetPositionRounding(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetFrameDeleteType(int id, int type) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetEnemyIntersectionInvalidFrame(int id, int frame) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayAlphaParameter(int id, double x, double y, double z)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayAngularVelocity(int id, double velocity) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayBlendType(int id, int blend) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayColor(int id, std::int64_t color) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayColoringEnable(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayGraphic(int id, int image) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayMode(int id, int mode, int scale, int alpha) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayMotionEnable(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayScaleParameter(int id, double x, double y, double z)
    -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_SetDelayScalingEnable(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjLaser_SetExtendRate(int id, double rate) -> void;

  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjLaser_SetMaxLength(int id, int limit) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjStLaser_SetEnd(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjStLaser_SetEndGraphic(int id, int image) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjStLaser_SetDelayScale(int id, double x, double y) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_Fire(int id) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetShotParent(int id, int value) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetAutoDelete(int id, bool value) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetDelay(int id, int value) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetExtraData(int id, double value) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetBasePoint(int id, double x, double y) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetBasePointOffset(int id, double x, double y) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetBasePointOffsetCircle(int id, double angle, double radius) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetLaserParameter(int id, int width, int length, std::span<ScriptValue const> options) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_AddTransform(int id, int act, double first, std::span<ScriptValue const> args) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetTransform(int id, int slot, int act, double first, std::span<ScriptValue const> args) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_Create() -> int;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_FireReturn(int id) -> ScriptValue;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetAngle(int id, double angle, double spread) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetGraphic(int id, int image) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetInitialBlendMode(int id, int blend) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetParentObject(int id, int parent) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetPatternType(int id, int kind) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetShootRadius(int id, double radius) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetShotCount(int id, int way, int stack) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetShotType(int id, int type) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetSpeed(int id, double speed, double last) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_SetTipCapping(int id, bool enable) -> void;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto CreateShotA2(
    double x,
    double y,
    double speed,
    double angle,
    double accel,
    double limit,
    double turn,
    int    image,
    int    delay
  ) -> int;

  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjMove_SetDestAtFrame(int id, double x, double y, int frames, int mode) -> void;

  auto Func_GetPlayerX() -> double;

  auto Func_GetPlayerY() -> double;

  auto Func_GetPlayerState() -> double;

  auto Func_GetPlayerSpeed() -> std::vector<double>;

  auto Func_GetPlayerClip() -> std::vector<double>;

  auto Func_GetPlayerLife() -> double;

  auto Func_GetPlayerSpell() -> double;

  auto Func_GetPlayerPower() -> double;

  auto Func_GetPlayerInvincibilityFrame() -> double;

  auto Func_GetPlayerDownStateFrame() -> double;

  auto Func_GetPlayerRebirthFrame() -> double;

  auto Func_GetAngleToPlayer(int id) -> double;

  auto Func_IsPermitPlayerShot() -> bool;

  auto Func_IsPermitPlayerSpell() -> bool;

  auto Func_IsPlayerLastSpellWait() -> bool;

  auto Func_IsPlayerSpellActive() -> bool;

  auto Func_GetPlayerScriptID() -> double;

  auto Func_GetEnemyBossSceneObjectID() -> double;

  auto typed_stage() const -> bool;
  auto position_list(std::vector<ScriptValue>& positions) -> ScriptValue;
  auto object_ids(std::span<int const> ids) -> ScriptValue;

  auto Func_GetEnemyBossObjectID() -> ScriptValue;

  auto Func_GetAllEnemyID() -> ScriptValue;

  auto Func_GetIntersectionRegistedEnemyID() -> ScriptValue;

  auto Func_GetAllEnemyIntersectionPosition() -> ScriptValue;

  struct GetEnemyIntersectionPositionArgs {
    using Signature = Parameters<double, double, int>;
    double x{};
    double y{};
    int    count_res{};
  };

  auto Func_GetEnemyIntersectionPosition(GetEnemyIntersectionPositionArgs params) -> ScriptValue;

  auto Func_GetEnemyIntersectionPositionByIdA1(int id) -> ScriptValue;

  struct GetEnemyIntersectionPositionByIdA2Args {
    using Signature = Parameters<int, int, int>;
    int id{};
    int t_x{};
    int t_y{};
  };

  auto Func_GetEnemyIntersectionPositionByIdA2(GetEnemyIntersectionPositionByIdA2Args params) -> ScriptValue;

  auto Func_LoadEnemyShotData(std::string path) -> bool;

  auto Func_ReloadEnemyShotData(std::string path) -> bool;

  struct DeleteShotAllArgs {
    using Signature = Parameters<int, int>;
    int type_del{};
    int type_to{};
  };

  auto Func_DeleteShotAll(DeleteShotAllArgs params) -> void;

  struct DeleteShotInCircleArgs {
    using Signature = Parameters<int, int, int, int, double>;
    int    type_del{};
    int    type_to{};
    int    pos_x{};
    int    pos_y{};
    double radius{};
  };

  auto Func_DeleteShotInCircle(DeleteShotInCircleArgs params) -> void;

  struct CreateShotA1Args {
    using Signature = Parameters<double, double, double, double, double, double>;
    double x{};
    double y{};
    double speed{};
    double angle{};
    double shot{};
    double delay{};
  };

  auto Func_CreateShotA1(CreateShotA1Args params) -> double;

  struct CreateShotA2Args {
    using Signature = Parameters<double, double, double, double, double, double, int, int>;
    double pos_x{};
    double pos_y{};
    double speed{};
    double angle{};
    double accele{};
    double speed_limit_value{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateShotA2(CreateShotA2Args params) -> double;

  struct CreateShotOA1Args {
    using Signature = Parameters<int, double, double, int, int>;
    int    t_id{};
    double speed{};
    double angle{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateShotOA1(CreateShotOA1Args params) -> double;

  struct CreateShotB1Args {
    using Signature = Parameters<double, double, double, double, int, int>;
    double pos_x{};
    double pos_y{};
    double speed_x{};
    double speed_y{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateShotB1(CreateShotB1Args params) -> double;

  struct CreateShotB2Args {
    using Signature = Parameters<double, double, double, double, double, double, double, double, int, int>;
    double pos_x{};
    double pos_y{};
    double speed_x{};
    double speed_y{};
    double accel_x{};
    double accel_y{};
    double max_speed_x{};
    double max_speed_y{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateShotB2(CreateShotB2Args params) -> double;

  struct CreateShotOB1Args {
    using Signature = Parameters<int, double, double, int, int>;
    int    t_id{};
    double speed_x{};
    double speed_y{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateShotOB1(CreateShotOB1Args params) -> double;

  struct CreateLooseLaserA1Args {
    using Signature = Parameters<double, double, double, double, int, int, int, int>;
    double pos_x{};
    double pos_y{};
    double speed{};
    double angle{};
    int    length{};
    int    width{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateLooseLaserA1(CreateLooseLaserA1Args params) -> double;

  struct CreateStraightLaserA1Args {
    using Signature = Parameters<double, double, double, int, int, int, int, int>;
    double pos_x{};
    double pos_y{};
    double angle{};
    int    length{};
    int    width{};
    int    delete_frame{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateStraightLaserA1(CreateStraightLaserA1Args params) -> double;

  struct CreateCurveLaserA1Args {
    using Signature = Parameters<double, double, double, double, int, int, int, int>;
    double pos_x{};
    double pos_y{};
    double speed{};
    double angle{};
    int    length{};
    int    width{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateCurveLaserA1(CreateCurveLaserA1Args params) -> double;

  struct StgStraightLaserA1Args {
    using Signature = Parameters<double, double, double, int, int, int, int, int>;
    double pos_x{};
    double pos_y{};
    double angle{};
    int    length{};
    int    width{};
    int    delete_frame{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_StgStraightLaserA1(StgStraightLaserA1Args params) -> double;

  struct SetShotIntersectionCircleArgs {
    using Signature = Parameters<int, int, int>;
    int px{};
    int py{};
    int radius{};
  };

  auto Func_SetShotIntersectionCircle(SetShotIntersectionCircleArgs params) -> void;

  struct SetShotIntersectionLineArgs {
    using Signature = Parameters<int, int, int, int, int>;
    int px1{};
    int py1{};
    int px2{};
    int py2{};
    int width{};
  };

  auto Func_SetShotIntersectionLine(SetShotIntersectionLineArgs params) -> void;

  struct GetShotIdInCircleA1Args {
    using Signature = Parameters<int, int, int>;
    int px{};
    int py{};
    int radius{};
  };

  auto Func_GetShotIdInCircleA1(GetShotIdInCircleA1Args params) -> ScriptValue;

  struct GetShotIdInCircleA2Args {
    using Signature = Parameters<int, int, int, int>;
    int px{};
    int py{};
    int radius{};
    int target{};
  };

  auto Func_GetShotIdInCircleA2(GetShotIdInCircleA2Args params) -> ScriptValue;

  auto Func_GetShotDelayRenderBlendType() -> int;

  auto Func_SetShotDelayRenderBlendType(int blend) -> void;

  struct ObjShot_SetGrazeInvalidFrameArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int frames{};
  };

  auto Func_ObjShot_SetGrazeInvalidFrame(ObjShot_SetGrazeInvalidFrameArgs params) -> void;

  auto Func_GetShotCount(int target) -> double;

  struct SetShotAutoDeleteClipArgs {
    using Signature = Parameters<double, double, double, double>;
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_SetShotAutoDeleteClip(SetShotAutoDeleteClipArgs params) -> void;

  struct GetShotDataInfoA1Args {
    using Signature = Parameters<VirtualMachine&, int, int, int>;
    VirtualMachine& vm;
    int             id_shot{};
    int             target{};
    int             type{};
  };

  auto Func_GetShotDataInfoA1(GetShotDataInfoA1Args params) -> ScriptValue;

  auto Func_StartShotScript(std::string path) -> void;

  struct CreateItemA1Args {
    using Signature = Parameters<int, double, double, std::int64_t>;
    int type{};
    double x{};
    double y{};
    std::int64_t score{};
  };

  auto Func_CreateItemA1(CreateItemA1Args params) -> int;

  struct CreateItemA2Args {
    using Signature = Parameters<int, double, double, double, double, std::int64_t>;
    int type{};
    double x{};
    double y{};
    double tx{};
    double ty{};
    std::int64_t score{};
  };

  auto Func_CreateItemA2(CreateItemA2Args params) -> int;

  struct CreateItemU1Args {
    using Signature = Parameters<int, double, double, std::int64_t>;
    int type{};
    double x{};
    double y{};
    std::int64_t score{};
  };

  auto Func_CreateItemU1(CreateItemU1Args params) -> int;

  struct CreateItemU2Args {
    using Signature = Parameters<int, double, double, double, double, std::int64_t>;
    int type{};
    double x{};
    double y{};
    double tx{};
    double ty{};
    std::int64_t score{};
  };

  auto Func_CreateItemU2(CreateItemU2Args params) -> int;

  struct CreateItemScoreArgs {
    using Signature = Parameters<std::int64_t, double, double>;
    std::int64_t input_score{};
    double x{};
    double y{};
  };

  auto Func_CreateItemScore(CreateItemScoreArgs params) -> double;

  auto Func_CollectAllItems() -> void;

  auto Func_CollectItemsByType(int type) -> void;

  struct CollectItemsInCircleArgs {
    using Signature = Parameters<double, double, double>;
    double cx{};
    double cy{};
    double cr{};
  };

  auto Func_CollectItemsInCircle(CollectItemsInCircleArgs params) -> void;

  auto Func_CancelCollectItems() -> void;

  auto Func_StartItemScript(std::string path) -> void;

  auto Func_SetDefaultBonusItemEnable(bool b_enable) -> void;

  auto Func_LoadItemData(std::string path) -> bool;

  auto Func_ReloadItemData(std::string path) -> bool;

  struct StartSlowArgs {
    using Signature = Parameters<double, int>;
    double selector{};
    int    fps{};
  };

  auto Func_StartSlow(StartSlowArgs params) -> void;

  auto Func_StopSlow(double selector) -> void;

  struct IsIntersected_Line_CircleArgs {
    using Signature = Parameters<double, double, double, double, double, double, double, double>;
    double x1{};
    double y1{};
    double x2{};
    double y2{};
    double width{};
    double x{};
    double y{};
    double radius{};
  };

  auto Func_IsIntersected_Line_Circle(IsIntersected_Line_CircleArgs params) -> bool;

  struct IsIntersected_Obj_ObjArgs {
    using Signature = Parameters<int, int>;
    int id1{};
    int id2{};
  };

  auto Func_IsIntersected_Obj_Obj(IsIntersected_Obj_ObjArgs params) -> bool;

  struct ObjMove_SetXArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double x{};
  };

  auto Func_ObjMove_SetX(ObjMove_SetXArgs params) -> void;

  struct ObjMove_SetYArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double y{};
  };

  auto Func_ObjMove_SetY(ObjMove_SetYArgs params) -> void;

  struct ObjMove_SetPositionArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double x{};
    double y{};
  };

  auto Func_ObjMove_SetPosition(ObjMove_SetPositionArgs params) -> void;

  struct ObjMove_SetSpeedArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double speed{};
  };

  auto Func_ObjMove_SetSpeed(ObjMove_SetSpeedArgs params) -> void;

  struct ObjMove_SetAngleArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double angle{};
  };

  auto Func_ObjMove_SetAngle(ObjMove_SetAngleArgs params) -> void;

  struct ObjMove_SetAccelerationArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double param{};
  };

  auto Func_ObjMove_SetAcceleration(ObjMove_SetAccelerationArgs params) -> void;

  struct ObjMove_SetMaxSpeedArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double param{};
  };

  auto Func_ObjMove_SetMaxSpeed(ObjMove_SetMaxSpeedArgs params) -> void;

  struct ObjMove_SetAngularVelocityArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double param{};
  };

  auto Func_ObjMove_SetAngularVelocity(ObjMove_SetAngularVelocityArgs params) -> void;

  struct ObjMove_SetDestAtSpeedArgs {
    using Signature = Parameters<int, double, double, double>;
    int    id{};
    double tx{};
    double ty{};
    double speed{};
  };

  auto Func_ObjMove_SetDestAtSpeed(ObjMove_SetDestAtSpeedArgs params) -> void;

  struct ObjMove_SetDestAtFrameArgs {
    using Signature = Parameters<int, double, double, int>;
    int    id{};
    double tx{};
    double ty{};
    int    frame{};
  };

  auto Func_ObjMove_SetDestAtFrame(ObjMove_SetDestAtFrameArgs params) -> void;

  struct ObjMove_SetDestAtWeightArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double tx{};
    double ty{};
    double weight{};
    double speed_limit_value{};
  };

  auto Func_ObjMove_SetDestAtWeight(ObjMove_SetDestAtWeightArgs params) -> void;

  struct ObjMove_AddPatternA1Args {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    delay{};
    double speed{};
    double angle{};
  };

  auto Func_ObjMove_AddPatternA1(ObjMove_AddPatternA1Args params) -> void;

  struct ObjMove_AddPatternA2Args {
    using Signature = Parameters<int, int, double, double, double, double, double>;
    int    id{};
    int    delay{};
    double speed{};
    double angle{};
    double acceleration{};
    double angular{};
    double limit{};
  };

  auto Func_ObjMove_AddPatternA2(ObjMove_AddPatternA2Args params) -> void;

  struct ObjMove_AddPatternA3Args {
    using Signature = Parameters<int, int, double, double, double, double, double, int>;
    int    id{};
    int    delay{};
    double speed{};
    double angle{};
    double acceleration{};
    double angular{};
    double limit{};
    int    shot{};
  };

  auto Func_ObjMove_AddPatternA3(ObjMove_AddPatternA3Args params) -> void;

  struct ObjMove_AddPatternA4Args {
    using Signature = Parameters<int, int, double, double, double, double, double, int, int>;
    int    id{};
    int    delay{};
    double speed{};
    double angle{};
    double acceleration{};
    double angular{};
    double limit{};
    int    relative{};
    int    shot{};
  };

  auto Func_ObjMove_AddPatternA4(ObjMove_AddPatternA4Args params) -> void;

  struct ObjMove_AddPatternB1Args {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    delay{};
    double vx{};
    double vy{};
  };

  auto Func_ObjMove_AddPatternB1(ObjMove_AddPatternB1Args params) -> void;

  struct ObjMove_AddPatternB2Args {
    using Signature = Parameters<int, int, double, double, double, double, double, double>;
    int    id{};
    int    delay{};
    double vx{};
    double vy{};
    double ax{};
    double ay{};
    double max_x{};
    double max_y{};
  };

  auto Func_ObjMove_AddPatternB2(ObjMove_AddPatternB2Args params) -> void;

  struct ObjMove_AddPatternB3Args {
    using Signature = Parameters<int, int, double, double, double, double, double, double, int>;
    int    id{};
    int    delay{};
    double vx{};
    double vy{};
    double ax{};
    double ay{};
    double max_x{};
    double max_y{};
    int    shot{};
  };

  auto Func_ObjMove_AddPatternB3(ObjMove_AddPatternB3Args params) -> void;

  auto Func_ObjMove_GetX(int id) -> double;

  auto Func_ObjMove_GetY(int id) -> double;

  auto Func_ObjMove_GetSpeed(int id) -> double;

  auto Func_ObjMove_GetAngle(int id) -> double;

  auto Func_ObjEnemy_Create(int type) -> double;

  auto Func_ObjEnemy_Regist(int id) -> void;

  struct ObjEnemy_GetInfoArgs {
    using Signature = Parameters<VirtualMachine&, int, int>;
    VirtualMachine& vm;
    int             id{};
    int             type{};
  };

  auto Func_ObjEnemy_GetInfo(ObjEnemy_GetInfoArgs params) -> ScriptValue;

  struct ObjEnemy_SetLifeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double param{};
  };

  auto Func_ObjEnemy_SetLife(ObjEnemy_SetLifeArgs params) -> void;

  struct ObjEnemy_AddLifeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double inc{};
  };

  auto Func_ObjEnemy_AddLife(ObjEnemy_AddLifeArgs params) -> void;

  struct ObjEnemy_SetDamageRateArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double rate_shot{};
    double rate_spell{};
  };

  auto Func_ObjEnemy_SetDamageRate(ObjEnemy_SetDamageRateArgs params) -> void;

  struct ObjEnemy_AddIntersectionCircleAArgs {
    using Signature = Parameters<int, int, int, double>;
    int    id{};
    int    px{};
    int    py{};
    double radius{};
  };

  auto Func_ObjEnemy_AddIntersectionCircleA(ObjEnemy_AddIntersectionCircleAArgs params) -> void;

  struct ObjEnemy_SetIntersectionCircleToShotArgs {
    using Signature = Parameters<int, int, int, double>;
    int    id{};
    int    px{};
    int    py{};
    double radius{};
  };

  auto Func_ObjEnemy_SetIntersectionCircleToShot(ObjEnemy_SetIntersectionCircleToShotArgs params) -> void;

  struct ObjEnemy_SetIntersectionCircleToPlayerArgs {
    using Signature = Parameters<int, int, int, double>;
    int    id{};
    int    px{};
    int    py{};
    double radius{};
  };

  auto Func_ObjEnemy_SetIntersectionCircleToPlayer(ObjEnemy_SetIntersectionCircleToPlayerArgs params) -> void;

  auto Func_ObjEnemyBossScene_Create() -> double;

  auto Func_ObjEnemyBossScene_Regist(int id) -> void;

  struct ObjEnemyBossScene_AddArgs {
    using Signature = Parameters<int, int, std::string>;
    int          id{};
    int          step{};
    std::string path{};
  };

  auto Func_ObjEnemyBossScene_Add(ObjEnemyBossScene_AddArgs params) -> void;

  auto Func_ObjEnemyBossScene_LoadInThread(int id) -> void;

  struct ObjEnemyBossScene_GetInfoArgs {
    using Signature = Parameters<VirtualMachine&, int, int>;
    VirtualMachine& vm;
    int             id{};
    int             type{};
  };

  auto Func_ObjEnemyBossScene_GetInfo(ObjEnemyBossScene_GetInfoArgs params) -> ScriptValue;

  struct ObjEnemyBossScene_SetSpellTimerArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int timer{};
  };

  auto Func_ObjEnemyBossScene_SetSpellTimer(ObjEnemyBossScene_SetSpellTimerArgs params) -> void;

  auto Func_ObjEnemyBossScene_StartSpell(int id) -> void;

  auto Func_ObjShot_Create(int type) -> double;

  auto Func_ObjShot_Regist(int id) -> void;

  struct ObjShot_SetAutoDeleteArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetAutoDelete(ObjShot_SetAutoDeleteArgs params) -> void;

  auto Func_ObjShot_FadeDelete(int id) -> void;

  struct ObjShot_SetDeleteFrameArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int setting{};
  };

  auto Func_ObjShot_SetDeleteFrame(ObjShot_SetDeleteFrameArgs params) -> void;

  struct ObjShot_SetDelayArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int setting{};
  };

  auto Func_ObjShot_SetDelay(ObjShot_SetDelayArgs params) -> void;

  struct ObjShot_SetSpellResistArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool b_regist{};
  };

  auto Func_ObjShot_SetSpellResist(ObjShot_SetSpellResistArgs params) -> void;

  struct ObjShot_SetGraphicArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int setting{};
  };

  auto Func_ObjShot_SetGraphic(ObjShot_SetGraphicArgs params) -> void;

  struct ObjShot_SetSourceBlendTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int setting{};
  };

  auto Func_ObjShot_SetSourceBlendType(ObjShot_SetSourceBlendTypeArgs params) -> void;

  struct ObjShot_SetDamageArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double setting{};
  };

  auto Func_ObjShot_SetDamage(ObjShot_SetDamageArgs params) -> void;

  [[= script::ScriptFn{.dialects = woo_mask | sx_mask}]] auto ObjShot_SetDamageReductionRate(int id, double rate) -> void;
  [[= script::ScriptFn{.dialects = woo_mask | sx_mask}]] auto ObjShot_GetDamageReductionRate(int id) -> double;

  struct ObjShot_SetPenetrationArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double setting{};
  };

  auto Func_ObjShot_SetPenetration(ObjShot_SetPenetrationArgs params) -> void;

  struct ObjShot_SetEraseShotArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetEraseShot(ObjShot_SetEraseShotArgs params) -> void;

  struct ObjShot_SetSpellFactorArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetSpellFactor(ObjShot_SetSpellFactorArgs params) -> void;

  auto Func_ObjShot_ToItem(int id) -> void;

  struct ObjShot_AddShotA1Args {
    using Signature = Parameters<int, int, int>;
    int id{};
    int id_shot{};
    int frame{};
  };

  auto Func_ObjShot_AddShotA1(ObjShot_AddShotA1Args params) -> void;

  struct ObjShot_AddShotA2Args {
    using Signature = Parameters<int, int, int, double, double>;
    int    id{};
    int    id_shot{};
    int    frame{};
    double radius{};
    double angle{};
  };

  auto Func_ObjShot_AddShotA2(ObjShot_AddShotA2Args params) -> void;

  struct ObjShot_SetIntersectionCircleA1Args {
    using Signature = Parameters<int, int>;
    int id{};
    int radius{};
  };

  auto Func_ObjShot_SetIntersectionCircleA1(ObjShot_SetIntersectionCircleA1Args params) -> void;

  struct ObjShot_SetIntersectionCircleA2Args {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int px{};
    int py{};
    int radius{};
  };

  auto Func_ObjShot_SetIntersectionCircleA2(ObjShot_SetIntersectionCircleA2Args params) -> void;

  struct ObjShot_SetIntersectionLineArgs {
    using Signature = Parameters<int, int, int, int, int, int>;
    int id{};
    int px1{};
    int py1{};
    int px2{};
    int py2{};
    int width{};
  };

  auto Func_ObjShot_SetIntersectionLine(ObjShot_SetIntersectionLineArgs params) -> void;

  struct ObjShot_SetIntersectionEnableArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetIntersectionEnable(ObjShot_SetIntersectionEnableArgs params) -> void;

  struct ObjShot_SetItemChangeArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetItemChange(ObjShot_SetItemChangeArgs params) -> void;

  auto Func_ObjShot_GetDelay(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjShot_GetDamage(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjShot_GetPenetration(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjShot_IsSpellResist(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjShot_GetImageID(VirtualMachine& vm, int id) -> ScriptValue;

  struct ObjLaser_SetLengthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int length{};
  };

  auto Func_ObjLaser_SetLength(ObjLaser_SetLengthArgs params) -> void;

  struct ObjLaser_SetRenderWidthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int width{};
  };

  auto Func_ObjLaser_SetRenderWidth(ObjLaser_SetRenderWidthArgs params) -> void;

  struct ObjLaser_SetIntersectionWidthArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double diameter{};
  };

  auto Func_ObjLaser_SetIntersectionWidth(ObjLaser_SetIntersectionWidthArgs params) -> void;

  struct ObjLaser_SetInvalidLengthArgs {
    using Signature = Parameters<int, double, double>;
    int id{};
    double start{};
    double end{};
  };

  auto Func_ObjLaser_SetInvalidLength(ObjLaser_SetInvalidLengthArgs params) -> void;

  struct ObjLaser_SetGrazeInvalidFrameArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int frame{};
  };

  auto Func_ObjLaser_SetGrazeInvalidFrame(ObjLaser_SetGrazeInvalidFrameArgs params) -> void;

  struct ObjLaser_SetItemDistanceArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double dist{};
  };

  auto Func_ObjLaser_SetItemDistance(ObjLaser_SetItemDistanceArgs params) -> void;

  auto Func_ObjLaser_GetLength(int id) -> double;

  auto Func_ObjLaser_GetRenderWidth(int id) -> double;

  auto Func_ObjLaser_GetIntersectionWidth(int id) -> double;

  struct ObjStLaser_SetAngleArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double angle{};
  };

  auto Func_ObjStLaser_SetAngle(ObjStLaser_SetAngleArgs params) -> void;

  auto Func_ObjStLaser_GetAngle(int id) -> double;

  struct ObjStLaser_SetSourceArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool b_enable{};
  };

  auto Func_ObjStLaser_SetSource(ObjStLaser_SetSourceArgs params) -> void;

  struct ObjCrLaser_SetTipDecrementArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double dec{};
  };

  auto Func_ObjCrLaser_SetTipDecrement(ObjCrLaser_SetTipDecrementArgs params) -> void;

  auto Func_ObjItem_Create(int kind) -> double;

  auto Func_ObjItem_Regist(int id) -> void;

  struct ObjItem_SetItemIDArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int image{};
  };

  auto Func_ObjItem_SetItemID(ObjItem_SetItemIDArgs params) -> void;

  struct ObjItem_SetRenderScoreEnableArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool enabled{};
  };

  auto Func_ObjItem_SetRenderScoreEnable(ObjItem_SetRenderScoreEnableArgs params) -> void;

  struct ObjItem_SetAutoCollectEnableArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool enabled{};
  };

  auto Func_ObjItem_SetAutoCollectEnable(ObjItem_SetAutoCollectEnableArgs params) -> void;

  struct ObjItem_SetDefinedMovePatternA1Args {
    using Signature = Parameters<int, int>;
    int id{};
    int pattern{};
  };

  auto Func_ObjItem_SetDefinedMovePatternA1(ObjItem_SetDefinedMovePatternA1Args params) -> void;

  struct ObjItem_GetInfoArgs {
    using Signature = Parameters<VirtualMachine&, int, int>;
    VirtualMachine& vm;
    int             id{};
    int             selector{};
  };

  auto Func_ObjItem_GetInfo(ObjItem_GetInfoArgs params) -> ScriptValue;

  struct ObjPlayer_AddIntersectionCircleA1Args {
    using Signature = Parameters<int, int, int, double, double>;
    int    id{};
    int    px{};
    int    py{};
    double r_hit{};
    double r_graze{};
  };

  auto Func_ObjPlayer_AddIntersectionCircleA1(ObjPlayer_AddIntersectionCircleA1Args params) -> void;

  struct ObjPlayer_AddIntersectionCircleA2Args {
    using Signature = Parameters<int, int, int, double>;
    int    id{};
    int    px{};
    int    py{};
    double r_graze{};
  };

  auto Func_ObjPlayer_AddIntersectionCircleA2(ObjPlayer_AddIntersectionCircleA2Args params) -> void;

  auto Func_ObjPlayer_ClearIntersection(int id) -> void;

  auto Func_ObjCol_IsIntersected(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjCol_GetListOfIntersectedEnemyID(int id) -> ScriptValue;

  auto Func_ObjCol_GetIntersectedCount(int id) -> double;

 protected:
  StgStageController* stage_controller_{};
};

class StgStageSystemScript: public StgStageScript {
  friend void register_stg_stagesystem_constants(StgStageSystemScript&);

 public:
  StgStageSystemScript(StgStageController* stage_controller);
};

class StgStageItemScript: public StgStageScript {
  friend void register_stg_stageitem_constants(StgStageItemScript&);

 public:
  enum : std::uint16_t {
    EV_GET_ITEM = 1100,
  };

 public:
  StgStageItemScript(StgStageController* stage_controller);
};

class StgStageShotScript: public StgStageScript {
  friend void register_stg_stageshot_bindings(StgStageShotScript&);

 public:
 public:
  StgStageShotScript(StgStageController* stage_controller);

  struct SetShotDeleteEventEnableArgs {
    using Signature = Parameters<int, bool>;
    int  type{};
    bool b_enable{};
  };

  auto Func_SetShotDeleteEventEnable(SetShotDeleteEventEnableArgs params) -> void;
};

class StgStagePlayerScript: public StgStageScript {
  friend void register_stg_stageplayer_bindings(StgStagePlayerScript&);

 public:
  enum : std::uint16_t {
    EV_REQUEST_SPELL = 1000,
    EV_GRAZE,
    EV_HIT,
  };

 public:
  StgStagePlayerScript(StgStageController* stage_controller);

  struct CreatePlayerShotA1Args {
    using Signature = Parameters<VirtualMachine&, double, double, double, double, double, double, int>;
    VirtualMachine& vm;
    double          pos_x{};
    double          pos_y{};
    double          speed{};
    double          angle{};
    double          damage{};
    double          life{};
    int             id_shot{};
  };

  auto Func_CreatePlayerShotA1(CreatePlayerShotA1Args params) -> ScriptValue;

  auto Func_CallSpell() -> void;

  auto Func_LoadPlayerShotData(std::string path) -> bool;

  auto Func_ReloadPlayerShotData(std::string path) -> bool;

  auto Func_GetSpellManageObject() -> double;

  auto Func_ObjSpell_Create() -> double;

  auto Func_ObjSpell_Regist(int id) -> void;

  struct ObjSpell_SetDamageArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double damage{};
  };

  auto Func_ObjSpell_SetDamage(ObjSpell_SetDamageArgs params) -> void;

  struct ObjSpell_SetPenetrationArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double life{};
  };

  auto Func_ObjSpell_SetPenetration(ObjSpell_SetPenetrationArgs params) -> void;

  struct ObjSpell_SetEraseShotArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool b_erase_shot{};
  };

  auto Func_ObjSpell_SetEraseShot(ObjSpell_SetEraseShotArgs params) -> void;

  struct ObjSpell_SetIntersectionCircleArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int px{};
    int py{};
    int radius{};
  };

  auto Func_ObjSpell_SetIntersectionCircle(ObjSpell_SetIntersectionCircleArgs params) -> void;

  struct ObjSpell_SetIntersectionLineArgs {
    using Signature = Parameters<int, int, int, int, int, int>;
    int id{};
    int px1{};
    int py1{};
    int px2{};
    int py2{};
    int width{};
  };

  auto Func_ObjSpell_SetIntersectionLine(ObjSpell_SetIntersectionLineArgs params) -> void;
};
class StgEnemyObject;
class StgEnemyBossSceneObject;
class StgPlayerObject;
class StgPlayerSpellObject;
class StgIntersectionTarget_Player;
struct ShotContact;
class StgStageScriptObjectManager;
class StgIntersectionTarget;
class StgIntersectionObject;
namespace collision              = engine::collision;
using StgShapes                  = engine::stg::HitShapes;
using StgIntersectionTargetPoint = engine::stg::IntersectionPoint;
using IntersectionState          = engine::stg::IntersectionState;

struct StgHitboxes: engine::stg::Hitboxes {
  std::vector<std::shared_ptr<StgIntersectionTarget>> targets;
};

class StgIntersectionObject: public IntersectionState {
  friend class StgEnemyObject;
  friend class StgPlayerObject;
  friend class StgPlayerSpellObject;
  friend struct ShotContact;
  friend class ContactObserver;
  enum class Kind : std::uint8_t { silent, enemy, player, spell, shot, observer };
  Kind const kind_{Kind::silent};

  explicit StgIntersectionObject(Kind kind) noexcept: kind_(kind) {}
  friend class StgStageScriptObjectManager;

 public:
  ~StgIntersectionObject()                                       = default;
  StgIntersectionObject()                                        = default;
  StgIntersectionObject(StgIntersectionObject const&)            = delete;
  StgIntersectionObject(StgIntersectionObject&&)                 = delete;
  StgIntersectionObject& operator=(StgIntersectionObject const&) = delete;
  StgIntersectionObject& operator=(StgIntersectionObject&&)      = delete;
  void                   dispatch_hit(
    std::shared_ptr<StgIntersectionTarget> const& own_target,
    std::shared_ptr<StgIntersectionTarget> const& other_target
  );
  void clear_intersection_relative_target();
  void add_intersection_relative_target(std::shared_ptr<StgIntersectionTarget> const& target);

  std::shared_ptr<StgIntersectionTarget> get_intersection_relative_target(int index) {
    auto* data = boxes_.find_state();
    return data && index >= 0 && std::cmp_less(index, data->targets.size()) ? data->targets[index] : nullptr;
  }

  void update_intersection_relative_target(int pos_x, int pos_y, double angle);
  void regist_intersection_relative_target(StgIntersectionManager* manager);

  int get_intersection_relative_target_count() {
    auto* data = boxes_.find_state();
    return data ? int(data->targets.size()) : 0;
  }

  [[nodiscard]] auto as_enemy() noexcept -> StgEnemyObject*;

  [[nodiscard]] auto as_dx_object() noexcept -> DxScriptObjectBase*;

  [[nodiscard]] auto as_shot_contact() noexcept -> ShotContact*;

  [[nodiscard]] auto as_player_spell() noexcept -> StgPlayerSpellObject*;

  int get_dx_script_object_id();

 protected:
  StgComponent<StgHitboxes> boxes_;
};

class ContactObserver: public StgIntersectionObject {
 public:
  using Target = std::shared_ptr<StgIntersectionTarget>;

  explicit ContactObserver(Callback<void(Target, Target)> consume):
    StgIntersectionObject(Kind::observer), on_contact(std::move(consume)) {}

  Callback<void(Target, Target)> on_contact;
};

class StgIntersectionTarget {
  friend class StgIntersectionTarget_Player;
  bool player_target_{};
  friend StgIntersectionManager;

 public:
  enum : std::uint8_t {
    SHAPE_CIRCLE = 0,
    SHAPE_LINE   = 1,
    TYPE_PLAYER,
    TYPE_PLAYER_SHOT,
    TYPE_PLAYER_SPELL,
    TYPE_ENEMY,
    TYPE_ENEMY_SHOT,
  };

 public:
  static inline thread_local std::uint64_t revision{};
  StgIntersectionTarget()                                        = default;
  ~StgIntersectionTarget()                                       = default;
  StgIntersectionTarget(StgIntersectionTarget const&)            = delete;
  StgIntersectionTarget(StgIntersectionTarget&&)                 = delete;
  StgIntersectionTarget& operator=(StgIntersectionTarget const&) = delete;
  StgIntersectionTarget& operator=(StgIntersectionTarget&&)      = delete;

  [[nodiscard]] auto as_player_target() noexcept -> StgIntersectionTarget_Player*;

  int get_target_type() { return type_target_; }

  void set_target_type(int type) { type_target_ = type; }

  int get_shape() { return shape_; }

  std::shared_ptr<StgIntersectionObject> get_object();
  StgStageScriptObjectManager*           world{};
  int                                    normal{-1};
  engine::world::Handle                  generation{};

  void set_object(std::weak_ptr<StgIntersectionObject> obj) {
    world      = nullptr;
    normal     = -1;
    generation = {};
    obj_       = std::move(obj);
    ++revision;
  }

 protected:
  int                                  type_target_{};
  int                                  shape_{};
  std::weak_ptr<StgIntersectionObject> obj_;
};

class StgIntersectionTarget_Circle: public StgIntersectionTarget {
  friend StgIntersectionManager;

 public:
  StgIntersectionTarget_Circle() { shape_ = SHAPE_CIRCLE; }

  DxCircle& get_circle() { return circle_; }

  void set_circle(DxCircle& circle) {
    circle_ = circle;
    ++revision;
  }

 private:
  DxCircle circle_;
};

class StgIntersectionTarget_Line: public StgIntersectionTarget {
  friend StgIntersectionManager;

 public:
  StgIntersectionTarget_Line() { shape_ = SHAPE_LINE; }

 public:
  DxWidthLine& get_line() { return line_; }

  void set_line(DxWidthLine& line) {
    line_ = line;
    ++revision;
  }

 private:
  DxWidthLine line_;
};

class StgIntersectionManager {
 public:
  bool visualize{};
  int visualization_priority{79};
  auto draw_visualization() -> void;
 private:
  using Target = std::shared_ptr<StgIntersectionTarget>;
  using Weak   = std::weak_ptr<StgIntersectionObject>;
  using Owner  = collision::OwnerRef;

  struct Slot {
    Weak                                   object;
    std::shared_ptr<StgIntersectionObject> retained;
    bool                                detached{};
    Target                              relative;
    std::vector<collision::TargetIndex> indices;
  };

  std::vector<Slot>              slots_;
  unsigned                       used_{};
  engine::simd::Plan             fallback_;
  engine::stg::IntersectionSpace space_;
  std::array<Target, 2> views_{};

  enum class Phase { scripts, objects, after_objects };
  Phase                                                                     phase_{Phase::scripts};
  std::unordered_map<std::uint64_t, std::shared_ptr<StgIntersectionObject>> manual_shots_;

  static auto key(unsigned id, unsigned generation) noexcept -> std::uint64_t {
    return (std::uint64_t(generation) << 32U) | id;
  }

  void pin_live(Slot& entry);
  friend class StgStageScriptObjectManager;
  void begin_objects();
  void end_objects();
  bool retain_shot(StgStageScriptObjectManager& objects, unsigned id);

  Owner slot(Weak const& obj, int type, unsigned flags, Target relative = {}) {
    if (used_ == slots_.size()) slots_.emplace_back();
    auto& entry    = slots_[used_];
    entry.object   = obj;
    entry.detached = !relative && type == StgIntersectionTarget::TYPE_ENEMY;
    entry.relative = std::move(relative);
    if (phase_ == Phase::objects) pin_live(entry);
    auto  pin      = obj.lock();
    auto* shell    = pin ? pin->as_dx_object() : nullptr;
    return {
      shell ? unsigned(shell->get_object_id()) : ~0u,
      shell ? shell->trace_generation : 0,
      collision::OwnerKind::legacy_slot,
      static_cast<collision::TargetType>(type),
      static_cast<unsigned char>(flags),
      used_++
    };
  }

  std::unordered_map<std::uint64_t, StgShapes> manual_shapes_;
  friend class StgStageScript;
  struct EnemyCircle {
    collision::Circle circle;
    unsigned flags;
  };
  std::unordered_map<std::uint64_t, std::vector<EnemyCircle>> enemy_circles_;
  StgShapes pending_display_, display_;
  void submit(auto const& shape, Owner owner) {
    if constexpr (std::same_as<std::remove_cvref_t<decltype(shape)>, collision::Circle>) {
      if (visualize) pending_display_.circles.push_back(shape);
      if (owner.target_type == collision::TargetType::enemy && owner.id != ~0u)
        enemy_circles_[key(owner.id, owner.generation)].push_back({shape, owner.flags});
    } else if (visualize) pending_display_.lines.push_back(shape);
    // Queries during script work also see one-frame absolute hitboxes.
    if (phase_ == Phase::scripts && owner.id != ~0u &&
        (owner.kind == collision::OwnerKind::world_shot || !slots_[owner.slot].relative)) {
      auto& shapes = manual_shapes_[key(owner.id, owner.generation)];
      if constexpr (std::same_as<std::remove_cvref_t<decltype(shape)>, collision::Circle>)
        shapes.circles.push_back(shape);
      else shapes.lines.push_back(shape);
    }
    // Automatic targets registered after object work never need a retirement snapshot.
    if (owner.kind == collision::OwnerKind::world_shot && phase_ != Phase::after_objects)
      manual_shots_.try_emplace(key(owner.id, owner.generation));
    auto* indices = owner.kind == collision::OwnerKind::legacy_slot && slots_[owner.slot].relative != nullptr
                    ? &slots_[owner.slot].indices
                    : nullptr;
    space_.add(engine::stg::TargetEntry{shape, owner}, indices);
  }

 public:
  StgStageScriptObjectManager* world{};
  StgShapes                    scratch;
  bool                         observing{};
  std::size_t                  registrations{};
  explicit StgIntersectionManager(int width = 0, int height = 0);
  void run_frame_step();
  void add_target(Target const& target);
  auto append_manual(unsigned id, unsigned generation, StgShapes& out) const -> void {
    auto it = manual_shapes_.find(key(id, generation));
    if (it == manual_shapes_.end()) return;
    out.circles.append_range(it->second.circles);
    for (auto const& line: it->second.lines) out.lines.push_back(line);
  }

  void add_target(collision::Circle c, Owner owner) { submit(c, owner); }

  void add_target(collision::Segment const& l, Owner owner) { submit(l, owner); }

  void add_target(auto const& shape, Weak const& obj, int type, unsigned flags) {
    add_target(shape, slot(obj, type, flags));
  }

  void add_enemy_target_to_shot(collision::Circle c, Weak const& obj);
  void add_enemy_target_to_player(collision::Circle c, Weak const& obj);

  auto get_all_enemy_target_point() -> std::vector<engine::stg::IntersectionPoint> const*;
  std::vector<engine::stg::IntersectionPoint> enabled_points;

  auto visible(collision::Circle c) const { return space_.visible(c); }

  static bool has_intersection(StgShapes const& a, StgShapes const& b);
};
class StgEnemyObject;
class StgEnemyBossSceneObject;

class StgEnemyManager {
 public:
  StgEnemyManager(StgStageController* stage_controller);
  ~StgEnemyManager();
  StgEnemyManager(StgEnemyManager const&)            = delete;
  StgEnemyManager(StgEnemyManager&&)                 = delete;
  StgEnemyManager& operator=(StgEnemyManager const&) = delete;
  StgEnemyManager& operator=(StgEnemyManager&&)      = delete;
  void             run_frame_step();
  void             regist_intersection_target();

  std::array<double, 4> delete_clip{-64., -64., 64., 64.};

  void add_enemy(std::shared_ptr<StgEnemyObject> obj) { roster_.entries.push_back(std::move(obj)); }

  int get_enemy_count() { return static_cast<int>(roster_.entries.size()); }

  bool                                     set_boss_scene_object(std::shared_ptr<StgEnemyBossSceneObject> obj);
  std::shared_ptr<StgEnemyBossSceneObject> get_boss_scene_object();

  auto& get_enemy_list() { return roster_.entries; }

 private:
  StgStageController*                                       stage_controller_{};
  engine::stg::EnemyRoster<std::shared_ptr<StgEnemyObject>> roster_;
  std::shared_ptr<StgEnemyBossSceneObject>                  obj_boss_scene_;
};

class StgEnemyObject: public DxScriptPrimitiveObject2D, public StgMoveObject, public StgIntersectionObject {
 public:
  std::optional<int> delete_frame;
  bool                    auto_delete{}, fetch_position{true};
  explicit StgEnemyObject(StgStageController* stage_controller);
  ~StgEnemyObject();
  StgEnemyObject(StgEnemyObject const&)            = delete;
  StgEnemyObject(StgEnemyObject&&)                 = delete;
  StgEnemyObject& operator=(StgEnemyObject const&) = delete;
  StgEnemyObject& operator=(StgEnemyObject&&)      = delete;
  void            simulate();
  void            activate_now();
  void            handle_intersection(
    std::shared_ptr<StgIntersectionTarget> const& own_target,
    std::shared_ptr<StgIntersectionTarget> const& other_target
  );

  void clear_enemy_object() { clear_intersection_relative_target(); }

  void regist_intersection_target();

  std::shared_ptr<StgEnemyObject> get_own_object();

  double get_life() { return core_.life; }

  void set_life(double life) { core_.life = life; }

  void increase_life(double inc) { core_.add_life(inc); }
  auto adjust_life(double amount) -> void {
    amount = std::ranges::max(amount, core_.frame_damage - core_.maximum_damage);
    core_.frame_damage -= amount;
    core_.add_life(amount);
  }

  struct DamageRates {
    double shot{}, spell{};
  };

  void set_damage_rate(DamageRates rates) {
    auto [rate_shot, rate_spell] = rates;
    core_.rate_damage_shot       = rate_shot;
    core_.rate_damage_spell      = rate_spell;
  }

  auto set_shot_data_rate(int id, double rate) -> void { core_.shot_rates[id] = rate; }

  auto set_maximum_damage(double damage) -> void { core_.maximum_damage = damage; }

  auto maximum_damage() const -> double { return core_.maximum_damage; }

  auto previous_damage() const -> double { return core_.previous_damage; }

  double get_shot_damage_rate() { return core_.rate_damage_shot; }

  double get_spell_damage_rate() { return core_.rate_damage_spell; }

  int get_intersected_player_shot_count() { return core_.intersected_player_shot_count; }

 protected:
  void                   stage_move();
  void                   stage_add_relative_intersection();
  StgStageController*    stage_controller_{};
  engine::stg::EnemyCore core_;
};

class StgEnemyBossObject: public StgEnemyObject {
 public:
  explicit StgEnemyBossObject(StgStageController* stage_controller);
  ~StgEnemyBossObject();
  StgEnemyBossObject(StgEnemyBossObject const&)            = delete;
  StgEnemyBossObject(StgEnemyBossObject&&)                 = delete;
  StgEnemyBossObject& operator=(StgEnemyBossObject const&) = delete;
  StgEnemyBossObject& operator=(StgEnemyBossObject&&)      = delete;

 private:
  int time_spell_card_{};
};

class StgEnemyBossSceneData: public engine::stg::BossStepData {
 public:
  bool require_all_down{true};
  StgEnemyBossSceneData() = default;

  std::string get_path() { return path; }

  void set_path(std::string next) { path = std::move(next); }

  std::int64_t get_script_id() { return script_id; }

  void set_script_id(std::int64_t id) { script_id = id; }

  std::vector<double>& get_life_list() { return max_life; }

  void set_life_list(std::vector<double>& list) { max_life = list; }

  std::vector<std::shared_ptr<StgEnemyBossObject>>& get_enemy_object_list() { return list_enemy_object_; }

  void set_enemy_object_list(std::vector<std::shared_ptr<StgEnemyBossObject>>& list) { list_enemy_object_ = list; }

  int get_enemy_boss_id_in_create();

  bool is_ready_next() { return ready; }

  void set_ready_next() { ready = true; }

  std::int64_t get_current_spell_score() { return current_score(); }

  std::int64_t get_spell_score() { return score; }

  void set_spell_score(std::int64_t next) { score = next; }

  int get_spell_timer() { return timer; }

  void set_spell_timer(int next) { timer = next; }

  int get_original_spell_timer() { return original_timer; }

  void set_original_spell_timer(int frames) { set_timer(frames); }

  bool is_spell_card() { return is_spell; }

  void set_spell_card(bool b) { is_spell = b; }

  bool is_final_spell() { return is_last_spell; }

  void set_last_spell(bool b) { is_last_spell = b; }

  bool is_durable() { return is_durable_spell; }

  void set_durable(bool b) { is_durable_spell = b; }

  void add_player_shoot_down_count() { misses++; }

  int get_player_shoot_down_count() { return misses; }

  void add_player_spell_count() { spells++; }

  int get_player_spell_count() { return spells; }

 private:
  std::vector<std::shared_ptr<StgEnemyBossObject>> list_enemy_object_;
  std::size_t                                      count_create_{};
};

class StgEnemyBossSceneObject: public DxScriptObjectBase {
 public:
  bool unload_cache{};
  std::vector<std::string> loaded_paths;
  StgEnemyBossSceneObject(StgStageController* stage_controller);
  void simulate();
  void activate_now();

  void add_data(int step, std::shared_ptr<StgEnemyBossSceneData> data);

  std::shared_ptr<StgEnemyBossSceneData> get_active_data() { return scene_.active; }

  void load_all_script_in_thread();

  int get_remain_step_count() { return scene_.remaining(); }

  int get_active_step_life_count() { return scene_.count(); }

  double get_active_step_total_max_life() { return scene_.maximum(); }

  double get_active_step_total_life() {
    return scene_.total([&] { return active_life(); });
  }

  double get_active_step_life(int index) {
    return scene_.life(index, [&] { return active_life(); });
  }

  std::vector<double> get_active_step_life_rate_list() { return scene_.rates(); }

  int get_data_step() { return scene_.step; }

  int get_data_index() { return scene_.index; }

  void add_player_shoot_down_count() {
    if (scene_.active != nullptr) scene_.active->add_player_shoot_down_count();
  }

  void add_player_spell_count() {
    if (scene_.active != nullptr) scene_.active->add_player_spell_count();
  }

 private:
  bool                                                                stage_next_step();
  StgStageController*                                                 stage_controller_{};
  engine::stg::BossSceneState<std::shared_ptr<StgEnemyBossSceneData>> scene_;

  double active_life() {
    double sum    = 0;
    auto   active = get_active_data();
    if (active != nullptr)
      for (auto& enemy: active->get_enemy_object_list()) sum += enemy->get_life();
    return sum;
  }
};

struct RendererKey {
  int texture{};
  int blend{};
};
class StgShotDataList;
class StgShotData;
class StgShotRenderer;
class StgStageScriptObjectManager;
struct ShotView;
struct ShotContact;

struct ShotPattern {
  int    parent{-1}, image{-1}, kind{}, shot{134}, blend{}, way{1}, stack{1};
  double angle{}, spread{}, speed{1}, last{1}, radius{}, extra{};
  int delay{}, length{64}, width{16}, delete_frame{-1}, shot_parent{-1};
  static constexpr double reset{-65536.};
  double x{reset}, y{reset}, offset_x{}, offset_y{};
  bool auto_delete{};
  std::vector<engine::stg::ShotTransform> transforms;
};

struct ShotExtras {
  engine::ecs::SparseSet<ShotStyle>                   styles;
  engine::ecs::SparseSet<engine::world::CurveHistory> curves;
  using Schedule = engine::world::ShotReservations;
  engine::ecs::SparseSet<Schedule>                     pending;
  engine::world::RetiredShots                          retired;
  engine::ecs::SparseSet<IntersectionState>            records;
  engine::ecs::SparseSet<std::shared_ptr<ShotContact>> contacts;
};

struct ShotContact: StgIntersectionObject {
  static auto graze_payload(ScriptClientBase& client, std::span<std::shared_ptr<ShotContact> const> contacts)
    -> std::array<value, 3>;

  ShotContact(StgStageScriptObjectManager& owner, int key);
  bool   live() const;
  bool   accept_hit(std::uint64_t enemy, bool commit = true);
  void   retire(bool preserve_graze = false);
  int    get_object_id();
  bool   is_valid_graze();
  double get_position_x();
  double get_position_y();
  double get_damage();
  [[nodiscard]] auto get_damage_reduction_rate() const -> double;
  auto   get_shot_data_id() const -> int;
  bool   is_spell_factor();
  bool   is_erase_shot();
  void   handle_intersection(
    std::shared_ptr<StgIntersectionTarget> const& own,
    std::shared_ptr<StgIntersectionTarget> const& other
  );

 private:
  StgStageScriptObjectManager* world{};
  int                          id{};
  engine::world::Handle        ticket{};
  int                          shot_data_id{-1};
  double                       x{}, y{}, damage{}, damage_reduction_rate{};
  bool                         spell{}, erase{}, graze_valid{};
};

using StgShotObject = ShotContact;

// SceneBuckets uses the inclusive 0..100 priority interval by default.
// Each render (including re-entrant snapshots) owns its independent mask.
class RenderPriorities {
  static constexpr unsigned   standard_count = 101;
  std::bitset<standard_count> standard_{};
  std::vector<bool>           extra_;
  unsigned                    count_{};

 public:
  RenderPriorities() = default;

  explicit RenderPriorities(int capacity):
    extra_(std::cmp_greater(capacity, standard_count) ? static_cast<unsigned>(capacity) - standard_count : 0u),
    count_(capacity > 0 ? static_cast<unsigned>(capacity) : 0u) {}

  void mark(int priority) noexcept {
    if (priority < 0 || std::cmp_greater_equal(priority, count_)) return;
    auto const index = static_cast<unsigned>(priority);
    if (index < standard_count) standard_[index] = true;
    else extra_[index - standard_count] = true;
  }

  [[nodiscard]] auto contains(int priority) const noexcept -> bool {
    if (priority < 0 || std::cmp_greater_equal(priority, count_)) return false;
    auto const index = static_cast<unsigned>(priority);
    return index < standard_count ? standard_[index] : extra_[index - standard_count];
  }
};

class StgShotManager {
 public:
  std::optional<TextureFilter> filter;
  friend class StgStageScript;
  enum : std::uint8_t {
    DEL_TYPE_ALL,
    DEL_TYPE_SHOT,
    DEL_TYPE_CHILD,
    TO_TYPE_IMMEDIATE,
    TO_TYPE_FADE,
    TO_TYPE_ITEM,
  };

  enum : std::uint8_t {
    BIT_EV_DELETE_IMMEDIATE = 1,
    BIT_EV_DELETE_TO_ITEM,
    BIT_EV_DELETE_FADE,
    BIT_EV_DELETE_COUNT,
  };

 public:
  StgShotManager(StgStageController* stage_controller);
  void run_frame_step();
  void render_frame(int target_priority);
  void regist_intersection_target();
  void add_shot(ShotView obj);

  StgShotDataList* get_player_shot_data_list() { return list_player_shot_data_.get(); }

  StgShotDataList* get_enemy_shot_data_list() { return list_enemy_shot_data_.get(); }

  bool load_player_shot_data(std::string const& path, bool b_reload = false);
  bool load_enemy_shot_data(std::string const& path, bool b_reload = false);
  RECT get_shot_auto_delete_clip_rect();

  struct AreaRequest {
    int    type{}, action{}, owner{}, cx{}, cy{};
    double radius{};
  };

  void             delete_in_circle(AreaRequest request);
  auto             shot_ids(int owner, bool lasers = false) -> std::vector<int>;
  std::vector<int> get_shot_id_in_circle(int owner_filter, int cx, int cy, int radius);
  int              get_shot_count(int owner_filter);

  static constexpr int shot_max{10000};
  int get_shot_count_all() { return static_cast<int>(list_obj_.size()); }

  int                delay_blend = DirectGraphics::MODE_BLEND_NONE;
  [[nodiscard]] auto visible_priorities() const -> RenderPriorities;
  void               set_delete_event_enable_by_type(int type, bool b_enable);
  bool               is_delete_event_enable(int bit);

  bool events_enabled() const { return list_delete_event_enable_.any(); }

 protected:
  StgStageController*              stage_controller_{};
  std::unique_ptr<StgShotDataList> list_player_shot_data_;
  std::unique_ptr<StgShotDataList> list_enemy_shot_data_;

  struct Registration {
    int                   id{};
    engine::world::Handle ticket{};
  };

  std::vector<Registration>        list_obj_;
  std::bitset<BIT_EV_DELETE_COUNT> list_delete_event_enable_;
};

class StgShotDataList {
 public:
  enum : std::uint8_t {
    RENDER_TYPE_COUNT = 8,
    RENDER_ALPHA      = 0,
    RENDER_ADD_RGB,
    RENDER_ADD_ARGB,
    RENDER_MULTIPLY,
    RENDER_SUBTRACT,
    RENDER_INV_DESTRGB,
    RENDER_SHADOW,
    RENDER_ALPHA_INV,
  };

 public:
  StgShotDataList();

  int get_texture_count() { return static_cast<int>(list_texture_.size()); }

  std::shared_ptr<Texture> const& get_texture(int index) {
    static std::shared_ptr<Texture> const empty;
    return index >= 0 && std::cmp_less(index, list_texture_.size()) ? list_texture_[index] : empty;
  }

  StgShotRenderer* get_renderer(RendererKey key) {
    auto const index = key.texture;
    auto*      list  = get_renderer_list(key.blend);
    return list && index >= 0 && std::cmp_less(index, list->size()) ? (*list)[index].get() : nullptr;
  }

  std::vector<std::unique_ptr<StgShotRenderer>>* get_renderer_list(int type_render) {
    return type_render >= 0 && type_render < RENDER_TYPE_COUNT ? &list_renderer_[type_render] : nullptr;
  }

  std::shared_ptr<StgShotData> get_data(int id) {
    return (id >= 0 && std::cmp_less(id, list_data_.size())) ? list_data_[id] : nullptr;
  }

  bool add_shot_data_list(std::string const& path, bool b_reload);

 private:
  engine::stg::ShotDataTable                                 table_;
  std::set<std::string>                                     list_read_path_;
  std::vector<std::shared_ptr<Texture>>                      list_texture_;
  std::vector<std::vector<std::unique_ptr<StgShotRenderer>>> list_renderer_;
  std::vector<std::shared_ptr<StgShotData>>                  list_data_;
};

class StgShotData {
 public:
  auto const& entry() const { return *entry_; }

  StgShotData(StgShotDataList* owner, std::shared_ptr<engine::stg::ShotDataEntry const> entry):
    list_shot_data_(owner), entry_(std::move(entry)) {}

  int get_texture_index() { return entry_->texture_index; }

  int get_render_type() { return entry_->render_blend; }

  int get_delay_render_type() { return entry_->delay_render_blend; }

  RECT get_rect(int frame) {
    auto r = entry_->rect_at(frame);
    return {r.left, r.top, r.right, r.bottom};
  }

  RECT get_delay_rect() {
    auto r = entry_->delay_rect;
    return {r.left, r.top, r.right, r.bottom};
  }

  int get_alpha() { return entry_->alpha; }

  D3DCOLOR get_delay_color() { return entry_->delay_color; }

  auto get_intersection_circle_list() { return &entry_->collisions; }

  double get_angular_velocity_min() { return entry_->angular_velocity_rand_min; }

  double get_angular_velocity_max() { return entry_->angular_velocity_rand_max; }

  bool is_fixed_angle() { return entry_->fixed_angle; }

  std::shared_ptr<Texture> const& get_texture();
  StgShotRenderer*                get_renderer();
  StgShotRenderer*                get_renderer(int type);
  StgShotRenderer*                get_renderer_from_graphics_blend_type(int blend_type);

 private:
  StgShotDataList*                                  list_shot_data_{};
  std::shared_ptr<engine::stg::ShotDataEntry const> entry_;
};

class StgShotRenderer: public RenderBatch {
 public:
  engine::stg::QuadBatchBuilder batch;

  int get_vertex_count() { return int(batch.vertices.size()); }

  void render_frame();
};

struct ShotView {
  using Beam = engine::world::Beam;

  enum {
    OWNER_PLAYER = 0,
    OWNER_ENEMY,
    OWNER_NULL,
    FRAME_FADEDELETE    = 30,
    LIFE_SPELL_UNREGIST = 5,
    LIFE_SPELL_REGIST   = 256 * 256 * 256
  };

  auto form() const { return valid() ? data.form(row) : Beam::normal; }

  auto slot() const { return data.laser_row[row]; }

  engine::world::CurveHistory& history();
  void                         convert_beam();
  using Columns = engine::world::ShotColumns<math::Vec3, std::shared_ptr<Shader>>;
  StgStageScriptObjectManager* objects{};
  StgStageController*          stage_controller_{};
  int                          id_object_{};
  unsigned                     row;
  Columns&                     data;
  ShotView(StgStageScriptObjectManager& manager, int id);

  auto operator->() { return this; }

  bool valid() const;
  bool is_deleted() const;
  bool is_active() const;

  int get_object_id() const { return id_object_; }

  int          get_render_priority_i();
  MotionState* motion();

  double get_position_x() { return motion()->get_position_x(); }

  double get_position_y() { return motion()->get_position_y(); }

  double get_direction_angle() { return motion()->get_direction_angle(); }

  void set_x_value(double x) {
    motion()->set_position_x(x);
    if (form() == Beam::loose) data.lasers.tail_x[slot()] = x;
  }

  void set_y_value(double y) {
    motion()->set_position_y(y);
    if (form() == Beam::loose) data.lasers.tail_y[slot()] = y;
  }

  auto register_target() -> collision::OwnerRef;
  void regist_intersection_target();
  void render_on_shot_manager(engine::math::Mat4& mat, bool subpixel, bool snap);
  void handle_intersection(
    std::shared_ptr<StgIntersectionTarget> const& own_target,
    std::shared_ptr<StgIntersectionTarget> const& other_target
  );
  void get_intersection_target_list(StgShapes& out);
  void set_shot_data_id(int id);
  void add_shot(int frame, int id, int radius, int angle);

  void start_fade_delete() {
    if (data.fade[row] < 0) data.fade[row] = ShotView::FRAME_FADEDELETE;
  }

  void         convert_to_item();
  void         delete_immediate();
  void         check_end(bool clock);
  void         run_frame_step();
  auto player_delete_event(int other) -> void;
  void         stage_send_delete_event(int bit, std::optional<POINT> snapshot = {});
  StgShotData* stage_get_shot_data();
  void         stage_add_intersection_relative_target();
  void         stage_add_reserved_shot_work();

  int get_owner_type() const { return data.side[row]; }

  void set_owner_type(int v) { data.side[row] = v; }

  int get_delay() const { return data.delay[row]; }

  void set_delay(int v) { data.delay[row] = v; }

  int get_source_blend_type() const { return data.source_blend[row]; }

  void set_source_blend_type(int v) { data.source_blend[row] = v; }

  double get_life() const { return data.life[row]; }

  void set_life(double v) { data.life[row] = v; }

  double get_damage() const { return data.damage[row]; }

  void set_damage(double v) { data.damage[row] = v; }

  int get_shot_data_id() const { return data.image[row]; }

  bool is_erase_shot() const { return data.rules[row].erase; }

  void set_erase_shot(bool v) { data.rules[row].erase = v; }

  bool is_spell_factor() const { return data.rules[row].spell; }

  void set_spell_factor(bool v) { data.rules[row].spell = v; }

  bool is_auto_delete() const { return data.rules[row].clip; }

  void set_automatic_deletion(bool v) { data.rules[row].clip = v; }

  void set_user_intersection_mode(bool v) { data.rules[row].custom = v; }

  void set_intersection_enable(bool v) { data.rules[row].collision = v; }

  void set_item_change_enable(bool v) { data.rules[row].convert = v; }

  void set_auto_delete_frame(int n) { data.expiry[row] = n; }
};
class StgItemDataList;
class StgStageScriptObjectManager;
class StgItemData;
class StgItemRenderer;

class StgItemManager {
 public:
  std::optional<TextureFilter> filter;
  friend class StgStageScript;
  enum {
    ITEM_1UP = -256 * 256,
    ITEM_1UP_S,
    ITEM_SPELL,
    ITEM_SPELL_S,
    ITEM_POWER,
    ITEM_POWER_S,
    ITEM_POINT,
    ITEM_POINT_S,
    ITEM_SCORE,
    ITEM_BONUS,
    ITEM_USER = 0,
  };

  StgItemManager(StgStageController* stage_controller);
  void run_frame_step();
  void render_frame(int target_priority);
  int  spawn_item(int type, std::int64_t owner = -1, bool active = true);
  void add_item(int id);
  void grant_bonus(Position point);

  StgStageScriptObjectManager& object_table() { return *objects_; }

  void advance_single_item(int id);
  void apply_clip(int id);
  auto clip_bounds() -> engine::simd::Bounds;

  struct ImageSelection {
    int id{}, image{};
  };

  void set_image_ref(ImageSelection selection);

  std::optional<std::array<double, 4>> clip;
  auto active_ids() -> std::vector<int>;
  void                                 notify_move(int id, bool enable, int reason);

  auto& options(int id) { return collection_.options[id]; }

  bool default_motion(int id) const {
    auto it = collection_.options.find(id);
    return it == collection_.options.end() || it->second.default_motion;
  }

  void reset_item(int id) { collection_.options.erase(id); }
  int get_item_count() { return static_cast<int>(list_obj_.size()); }

  SpriteList2D* get_item_renderer() { return list_sprite_item_.get(); }

  SpriteList2D* get_digit_renderer() { return list_sprite_digit_.get(); }

  [[nodiscard]] auto visible_priorities() const -> RenderPriorities;

  StgItemDataList* get_item_data_list() { return list_item_data_.get(); }

  bool load_item_data(std::string const& path, bool b_reload = false);
  void collect_items_all();
  void collect_items_by_type(int type);
  void collect_items_in_circle(DxCircle circle);
  void cancel_collect_items();

  bool is_default_bonus_item_enable() { return b_default_bonus_item_enable_; }

  void set_default_bonus_item_enable(bool b_enable) { b_default_bonus_item_enable_ = b_enable; }

 private:
  StgStageController*              stage_controller_{};
  std::unique_ptr<SpriteList2D>    list_sprite_item_;
  std::unique_ptr<SpriteList2D>    list_sprite_digit_;
  std::unique_ptr<StgItemDataList> list_item_data_;

  struct Registration {
    int                   id{};
    engine::world::Handle ticket{};
  };

  std::vector<Registration>    list_obj_;
  StgStageScriptObjectManager* objects_{};
  void                         collect_pickup(int id);
  void                         draw_item(int id, engine::math::Mat4 mat, bool subpixel, bool snap);
  void                         draw_user(int id, engine::math::Mat4 mat, bool subpixel, bool snap);
  engine::stg::Collection      collection_;
  bool                         b_default_bonus_item_enable_{};
};

class StgItemDataList {
 public:
  enum : std::uint8_t {
    RENDER_TYPE_COUNT = 5,
    RENDER_ALPHA      = 0,
    RENDER_ADD_RGB,
    RENDER_ADD_ARGB,
    RENDER_SHADOW,
    RENDER_ALPHA_INV,
  };

 public:
  StgItemDataList();

  int get_texture_count() { return static_cast<int>(list_texture_.size()); }

  std::shared_ptr<Texture> const& get_texture(int index) {
    static std::shared_ptr<Texture> const empty;
    return index >= 0 && std::cmp_less(index, list_texture_.size()) ? list_texture_[index] : empty;
  }

  StgItemRenderer* get_renderer(RendererKey key) {
    auto const index = key.texture;
    auto*      list  = get_renderer_list(key.blend);
    return list && index >= 0 && std::cmp_less(index, list->size()) ? (*list)[index].get() : nullptr;
  }

  std::vector<std::unique_ptr<StgItemRenderer>>* get_renderer_list(int type_render) {
    return type_render >= 0 && type_render < RENDER_TYPE_COUNT ? &list_renderer_[type_render] : nullptr;
  }

  std::shared_ptr<StgItemData> get_data(int id) {
    return (id >= 0 && std::cmp_less(id, list_data_.size())) ? list_data_[id] : nullptr;
  }

  bool add_item_data_list(std::string const& path, bool b_reload);

 private:
  engine::stg::ItemDataTable                                 table_;
  std::set<std::string>                                     list_read_path_;
  std::vector<std::shared_ptr<Texture>>                      list_texture_;
  std::vector<std::vector<std::unique_ptr<StgItemRenderer>>> list_renderer_;
  std::vector<std::shared_ptr<StgItemData>>                  list_data_;
};

class StgItemData {
 public:
  auto const& entry() const { return *entry_; }

  StgItemData(StgItemDataList* owner, std::shared_ptr<engine::stg::ItemDataEntry const> entry):
    list_item_data_(owner), entry_(std::move(entry)) {}

  int get_texture_index() { return entry_->texture_index; }

  int get_item_type() { return entry_->type_item; }

  int get_render_type() { return entry_->render_blend; }

  RECT get_rect(int frame) {
    auto r = entry_->rect_at(frame);
    return {r.left, r.top, r.right, r.bottom};
  }

  RECT get_out() {
    auto r = entry_->out_rect;
    return {r.left, r.top, r.right, r.bottom};
  }

  int get_alpha() { return entry_->alpha; }

  std::shared_ptr<Texture> const& get_texture();
  StgItemRenderer*                get_renderer();
  StgItemRenderer*                get_renderer(int type);

 private:
  StgItemDataList*                                  list_item_data_{};
  std::shared_ptr<engine::stg::ItemDataEntry const> entry_;
};

class StgItemRenderer: public RenderBatch {
 public:
  engine::stg::QuadBatchBuilder batch;

  int get_vertex_count() { return int(batch.vertices.size()); }

  void render_frame();
};
struct ShotContact;
class StgPlayerObject;
class StgPlayerSpellManageObject;
class StgPlayerSpellObject;

class StgPlayerObject: public DxScriptPrimitiveObject2D, public StgMoveObject, public StgIntersectionObject {
 public:
  enum : std::uint8_t {
    STATE_NORMAL,
    STATE_HIT,
    STATE_DOWN,
    STATE_END,
  };

 public:
  explicit StgPlayerObject(StgStageController* stage_controller);
  ~StgPlayerObject();
  StgPlayerObject(StgPlayerObject const&)            = delete;
  StgPlayerObject(StgPlayerObject&&)                 = delete;
  StgPlayerObject& operator=(StgPlayerObject const&) = delete;
  StgPlayerObject& operator=(StgPlayerObject&&)      = delete;

  void clear_contents() { clear_intersection_relative_target(); }

  void set_script(StgStagePlayerScript* script) { script_ = script; }

  void simulate();
  void apply_movement();
  void handle_intersection(
    std::shared_ptr<StgIntersectionTarget> const& own_target,
    std::shared_ptr<StgIntersectionTarget> const& other_target
  );
  void call_spell();

  std::shared_ptr<StgPlayerInformation> get_player_information() { return info_player_; }

  void set_player_information(std::shared_ptr<StgPlayerInformation> info) { info_player_ = std::move(info); }

  std::shared_ptr<StgPlayerSpellManageObject> get_spell_manage_object() { return obj_spell_; }

  StgStagePlayerScript* get_player_script() { return script_; }

  std::shared_ptr<StgPlayerObject> get_own_object();

  double x_value() { return pos_x_; }

  double y_value() { return pos_y_; }

  double get_fast_speed() { return core_.fast_speed; }

  void set_fast_speed(double speed) { core_.fast_speed = speed; }

  double get_slow_speed() { return core_.slow_speed; }

  void set_slow_speed(double speed) { core_.slow_speed = speed; }

  RECT get_clip() {
    auto c = core_.clip;
    return {c.left, c.top, c.right, c.bottom};
  }

  void set_clip(RECT r) { core_.clip = {int(r.left), int(r.top), int(r.right), int(r.bottom)}; }

  int get_state() { return int(core_.state); }

  int get_down_state_frame() { return core_.down_state_frame; }

  void set_down_state_frame(int frame) { core_.down_state_frame = frame; }

  int get_rebirth_frame() { return info_player_->get_rebirth_frame(); }

  void set_rebirth_frame_max(int frame) { core_.rebirth_max = frame; }

  void set_rebirth_frame(int frame) { info_player_->set_rebirth_frame(frame); }

  void set_rebirth_loss_frame(int frame) { core_.rebirth_loss_frame = frame; }

  auto enable_end(bool enabled) -> void { core_.enable_state_end = enabled; }
  double get_item_intersection_radius() { return core_.item_radius; }

  std::optional<Position> rebirth_position;
  bool                    notify_shootdown{true}, erase_on_contact{true};
  auto kill(int id = DxScript::ID_INVALID) -> void;
  auto send_graze_event() -> void;
  auto set_invincible_graze(bool enable) -> void { core_.enable_graze_invincible = enable; }
  void set_item_intersection_radius(double r) { core_.item_radius = r; }

  double get_life() { return info_player_->get_life(); }

  void set_life(double life) { info_player_->set_life(life); }

  double get_spell() { return info_player_->get_spell(); }

  void set_spell(double spell) { info_player_->set_spell(spell); }

  double get_power() { return info_player_->get_power(); }

  void set_power(double power) { info_player_->set_power(power); }

  int get_invincibility_frame() { return core_.invincibility_frame; }

  void set_invincibility_frame(int frame) { core_.invincibility_frame = frame; }

  int get_auto_item_collect_y() { return core_.auto_collect_line; }

  void set_auto_item_collect_y(int y) { core_.auto_collect_line = y; }

  bool is_permit_shot();

  void set_forbid_shot(bool b_forbid) { core_.forbid_shot = b_forbid; }

  bool is_permit_spell();

  void set_forbid_spell(bool b_forbid) { core_.forbid_spell = b_forbid; }

  bool is_wait_last_spell();

 protected:
  auto send_hit_event(int id) -> void;
  void                                        stage_initialize_rebirth();
  void                                        stage_move();
  void                                        stage_add_intersection();
  bool                                        stage_is_valid_spell();
  StgStageController*                         stage_controller_{};
  StgStagePlayerScript*                       script_{};
  std::shared_ptr<StgPlayerInformation>       info_player_;
  std::shared_ptr<StgPlayerSpellManageObject> obj_spell_;
  engine::stg::PlayerCore                     core_;
  std::vector<std::shared_ptr<ShotContact>>   list_grazed_shot_;
};

class StgIntersectionTarget_Player: public StgIntersectionTarget_Circle {
 public:
  explicit StgIntersectionTarget_Player(bool b_graze) {
    player_target_ = true;
    type_target_   = TYPE_PLAYER;
    b_graze_       = b_graze;
  }

  bool is_graze_hit() { return b_graze_; }

 private:
  bool b_graze_{};
};

class StgPlayerSpellManageObject: public DxScriptObjectBase {
 public:
  StgPlayerSpellManageObject() { b_visible_ = false; }
};

class StgPlayerSpellObject: public DxScriptPrimitiveObject2D, public StgIntersectionObject {
 public:
  StgPlayerSpellObject(StgStageController* stage_controller);
  void simulate();
  void handle_intersection(
    std::shared_ptr<StgIntersectionTarget> const& own_target,
    std::shared_ptr<StgIntersectionTarget> const& other_target
  );

  double get_damage() { return damage_; }

  void set_damage(double damage) { damage_ = damage; }

  bool is_erase_shot() { return b_erase_shot_; }

  void set_erase_shot(bool b) { b_erase_shot_ = b; }

  double get_life() { return life_; }

  void set_life(double life) { life_ = life; }

 protected:
  StgStageController* stage_controller_{};
  double              damage_{};
  bool                b_erase_shot_{};
  double              life_{};
};
class StgUserExtendSceneScriptManager;

class StgUserExtendScene:
  public engine::stg::ExtensionController<StgSystemController, StgUserExtendSceneScriptManager, stage_event> {
 public:
  using ExtensionController::ExtensionController;
  void run_frame_step();
};
class StgUserExtendSceneScript;

class StgUserExtendSceneScriptManager: public StgControlScriptManager {
 public:
  StgUserExtendSceneScriptManager(StgSystemController* controller);
  ~StgUserExtendSceneScriptManager();
  StgUserExtendSceneScriptManager(StgUserExtendSceneScriptManager const&)            = delete;
  StgUserExtendSceneScriptManager(StgUserExtendSceneScriptManager&&)                 = delete;
  StgUserExtendSceneScriptManager& operator=(StgUserExtendSceneScriptManager const&) = delete;
  StgUserExtendSceneScriptManager& operator=(StgUserExtendSceneScriptManager&&)      = delete;
  void                             run_frame_step();
  void                             render_frame();
  std::shared_ptr<ManagedScript>   create_script(int type);
  void                             call_script_finalize_all();
  value                            get_result_value();
  bool                             is_real_value(value val);

 protected:
  StgSystemController*                   system_controller_{};
  std::shared_ptr<DxScriptObjectManager> object_manager_;
};

class StgUserExtendSceneScript: public StgControlScript {
 public:
  enum : std::uint8_t {
    TYPE_PAUSE_SCENE,
    TYPE_END_SCENE,
    TYPE_REPLAY_SCENE,
  };

 public:
  StgUserExtendSceneScript(StgSystemController* controller);
};
class StgPauseSceneScript;

class StgPauseScene: public StgUserExtendScene {
 public:
  StgPauseScene(StgSystemController* controller);
};

class StgPauseSceneScript: public StgUserExtendSceneScript {
  friend void register_pause_marker(StgPauseSceneScript&);

 public:
  StgPauseSceneScript(StgSystemController* controller);
};
class StgEndScript;

class StgEndScene: public StgUserExtendScene {
 public:
  StgEndScene(StgSystemController* controller);
};

class StgEndSceneScript: public StgUserExtendSceneScript {
  friend void register_end_marker(StgEndSceneScript&);

 public:
  StgEndSceneScript(StgSystemController* controller);
};
class StgReplaySaveScript;

class StgReplaySaveScene: public StgUserExtendScene {
 public:
  StgReplaySaveScene(StgSystemController* controller);
};

class StgReplaySaveScript: public StgUserExtendSceneScript {
  friend void register_save_marker(StgReplaySaveScript&);

 public:
  StgReplaySaveScript(StgSystemController* controller);
};

using KeyReplayManager = engine::stg::ReplayKeys<VirtualKeyManager>;
class PseudoSlowInformation;

class StgStageController {
 public:
  StgStageController(StgSystemController* system_controller);
  ~StgStageController();
  StgStageController(StgStageController const&)            = delete;
  StgStageController(StgStageController&&)                 = delete;
  StgStageController& operator=(StgStageController const&) = delete;
  StgStageController& operator=(StgStageController&&)      = delete;
  void                initialize_combat(std::shared_ptr<StgStageInformation> const& info);
  void                initialize_state(std::shared_ptr<StgStageStartData> const& start_data);
  void                close_scene();
  void                run_frame_step();
  void                render_frame();
  void                render_to_transition_texture();

  std::shared_ptr<StgStageScriptObjectManager> get_main_object_manager() { return object_manager_main_; }

  StgStageScriptManager* get_script_manager_p() { return script_manager_.get(); }

  std::shared_ptr<StgStageScriptManager> get_script_manager_r() { return script_manager_; }

  StgEnemyManager* get_enemy_manager() { return enemy_manager_.get(); }

  StgShotManager* get_shot_manager() { return shot_manager_.get(); }

  StgItemManager* get_item_manager() { return item_manager_.get(); }

  StgIntersectionManager* get_intersection_manager() { return intersection_manager_.get(); }

  StgPauseScene* get_pause_manager() const noexcept { return pause_manager_.get(); }

  std::shared_ptr<DxScriptObjectBase> get_main_render_object(int id_object);
  std::shared_ptr<StgPlayerObject>    get_player_object();
  [[nodiscard]] auto                  borrow_player() const -> StgPlayerObject*;

  StgSystemController* get_system_controller() { return system_controller_; }

  std::shared_ptr<StgSystemInformation> get_system_information() { return info_system_; }

  [[nodiscard]] auto get_stage_information() const noexcept -> std::shared_ptr<StgStageInformation> const& {
    return info_stage_;
  }

  KeyReplayManager* get_key_replay_manager() const noexcept { return key_replay_manager_.get(); }

  std::shared_ptr<PseudoSlowInformation> get_slow_information() { return info_slow_; }

 private:
  void                                         stage_setup_replay_target_common_data_area(std::int64_t id_script);
  StgSystemController*                         system_controller_{};
  std::shared_ptr<StgSystemInformation>        info_system_;
  std::shared_ptr<StgStageInformation>         info_stage_;
  std::shared_ptr<PseudoSlowInformation>       info_slow_;
  std::unique_ptr<StgPauseScene>               pause_manager_;
  std::unique_ptr<KeyReplayManager>            key_replay_manager_;
  std::shared_ptr<StgStageScriptObjectManager> object_manager_main_;
  std::shared_ptr<StgStageScriptManager>       script_manager_;
  std::unique_ptr<StgEnemyManager>             enemy_manager_;
  std::unique_ptr<StgShotManager>              shot_manager_;
  std::unique_ptr<StgItemManager>              item_manager_;
  std::unique_ptr<StgIntersectionManager>      intersection_manager_;
};

class StgStageInformation: public engine::stg::StageInformation<RECT> {
 public:
  StgStageInformation();
  void set_stg_frame_rect(RECT value, bool reset = true);
};

class PseudoSlowInformation {
 public:
  enum : std::uint8_t {
    OWNER_PLAYER = 0,
    OWNER_ENEMY,
    TARGET_ALL,
  };

 public:
  PseudoSlowInformation() = default;
  int  get_fps();
  bool is_valid_frame(int target);
  void advance_to_next();
  void add_slow(int fps, int owner, int target);
  void remove_slow(int owner, int target);

 private:
  engine::stg::PseudoSlowInformation slow_;
};

class StgPackageController:
  public engine::stg::PackageController<StgSystemController, StgPackageScriptManager, StgPackageInformation> {
 public:
  using PackageController::PackageController;
  void initialize_state();
  void render_to_transition_texture();
};
class StgSystemController;
using StgSystemRuntime = engine::stg::SystemController<
  StgSystemController,
  StgStageController,
  StgPackageController,
  StgEndScene,
  StgReplaySaveScene,
  StgStageInformation>;

class StgSystemController: public StgSystemRuntime {
 public:
  using StgSystemRuntime::StgSystemRuntime;

  enum : std::uint8_t { TASK_PRI_WORK = 4, TASK_PRI_RENDER = 4 };

  using StgSystemRuntime::start_stg_scene;
  void
  start_scene(std::shared_ptr<ScriptInformation> info_player, std::shared_ptr<ReplayInformation> const& info_replay);
  void                               run_frame_step();
  void                               render_frame();
  void                               render_script_object();
  void                               render_script_object(int pri_min, int pri_max);
  void                               start_stg_scene(std::shared_ptr<StgStageStartData> const& start_data);
  std::shared_ptr<ReplayInformation> create_replay_information();

 public:
  std::optional<Callback<void()>> ended, retry_handler;

  void do_end() {
    if (ended) (*ended)();
  }

  void do_retry() {
    if (retry_handler) (*retry_handler)();
  }
};

template<class T>
[[nodiscard]] inline auto as_stg(dx::Object* obj) noexcept -> T* {
  if (!obj) return nullptr;
  using S = dx::Object::StgTag;
  if constexpr (std::same_as<T, StgEnemyObject>) return obj->stg_tag == S::enemy ? static_cast<T*>(obj) : nullptr;
  else if constexpr (std::same_as<T, StgEnemyBossSceneObject>)
    return obj->stg_tag == S::boss_scene ? static_cast<T*>(obj) : nullptr;
  else if constexpr (std::same_as<T, StgPlayerObject>)
    return obj->stg_tag == S::player ? static_cast<T*>(obj) : nullptr;
  else if constexpr (std::same_as<T, StgPlayerSpellObject>)
    return obj->stg_tag == S::player_spell ? static_cast<T*>(obj) : nullptr;
  else if constexpr (std::same_as<T, MotionState>) {
    if (obj->stg_tag == S::enemy) return static_cast<StgEnemyObject*>(obj);
    if (obj->stg_tag == S::player) return static_cast<StgPlayerObject*>(obj);
    return nullptr;
  } else if constexpr (std::same_as<T, StgIntersectionObject>) {
    if (obj->stg_tag == S::enemy) return static_cast<StgEnemyObject*>(obj);
    if (obj->stg_tag == S::player) return static_cast<StgPlayerObject*>(obj);
    if (obj->stg_tag == S::player_spell) return static_cast<StgPlayerSpellObject*>(obj);
    return nullptr;
  } else static_assert(false, "unsupported STG target type");
}

template<class T>
[[nodiscard]] inline auto as_stg_shared(std::shared_ptr<dx::Object> const& obj) noexcept -> std::shared_ptr<T> {
  if (auto* raw = as_stg<T>(obj.get())) return {obj, raw};
  return {};
}
}  // namespace engine::stg::game
