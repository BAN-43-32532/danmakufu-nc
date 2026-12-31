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

namespace ranges = std::ranges;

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
auto object_leaf(NumericBinding, void*, double const*, world::SlotGuard*, unsigned) -> double;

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
  EV_APP_LOSE_FOCUS[[= script::ScriptConst{.dialects = sx_mask}]]    = 10000,
  EV_APP_RESTORE_FOCUS[[= script::ScriptConst{.dialects = sx_mask}]] = 10001,
  EV_USER_COUNT                                                      = 100000,
  EV_USER                                                            = 1000000,
  EV_USER_SYSTEM                                                     = 2000000,
  EV_USER_STAGE                                                      = 3000000,
  EV_USER_PLAYER                                                     = 4000000,
  EV_USER_PACKAGE                                                    = 5000000,
  TYPE_SCRIPT_ALL                                                    = -1,
  TYPE_SCRIPT_PLAYER                                                 = 1,
  TYPE_SCRIPT_SINGLE                                                 = 2,
  TYPE_SCRIPT_PLURAL                                                 = 3,
  TYPE_SCRIPT_STAGE                                                  = 4,
  TYPE_SCRIPT_PACKAGE                                                = 5,
  INFO_SCRIPT_TYPE                                                   = 6,
  INFO_SCRIPT_PATH                                                   = 7,
  INFO_SCRIPT_ID                                                     = 8,
  INFO_SCRIPT_TITLE                                                  = 9,
  INFO_SCRIPT_TEXT                                                   = 10,
  INFO_SCRIPT_IMAGE                                                  = 11,
  INFO_SCRIPT_REPLAY_NAME                                            = 12,
  REPLAY_FILE_PATH                                                   = 13,
  REPLAY_DATE_TIME                                                   = 14,
  REPLAY_USER_NAME                                                   = 15,
  REPLAY_TOTAL_SCORE                                                 = 16,
  REPLAY_FPS_AVERAGE                                                 = 17,
  REPLAY_PLAYER_NAME                                                 = 18,
  REPLAY_STAGE_INDEX_LIST                                            = 19,
  REPLAY_STAGE_START_SCORE_LIST                                      = 20,
  REPLAY_STAGE_LAST_SCORE_LIST                                       = 21,
  REPLAY_COMMENT                                                     = 22,
  REPLAY_INDEX_ACTIVE                                                = 0,
  REPLAY_INDEX_DIGIT_MIN                                             = 1,
  REPLAY_INDEX_DIGIT_MAX                                             = 99,
  REPLAY_INDEX_USER                                                  = 100,
  RESULT_CANCEL                                                      = 23,
  RESULT_END                                                         = 24,
  RESULT_RETRY                                                       = 25,
  RESULT_SAVE_REPLAY                                                 = 26,
};

enum class StgPackageConstant : std::uint8_t {
  STAGE_STATE_FINISHED     = 1,
  STAGE_RESULT_BREAK_OFF   = 1,
  STAGE_RESULT_PLAYER_DOWN = 2,
  STAGE_RESULT_CLEARED     = 3,
};

enum class StgStageConstant : int {
  DELAY_DEFAULT[[= script::ScriptConst{.dialects = sx_mask}]]                   = 0,
  INFO_EXISTS[[= script::ScriptConst{.dialects = sx_mask}]]                     = 36,
  INFO_IS_FIXED_ANGLE[[= script::ScriptConst{.dialects = sx_mask}]]             = 43,
  INFO_IS_REQUIRE_ALL_DOWN[[= script::ScriptConst{.dialects = sx_mask}]]        = 21,
  INFO_ITEM_MOVE_TYPE[[= script::ScriptConst{.dialects = sx_mask}]]             = 34,
  ITEM_AUTOCOLLECT_COLLECT_ALL[[= script::ScriptConst{.dialects = sx_mask}]]    = 2,
  ITEM_AUTOCOLLECT_COLLECT_CIRCLE[[= script::ScriptConst{.dialects = sx_mask}]] = 8,
  ITEM_AUTOCOLLECT_PLAYER_SCOPE[[= script::ScriptConst{.dialects = sx_mask}]]   = 1,
  ITEM_AUTOCOLLECT_POC_LINE[[= script::ScriptConst{.dialects = sx_mask}]]       = 4,
  ITEM_MOVE_SCORE[[= script::ScriptConst{.dialects = sx_mask}]]                 = 4,
  MOVE_ANGLE[[= script::ScriptConst{.dialects = sx_mask}]]                      = 1,
  MOVE_LINE[[= script::ScriptConst{.dialects = sx_mask}]]                       = 4,
  MOVE_OTHER[[= script::ScriptConst{.dialects = sx_mask}]]                      = -1,
  MOVE_XY[[= script::ScriptConst{.dialects = sx_mask}]]                         = 2,
  MOVE_XY_ANGLE[[= script::ScriptConst{.dialects = sx_mask}]]                   = 3,
  OWNER_PLAYER[[= script::ScriptConst{.dialects = sx_mask}]]                    = 0,
  TOPLAYER_CHANGE[[= script::ScriptConst{.dialects = sx_mask}]]                 = 16777216,
  TRANSFORM_WAIT[[= script::ScriptConst{.dialects = sx_mask}]]                  = 0,
  TRANSFORM_ADD_SPEED_ANGLE[[= script::ScriptConst{.dialects = sx_mask}]]       = 1,
  TRANSFORM_ANGULAR_MOVE[[= script::ScriptConst{.dialects = sx_mask}]]          = 2,
  TRANSFORM_N_DECEL_CHANGE[[= script::ScriptConst{.dialects = sx_mask}]]        = 3,
  TRANSFORM_GRAPHIC_CHANGE[[= script::ScriptConst{.dialects = sx_mask}]]        = 4,
  TRANSFORM_BLEND_CHANGE[[= script::ScriptConst{.dialects = sx_mask}]]          = 5,
  TRANSFORM_TO_SPEED_ANGLE[[= script::ScriptConst{.dialects = sx_mask}]]        = 6,
  TRANSFORM_ADDPATTERN_A1[[= script::ScriptConst{.dialects = sx_mask}]]         = 7,
  TRANSFORM_ADDPATTERN_A2[[= script::ScriptConst{.dialects = sx_mask}]]         = 8,
  TRANSFORM_ADDPATTERN_B1[[= script::ScriptConst{.dialects = sx_mask}]]         = 9,
  TRANSFORM_ADDPATTERN_B2[[= script::ScriptConst{.dialects = sx_mask}]]         = 10,
  TRANSFORM_ADDPATTERN_C1[[= script::ScriptConst{.dialects = sx_mask}]]         = 11,
  TRANSFORM_ADDPATTERN_C2[[= script::ScriptConst{.dialects = sx_mask}]]         = 12,
  SCREEN_WIDTH                                                                  = 640,
  SCREEN_HEIGHT                                                                 = 480,
  TYPE_ALL                                                                      = 4,
  TYPE_SHOT                                                                     = 5,
  TYPE_CHILD                                                                    = 6,
  TYPE_IMMEDIATE                                                                = 7,
  TYPE_FADE                                                                     = 8,
  TYPE_ITEM                                                                     = 3,
  STATE_NORMAL                                                                  = 0,
  STATE_HIT                                                                     = 1,
  STATE_DOWN                                                                    = 2,
  STATE_END                                                                     = 3,
  ITEM_1UP                                                                      = -65536,
  ITEM_1UP_S                                                                    = -65535,
  ITEM_SPELL                                                                    = -65534,
  ITEM_SPELL_S                                                                  = -65533,
  ITEM_POWER                                                                    = -65532,
  ITEM_POWER_S                                                                  = -65531,
  ITEM_POINT                                                                    = -65530,
  ITEM_POINT_S                                                                  = -65529,
  ITEM_USER                                                                     = 0,
  ITEM_MOVE_DOWN                                                                = 2,
  ITEM_MOVE_TOPLAYER                                                            = 3,
  OBJ_PLAYER                                                                    = 100,
  OBJ_SPELL_MANAGE                                                              = 101,
  OBJ_SPELL                                                                     = 102,
  OBJ_ENEMY                                                                     = 103,
  OBJ_ENEMY_BOSS                                                                = 104,
  OBJ_ENEMY_BOSS_SCENE                                                          = 105,
  OBJ_SHOT                                                                      = 106,
  OBJ_LOOSE_LASER                                                               = 107,
  OBJ_STRAIGHT_LASER                                                            = 108,
  OBJ_CURVE_LASER                                                               = 109,
  OBJ_ITEM                                                                      = 110,
  INFO_LIFE                                                                     = 111,
  INFO_DAMAGE_RATE_SHOT                                                         = 112,
  INFO_DAMAGE_RATE_SPELL                                                        = 113,
  INFO_SHOT_HIT_COUNT                                                           = 114,
  INFO_TIMER                                                                    = 115,
  INFO_TIMERF                                                                   = 116,
  INFO_ORGTIMERF                                                                = 117,
  INFO_IS_SPELL                                                                 = 118,
  INFO_IS_LAST_SPELL                                                            = 119,
  INFO_IS_DURABLE_SPELL                                                         = 120,
  INFO_SPELL_SCORE                                                              = 121,
  INFO_REMAIN_STEP_COUNT                                                        = 122,
  INFO_ACTIVE_STEP_LIFE_COUNT                                                   = 123,
  INFO_ACTIVE_STEP_TOTAL_MAX_LIFE                                               = 124,
  INFO_ACTIVE_STEP_TOTAL_LIFE                                                   = 125,
  INFO_ACTIVE_STEP_LIFE_RATE_LIST                                               = 126,
  INFO_IS_LAST_STEP                                                             = 127,
  INFO_PLAYER_SHOOTDOWN_COUNT                                                   = 128,
  INFO_PLAYER_SPELL_COUNT                                                       = 129,
  INFO_CURRENT_LIFE                                                             = 130,
  INFO_CURRENT_LIFE_MAX                                                         = 131,
  INFO_ITEM_SCORE                                                               = 132,
  INFO_RECT                                                                     = 133,
  INFO_DELAY_COLOR                                                              = 134,
  INFO_BLEND                                                                    = 135,
  INFO_COLLISION                                                                = 136,
  INFO_COLLISION_LIST                                                           = 137,
  EV_REQUEST_LIFE                                                               = 1,
  EV_REQUEST_TIMER                                                              = 2,
  EV_REQUEST_IS_SPELL                                                           = 3,
  EV_REQUEST_IS_LAST_SPELL                                                      = 4,
  EV_REQUEST_IS_DURABLE_SPELL                                                   = 5,
  EV_REQUEST_SPELL_SCORE                                                        = 6,
  EV_REQUEST_REPLAY_TARGET_COMMON_AREA                                          = 7,
  EV_TIMEOUT                                                                    = 8,
  EV_START_BOSS_SPELL                                                           = 9,
  EV_GAIN_SPELL                                                                 = 10,
  EV_START_BOSS_STEP                                                            = 11,
  EV_END_BOSS_STEP                                                              = 12,
  EV_PLAYER_SHOOTDOWN                                                           = 13,
  EV_PLAYER_SPELL                                                               = 14,
  EV_PLAYER_REBIRTH                                                             = 15,
  EV_PAUSE_ENTER                                                                = 16,
  EV_PAUSE_LEAVE                                                                = 17,
  TARGET_ALL                                                                    = 21,
  TARGET_ENEMY                                                                  = 22,
  TARGET_PLAYER                                                                 = 23,
  NO_CHANGE                                                                     = -16777216,
  DELAY_LERP[[= script::ScriptConst{.dialects = sx_mask}]]                      = 1,
  EV_REQUEST_REQUIRE_ALL_DOWN[[= script::ScriptConst{.dialects = sx_mask}]]     = 6,
  INFO_MAXIMUM_DAMAGE[[= script::ScriptConst{.dialects = sx_mask}]]             = 13,
  INFO_DAMAGE_PREVIOUS_FRAME[[= script::ScriptConst{.dialects = sx_mask}]]      = 14,
  INFO_ITEM_TYPE[[= script::ScriptConst{.dialects = sx_mask}]]                  = 35,
  INFO_PATH[[= script::ScriptConst{.dialects = sx_mask}]]                       = 37,
  ITEM_AUTOCOLLECT_ALL[[= script::ScriptConst{.dialects = sx_mask}]]            = 15,
  OWNER_ENEMY[[= script::ScriptConst{.dialects = sx_mask}]]                     = 1,
  ANGLE_FOLLOW[[= script::ScriptConst{.dialects = zl_mask}]]                    = 3,
  OBJ_MOVE_PARENT[[= script::ScriptConst{.dialects = zl_mask}]]                 = 140,
  OBJ_SHOT_PATTERN[[= script::ScriptConst{.dialects = sx_mask}]]                = 138,
  MOVE_NONE[[= script::ScriptConst{.dialects = sx_mask}]]                       = 0,
  UNCAPPED_MAX[[= script::ScriptConst{.dialects = sx_mask}]]                    = 16777216,
  REBIRTH_DEFAULT[[= script::ScriptConst{.dialects = sx_mask}]]                 = -99999,
  PATTERN_BASEPOINT_RESET[[= script::ScriptConst{.dialects = sx_mask}]]         = -65536,
  PATTERN_FAN[[= script::ScriptConst{.dialects = sx_mask}]]                     = 0,
  PATTERN_FAN_AIMED[[= script::ScriptConst{.dialects = sx_mask}]]               = 1,
  PATTERN_RING[[= script::ScriptConst{.dialects = sx_mask}]]                    = 2,
  PATTERN_RING_AIMED[[= script::ScriptConst{.dialects = sx_mask}]]              = 3,
  PATTERN_ARROW[[= script::ScriptConst{.dialects = sx_mask}]]                   = 4,
  PATTERN_ARROW_AIMED[[= script::ScriptConst{.dialects = sx_mask}]]             = 5,
  PATTERN_POLYGON[[= script::ScriptConst{.dialects = sx_mask}]]                 = 6,
  PATTERN_POLYGON_AIMED[[= script::ScriptConst{.dialects = sx_mask}]]           = 7,
  PATTERN_ELLIPSE[[= script::ScriptConst{.dialects = sx_mask}]]                 = 8,
  PATTERN_ELLIPSE_AIMED[[= script::ScriptConst{.dialects = sx_mask}]]           = 9,
  PATTERN_SCATTER_ANGLE[[= script::ScriptConst{.dialects = sx_mask}]]           = 10,
  PATTERN_SCATTER_SPEED[[= script::ScriptConst{.dialects = sx_mask}]]           = 11,
  PATTERN_SCATTER[[= script::ScriptConst{.dialects = sx_mask}]]                 = 12,
  PATTERN_LINE[[= script::ScriptConst{.dialects = sx_mask}]]                    = 13,
  PATTERN_LINE_AIMED[[= script::ScriptConst{.dialects = sx_mask}]]              = 14,
  PATTERN_ROSE[[= script::ScriptConst{.dialects = sx_mask}]]                    = 15,
  PATTERN_ROSE_AIMED[[= script::ScriptConst{.dialects = sx_mask}]]              = 16,
  ANGLE_ABSOLUTE[[= script::ScriptConst{.dialects = zl_mask}]]                  = 4,
  ANGLE_CENTER[[= script::ScriptConst{.dialects = zl_mask}]]                    = 2,
  ANGLE_FIXED[[= script::ScriptConst{.dialects = zl_mask}]]                     = 0,
  ANGLE_RELATIVE[[= script::ScriptConst{.dialects = zl_mask}]]                  = 5,
  ANGLE_ROTATE[[= script::ScriptConst{.dialects = zl_mask}]]                    = 1,
  ORDER_ANGLE_SCALE[[= script::ScriptConst{.dialects = zl_mask}]]               = 0,
  ORDER_SCALE_ANGLE[[= script::ScriptConst{.dialects = zl_mask}]]               = 1,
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
  if (selector >= 9 && selector <= 12) return selector + 102;
  if (selector >= 15 && selector <= 20) return selector + 100;
  if (selector >= 22 && selector <= 33) return selector + 99;
  if (selector >= 38 && selector <= 42) return selector + 95;
  return selector >= 111 && selector <= 137 ? -1 : selector;
}

enum class StgStageSystemConstant : std::uint8_t {
  stg_system_function_marker = 0,
};

enum class StgStageItemConstant : std::uint16_t {
  EV_CANCEL_ITEM[[= script::ScriptConst{.dialects = sx_mask}]]  = 1102,
  EV_COLLECT_ITEM[[= script::ScriptConst{.dialects = sx_mask}]] = 1101,
  EV_GET_ITEM                                                   = 1100,
  EV_DELETE_SHOT_TO_ITEM                                        = 19,
  EV_GRAZE                                                      = 1001,
};

enum class StgStageShotConstant : std::uint8_t {
  EV_DELETE_SHOT_IMMEDIATE = 18,
  EV_DELETE_SHOT_TO_ITEM   = 19,
  EV_DELETE_SHOT_FADE      = 20,
};

enum class StgStagePlayerConstant : std::uint16_t {
  EV_DELETE_SHOT_PLAYER[[= script::ScriptConst{.dialects = sx_mask}]] = 1003,
  EV_REQUEST_SPELL                                                    = 1000,
  EV_GRAZE                                                            = 1001,
  EV_HIT                                                              = 1002,
  EV_GET_ITEM                                                         = 1100,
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
  auto const slot    = manager.resolve_slot(static_cast<unsigned>(id));
  if (guard && !guard->accept(static_cast<unsigned>(id), slot, (tag >> 8u) != 0)) return 0.;
  if (binding == deleted) return slot.kind() == engine::world::Kind::vacant;
  switch (binding) {
  case set_speed   :
  case set_angle   :
  case set_x       :
  case set_y       :
  case render_x_set:
  case render_y_set:
  case position    : manager.mark_written(id); break;
  case scale       :
  case vertex      : manager.mark_written(id, false); break;
  default          : break;
  }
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
      cols.priority[i] = ranges::clamp(
        static_cast<double>(number<int>(args[1] + .5)) / (ranges::max(2, manager.get_render_bucket_capacity()) - 1),
        0.,
        1.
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
      items.priority[i] = ranges::clamp(
        static_cast<double>(number<int>(args[1] + .5)) / (ranges::max(2, manager.get_render_bucket_capacity()) - 1),
        0.,
        1.
      );
      break;
    default: break;
    }
    return 0.;
  }
  auto* base = manager.slot_object(static_cast<unsigned>(id), slot);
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
    double const level = static_cast<double>(pos) / (ranges::max(2, manager.get_render_bucket_capacity()) - 1);
    base->set_render_priority(ranges::clamp(level, 0., 1.));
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

auto register_stg_control_bindings(class StgControlScript&) -> void;
auto register_stg_package_bindings(class StgPackageScript&) -> void;
auto register_stg_stage_bindings(class StgStageScript&) -> void;
auto register_stg_stagesystem_constants(class StgStageSystemScript&) -> void;
auto register_stg_stageitem_constants(class StgStageItemScript&) -> void;
auto register_stg_stageshot_bindings(class StgStageShotScript&) -> void;
auto register_stg_stageplayer_bindings(class StgStagePlayerScript&) -> void;
auto register_pause_marker(class StgPauseSceneScript&) -> void;
auto register_end_marker(class StgEndSceneScript&) -> void;
auto register_save_marker(class StgReplaySaveScript&) -> void;

struct Counters {
  std::uint64_t                  candidates{}, batches{}, moved{}, parallel{}, deferred{}, motion_fallback{}, passive{};
  std::array<std::uint64_t, 128> slow_types{};
};

auto fail(std::string const&) -> void;
auto watch(dx::Objects&) -> void;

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

  auto open_stream() -> bool { return file.open(); }

  auto get_file_size() const -> int { return file.size(); }

  auto read_into(char* output, std::size_t count) -> std::size_t {
    return file.read(std::as_writable_bytes(std::span(output, count)));
  }

  auto read_all_string() -> std::string {
    int n = get_file_size();
    if (n <= 0) return {};
    std::string result(static_cast<std::size_t>(n), '\0');
    if (read_into(result.data(), result.size()) != result.size()) return {};
    return result;
  }
};

struct File {
  std::string path;

  auto ensure_directory() const -> bool { return path.empty() || vfs::create_directories(path); }

  static auto get_file_path_list(std::string const&) -> std::vector<std::string>;
};

struct ErrorUtility {
  static constexpr int ERROR_OUTOFRANGE_INDEX = 4;

  static auto error_message_text(int) -> std::string { return "Invalid index"; }

  static auto get_file_not_found_error_message(std::string const& path) -> std::string {
    return "Cannot open file \"" + PathProperty::reduce_module_directory(path) + "\"";
  }
};

struct DxCircle {
  double x{}, y{}, radius{};

  auto x_value() const { return x; }

  auto y_value() const { return y; }

  auto get_r() const { return radius; }

  auto set_x_value(float v) -> void { x = v; }

  auto set_y_value(float v) -> void { y = v; }

  auto set_r(float v) -> void { radius = v; }
};

struct DxWidthLine {
  double x{}, y{}, u{}, v{}, width{};

  auto get_x1() const { return x; }

  auto get_y1() const { return y; }

  auto get_x2() const { return u; }

  auto get_y2() const { return v; }

  auto get_width() const { return width; }
};

struct ColorAccess {
  static auto red_component(D3DCOLOR value) -> int { return static_cast<int>((value >> 16U) & 255U); }

  static auto green_component(D3DCOLOR value) -> int { return static_cast<int>((value >> 8U) & 255U); }

  static auto blue_component(D3DCOLOR value) -> int { return static_cast<int>(value & 255U); }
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

  bool                                                     scalar{};
  Callback<void(bool, Kind, std::uint64_t, std::uint64_t)> notify;

  auto mark(Kind k, std::uint64_t a = 0, std::uint64_t b = 0) const -> void {
    if (notify) notify(false, k, a, b);
  }

  auto observe(Kind k, std::uint64_t a, std::uint64_t b) const -> void {
    if (notify) notify(true, k, a, b);
  }

  auto body(unsigned id, unsigned generation, Position p) const -> void {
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
  Callback<bool(std::string const&, std::uint64_t)>            mount_at;
  Callback<std::vector<std::string>(std::string const&, bool)> archive_paths;
  Callback<int()>                                              size_index;
  Callback<std::vector<WindowSize>()>                          window_sizes;
  Callback<KeyMapping(int)>                                    key_mapping;
  Callback<std::string()>                                      default_title;
  Callback<void(std::string const&)>                           set_title;
  Callback<bool()>                                             focused, fast_mode;
  Callback<void(bool)>                                         set_unfocused;
  Callback<std::int64_t()>                                     update_time, render_time, milliseconds;
  Callback<bool(std::string const&, RECT, int)>                snapshot;
  Callback<float()>                                            render_fps;
  Callback<void(std::string const&, int, int, bool)>           render_range;
  Callback<void(std::string const&, int, bool)>                render_object;
  Callback<void(std::optional<TextureFilter>)>                 texture_filter;
  bool                                                         process_unfocused{}, previous_focus{true};

  auto focus_event() -> int {
    if (!process_unfocused || !focused) return 0;
    bool const current{focused()};
    if (std::exchange(previous_focus, current) == current) return 0;
    return std::to_underlying(
      current ? StgControlConstantTail::EV_APP_RESTORE_FOCUS : StgControlConstantTail::EV_APP_LOSE_FOCUS
    );
  }
};

struct Services: dx::Device {
  ControlHost control;
  int         standard_fps{60};

  auto elapsed_clock() const -> std::int64_t { return control.milliseconds ? control.milliseconds() : ticks(); }

  StageClear stage_clear{StageClear::priority};

  [[nodiscard]] auto clear_at_entry(int priority, int invalid_min) const noexcept -> bool {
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

  static constexpr auto                                       TARGET_TRANSITION = "__RENDERTARGET_TRANSITION__";
  simd::Plan                                                  plan{};
  jobs::JobSystem*                                            jobs{};
  bool                                                        async_stage{};
  Callback<void(std::string const&)>                          prime_asset;
  Callback<bool(bool)>                                        assets_ready;
  Callback<void(std::string const&, std::string const&, int)> stage_manifest;
  Callback<std::string(std::string const&, bool)>             stage_text;
  Trace*                                                      trace{};
  Counters*                                                   profile{};
  Callback<void(std::string const&)>                          info;
  Callback<bool(std::string const&, std::uint64_t*)>          mount;
  session::Camera3D                                           backup3{};
  session::Camera2D                                           backup2{};
  std::optional<math::Vec2>                                   focus;

  auto& projection() { return services.camera ? *services.camera : backup3; }

  auto& plane() { return services.camera2d ? *services.camera2d : backup2; }

  auto reset_plane() -> void { plane().reset({get_screen_width(), get_screen_height()}, focus); }

  auto clear_render_target(RECT r) -> void {
    if (services.graphics) services.graphics->clear_area({r.left, r.top, r.right, r.bottom});
  }

  using Device::clear_render_target;

  auto set_vertex_fog(bool enabled, D3DCOLOR color, float start, float end) -> void {
    if (services.graphics) services.graphics->set_fog(enabled, color, {start, end});
  }

  auto set_view_port(int x, int y, int width, int height) -> void {
    if (services.graphics) services.graphics->set_viewport({x, y, width, height});
  }

  Callback<void(Action)>                                 action;
  Callback<void(int, VirtualKey)>                        map_key;
  Callback<bool(int)>                                    target_key;
  Callback<float(bool)>                                  fps;
  Callback<void(int)>                                    fast;
  Callback<std::uint32_t(bool)>                          clock;
  Callback<ReplayDate()>                                 date;
  Callback<std::string()>                                error;
  Callback<void(std::string const&)>                     dialog;
  Callback<void(int)>                                    phase;
  Callback<std::vector<std::string>(std::string const&)> list;
  int                                                    pad{};

  auto perform(Action op) -> void {
    if (action) action(op);
  }

  auto ticks(bool seed = false) const -> std::uint32_t { return clock ? clock(seed) : 0u; }

  auto reset_virtual_key_map() -> void { perform(Action::reset_keys); }

  auto reset_input_state() -> void { perform(Action::reset_input); }

  auto clear_key_state() -> void { perform(Action::clear_keys); }

  auto is_target_key_code(int code) const -> bool { return target_key && target_key(code); }

  auto get_key_state(int code) const -> int { return services.input ? services.input->key(code) : 0; }

  auto get_pad_index() const -> int { return pad; }

  auto add_key_map(int id, VirtualKey binding) -> void {
    if (map_key) map_key(id, binding);
  }

  auto set_fast_mode_key(int code) -> void {
    if (fast) fast(code);
  }

  auto get_current_work_fps() const -> float { return fps ? fps(true) : 0.f; }

  auto get_current_fps() const -> float { return fps ? fps(false) : 0.f; }

  auto mount_epoch() const -> std::uint64_t { return client.files ? client.files->epoch() : 0u; }

  auto is_archive_mounted(std::string_view path) const -> bool { return client.files && client.files->mounted(path); }

  auto add_archive_file(std::string const& path, std::uint64_t* epoch = nullptr) -> bool;
  auto get_file_reader(std::string const& path) -> engine::result<FileReader>;

  auto is_data_exists(std::string const& path) const -> bool { return get_texture_data(path) != nullptr; }

  auto get_reserved_render_target_name(int index) const -> std::string {
    return "__RESERVED_RENDER_TARGET__" + std::to_string(index);
  }

  auto set_z_buffer_enable(bool enabled) -> void {
    if (services.graphics) services.graphics->depth = enabled;
  }

  auto set_z_write_enable(bool enabled) -> void {
    if (services.graphics) services.graphics->write_depth = enabled;
  }

  auto set_culling_mode(unsigned mode) -> void {
    if (services.graphics) services.graphics->cull = mode;
  }

  auto set_lighting_enable(bool enabled) -> void {
    if (services.graphics) services.graphics->lighting = enabled;
  }

  auto set_blend_mode(unsigned mode) -> void {
    if (services.graphics) services.graphics->set_blend(mode);
  }

  auto set_fog_enable(bool enabled) -> void {
    if (services.graphics) services.graphics->fog.enabled = enabled;
  }

  auto is_fog_enable() const -> bool { return services.graphics && services.graphics->fog.enabled; }

  auto reset_view_port() -> void { perform(Action::reset_view); }

  auto begin_scene(bool clear) -> void { perform(clear ? Action::begin_clear : Action::begin); }

  auto end_scene() -> void { perform(Action::end); }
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
  static auto write_top(std::string const& message) -> void;
  static auto write_error(std::string const& message) -> void;
};

using ELogger = Logger;
class ScriptManager;
using ManagedScript = runtime::ManagedClient<DxScript, ScriptManager>;

class ScriptManager: public runtime::ScriptManagerCore<ManagedScript, ScriptManager> {
 public:
  using ScriptManagerCore::run_frame_step;
  ScriptManager();
  Callback<std::shared_ptr<ManagedScript>(int)> make;
  Callback<void(std::string const&)>            on_error;

  auto run_all() -> void { run_frame_step(ManagedScript::TYPE_ALL); }

  auto record_error(std::string const& message) -> void { record_error(script::to_script_text(message)); }

  auto record_error(std::wstring message) -> void {
    if (on_error) on_error(script::from_script_text(message));
    registry_.set_error(std::move(message));
  }

  Callback<bool()> stage_error;

  [[nodiscard]] auto is_error() -> bool { return registry_.failed() || (stage_error && stage_error()); }

  auto make_script(int type) -> std::shared_ptr<ManagedScript> { return make ? make(type) : nullptr; }
};

// ph3sx inserted REQUIRE_ALL_DOWN and END_BOSS_SPELL in the stage event sequence.
constexpr auto extended_event(int id) -> int { return id + (id >= 6) + (id >= 10); }

auto stage_event(int classic_id) -> int;
auto context() -> Services&;

struct SessionScope {
  Services* previous{};
  explicit SessionScope(Services&);
  ~SessionScope();
  SessionScope(SessionScope const&)                    = delete;
  SessionScope(SessionScope&&)                         = delete;
  auto operator=(SessionScope const&) -> SessionScope& = delete;
  auto operator=(SessionScope&&) -> SessionScope&      = delete;
};

using Entry = dx::Entry;

struct RenderBatch {
  std::array<dx::Image, 1> textures{};

  auto set_texture(dx::Image const& tex) -> void { textures[0] = tex; }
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
  bool                  process_movement{true};
  auto                  update_dependents() -> void;
  explicit MotionState(StgStageController* stage);
  auto add_pattern(int delay, engine::stg::MovePattern pattern, bool force = false) -> void;
  auto apply_image(int image) -> void;

  auto stage_move(bool selected = false) -> void;
};

class StgMoveObject: public MotionState {
 public:
  using MotionState::MotionState;

  StgMoveObject(StgMoveObject const&)                    = delete;
  StgMoveObject(StgMoveObject&&)                         = delete;
  auto operator=(StgMoveObject const&) -> StgMoveObject& = delete;
  auto operator=(StgMoveObject&&) -> StgMoveObject&      = delete;
  ~StgMoveObject()                                       = default;
};

static_assert(!std::is_polymorphic_v<MotionState>);
class StgControlScript;

class StgControlScriptManager: public ScriptManager {};

auto stg_files(StgControlScript&) -> FileManager*;

class StgControlScript: public ManagedScript {
  friend StgControlScriptManager;
  friend auto register_stg_control_bindings(StgControlScript&) -> void;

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
  explicit StgControlScript(StgSystemController* system_controller);

 protected:
  value                                                           archive_key_;
  std::uint64_t                                                   archive_epoch_{~std::uint64_t{}};
  StgSystemController*                                            system_controller_{};
  std::map<std::string, std::shared_ptr<ScriptInformation const>> map_script_info_;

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

  auto Func_GetScore() -> std::int64_t;

  auto Func_AddScore(std::int64_t inc) -> void;

  auto Func_GetGraze() -> std::int64_t;

  auto Func_AddGraze(std::int64_t inc) -> void;

  auto Func_GetPoint() -> std::int64_t;

  auto Func_AddPoint(std::int64_t inc) -> void;

  auto Func_IsReplay() -> bool;

  auto Func_AddArchiveFile(ScriptValue const& path) -> bool;

  [[= script::ScriptFn{.dialects = sx_mask}]] auto AddArchiveFile(std::string const& path, std::int64_t offset) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetArchiveFilePathList(std::string const& path, bool full)
    -> std::vector<std::string>;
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
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto RenderToTextureA2(std::string const& name, int first, int last, bool clear) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto RenderToTextureB2(std::string const& name, int id, bool clear)
    -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto SaveSnapShotA3(std::string const& path, int left, int top, int right, int bottom, int format) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetEnableUnfocusedProcessing(bool enable) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetGraze(std::int64_t amount) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetPoint(std::int64_t amount) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetScore(std::int64_t amount) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetWindowTitle(std::string const& title) -> void;

  auto Func_GetCurrentFps() -> double;

  auto Func_GetStageTime() -> ScriptValue;

  auto Func_GetStageTimeF() -> int;

  auto Func_GetPackageTime() -> ScriptValue;

  auto Func_GetStgFrameLeft() -> double;

  auto Func_GetStgFrameTop() -> double;

  auto Func_GetStgFrameWidth() -> double;

  auto Func_GetStgFrameHeight() -> double;

  auto Func_GetMainPackageScriptPath() -> std::string;

  struct GetScriptPathListArgs {
    using Signature = Parameters<std::string, int>;
    std::string dir{};
    int         type_script{};
  };

  auto Func_GetScriptPathList(GetScriptPathListArgs params) -> std::vector<std::string>;

  struct GetScriptInfoA1Args {
    using Signature = Parameters<std::string, int>;
    std::string path{};
    int         type{};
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
    int         pri_min{};
    int         pri_max{};
    bool        clear_target{};
  };

  auto Func_RenderToTextureA1(RenderToTextureA1Args const& params) -> void;

  struct RenderToTextureB1Args {
    using Signature = Parameters<std::string, int, bool>;
    std::string name{};
    int         id{};
    bool        clear_target{};
  };

  auto Func_RenderToTextureB1(RenderToTextureB1Args const& params) -> void;

  auto Func_SaveSnapShotA1(std::string const& path) -> ScriptValue;

  struct SaveSnapShotA2Args {
    using Signature = Parameters<std::string, int, int, int, int>;
    std::string path{};
    int         rc_left{};
    int         rc_top{};
    int         rc_right{};
    int         rc_bottom{};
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

  auto Func_GetValidReplayIndices() -> std::vector<int>;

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
    int         index{};
    std::string field{};
  };

  auto Func_GetReplayUserData(GetReplayUserDataArgs const& params) -> ScriptValue;

  struct SetReplayUserDataArgs {
    using Signature = Parameters<std::string, ScriptValue const&>;
    std::string        key_arg{};
    ScriptValue const& data;
  };

  auto Func_SetReplayUserData(SetReplayUserDataArgs const& params) -> void;

  struct IsReplayUserDataExistsArgs {
    using Signature = Parameters<int, std::string>;
    int         index{};
    std::string field{};
  };

  auto Func_IsReplayUserDataExists(IsReplayUserDataExistsArgs const& params) -> bool;

  struct SaveReplayArgs {
    using Signature = Parameters<int, std::string>;
    int         index{};
    std::string replay_user{};
  };

  auto Func_SaveReplay(SaveReplayArgs const& params) -> bool;
};
class StgPackageScript;

class StgPackageScriptManager: public StgControlScriptManager {
 public:
  explicit StgPackageScriptManager(StgSystemController* controller);
  ~StgPackageScriptManager();
  StgPackageScriptManager(StgPackageScriptManager const&)                    = delete;
  StgPackageScriptManager(StgPackageScriptManager&&)                         = delete;
  auto operator=(StgPackageScriptManager const&) -> StgPackageScriptManager& = delete;
  auto operator=(StgPackageScriptManager&&) -> StgPackageScriptManager&      = delete;
  auto run_frame_step() -> void;
  auto render_frame() -> void;
  auto create_script(int type) -> std::shared_ptr<ManagedScript>;

  auto get_object_manager() -> std::shared_ptr<DxScriptObjectManager> { return object_manager_; }

 protected:
  StgSystemController*                   system_controller_{};
  std::shared_ptr<DxScriptObjectManager> object_manager_;
};

class StgPackageScript: public StgControlScript {
  friend auto register_stg_package_bindings(StgPackageScript&) -> void;

 public:
  enum : std::uint8_t {
    TYPE_PACKAGE_MAIN,
    STAGE_STATE_FINISHED,
  };

 public:
  explicit StgPackageScript(StgPackageController* package_controller);

 public:
  [[nodiscard]] auto next_stage_ready() -> bool;

  auto Func_ClosePackage() -> void;

  auto Func_InitializeStageScene() -> void;

  auto Func_FinalizeStageScene() -> void;

  auto Func_StartStageScene() -> void;

  auto Func_SetStageIndex(int stage_index) -> void;

  auto Func_SetStageMainScript(std::string const& path) -> void;

  auto Func_SetStagePlayerScript(std::string const& path) -> bool;

  auto Func_SetStageReplayFile(std::string const& path_replay) -> void;

  auto Func_GetStageSceneState() -> int;

  auto Func_GetStageSceneResult() -> int;

  auto Func_PauseStageScene(bool paused) -> void;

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
  explicit StgStageScriptManager(StgStageController* stage_controller);
  ~StgStageScriptManager();
  auto orphan_all_scripts() -> void;
  StgStageScriptManager(StgStageScriptManager const&)                    = delete;
  StgStageScriptManager(StgStageScriptManager&&)                         = delete;
  auto operator=(StgStageScriptManager const&) -> StgStageScriptManager& = delete;
  auto operator=(StgStageScriptManager&&) -> StgStageScriptManager&      = delete;

  [[nodiscard]] auto get_object_manager() const noexcept -> std::shared_ptr<StgStageScriptObjectManager> const& {
    return obj_manager_;
  }

  auto create_script(int type) -> std::shared_ptr<ManagedScript>;

  auto get_player_script_id() -> std::int64_t { return id_player_script_; }

  auto set_player_script_id(std::int64_t id) -> void { id_player_script_ = id; }

  auto get_item_script_id() -> std::int64_t { return id_item_script_; }

  auto set_item_script_id(std::int64_t id) -> void { id_item_script_ = id; }

  auto get_item_script() -> std::shared_ptr<ManagedScript>;

  auto get_shot_script_id() -> std::int64_t { return id_shot_script_; }

  auto set_shot_script_id(std::int64_t id) -> void { id_shot_script_ = id; }

  auto get_shot_script() -> std::shared_ptr<ManagedScript>;

 protected:
  StgStageController*                          stage_controller_{};
  std::shared_ptr<StgStageScriptObjectManager> obj_manager_;
  std::int64_t                                 id_player_script_{};
  std::int64_t                                 id_item_script_{};
  std::int64_t                                 id_shot_script_{};
};

struct ShotPattern {
  int                                     parent{-1}, image{-1}, kind{}, shot{134}, blend{}, way{1}, stack{1};
  double                                  angle{}, spread{}, speed{1}, last{1}, radius{}, extra{};
  int                                     delay{}, length{64}, width{16}, shot_parent{-1};
  static constexpr double                 reset{-65536.};
  double                                  x{reset}, y{reset}, offset_x{}, offset_y{};
  bool                                    auto_delete{};
  std::vector<engine::stg::ShotTransform> transforms;
};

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
  auto                      motion_key(int id) -> MotionKey;
  auto                      resolve_motion(MotionKey const& key) -> MotionState*;
  auto                      find_parent(int id) -> MoveParent*;
  auto                      remove_parent(int child) -> void;
  auto                      clear_children(MoveParent& parent) -> void;
  auto                      rotate_child(int id, MotionState& child, double degrees, bool laser, bool delta) -> void;
  auto                      set_relative(MoveParent const& parent, MotionState& child) -> void;
  auto                      update_parent(MoveParent& parent) -> void;
  auto                      maintain_parents() -> void;
  std::int64_t              node_serial{};

  struct PatternOwner {
    engine::world::Handle ticket;
    ShotPattern           pattern;
  };

  std::unordered_map<int, PatternOwner> patterns;
  std::unordered_set<int>               fixed_laser;
  explicit StgStageScriptObjectManager(StgStageController* stage_controller);
  ~StgStageScriptObjectManager();
  StgStageScriptObjectManager(StgStageScriptObjectManager const&)                    = delete;
  StgStageScriptObjectManager(StgStageScriptObjectManager&&)                         = delete;
  auto operator=(StgStageScriptObjectManager const&) -> StgStageScriptObjectManager& = delete;
  auto operator=(StgStageScriptObjectManager&&) -> StgStageScriptObjectManager&      = delete;

  using DxScriptObjectManager::add_object;

  auto work_stage_objects(StgIntersectionManager& hits) -> void;
  auto stage_work_active() -> void;
  auto cleanup_stage() -> void;
  auto movement_at(int id, Slot slot) -> MotionState*;

  auto movement_at(int id) -> MotionState* { return movement_at(id, resolve_slot(static_cast<unsigned>(id))); }

  auto set_axis(MotionState& motion, Slot slot, bool y, double v) -> void {
    if (y) motion.set_position_y(v);
    else motion.set_position_x(v);
    if (slot.kind() != engine::world::Kind::shot) return;
    auto const row = slot.row;
    if (shots_.form(row) == engine::world::Beam::loose)
      (y ? shots_.lasers.tail_y : shots_.lasers.tail_x)[shots_.laser_row[row]] = v;
  }

  auto add_item(int type, std::int64_t owner) -> int;
  auto add_normal(std::int64_t owner, bool active = true, engine::world::Beam form = engine::world::Beam::normal)
    -> int;
  auto
  insert_shot(std::int64_t owner, bool active, double priority, engine::world::Beam form = engine::world::Beam::normal)
    -> int;

  auto stage_owner() const { return stage_controller_; }

  auto stage_release_shot(unsigned id) -> void;
  auto tick_shot(int id) -> void;
  auto shot_extras() -> ShotExtras&;
  auto hit_target(int id, bool create) -> std::shared_ptr<StgIntersectionObject>;

  auto collision_revision() const { return world_.revision(); }

  auto slot_ticket(unsigned id) const { return world_.current(id); }

  auto valid_ticket(unsigned id, engine::world::Handle ticket) const -> bool { return world_.valid(id, ticket); }

  auto matches_generation(unsigned id, engine::world::Handle ticket) const -> bool {
    return is_shot_slot(id) && world_.valid(id, ticket);
  }

  auto stage_release_item(unsigned row) -> void;
  auto stage_compact_bodies(bool clear = false) -> void;
  auto stage_body_axis(int id, bool y, std::optional<double> set = {}) -> double;
  auto advance_item_slot(int id) -> void;

  auto retain_item(int id) { return world_.retain(static_cast<unsigned>(id)); }

  auto drop_item(int id, engine::world::Handle h) -> void { world_.drop(static_cast<unsigned>(id), h); }

  auto sweep_deleted_shots(engine::world::RetiredShots& retired) -> void {
    retired.collect(world_, [&](auto id) { delete_object(static_cast<int>(id)); });
  }

  auto current_item(int id, engine::world::Handle h) -> bool {
    return is_item_slot(static_cast<unsigned>(id)) && world_.valid(static_cast<unsigned>(id), h);
  }
  struct Batch;
  std::unique_ptr<Batch> batch;

  auto get_player_object_id() -> int { return id_obj_player_; }

  auto create_player_object() -> int;

 private:
  StgStageController*     stage_controller_{};
  StgIntersectionManager* object_hits_{};
  int                     id_obj_player_{};
};
class StgPlayerObject;

class StgStageScript: public StgControlScript {
  friend StgStageScriptManager;
  friend auto register_stg_stage_bindings(StgStageScript&) -> void;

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
  explicit StgStageScript(StgStageController* stage_controller);
  auto               get_stg_object_manager() -> StgStageScriptObjectManager*;
  [[nodiscard]] auto player_for_leaf() const -> StgPlayerObject*;

 protected:
  auto delay_blend() -> int&;

  auto clone_stage_object(int id) -> int;
  auto clone_body(int id) -> int;
  auto pattern_shot(int id) -> ShotPattern*;

  auto stage_objects() -> StgStageScriptObjectManager& {
    return static_cast<StgStageScriptObjectManager&>(object_table());
  }

 public:
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto SetStgFrame(int left, int top, int right, int bottom, int first, int last, int camera) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjShot_Create(int type, int owner) -> int;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto CreateShotOC1(int id, double x, double y, double angle, int image, int delay) -> int;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetItemIdInCircleA1(int x, int y, int radius) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetItemIdInCircleA2(int x, int y, int radius, int type)
    -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto GetPlayerItemScope() -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto IsIntersected_Obj_Obj_All(int first, int second) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCol_GetListOfIntersectedShotID(int id, int owner) -> ScriptValue;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjCrLaser_AddNode(int id, double x, double y, double angle, std::int64_t color) -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjCrLaser_AddNode(int id, double x, double y, double angle, std::int64_t color, double width) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodeAngle(int id, std::int64_t handle) -> double;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodeColor(int id, std::int64_t handle) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodeColorHex(int id, std::int64_t handle)
    -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodePointer(int id, int index) -> std::int64_t;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_GetNodeWidthScale(int id, std::int64_t handle) -> double;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjCrLaser_SetNode(int id, std::int64_t handle, double x, double y, double angle, std::int64_t color)
    -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto
    ObjCrLaser_SetNode(int id, std::int64_t handle, double x, double y, double angle, std::int64_t color, double width)
      -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjCrLaser_SetNodeAngle(int id, std::int64_t handle, double angle)
    -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjCrLaser_SetNodeColor(int id, std::int64_t handle, std::int64_t color) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemyBossScene_EndSpell(int id) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_AddLifeEx(int id, double amount) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_GetIntersectionCircleListToPlayer(int id) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_GetIntersectionCircleListToShot(int id) -> ScriptValue;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjEnemy_SetDeleteFrame(int id, int frame) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjItem_Collect(int id) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjItem_GetIntersectionEnable(int id) -> bool;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjItem_SetIntersectionRadius(int id, double radius) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjItem_SetPositionRounding(int id, bool enable) -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjMove_AddPatternC1(int id, int frame, double x, double y, double angle) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternC2(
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
  ) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternC3(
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
  ) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjMove_AddPatternC4(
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
  ) -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjMove_AddPatternD1(int id, int frame, double x, double y, double speed) -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjMove_AddPatternD3(int id, int frame, double x, double y, double weight, double limit) -> void;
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
  [[= script::ScriptFn{
    .dialects = zl_mask
  }]] auto DeleteShotInRegularPolygon(int type, int to, int x, int y, int radius, int edges, double angle)
    -> std::int64_t;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto GetAllLaserID(int target) -> ScriptValue;
  [[= script::ScriptFn{
    .dialects = zl_mask
  }]] auto GetShotIdInRegularPolygonA1(int x, int y, int radius, int edges, double angle) -> ScriptValue;
  [[= script::ScriptFn{
    .dialects = zl_mask
  }]] auto GetShotIdInRegularPolygonA2(int x, int y, int radius, int edges, double angle, int target) -> ScriptValue;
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
  auto move_write(int id, std::array<double, 2> coords) -> void {
    if (obj_manager_ == nullptr) return;
    auto [x, y]       = coords;
    auto&      world  = stage_objects();
    auto const slot   = world.resolve_slot(static_cast<unsigned>(id));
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
  auto plan_motion(Pattern input) -> void {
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
    motion->add_pattern(delay, pattern);
  }

  template<class Action, class View = ShotViewType>
  auto shot_call(int id, Action action) -> void {
    if (obj_manager_ == nullptr) return;
    View shot(stage_objects(), id);
    if (shot.valid()) action(shot);
  }

  template<class Getter, class View = ShotViewType>
  auto shot_read(VirtualMachine& vm, int id, Getter get) -> ScriptValue {
    bool const typed = vm.get_engine()->dialect_profile().semantics.typed_int64;
    if (!obj_manager_) return typed ? create_real_value(0) : ScriptValue{};
    View shot(stage_objects(), id);
    if (!shot.valid()) return typed ? create_real_value(0) : ScriptValue{};
    auto const result = get(shot);
    return create_real_value(typed ? static_cast<double>(result) : static_cast<double>(number<int>(result)));
  }

  static auto create_normal_shot(StgStageScript* script, double const* args) -> int;

  struct ItemRequest {
    bool                    custom{};
    int                     type{};
    double                  x{}, y{};
    std::int64_t            score{};
    std::optional<Position> target{};
  };

  auto create_item(ItemRequest request) -> int;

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

  [[nodiscard]] auto valid_priority(int priority) -> bool;

  auto Func_SetItemRenderPriorityI(int pri) -> void;

  auto Func_SetShotRenderPriorityI(int pri) -> void;

  auto Func_GetStgFrameRenderPriorityMinI() -> int;

  auto Func_GetStgFrameRenderPriorityMaxI() -> int;

  auto Func_GetItemRenderPriorityI() -> int;

  auto Func_GetShotRenderPriorityI() -> int;

  auto Func_GetPlayerRenderPriorityI() -> ScriptValue;

  auto Func_GetCameraFocusPermitPriorityI() -> int;

  auto Func_CloseStgScene() -> void;

  auto Func_GetReplayFps() -> double;

  auto Func_GetPlayerObjectID() -> int;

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

  auto Func_SetForbidPlayerShot(bool forbidden) -> void;

  auto Func_SetForbidPlayerSpell(bool forbidden) -> void;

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
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetTransformAngularVelocity(int id, double value)
    -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetTransformAngularAcceleration(int id, double value)
    -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetTransformAngularMaxVelocity(int id, double value)
    -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_SetChildMotionEnable(int id, bool enable) -> void;
  [[= script::ScriptFn{.dialects = zl_mask}]] auto ObjMoveParent_ResetTransformation(int id) -> void;
  [[= script::ScriptFn{
    .dialects = zl_mask
  }]] auto ObjMoveParent_SetPositionOffsetCircle(int id, double angle, double radius) -> void;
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

  [[= script::ScriptFn{.dialects = sx_mask, .leaf = true}]] auto SetEnemyAutoDeleteClip(int l, int t, int r, int b)
    -> void;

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

  [[= script::ScriptFn{.dialects = sx_mask}]] auto SetShotDeleteEventEnable(int type, bool enable) -> void;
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
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetBasePointOffset(int id, double x, double y)
    -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjPatternShot_SetBasePointOffsetCircle(int id, double angle, double radius) -> void;
  [[= script::ScriptFn{.dialects = sx_mask}]] auto ObjPatternShot_SetLaserParameter(int id, int width, int length)
    -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjPatternShot_AddTransform(int id, int act, double first, std::span<ScriptValue const> args) -> void;
  [[= script::ScriptFn{
    .dialects = sx_mask
  }]] auto ObjPatternShot_SetTransform(int id, int slot, int act, double first, std::span<ScriptValue const> args)
    -> void;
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

  auto Func_GetPlayerState() -> int;

  auto Func_GetPlayerSpeed() -> std::vector<double>;

  auto Func_GetPlayerClip() -> std::vector<double>;

  auto Func_GetPlayerLife() -> double;

  auto Func_GetPlayerSpell() -> double;

  auto Func_GetPlayerPower() -> double;

  auto Func_GetPlayerInvincibilityFrame() -> int;

  auto Func_GetPlayerDownStateFrame() -> int;

  auto Func_GetPlayerRebirthFrame() -> int;

  auto Func_GetAngleToPlayer(int id) -> double;

  auto Func_IsPermitPlayerShot() -> bool;

  auto Func_IsPermitPlayerSpell() -> bool;

  auto Func_IsPlayerLastSpellWait() -> bool;

  auto Func_IsPlayerSpellActive() -> bool;

  auto Func_GetPlayerScriptID() -> std::int64_t;

  auto Func_GetEnemyBossSceneObjectID() -> int;

  auto typed_stage() const -> bool;
  auto early_ph3sx_patterns() const -> bool;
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

  auto Func_DeleteShotAll(DeleteShotAllArgs params) -> ScriptValue;

  struct DeleteShotInCircleArgs {
    using Signature = Parameters<int, int, int, int, double>;
    int    type_del{};
    int    type_to{};
    int    pos_x{};
    int    pos_y{};
    double radius{};
  };

  auto Func_DeleteShotInCircle(DeleteShotInCircleArgs params) -> ScriptValue;

  struct CreateShotA1Args {
    using Signature = Parameters<double, double, double, double, double, double>;
    double x{};
    double y{};
    double speed{};
    double angle{};
    double shot{};
    double delay{};
  };

  auto Func_CreateShotA1(CreateShotA1Args params) -> int;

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

  auto Func_CreateShotA2(CreateShotA2Args params) -> int;

  struct CreateShotOA1Args {
    using Signature = Parameters<int, double, double, int, int>;
    int    t_id{};
    double speed{};
    double angle{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateShotOA1(CreateShotOA1Args params) -> int;

  struct CreateShotB1Args {
    using Signature = Parameters<double, double, double, double, int, int>;
    double pos_x{};
    double pos_y{};
    double speed_x{};
    double speed_y{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateShotB1(CreateShotB1Args params) -> int;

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

  auto Func_CreateShotB2(CreateShotB2Args params) -> int;

  struct CreateShotOB1Args {
    using Signature = Parameters<int, double, double, int, int>;
    int    t_id{};
    double speed_x{};
    double speed_y{};
    int    id_shot{};
    int    delay{};
  };

  auto Func_CreateShotOB1(CreateShotOB1Args params) -> int;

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

  auto Func_CreateLooseLaserA1(CreateLooseLaserA1Args params) -> int;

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

  auto Func_CreateStraightLaserA1(CreateStraightLaserA1Args params) -> int;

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

  auto Func_CreateCurveLaserA1(CreateCurveLaserA1Args params) -> int;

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
    int          type{};
    double       x{};
    double       y{};
    std::int64_t score{};
  };

  auto Func_CreateItemA1(CreateItemA1Args params) -> int;

  struct CreateItemA2Args {
    using Signature = Parameters<int, double, double, double, double, std::int64_t>;
    int          type{};
    double       x{};
    double       y{};
    double       tx{};
    double       ty{};
    std::int64_t score{};
  };

  auto Func_CreateItemA2(CreateItemA2Args params) -> int;

  struct CreateItemU1Args {
    using Signature = Parameters<int, double, double, std::int64_t>;
    int          type{};
    double       x{};
    double       y{};
    std::int64_t score{};
  };

  auto Func_CreateItemU1(CreateItemU1Args params) -> int;

  struct CreateItemU2Args {
    using Signature = Parameters<int, double, double, double, double, std::int64_t>;
    int          type{};
    double       x{};
    double       y{};
    double       tx{};
    double       ty{};
    std::int64_t score{};
  };

  auto Func_CreateItemU2(CreateItemU2Args params) -> int;

  struct CreateItemScoreArgs {
    using Signature = Parameters<std::int64_t, double, double>;
    std::int64_t input_score{};
    double       x{};
    double       y{};
  };

  auto Func_CreateItemScore(CreateItemScoreArgs params) -> int;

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

  auto Func_SetDefaultBonusItemEnable(bool enabled) -> void;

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

  auto Func_ObjEnemy_Create(int type) -> int;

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

  auto Func_ObjEnemyBossScene_Create() -> int;

  auto Func_ObjEnemyBossScene_Regist(int id) -> void;

  struct ObjEnemyBossScene_AddArgs {
    using Signature = Parameters<int, int, std::string>;
    int         id{};
    int         step{};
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

  auto Func_ObjShot_Create(int type) -> int;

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
    bool register_object{};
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

  [[= script::ScriptFn{.dialects = woo_mask | sx_mask}]] auto ObjShot_SetDamageReductionRate(int id, double rate)
    -> void;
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
    int    id{};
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
    bool enabled{};
  };

  auto Func_ObjStLaser_SetSource(ObjStLaser_SetSourceArgs params) -> void;

  struct ObjCrLaser_SetTipDecrementArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double dec{};
  };

  auto Func_ObjCrLaser_SetTipDecrement(ObjCrLaser_SetTipDecrementArgs params) -> void;

  auto Func_ObjItem_Create(int kind) -> int;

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
  friend auto register_stg_stagesystem_constants(StgStageSystemScript&) -> void;

 public:
  explicit StgStageSystemScript(StgStageController* stage_controller);
};

class StgStageItemScript: public StgStageScript {
  friend auto register_stg_stageitem_constants(StgStageItemScript&) -> void;

 public:
  enum : std::uint16_t {
    EV_GET_ITEM = 1100,
  };

 public:
  explicit StgStageItemScript(StgStageController* stage_controller);
};

class StgStageShotScript: public StgStageScript {
  friend auto register_stg_stageshot_bindings(StgStageShotScript&) -> void;

 public:
 public:
  explicit StgStageShotScript(StgStageController* stage_controller);

  struct SetShotDeleteEventEnableArgs {
    using Signature = Parameters<int, bool>;
    int  type{};
    bool enabled{};
  };

  auto Func_SetShotDeleteEventEnable(SetShotDeleteEventEnableArgs params) -> void;
};

class StgStagePlayerScript: public StgStageScript {
  friend auto register_stg_stageplayer_bindings(StgStagePlayerScript&) -> void;

 public:
  enum : std::uint16_t {
    EV_REQUEST_SPELL = 1000,
    EV_GRAZE,
    EV_HIT,
  };

 public:
  explicit StgStagePlayerScript(StgStageController* stage_controller);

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

  auto Func_GetSpellManageObject() -> int;

  auto Func_ObjSpell_Create() -> int;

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
    bool erase_shot{};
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
  ~StgIntersectionObject()                                               = default;
  StgIntersectionObject()                                                = default;
  StgIntersectionObject(StgIntersectionObject const&)                    = delete;
  StgIntersectionObject(StgIntersectionObject&&)                         = delete;
  auto operator=(StgIntersectionObject const&) -> StgIntersectionObject& = delete;
  auto operator=(StgIntersectionObject&&) -> StgIntersectionObject&      = delete;
  auto dispatch_hit(StgIntersectionTarget* own_target, StgIntersectionTarget* other_target) -> void;
  auto clone_hits(std::shared_ptr<StgIntersectionObject> const& receiver) -> void;
  auto clear_intersection_relative_target() -> void;
  auto add_intersection_relative_target(std::shared_ptr<StgIntersectionTarget> const& target) -> void;

  [[nodiscard]] auto get_intersection_relative_target(int index) -> StgIntersectionTarget* {
    auto* data = boxes_.find_state();
    return data && index >= 0 && std::cmp_less(index, data->targets.size())
           ? data->targets[static_cast<std::size_t>(index)].get()
           : nullptr;
  }

  auto update_intersection_relative_target(double pos_x, double pos_y, double angle) -> void;
  auto regist_intersection_relative_target(StgIntersectionManager* manager) -> void;

  auto get_intersection_relative_target_count() -> int {
    auto* data = boxes_.find_state();
    return data ? static_cast<int>(data->targets.size()) : 0;
  }

  [[nodiscard]] auto as_enemy() noexcept -> StgEnemyObject*;

  [[nodiscard]] auto as_dx_object() noexcept -> DxScriptObjectBase*;

  [[nodiscard]] auto as_shot_contact() noexcept -> ShotContact*;

  [[nodiscard]] auto as_player_spell() noexcept -> StgPlayerSpellObject*;

  auto get_dx_script_object_id() -> int;

 protected:
  StgComponent<StgHitboxes> boxes_;
};

class ContactObserver: public StgIntersectionObject {
 public:
  using Target = StgIntersectionTarget*;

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
  StgIntersectionTarget()                                                = default;
  ~StgIntersectionTarget()                                               = default;
  StgIntersectionTarget(StgIntersectionTarget const&)                    = delete;
  StgIntersectionTarget(StgIntersectionTarget&&)                         = delete;
  auto operator=(StgIntersectionTarget const&) -> StgIntersectionTarget& = delete;
  auto operator=(StgIntersectionTarget&&) -> StgIntersectionTarget&      = delete;

  [[nodiscard]] auto as_player_target() noexcept -> StgIntersectionTarget_Player*;

  auto get_target_type() -> int { return type_target_; }

  auto set_target_type(int type) -> void { type_target_ = type; }

  auto get_shape() -> int { return shape_; }

  auto                         get_object() -> std::shared_ptr<StgIntersectionObject>;
  StgStageScriptObjectManager* world{};
  int                          normal{-1};
  engine::world::Handle        generation{};

  auto set_object(std::weak_ptr<StgIntersectionObject> obj) -> void {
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

  auto get_circle() -> DxCircle& { return circle_; }

  auto set_circle(DxCircle& circle) -> void {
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
  auto get_line() -> DxWidthLine& { return line_; }

  auto set_line(DxWidthLine& line) -> void {
    line_ = line;
    ++revision;
  }

 private:
  DxWidthLine line_;
};

class StgIntersectionManager {
 public:
  bool visualize{};
  int  visualization_priority{79};
  auto draw_visualization() -> void;

 private:
  using Target = std::shared_ptr<StgIntersectionTarget>;
  using Weak   = std::weak_ptr<StgIntersectionObject>;
  using Owner  = collision::OwnerRef;

  struct Slot {
    Weak                                   object;
    std::shared_ptr<StgIntersectionObject> retained;
    bool                                   detached{};
    Target                                 relative;
    std::vector<collision::TargetIndex>    indices;
  };

  std::uint64_t                  collision_tick_{};
  std::vector<Slot>              slots_;
  unsigned                       used_{};
  engine::simd::Plan             fallback_;
  engine::stg::IntersectionSpace space_;

  enum class Phase { scripts, objects, after_objects };
  Phase                                                                     phase_{Phase::scripts};
  std::unordered_map<std::uint64_t, std::shared_ptr<StgIntersectionObject>> manual_shots_;

  static auto key(unsigned id, unsigned generation) noexcept -> std::uint64_t {
    return (static_cast<std::uint64_t>(generation) << 32U) | id;
  }

  auto pin_live(Slot& entry) -> void;
  friend class StgStageScriptObjectManager;
  auto begin_objects() -> void;
  auto end_objects() -> void;
  auto retain_shot(StgStageScriptObjectManager& objects, unsigned id) -> bool;

  auto slot(Weak const& obj, int type, unsigned flags, Target relative = {}) -> Owner {
    if (used_ == slots_.size()) slots_.emplace_back();
    auto& entry    = slots_[used_];
    entry.object   = obj;
    entry.detached = !relative && type == StgIntersectionTarget::TYPE_ENEMY;
    entry.relative = std::move(relative);
    if (phase_ == Phase::objects) pin_live(entry);
    auto  pin   = obj.lock();
    auto* shell = pin ? pin->as_dx_object() : nullptr;
    return {
      shell ? static_cast<unsigned>(shell->get_object_id()) : ~0u,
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
    unsigned          flags;
  };

  std::unordered_map<std::uint64_t, std::vector<EnemyCircle>> enemy_circles_;
  StgShapes                                                   pending_display_, display_;

  auto submit(auto const& shape, Owner owner) -> void {
    // Invalid world shots retain their script id but do not enter either collision index.
    if (owner.kind == collision::OwnerKind::world_shot && owner.id == ~0u) return;
    if constexpr (std::same_as<std::remove_cvref_t<decltype(shape)>, collision::Circle>) {
      if (visualize) pending_display_.circles.push_back(shape);
      if (owner.target_type == collision::TargetType::enemy && owner.id != ~0u)
        enemy_circles_[key(owner.id, owner.generation)].push_back({shape, owner.flags});
    } else if (visualize) pending_display_.lines.push_back(shape);
    // Queries during script work also see one-frame absolute hitboxes.
    if (
      phase_ == Phase::scripts
      && owner.id != ~0u
      && (owner.kind == collision::OwnerKind::world_shot || !slots_[owner.slot].relative)
    ) {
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
  auto run_frame_step() -> void;
  auto add_target(Target const& target) -> void;

  auto append_manual(unsigned id, unsigned generation, StgShapes& out) const -> void {
    auto it = manual_shapes_.find(key(id, generation));
    if (it == manual_shapes_.end()) return;
    out.circles.append_range(it->second.circles);
    for (auto const& line: it->second.lines) out.lines.push_back(line);
  }

  auto add_target(collision::Circle c, Owner owner) -> void { submit(c, owner); }

  auto add_target(collision::Segment const& l, Owner owner) -> void { submit(l, owner); }

  auto add_target(auto const& shape, Weak const& obj, int type, unsigned flags) -> void {
    add_target(shape, slot(obj, type, flags));
  }

  auto add_enemy_target_to_shot(collision::Circle c, Weak const& obj) -> void;
  auto add_enemy_target_to_player(collision::Circle c, Weak const& obj) -> void;

  [[nodiscard]] auto collision_tick() const noexcept -> std::uint64_t { return collision_tick_; }

  auto get_all_enemy_target_point(bool positions = true) -> std::vector<engine::stg::IntersectionPoint> const*;
  std::vector<engine::stg::IntersectionPoint> enabled_points;

  auto visible(collision::Circle c) const { return space_.visible(c); }

  static auto has_intersection(StgShapes const& a, StgShapes const& b) -> bool;
};
class StgEnemyObject;
class StgEnemyBossSceneObject;

class StgEnemyManager {
 public:
  explicit StgEnemyManager(StgStageController* stage_controller);
  ~StgEnemyManager();
  StgEnemyManager(StgEnemyManager const&)                    = delete;
  StgEnemyManager(StgEnemyManager&&)                         = delete;
  auto operator=(StgEnemyManager const&) -> StgEnemyManager& = delete;
  auto operator=(StgEnemyManager&&) -> StgEnemyManager&      = delete;
  auto run_frame_step() -> void;
  auto regist_intersection_target() -> void;

  std::array<double, 4> delete_clip{-64., -64., 64., 64.};

  auto add_enemy(std::shared_ptr<StgEnemyObject> obj) -> void { roster_.entries.push_back(std::move(obj)); }

  auto get_enemy_count() -> int { return static_cast<int>(roster_.entries.size()); }

  auto set_boss_scene_object(std::shared_ptr<StgEnemyBossSceneObject> obj) -> bool;
  auto get_boss_scene_object() -> std::shared_ptr<StgEnemyBossSceneObject>;

  auto& get_enemy_list() { return roster_.entries; }

 private:
  StgStageController*                                       stage_controller_{};
  engine::stg::EnemyRoster<std::shared_ptr<StgEnemyObject>> roster_;
  std::shared_ptr<StgEnemyBossSceneObject>                  obj_boss_scene_;
};

class StgEnemyObject: public DxScriptPrimitiveObject2D, public StgMoveObject, public StgIntersectionObject {
 public:
  std::optional<int> delete_frame;
  bool               auto_delete{}, fetch_position{true};
  explicit StgEnemyObject(StgStageController* stage_controller);
  ~StgEnemyObject();
  StgEnemyObject(StgEnemyObject const&)                    = delete;
  StgEnemyObject(StgEnemyObject&&)                         = delete;
  auto operator=(StgEnemyObject const&) -> StgEnemyObject& = delete;
  auto operator=(StgEnemyObject&&) -> StgEnemyObject&      = delete;
  auto simulate() -> void;
  auto activate_now() -> void;
  auto handle_intersection(StgIntersectionTarget* own_target, StgIntersectionTarget* other_target) -> void;

  auto copy_enemy(StgEnemyObject const& source) -> void {
    core_          = source.core_;
    delete_frame   = source.delete_frame;
    auto_delete    = source.auto_delete;
    fetch_position = source.fetch_position;
  }

  auto clear_enemy_object() -> void { clear_intersection_relative_target(); }

  auto regist_intersection_target() -> void;

  auto get_own_object() -> std::shared_ptr<StgEnemyObject>;

 private:
  friend class StgIntersectionManager;
  std::uint64_t contact_tick_{};
  unsigned      contact_generation_{};
  double        contact_radius_{};

 public:
  [[nodiscard]] auto preview_enemy(ecs::PoseKey key, std::uint64_t collision_tick) -> ecs::MotionSnapshot {
    auto const radius =
      collision_tick && contact_tick_ == collision_tick && contact_generation_ == key.object.generation
        ? contact_radius_
        : 0.;
    ecs::Point const    origin{get_position_x(), get_position_y()};
    ecs::MotionSnapshot pose{
      .key = key, .from = origin, .to = origin, .radius = radius, .role = ecs::TrackRole::enemy, .lethal = radius > 0.
    };
    if (process_movement && !moving_from_parent && (!delete_frame || *delete_frame > 0)) {
      pose.parent = parent_id;
      if (auto const next = preview({}, &pose)) {
        pose.to = {next->x, next->y};
        return pose;
      }
    }
    pose.freeze();
    return pose;
  }

  auto get_life() -> double { return core_.life; }

  auto set_life(double life) -> void {
    core_.life = life;
    if (core_.direct_rates) core_.previous_life = life;
  }

  auto increase_life(double inc) -> void { core_.add_life(inc); }

  auto adjust_life(double amount) -> void {
    amount              = ranges::max(amount, core_.frame_damage - core_.maximum_damage);
    core_.frame_damage -= amount;
    core_.add_life(amount);
  }

  struct DamageRates {
    double shot{}, spell{};
  };

  auto set_damage_rate(DamageRates rates) -> void {
    auto [rate_shot, rate_spell] = rates;
    core_.rate_damage_shot       = rate_shot;
    core_.rate_damage_spell      = rate_spell;
  }

  auto set_shot_data_rate(int id, double rate) -> void { core_.shot_rates[id] = rate; }

  auto set_maximum_damage(double damage) -> void { core_.maximum_damage = damage; }

  auto maximum_damage() const -> double { return core_.maximum_damage; }

  auto previous_damage() const -> double { return core_.previous_damage; }

  auto get_shot_damage_rate() -> double { return core_.rate_damage_shot; }

  auto get_spell_damage_rate() -> double { return core_.rate_damage_spell; }

  auto get_intersected_player_shot_count() -> int { return core_.intersected_player_shot_count; }

 protected:
  auto                   stage_move() -> void;
  auto                   stage_add_relative_intersection() -> void;
  StgStageController*    stage_controller_{};
  engine::stg::EnemyCore core_;
};

class StgEnemyBossObject: public StgEnemyObject {
 public:
  explicit StgEnemyBossObject(StgStageController* stage_controller);
  ~StgEnemyBossObject();
  StgEnemyBossObject(StgEnemyBossObject const&)                    = delete;
  StgEnemyBossObject(StgEnemyBossObject&&)                         = delete;
  auto operator=(StgEnemyBossObject const&) -> StgEnemyBossObject& = delete;
  auto operator=(StgEnemyBossObject&&) -> StgEnemyBossObject&      = delete;

 private:
  int time_spell_card_{};
};

class StgEnemyBossSceneData: public engine::stg::BossStepData {
 public:
  bool require_all_down{true};
  StgEnemyBossSceneData() = default;

  auto get_path() -> std::string { return path; }

  auto set_path(std::string next) -> void { path = std::move(next); }

  auto get_script_id() -> std::int64_t { return script_id; }

  auto set_script_id(std::int64_t id) -> void { script_id = id; }

  auto get_life_list() -> std::vector<double>& { return max_life; }

  auto set_life_list(std::vector<double> list) -> void { max_life = std::move(list); }

  auto get_enemy_object_list() -> std::vector<std::shared_ptr<StgEnemyBossObject>>& { return list_enemy_object_; }

  auto set_enemy_object_list(std::vector<std::shared_ptr<StgEnemyBossObject>> list) -> void {
    list_enemy_object_ = std::move(list);
  }

  auto get_enemy_boss_id_in_create() -> int;

  auto is_ready_next() -> bool { return ready; }

  auto set_ready_next() -> void { ready = true; }

  auto get_current_spell_score() -> std::int64_t { return current_score(); }

  auto get_spell_score() -> std::int64_t { return score; }

  auto set_spell_score(std::int64_t next) -> void { score = next; }

  auto get_spell_timer() -> int { return timer; }

  auto set_spell_timer(int next) -> void { timer = next; }

  auto get_original_spell_timer() -> int { return original_timer; }

  auto set_original_spell_timer(int frames) -> void { set_timer(frames); }

  auto is_spell_card() -> bool { return is_spell; }

  auto set_spell_card(bool b) -> void { is_spell = b; }

  auto is_final_spell() -> bool { return is_last_spell; }

  auto set_last_spell(bool b) -> void { is_last_spell = b; }

  auto is_durable() -> bool { return is_durable_spell; }

  auto set_durable(bool b) -> void { is_durable_spell = b; }

  auto add_player_shoot_down_count() -> void { misses++; }

  auto get_player_shoot_down_count() -> int { return misses; }

  auto add_player_spell_count() -> void { spells++; }

  auto get_player_spell_count() -> int { return spells; }

 private:
  std::vector<std::shared_ptr<StgEnemyBossObject>> list_enemy_object_;
  std::size_t                                      count_create_{};
};

class StgEnemyBossSceneObject: public DxScriptObjectBase {
 public:
  bool                     unload_cache{};
  std::vector<std::string> loaded_paths;
  explicit StgEnemyBossSceneObject(StgStageController* stage_controller);
  auto simulate() -> void;
  auto activate_now() -> void;

  auto add_data(int step, std::unique_ptr<StgEnemyBossSceneData> data) -> void;

  [[nodiscard]] auto get_active_data() const noexcept -> StgEnemyBossSceneData* { return scene_.active; }

  auto load_all_script_in_thread() -> void;

  auto get_remain_step_count() -> int { return scene_.remaining(); }

  auto get_active_step_life_count() -> int { return scene_.count(); }

  auto get_active_step_total_max_life() -> double { return scene_.maximum(); }

  auto get_active_step_total_life() -> double {
    return scene_.total([&] { return active_life(); });
  }

  auto get_active_step_life(int index) -> double {
    return scene_.life(index, [&] { return active_life(); });
  }

  auto get_active_step_life_rate_list() -> std::vector<double> { return scene_.rates(); }

  auto get_data_step() -> int { return scene_.step; }

  auto get_data_index() -> int { return scene_.index; }

  auto add_player_shoot_down_count() -> void {
    if (scene_.active != nullptr) scene_.active->add_player_shoot_down_count();
  }

  auto add_player_spell_count() -> void {
    if (scene_.active != nullptr) scene_.active->add_player_spell_count();
  }

 private:
  auto                                               stage_next_step() -> bool;
  StgStageController*                                stage_controller_{};
  engine::stg::BossSceneState<StgEnemyBossSceneData> scene_;

  auto active_life() -> double {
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
  auto               live() const -> bool;
  auto               accept_hit(std::uint64_t enemy, bool commit = true) -> bool;
  auto               retire(bool preserve_graze = false) -> void;
  auto               get_object_id() -> int;
  auto               is_valid_graze() -> bool;
  auto               get_position_x() -> double;
  auto               get_position_y() -> double;
  auto               get_damage() -> double;
  [[nodiscard]] auto get_damage_reduction_rate() const -> double;
  auto               get_shot_data_id() const -> int;
  auto               is_spell_factor() -> bool;
  auto               is_erase_shot() -> bool;
  auto               handle_intersection(StgIntersectionTarget* own, StgIntersectionTarget* other) -> void;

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

  auto mark(int priority) noexcept -> void {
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

// ph3sx visits a whole owner queue in blend order, preserving registration
// order even when a texture is used again after a different one.
class OrderedSprites {
  struct Material {
    dx::Image                    target;
    dx::Effect                   effect;
    QuadBatchBuilder::Parameters parameters{};
    bool                         vertex{};
  };

  struct Run {
    Texture const* texture{};
    std::size_t    first{};
    std::size_t    material{};
  };

  struct Layer {
    QuadBatchBuilder      batch{.vertices = {}, .extended = true};
    std::vector<Run>      runs;
    std::vector<Material> materials;
  };

  std::array<Layer, DirectGraphics::MODE_BLEND_ALPHA_INV + 1> layers_{};

 public:
  auto select(int mode, Texture const& texture, dx::Image const& target = {}, dx::Effect const& effect = {})
    -> QuadBatchBuilder*;
  auto submit(bool item) -> void;
};

class StgShotManager {
 public:
  bool                         early_sx{};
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
  explicit StgShotManager(StgStageController* stage_controller);
  auto run_frame_step() -> void;
  auto render_frame(int target_priority) -> void;
  auto regist_intersection_target() -> void;
  auto add_shot(ShotView obj) -> void;

  auto get_player_shot_data_list() -> StgShotDataList* { return list_player_shot_data_.get(); }

  auto get_enemy_shot_data_list() -> StgShotDataList* { return list_enemy_shot_data_.get(); }

  auto load_player_shot_data(std::string const& path, bool reload = false) -> bool;
  auto load_enemy_shot_data(std::string const& path, bool reload = false) -> bool;
  auto get_shot_auto_delete_clip_rect() -> RECT;

  struct AreaRequest {
    int    type{}, action{}, owner{}, cx{}, cy{};
    double radius{};
    bool   unbounded{}, count{};
  };

  auto delete_in_circle(AreaRequest request) -> std::int64_t;
  auto shot_ids(int owner, bool lasers = false) -> std::vector<int>;
  auto get_shot_id_in_circle(int owner_filter, int cx, int cy, int radius) -> std::vector<int>;
  auto get_shot_count(int owner_filter) -> int;

  static constexpr int shot_max{10000};

  auto get_shot_count_all() -> int { return static_cast<int>(list_obj_.size()); }

  int                delay_blend = DirectGraphics::MODE_BLEND_NONE;
  [[nodiscard]] auto visible_priorities() const -> RenderPriorities;
  auto               set_delete_event_enable_by_type(int type, bool enabled) -> void;
  auto               is_delete_event_enable(int bit) -> bool;

  auto events_enabled() const -> bool { return list_delete_event_enable_.any(); }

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
  std::array<OrderedSprites, 2>    queues_;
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

  auto get_texture_count() -> int { return static_cast<int>(list_texture_.size()); }

  auto get_texture(int index) -> std::shared_ptr<Texture> const& {
    static std::shared_ptr<Texture> const empty;
    return index >= 0 && std::cmp_less(index, list_texture_.size()) ? list_texture_[static_cast<std::size_t>(index)]
                                                                    : empty;
  }

  auto get_renderer(RendererKey key) -> StgShotRenderer* {
    auto const index = key.texture;
    auto*      list  = get_renderer_list(key.blend);
    return list && index >= 0 && std::cmp_less(index, list->size()) ? (*list)[static_cast<std::size_t>(index)].get()
                                                                    : nullptr;
  }

  auto get_renderer_list(int type_render) -> std::vector<std::unique_ptr<StgShotRenderer>>* {
    return type_render >= 0 && type_render < RENDER_TYPE_COUNT ? &list_renderer_[static_cast<std::size_t>(type_render)]
                                                               : nullptr;
  }

  auto get_data(int id) const noexcept -> StgShotData* {
    return id < 0 ? nullptr : list_data_[static_cast<std::size_t>(id)].get();
  }

  auto add_shot_data_list(std::string const& path, bool reload) -> bool;

 private:
  engine::stg::ShotDataTable                                 table_;
  std::set<std::string>                                      list_read_path_;
  std::vector<std::shared_ptr<Texture>>                      list_texture_;
  std::vector<std::vector<std::unique_ptr<StgShotRenderer>>> list_renderer_;
  engine::stg::DataIndex<std::unique_ptr<StgShotData>>       list_data_;
};

class StgShotData {
 public:
  auto const& entry() const { return *entry_; }

  StgShotData(StgShotDataList* owner, std::shared_ptr<engine::stg::ShotDataEntry const> entry):
    list_shot_data_(owner), entry_(std::move(entry)) {}

  auto get_texture_index() -> int { return entry_->texture_index; }

  auto get_render_type() -> int { return entry_->render_blend; }

  auto get_delay_render_type() -> int { return entry_->delay_render_blend; }

  auto get_rect(int frame) -> RECT {
    auto r = entry_->rect_at(frame);
    return {r.left, r.top, r.right, r.bottom};
  }

  auto get_delay_rect() -> RECT {
    auto r = entry_->delay_rect;
    return {r.left, r.top, r.right, r.bottom};
  }

  auto get_alpha() -> int { return entry_->alpha; }

  auto get_delay_color() -> D3DCOLOR { return entry_->delay_color; }

  auto get_intersection_circle_list() { return &entry_->collisions; }

  auto get_angular_velocity_min() -> double { return entry_->angular_velocity_rand_min; }

  auto get_angular_velocity_max() -> double { return entry_->angular_velocity_rand_max; }

  auto is_fixed_angle() -> bool { return entry_->fixed_angle; }

  auto get_texture() -> std::shared_ptr<Texture> const&;
  auto get_renderer() -> StgShotRenderer*;
  auto get_renderer(int type) -> StgShotRenderer*;
  auto get_renderer_from_graphics_blend_type(int blend_type) -> StgShotRenderer*;

 private:
  StgShotDataList*                                  list_shot_data_{};
  std::shared_ptr<engine::stg::ShotDataEntry const> entry_;
};

class StgShotRenderer: public RenderBatch {
 public:
  engine::stg::QuadBatchBuilder batch;

  auto get_vertex_count() -> int { return static_cast<int>(batch.vertices.size()); }

  auto render_frame() -> void;
};

inline StgShotDataList::StgShotDataList() { list_renderer_.resize(RENDER_TYPE_COUNT); }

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

  auto               history() -> engine::world::CurveHistory&;
  auto               convert_beam(int bit, bool player_hit = false) -> void;
  [[nodiscard]] auto removal_weight() const -> std::int64_t;
  using Columns = engine::world::ShotColumns<math::Vec3, std::shared_ptr<Shader>>;
  StgStageScriptObjectManager* objects{};
  StgStageController*          stage_controller{};
  int                          object_id{};
  unsigned                     row;
  Columns&                     data;
  ShotView(StgStageScriptObjectManager& manager, int id);

  auto operator->() { return this; }

  auto valid() const -> bool;
  auto is_deleted() const -> bool;
  auto is_active() const -> bool;

  auto get_object_id() const -> int { return object_id; }

  auto get_render_priority_i() -> int;
  auto motion() -> MotionState*;

  auto get_position_x() -> double { return motion()->get_position_x(); }

  auto get_position_y() -> double { return motion()->get_position_y(); }

  auto get_direction_angle() -> double { return motion()->get_direction_angle(); }

  auto set_x_value(double x) -> void {
    motion()->set_position_x(x);
    if (form() == Beam::loose) data.lasers.tail_x[slot()] = x;
  }

  auto set_y_value(double y) -> void {
    motion()->set_position_y(y);
    if (form() == Beam::loose) data.lasers.tail_y[slot()] = y;
  }

  auto register_target() -> collision::OwnerRef;
  auto regist_intersection_target(bool extended) -> void;
  auto render_on_shot_manager(engine::math::Mat4& mat, bool subpixel, bool snap, OrderedSprites* queue) -> void;
  auto handle_intersection(StgIntersectionTarget* own_target, StgIntersectionTarget* other_target) -> void;
  auto get_intersection_target_list(StgShapes& out, bool extended) -> void;
  auto set_shot_data_id(int id) -> void;
  auto add_shot(int frame, int id, int radius, int angle) -> void;

  auto start_fade_delete() -> void {
    if (data.fade[row] < 0) data.fade[row] = ShotView::FRAME_FADEDELETE;
  }

  auto convert_to_item() -> void;
  auto delete_immediate(bool player_hit = false) -> void;
  auto check_end(bool clock) -> void;
  auto run_frame_step() -> void;
  auto player_delete_event(int other) -> void;
  auto stage_send_delete_event(int bit, std::optional<POINT> snapshot = {}) -> void;
  auto stage_get_shot_data() -> StgShotData*;
  auto stage_add_reserved_shot_work() -> void;

  auto get_owner_type() const -> int { return data.side[row]; }

  auto set_owner_type(int v) -> void { data.side[row] = v; }

  auto get_delay() const -> int { return data.delay[row]; }

  auto set_delay(int v) -> void { data.delay[row] = v; }

  auto get_source_blend_type() const -> int { return data.source_blend[row]; }

  auto set_source_blend_type(int v) -> void { data.source_blend[row] = v; }

  auto get_life() const -> double { return data.life[row]; }

  auto resistant() const -> bool { return data.rules[row].resist; }

  auto set_life(double v) -> void { data.life[row] = v; }

  auto get_damage() const -> double { return data.damage[row]; }

  auto set_damage(double v) -> void { data.damage[row] = v; }

  auto get_shot_data_id() const -> int { return data.image[row]; }

  auto is_erase_shot() const -> bool { return data.rules[row].erase; }

  auto set_erase_shot(bool v) -> void { data.rules[row].erase = v; }

  auto is_spell_factor() const -> bool { return data.rules[row].spell; }

  auto set_spell_factor(bool v) -> void { data.rules[row].spell = v; }

  auto is_auto_delete() const -> bool { return data.rules[row].clip; }

  auto set_automatic_deletion(bool v) -> void { data.rules[row].clip = v; }

  auto set_user_intersection_mode(bool v) -> void { data.rules[row].custom = v; }

  auto set_intersection_enable(bool v) -> void { data.rules[row].collision = v; }

  auto set_item_change_enable(bool v) -> void { data.rules[row].convert = v; }

  auto set_auto_delete_frame(int n) -> void { data.expiry[row] = n; }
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

  explicit StgItemManager(StgStageController* stage_controller);
  auto run_frame_step() -> void;
  auto render_frame(int target_priority) -> void;
  auto spawn_item(int type, std::int64_t owner = -1, bool active = true) -> int;
  auto add_item(int id) -> void;
  auto grant_bonus(Position point) -> void;

  auto object_table() -> StgStageScriptObjectManager& { return *objects_; }

  [[nodiscard]] auto resolve_preview(ecs::Point player) -> bool;
  auto               advance_single_item(int id) -> void;
  auto               apply_clip(int id) -> void;
  auto               clip_bounds() -> engine::simd::Bounds;

  struct ImageSelection {
    int id{}, image{};
  };

  auto set_image_ref(ImageSelection selection) -> void;

  struct Clip {
    double left{}, top{}, right{}, bottom{};
  };

  std::optional<Clip> clip;
  auto                active_ids() -> std::vector<int>;
  auto                notify_move(int id, bool enable, int reason, double argument = 0.) -> void;

  auto& options(int id) { return collection_.options[id]; }

  auto default_motion(int id) const -> bool {
    auto it = collection_.options.find(id);
    return it == collection_.options.end() || it->second.default_motion;
  }

  auto reset_item(int id) -> void { collection_.options.erase(id); }

  static constexpr int item_max{10000};

  auto get_item_count() -> int { return static_cast<int>(list_obj_.size()); }

  auto get_item_renderer() -> SpriteList2D* { return list_sprite_item_.get(); }

  auto get_digit_renderer() -> SpriteList2D* { return list_sprite_digit_.get(); }

  [[nodiscard]] auto visible_priorities() const -> RenderPriorities;

  auto get_item_data_list() -> StgItemDataList* { return list_item_data_.get(); }

  auto load_item_data(std::string const& path, bool reload = false) -> bool;
  auto collect_items_all() -> void;
  auto collect_items_by_type(int type) -> void;
  auto collect_items_in_circle(DxCircle circle) -> void;
  auto cancel_collect_items() -> void;

  auto is_default_bonus_item_enable() -> bool { return default_bonus_item_enabled_; }

  auto set_default_bonus_item_enable(bool enabled) -> void { default_bonus_item_enabled_ = enabled; }

 private:
  StgStageController*              stage_controller_{};
  std::vector<ecs::MotionSnapshot> icon_motion_, digit_motion_;
  std::unique_ptr<SpriteList2D>    list_sprite_item_;
  std::unique_ptr<SpriteList2D>    list_sprite_digit_;
  std::unique_ptr<StgItemDataList> list_item_data_;

  struct Registration {
    int                   id{};
    engine::world::Handle ticket{};
  };

  std::vector<Registration>    list_obj_;
  StgStageScriptObjectManager* objects_{};
  auto                         collect_pickup(int id) -> void;
  auto                         draw_item(int id, engine::math::Mat4 mat, bool subpixel, bool snap) -> void;
  auto                         draw_user(int id, engine::math::Mat4 mat, bool subpixel, bool snap) -> void;
  engine::stg::Collection      collection_;
  OrderedSprites               queue_;
  bool                         default_bonus_item_enabled_{};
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

  auto get_texture_count() -> int { return static_cast<int>(list_texture_.size()); }

  auto get_texture(int index) -> std::shared_ptr<Texture> const& {
    static std::shared_ptr<Texture> const empty;
    return index >= 0 && std::cmp_less(index, list_texture_.size()) ? list_texture_[static_cast<std::size_t>(index)]
                                                                    : empty;
  }

  auto get_renderer(RendererKey key) -> StgItemRenderer* {
    auto const index = key.texture;
    auto*      list  = get_renderer_list(key.blend);
    return list && index >= 0 && std::cmp_less(index, list->size()) ? (*list)[static_cast<std::size_t>(index)].get()
                                                                    : nullptr;
  }

  auto get_renderer_list(int type_render) -> std::vector<std::unique_ptr<StgItemRenderer>>* {
    return type_render >= 0 && type_render < RENDER_TYPE_COUNT ? &list_renderer_[static_cast<std::size_t>(type_render)]
                                                               : nullptr;
  }

  auto get_data(int id) const noexcept -> StgItemData* {
    return id < 0 ? nullptr : list_data_[static_cast<std::size_t>(id)].get();
  }

  auto add_item_data_list(std::string const& path, bool reload) -> bool;

 private:
  engine::stg::ItemDataTable                                 table_;
  std::set<std::string>                                      list_read_path_;
  std::vector<std::shared_ptr<Texture>>                      list_texture_;
  std::vector<std::vector<std::unique_ptr<StgItemRenderer>>> list_renderer_;
  engine::stg::DataIndex<std::unique_ptr<StgItemData>>       list_data_;
};

class StgItemData {
 public:
  auto const& entry() const { return *entry_; }

  StgItemData(StgItemDataList* owner, std::shared_ptr<engine::stg::ItemDataEntry const> entry):
    list_item_data_(owner), entry_(std::move(entry)) {}

  auto get_texture_index() -> int { return entry_->texture_index; }

  auto get_item_type() -> int { return entry_->type_item; }

  auto get_render_type() -> int { return entry_->render_blend; }

  auto get_rect(int frame) -> RECT {
    auto r = entry_->rect_at(frame);
    return {r.left, r.top, r.right, r.bottom};
  }

  auto get_out() -> RECT {
    auto r = entry_->out_rect;
    return {r.left, r.top, r.right, r.bottom};
  }

  auto get_alpha() -> int { return entry_->alpha; }

  auto get_texture() -> std::shared_ptr<Texture> const&;
  auto get_renderer() -> StgItemRenderer*;
  auto get_renderer(int type) -> StgItemRenderer*;

 private:
  StgItemDataList*                                  list_item_data_{};
  std::shared_ptr<engine::stg::ItemDataEntry const> entry_;
};

class StgItemRenderer: public RenderBatch {
 public:
  engine::stg::QuadBatchBuilder batch;

  auto get_vertex_count() -> int { return static_cast<int>(batch.vertices.size()); }

  auto render_frame() -> void;
};

inline StgItemDataList::StgItemDataList() { list_renderer_.resize(RENDER_TYPE_COUNT); }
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
  StgPlayerObject(StgPlayerObject const&)                    = delete;
  StgPlayerObject(StgPlayerObject&&)                         = delete;
  auto operator=(StgPlayerObject const&) -> StgPlayerObject& = delete;
  auto operator=(StgPlayerObject&&) -> StgPlayerObject&      = delete;

  auto clear_contents() -> void { clear_intersection_relative_target(); }

  auto set_script(std::shared_ptr<StgStagePlayerScript> const& script) -> void { script_ = script; }

  auto simulate() -> void;
  auto apply_movement() -> void;
  auto handle_intersection(StgIntersectionTarget* own_target, StgIntersectionTarget* other_target) -> void;
  auto call_spell() -> void;

  auto get_player_information() -> std::shared_ptr<StgPlayerInformation> { return info_player_; }

  auto set_player_information(std::shared_ptr<StgPlayerInformation> info) -> void { info_player_ = std::move(info); }

  [[nodiscard]] auto get_spell_manage_object() const noexcept -> StgPlayerSpellManageObject* {
    return obj_spell_.get();
  }

  auto get_player_script() const -> std::shared_ptr<StgStagePlayerScript> { return script_.lock(); }

  auto get_own_object() -> std::shared_ptr<StgPlayerObject>;

  auto x_value() -> double { return pos_x_; }

  auto y_value() -> double { return pos_y_; }

  [[nodiscard]] auto preview_radius() noexcept -> double;

  [[nodiscard]] auto preview_player(std::optional<engine::stg::PlayerInput> keys) const noexcept
    -> std::expected<engine::stg::Position, engine::stg::PreviewError> {
    if (parent_id != -1 || moving_from_parent) return std::unexpected(engine::stg::PreviewError::topology);
    return core_.preview({pos_x_, pos_y_}, keys, process_movement);
  }

  auto get_fast_speed() -> double { return core_.fast_speed; }

  auto set_fast_speed(double speed) -> void { core_.fast_speed = speed; }

  auto get_slow_speed() -> double { return core_.slow_speed; }

  auto set_slow_speed(double speed) -> void { core_.slow_speed = speed; }

  auto get_clip() -> RECT {
    auto c = core_.clip;
    return {c.left, c.top, c.right, c.bottom};
  }

  auto set_clip(RECT r) -> void {
    core_.clip = {
      static_cast<int>(r.left), static_cast<int>(r.top), static_cast<int>(r.right), static_cast<int>(r.bottom)
    };
  }

  auto get_state() -> int { return static_cast<int>(core_.state); }

  auto get_down_state_frame() -> int { return core_.down_state_frame; }

  auto set_down_state_frame(int frame) -> void { core_.down_state_frame = frame; }

  auto get_rebirth_frame() -> int { return info_player_->get_rebirth_frame(); }

  auto set_rebirth_frame_max(int frame) -> void { core_.rebirth_max = frame; }

  auto set_rebirth_frame(int frame) -> void { info_player_->set_rebirth_frame(frame); }

  auto set_rebirth_loss_frame(int frame) -> void { core_.rebirth_loss_frame = frame; }

  auto enable_end(bool enabled) -> void { core_.enable_state_end = enabled; }

  auto get_item_intersection_radius() -> double { return core_.item_radius; }

  std::optional<Position> rebirth_position;
  bool                    notify_shootdown{true}, erase_on_contact{true};
  auto                    kill(int id = DxScript::ID_INVALID) -> void;
  auto                    send_graze_event() -> void;

  auto set_invincible_graze(bool enable) -> void { core_.enable_graze_invincible = enable; }

  auto set_item_intersection_radius(double r) -> void { core_.item_radius = r; }

  auto get_life() -> double { return info_player_->get_life(); }

  auto set_life(double life) -> void { info_player_->set_life(life); }

  auto get_spell() -> double { return info_player_->get_spell(); }

  auto set_spell(double spell) -> void { info_player_->set_spell(spell); }

  auto get_power() -> double { return info_player_->get_power(); }

  auto set_power(double power) -> void { info_player_->set_power(power); }

  auto get_invincibility_frame() -> int { return core_.invincibility_frame; }

  auto set_invincibility_frame(int frame) -> void { core_.invincibility_frame = frame; }

  auto get_auto_item_collect_y() -> int { return core_.auto_collect_line; }

  auto set_auto_item_collect_y(int y) -> void { core_.auto_collect_line = y; }

  auto is_permit_shot() -> bool;

  auto set_forbid_shot(bool forbidden) -> void { core_.forbid_shot = forbidden; }

  auto is_permit_spell() -> bool;

  auto set_forbid_spell(bool forbidden) -> void { core_.forbid_spell = forbidden; }

  auto is_wait_last_spell() -> bool;

 protected:
  auto                                        send_hit_event(int id) -> void;
  auto                                        stage_initialize_rebirth() -> void;
  auto                                        stage_move() -> void;
  auto                                        stage_add_intersection() -> void;
  auto                                        stage_is_valid_spell() -> bool;
  StgStageController*                         stage_controller_{};
  std::weak_ptr<StgStagePlayerScript>         script_;
  std::shared_ptr<StgPlayerInformation>       info_player_;
  std::shared_ptr<StgPlayerSpellManageObject> obj_spell_;
  engine::stg::PlayerCore                     core_;
  std::vector<std::shared_ptr<ShotContact>>   list_grazed_shot_;
};

class StgIntersectionTarget_Player: public StgIntersectionTarget_Circle {
 public:
  explicit StgIntersectionTarget_Player(bool graze_hit) {
    player_target_ = true;
    type_target_   = TYPE_PLAYER;
    graze_hit_     = graze_hit;
  }

  auto is_graze_hit() -> bool { return graze_hit_; }

 private:
  bool graze_hit_{};
};

class StgPlayerSpellManageObject: public DxScriptObjectBase {
 public:
  StgPlayerSpellManageObject() { b_visible_ = false; }
};

class StgPlayerSpellObject: public DxScriptPrimitiveObject2D, public StgIntersectionObject {
 public:
  explicit StgPlayerSpellObject(StgStageController* stage_controller);
  auto simulate() -> void;
  auto handle_intersection(StgIntersectionTarget* own_target, StgIntersectionTarget* other_target) -> void;

  auto get_damage() -> double { return damage_; }

  auto set_damage(double damage) -> void { damage_ = damage; }

  auto is_erase_shot() -> bool { return erase_shot_; }

  auto set_erase_shot(bool b) -> void { erase_shot_ = b; }

  auto get_life() -> double { return life_; }

  auto set_life(double life) -> void { life_ = life; }

 protected:
  StgStageController* stage_controller_{};
  double              damage_{};
  bool                erase_shot_{};
  double              life_{};
};
class StgUserExtendSceneScriptManager;

class StgUserExtendScene:
  public engine::stg::ExtensionController<StgSystemController, StgUserExtendSceneScriptManager, stage_event> {
 public:
  using ExtensionController::ExtensionController;
  auto run_frame_step() -> void;
};
class StgUserExtendSceneScript;

class StgUserExtendSceneScriptManager: public StgControlScriptManager {
 public:
  explicit StgUserExtendSceneScriptManager(StgSystemController* controller);
  ~StgUserExtendSceneScriptManager();
  StgUserExtendSceneScriptManager(StgUserExtendSceneScriptManager const&)                    = delete;
  StgUserExtendSceneScriptManager(StgUserExtendSceneScriptManager&&)                         = delete;
  auto operator=(StgUserExtendSceneScriptManager const&) -> StgUserExtendSceneScriptManager& = delete;
  auto operator=(StgUserExtendSceneScriptManager&&) -> StgUserExtendSceneScriptManager&      = delete;
  auto run_frame_step() -> void;
  auto render_frame() -> void;
  auto create_script(int type) -> std::shared_ptr<ManagedScript>;
  auto call_script_finalize_all() -> void;
  auto get_result_value() -> value;
  auto is_real_value(value val) -> bool;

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
  explicit StgUserExtendSceneScript(StgSystemController* controller);
};
class StgPauseSceneScript;

class StgPauseScene: public StgUserExtendScene {
 public:
  explicit StgPauseScene(StgSystemController* controller);
};

class StgPauseSceneScript: public StgUserExtendSceneScript {
  friend auto register_pause_marker(StgPauseSceneScript&) -> void;

 public:
  explicit StgPauseSceneScript(StgSystemController* controller);
};
class StgEndScript;

class StgEndScene: public StgUserExtendScene {
 public:
  explicit StgEndScene(StgSystemController* controller);
};

class StgEndSceneScript: public StgUserExtendSceneScript {
  friend auto register_end_marker(StgEndSceneScript&) -> void;

 public:
  explicit StgEndSceneScript(StgSystemController* controller);
};
class StgReplaySaveScript;

class StgReplaySaveScene: public StgUserExtendScene {
 public:
  explicit StgReplaySaveScene(StgSystemController* controller);
};

class StgReplaySaveScript: public StgUserExtendSceneScript {
  friend auto register_save_marker(StgReplaySaveScript&) -> void;

 public:
  explicit StgReplaySaveScript(StgSystemController* controller);
};

using KeyReplayManager = engine::stg::ReplayKeys<VirtualKeyManager>;
class PseudoSlowInformation;

class StgStageController {
 public:
  explicit StgStageController(StgSystemController* system_controller);
  ~StgStageController();
  StgStageController(StgStageController const&)                    = delete;
  StgStageController(StgStageController&&)                         = delete;
  auto operator=(StgStageController const&) -> StgStageController& = delete;
  auto operator=(StgStageController&&) -> StgStageController&      = delete;
  auto initialize_combat(std::shared_ptr<StgStageInformation> const& info) -> void;
  auto initialize_state(std::shared_ptr<StgStageStartData> const& start_data) -> void;
  auto close_scene() -> void;
  auto run_frame_step() -> void;
  auto render_frame() -> void;
  auto render_to_transition_texture() -> void;

  auto get_main_object_manager() -> std::shared_ptr<StgStageScriptObjectManager> { return object_manager_main_; }

  auto get_script_manager_p() -> StgStageScriptManager* { return script_manager_.get(); }

  auto get_script_manager_r() -> std::shared_ptr<StgStageScriptManager> { return script_manager_; }

  auto get_enemy_manager() -> StgEnemyManager* { return enemy_manager_.get(); }

  auto get_shot_manager() -> StgShotManager* { return shot_manager_.get(); }

  auto get_item_manager() -> StgItemManager* { return item_manager_.get(); }

  auto get_intersection_manager() -> StgIntersectionManager* { return intersection_manager_.get(); }

  auto get_pause_manager() const noexcept -> StgPauseScene* { return pause_manager_.get(); }

  auto               get_main_render_object(int id_object) -> std::shared_ptr<DxScriptObjectBase>;
  auto               get_player_object() -> std::shared_ptr<StgPlayerObject>;
  [[nodiscard]] auto borrow_player() const -> StgPlayerObject*;

  auto get_system_controller() -> StgSystemController* { return system_controller_; }

  [[nodiscard]] auto get_system_information() const noexcept -> StgSystemInformation*;

  [[nodiscard]] auto get_stage_information() const noexcept -> std::shared_ptr<StgStageInformation> const& {
    return info_stage_;
  }

  auto get_key_replay_manager() const noexcept -> KeyReplayManager* { return key_replay_manager_.get(); }

  auto get_slow_information() const noexcept -> PseudoSlowInformation* { return info_slow_.get(); }

  [[nodiscard]] auto frame_limit(int normal) const -> int;

 private:
  auto                                   stage_setup_replay_target_common_data_area(std::int64_t id_script) -> void;
  StgSystemController*                   system_controller_{};
  std::shared_ptr<StgStageInformation>   info_stage_;
  std::unique_ptr<PseudoSlowInformation> info_slow_;
  bool                                   clock_active_{};
  std::unique_ptr<StgPauseScene>         pause_manager_;
  std::unique_ptr<KeyReplayManager>      key_replay_manager_;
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
  auto set_stg_frame_rect(RECT value, bool reset = true) -> void;
};

class PseudoSlowInformation {
 public:
  enum : std::uint8_t {
    OWNER_PLAYER = 0,
    OWNER_ENEMY,
    TARGET_ALL,
  };

 public:
  explicit PseudoSlowInformation(int fps = STANDARD_FPS) noexcept: slow_{fps} {}

  auto get_fps() -> int;
  auto is_valid_frame(int target) -> bool;
  auto advance_to_next() -> void;
  auto add_slow(int fps, int owner, int target) -> void;
  auto remove_slow(int owner, int target) -> void;

 private:
  engine::stg::PseudoSlowInformation slow_;
};

class StgPackageController:
  public engine::stg::PackageController<StgSystemController, StgPackageScriptManager, StgPackageInformation> {
 public:
  using PackageController::PackageController;
  auto initialize_state() -> void;
  auto render_to_transition_texture() -> void;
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
  struct Preparation;
  std::shared_ptr<Preparation>       preparing, hints;
  // A headless order-trace run can replay a single captured stage through the native decoder.
  std::unique_ptr<ReplayInformation> trace_replay;
  auto commit_stage(bool wait, std::string_view key = {}, std::optional<std::string_view> area = {}) -> void;
  auto prime_script(std::string const& path, int kind) -> void;
  using StgSystemRuntime::StgSystemRuntime;

  enum : std::uint8_t { TASK_PRI_WORK = 4, TASK_PRI_RENDER = 4 };

  using StgSystemRuntime::start_stg_scene;
  auto start_scene(std::shared_ptr<ScriptInformation const> info_player, ReplayInformation* info_replay) -> void;
  enum class FrameAction : std::uint8_t { proceed, retry, stop };
  [[nodiscard]] auto run_frame_step() -> FrameAction;
  auto               render_frame() -> void;
  auto               render_script_object() -> void;
  auto               render_script_object(int pri_min, int pri_max, bool main_pass = false) -> void;
  auto               start_stg_scene(std::shared_ptr<StgStageStartData> const& start_data) -> void;
  auto               create_replay_information() -> std::unique_ptr<ReplayInformation>;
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
#if defined(__clang__)
auto binding_metadata(StgControlScript*) -> script::BindingMetadata<script::capture_bindings<StgControlScript>()>;
auto binding_metadata(StgStageScript*) -> script::BindingMetadata<script::capture_bindings<StgStageScript>()>;
auto binding_metadata(StgControlConstantTail*)
  -> script::BindingMetadata<script::capture_constants<StgControlConstantTail>()>;
auto binding_metadata(StgStageConstant*) -> script::BindingMetadata<script::capture_constants<StgStageConstant>()>;
auto binding_metadata(StgStageItemConstant*)
  -> script::BindingMetadata<script::capture_constants<StgStageItemConstant>()>;
auto binding_metadata(StgStagePlayerConstant*)
  -> script::BindingMetadata<script::capture_constants<StgStagePlayerConstant>()>;
#endif
}  // namespace engine::stg::game
