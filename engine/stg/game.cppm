export module dnc.engine.stg.game;
import std;
export import dnc.engine.runtime.dx;
export import dnc.engine.stg.system;
export import dnc.engine.stg.information;
export import dnc.engine.stg.library;
export import dnc.engine.stg.records;
export import dnc.engine.stg.motion;
export import dnc.engine.stg.collision;
export import dnc.engine.stg.actors;
export import dnc.engine.stg.shots;
export import dnc.engine.stg.items;
export import dnc.engine.stg.data;
export import dnc.engine.stg.controller;
export import dnc.engine.stg.session;
export import dnc.engine.script.stg_control_bindings;
export import dnc.engine.script.stg_stage_bindings;
export import dnc.engine.script.stg_package_bindings;
import dnc.engine.runtime.sound;
import dnc.engine.runtime.vfs_host;
import dnc.engine.core.record;
import dnc.engine.core.utility;
import dnc.engine.ecs;
import dnc.engine.jobs;
import dnc.engine.simd;
import dnc.engine.collision;
import dnc.engine.script.vm;
import dnc.engine.script.adapter;
import dnc.engine.math;
import dnc.engine.stg.metadata;
import dnc.engine.geometry;
import dnc.engine.render_types;
import dnc.engine.vfs;

export namespace engine::stg::game {
static_assert(std::is_polymorphic_v<runtime::ScriptClientBase>);
using ScriptCommonData        = runtime::ScriptCommonData;
using ScriptCommonDataManager = runtime::ScriptCommonDataManager;
using runtime::ScriptClientBase;
using runtime::value;
using script::NumericBinding;
using script::real_descriptor;
double object_leaf(NumericBinding, void*, double const*, world::SlotGuard*, unsigned);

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

  virtual void Work() { Work(ManagedScript::TYPE_ALL); }

  void SetError(std::wstring message) {
    if (on_error) (*on_error)(message);
    registry_.set_error(std::move(message));
  }

  virtual bool IsError() { return registry_.failed(); }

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
  virtual ~StgMoveObject()                       = default;

  virtual void stage_Move() { MotionState::stage_Move(); }
};

static_assert(!std::is_polymorphic_v<MotionState>);
class StgControlScript;

class StgControlScriptManager: public ScriptManager {};
struct StgControlPorts;
FileManager* stg_files(StgControlScript&);

class StgControlScript:
  public ManagedScript,
  public engine::script::StgControlBindings<StgControlScript, StgControlPorts> {
  friend engine::script::StgControlBindings<StgControlScript, StgControlPorts>;
  friend StgControlScriptManager;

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
  void                           Work() override;
  virtual void                   Render();
  std::shared_ptr<ManagedScript> create_script(int type);

  std::shared_ptr<DxScriptObjectManager> GetObjectManager() { return objectManager_; }

 protected:
  StgSystemController*                   systemController_{};
  std::shared_ptr<DxScriptObjectManager> objectManager_;
};
struct StgPackagePorts;

class StgPackageScript:
  public StgControlScript,
  public engine::script::StgPackageBindings<StgPackageScript, StgPackagePorts> {
  friend engine::script::StgPackageBindings<StgPackageScript, StgPackagePorts>;

 public:
  enum : std::uint8_t {
    TYPE_PACKAGE_MAIN,
    STAGE_STATE_FINISHED,
  };

 public:
  StgPackageScript(StgPackageController* packageController);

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

  bool IsError() override;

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
struct StgStagePorts;

class StgStageScript: public StgControlScript, public engine::script::StgStageBindings<StgStageScript, StgStagePorts> {
  friend engine::script::StgStageBindings<StgStageScript, StgStagePorts>;
  friend StgStageScriptManager;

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

 protected:
  StgStageController* stageController_{};
};

class StgStageSystemScript: public StgStageScript {
 public:
  StgStageSystemScript(StgStageController* stageController);
};

class StgStageItemScript: public StgStageScript {
 public:
  enum : std::uint16_t {
    EV_GET_ITEM = 1100,
  };

 public:
  StgStageItemScript(StgStageController* stageController);
};

class StgStageShotScript:
  public StgStageScript,
  public engine::script::StgStageShotBindings<StgStageShotScript, StgStagePorts> {
  friend engine::script::StgStageShotBindings<StgStageShotScript, StgStagePorts>;

 public:
 public:
  StgStageShotScript(StgStageController* stageController);
};

class StgStagePlayerScript:
  public StgStageScript,
  public engine::script::StgStagePlayerBindings<StgStagePlayerScript, StgStagePorts> {
  friend engine::script::StgStagePlayerBindings<StgStagePlayerScript, StgStagePorts>;

 public:
  enum : std::uint16_t {
    EV_REQUEST_SPELL = 1000,
    EV_GRAZE,
    EV_HIT,
  };

 public:
  StgStagePlayerScript(StgStageController* stageController);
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
  friend class StgStageScriptObjectManager;

 public:
  virtual ~StgIntersectionObject()                               = default;
  StgIntersectionObject()                                        = default;
  StgIntersectionObject(StgIntersectionObject const&)            = delete;
  StgIntersectionObject(StgIntersectionObject&&)                 = delete;
  StgIntersectionObject& operator=(StgIntersectionObject const&) = delete;
  StgIntersectionObject& operator=(StgIntersectionObject&&)      = delete;
  virtual void
  Intersect(std::shared_ptr<StgIntersectionTarget> ownTarget, std::shared_ptr<StgIntersectionTarget> otherTarget) = 0;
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

  [[nodiscard]] virtual auto as_enemy() noexcept -> StgEnemyObject* { return nullptr; }

  [[nodiscard]] virtual auto as_dx_object() noexcept -> DxScriptObjectBase* { return nullptr; }

  [[nodiscard]] virtual auto as_shot_contact() noexcept -> ShotContact* { return nullptr; }

  [[nodiscard]] virtual auto as_player_spell() noexcept -> StgPlayerSpellObject* { return nullptr; }

  int GetDxScriptObjectID();

 protected:
  StgComponent<StgHitboxes> boxes_;
};

class StgIntersectionTarget {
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
  virtual ~StgIntersectionTarget()                               = default;
  StgIntersectionTarget(StgIntersectionTarget const&)            = delete;
  StgIntersectionTarget(StgIntersectionTarget&&)                 = delete;
  StgIntersectionTarget& operator=(StgIntersectionTarget const&) = delete;
  StgIntersectionTarget& operator=(StgIntersectionTarget&&)      = delete;

  [[nodiscard]] virtual auto as_player_target() noexcept -> StgIntersectionTarget_Player* { return nullptr; }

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
  ~StgEnemyObject() override;
  StgEnemyObject(StgEnemyObject const&)            = delete;
  StgEnemyObject(StgEnemyObject&&)                 = delete;
  StgEnemyObject& operator=(StgEnemyObject const&) = delete;
  StgEnemyObject& operator=(StgEnemyObject&&)      = delete;
  virtual void    simulate();
  virtual void    Activate();
  void            Intersect(
    std::shared_ptr<StgIntersectionTarget> ownTarget,
    std::shared_ptr<StgIntersectionTarget> otherTarget
  ) override;

  virtual void ClearEnemyObject() { ClearIntersectionRelativeTarget(); }

  virtual void RegistIntersectionTarget();

  std::shared_ptr<StgEnemyObject> GetOwnObject();

  double GetLife() { return core_.life; }

  void SetLife(double life) { core_.life = life; }

  void AddLife(double inc) { core_.add_life(inc); }

  struct DamageRates {
    double shot{}, spell{};
  };

  auto as_enemy() noexcept -> StgEnemyObject* override { return this; }

  auto as_dx_object() noexcept -> DxScriptObjectBase* override { return this; }

  void SetDamageRate(DamageRates rates) {
    auto [rateShot, rateSpell] = rates;
    core_.rate_damage_shot     = rateShot;
    core_.rate_damage_spell    = rateSpell;
  }

  double GetShotDamageRate() { return core_.rate_damage_shot; }

  double GetSpellDamageRate() { return core_.rate_damage_spell; }

  int GetIntersectedPlayerShotCount() { return core_.intersected_player_shot_count; }

 protected:
  void                   stage_Move() override;
  virtual void           stage_AddRelativeIntersection();
  StgStageController*    stageController_{};
  engine::stg::EnemyCore core_;
};

class StgEnemyBossObject: public StgEnemyObject {
 public:
  explicit StgEnemyBossObject(StgStageController* stageController);
  ~StgEnemyBossObject() override;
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
  virtual void simulate();
  virtual void Activate();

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

  auto as_shot_contact() noexcept -> ShotContact* override { return this; }

  virtual void retire() {}

  virtual int    GetObjectID()   = 0;
  virtual bool   IsValidGraze()  = 0;
  virtual double GetPositionX()  = 0;
  virtual double GetPositionY()  = 0;
  virtual double GetDamage()     = 0;
  virtual bool   IsSpellFactor() = 0;
  virtual bool   IsEraseShot()   = 0;
};

using StgShotObject = ShotContact;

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

  int               delay_blend = DirectGraphics::MODE_BLEND_NONE;
  std::vector<bool> GetValidRenderPriorityList();
  void              SetDeleteEventEnableByType(int type, bool bEnable);
  bool              IsDeleteEventEnable(int bit);

  bool EventsEnabled() const { return listDeleteEventEnable_.any(); }

 protected:
  StgStageController*              stageController_{};
  std::shared_ptr<StgShotDataList> listPlayerShotData_;
  std::shared_ptr<StgShotDataList> listEnemyShotData_;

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

  std::shared_ptr<StgShotRenderer> GetRenderer(RendererKey key) {
    auto const index = key.texture;
    auto*      list  = GetRendererList(key.blend);
    return list && index >= 0 && std::cmp_less(index, list->size()) ? (*list)[index] : nullptr;
  }

  std::vector<std::shared_ptr<StgShotRenderer>>* GetRendererList(int typeRender) {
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
  std::vector<std::vector<std::shared_ptr<StgShotRenderer>>> listRenderer_;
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

  std::vector<bool> GetValidRenderPriorityList();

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
  std::shared_ptr<SpriteList2D>    listSpriteItem_;
  std::shared_ptr<SpriteList2D>    listSpriteDigit_;
  std::shared_ptr<StgItemDataList> listItemData_;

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

  std::shared_ptr<StgItemRenderer> GetRenderer(RendererKey key) {
    auto const index = key.texture;
    auto*      list  = GetRendererList(key.blend);
    return list && index >= 0 && std::cmp_less(index, list->size()) ? (*list)[index] : nullptr;
  }

  std::vector<std::shared_ptr<StgItemRenderer>>* GetRendererList(int typeRender) {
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
  std::vector<std::vector<std::shared_ptr<StgItemRenderer>>> listRenderer_;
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
  ~StgPlayerObject() override;
  StgPlayerObject(StgPlayerObject const&)            = delete;
  StgPlayerObject(StgPlayerObject&&)                 = delete;
  StgPlayerObject& operator=(StgPlayerObject const&) = delete;
  StgPlayerObject& operator=(StgPlayerObject&&)      = delete;

  void Clear() { ClearIntersectionRelativeTarget(); }

  auto as_dx_object() noexcept -> DxScriptObjectBase* override { return this; }

  void SetScript(StgStagePlayerScript* script) { script_ = script; }

  virtual void simulate();
  void         Move();
  void         Intersect(
    std::shared_ptr<StgIntersectionTarget> ownTarget,
    std::shared_ptr<StgIntersectionTarget> otherTarget
  ) override;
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
  void                                        stage_Move() override;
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
  StgIntersectionTarget_Player(bool bGraze) {
    typeTarget_ = TYPE_PLAYER;
    bGraze_     = bGraze;
  }

  [[nodiscard]] auto as_player_target() noexcept -> StgIntersectionTarget_Player* override { return this; }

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
  virtual void simulate();
  void         Intersect(
    std::shared_ptr<StgIntersectionTarget> ownTarget,
    std::shared_ptr<StgIntersectionTarget> otherTarget
  ) override;

  auto as_dx_object() noexcept -> DxScriptObjectBase* override { return this; }

  auto as_player_spell() noexcept -> StgPlayerSpellObject* override { return this; }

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
  void                             Work() override;
  virtual void                     Render();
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
 public:
  StgPauseSceneScript(StgSystemController* controller);
};
class StgEndScript;

class StgEndScene: public StgUserExtendScene {
 public:
  StgEndScene(StgSystemController* controller);
};

class StgEndSceneScript: public StgUserExtendSceneScript {
 public:
  StgEndSceneScript(StgSystemController* controller);
};
class StgReplaySaveScript;

class StgReplaySaveScene: public StgUserExtendScene {
 public:
  StgReplaySaveScene(StgSystemController* controller);
};

class StgReplaySaveScript: public StgUserExtendSceneScript {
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

  std::shared_ptr<StgPauseScene> GetPauseManager() { return pauseManager_; }

  std::shared_ptr<DxScriptObjectBase> GetMainRenderObject(int idObject);
  std::shared_ptr<StgPlayerObject>    GetPlayerObject();

  StgSystemController* GetSystemController() { return systemController_; }

  std::shared_ptr<StgSystemInformation> GetSystemInformation() { return infoSystem_; }

  std::shared_ptr<StgStageInformation> GetStageInformation() { return infoStage_; }

  std::shared_ptr<KeyReplayManager> GetKeyReplayManager() { return keyReplayManager_; }

  std::shared_ptr<PseudoSlowInformation> GetSlowInformation() { return infoSlow_; }

 private:
  void                                         stage_SetupReplayTargetCommonDataArea(std::int64_t idScript);
  StgSystemController*                         systemController_{};
  std::shared_ptr<StgSystemInformation>        infoSystem_;
  std::shared_ptr<StgStageInformation>         infoStage_;
  std::shared_ptr<PseudoSlowInformation>       infoSlow_;
  std::shared_ptr<StgPauseScene>               pauseManager_;
  std::shared_ptr<KeyReplayManager>            keyReplayManager_;
  std::shared_ptr<StgStageScriptObjectManager> objectManagerMain_;
  std::shared_ptr<StgStageScriptManager>       scriptManager_;
  std::shared_ptr<StgEnemyManager>             enemyManager_;
  std::shared_ptr<StgShotManager>              shotManager_;
  std::shared_ptr<StgItemManager>              itemManager_;
  std::shared_ptr<StgIntersectionManager>      intersectionManager_;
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
