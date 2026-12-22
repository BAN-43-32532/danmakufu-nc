export module dnc.engine.stg.game;
import std;
export import dnc.engine.session.dx;
export import dnc.engine.stg.system;
export import dnc.engine.stg.actors;
export import dnc.engine.stg.shots;
export import dnc.engine.stg.data;
export import dnc.engine.stg.controller;
import dnc.engine.audio.sound;
import dnc.engine.session.vfs_host;
import dnc.engine.core.record;
import dnc.engine.core.utility;
import dnc.engine.sim.ecs;
import dnc.engine.core.jobs;
import dnc.engine.simd;
import dnc.engine.script.vm;
import dnc.engine.script.client;
import dnc.engine.core.math;
import dnc.engine.stg.metadata;
import dnc.engine.session.render_session;
import dnc.engine.session.render_types;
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
  int const size = reader.GetFileSize();
  if (size < 0) return false;
  source.resize(static_cast<std::size_t>(size));
  return size == 0 || reader.Read(source.data(), static_cast<std::size_t>(size)) == static_cast<std::size_t>(size);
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
  EV_USER_COUNT                 = 100000,
  EV_USER                       = 1000000,
  EV_USER_SYSTEM                = 2000000,
  EV_USER_STAGE                 = 3000000,
  EV_USER_PLAYER                = 4000000,
  EV_USER_PACKAGE               = 5000000,
  TYPE_SCRIPT_ALL               = -1,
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
  ITEM_1UP                             = -65536,
  ITEM_1UP_S                           = -65535,
  ITEM_SPELL                           = -65534,
  ITEM_SPELL_S                         = -65533,
  ITEM_POWER                           = -65532,
  ITEM_POWER_S                         = -65531,
  ITEM_POINT                           = -65530,
  ITEM_POINT_S                         = -65529,
  ITEM_USER                            = 0,
  ITEM_MOVE_DOWN                       = 2,
  ITEM_MOVE_TOPLAYER                   = 3,
  OBJ_PLAYER                           = 100,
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
  EV_REQUEST_LIFE                      = 1,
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
};

enum class StgStageSystemConstant : std::uint8_t {
  stg_system_function_marker = 0,
};

enum class StgStageItemConstant : std::uint16_t {
  EV_GET_ITEM            = 1100,
  EV_DELETE_SHOT_TO_ITEM = 19,
  EV_GRAZE               = 1001,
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
  EV_GET_ITEM      = 1100,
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
    return Stage::CreateNormalShot(static_cast<Stage*>(owner), args);
  }
  if (binding == player_x || binding == player_y) {
    auto player = static_cast<Stage*>(owner)->PlayerForLeaf();
    return player == nullptr ? 0. : (binding == player_x ? player->GetX() : player->GetY());
  }
  if (!args || !DxAdapter::has_objects(*script)) return 0.;
  auto       id      = number<int>(args[0]);
  auto&      manager = script->Objects();
  auto const slot    = manager.Resolve(id);
  if (guard && !guard->accept(id, slot, (tag >> 8u) != 0)) return 0.;
  if (binding == deleted) return slot.kind() == engine::world::Kind::vacant;
  if (slot.kind() == engine::world::Kind::sprite) {
    auto  view = manager.Row(slot);
    auto& cols = view.cols;
    auto  i    = view.row;
    switch (binding) {
    case render_x_set: cols.position[i].x = number<float>(args[1]); break;
    case render_y_set: cols.position[i].y = number<float>(args[1]); break;
    case render_z    : return cols.position[i].z;
    case alpha       : view.SetAlpha(number<int>(args[1])); break;
    case scale:
      cols.scale[i] = math::Vec3(number<float>(args[1]), number<float>(args[2]), number<float>(args[3]));
      break;
    case position:
      cols.position[i] = math::Vec3(number<float>(args[1]), number<float>(args[2]), number<float>(args[3]));
      break;
    case priority:
      cols.priority[i] = std::clamp(
        static_cast<double>(number<int>(args[1] + .5)) / (std::max(2, manager.GetRenderBucketCapacity()) - 1), 0., 1.
      );
      break;
    case vertex:
      view.SetVertexPosition(
        number<int>(args[1]), number<float>(args[2]), number<float>(args[3]), number<float>(args[4])
      );
      break;
    default: break;
    }
    return 0.;
  }
  if (slot.body()) {
    auto& items = manager.DrawData(slot);
    auto  i     = slot.row;
    auto& world = static_cast<World&>(manager);
    auto* move  = world.Movement(id, slot);
    if (!move) return 0.;
    switch (binding) {
    case get_x       : return move->GetPositionX();
    case get_y       : return move->GetPositionY();
    case get_speed   : return move->GetSpeed();
    case get_angle   : return move->GetDirectionAngle();
    case set_speed   : move->SetSpeed(args[1]); break;
    case set_angle   : move->SetDirectionAngle(args[1]); break;
    case set_x       :
    case render_x_set: world.SetAxis(*move, slot, false, args[1]); break;
    case set_y       :
    case render_y_set: world.SetAxis(*move, slot, true, args[1]); break;
    case render_z    : return items.z[i];
    case alpha       : manager.BodyAlpha(slot, number<int>(args[1])); break;
    case scale:
      items.scale[i] = math::Vec3(number<float>(args[1]), number<float>(args[2]), number<float>(args[3]));
      break;
    case position:
      world.SetAxis(*move, slot, false, args[1]);
      world.SetAxis(*move, slot, true, args[2]);
      items.z[i] = number<float>(args[3]);
      break;
    case priority:
      items.priority[i] = std::clamp(
        static_cast<double>(number<int>(args[1] + .5)) / (std::max(2, manager.GetRenderBucketCapacity()) - 1), 0., 1.
      );
      break;
    default: break;
    }
    return 0.;
  }
  auto* base = manager.Legacy(id, slot);
  if (!base) return 0.;
  auto* render = base->RenderPart();
  switch (binding) {
  case render_x_set:
    if (render) render->SetX(args[1]);
    break;
  case render_y_set:
    if (render) render->SetY(args[1]);
    break;
  case render_z: return render ? render->RawZ() : 0.;
  case alpha:
    if (render) render->SetAlpha(number<int>(args[1]));
    break;
  case scale:
    if (render) {
      render->SetScaleX(args[1]);
      render->SetScaleY(args[2]);
      render->SetScaleZ(args[3]);
    }
    break;
  case position:
    if (render) {
      render->SetX(args[1]);
      render->SetY(args[2]);
      render->SetZ(args[3]);
    }
    break;
  case priority: {
    int const    pos   = number<int>(args[1] + .5);
    double const level = static_cast<double>(pos) / (std::max(2, manager.GetRenderBucketCapacity()) - 1);
    base->SetRenderPriority(std::clamp(level, 0., 1.));
    break;
  }
  case vertex:
    if (auto* obj = base->PrimPart())
      obj->SetVertexPosition(
        number<int>(args[1]), number<float>(args[2]), number<float>(args[3]), number<float>(args[4])
      );
    break;
  default: {
    auto* move = Stage::cast_motion(base);
    if (!move) return 0.;
    switch (binding) {
    case get_x    : return move->GetPositionX();
    case get_y    : return move->GetPositionY();
    case get_speed: return move->GetSpeed();
    case get_angle: return move->GetDirectionAngle();
    case set_speed: move->SetSpeed(args[1]); break;
    case set_angle: move->SetDirectionAngle(args[1]); break;
    case set_x:
      move->SetPositionX(args[1]);
      if (render) render->SetX(args[1]);
      break;
    case set_y:
      move->SetPositionY(args[1]);
      if (render) render->SetY(args[1]);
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
  std::uint64_t                  candidates{}, batches{}, moved{}, parallel{}, deferred{}, motionFallback{}, passive{};
  std::array<std::uint64_t, 128> slowTypes{};
};

void fail(std::wstring const&);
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

  bool Open() { return file.open(); }

  int GetFileSize() const { return file.size(); }

  std::size_t Read(char* output, std::size_t count) {
    return file.read(std::as_writable_bytes(std::span(output, count)));
  }

  std::string ReadAllString() {
    int n = GetFileSize();
    if (n <= 0) return {};
    std::string result(static_cast<std::size_t>(n), '\0');
    if (Read(result.data(), result.size()) != result.size()) return {};
    return result;
  }
};

struct File {
  std::wstring path;

  bool CreateDirectory() const { return path.empty() || vfs::create_directories(path); }

  static std::vector<std::wstring> GetFilePathList(std::wstring const&);
};

struct ErrorUtility {
  static constexpr int ERROR_OUTOFRANGE_INDEX = 4;

  static std::wstring GetErrorMessage(int) { return L"Invalid index"; }

  static std::wstring GetFileNotFoundErrorMessage(std::wstring const& path) {
    return L"Cannot open file \"" + PathProperty::ReduceModuleDirectory(path) + L"\"";
  }
};

struct DxCircle {
  double x{}, y{}, radius{};

  auto GetX() const { return x; }

  auto GetY() const { return y; }

  auto GetR() const { return radius; }

  void SetX(float v) { x = v; }

  void SetY(float v) { y = v; }

  void SetR(float v) { radius = v; }
};

struct DxWidthLine {
  double x{}, y{}, u{}, v{}, width{};

  auto GetX1() const { return x; }

  auto GetY1() const { return y; }

  auto GetX2() const { return u; }

  auto GetY2() const { return v; }

  auto GetWidth() const { return width; }
};

struct DxMath {
  static bool IsIntersected(DxCircle c, DxWidthLine l) {
    return collision::intersect(
      collision::Circle{
        c.x, c.y, c.radius
    },
      collision::Segment{{l.x, l.y}, {l.u, l.v}, l.width}
    );
  }
};

struct ColorAccess {
  static int GetColorR(D3DCOLOR value) { return static_cast<int>((value >> 16U) & 255U); }

  static int GetColorG(D3DCOLOR value) { return static_cast<int>((value >> 8U) & 255U); }

  static int GetColorB(D3DCOLOR value) { return static_cast<int>(value & 255U); }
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

struct Services: dx::Device {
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
    MODE_BLEND_INV_DESTRGB
  };

  static constexpr auto                                              TARGET_TRANSITION = L"__RENDERTARGET_TRANSITION__";
  simd::Plan                                                         plan{};
  jobs::JobSystem*                                                   jobs{};
  Trace*                                                             trace{};
  Counters*                                                          profile{};
  std::optional<Callback<void(std::wstring const&)>>                 info;
  std::optional<Callback<bool(std::wstring const&, std::uint64_t*)>> mount;
  session::Camera3D                                                  backup3{};
  session::Camera2D                                                  backup2{};
  std::optional<math::Vec2>                                          focus;

  auto& projection() { return services.camera ? *services.camera : backup3; }

  auto& plane() { return services.camera2d ? *services.camera2d : backup2; }

  void reset_plane() { plane().reset({GetScreenWidth(), GetScreenHeight()}, focus); }

  void ClearRenderTarget(RECT r) {
    if (services.graphics) services.graphics->clear_area({r.left, r.top, r.right, r.bottom});
  }

  using Device::ClearRenderTarget;

  void SetVertexFog(bool enabled, D3DCOLOR color, float start, float end) {
    if (services.graphics) services.graphics->set_fog(enabled, color, {start, end});
  }

  void SetViewPort(int x, int y, int width, int height) {
    if (services.graphics) services.graphics->set_viewport({x, y, width, height});
  }

  std::optional<Callback<void(Action)>>                                       action;
  std::optional<Callback<void(int, VirtualKey)>>                              map_key;
  std::optional<Callback<bool(int)>>                                          target_key;
  std::optional<Callback<float(bool)>>                                        fps;
  std::optional<Callback<void(int)>>                                          fast;
  std::optional<Callback<std::uint32_t(bool)>>                                clock;
  std::optional<Callback<ReplayDate()>>                                       date;
  std::optional<Callback<std::wstring()>>                                     error;
  std::optional<Callback<void(std::wstring const&)>>                          dialog;
  std::optional<Callback<void(bool, std::shared_ptr<PseudoSlowInformation>)>> slow;
  std::optional<Callback<void(int)>>                                          phase;
  std::optional<Callback<std::vector<std::wstring>(std::wstring const&)>>     list;
  int                                                                         pad{};

  void perform(Action op) {
    if (action) (*action)(op);
  }

  auto ticks(bool seed = false) const -> std::uint32_t { return clock ? (*clock)(seed) : 0u; }

  void ResetVirtualKeyMap() { perform(Action::reset_keys); }

  void ResetInputState() { perform(Action::reset_input); }

  void ClearKeyState() { perform(Action::clear_keys); }

  bool IsTargetKeyCode(int code) const { return target_key && (*target_key)(code); }

  int GetKeyState(int code) const { return services.input ? services.input->key(code) : 0; }

  int GetPadIndex() const { return pad; }

  void AddKeyMap(int id, std::shared_ptr<VirtualKey> const& binding) {
    if (map_key && binding) (*map_key)(id, *binding);
  }

  void SetFastModeKey(int code) {
    if (fast) (*fast)(code);
  }

  float GetCurrentWorkFps() const { return fps ? (*fps)(true) : 0.f; }

  float GetCurrentFps() const { return fps ? (*fps)(false) : 0.f; }

  std::uint64_t MountEpoch() const { return client.files ? client.files->epoch() : 0u; }

  bool IsArchiveMounted(std::wstring_view path) const { return client.files && client.files->mounted(path); }

  bool                        AddArchiveFile(std::wstring const& path, std::uint64_t* epoch = nullptr);
  std::shared_ptr<FileReader> GetFileReader(std::wstring const& path);

  bool IsDataExists(std::wstring const& path) const { return GetTextureData(path) != nullptr; }

  std::wstring GetReservedRenderTargetName(int index) const {
    return L"__RESERVED_RENDER_TARGET__" + std::to_wstring(index);
  }

  void SetZBufferEnable(bool enabled) {
    if (services.graphics) services.graphics->depth = enabled;
  }

  void SetZWriteEnable(bool enabled) {
    if (services.graphics) services.graphics->write_depth = enabled;
  }

  void SetCullingMode(unsigned mode) {
    if (services.graphics) services.graphics->cull = mode;
  }

  void SetLightingEnable(bool enabled) {
    if (services.graphics) services.graphics->lighting = enabled;
  }

  void SetBlendMode(unsigned mode) {
    if (services.graphics) services.graphics->set_blend(mode);
  }

  void SetFogEnable(bool enabled) {
    if (services.graphics) services.graphics->fog.enabled = enabled;
  }

  bool IsFogEnable() const { return services.graphics && services.graphics->fog.enabled; }

  void ResetViewPort() { perform(Action::reset_view); }

  void BeginScene(bool clear) { perform(clear ? Action::begin_clear : Action::begin); }

  void EndScene() { perform(Action::end); }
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
  static void WriteTop(std::wstring const& message);
  static void WriteError(std::wstring const& message);
};

using ELogger = Logger;
class ScriptManager;
using ManagedScript = runtime::ManagedClient<DxScript, ScriptManager>;

class ScriptManager: public runtime::ScriptManagerCore<ManagedScript, ScriptManager> {
 public:
  using ScriptManagerCore::Work;
  ScriptManager();
  std::optional<Callback<std::shared_ptr<ManagedScript>(int)>> make;
  std::optional<Callback<void(std::wstring const&)>>           on_error;

  void run_all() { Work(ManagedScript::TYPE_ALL); }

  void SetError(std::wstring message) {
    if (on_error) (*on_error)(message);
    registry_.set_error(std::move(message));
  }

  std::optional<Callback<bool()>> stage_error;

  [[nodiscard]] bool IsError() { return registry_.failed() || (stage_error && (*stage_error)()); }

  std::shared_ptr<ManagedScript> Create(int type) { return make ? (*make)(type) : nullptr; }
};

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

  void SetTexture(dx::Image const& tex) { texture_[0] = tex; }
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
  explicit MotionState(StgStageController* stage): stage_(stage) {}

  void stage_Move(bool selected = false);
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
  StgControlScript(StgSystemController* systemController);

 protected:
  value                                                      archive_key_;
  std::uint64_t                                              archive_epoch_{~std::uint64_t{}};
  StgSystemController*                                       systemController_{};
  std::map<std::wstring, std::shared_ptr<ScriptInformation>> mapScriptInfo_;

 public:
  auto Func_SaveCommonDataAreaA1(std::wstring const& area) -> bool;

  auto Func_LoadCommonDataAreaA1(std::wstring const& area) -> bool;

  struct SaveCommonDataAreaA2Args {
    using Signature = Parameters<std::wstring, std::wstring>;
    std::wstring area_name{};
    std::wstring pathSave{};
  };

  auto Func_SaveCommonDataAreaA2(SaveCommonDataAreaA2Args const& params) -> bool;

  struct LoadCommonDataAreaA2Args {
    using Signature = Parameters<std::wstring, std::wstring>;
    std::wstring area_name{};
    std::wstring pathSave{};
  };

  auto Func_LoadCommonDataAreaA2(LoadCommonDataAreaA2Args const& params) -> bool;

  struct AddVirtualKeyArgs {
    using Signature = Parameters<int, int, int>;
    int id{};
    int key{};
    int padButton{};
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

  auto Func_GetCurrentFps() -> double;

  auto Func_GetStageTime() -> double;

  auto Func_GetStageTimeF() -> double;

  auto Func_GetPackageTime() -> double;

  auto Func_GetStgFrameLeft() -> double;

  auto Func_GetStgFrameTop() -> double;

  auto Func_GetStgFrameWidth() -> double;

  auto Func_GetStgFrameHeight() -> double;

  auto Func_GetMainPackageScriptPath() -> std::wstring;

  struct GetScriptPathListArgs {
    using Signature = Parameters<std::wstring, int>;
    std::wstring dir{};
    int          typeScript{};
  };

  auto Func_GetScriptPathList(GetScriptPathListArgs params) -> std::vector<std::wstring>;

  struct GetScriptInfoA1Args {
    using Signature = Parameters<std::wstring, int>;
    std::wstring path{};
    int          type{};
  };

  auto Func_GetScriptInfoA1(GetScriptInfoA1Args const& params) -> ScriptValue;

  auto Func_ClearInvalidRenderPriority() -> void;

  struct SetInvalidRenderPriorityA1Args {
    using Signature = Parameters<int, int>;
    int priMin{};
    int priMax{};
  };

  auto Func_SetInvalidRenderPriorityA1(SetInvalidRenderPriorityA1Args params) -> void;

  auto Func_GetReservedRenderTargetName(int index) -> std::wstring;

  struct RenderToTextureA1Args {
    using Signature = Parameters<std::wstring, int, int, bool>;
    std::wstring name{};
    int          priMin{};
    int          priMax{};
    bool         bClear{};
  };

  auto Func_RenderToTextureA1(RenderToTextureA1Args const& params) -> void;

  struct RenderToTextureB1Args {
    using Signature = Parameters<std::wstring, int, bool>;
    std::wstring name{};
    int          id{};
    bool         bClear{};
  };

  auto Func_RenderToTextureB1(RenderToTextureB1Args const& params) -> void;

  auto Func_SaveSnapShotA1(std::wstring const& path) -> void;

  struct SaveSnapShotA2Args {
    using Signature = Parameters<std::wstring, int, int, int, int>;
    std::wstring path{};
    int          rcLeft{};
    int          rcTop{};
    int          rcRight{};
    int          rcBottom{};
  };

  auto Func_SaveSnapShotA2(SaveSnapShotA2Args const& params) -> void;

  auto Func_GetPlayerID() -> std::wstring;

  auto Func_GetPlayerReplayName() -> std::wstring;

  auto Func_SetPauseScriptPath(std::wstring path) -> void;

  auto Func_SetEndSceneScriptPath(std::wstring path) -> void;

  auto Func_SetReplaySaveSceneScriptPath(std::wstring path) -> void;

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
    using Signature = Parameters<int, std::wstring>;
    int          index{};
    std::wstring field{};
  };

  auto Func_GetReplayUserData(GetReplayUserDataArgs const& params) -> ScriptValue;

  struct SetReplayUserDataArgs {
    using Signature = Parameters<std::wstring, ScriptValue const&>;
    std::wstring       key_arg{};
    ScriptValue const& data;
  };

  auto Func_SetReplayUserData(SetReplayUserDataArgs const& params) -> void;

  struct IsReplayUserDataExistsArgs {
    using Signature = Parameters<int, std::wstring>;
    int          index{};
    std::wstring field{};
  };

  auto Func_IsReplayUserDataExists(IsReplayUserDataExistsArgs const& params) -> bool;

  struct SaveReplayArgs {
    using Signature = Parameters<int, std::wstring>;
    int          index{};
    std::wstring userName{};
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
  void                           Work();
  void                           Render();
  std::shared_ptr<ManagedScript> create_script(int type);

  std::shared_ptr<DxScriptObjectManager> GetObjectManager() { return objectManager_; }

 protected:
  StgSystemController*                   systemController_{};
  std::shared_ptr<DxScriptObjectManager> objectManager_;
};

class StgPackageScript: public StgControlScript {
  friend void register_stg_package_bindings(StgPackageScript&);

 public:
  enum : std::uint8_t {
    TYPE_PACKAGE_MAIN,
    STAGE_STATE_FINISHED,
  };

 public:
  StgPackageScript(StgPackageController* packageController);

 public:
  [[nodiscard]] bool next_stage_ready();

  auto Func_ClosePackage() -> void;

  auto Func_InitializeStageScene() -> void;

  auto Func_FinalizeStageScene() -> void;

  auto Func_StartStageScene() -> void;

  auto Func_SetStageIndex(int stageIndex) -> void;

  auto Func_SetStageMainScript(std::wstring const& path) -> void;

  auto Func_SetStagePlayerScript(std::wstring const& path) -> bool;

  auto Func_SetStageReplayFile(std::wstring const& pathReplay) -> void;

  auto Func_GetStageSceneState() -> double;

  auto Func_GetStageSceneResult() -> double;

  auto Func_PauseStageScene(bool bPause) -> void;

  auto Func_TerminateStageScene() -> void;

 private:
  StgPackageController* packageController_{};
};
class StgIntersectionObject;
struct ShotExtras;
struct ShotView;
class StgStageScriptObjectManager;
class StgStageScript;

class StgStageScriptManager: public StgControlScriptManager {
 public:
  StgStageScriptManager(StgStageController* stageController);
  ~StgStageScriptManager();
  StgStageScriptManager(StgStageScriptManager const&)            = delete;
  StgStageScriptManager(StgStageScriptManager&&)                 = delete;
  StgStageScriptManager& operator=(StgStageScriptManager const&) = delete;
  StgStageScriptManager& operator=(StgStageScriptManager&&)      = delete;

  std::shared_ptr<StgStageScriptObjectManager> GetObjectManager() { return objManager_; }

  std::shared_ptr<ManagedScript> create_script(int type);

  std::int64_t GetPlayerScriptID() { return idPlayerScript_; }

  void SetPlayerScriptID(std::int64_t id) { idPlayerScript_ = id; }

  std::int64_t GetItemScriptID() { return idItemScript_; }

  void SetItemScriptID(std::int64_t id) { idItemScript_ = id; }

  std::shared_ptr<ManagedScript> GetItemScript();

  std::int64_t GetShotScriptID() { return idShotScript_; }

  void SetShotScriptID(std::int64_t id) { idShotScript_ = id; }

  std::shared_ptr<ManagedScript> GetShotScript();

 protected:
  StgStageController*                          stageController_{};
  std::shared_ptr<StgStageScriptObjectManager> objManager_;
  std::int64_t                                 idPlayerScript_{};
  std::int64_t                                 idItemScript_{};
  std::int64_t                                 idShotScript_{};
};

class StgStageScriptObjectManager: public DxScriptObjectManager {
 public:
  StgStageScriptObjectManager(StgStageController* stageController);
  ~StgStageScriptObjectManager();
  StgStageScriptObjectManager(StgStageScriptObjectManager const&)            = delete;
  StgStageScriptObjectManager(StgStageScriptObjectManager&&)                 = delete;
  StgStageScriptObjectManager& operator=(StgStageScriptObjectManager const&) = delete;
  StgStageScriptObjectManager& operator=(StgStageScriptObjectManager&&)      = delete;

  using DxScriptObjectManager::AddObject;

  void         stageWorkActive();
  MotionState* Movement(int id, Slot slot);

  MotionState* Movement(int id) { return Movement(id, Resolve(id)); }

  void SetAxis(MotionState& motion, Slot slot, bool y, double v) {
    if (y) motion.SetPositionY(v);
    else motion.SetPositionX(v);
    if (slot.kind() != engine::world::Kind::shot) return;
    auto const row = slot.row;
    if (shots_.form(row) == engine::world::Beam::loose)
      (y ? shots_.lasers.tail_y : shots_.lasers.tail_x)[shots_.laser_row[row]] = v;
  }

  int AddItem(int type, std::int64_t owner);
  int AddNormal(std::int64_t owner, bool active = true, engine::world::Beam form = engine::world::Beam::normal);
  int
  insert_shot(std::int64_t owner, bool active, double priority, engine::world::Beam form = engine::world::Beam::normal);

  auto Stage() const { return stageController_; }

  void        stageReleaseShot(unsigned id);
  void        TickShot(int id);
  ShotExtras& Extras();
  auto        Hit(int id, bool create) -> std::shared_ptr<StgIntersectionObject>;

  auto collision_revision() const { return world_.revision(); }

  auto Ticket(unsigned id) const { return world_.current(id); }

  bool Same(unsigned id, engine::world::Handle ticket) const { return Shot(id) && world_.valid(id, ticket); }

  void   stageReleaseItem(unsigned row);
  void   stageCompactBodies(bool clear = false);
  double stageBodyAxis(int id, bool y, std::optional<double> set = {});
  void   TickItem(int id);

  auto RetainItem(int id) { return world_.retain(id); }

  void DropItem(int id, engine::world::Handle h) { world_.drop(id, h); }

  void SweepShots(engine::world::RetiredShots& retired) {
    retired.collect(world_, [&](auto id) { DeleteObject(id); });
  }

  bool CurrentItem(int id, engine::world::Handle h) { return Item(id) && world_.valid(id, h); }
  struct Batch;
  std::unique_ptr<Batch> batch_;

  int GetPlayerObjectID() { return idObjPlayer_; }

  int CreatePlayerObject();

 private:
  StgStageController* stageController_{};
  int                 idObjPlayer_{};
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
  StgStageScript(StgStageController* stageController);
  std::shared_ptr<StgStageScriptObjectManager> GetStgObjectManager();
  std::shared_ptr<StgPlayerObject>             PlayerForLeaf();

 protected:
  int& delay_blend();

  auto stage_objects() -> StgStageScriptObjectManager& { return static_cast<StgStageScriptObjectManager&>(Objects()); }

 public:
  using ShotViewType    = ShotView;
  using MotionStateType = MotionState;
  static auto cast_motion(dx::Object* obj) noexcept -> MotionState*;

  template<bool X, bool Y>
  void move_write(int id, std::array<double, 2> coords) {
    if (objManager_ == nullptr) return;
    auto [x, y]       = coords;
    auto&      world  = stage_objects();
    auto const slot   = world.Resolve(id);
    auto*      motion = world.Movement(id, slot);
    if (!motion) return;
    auto* render = slot.body() ? nullptr : world.RenderAt(id);
    if constexpr (X) {
      world.SetAxis(*motion, slot, false, x);
      if (render) render->SetX(x);
    }
    if constexpr (Y) {
      world.SetAxis(*motion, slot, true, y);
      if (render) render->SetY(y);
    }
  }

  struct Pattern {
    int    id{}, delay{};
    double first{}, second{}, a{}, b{}, limit{}, extra{};
    int    shot{};
  };

  template<bool xy, int form>
  void plan_motion(Pattern input) {
    if (objManager_ == nullptr) return;
    auto [id, delay, first, second, a, b, limit, extra, shot] = input;
    auto* motion                                              = stage_objects().Movement(id);
    if (!motion) return;
    stg::MovePattern pattern(motion, xy ? stg::MovePattern::TYPE_XY : stg::MovePattern::TYPE_ANGLE);
    if constexpr (xy) {
      pattern.SetSpeedX(first);
      pattern.SetSpeedY(second);
      if constexpr (form >= 2) {
        pattern.SetAccelerationX(a);
        pattern.SetAccelerationY(b);
        pattern.SetMaxSpeedX(limit);
        pattern.SetMaxSpeedY(extra);
      }
    } else {
      pattern.SetSpeed(first);
      pattern.SetDirectionAngle(second);
      if constexpr (form >= 2) {
        pattern.SetAcceleration(a);
        pattern.SetAngularVelocity(b);
        pattern.SetMaxSpeed(limit);
      }
      if constexpr (form == 4) pattern.SetRelativeObjectID(number<int>(extra));
    }
    if constexpr (form >= 3) pattern.SetShotDataID(shot);
    motion->AddPattern(delay, pattern);
  }

  template<class Action, class View = ShotViewType>
  void shot_call(int id, Action action) {
    if (objManager_ == nullptr) return;
    View shot(stage_objects(), id);
    if (shot.valid()) action(shot);
  }

  template<class Getter, class View = ShotViewType>
  auto shot_read(VirtualMachine& vm, int id, Getter get) -> ScriptValue {
    if (objManager_ == nullptr) return {};
    View shot(stage_objects(), id);
    if (!shot.valid()) return {};
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(number<int>(get(shot))));
  }

  static double CreateNormalShot(StgStageScript* script, double const* args);

  struct ItemRequest {
    bool                              custom{};
    int                               type{}, x{}, y{}, score{};
    std::optional<std::array<int, 2>> target{};
  };

  int create_item(ItemRequest request);

  auto collision_state(int id) -> stg::IntersectionState*;

  auto Func_SaveCommonDataAreaToReplayFile(std::wstring const& name) -> bool;

  auto Func_LoadCommonDataAreaFromReplayFile(std::wstring const& name) -> bool;

  auto Func_GetMainStgScriptPath() -> std::wstring;

  auto Func_GetMainStgScriptDirectory() -> std::wstring;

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
    double speedFast{};
    double speedSlow{};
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

  auto Func_SetPlayerAutoItemCollectLine(int posY) -> void;

  auto Func_SetForbidPlayerShot(bool bForbid) -> void;

  auto Func_SetForbidPlayerSpell(bool bForbid) -> void;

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

  auto Func_GetEnemyBossObjectID() -> std::vector<double>;

  auto Func_GetAllEnemyID() -> std::vector<double>;

  auto Func_GetIntersectionRegistedEnemyID() -> std::vector<double>;

  auto Func_GetAllEnemyIntersectionPosition() -> std::vector<ScriptValue>;

  struct GetEnemyIntersectionPositionArgs {
    using Signature = Parameters<double, double, int>;
    double x{};
    double y{};
    int    countRes{};
  };

  auto Func_GetEnemyIntersectionPosition(GetEnemyIntersectionPositionArgs params) -> std::vector<ScriptValue>;

  auto Func_GetEnemyIntersectionPositionByIdA1(int id) -> std::vector<ScriptValue>;

  struct GetEnemyIntersectionPositionByIdA2Args {
    using Signature = Parameters<int, int, int>;
    int id{};
    int tX{};
    int tY{};
  };

  auto Func_GetEnemyIntersectionPositionByIdA2(GetEnemyIntersectionPositionByIdA2Args params)
    -> std::vector<ScriptValue>;

  auto Func_LoadEnemyShotData(std::wstring path) -> bool;

  auto Func_ReloadEnemyShotData(std::wstring path) -> bool;

  struct DeleteShotAllArgs {
    using Signature = Parameters<int, int>;
    int typeDel{};
    int typeTo{};
  };

  auto Func_DeleteShotAll(DeleteShotAllArgs params) -> void;

  struct DeleteShotInCircleArgs {
    using Signature = Parameters<int, int, int, int, double>;
    int    typeDel{};
    int    typeTo{};
    int    posX{};
    int    posY{};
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
    double posX{};
    double posY{};
    double speed{};
    double angle{};
    double accele{};
    double maxSpeed{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateShotA2(CreateShotA2Args params) -> double;

  struct CreateShotOA1Args {
    using Signature = Parameters<int, double, double, int, int>;
    int    tId{};
    double speed{};
    double angle{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateShotOA1(CreateShotOA1Args params) -> double;

  struct CreateShotB1Args {
    using Signature = Parameters<double, double, double, double, int, int>;
    double posX{};
    double posY{};
    double speedX{};
    double speedY{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateShotB1(CreateShotB1Args params) -> double;

  struct CreateShotB2Args {
    using Signature = Parameters<double, double, double, double, double, double, double, double, int, int>;
    double posX{};
    double posY{};
    double speedX{};
    double speedY{};
    double accelX{};
    double accelY{};
    double maxSpeedX{};
    double maxSpeedY{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateShotB2(CreateShotB2Args params) -> double;

  struct CreateShotOB1Args {
    using Signature = Parameters<int, double, double, int, int>;
    int    tId{};
    double speedX{};
    double speedY{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateShotOB1(CreateShotOB1Args params) -> double;

  struct CreateLooseLaserA1Args {
    using Signature = Parameters<double, double, double, double, int, int, int, int>;
    double posX{};
    double posY{};
    double speed{};
    double angle{};
    int    length{};
    int    width{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateLooseLaserA1(CreateLooseLaserA1Args params) -> double;

  struct CreateStraightLaserA1Args {
    using Signature = Parameters<double, double, double, int, int, int, int, int>;
    double posX{};
    double posY{};
    double angle{};
    int    length{};
    int    width{};
    int    deleteFrame{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateStraightLaserA1(CreateStraightLaserA1Args params) -> double;

  struct CreateCurveLaserA1Args {
    using Signature = Parameters<double, double, double, double, int, int, int, int>;
    double posX{};
    double posY{};
    double speed{};
    double angle{};
    int    length{};
    int    width{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateCurveLaserA1(CreateCurveLaserA1Args params) -> double;

  struct StgStraightLaserA1Args {
    using Signature = Parameters<double, double, double, int, int, int, int, int>;
    double posX{};
    double posY{};
    double angle{};
    int    length{};
    int    width{};
    int    deleteFrame{};
    int    idShot{};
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

  auto Func_GetShotIdInCircleA1(GetShotIdInCircleA1Args params) -> std::vector<double>;

  struct GetShotIdInCircleA2Args {
    using Signature = Parameters<int, int, int, int>;
    int px{};
    int py{};
    int radius{};
    int target{};
  };

  auto Func_GetShotIdInCircleA2(GetShotIdInCircleA2Args params) -> std::vector<double>;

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
    int             idShot{};
    int             target{};
    int             type{};
  };

  auto Func_GetShotDataInfoA1(GetShotDataInfoA1Args params) -> ScriptValue;

  auto Func_StartShotScript(std::wstring path) -> void;

  struct CreateItemA1Args {
    using Signature = Parameters<int, int, int, int>;
    int type{};
    int x{};
    int y{};
    int score{};
  };

  auto Func_CreateItemA1(CreateItemA1Args params) -> int;

  struct CreateItemA2Args {
    using Signature = Parameters<int, int, int, int, int, int>;
    int type{};
    int x{};
    int y{};
    int tx{};
    int ty{};
    int score{};
  };

  auto Func_CreateItemA2(CreateItemA2Args params) -> int;

  struct CreateItemU1Args {
    using Signature = Parameters<int, int, int, int>;
    int type{};
    int x{};
    int y{};
    int score{};
  };

  auto Func_CreateItemU1(CreateItemU1Args params) -> int;

  struct CreateItemU2Args {
    using Signature = Parameters<int, int, int, int, int, int>;
    int type{};
    int x{};
    int y{};
    int tx{};
    int ty{};
    int score{};
  };

  auto Func_CreateItemU2(CreateItemU2Args params) -> int;

  struct CreateItemScoreArgs {
    using Signature = Parameters<double, int, int>;
    double input_score{};
    int    x{};
    int    y{};
  };

  auto Func_CreateItemScore(CreateItemScoreArgs params) -> double;

  auto Func_CollectAllItems() -> void;

  auto Func_CollectItemsByType(int type) -> void;

  struct CollectItemsInCircleArgs {
    using Signature = Parameters<int, int, int>;
    int cx{};
    int cy{};
    int cr{};
  };

  auto Func_CollectItemsInCircle(CollectItemsInCircleArgs params) -> void;

  auto Func_CancelCollectItems() -> void;

  auto Func_StartItemScript(std::wstring path) -> void;

  auto Func_SetDefaultBonusItemEnable(bool bEnable) -> void;

  auto Func_LoadItemData(std::wstring path) -> bool;

  auto Func_ReloadItemData(std::wstring path) -> bool;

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
    double maxSpeed{};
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
    double rateShot{};
    double rateSpell{};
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
    using Signature = Parameters<int, int, std::wstring>;
    int          id{};
    int          step{};
    std::wstring path{};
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
    bool bRegist{};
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
    int idShot{};
    int frame{};
  };

  auto Func_ObjShot_AddShotA1(ObjShot_AddShotA1Args params) -> void;

  struct ObjShot_AddShotA2Args {
    using Signature = Parameters<int, int, int, double, double>;
    int    id{};
    int    idShot{};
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
    using Signature = Parameters<int, int, int>;
    int id{};
    int start{};
    int end{};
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
    bool bEnable{};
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
    double rHit{};
    double rGraze{};
  };

  auto Func_ObjPlayer_AddIntersectionCircleA1(ObjPlayer_AddIntersectionCircleA1Args params) -> void;

  struct ObjPlayer_AddIntersectionCircleA2Args {
    using Signature = Parameters<int, int, int, double>;
    int    id{};
    int    px{};
    int    py{};
    double rGraze{};
  };

  auto Func_ObjPlayer_AddIntersectionCircleA2(ObjPlayer_AddIntersectionCircleA2Args params) -> void;

  auto Func_ObjPlayer_ClearIntersection(int id) -> void;

  auto Func_ObjCol_IsIntersected(VirtualMachine& vm, int id) -> ScriptValue;

  auto Func_ObjCol_GetListOfIntersectedEnemyID(int id) -> ScriptValue;

  auto Func_ObjCol_GetIntersectedCount(int id) -> double;

 protected:
  StgStageController* stageController_{};
};

class StgStageSystemScript: public StgStageScript {
  friend void register_stg_stagesystem_constants(StgStageSystemScript&);

 public:
  StgStageSystemScript(StgStageController* stageController);
};

class StgStageItemScript: public StgStageScript {
  friend void register_stg_stageitem_constants(StgStageItemScript&);

 public:
  enum : std::uint16_t {
    EV_GET_ITEM = 1100,
  };

 public:
  StgStageItemScript(StgStageController* stageController);
};

class StgStageShotScript: public StgStageScript {
  friend void register_stg_stageshot_bindings(StgStageShotScript&);

 public:
 public:
  StgStageShotScript(StgStageController* stageController);

  struct SetShotDeleteEventEnableArgs {
    using Signature = Parameters<int, bool>;
    int  type{};
    bool bEnable{};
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
  StgStagePlayerScript(StgStageController* stageController);

  struct CreatePlayerShotA1Args {
    using Signature = Parameters<VirtualMachine&, double, double, double, double, double, double, int>;
    VirtualMachine& vm;
    double          posX{};
    double          posY{};
    double          speed{};
    double          angle{};
    double          damage{};
    double          life{};
    int             idShot{};
  };

  auto Func_CreatePlayerShotA1(CreatePlayerShotA1Args params) -> ScriptValue;

  auto Func_CallSpell() -> void;

  auto Func_LoadPlayerShotData(std::wstring path) -> bool;

  auto Func_ReloadPlayerShotData(std::wstring path) -> bool;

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
    bool bEraseShot{};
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
class StgIntersectionManager;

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
    std::shared_ptr<StgIntersectionTarget> const& ownTarget,
    std::shared_ptr<StgIntersectionTarget> const& otherTarget
  );
  void ClearIntersectionRelativeTarget();
  void AddIntersectionRelativeTarget(std::shared_ptr<StgIntersectionTarget> const& target);

  std::shared_ptr<StgIntersectionTarget> GetIntersectionRelativeTarget(int index) {
    auto* data = boxes_.Find();
    return data && index >= 0 && std::cmp_less(index, data->targets.size()) ? data->targets[index] : nullptr;
  }

  void UpdateIntersectionRelativeTarget(int posX, int posY, double angle);
  void RegistIntersectionRelativeTarget(StgIntersectionManager* manager);

  int GetIntersectionRelativeTargetCount() {
    auto* data = boxes_.Find();
    return data ? int(data->targets.size()) : 0;
  }

  [[nodiscard]] auto as_enemy() noexcept -> StgEnemyObject*;

  [[nodiscard]] auto as_dx_object() noexcept -> DxScriptObjectBase*;

  [[nodiscard]] auto as_shot_contact() noexcept -> ShotContact*;

  [[nodiscard]] auto as_player_spell() noexcept -> StgPlayerSpellObject*;

  int GetDxScriptObjectID();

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

  int GetTargetType() { return typeTarget_; }

  void SetTargetType(int type) { typeTarget_ = type; }

  int GetShape() { return shape_; }

  std::shared_ptr<StgIntersectionObject> GetObject();
  StgStageScriptObjectManager*           world{};
  int                                    normal{-1};
  engine::world::Handle                  generation{};

  void SetObject(std::weak_ptr<StgIntersectionObject> obj) {
    world      = nullptr;
    normal     = -1;
    generation = {};
    obj_       = std::move(obj);
    ++revision;
  }

 protected:
  int                                  typeTarget_{};
  int                                  shape_{};
  std::weak_ptr<StgIntersectionObject> obj_;
};

class StgIntersectionTarget_Circle: public StgIntersectionTarget {
  friend StgIntersectionManager;

 public:
  StgIntersectionTarget_Circle() { shape_ = SHAPE_CIRCLE; }

  DxCircle& GetCircle() { return circle_; }

  void SetCircle(DxCircle& circle) {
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
  DxWidthLine& GetLine() { return line_; }

  void SetLine(DxWidthLine& line) {
    line_ = line;
    ++revision;
  }

 private:
  DxWidthLine line_;
};

class StgIntersectionManager {
  using Target = std::shared_ptr<StgIntersectionTarget>;
  using Weak   = std::weak_ptr<StgIntersectionObject>;
  using Owner  = collision::OwnerRef;

  struct Slot {
    Weak                                object;
    bool                                detached{};
    Target                              relative;
    std::vector<collision::TargetIndex> indices;
  };

  std::vector<Slot>              slots_;
  unsigned                       used_{};
  engine::simd::Plan             fallback_;
  engine::stg::IntersectionSpace space_;
  Target                         views_[2];

  Owner slot(Weak const& obj, int type, unsigned flags, Target relative = {}) {
    if (used_ == slots_.size()) slots_.emplace_back();
    auto& entry    = slots_[used_];
    entry.object   = obj;
    entry.relative = std::move(relative);
    auto  pin      = obj.lock();
    auto* shell    = pin ? pin->as_dx_object() : nullptr;
    return {
      shell ? unsigned(shell->GetObjectID()) : ~0u,
      shell ? shell->trace_generation : 0,
      collision::OwnerKind::legacy_slot,
      static_cast<collision::TargetType>(type),
      static_cast<unsigned char>(flags),
      used_++
    };
  }

  void submit(auto const& shape, Owner owner) {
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
  void Work();
  void AddTarget(Target const& target);

  void AddTarget(collision::Circle c, Owner owner) { submit(c, owner); }

  void AddTarget(collision::Segment const& l, Owner owner) { submit(l, owner); }

  void AddTarget(auto const& shape, Weak const& obj, int type, unsigned flags) {
    AddTarget(shape, slot(obj, type, flags));
  }

  void AddEnemyTargetToShot(collision::Circle c, Weak const& obj);
  void AddEnemyTargetToPlayer(collision::Circle c, Weak const& obj);

  auto GetAllEnemyTargetPoint() { return &space_.points(); }

  auto visible(collision::Circle c) const { return space_.visible(c); }

  static bool IsIntersected(StgShapes const& a, StgShapes const& b);
};
class StgEnemyObject;
class StgEnemyBossSceneObject;

class StgEnemyManager {
 public:
  StgEnemyManager(StgStageController* stageController);
  ~StgEnemyManager();
  StgEnemyManager(StgEnemyManager const&)            = delete;
  StgEnemyManager(StgEnemyManager&&)                 = delete;
  StgEnemyManager& operator=(StgEnemyManager const&) = delete;
  StgEnemyManager& operator=(StgEnemyManager&&)      = delete;
  void             Work();
  void             RegistIntersectionTarget();

  void AddEnemy(std::shared_ptr<StgEnemyObject> obj) { roster_.entries.push_back(std::move(obj)); }

  int GetEnemyCount() { return static_cast<int>(roster_.entries.size()); }

  bool                                     SetBossSceneObject(std::shared_ptr<StgEnemyBossSceneObject> obj);
  std::shared_ptr<StgEnemyBossSceneObject> GetBossSceneObject();

  auto& GetEnemyList() { return roster_.entries; }

 private:
  StgStageController*                                       stageController_{};
  engine::stg::EnemyRoster<std::shared_ptr<StgEnemyObject>> roster_;
  std::shared_ptr<StgEnemyBossSceneObject>                  objBossScene_;
};

class StgEnemyObject: public DxScriptPrimitiveObject2D, public StgMoveObject, public StgIntersectionObject {
 public:
  explicit StgEnemyObject(StgStageController* stageController);
  ~StgEnemyObject();
  StgEnemyObject(StgEnemyObject const&)            = delete;
  StgEnemyObject(StgEnemyObject&&)                 = delete;
  StgEnemyObject& operator=(StgEnemyObject const&) = delete;
  StgEnemyObject& operator=(StgEnemyObject&&)      = delete;
  void            simulate();
  void            Activate();
  void            Intersect(
    std::shared_ptr<StgIntersectionTarget> const& ownTarget,
    std::shared_ptr<StgIntersectionTarget> const& otherTarget
  );

  void ClearEnemyObject() { ClearIntersectionRelativeTarget(); }

  void RegistIntersectionTarget();

  std::shared_ptr<StgEnemyObject> GetOwnObject();

  double GetLife() { return core_.life; }

  void SetLife(double life) { core_.life = life; }

  void AddLife(double inc) { core_.add_life(inc); }

  struct DamageRates {
    double shot{}, spell{};
  };

  void SetDamageRate(DamageRates rates) {
    auto [rateShot, rateSpell] = rates;
    core_.rate_damage_shot     = rateShot;
    core_.rate_damage_spell    = rateSpell;
  }

  double GetShotDamageRate() { return core_.rate_damage_shot; }

  double GetSpellDamageRate() { return core_.rate_damage_spell; }

  int GetIntersectedPlayerShotCount() { return core_.intersected_player_shot_count; }

 protected:
  void                   stage_Move();
  void                   stage_AddRelativeIntersection();
  StgStageController*    stageController_{};
  engine::stg::EnemyCore core_;
};

class StgEnemyBossObject: public StgEnemyObject {
 public:
  explicit StgEnemyBossObject(StgStageController* stageController);
  ~StgEnemyBossObject();
  StgEnemyBossObject(StgEnemyBossObject const&)            = delete;
  StgEnemyBossObject(StgEnemyBossObject&&)                 = delete;
  StgEnemyBossObject& operator=(StgEnemyBossObject const&) = delete;
  StgEnemyBossObject& operator=(StgEnemyBossObject&&)      = delete;

 private:
  int timeSpellCard_{};
};

class StgEnemyBossSceneData: public engine::stg::BossStepData {
 public:
  StgEnemyBossSceneData() = default;

  std::wstring GetPath() { return path; }

  void SetPath(std::wstring next) { path = std::move(next); }

  std::int64_t GetScriptID() { return script_id; }

  void SetScriptID(std::int64_t id) { script_id = id; }

  std::vector<double>& GetLifeList() { return max_life; }

  void SetLifeList(std::vector<double>& list) { max_life = list; }

  std::vector<std::shared_ptr<StgEnemyBossObject>>& GetEnemyObjectList() { return listEnemyObject_; }

  void SetEnemyObjectList(std::vector<std::shared_ptr<StgEnemyBossObject>>& list) { listEnemyObject_ = list; }

  int GetEnemyBossIdInCreate();

  bool IsReadyNext() { return ready; }

  void SetReadyNext() { ready = true; }

  std::int64_t GetCurrentSpellScore() { return current_score(); }

  std::int64_t GetSpellScore() { return score; }

  void SetSpellScore(std::int64_t next) { score = next; }

  int GetSpellTimer() { return timer; }

  void SetSpellTimer(int next) { timer = next; }

  int GetOriginalSpellTimer() { return original_timer; }

  void SetOriginalSpellTimer(int frames) { set_timer(frames); }

  bool IsSpellCard() { return is_spell; }

  void SetSpellCard(bool b) { is_spell = b; }

  bool IsLastSpell() { return is_last_spell; }

  void SetLastSpell(bool b) { is_last_spell = b; }

  bool IsDurable() { return is_durable_spell; }

  void SetDurable(bool b) { is_durable_spell = b; }

  void AddPlayerShootDownCount() { misses++; }

  int GetPlayerShootDownCount() { return misses; }

  void AddPlayerSpellCount() { spells++; }

  int GetPlayerSpellCount() { return spells; }

 private:
  std::vector<std::shared_ptr<StgEnemyBossObject>> listEnemyObject_;
  std::size_t                                      countCreate_{};
};

class StgEnemyBossSceneObject: public DxScriptObjectBase {
 public:
  StgEnemyBossSceneObject(StgStageController* stageController);
  void simulate();
  void Activate();

  void AddData(int step, std::shared_ptr<StgEnemyBossSceneData> data);

  std::shared_ptr<StgEnemyBossSceneData> GetActiveData() { return scene_.active; }

  void LoadAllScriptInThread();

  int GetRemainStepCount() { return scene_.remaining(); }

  int GetActiveStepLifeCount() { return scene_.count(); }

  double GetActiveStepTotalMaxLife() { return scene_.maximum(); }

  double GetActiveStepTotalLife() {
    return scene_.total([&] { return active_life(); });
  }

  double GetActiveStepLife(int index) {
    return scene_.life(index, [&] { return active_life(); });
  }

  std::vector<double> GetActiveStepLifeRateList() { return scene_.rates(); }

  int GetDataStep() { return scene_.step; }

  int GetDataIndex() { return scene_.index; }

  void AddPlayerShootDownCount() {
    if (scene_.active != nullptr) scene_.active->AddPlayerShootDownCount();
  }

  void AddPlayerSpellCount() {
    if (scene_.active != nullptr) scene_.active->AddPlayerSpellCount();
  }

 private:
  bool                                                                stage_NextStep();
  StgStageController*                                                 stageController_{};
  engine::stg::BossSceneState<std::shared_ptr<StgEnemyBossSceneData>> scene_;

  double active_life() {
    double sum    = 0;
    auto   active = GetActiveData();
    if (active != nullptr)
      for (auto& enemy: active->GetEnemyObjectList()) sum += enemy->GetLife();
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
  engine::ecs::SparseSet<engine::world::CurveHistory> curves;
  using Schedule = engine::world::ShotReservations;
  engine::ecs::SparseSet<Schedule>                     pending;
  engine::world::RetiredShots                          retired;
  engine::ecs::SparseSet<IntersectionState>            records;
  engine::ecs::SparseSet<std::shared_ptr<ShotContact>> contacts;
};

struct ShotContact: StgIntersectionObject {
  static auto GrazePayload(ScriptClientBase& script, auto const& contacts) {
    std::vector<double> ids;
    std::vector<value>  positions;
    for (auto const& contact: contacts) {
      double xy[]{contact->GetPositionX(), contact->GetPositionY()};
      ids.push_back(contact->GetObjectID());
      positions.push_back(script.CreateRealArrayValue(xy));
    }
    return std::array{
      script.CreateRealValue(double(ids.size())),
      script.CreateRealArrayValue(ids),
      script.CreateValueArrayValue(positions)
    };
  }

  ShotContact(StgStageScriptObjectManager& owner, int key);
  bool   live() const;
  void   retire();
  int    GetObjectID();
  bool   IsValidGraze();
  double GetPositionX();
  double GetPositionY();
  double GetDamage();
  bool   IsSpellFactor();
  bool   IsEraseShot();
  void
  Intersect(std::shared_ptr<StgIntersectionTarget> const& own, std::shared_ptr<StgIntersectionTarget> const& other);

 private:
  StgStageScriptObjectManager* world{};
  int                          id{};
  engine::world::Handle        ticket{};
  double                       x{}, y{}, damage{};
  bool                         spell{}, erase{};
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
  StgShotManager(StgStageController* stageController);
  void Work();
  void Render(int targetPriority);
  void RegistIntersectionTarget();
  void AddShot(ShotView obj);

  StgShotDataList* GetPlayerShotDataList() { return listPlayerShotData_.get(); }

  StgShotDataList* GetEnemyShotDataList() { return listEnemyShotData_.get(); }

  bool LoadPlayerShotData(std::wstring const& path, bool bReload = false);
  bool LoadEnemyShotData(std::wstring const& path, bool bReload = false);
  RECT GetShotAutoDeleteClipRect();

  struct AreaRequest {
    int    type{}, action{}, owner{}, cx{}, cy{};
    double radius{};
  };

  void             DeleteInCircle(AreaRequest request);
  std::vector<int> GetShotIdInCircle(int typeOnwer, int cx, int cy, int radius);
  int              GetShotCount(int typeOnwer);

  int GetShotCountAll() { return static_cast<int>(listObj_.size()); }

  int                delay_blend = DirectGraphics::MODE_BLEND_NONE;
  [[nodiscard]] auto visible_priorities() const -> RenderPriorities;
  void               SetDeleteEventEnableByType(int type, bool bEnable);
  bool               IsDeleteEventEnable(int bit);

  bool EventsEnabled() const { return listDeleteEventEnable_.any(); }

 protected:
  StgStageController*              stageController_{};
  std::unique_ptr<StgShotDataList> listPlayerShotData_;
  std::unique_ptr<StgShotDataList> listEnemyShotData_;

  struct Registration {
    int                   id{};
    engine::world::Handle ticket{};
  };

  std::vector<Registration>        listObj_;
  std::bitset<BIT_EV_DELETE_COUNT> listDeleteEventEnable_;
};

class StgShotDataList {
 public:
  enum : std::uint8_t {
    RENDER_TYPE_COUNT = 6,
    RENDER_ALPHA      = 0,
    RENDER_ADD_RGB,
    RENDER_ADD_ARGB,
    RENDER_MULTIPLY,
    RENDER_SUBTRACT,
    RENDER_INV_DESTRGB,
  };

 public:
  StgShotDataList();

  int GetTextureCount() { return static_cast<int>(listTexture_.size()); }

  std::shared_ptr<Texture> const& GetTexture(int index) {
    static std::shared_ptr<Texture> const empty;
    return index >= 0 && std::cmp_less(index, listTexture_.size()) ? listTexture_[index] : empty;
  }

  StgShotRenderer* GetRenderer(RendererKey key) {
    auto const index = key.texture;
    auto*      list  = GetRendererList(key.blend);
    return list && index >= 0 && std::cmp_less(index, list->size()) ? (*list)[index].get() : nullptr;
  }

  std::vector<std::unique_ptr<StgShotRenderer>>* GetRendererList(int typeRender) {
    return typeRender >= 0 && typeRender < RENDER_TYPE_COUNT ? &listRenderer_[typeRender] : nullptr;
  }

  std::shared_ptr<StgShotData> GetData(int id) {
    return (id >= 0 && std::cmp_less(id, listData_.size())) ? listData_[id] : nullptr;
  }

  bool AddShotDataList(std::wstring const& path, bool bReload);

 private:
  engine::stg::ShotDataTable                                 table_;
  std::set<std::wstring>                                     listReadPath_;
  std::vector<std::shared_ptr<Texture>>                      listTexture_;
  std::vector<std::vector<std::unique_ptr<StgShotRenderer>>> listRenderer_;
  std::vector<std::shared_ptr<StgShotData>>                  listData_;
};

class StgShotData {
 public:
  auto const& entry() const { return *entry_; }

  StgShotData(StgShotDataList* owner, std::shared_ptr<engine::stg::ShotDataEntry const> entry):
    listShotData_(owner), entry_(std::move(entry)) {}

  int GetTextureIndex() { return entry_->texture_index; }

  int GetRenderType() { return entry_->render_blend; }

  int GetDelayRenderType() { return entry_->delay_render_blend; }

  RECT GetRect(int frame) {
    auto r = entry_->rect_at(frame);
    return {r.left, r.top, r.right, r.bottom};
  }

  RECT GetDelayRect() {
    auto r = entry_->delay_rect;
    return {r.left, r.top, r.right, r.bottom};
  }

  int GetAlpha() { return entry_->alpha; }

  D3DCOLOR GetDelayColor() { return entry_->delay_color; }

  auto GetIntersectionCircleList() { return &entry_->collisions; }

  double GetAngularVelocityMin() { return entry_->angular_velocity_rand_min; }

  double GetAngularVelocityMax() { return entry_->angular_velocity_rand_max; }

  bool IsFixedAngle() { return entry_->fixed_angle; }

  std::shared_ptr<Texture> const& GetTexture();
  StgShotRenderer*                GetRenderer();
  StgShotRenderer*                GetRenderer(int type);
  StgShotRenderer*                GetRendererFromGraphicsBlendType(int blendType);

 private:
  StgShotDataList*                                  listShotData_{};
  std::shared_ptr<engine::stg::ShotDataEntry const> entry_;
};

class StgShotRenderer: public RenderBatch {
 public:
  engine::stg::QuadBatchBuilder batch;

  int GetVertexCount() { return int(batch.vertices.size()); }

  void Render();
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
  StgStageController*          stageController_{};
  int                          idObject_{};
  unsigned                     row;
  Columns&                     data;
  ShotView(StgStageScriptObjectManager& manager, int id);

  auto operator->() { return this; }

  bool valid() const;
  bool IsDeleted() const;
  bool IsActive() const;

  int GetObjectID() const { return idObject_; }

  int          GetRenderPriorityI();
  MotionState* motion();

  double GetPositionX() { return motion()->GetPositionX(); }

  double GetPositionY() { return motion()->GetPositionY(); }

  double GetDirectionAngle() { return motion()->GetDirectionAngle(); }

  void SetX(double x) {
    motion()->SetPositionX(x);
    if (form() == Beam::loose) data.lasers.tail_x[slot()] = x;
  }

  void SetY(double y) {
    motion()->SetPositionY(y);
    if (form() == Beam::loose) data.lasers.tail_y[slot()] = y;
  }

  auto RegisterTarget() -> collision::OwnerRef;
  void RegistIntersectionTarget();
  void RenderOnShotManager(engine::math::Mat4& mat);
  void Intersect(
    std::shared_ptr<StgIntersectionTarget> const& ownTarget,
    std::shared_ptr<StgIntersectionTarget> const& otherTarget
  );
  void GetIntersectionTargetList(StgShapes& out);
  void SetShotDataID(int id);
  void AddShot(int frame, int id, int radius, int angle);

  void SetFadeDelete() {
    if (data.fade[row] < 0) data.fade[row] = ShotView::FRAME_FADEDELETE;
  }

  void         ConvertToItem();
  void         DeleteImmediate();
  void         check_end(bool clock);
  void         Work();
  void         stage_SendDeleteEvent(int bit, std::optional<POINT> snapshot = {});
  StgShotData* stage_GetShotData();
  void         stage_AddIntersectionRelativeTarget();
  void         stage_AddReservedShotWork();

  int GetOwnerType() const { return data.side[row]; }

  void SetOwnerType(int v) { data.side[row] = v; }

  int GetDelay() const { return data.delay[row]; }

  void SetDelay(int v) { data.delay[row] = v; }

  int GetSourceBlendType() const { return data.source_blend[row]; }

  void SetSourceBlendType(int v) { data.source_blend[row] = v; }

  double GetLife() const { return data.life[row]; }

  void SetLife(double v) { data.life[row] = v; }

  double GetDamage() const { return data.damage[row]; }

  void SetDamage(double v) { data.damage[row] = v; }

  int GetShotDataID() const { return data.image[row]; }

  bool IsEraseShot() const { return data.rules[row].erase; }

  void SetEraseShot(bool v) { data.rules[row].erase = v; }

  bool IsSpellFactor() const { return data.rules[row].spell; }

  void SetSpellFactor(bool v) { data.rules[row].spell = v; }

  bool IsAutoDelete() const { return data.rules[row].clip; }

  void SetAutoDelete(bool v) { data.rules[row].clip = v; }

  void SetUserIntersectionMode(bool v) { data.rules[row].custom = v; }

  void SetIntersectionEnable(bool v) { data.rules[row].collision = v; }

  void SetItemChangeEnable(bool v) { data.rules[row].convert = v; }

  void SetAutoDeleteFrame(int n) { data.expiry[row] = n; }
};
class StgItemDataList;
class StgStageScriptObjectManager;
class StgItemData;
class StgItemRenderer;

class StgItemManager {
 public:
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

  StgItemManager(StgStageController* stageController);
  void Work();
  void Render(int targetPriority);
  int  CreateItem(int type, std::int64_t owner = -1, bool active = true);
  void AddItem(int id);
  void Bonus(Position point);

  StgStageScriptObjectManager& Objects() { return *objects_; }

  void Tick(int id);
  void Clip(int id);

  struct ImageSelection {
    int id{}, image{};
  };

  void SetImage(ImageSelection selection);

  int GetItemCount() { return static_cast<int>(listObj_.size()); }

  SpriteList2D* GetItemRenderer() { return listSpriteItem_.get(); }

  SpriteList2D* GetDigitRenderer() { return listSpriteDigit_.get(); }

  [[nodiscard]] auto visible_priorities() const -> RenderPriorities;

  StgItemDataList* GetItemDataList() { return listItemData_.get(); }

  bool LoadItemData(std::wstring const& path, bool bReload = false);
  void CollectItemsAll();
  void CollectItemsByType(int type);
  void CollectItemsInCircle(DxCircle circle);
  void CancelCollectItems();

  bool IsDefaultBonusItemEnable() { return bDefaultBonusItemEnable_; }

  void SetDefaultBonusItemEnable(bool bEnable) { bDefaultBonusItemEnable_ = bEnable; }

 private:
  StgStageController*              stageController_{};
  std::unique_ptr<SpriteList2D>    listSpriteItem_;
  std::unique_ptr<SpriteList2D>    listSpriteDigit_;
  std::unique_ptr<StgItemDataList> listItemData_;

  struct Registration {
    int                   id{};
    engine::world::Handle ticket{};
  };

  std::vector<Registration>    listObj_;
  StgStageScriptObjectManager* objects_{};
  void                         Collect(int id);
  void                         Draw(int id, engine::math::Mat4 mat);
  void                         DrawUser(int id, engine::math::Mat4 mat);
  void                         stage_NotifyEventToPlayerScript(std::span<value const> args);
  void                         stage_NotifyEventToItemScript(std::span<value const> args);
  engine::stg::Collection      collection_;
  bool                         bDefaultBonusItemEnable_{};
};

class StgItemDataList {
 public:
  enum : std::uint8_t {
    RENDER_TYPE_COUNT = 3,
    RENDER_ALPHA      = 0,
    RENDER_ADD_RGB,
    RENDER_ADD_ARGB,
  };

 public:
  StgItemDataList();

  int GetTextureCount() { return static_cast<int>(listTexture_.size()); }

  std::shared_ptr<Texture> const& GetTexture(int index) {
    static std::shared_ptr<Texture> const empty;
    return index >= 0 && std::cmp_less(index, listTexture_.size()) ? listTexture_[index] : empty;
  }

  StgItemRenderer* GetRenderer(RendererKey key) {
    auto const index = key.texture;
    auto*      list  = GetRendererList(key.blend);
    return list && index >= 0 && std::cmp_less(index, list->size()) ? (*list)[index].get() : nullptr;
  }

  std::vector<std::unique_ptr<StgItemRenderer>>* GetRendererList(int typeRender) {
    return typeRender >= 0 && typeRender < RENDER_TYPE_COUNT ? &listRenderer_[typeRender] : nullptr;
  }

  std::shared_ptr<StgItemData> GetData(int id) {
    return (id >= 0 && std::cmp_less(id, listData_.size())) ? listData_[id] : nullptr;
  }

  bool AddItemDataList(std::wstring const& path, bool bReload);

 private:
  engine::stg::ItemDataTable                                 table_;
  std::set<std::wstring>                                     listReadPath_;
  std::vector<std::shared_ptr<Texture>>                      listTexture_;
  std::vector<std::vector<std::unique_ptr<StgItemRenderer>>> listRenderer_;
  std::vector<std::shared_ptr<StgItemData>>                  listData_;
};

class StgItemData {
 public:
  auto const& entry() const { return *entry_; }

  StgItemData(StgItemDataList* owner, std::shared_ptr<engine::stg::ItemDataEntry const> entry):
    listItemData_(owner), entry_(std::move(entry)) {}

  int GetTextureIndex() { return entry_->texture_index; }

  int GetItemType() { return entry_->type_item; }

  int GetRenderType() { return entry_->render_blend; }

  RECT GetRect(int frame) {
    auto r = entry_->rect_at(frame);
    return {r.left, r.top, r.right, r.bottom};
  }

  RECT GetOut() {
    auto r = entry_->out_rect;
    return {r.left, r.top, r.right, r.bottom};
  }

  int GetAlpha() { return entry_->alpha; }

  std::shared_ptr<Texture> const& GetTexture();
  StgItemRenderer*                GetRenderer();
  StgItemRenderer*                GetRenderer(int type);

 private:
  StgItemDataList*                                  listItemData_{};
  std::shared_ptr<engine::stg::ItemDataEntry const> entry_;
};

class StgItemRenderer: public RenderBatch {
 public:
  engine::stg::QuadBatchBuilder batch;

  int GetVertexCount() { return int(batch.vertices.size()); }

  void Render();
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
  explicit StgPlayerObject(StgStageController* stageController);
  ~StgPlayerObject();
  StgPlayerObject(StgPlayerObject const&)            = delete;
  StgPlayerObject(StgPlayerObject&&)                 = delete;
  StgPlayerObject& operator=(StgPlayerObject const&) = delete;
  StgPlayerObject& operator=(StgPlayerObject&&)      = delete;

  void Clear() { ClearIntersectionRelativeTarget(); }

  void SetScript(StgStagePlayerScript* script) { script_ = script; }

  void simulate();
  void Move();
  void Intersect(
    std::shared_ptr<StgIntersectionTarget> const& ownTarget,
    std::shared_ptr<StgIntersectionTarget> const& otherTarget
  );
  void CallSpell();

  std::shared_ptr<StgPlayerInformation> GetPlayerInformation() { return infoPlayer_; }

  void SetPlayerInformation(std::shared_ptr<StgPlayerInformation> info) { infoPlayer_ = std::move(info); }

  std::shared_ptr<StgPlayerSpellManageObject> GetSpellManageObject() { return objSpell_; }

  StgStagePlayerScript* GetPlayerScript() { return script_; }

  std::shared_ptr<StgPlayerObject> GetOwnObject();

  double GetX() { return posX_; }

  double GetY() { return posY_; }

  double GetFastSpeed() { return core_.fast_speed; }

  void SetFastSpeed(double speed) { core_.fast_speed = speed; }

  double GetSlowSpeed() { return core_.slow_speed; }

  void SetSlowSpeed(double speed) { core_.slow_speed = speed; }

  RECT GetClip() {
    auto c = core_.clip;
    return {c.left, c.top, c.right, c.bottom};
  }

  void SetClip(RECT r) { core_.clip = {int(r.left), int(r.top), int(r.right), int(r.bottom)}; }

  int GetState() { return int(core_.state); }

  int GetDownStateFrame() { return core_.down_state_frame; }

  void SetDownStateFrame(int frame) { core_.down_state_frame = frame; }

  int GetRebirthFrame() { return infoPlayer_->GetRebirthFrame(); }

  void SetRebirthFrameMax(int frame) { core_.rebirth_max = frame; }

  void SetRebirthFrame(int frame) { infoPlayer_->SetRebirthFrame(frame); }

  void SetRebirthLossFrame(int frame) { core_.rebirth_loss_frame = frame; }

  double GetItemIntersectionRadius() { return core_.item_radius; }

  void SetItemIntersectionRadius(double r) { core_.item_radius = r; }

  double GetLife() { return infoPlayer_->GetLife(); }

  void SetLife(double life) { infoPlayer_->SetLife(life); }

  double GetSpell() { return infoPlayer_->GetSpell(); }

  void SetSpell(double spell) { infoPlayer_->SetSpell(spell); }

  double GetPower() { return infoPlayer_->GetPower(); }

  void SetPower(double power) { infoPlayer_->SetPower(power); }

  int GetInvincibilityFrame() { return core_.invincibility_frame; }

  void SetInvincibilityFrame(int frame) { core_.invincibility_frame = frame; }

  int GetAutoItemCollectY() { return core_.auto_collect_line; }

  void SetAutoItemCollectY(int y) { core_.auto_collect_line = y; }

  bool IsPermitShot();

  void SetForbidShot(bool bForbid) { core_.forbid_shot = bForbid; }

  bool IsPermitSpell();

  void SetForbidSpell(bool bForbid) { core_.forbid_spell = bForbid; }

  bool IsWaitLastSpell();

 protected:
  void                                        stage_InitializeRebirth();
  void                                        stage_Move();
  void                                        stage_AddIntersection();
  bool                                        stage_IsValidSpell();
  StgStageController*                         stageController_{};
  StgStagePlayerScript*                       script_{};
  std::shared_ptr<StgPlayerInformation>       infoPlayer_;
  std::shared_ptr<StgPlayerSpellManageObject> objSpell_;
  engine::stg::PlayerCore                     core_;
  std::vector<std::shared_ptr<ShotContact>>   listGrazedShot_;
};

class StgIntersectionTarget_Player: public StgIntersectionTarget_Circle {
 public:
  explicit StgIntersectionTarget_Player(bool bGraze) {
    player_target_ = true;
    typeTarget_    = TYPE_PLAYER;
    bGraze_        = bGraze;
  }

  bool IsGraze() { return bGraze_; }

 private:
  bool bGraze_{};
};

class StgPlayerSpellManageObject: public DxScriptObjectBase {
 public:
  StgPlayerSpellManageObject() { bVisible_ = false; }
};

class StgPlayerSpellObject: public DxScriptPrimitiveObject2D, public StgIntersectionObject {
 public:
  StgPlayerSpellObject(StgStageController* stageController);
  void simulate();
  void Intersect(
    std::shared_ptr<StgIntersectionTarget> const& ownTarget,
    std::shared_ptr<StgIntersectionTarget> const& otherTarget
  );

  double GetDamage() { return damage_; }

  void SetDamage(double damage) { damage_ = damage; }

  bool IsEraseShot() { return bEraseShot_; }

  void SetEraseShot(bool b) { bEraseShot_ = b; }

  double GetLife() { return life_; }

  void SetLife(double life) { life_ = life; }

 protected:
  StgStageController* stageController_{};
  double              damage_{};
  bool                bEraseShot_{};
  double              life_{};
};
class StgUserExtendSceneScriptManager;

class StgUserExtendScene:
  public engine::stg::ExtensionController<StgSystemController, StgUserExtendSceneScriptManager> {
 public:
  using ExtensionController::ExtensionController;
  void Work();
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
  void                             Work();
  void                             Render();
  std::shared_ptr<ManagedScript>   create_script(int type);
  void                             CallScriptFinalizeAll();
  value                            GetResultValue();
  bool                             IsRealValue(value val);

 protected:
  StgSystemController*                   systemController_{};
  std::shared_ptr<DxScriptObjectManager> objectManager_;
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
  StgStageController(StgSystemController* systemController);
  ~StgStageController();
  StgStageController(StgStageController const&)            = delete;
  StgStageController(StgStageController&&)                 = delete;
  StgStageController& operator=(StgStageController const&) = delete;
  StgStageController& operator=(StgStageController&&)      = delete;
  void                Initialize(std::shared_ptr<StgStageStartData> const& startData);
  void                CloseScene();
  void                Work();
  void                Render();
  void                RenderToTransitionTexture();

  std::shared_ptr<StgStageScriptObjectManager> GetMainObjectManager() { return objectManagerMain_; }

  StgStageScriptManager* GetScriptManagerP() { return scriptManager_.get(); }

  std::shared_ptr<StgStageScriptManager> GetScriptManagerR() { return scriptManager_; }

  StgEnemyManager* GetEnemyManager() { return enemyManager_.get(); }

  StgShotManager* GetShotManager() { return shotManager_.get(); }

  StgItemManager* GetItemManager() { return itemManager_.get(); }

  StgIntersectionManager* GetIntersectionManager() { return intersectionManager_.get(); }

  StgPauseScene* GetPauseManager() const noexcept { return pauseManager_.get(); }

  std::shared_ptr<DxScriptObjectBase> GetMainRenderObject(int idObject);
  std::shared_ptr<StgPlayerObject>    GetPlayerObject();

  StgSystemController* GetSystemController() { return systemController_; }

  std::shared_ptr<StgSystemInformation> GetSystemInformation() { return infoSystem_; }

  std::shared_ptr<StgStageInformation> GetStageInformation() { return infoStage_; }

  KeyReplayManager* GetKeyReplayManager() const noexcept { return keyReplayManager_.get(); }

  std::shared_ptr<PseudoSlowInformation> GetSlowInformation() { return infoSlow_; }

 private:
  void                                         stage_SetupReplayTargetCommonDataArea(std::int64_t idScript);
  StgSystemController*                         systemController_{};
  std::shared_ptr<StgSystemInformation>        infoSystem_;
  std::shared_ptr<StgStageInformation>         infoStage_;
  std::shared_ptr<PseudoSlowInformation>       infoSlow_;
  std::unique_ptr<StgPauseScene>               pauseManager_;
  std::unique_ptr<KeyReplayManager>            keyReplayManager_;
  std::shared_ptr<StgStageScriptObjectManager> objectManagerMain_;
  std::shared_ptr<StgStageScriptManager>       scriptManager_;
  std::unique_ptr<StgEnemyManager>             enemyManager_;
  std::unique_ptr<StgShotManager>              shotManager_;
  std::unique_ptr<StgItemManager>              itemManager_;
  std::unique_ptr<StgIntersectionManager>      intersectionManager_;
};

class StgStageInformation: public engine::stg::StageInformation<RECT> {
 public:
  StgStageInformation();
  void SetStgFrameRect(RECT value, bool reset = true);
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
  int  GetFps();
  bool IsValidFrame(int target);
  void Next();
  void AddSlow(int fps, int owner, int target);
  void RemoveSlow(int owner, int target);

 private:
  engine::stg::PseudoSlowInformation slow_;
};

class StgPackageController:
  public engine::stg::PackageController<StgSystemController, StgPackageScriptManager, StgPackageInformation> {
 public:
  using PackageController::PackageController;
  void Initialize();
  void RenderToTransitionTexture();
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

  using StgSystemRuntime::StartStgScene;
  void Start(std::shared_ptr<ScriptInformation> infoPlayer, std::shared_ptr<ReplayInformation> const& infoReplay);
  void Work();
  void Render();
  void RenderScriptObject();
  void RenderScriptObject(int priMin, int priMax);
  void StartStgScene(std::shared_ptr<StgStageStartData> const& startData);
  std::shared_ptr<ReplayInformation> CreateReplayInformation();

 public:
  std::optional<Callback<void()>> ended, retry_handler;

  void DoEnd() {
    if (ended) (*ended)();
  }

  void DoRetry() {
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
