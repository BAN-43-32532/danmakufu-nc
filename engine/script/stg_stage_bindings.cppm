export module dnc.engine.script.stg_stage_bindings;
import std;
import dnc.engine.script.dx_bindings;
import dnc.engine.script.vm;
import dnc.engine.script;
import dnc.engine.math;
import dnc.engine.runtime.host;
import dnc.engine.collision;
import dnc.engine.stg.actors;
import dnc.engine.stg.motion;

import dnc.engine.world;

export namespace engine::script {
struct TargetPosition {
  int x{}, y{};
};

[[nodiscard]] auto target_distance(TargetPosition point, TargetPosition origin) noexcept -> std::int64_t;

inline constexpr std::array stg_stage_constants{
  dx_constant<640>("SCREEN_WIDTH"),
  dx_constant<480>("SCREEN_HEIGHT"),
  dx_constant<4>("TYPE_ALL"),
  dx_constant<5>("TYPE_SHOT"),
  dx_constant<6>("TYPE_CHILD"),
  dx_constant<7>("TYPE_IMMEDIATE"),
  dx_constant<8>("TYPE_FADE"),
  dx_constant<3>("TYPE_ITEM"),
  dx_constant<0>("STATE_NORMAL"),
  dx_constant<1>("STATE_HIT"),
  dx_constant<2>("STATE_DOWN"),
  dx_constant<3>("STATE_END"),
  dx_constant<-65536>("ITEM_1UP"),
  dx_constant<-65535>("ITEM_1UP_S"),
  dx_constant<-65534>("ITEM_SPELL"),
  dx_constant<-65533>("ITEM_SPELL_S"),
  dx_constant<-65532>("ITEM_POWER"),
  dx_constant<-65531>("ITEM_POWER_S"),
  dx_constant<-65530>("ITEM_POINT"),
  dx_constant<-65529>("ITEM_POINT_S"),
  dx_constant<0>("ITEM_USER"),
  dx_constant<2>("ITEM_MOVE_DOWN"),
  dx_constant<3>("ITEM_MOVE_TOPLAYER"),
  dx_constant<100>("OBJ_PLAYER"),
  dx_constant<101>("OBJ_SPELL_MANAGE"),
  dx_constant<102>("OBJ_SPELL"),
  dx_constant<103>("OBJ_ENEMY"),
  dx_constant<104>("OBJ_ENEMY_BOSS"),
  dx_constant<105>("OBJ_ENEMY_BOSS_SCENE"),
  dx_constant<106>("OBJ_SHOT"),
  dx_constant<107>("OBJ_LOOSE_LASER"),
  dx_constant<108>("OBJ_STRAIGHT_LASER"),
  dx_constant<109>("OBJ_CURVE_LASER"),
  dx_constant<110>("OBJ_ITEM"),
  dx_constant<111>("INFO_LIFE"),
  dx_constant<112>("INFO_DAMAGE_RATE_SHOT"),
  dx_constant<113>("INFO_DAMAGE_RATE_SPELL"),
  dx_constant<114>("INFO_SHOT_HIT_COUNT"),
  dx_constant<115>("INFO_TIMER"),
  dx_constant<116>("INFO_TIMERF"),
  dx_constant<117>("INFO_ORGTIMERF"),
  dx_constant<118>("INFO_IS_SPELL"),
  dx_constant<119>("INFO_IS_LAST_SPELL"),
  dx_constant<120>("INFO_IS_DURABLE_SPELL"),
  dx_constant<121>("INFO_SPELL_SCORE"),
  dx_constant<122>("INFO_REMAIN_STEP_COUNT"),
  dx_constant<123>("INFO_ACTIVE_STEP_LIFE_COUNT"),
  dx_constant<124>("INFO_ACTIVE_STEP_TOTAL_MAX_LIFE"),
  dx_constant<125>("INFO_ACTIVE_STEP_TOTAL_LIFE"),
  dx_constant<126>("INFO_ACTIVE_STEP_LIFE_RATE_LIST"),
  dx_constant<127>("INFO_IS_LAST_STEP"),
  dx_constant<128>("INFO_PLAYER_SHOOTDOWN_COUNT"),
  dx_constant<129>("INFO_PLAYER_SPELL_COUNT"),
  dx_constant<130>("INFO_CURRENT_LIFE"),
  dx_constant<131>("INFO_CURRENT_LIFE_MAX"),
  dx_constant<132>("INFO_ITEM_SCORE"),
  dx_constant<133>("INFO_RECT"),
  dx_constant<134>("INFO_DELAY_COLOR"),
  dx_constant<135>("INFO_BLEND"),
  dx_constant<136>("INFO_COLLISION"),
  dx_constant<137>("INFO_COLLISION_LIST"),
  dx_constant<1>("EV_REQUEST_LIFE"),
  dx_constant<2>("EV_REQUEST_TIMER"),
  dx_constant<3>("EV_REQUEST_IS_SPELL"),
  dx_constant<4>("EV_REQUEST_IS_LAST_SPELL"),
  dx_constant<5>("EV_REQUEST_IS_DURABLE_SPELL"),
  dx_constant<6>("EV_REQUEST_SPELL_SCORE"),
  dx_constant<7>("EV_REQUEST_REPLAY_TARGET_COMMON_AREA"),
  dx_constant<8>("EV_TIMEOUT"),
  dx_constant<9>("EV_START_BOSS_SPELL"),
  dx_constant<10>("EV_GAIN_SPELL"),
  dx_constant<11>("EV_START_BOSS_STEP"),
  dx_constant<12>("EV_END_BOSS_STEP"),
  dx_constant<13>("EV_PLAYER_SHOOTDOWN"),
  dx_constant<14>("EV_PLAYER_SPELL"),
  dx_constant<15>("EV_PLAYER_REBIRTH"),
  dx_constant<16>("EV_PAUSE_ENTER"),
  dx_constant<17>("EV_PAUSE_LEAVE"),
  dx_constant<21>("TARGET_ALL"),
  dx_constant<22>("TARGET_ENEMY"),
  dx_constant<23>("TARGET_PLAYER"),
  dx_constant<-16777216>("NO_CHANGE")
};

template<class Host, class Ports>
class StgStageBindings {
  auto self_stage() noexcept -> Host& { return *static_cast<Host*>(this); }

 public:
  template<class T, class P = Ports>
  using Ref = typename P::template Ref<T>;
  template<class T, class P = Ports>
  using Local = typename P::template Local<T>;
  template<class T, class P = Ports>
  using Weak = typename P::template Weak<T>;

  template<bool X, bool Y>
  void move_write(int id, std::array<double, 2> coords) {
    if (self_stage().objManager_ == nullptr) return;
    auto [x, y]       = coords;
    auto&      world  = self_stage().stage_objects();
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

  double move_read(int id, auto getter) {
    if (self_stage().objManager_ == nullptr) return {};
    auto* motion = self_stage().stage_objects().Movement(id);
    return motion ? getter(*motion) : 0.;
  }

  struct Pattern {
    int    id{}, delay{};
    double first{}, second{}, a{}, b{}, limit{}, extra{};
    int    shot{};
  };

  template<bool xy, int form>
  void plan_motion(Pattern input) {
    if (self_stage().objManager_ == nullptr) return;
    auto [id, delay, first, second, a, b, limit, extra, shot] = input;
    auto* motion                                              = self_stage().stage_objects().Movement(id);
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

  template<class Action>
  void shot_call(int id, Action action) {
    if (self_stage().objManager_ == nullptr) return;
    typename Host::ShotViewType shot(self_stage().stage_objects(), id);
    if (shot.valid()) action(shot);
  }

  template<class Getter>
  auto shot_read(VirtualMachine& vm, int id, Getter get) -> ScriptValue {
    if (self_stage().objManager_ == nullptr) return {};
    typename Host::ShotViewType shot(self_stage().stage_objects(), id);
    if (!shot.valid()) return {};
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(number<int>(get(shot))));
  }

  static double CreateNormalShot(Host* script, double const* args) {
    using StgStageController          = typename Ports::StgStageController;
    using ShotView                    = typename Host::ShotViewType;
    using StgStageScriptObjectManager = typename Ports::StgStageScriptObjectManager;
    if (!script || !args || !script->stageController_ || script->objManager_ == nullptr) return Host::ID_INVALID;
    StgStageController* stageController = script->stageController_;

    auto* shots = stageController->GetShotManager();
    if (!shots) return Host::ID_INVALID;
    auto&    world = static_cast<StgStageScriptObjectManager&>(script->Objects());
    int      id    = world.AddNormal(script->GetScriptID());
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      shots->AddShot(obj);
      double posX      = args[0];
      double posY      = args[1];
      double speed     = args[2];
      double angle     = args[3];
      int    idShot    = number<int>(args[4]);
      int    delay     = number<int>(args[5]);
      int    typeOwner = script->GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

      obj->SetX(posX);
      obj->SetY(posY);
      obj.motion()->SetSpeed(speed);
      obj.motion()->SetDirectionAngle(angle);
      obj->SetOwnerType(typeOwner);
      obj->SetShotDataID(idShot);
      obj->SetDelay(delay);
    }

    return id;
  }

  struct ItemRequest {
    bool                              custom{};
    int                               type{}, x{}, y{}, score{};
    std::optional<std::array<int, 2>> target{};
  };

  int create_item(ItemRequest request) {
    using StgItemManager                     = typename Ports::StgItemManager;
    using StgMovePattern                     = stg::MovePattern;
    using POINT                              = typename Ports::POINT;
    auto [custom, type, x, y, score, target] = request;
    if (!self_stage().stageController_) return Host::ID_INVALID;
    if (!self_stage().CheckRunInMainThread()) return Host::ID_INVALID;
    auto* items = self_stage().stageController_->GetItemManager();
    if (!items) return Host::ID_INVALID;
    auto id = items->CreateItem(custom ? StgItemManager::ITEM_USER : type, self_stage().GetScriptID());
    if (id != Host::ID_INVALID) {
      auto objects = self_stage().stageController_->GetMainObjectManager();
      if (objects == nullptr) return Host::ID_INVALID;
      auto* mover = objects->Movement(id);
      if (!mover) return Host::ID_INVALID;
      if (!mover->GetPattern()) return Host::ID_INVALID;
      mover->SetPositionX(x);
      mover->SetPositionY(y);
      objects->items_.score[objects->Index(id)] = score;
      auto dest = target ? POINT{(*target)[0], (*target)[1]} : POINT{x, number<int>(double(y) - 128)};
      mover->GetPattern()->SetToPosition({double(dest.x), double(dest.y)});
      if (custom) {
        items->SetImage({id, type});
        mover = objects->Movement(id);
        if (!mover || !mover->GetPattern()) return Host::ID_INVALID;
        mover->GetPattern()->SetItemMoveType(StgMovePattern::MOVE_TOPOSITION_A);
      }
    }
    return id;
  }

  template<class P = Ports>
  auto collision_state(int id) -> typename P::IntersectionState* {
    if (self_stage().objManager_ == nullptr) return nullptr;
    using StgIntersectionObject       = typename Ports::StgIntersectionObject;
    using StgStageScriptObjectManager = typename Ports::StgStageScriptObjectManager;

    auto& world = static_cast<StgStageScriptObjectManager&>(self_stage().Objects());
    if (!world.Shot(id)) return Ports::template cast<StgIntersectionObject>(world.GetObjectPointer(id));
    if (auto* hit = world.Hit(id, false).get()) return hit;
    return world.Extras().records.find(id);
  }

  auto Func_SaveCommonDataAreaToReplayFile(std::wstring const& name) -> bool {
    using ReplayInformation       = typename Ports::ReplayInformation;
    using ScriptCommonData        = typename Ports::ScriptCommonData;
    using ScriptCommonDataManager = typename Ports::ScriptCommonDataManager;
    using StgStageInformation     = typename Ports::StgStageInformation;
    if (!self_stage().stageController_) return {};
    Ref<StgStageInformation> infoStage = self_stage().stageController_->GetStageInformation();
    if (infoStage == nullptr) return {};
    std::shared_ptr<typename ReplayInformation::StageData> replayStageData   = infoStage->GetReplayData();
    ScriptCommonDataManager*                               commonDataManager = self_stage().GetCommonDataManager();
    if (commonDataManager == nullptr) return {};

    if (infoStage->IsReplay()) {
      self_stage().RaiseError(L"call only in normal play (not replay)");
      return {};
    }

    std::string                       area        = to_mbcs(name);
    std::shared_ptr<ScriptCommonData> commonDataO = commonDataManager->GetData(area);
    if (commonDataO == nullptr) return false;

    std::shared_ptr<ScriptCommonData> commonDataS = std::make_unique<ScriptCommonData>();
    if (commonDataS == nullptr) return {};
    commonDataS->Copy(commonDataO);
    replayStageData->SetCommonData(area, commonDataS);

    return true;
  }

  auto Func_LoadCommonDataAreaFromReplayFile(std::wstring const& name) -> bool {
    using ReplayInformation       = typename Ports::ReplayInformation;
    using ScriptCommonData        = typename Ports::ScriptCommonData;
    using ScriptCommonDataManager = typename Ports::ScriptCommonDataManager;
    using StgStageInformation     = typename Ports::StgStageInformation;
    if (!self_stage().stageController_) return {};
    Ref<StgStageInformation> infoStage = self_stage().stageController_->GetStageInformation();
    if (infoStage == nullptr) return {};
    std::shared_ptr<typename ReplayInformation::StageData> replayStageData   = infoStage->GetReplayData();
    ScriptCommonDataManager*                               commonDataManager = self_stage().GetCommonDataManager();
    if (commonDataManager == nullptr) return {};

    if (!infoStage->IsReplay()) {
      self_stage().RaiseError(L"call only in replay");
      return {};
    }

    std::string                       area        = to_mbcs(name);
    std::shared_ptr<ScriptCommonData> commonDataS = replayStageData->GetCommonData(area);
    if (commonDataS == nullptr) return false;

    std::shared_ptr<ScriptCommonData> commonDataO = std::make_unique<ScriptCommonData>();
    if (commonDataO == nullptr) return {};
    commonDataO->Copy(commonDataS);
    commonDataManager->SetData(area, commonDataO);

    return true;
  }

  auto Func_GetMainStgScriptPath() -> std::wstring {
    using PathProperty      = typename Ports::PathProperty;
    using ScriptInformation = typename Ports::ScriptInformation;
    if (!self_stage().stageController_) return {};
    auto const stage_info = self_stage().stageController_->GetStageInformation();
    if (stage_info == nullptr) return {};
    std::shared_ptr<ScriptInformation> infoMain = stage_info->GetMainScriptInformation();
    if (infoMain == nullptr) return {};

    std::wstring path = infoMain->GetScriptPath();
    path              = PathProperty::GetUnique(path);

    return path;
  }

  auto Func_GetMainStgScriptDirectory() -> std::wstring {
    using PathProperty      = typename Ports::PathProperty;
    using ScriptInformation = typename Ports::ScriptInformation;
    if (!self_stage().stageController_) return {};
    auto const stage_info = self_stage().stageController_->GetStageInformation();
    if (stage_info == nullptr) return {};
    std::shared_ptr<ScriptInformation> infoMain = stage_info->GetMainScriptInformation();
    if (infoMain == nullptr) return {};

    std::wstring path = infoMain->GetScriptPath();
    path              = PathProperty::GetUnique(path);

    std::wstring dir = PathProperty::GetFileDirectory(path);

    return dir;
  }

  struct SetStgFrameArgs {
    using Signature = Parameters<double, double, double, double, int, int>;
    double left{};
    double top{};
    double right{};
    double bottom{};
    int    min{};
    int    max{};
  };

  auto Func_SetStgFrame(SetStgFrameArgs params) -> void {
    auto& [left, top, right, bottom, min, max] = params;
    using StgStageInformation                  = typename Ports::StgStageInformation;
    using RECT                                 = typename Ports::RECT;
    if (!self_stage().stageController_) return;
    RECT rect{};
    rect.left   = number<int>(left);
    rect.top    = number<int>(top);
    rect.right  = number<int>(right);
    rect.bottom = number<int>(bottom);

    Ref<StgStageInformation> stageInfo = self_stage().stageController_->GetStageInformation();
    if (stageInfo == nullptr) return;
    stageInfo->SetStgFrameRect(rect);
    stageInfo->SetStgFrameMinPriority(min);
    stageInfo->SetStgFrameMaxPriority(max);
  }

  [[nodiscard]] bool valid_priority(int priority) {
    if (priority < 0 || self_stage().objManager_ == nullptr) return false;
    return priority < self_stage().objManager_->GetRenderBucketCapacity();
  }

  auto Func_SetItemRenderPriorityI(int pri) -> void {
    using StgStageInformation = typename Ports::StgStageInformation;
    if (!self_stage().stageController_) return;
    Ref<StgStageInformation> info = self_stage().stageController_->GetStageInformation();
    if (info == nullptr) return;

    if (info != nullptr && valid_priority(pri)) info->SetItemObjectPriority(pri);
  }

  auto Func_SetShotRenderPriorityI(int pri) -> void {
    using StgStageInformation = typename Ports::StgStageInformation;
    if (!self_stage().stageController_) return;
    Ref<StgStageInformation> info = self_stage().stageController_->GetStageInformation();
    if (info == nullptr) return;

    if (info != nullptr && valid_priority(pri)) info->SetShotObjectPriority(pri);
  }

  auto Func_GetStgFrameRenderPriorityMinI() -> double {
    if (!self_stage().stageController_) return {};
    auto const stage_info = self_stage().stageController_->GetStageInformation();
    if (stage_info == nullptr) return {};
    double res = stage_info->GetStgFrameMinPriority();
    return res;
  }

  auto Func_GetStgFrameRenderPriorityMaxI() -> double {
    if (!self_stage().stageController_) return {};
    auto const stage_info = self_stage().stageController_->GetStageInformation();
    if (stage_info == nullptr) return {};
    double res = stage_info->GetStgFrameMaxPriority();
    return res;
  }

  auto Func_GetItemRenderPriorityI() -> double {
    if (!self_stage().stageController_) return {};
    auto const stage_info = self_stage().stageController_->GetStageInformation();
    if (stage_info == nullptr) return {};
    double res = stage_info->GetItemObjectPriority();
    return res;
  }

  auto Func_GetShotRenderPriorityI() -> double {
    if (!self_stage().stageController_) return {};
    auto const stage_info = self_stage().stageController_->GetStageInformation();
    if (stage_info == nullptr) return {};
    double res = stage_info->GetShotObjectPriority();
    return res;
  }

  auto Func_GetPlayerRenderPriorityI() -> double {
    if (self_stage().objManager_ == nullptr) return {};
    using StgPlayerObject             = typename Ports::StgPlayerObject;
    using StgStageScriptObjectManager = typename Ports::StgStageScriptObjectManager;

    Ref<StgStageScriptObjectManager> objectManager = self_stage().GetStgObjectManager();
    if (objectManager == nullptr) return {};
    int idObjPlayer = objectManager->GetPlayerObjectID();

    double           res = 30;
    StgPlayerObject* obj = Ports::template cast<StgPlayerObject>(self_stage().GetObjectPointer(idObjPlayer));
    if (obj != nullptr) {
      double pri    = obj->GetRenderPriority();
      int    vacket = objectManager->GetRenderBucketCapacity();
      res           = pri * (vacket - 1);
    }
    return res;
  }

  auto Func_GetCameraFocusPermitPriorityI() -> double {
    if (!self_stage().stageController_) return {};
    auto const stage_info = self_stage().stageController_->GetStageInformation();
    if (stage_info == nullptr) return {};
    double res = stage_info->GetCameraFocusPermitPriority();
    return res;
  }

  auto Func_CloseStgScene() -> void {
    using StgStageInformation = typename Ports::StgStageInformation;

    if (!self_stage().stageController_) return;

    Ref<StgStageInformation> info = self_stage().stageController_->GetStageInformation();
    if (info == nullptr) return;
    info->SetEnd();
  }

  auto Func_GetReplayFps() -> double {
    using ReplayInformation   = typename Ports::ReplayInformation;
    using StgStageInformation = typename Ports::StgStageInformation;
    if (!self_stage().stageController_) return {};
    Ref<StgStageInformation> infoStage = self_stage().stageController_->GetStageInformation();
    if (infoStage == nullptr) return {};

    int fps = 0;
    if (infoStage->IsReplay()) {
      std::shared_ptr<typename ReplayInformation::StageData> replayStageData = infoStage->GetReplayData();
      int                                                    frame           = infoStage->GetCurrentFrame();
      fps = number<int>(replayStageData->GetFramePerSecond(frame));
    }

    return number<double>(fps);
  }

  auto Func_GetPlayerObjectID() -> double {
    using StgStageScriptObjectManager = typename Ports::StgStageScriptObjectManager;

    Ref<StgStageScriptObjectManager> objectManager = self_stage().GetStgObjectManager();
    if (objectManager == nullptr) return {};
    double res = objectManager->GetPlayerObjectID();
    return res;
  }

  struct SetPlayerSpeedArgs {
    using Signature = Parameters<double, double>;
    double speedFast{};
    double speedSlow{};
  };

  auto Func_SetPlayerSpeed(SetPlayerSpeedArgs params) -> void {
    auto& [speedFast, speedSlow] = params;
    using StgPlayerObject        = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetFastSpeed(speedFast);
    obj->SetSlowSpeed(speedSlow);
  }

  struct SetPlayerClipArgs {
    using Signature = Parameters<double, double, double, double>;
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_SetPlayerClip(SetPlayerClipArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [left, top, right, bottom]  = params;
    using StgPlayerObject             = typename Ports::StgPlayerObject;
    using StgStageScriptObjectManager = typename Ports::StgStageScriptObjectManager;
    using RECT                        = typename Ports::RECT;

    Ref<StgStageScriptObjectManager> objectManager = self_stage().GetStgObjectManager();
    if (objectManager == nullptr) return;
    int idObjPlayer = objectManager->GetPlayerObjectID();

    StgPlayerObject* obj = Ports::template cast<StgPlayerObject>(self_stage().GetObjectPointer(idObjPlayer));
    if (obj == nullptr) return;

    RECT rect{};
    rect.left   = number<int>(left);
    rect.top    = number<int>(top);
    rect.right  = number<int>(right);
    rect.bottom = number<int>(bottom);
    obj->SetClip(rect);
  }

  auto Func_SetPlayerLife(double life) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetLife(life);
  }

  auto Func_SetPlayerSpell(double spell) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetSpell(spell);
  }

  auto Func_SetPlayerPower(double power) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetPower(power);
  }

  auto Func_SetPlayerInvincibilityFrame(int invi) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetInvincibilityFrame(invi);
  }

  auto Func_SetPlayerDownStateFrame(int frame) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetDownStateFrame(frame);
  }

  auto Func_SetPlayerRebirthFrame(int frame) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetRebirthFrame(frame);
    obj->SetRebirthFrameMax(frame);
  }

  auto Func_SetPlayerRebirthLossFrame(int frame) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetRebirthLossFrame(frame);
  }

  auto Func_SetPlayerAutoItemCollectLine(int posY) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetAutoItemCollectY(posY);
  }

  auto Func_SetForbidPlayerShot(bool bForbid) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetForbidShot(bForbid);
  }

  auto Func_SetForbidPlayerSpell(bool bForbid) -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return;
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    if (obj == nullptr) return;

    obj->SetForbidSpell(bForbid);
  }

  auto Func_GetPlayerX() -> double {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    double                 res = obj != nullptr ? obj->GetX() : 0;
    return res;
  }

  auto Func_GetPlayerY() -> double {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    double                 res = obj != nullptr ? obj->GetY() : 0;
    return res;
  }

  auto Func_GetPlayerState() -> double {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    double                 res = obj != nullptr ? obj->GetState() : StgPlayerObject::STATE_END;
    return res;
  }

  auto Func_GetPlayerSpeed() -> std::vector<double> {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();

    std::vector<double> listValue;
    listValue.push_back(obj->GetFastSpeed());
    listValue.push_back(obj->GetSlowSpeed());

    return listValue;
  }

  auto Func_GetPlayerClip() -> std::vector<double> {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    using RECT            = typename Ports::RECT;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();

    RECT                clip = obj->GetClip();
    std::vector<double> listValue;
    listValue.push_back(clip.left);
    listValue.push_back(clip.top);
    listValue.push_back(clip.right);
    listValue.push_back(clip.bottom);

    return listValue;
  }

  auto Func_GetPlayerLife() -> double {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    double                 res = obj != nullptr ? obj->GetLife() : 0;
    return res;
  }

  auto Func_GetPlayerSpell() -> double {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    double                 res = obj != nullptr ? obj->GetSpell() : 0;
    return res;
  }

  auto Func_GetPlayerPower() -> double {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    double                 res = obj != nullptr ? obj->GetPower() : 0;
    return res;
  }

  auto Func_GetPlayerInvincibilityFrame() -> double {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    double                 res = obj != nullptr ? obj->GetInvincibilityFrame() : 0;
    return res;
  }

  auto Func_GetPlayerDownStateFrame() -> double {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    double                 res = obj != nullptr ? obj->GetDownStateFrame() : 0;
    return res;
  }

  auto Func_GetPlayerRebirthFrame() -> double {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    double                 res = obj != nullptr ? obj->GetRebirthFrame() : 0;
    return res;
  }

  auto Func_GetAngleToPlayer(int id) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> objPlayer = self_stage().stageController_->GetPlayerObject();
    if (objPlayer == nullptr) return -1.0;
    double px = objPlayer->GetPositionX();
    double py = objPlayer->GetPositionY();

    math::Vec3 pos;
    if (!self_stage().Objects().Position(id, pos)) return -1.0;
    double tx = pos.x;
    double ty = pos.y;

    double angle = ::engine::math::atan2(py - ty, px - tx) * 180 / std::numbers::pi;
    return number<double>(angle);
  }

  auto Func_IsPermitPlayerShot() -> bool {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    bool                   res = obj != nullptr ? obj->IsPermitShot() : false;
    return res;
  }

  auto Func_IsPermitPlayerSpell() -> bool {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    bool                   res = obj != nullptr ? obj->IsPermitSpell() : false;
    return res;
  }

  auto Func_IsPlayerLastSpellWait() -> bool {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stage().stageController_) return {};
    Local<StgPlayerObject> obj = self_stage().stageController_->GetPlayerObject();
    bool                   res = obj != nullptr ? obj->IsWaitLastSpell() : false;
    return res;
  }

  auto Func_IsPlayerSpellActive() -> bool {
    using StgPlayerObject            = typename Ports::StgPlayerObject;
    using StgPlayerSpellManageObject = typename Ports::StgPlayerSpellManageObject;
    if (!self_stage().stageController_) return {};
    bool                   res       = false;
    Local<StgPlayerObject> objPlayer = self_stage().stageController_->GetPlayerObject();
    if (objPlayer != nullptr) {
      Local<StgPlayerSpellManageObject> objSpell = objPlayer->GetSpellManageObject();
      res                                        = (objSpell != nullptr && !objSpell->IsDeleted());
    }
    return res;
  }

  auto Func_GetPlayerScriptID() -> double {
    using StgStageScriptManager = typename Ports::StgStageScriptManager;
    if (!self_stage().stageController_) return {};
    StgStageScriptManager* scriptManager = self_stage().stageController_->GetScriptManagerP();

    std::int64_t res = scriptManager->GetPlayerScriptID();
    return static_cast<double>(res);
  }

  auto Func_GetEnemyBossSceneObjectID() -> double {
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;
    using StgEnemyManager         = typename Ports::StgEnemyManager;
    if (!self_stage().stageController_) return {};
    StgEnemyManager* enemyManager = self_stage().stageController_->GetEnemyManager();

    int                            res = Host::ID_INVALID;
    Local<StgEnemyBossSceneObject> obj = enemyManager->GetBossSceneObject();
    if (obj != nullptr && !obj->IsDeleted()) res = obj->GetObjectID();

    return res;
  }

  auto Func_GetEnemyBossObjectID() -> std::vector<double> {
    using StgEnemyBossObject      = typename Ports::StgEnemyBossObject;
    using StgEnemyBossSceneData   = typename Ports::StgEnemyBossSceneData;
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;
    using StgEnemyManager         = typename Ports::StgEnemyManager;
    if (!self_stage().stageController_) return {};
    StgEnemyManager*               enemyManager = self_stage().stageController_->GetEnemyManager();
    Local<StgEnemyBossSceneObject> scene        = enemyManager->GetBossSceneObject();

    std::vector<double> listLD;
    if (scene != nullptr) {
      Local<StgEnemyBossSceneData> data = scene->GetActiveData();
      if (data != nullptr) {
        std::vector<Local<StgEnemyBossObject>> listEnemy = data->GetEnemyObjectList();
        for (int iEnemy = 0; std::cmp_less(iEnemy, listEnemy.size()); iEnemy++) {
          Local<StgEnemyBossObject> obj = listEnemy[iEnemy];
          if (obj->IsDeleted()) continue;
          int id = obj->GetObjectID();
          listLD.push_back(id);
        }
      }
    }

    return listLD;
  }

  auto Func_GetAllEnemyID() -> std::vector<double> {
    using StgEnemyManager = typename Ports::StgEnemyManager;
    using StgEnemyObject  = typename Ports::StgEnemyObject;
    if (!self_stage().stageController_) return {};
    StgEnemyManager* enemyManager = self_stage().stageController_->GetEnemyManager();

    auto& listEnemy = enemyManager->GetEnemyList();

    std::vector<double> listLD;
    auto                itr = listEnemy.begin();
    for (; itr != listEnemy.end(); itr++) {
      Local<StgEnemyObject> obj = (*itr);
      if (obj->IsDeleted()) continue;
      int id = obj->GetObjectID();
      listLD.push_back(id);
    }

    return listLD;
  }

  auto Func_GetIntersectionRegistedEnemyID() -> std::vector<double> {
    using StgIntersectionManager = typename Ports::StgIntersectionManager;
    if (!self_stage().stageController_) return {};
    StgIntersectionManager* interSectionManager = self_stage().stageController_->GetIntersectionManager();
    if (interSectionManager == nullptr) return {};

    std::vector<double> listLD;
    auto const*         listPoint = interSectionManager->GetAllEnemyTargetPoint();
    listLD.reserve(listPoint->size());
    for (std::size_t iPoint = 0; std::cmp_less(iPoint, listPoint->size()); iPoint++) {
      auto const& target = listPoint->at(iPoint);
      int         id     = target.GetObjectID();
      listLD.push_back(id);
    }

    return listLD;
  }

  auto Func_GetAllEnemyIntersectionPosition() -> std::vector<ScriptValue> {
    using StgIntersectionManager = typename Ports::StgIntersectionManager;
    using POINT                  = typename Ports::POINT;
    if (!self_stage().stageController_) return {};
    StgIntersectionManager* interSectionManager = self_stage().stageController_->GetIntersectionManager();
    if (interSectionManager == nullptr) return {};

    std::vector<ScriptValue> listV;
    auto const*              listPoint = interSectionManager->GetAllEnemyTargetPoint();
    for (std::size_t iPoint = 0; std::cmp_less(iPoint, listPoint->size()); iPoint++) {
      auto const&         target = listPoint->at(iPoint);
      POINT               pos{target.x, target.y};
      std::vector<double> listLD;
      listLD.push_back(pos.x);
      listLD.push_back(pos.y);
      ScriptValue v = self_stage().CreateRealArrayValue(listLD);
      listV.push_back(v);
    }
    return listV;
  }

  struct GetEnemyIntersectionPositionArgs {
    using Signature = Parameters<double, double, int>;
    double x{};
    double y{};
    int    countRes{};
  };

  auto Func_GetEnemyIntersectionPosition(GetEnemyIntersectionPositionArgs params) -> std::vector<ScriptValue> {
    auto& [x, y, countRes]       = params;
    using StgIntersectionManager = typename Ports::StgIntersectionManager;
    using POINT                  = typename Ports::POINT;
    if (!self_stage().stageController_) return {};
    StgIntersectionManager* intersectionManager = self_stage().stageController_->GetIntersectionManager();
    if (intersectionManager == nullptr) return {};

    struct SortDistance {
      static std::vector<POINT>
      Sort(int posX, int posY, std::vector<std::int64_t>& listDist, std::vector<POINT>& listRes) {
        if (listDist.size() < 2) return listRes;
        std::ranges::sort(listDist);
        std::vector<POINT>        listResCopy  = listRes;
        std::vector<std::int64_t> listDistCopy = listDist;

        for (int iRes = 0; std::cmp_less(iRes, listResCopy.size()); iRes++) {
          POINT&       pos  = listResCopy[iRes];
          std::int64_t dist = target_distance({pos.x, pos.y}, {posX, posY});
          for (int iDist = 0; std::cmp_less(iDist, listDistCopy.size()); iDist++) {
            if (dist == listDistCopy[iDist]) {
              listRes[iDist]      = pos;
              listDistCopy[iDist] = -1;
              break;
            }
          }
        }

        return listRes;
      }
    };

    int posX = number<int>(x);
    int posY = number<int>(y);

    auto const*               listPoint = intersectionManager->GetAllEnemyTargetPoint();
    std::vector<POINT>        listRes;
    std::vector<std::int64_t> listDist;
    if (countRes > 0) {
      auto const cap = std::min<std::size_t>(listPoint->size(), countRes);
      listRes.reserve(cap + 1);
      listDist.reserve(cap + 1);
    }
    std::size_t iPoint = 0;
    for (iPoint = 0; std::cmp_less(iPoint, listPoint->size()) && countRes > 0; iPoint++) {
      auto const& target = listPoint->at(iPoint);
      POINT       pos{target.x, target.y};
      if (std::cmp_less(listRes.size(), countRes)) {
        listRes.push_back(pos);
        listDist.push_back(target_distance({pos.x, pos.y}, {posX, posY}));

        if (std::cmp_equal(listRes.size(), countRes) && countRes > 1) {
          listRes = SortDistance::Sort(posX, posY, listDist, listRes);
        }
      } else {
        std::int64_t dist  = target_distance({pos.x, pos.y}, {posX, posY});
        std::int64_t worst = listDist.back();
        if (dist >= worst) continue;

        for (int iDist = 0; std::cmp_less(iDist, listDist.size()); iDist++) {
          if (dist < listDist[iDist]) {
            listRes.insert(listRes.begin() + iDist, pos);
            listRes.pop_back();
            listDist.insert(listDist.begin() + iDist, dist);
            listDist.pop_back();
          }
        }
      }
    }

    std::vector<ScriptValue> listV;
    if (listRes.size() > 1) listRes = SortDistance::Sort(posX, posY, listDist, listRes);
    listV.reserve(listRes.size());
    for (iPoint = 0; std::cmp_less(iPoint, listRes.size()); iPoint++) {
      auto const& pos = listRes[iPoint];
      listV.push_back(self_stage().CreateRealArrayValue(std::array{double(pos.x), double(pos.y)}));
    }
    return listV;
  }

  auto Func_GetEnemyIntersectionPositionByIdA1(int id) -> std::vector<ScriptValue> {
    if (self_stage().objManager_ == nullptr) return {};
    using StgEnemyObject         = typename Ports::StgEnemyObject;
    using StgIntersectionManager = typename Ports::StgIntersectionManager;
    using POINT                  = typename Ports::POINT;
    if (!self_stage().stageController_) return {};

    StgEnemyObject* obj = Ports::template cast<StgEnemyObject>(self_stage().GetObjectPointer(id));

    std::vector<ScriptValue> listV;
    if (obj != nullptr) {
      std::map<std::int64_t, POINT> mapPos;
      int                           enemyX = number<int>(obj->GetPositionX());
      int                           enemyY = number<int>(obj->GetPositionY());

      StgIntersectionManager* interSectionManager = self_stage().stageController_->GetIntersectionManager();
      if (interSectionManager == nullptr) return {};
      auto const* listPoint = interSectionManager->GetAllEnemyTargetPoint();
      for (std::size_t iPoint = 0; std::cmp_less(iPoint, listPoint->size()); iPoint++) {
        auto const& target = listPoint->at(iPoint);
        if (target.GetObjectID() != id) continue;

        POINT        pos{target.x, target.y};
        std::int64_t dist = target_distance({pos.x, pos.y}, {enemyX, enemyY});
        mapPos[dist]      = pos;
      }

      for (auto const& pos: mapPos | std::views::values) {
        std::vector<double> listLD;
        listLD.push_back(pos.x);
        listLD.push_back(pos.y);
        ScriptValue v = self_stage().CreateRealArrayValue(listLD);
        listV.push_back(v);
      }
    }

    return listV;
  }

  struct GetEnemyIntersectionPositionByIdA2Args {
    using Signature = Parameters<int, int, int>;
    int id{};
    int tX{};
    int tY{};
  };

  auto Func_GetEnemyIntersectionPositionByIdA2(GetEnemyIntersectionPositionByIdA2Args params)
    -> std::vector<ScriptValue> {
    auto& [id, tX, tY]           = params;
    using StgEnemyObject         = typename Ports::StgEnemyObject;
    using StgIntersectionManager = typename Ports::StgIntersectionManager;
    using POINT                  = typename Ports::POINT;
    if (!self_stage().stageController_) return {};

    StgEnemyObject* obj = Ports::template cast<StgEnemyObject>(self_stage().GetObjectPointer(id));

    std::vector<ScriptValue> listV;
    if (obj != nullptr) {
      std::map<std::int64_t, POINT> mapPos;

      StgIntersectionManager* interSectionManager = self_stage().stageController_->GetIntersectionManager();
      if (interSectionManager == nullptr) return {};
      auto const* listPoint = interSectionManager->GetAllEnemyTargetPoint();
      for (std::size_t iPoint = 0; std::cmp_less(iPoint, listPoint->size()); iPoint++) {
        auto const& target = listPoint->at(iPoint);
        if (target.GetObjectID() != id) continue;

        POINT        pos{target.x, target.y};
        std::int64_t dist = target_distance({pos.x, pos.y}, {tX, tY});
        mapPos[dist]      = pos;
      }

      for (auto const& pos: mapPos | std::views::values) {
        std::vector<double> listLD;
        listLD.push_back(pos.x);
        listLD.push_back(pos.y);
        ScriptValue v = self_stage().CreateRealArrayValue(listLD);
        listV.push_back(v);
      }
    }

    return listV;
  }

  auto Func_LoadEnemyShotData(std::wstring path) -> bool {
    using PathProperty   = typename Ports::PathProperty;
    using StgShotManager = typename Ports::StgShotManager;
    if (!self_stage().stageController_) return {};
    StgShotManager* shotManager = self_stage().stageController_->GetShotManager();
    if (shotManager == nullptr) return {};

    path = PathProperty::GetUnique(path);

    bool res = shotManager->LoadEnemyShotData(path);

    return res;
  }

  auto Func_ReloadEnemyShotData(std::wstring path) -> bool {
    using PathProperty   = typename Ports::PathProperty;
    using StgShotManager = typename Ports::StgShotManager;
    if (!self_stage().stageController_) return {};
    StgShotManager* shotManager = self_stage().stageController_->GetShotManager();
    if (shotManager == nullptr) return {};

    path = PathProperty::GetUnique(path);

    bool res = shotManager->LoadEnemyShotData(path, true);

    return res;
  }

  struct DeleteShotAllArgs {
    using Signature = Parameters<int, int>;
    int typeDel{};
    int typeTo{};
  };

  auto Func_DeleteShotAll(DeleteShotAllArgs params) -> void {
    auto& [typeDel, typeTo] = params;
    using ShotView          = typename Host::ShotViewType;
    using StgShotManager    = typename Ports::StgShotManager;
    if (!self_stage().stageController_) return;
    switch (typeDel) {
    case Host::TYPE_ALL  : typeDel = StgShotManager::DEL_TYPE_ALL; break;
    case Host::TYPE_SHOT : typeDel = StgShotManager::DEL_TYPE_SHOT; break;
    case Host::TYPE_CHILD: typeDel = StgShotManager::DEL_TYPE_CHILD; break;
    }

    switch (typeTo) {
    case Host::TYPE_IMMEDIATE: typeTo = StgShotManager::TO_TYPE_IMMEDIATE; break;
    case Host::TYPE_FADE     : typeTo = StgShotManager::TO_TYPE_FADE; break;
    case Host::TYPE_ITEM     : typeTo = StgShotManager::TO_TYPE_ITEM; break;
    }

    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return;
    manager->DeleteInCircle({typeDel, typeTo, ShotView::OWNER_ENEMY, 0, 0, 256 * 256});
  }

  struct DeleteShotInCircleArgs {
    using Signature = Parameters<int, int, int, int, double>;
    int    typeDel{};
    int    typeTo{};
    int    posX{};
    int    posY{};
    double radius{};
  };

  auto Func_DeleteShotInCircle(DeleteShotInCircleArgs params) -> void {
    auto& [typeDel, typeTo, posX, posY, radius] = params;
    using ShotView                              = typename Host::ShotViewType;
    using StgShotManager                        = typename Ports::StgShotManager;
    if (!self_stage().stageController_) return;
    switch (typeDel) {
    case Host::TYPE_ALL  : typeDel = StgShotManager::DEL_TYPE_ALL; break;
    case Host::TYPE_SHOT : typeDel = StgShotManager::DEL_TYPE_SHOT; break;
    case Host::TYPE_CHILD: typeDel = StgShotManager::DEL_TYPE_CHILD; break;
    }

    switch (typeTo) {
    case Host::TYPE_IMMEDIATE: typeTo = StgShotManager::TO_TYPE_IMMEDIATE; break;
    case Host::TYPE_FADE     : typeTo = StgShotManager::TO_TYPE_FADE; break;
    case Host::TYPE_ITEM     : typeTo = StgShotManager::TO_TYPE_ITEM; break;
    }

    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return;
    manager->DeleteInCircle({typeDel, typeTo, ShotView::OWNER_ENEMY, posX, posY, radius});
  }

  struct CreateShotA1Args {
    using Signature = Parameters<double, double, double, double, double, double>;
    double x{};
    double y{};
    double speed{};
    double angle{};
    double shot{};
    double delay{};
  };

  auto Func_CreateShotA1(CreateShotA1Args params) -> double {
    auto& [x, y, speed, angle, shot, delay] = params;

    double const args[]{x, y, speed, angle, shot, delay};
    return CreateNormalShot(&self_stage(), args);
  }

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

  auto Func_CreateShotA2(CreateShotA2Args params) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [posX, posY, speed, angle, accele, maxSpeed, idShot, delay] = params;
    using ShotView                                                    = typename Host::ShotViewType;
    if (!self_stage().stageController_) return {};
    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return Host::ID_INVALID;
    auto&    world = self_stage().stage_objects();
    int      id    = world.AddNormal(self_stage().GetScriptID());
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      manager->AddShot(obj);
      int typeOwner =
        self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

      obj->SetX(posX);
      obj->SetY(posY);
      obj.motion()->SetSpeed(speed);
      obj.motion()->SetDirectionAngle(angle);
      obj->SetOwnerType(typeOwner);
      obj->SetShotDataID(idShot);
      obj->SetDelay(delay);

      auto* objMove = obj.motion();
      auto* pattern = objMove->GetPattern();
      pattern->SetAcceleration(accele);
      pattern->SetMaxSpeed(maxSpeed);
    }

    return id;
  }

  struct CreateShotOA1Args {
    using Signature = Parameters<int, double, double, int, int>;
    int    tId{};
    double speed{};
    double angle{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateShotOA1(CreateShotOA1Args params) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [tId, speed, angle, idShot, delay] = params;
    using ShotView                           = typename Host::ShotViewType;
    if (!self_stage().stageController_) return {};
    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return Host::ID_INVALID;
    math::Vec3 target;
    if (!self_stage().Objects().Position(tId, target)) return number<double>(Host::ID_INVALID);

    double posX = target.x;
    double posY = target.y;

    auto&    world = self_stage().stage_objects();
    int      id    = world.AddNormal(self_stage().GetScriptID());
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      manager->AddShot(obj);
      int typeOwner =
        self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

      obj->SetX(posX);
      obj->SetY(posY);
      obj.motion()->SetSpeed(speed);
      obj.motion()->SetDirectionAngle(angle);
      obj->SetOwnerType(typeOwner);
      obj->SetShotDataID(idShot);
      obj->SetDelay(delay);
    }

    return id;
  }

  struct CreateShotB1Args {
    using Signature = Parameters<double, double, double, double, int, int>;
    double posX{};
    double posY{};
    double speedX{};
    double speedY{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateShotB1(CreateShotB1Args params) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [posX, posY, speedX, speedY, idShot, delay] = params;
    using ShotView                                    = typename Host::ShotViewType;
    using StgMovePattern                              = stg::MovePattern;
    if (!self_stage().stageController_) return {};
    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return Host::ID_INVALID;
    auto&    world = self_stage().stage_objects();
    int      id    = world.AddNormal(self_stage().GetScriptID());
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      manager->AddShot(obj);
      int typeOwner =
        self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

      obj->SetX(posX);
      obj->SetY(posY);
      obj->SetOwnerType(typeOwner);
      obj->SetShotDataID(idShot);
      obj->SetDelay(delay);

      StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
      pattern.SetSpeedX(speedX);
      pattern.SetSpeedY(speedY);
      obj.motion()->SetPattern(pattern);
    }

    return id;
  }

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

  auto Func_CreateShotB2(CreateShotB2Args params) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [posX, posY, speedX, speedY, accelX, accelY, maxSpeedX, maxSpeedY, idShot, delay] = params;
    using ShotView       = typename Host::ShotViewType;
    using StgMovePattern = stg::MovePattern;
    if (!self_stage().stageController_) return {};
    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return Host::ID_INVALID;
    auto&    world = self_stage().stage_objects();
    int      id    = world.AddNormal(self_stage().GetScriptID());
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      manager->AddShot(obj);
      int typeOwner =
        self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

      obj->SetX(posX);
      obj->SetY(posY);
      obj->SetOwnerType(typeOwner);
      obj->SetShotDataID(idShot);
      obj->SetDelay(delay);

      StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
      pattern.SetSpeedX(speedX);
      pattern.SetSpeedY(speedY);
      pattern.SetAccelerationX(accelX);
      pattern.SetAccelerationY(accelY);
      pattern.SetMaxSpeedX(maxSpeedX);
      pattern.SetMaxSpeedY(maxSpeedY);
      obj.motion()->SetPattern(pattern);
    }

    return id;
  }

  struct CreateShotOB1Args {
    using Signature = Parameters<int, double, double, int, int>;
    int    tId{};
    double speedX{};
    double speedY{};
    int    idShot{};
    int    delay{};
  };

  auto Func_CreateShotOB1(CreateShotOB1Args params) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [tId, speedX, speedY, idShot, delay] = params;
    using ShotView                             = typename Host::ShotViewType;
    using StgMovePattern                       = stg::MovePattern;
    if (!self_stage().stageController_) return {};
    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return Host::ID_INVALID;
    math::Vec3 target;
    if (!self_stage().Objects().Position(tId, target)) return number<double>(Host::ID_INVALID);

    double posX = target.x;
    double posY = target.y;

    auto&    world = self_stage().stage_objects();
    int      id    = world.AddNormal(self_stage().GetScriptID());
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      manager->AddShot(obj);
      int typeOwner =
        self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

      obj->SetX(posX);
      obj->SetY(posY);
      obj->SetOwnerType(typeOwner);
      obj->SetShotDataID(idShot);
      obj->SetDelay(delay);

      StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
      pattern.SetSpeedX(speedX);
      pattern.SetSpeedY(speedY);
      obj.motion()->SetPattern(pattern);
    }

    return id;
  }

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

  auto Func_CreateLooseLaserA1(CreateLooseLaserA1Args params) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [posX, posY, speed, angle, length, width, idShot, delay] = params;
    using ShotView                                                 = typename Host::ShotViewType;
    if (!self_stage().stageController_) return {};
    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return Host::ID_INVALID;
    auto&    world = self_stage().stage_objects();
    int      id    = world.AddNormal(self_stage().GetScriptID(), true, ShotView::Beam::loose);
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      manager->AddShot(obj);
      int typeOwner =
        self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

      obj->SetX(posX);
      obj->SetY(posY);
      obj.motion()->SetSpeed(speed);
      obj.motion()->SetDirectionAngle(angle);
      obj.data.lasers.set_length(obj.slot(), length);
      obj.data.lasers.set_width(obj.slot(), width);
      obj->SetShotDataID(idShot);
      obj->SetDelay(delay);
      obj->SetOwnerType(typeOwner);
    }

    return id;
  }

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

  auto Func_CreateStraightLaserA1(CreateStraightLaserA1Args params) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [posX, posY, angle, length, width, deleteFrame, idShot, delay] = params;
    using ShotView                                                       = typename Host::ShotViewType;
    if (!self_stage().stageController_) return {};
    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return Host::ID_INVALID;
    auto&    world = self_stage().stage_objects();
    int      id    = world.AddNormal(self_stage().GetScriptID(), true, ShotView::Beam::straight);
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      manager->AddShot(obj);
      int typeOwner =
        self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

      obj->SetX(posX);
      obj->SetY(posY);
      obj.data.lasers.direction[obj.slot()] = angle;
      obj.data.lasers.set_length(obj.slot(), length);
      obj.data.lasers.set_width(obj.slot(), width);
      obj->SetAutoDeleteFrame(deleteFrame);
      obj->SetShotDataID(idShot);
      obj->SetDelay(delay);
      obj->SetOwnerType(typeOwner);
    }
    return id;
  }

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

  auto Func_CreateCurveLaserA1(CreateCurveLaserA1Args params) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [posX, posY, speed, angle, length, width, idShot, delay] = params;
    using ShotView                                                 = typename Host::ShotViewType;
    if (!self_stage().stageController_) return {};
    auto* const manager = self_stage().stageController_->GetShotManager();
    if (!manager) return Host::ID_INVALID;
    auto&    world = self_stage().stage_objects();
    int      id    = world.AddNormal(self_stage().GetScriptID(), true, ShotView::Beam::curve);
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      manager->AddShot(obj);
      int typeOwner =
        self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

      obj->SetX(posX);
      obj->SetY(posY);
      obj.motion()->SetSpeed(speed);
      obj.motion()->SetDirectionAngle(angle);
      obj.data.lasers.set_length(obj.slot(), length);
      obj.data.lasers.set_width(obj.slot(), width);
      obj->SetShotDataID(idShot);
      obj->SetDelay(delay);
      obj->SetOwnerType(typeOwner);
    }

    return id;
  }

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

  auto Func_StgStraightLaserA1(StgStraightLaserA1Args params) -> double {
    auto& [posX, posY, angle, length, width, deleteFrame, idShot, delay] = params;
    return Func_CreateStraightLaserA1({posX, posY, angle, length, width, deleteFrame, idShot, delay});
  }

  struct SetShotIntersectionCircleArgs {
    using Signature = Parameters<int, int, int>;
    int px{};
    int py{};
    int radius{};
  };

  auto Func_SetShotIntersectionCircle(SetShotIntersectionCircleArgs params) -> void {
    auto& [px, py, radius]      = params;
    using StgIntersectionTarget = typename Ports::StgIntersectionTarget;
    if (!self_stage().stageController_) return;
    int typeTarget = self_stage().GetScriptType() == Host::TYPE_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT
                                                                       : StgIntersectionTarget::TYPE_ENEMY_SHOT;

    auto* const manager = self_stage().stageController_->GetIntersectionManager();
    if (!manager) return;
    manager->AddTarget(
      collision::Circle{double(px), double(py), double(radius)},
      {0, 0, collision::OwnerKind::detached, static_cast<collision::TargetType>(typeTarget)}
    );
  }

  struct SetShotIntersectionLineArgs {
    using Signature = Parameters<int, int, int, int, int>;
    int px1{};
    int py1{};
    int px2{};
    int py2{};
    int width{};
  };

  auto Func_SetShotIntersectionLine(SetShotIntersectionLineArgs params) -> void {
    auto& [px1, py1, px2, py2, width] = params;
    using StgIntersectionTarget       = typename Ports::StgIntersectionTarget;
    if (!self_stage().stageController_) return;
    int typeTarget = self_stage().GetScriptType() == Host::TYPE_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT
                                                                       : StgIntersectionTarget::TYPE_ENEMY_SHOT;

    auto* const manager = self_stage().stageController_->GetIntersectionManager();
    if (!manager) return;
    manager->AddTarget(
      collision::Segment({double(px1), double(py1)}, {double(px2), double(py2)}, double(width)),
      {0, 0, collision::OwnerKind::detached, static_cast<collision::TargetType>(typeTarget)}
    );
  }

  struct GetShotIdInCircleA1Args {
    using Signature = Parameters<int, int, int>;
    int px{};
    int py{};
    int radius{};
  };

  auto Func_GetShotIdInCircleA1(GetShotIdInCircleA1Args params) -> std::vector<double> {
    auto& [px, py, radius] = params;
    using ShotView         = typename Host::ShotViewType;
    using StgShotManager   = typename Ports::StgShotManager;
    if (!self_stage().stageController_) return {};
    StgShotManager* shotManager = self_stage().stageController_->GetShotManager();
    if (shotManager == nullptr) return {};
    int typeOwner = self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_ENEMY : ShotView::OWNER_PLAYER;

    std::vector<int> listID = shotManager->GetShotIdInCircle(typeOwner, px, py, radius);
    return listID | std::ranges::to<std::vector<double>>();
  }

  struct GetShotIdInCircleA2Args {
    using Signature = Parameters<int, int, int, int>;
    int px{};
    int py{};
    int radius{};
    int target{};
  };

  auto Func_GetShotIdInCircleA2(GetShotIdInCircleA2Args params) -> std::vector<double> {
    auto& [px, py, radius, target] = params;
    using ShotView                 = typename Host::ShotViewType;
    using StgShotManager           = typename Ports::StgShotManager;
    if (!self_stage().stageController_) return {};
    StgShotManager* shotManager = self_stage().stageController_->GetShotManager();
    if (shotManager == nullptr) return {};

    int typeOwner = ShotView::OWNER_NULL;
    switch (target) {
    case Host::TARGET_ALL   : typeOwner = ShotView::OWNER_NULL; break;
    case Host::TARGET_PLAYER: typeOwner = ShotView::OWNER_PLAYER; break;
    case Host::TARGET_ENEMY : typeOwner = ShotView::OWNER_ENEMY; break;
    }

    std::vector<int> listID = shotManager->GetShotIdInCircle(typeOwner, px, py, radius);
    return listID | std::ranges::to<std::vector<double>>();
  }

  auto Func_GetShotDelayRenderBlendType() -> int {
    return self_stage().stageController_ ? self_stage().delay_blend() : 0;
  }

  auto Func_SetShotDelayRenderBlendType(int blend) -> void {
    if (self_stage().stageController_) self_stage().delay_blend() = blend;
  }

  struct set_graze_intervalArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int frames{};
  };

  auto set_graze_interval(set_graze_intervalArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, frames] = params;
    using ShotView     = typename Host::ShotViewType;

    auto& world = self_stage().Objects();
    if (world.Shot(id) && world.shots_.form(world.Index(id)) == ShotView::Beam::normal)
      world.shots_.interval[world.Index(id)] = std::max(1, frames);
  }

  auto Func_GetShotCount(int target) -> double {
    using ShotView       = typename Host::ShotViewType;
    using StgShotManager = typename Ports::StgShotManager;
    if (!self_stage().stageController_) return {};
    StgShotManager* shotManager = self_stage().stageController_->GetShotManager();
    if (shotManager == nullptr) return {};

    int typeOwner = ShotView::OWNER_NULL;
    switch (target) {
    case Host::TARGET_ALL   : typeOwner = ShotView::OWNER_NULL; break;
    case Host::TARGET_PLAYER: typeOwner = ShotView::OWNER_PLAYER; break;
    case Host::TARGET_ENEMY : typeOwner = ShotView::OWNER_ENEMY; break;
    default                 : break;
    }

    int res = shotManager->GetShotCount(typeOwner);
    return res;
  }

  struct SetShotAutoDeleteClipArgs {
    using Signature = Parameters<double, double, double, double>;
    double left{};
    double top{};
    double right{};
    double bottom{};
  };

  auto Func_SetShotAutoDeleteClip(SetShotAutoDeleteClipArgs params) -> void {
    auto& [left, top, right, bottom] = params;
    using StgStageInformation        = typename Ports::StgStageInformation;
    using RECT                       = typename Ports::RECT;
    if (!self_stage().stageController_) return;
    Ref<StgStageInformation> infoStage = self_stage().stageController_->GetStageInformation();
    if (infoStage == nullptr) return;

    RECT rect{};
    rect.left   = number<int>(-left);
    rect.top    = number<int>(-top);
    rect.right  = number<int>(right);
    rect.bottom = number<int>(bottom);
    infoStage->SetShotAutoDeleteClip(rect);
  }

  struct GetShotDataInfoA1Args {
    using Signature = Parameters<VirtualMachine&, int, int, int>;
    VirtualMachine& vm;
    int             idShot{};
    int             target{};
    int             type{};
  };

  auto Func_GetShotDataInfoA1(GetShotDataInfoA1Args params) -> ScriptValue {
    auto& [vm, idShot, target, type] = params;
    using ErrorUtility               = typename Ports::ErrorUtility;
    using StgStageInformation        = typename Ports::StgStageInformation;
    using ColorAccess                = typename Ports::ColorAccess;
    using StgShotData                = typename Ports::StgShotData;
    using StgShotDataList            = typename Ports::StgShotDataList;
    using StgShotManager             = typename Ports::StgShotManager;
    using RECT                       = typename Ports::RECT;
    using D3DCOLOR                   = typename Ports::D3DCOLOR;
    if (!self_stage().stageController_) return {};
    Ref<StgStageInformation> infoStage = self_stage().stageController_->GetStageInformation();
    if (infoStage == nullptr) return {};

    StgShotManager* shotManager = self_stage().stageController_->GetShotManager();
    if (shotManager == nullptr) return {};
    StgShotDataList* dataList =
      (target == Host::TARGET_PLAYER) ? shotManager->GetPlayerShotDataList() : shotManager->GetEnemyShotDataList();

    Local<StgShotData> shotData = nullptr;
    if (dataList != nullptr) shotData = dataList->GetData(idShot);

    if (shotData == nullptr) {
      self_stage().RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
      return {};
    }

    ScriptValue res;
    switch (type) {
    case Host::INFO_RECT: {
      RECT                rect = shotData->GetRect(0);
      std::vector<double> list;
      list.push_back(rect.left);
      list.push_back(rect.top);
      list.push_back(rect.right);
      list.push_back(rect.bottom);
      res = self_stage().CreateRealArrayValue(list);
      break;
    }

    case Host::INFO_DELAY_COLOR: {
      D3DCOLOR color  = shotData->GetDelayColor();
      int      colorR = ColorAccess::GetColorR(color);
      int      colorG = ColorAccess::GetColorG(color);
      int      colorB = ColorAccess::GetColorB(color);

      std::vector<double> list;
      list.push_back(colorR);
      list.push_back(colorG);
      list.push_back(colorB);
      res = self_stage().CreateRealArrayValue(list);
      break;
    }

    case Host::INFO_BLEND: {
      int blendType = shotData->GetRenderType();
      res           = ScriptValue(vm.get_engine()->get_real_type(), number<double>(blendType));
      break;
    }

    case Host::INFO_COLLISION: {
      double      radius     = 0;
      auto const* listCircle = shotData->GetIntersectionCircleList();
      if (listCircle->size() > 0) { radius = listCircle->at(0).radius; }
      res = ScriptValue(vm.get_engine()->get_real_type(), number<double>(radius));
      break;
    }

    case Host::INFO_COLLISION_LIST: {
      auto const*              listCircle = shotData->GetIntersectionCircleList();
      std::vector<ScriptValue> listValue;
      for (int iCircle = 0; std::cmp_less(iCircle, listCircle->size()); iCircle++) {
        auto const&         circle = listCircle->at(iCircle);
        std::vector<double> list;
        list.push_back(circle.radius);
        list.push_back(circle.dx);
        list.push_back(circle.dy);
        ScriptValue val = self_stage().CreateRealArrayValue(list);
        listValue.push_back(val);
      }
      res = self_stage().CreateValueArrayValue(listValue);
      break;
    }
    }

    return res;
  }

  auto Func_StartShotScript(std::wstring path) -> void {
    using PathProperty            = typename Ports::PathProperty;
    using StgStageScriptManager   = typename Ports::StgStageScriptManager;
    using StgControlScriptManager = typename Ports::StgControlScriptManager;
    if (!self_stage().stageController_) return;
    StgStageScriptManager* scriptManager = self_stage().stageController_->GetScriptManagerP();

    if (scriptManager->GetShotScriptID() != StgControlScriptManager::ID_INVALID)
      return self_stage().RaiseError(L"already started shot script");

    path = PathProperty::GetUnique(path);

    std::int64_t idScript = scriptManager->LoadScript(path, Host::TYPE_SHOT);
    scriptManager->StartScript(idScript);
    if (scriptManager->IsError()) return self_stage().RaiseError(scriptManager->LoadError());
    scriptManager->SetShotScriptID(idScript);
  }

  struct CreateItemA1Args {
    using Signature = Parameters<int, int, int, int>;
    int type{};
    int x{};
    int y{};
    int score{};
  };

  auto Func_CreateItemA1(CreateItemA1Args params) -> int {
    auto& [type, x, y, score] = params;

    return create_item({false, type, x, y, score});
  }

  struct CreateItemA2Args {
    using Signature = Parameters<int, int, int, int, int, int>;
    int type{};
    int x{};
    int y{};
    int tx{};
    int ty{};
    int score{};
  };

  auto Func_CreateItemA2(CreateItemA2Args params) -> int {
    auto& [type, x, y, tx, ty, score] = params;
    return create_item({
      false, type, x, y, score, std::array{tx, ty}
    });
  }

  struct CreateItemU1Args {
    using Signature = Parameters<int, int, int, int>;
    int type{};
    int x{};
    int y{};
    int score{};
  };

  auto Func_CreateItemU1(CreateItemU1Args params) -> int {
    auto& [type, x, y, score] = params;

    return create_item({true, type, x, y, score});
  }

  struct CreateItemU2Args {
    using Signature = Parameters<int, int, int, int, int, int>;
    int type{};
    int x{};
    int y{};
    int tx{};
    int ty{};
    int score{};
  };

  auto Func_CreateItemU2(CreateItemU2Args params) -> int {
    auto& [type, x, y, tx, ty, score] = params;
    return create_item({
      true, type, x, y, score, std::array{tx, ty}
    });
  }

  struct CreateItemScoreArgs {
    using Signature = Parameters<double, int, int>;
    double input_score{};
    int    x{};
    int    y{};
  };

  auto Func_CreateItemScore(CreateItemScoreArgs params) -> double {
    auto& [input_score, x, y] = params;
    using StgItemManager      = typename Ports::StgItemManager;
    if (!self_stage().stageController_) return {};
    if (!self_stage().CheckRunInMainThread()) return {};
    auto* stage   = self_stage().stageController_;
    auto  objects = stage->GetMainObjectManager();
    auto* items   = stage->GetItemManager();
    if (objects == nullptr || !items) return Host::ID_INVALID;
    int id = items->CreateItem(StgItemManager::ITEM_SCORE, self_stage().GetScriptID());
    if (id == Host::ID_INVALID) return id;
    auto* move = objects->Movement(id);
    if (!move) return Host::ID_INVALID;
    move->SetPositionX(x);
    move->SetPositionY(y);
    objects->items_.score[objects->Index(id)] = number<std::int64_t>(input_score);
    return double(id);
  }

  auto Func_CollectAllItems() -> void {
    using StgItemManager = typename Ports::StgItemManager;
    if (!self_stage().stageController_) return;
    StgItemManager* itemManager = self_stage().stageController_->GetItemManager();
    if (itemManager == nullptr) return;
    itemManager->CollectItemsAll();
  }

  auto Func_CollectItemsByType(int type) -> void {
    using StgItemManager = typename Ports::StgItemManager;
    if (!self_stage().stageController_) return;
    StgItemManager* itemManager = self_stage().stageController_->GetItemManager();
    if (itemManager == nullptr) return;

    itemManager->CollectItemsByType(type);
  }

  struct CollectItemsInCircleArgs {
    using Signature = Parameters<int, int, int>;
    int cx{};
    int cy{};
    int cr{};
  };

  auto Func_CollectItemsInCircle(CollectItemsInCircleArgs params) -> void {
    auto& [cx, cy, cr]   = params;
    using DxCircle       = typename Ports::DxCircle;
    using StgItemManager = typename Ports::StgItemManager;
    if (!self_stage().stageController_) return;
    StgItemManager* itemManager = self_stage().stageController_->GetItemManager();
    if (itemManager == nullptr) return;

    DxCircle circle(cx, cy, cr);
    itemManager->CollectItemsInCircle(circle);
  }

  auto Func_CancelCollectItems() -> void {
    using StgItemManager = typename Ports::StgItemManager;
    if (!self_stage().stageController_) return;
    StgItemManager* itemManager = self_stage().stageController_->GetItemManager();
    if (itemManager == nullptr) return;

    itemManager->CancelCollectItems();
  }

  auto Func_StartItemScript(std::wstring path) -> void {
    using PathProperty            = typename Ports::PathProperty;
    using StgStageScriptManager   = typename Ports::StgStageScriptManager;
    using StgControlScriptManager = typename Ports::StgControlScriptManager;
    if (!self_stage().stageController_) return;
    StgStageScriptManager* scriptManager = self_stage().stageController_->GetScriptManagerP();

    if (scriptManager->GetItemScriptID() != StgControlScriptManager::ID_INVALID)
      return self_stage().RaiseError(L"already started item script");

    path = PathProperty::GetUnique(path);

    std::int64_t idScript = scriptManager->LoadScript(path, Host::TYPE_ITEM);
    scriptManager->StartScript(idScript);
    if (scriptManager->IsError()) return self_stage().RaiseError(scriptManager->LoadError());
    scriptManager->SetItemScriptID(idScript);
  }

  auto Func_SetDefaultBonusItemEnable(bool bEnable) -> void {
    using StgItemManager = typename Ports::StgItemManager;
    if (!self_stage().stageController_) return;
    StgItemManager* itemManager = self_stage().stageController_->GetItemManager();
    if (itemManager == nullptr) return;

    itemManager->SetDefaultBonusItemEnable(bEnable);
  }

  auto Func_LoadItemData(std::wstring path) -> bool {
    using PathProperty   = typename Ports::PathProperty;
    using StgItemManager = typename Ports::StgItemManager;
    if (!self_stage().stageController_) return {};
    StgItemManager* itemManager = self_stage().stageController_->GetItemManager();
    if (itemManager == nullptr) return {};

    path = PathProperty::GetUnique(path);

    bool res = itemManager->LoadItemData(path);
    return res;
  }

  auto Func_ReloadItemData(std::wstring path) -> bool {
    using PathProperty   = typename Ports::PathProperty;
    using StgItemManager = typename Ports::StgItemManager;
    if (!self_stage().stageController_) return {};
    StgItemManager* itemManager = self_stage().stageController_->GetItemManager();
    if (itemManager == nullptr) return {};

    path = PathProperty::GetUnique(path);

    bool res = itemManager->LoadItemData(path, true);
    return res;
  }

  struct StartSlowArgs {
    using Signature = Parameters<double, int>;
    double selector{};
    int    fps{};
  };

  auto Func_StartSlow(StartSlowArgs params) -> void {
    auto& [selector, fps]       = params;
    using PseudoSlowInformation = typename Ports::PseudoSlowInformation;
    if (!self_stage().stageController_) return;
    (void) selector;

    int slowTarget = PseudoSlowInformation::TARGET_ALL;
    int typeOwner  = self_stage().GetScriptType() == Host::TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER
                                                                       : PseudoSlowInformation::OWNER_ENEMY;

    Ref<PseudoSlowInformation> infoSlow = self_stage().stageController_->GetSlowInformation();
    infoSlow->AddSlow(fps, typeOwner, slowTarget);
  }

  auto Func_StopSlow(double selector) -> void {
    using PseudoSlowInformation = typename Ports::PseudoSlowInformation;
    if (!self_stage().stageController_) return;
    (void) selector;

    int slowTarget = PseudoSlowInformation::TARGET_ALL;
    int typeOwner  = self_stage().GetScriptType() == Host::TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER
                                                                       : PseudoSlowInformation::OWNER_ENEMY;

    Ref<PseudoSlowInformation> infoSlow = self_stage().stageController_->GetSlowInformation();
    infoSlow->RemoveSlow(typeOwner, slowTarget);
  }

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

  auto Func_IsIntersected_Line_Circle(IsIntersected_Line_CircleArgs params) -> bool {
    auto& [x1, y1, x2, y2, width, x, y, radius] = params;
    using DxCircle                              = typename Ports::DxCircle;
    using DxMath                                = typename Ports::DxMath;
    using DxWidthLine                           = typename Ports::DxWidthLine;

    DxWidthLine line(x1, y1, x2, y2, width);

    DxCircle circle(x, y, radius);

    bool res = DxMath::IsIntersected(circle, line);
    return res;
  }

  struct IsIntersected_Obj_ObjArgs {
    using Signature = Parameters<int, int>;
    int id1{};
    int id2{};
  };

  auto Func_IsIntersected_Obj_Obj(IsIntersected_Obj_ObjArgs params) -> bool {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [id1, id2]             = params;
    using ShotView               = typename Host::ShotViewType;
    using StgIntersectionManager = typename Ports::StgIntersectionManager;
    using StgShapes              = typename Ports::StgShapes;

    ShotView obj1(self_stage().stage_objects(), id1);
    if (!obj1.valid()) return false;

    ShotView obj2(self_stage().stage_objects(), id2);
    if (!obj2.valid()) return false;

    StgShapes a, b;
    obj1.GetIntersectionTargetList(a);
    obj2.GetIntersectionTargetList(b);
    return StgIntersectionManager::IsIntersected(a, b);
  }

  struct ObjMove_SetXArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double x{};
  };

  auto Func_ObjMove_SetX(ObjMove_SetXArgs params) -> void {
    auto& [id, x] = params;
    move_write<true, false>(id, {x, 0});
  }

  struct ObjMove_SetYArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double y{};
  };

  auto Func_ObjMove_SetY(ObjMove_SetYArgs params) -> void {
    auto& [id, y] = params;
    move_write<false, true>(id, {0, y});
  }

  struct ObjMove_SetPositionArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double x{};
    double y{};
  };

  auto Func_ObjMove_SetPosition(ObjMove_SetPositionArgs params) -> void {
    auto& [id, x, y] = params;
    move_write<true, true>(id, {x, y});
  }

  struct ObjMove_SetSpeedArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double speed{};
  };

  auto Func_ObjMove_SetSpeed(ObjMove_SetSpeedArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, speed] = params;

    auto* obj = self_stage().stage_objects().Movement(id);
    if (obj) obj->SetSpeed(speed);
  }

  struct ObjMove_SetAngleArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double angle{};
  };

  auto Func_ObjMove_SetAngle(ObjMove_SetAngleArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, angle] = params;

    auto* obj = self_stage().stage_objects().Movement(id);
    if (obj) obj->SetDirectionAngle(angle);
  }

  struct ObjMove_SetAccelerationArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double param{};
  };

  auto Func_ObjMove_SetAcceleration(ObjMove_SetAccelerationArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, param] = params;

    auto* obj = self_stage().stage_objects().Movement(id);
    if (obj) obj->AnglePattern()->SetAcceleration(param);
  }

  struct ObjMove_SetMaxSpeedArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double param{};
  };

  auto Func_ObjMove_SetMaxSpeed(ObjMove_SetMaxSpeedArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, param] = params;

    auto* obj = self_stage().stage_objects().Movement(id);
    if (obj) obj->AnglePattern()->SetMaxSpeed(param);
  }

  struct ObjMove_SetAngularVelocityArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double param{};
  };

  auto Func_ObjMove_SetAngularVelocity(ObjMove_SetAngularVelocityArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, param] = params;

    auto* obj = self_stage().stage_objects().Movement(id);
    if (obj) obj->AnglePattern()->SetAngularVelocity(param);
  }

  struct ObjMove_SetDestAtSpeedArgs {
    using Signature = Parameters<int, double, double, double>;
    int    id{};
    double tx{};
    double ty{};
    double speed{};
  };

  auto Func_ObjMove_SetDestAtSpeed(ObjMove_SetDestAtSpeedArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, tx, ty, speed] = params;
    using StgMovePattern      = stg::MovePattern;

    auto* obj = self_stage().stage_objects().Movement(id);
    if (obj == nullptr) return;

    StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
    pattern.SetAtSpeed(tx, ty, speed);
    obj->SetPattern(pattern);
  }

  struct ObjMove_SetDestAtFrameArgs {
    using Signature = Parameters<int, double, double, int>;
    int    id{};
    double tx{};
    double ty{};
    int    frame{};
  };

  auto Func_ObjMove_SetDestAtFrame(ObjMove_SetDestAtFrameArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, tx, ty, frame] = params;
    using StgMovePattern      = stg::MovePattern;

    auto* obj = self_stage().stage_objects().Movement(id);
    if (obj == nullptr) return;

    StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
    pattern.SetAtFrame(tx, ty, frame);
    obj->SetPattern(pattern);
  }

  struct ObjMove_SetDestAtWeightArgs {
    using Signature = Parameters<int, double, double, double, double>;
    int    id{};
    double tx{};
    double ty{};
    double weight{};
    double maxSpeed{};
  };

  auto Func_ObjMove_SetDestAtWeight(ObjMove_SetDestAtWeightArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, tx, ty, weight, maxSpeed] = params;
    using StgMovePattern                 = stg::MovePattern;

    auto* obj = self_stage().stage_objects().Movement(id);
    if (obj == nullptr) return;

    StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
    pattern.SetAtWait(tx, ty, weight, maxSpeed);
    obj->SetPattern(pattern);
  }

  struct ObjMove_AddPatternA1Args {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    delay{};
    double speed{};
    double angle{};
  };

  auto Func_ObjMove_AddPatternA1(ObjMove_AddPatternA1Args params) -> void {
    auto& [id, delay, speed, angle] = params;
    plan_motion<false, 1>({id, delay, speed, angle});
  }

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

  auto Func_ObjMove_AddPatternA2(ObjMove_AddPatternA2Args params) -> void {
    auto& [id, delay, speed, angle, acceleration, angular, limit] = params;
    plan_motion<false, 2>({id, delay, speed, angle, acceleration, angular, limit});
  }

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

  auto Func_ObjMove_AddPatternA3(ObjMove_AddPatternA3Args params) -> void {
    auto& [id, delay, speed, angle, acceleration, angular, limit, shot] = params;
    plan_motion<false, 3>({id, delay, speed, angle, acceleration, angular, limit, 0, shot});
  }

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

  auto Func_ObjMove_AddPatternA4(ObjMove_AddPatternA4Args params) -> void {
    auto& [id, delay, speed, angle, acceleration, angular, limit, relative, shot] = params;
    plan_motion<false, 4>({id, delay, speed, angle, acceleration, angular, limit, static_cast<double>(relative), shot});
  }

  struct ObjMove_AddPatternB1Args {
    using Signature = Parameters<int, int, double, double>;
    int    id{};
    int    delay{};
    double vx{};
    double vy{};
  };

  auto Func_ObjMove_AddPatternB1(ObjMove_AddPatternB1Args params) -> void {
    auto& [id, delay, vx, vy] = params;
    plan_motion<true, 1>({id, delay, vx, vy});
  }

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

  auto Func_ObjMove_AddPatternB2(ObjMove_AddPatternB2Args params) -> void {
    auto& [id, delay, vx, vy, ax, ay, max_x, max_y] = params;
    plan_motion<true, 2>({id, delay, vx, vy, ax, ay, max_x, max_y});
  }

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

  auto Func_ObjMove_AddPatternB3(ObjMove_AddPatternB3Args params) -> void {
    auto& [id, delay, vx, vy, ax, ay, max_x, max_y, shot] = params;
    plan_motion<true, 3>({id, delay, vx, vy, ax, ay, max_x, max_y, shot});
  }

  auto Func_ObjMove_GetX(int id) -> double {
    using MotionState = typename Host::MotionStateType;
    return move_read(id, [](MotionState& body) { return body.GetPositionX(); });
  }

  auto Func_ObjMove_GetY(int id) -> double {
    using MotionState = typename Host::MotionStateType;
    return move_read(id, [](MotionState& body) { return body.GetPositionY(); });
  }

  auto Func_ObjMove_GetSpeed(int id) -> double {
    using MotionState = typename Host::MotionStateType;
    return move_read(id, [](MotionState& body) { return body.GetSpeed(); });
  }

  auto Func_ObjMove_GetAngle(int id) -> double {
    using MotionState = typename Host::MotionStateType;
    return move_read(id, [](MotionState& body) { return body.GetDirectionAngle(); });
  }

  auto Func_ObjEnemy_Create(int type) -> double {
    using DxScriptObjectBase      = typename Ports::DxScriptObjectBase;
    using StgEnemyBossSceneData   = typename Ports::StgEnemyBossSceneData;
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;
    using StgEnemyManager         = typename Ports::StgEnemyManager;
    using StgEnemyObject          = typename Ports::StgEnemyObject;
    if (!self_stage().stageController_) return {};
    if (self_stage().objManager_ == nullptr) return {};
    StgEnemyManager* enemyManager = self_stage().stageController_->GetEnemyManager();

    Local<DxScriptObjectBase> obj;
    if (type == Host::OBJ_ENEMY) {
      obj = Ports::template make<StgEnemyObject>(self_stage().stageController_);
      if (obj == nullptr) return {};
    } else if (type == Host::OBJ_ENEMY_BOSS) {
      Local<StgEnemyBossSceneObject> objScene = enemyManager->GetBossSceneObject();
      if (objScene == nullptr) {
        self_stage().RaiseError(L"ObjEnemyBossScene has not been created.");
        return Host::ID_INVALID;
      }

      Local<StgEnemyBossSceneData> data = objScene->GetActiveData();
      int                          id   = data != nullptr ? data->GetEnemyBossIdInCreate() : Host::ID_INVALID;
      if (id < 0) self_stage().RaiseError(L"Cannot create any more ObjEnemyBoss objects.");
      return id;
    }

    int id = Host::ID_INVALID;
    if (obj != nullptr) {
      obj->SetObjectManager(self_stage().objManager_.get());
      id = self_stage().AddObject(obj, false);
    }
    return id;
  }

  auto Func_ObjEnemy_Regist(int id) -> void {
    using StgEnemyManager = typename Ports::StgEnemyManager;
    using StgEnemyObject  = typename Ports::StgEnemyObject;
    if (!self_stage().stageController_) return;
    Local<StgEnemyObject> objEnemy =
      Ports::template cast_shared<StgEnemyObject>(self_stage().stageController_->GetMainRenderObject(id));
    if (objEnemy != nullptr) {
      StgEnemyManager* enemyManager = self_stage().stageController_->GetEnemyManager();
      enemyManager->AddEnemy(objEnemy);
      objEnemy->Activate();

      self_stage().ActivateObject(objEnemy->GetObjectID(), true);
    }
  }

  struct ObjEnemy_GetInfoArgs {
    using Signature = Parameters<VirtualMachine&, int, int>;
    VirtualMachine& vm;
    int             id{};
    int             type{};
  };

  auto Func_ObjEnemy_GetInfo(ObjEnemy_GetInfoArgs params) -> ScriptValue {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [vm, id, type] = params;
    using StgEnemyObject = typename Ports::StgEnemyObject;

    StgEnemyObject* obj = Ports::template cast<StgEnemyObject>(self_stage().GetObjectPointer(id));
    if (obj == nullptr) {
      switch (type) {
      case Host::INFO_LIFE             :
      case Host::INFO_DAMAGE_RATE_SHOT :
      case Host::INFO_DAMAGE_RATE_SPELL:
      case Host::INFO_SHOT_HIT_COUNT   : return ScriptValue(vm.get_engine()->get_real_type(), 0.0);
      }
      return ScriptValue();
    }

    switch (type) {
    case Host::INFO_LIFE: return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->GetLife()));
    case Host::INFO_DAMAGE_RATE_SHOT:
      return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->GetShotDamageRate()));
    case Host::INFO_DAMAGE_RATE_SPELL:
      return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->GetSpellDamageRate()));
    case Host::INFO_SHOT_HIT_COUNT:
      return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->GetIntersectedPlayerShotCount()));
    }

    return ScriptValue();
  }

  struct ObjEnemy_SetLifeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double param{};
  };

  auto Func_ObjEnemy_SetLife(ObjEnemy_SetLifeArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, param]    = params;
    using StgEnemyObject = typename Ports::StgEnemyObject;

    StgEnemyObject* obj = Ports::template cast<StgEnemyObject>(self_stage().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->SetLife(param);
  }

  struct ObjEnemy_AddLifeArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double inc{};
  };

  auto Func_ObjEnemy_AddLife(ObjEnemy_AddLifeArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, inc]      = params;
    using StgEnemyObject = typename Ports::StgEnemyObject;

    StgEnemyObject* obj = Ports::template cast<StgEnemyObject>(self_stage().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->AddLife(inc);
  }

  struct ObjEnemy_SetDamageRateArgs {
    using Signature = Parameters<int, double, double>;
    int    id{};
    double rateShot{};
    double rateSpell{};
  };

  auto Func_ObjEnemy_SetDamageRate(ObjEnemy_SetDamageRateArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, rateShot, rateSpell] = params;
    using StgEnemyObject            = typename Ports::StgEnemyObject;

    StgEnemyObject* obj = Ports::template cast<StgEnemyObject>(self_stage().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->SetDamageRate({rateShot, rateSpell});
  }

  struct ObjEnemy_AddIntersectionCircleAArgs {
    using Signature = Parameters<int, int, int, double>;
    int    id{};
    int    px{};
    int    py{};
    double radius{};
  };

  auto Func_ObjEnemy_AddIntersectionCircleA(ObjEnemy_AddIntersectionCircleAArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, px, py, radius]         = params;
    using DxCircle                     = typename Ports::DxCircle;
    using StgEnemyObject               = typename Ports::StgEnemyObject;
    using StgIntersectionTarget        = typename Ports::StgIntersectionTarget;
    using StgIntersectionTarget_Circle = typename Ports::StgIntersectionTarget_Circle;

    Local<StgEnemyObject> obj = Ports::template cast_shared<StgEnemyObject>(self_stage().Objects().acquire(id));
    if (obj == nullptr) return;

    DxCircle circle(px, py, radius);

    Weak<StgEnemyObject>                wObj   = obj;
    Local<StgIntersectionTarget_Circle> target = Ports::template make<StgIntersectionTarget_Circle>();
    if (target == nullptr) return;
    target->SetTargetType(StgIntersectionTarget::TYPE_ENEMY);
    target->SetObject(wObj);
    target->SetCircle(circle);
    obj->AddIntersectionRelativeTarget(target);
  }

  struct ObjEnemy_SetIntersectionCircleToShotArgs {
    using Signature = Parameters<int, int, int, double>;
    int    id{};
    int    px{};
    int    py{};
    double radius{};
  };

  auto Func_ObjEnemy_SetIntersectionCircleToShot(ObjEnemy_SetIntersectionCircleToShotArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, px, py, radius]   = params;
    using StgEnemyObject         = typename Ports::StgEnemyObject;
    using StgIntersectionManager = typename Ports::StgIntersectionManager;
    if (!self_stage().stageController_) return;
    StgIntersectionManager* intersectionManager = self_stage().stageController_->GetIntersectionManager();
    if (intersectionManager == nullptr) return;

    Local<StgEnemyObject> obj = Ports::template cast_shared<StgEnemyObject>(self_stage().Objects().acquire(id));
    if (obj == nullptr) return;

    Weak<StgEnemyObject> weak = obj;
    intersectionManager->AddEnemyTargetToShot({double(px), double(py), radius}, weak);
  }

  struct ObjEnemy_SetIntersectionCircleToPlayerArgs {
    using Signature = Parameters<int, int, int, double>;
    int    id{};
    int    px{};
    int    py{};
    double radius{};
  };

  auto Func_ObjEnemy_SetIntersectionCircleToPlayer(ObjEnemy_SetIntersectionCircleToPlayerArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, px, py, radius]   = params;
    using StgEnemyObject         = typename Ports::StgEnemyObject;
    using StgIntersectionManager = typename Ports::StgIntersectionManager;
    if (!self_stage().stageController_) return;
    StgIntersectionManager* intersectionManager = self_stage().stageController_->GetIntersectionManager();
    if (intersectionManager == nullptr) return;

    Local<StgEnemyObject> obj = Ports::template cast_shared<StgEnemyObject>(self_stage().Objects().acquire(id));
    if (obj == nullptr) return;

    Weak<StgEnemyObject> weak = obj;
    intersectionManager->AddEnemyTargetToPlayer({double(px), double(py), radius}, weak);
  }

  auto Func_ObjEnemyBossScene_Create() -> double {
    using DxScriptObjectBase      = typename Ports::DxScriptObjectBase;
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;

    if (!self_stage().stageController_) return {};
    if (self_stage().objManager_ == nullptr) return {};
    if (!self_stage().CheckRunInMainThread()) return {};

    Local<DxScriptObjectBase> obj = Ports::template make<StgEnemyBossSceneObject>(self_stage().stageController_);
    if (obj == nullptr) return {};

    int id = Host::ID_INVALID;
    if (obj != nullptr) {
      obj->SetObjectManager(self_stage().objManager_.get());
      id = self_stage().AddObject(obj, false);
    }
    return id;
  }

  auto Func_ObjEnemyBossScene_Regist(int id) -> void {
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;
    using StgEnemyManager         = typename Ports::StgEnemyManager;
    if (!self_stage().stageController_) return;
    StgEnemyManager* enemyManager = self_stage().stageController_->GetEnemyManager();

    Local<StgEnemyBossSceneObject> objScene =
      Ports::template cast_shared<StgEnemyBossSceneObject>(self_stage().stageController_->GetMainRenderObject(id));
    if (objScene != nullptr) {
      if (!enemyManager->SetBossSceneObject(objScene))
        return self_stage().RaiseError(L"ObjEnemyBossScene already exists.");
      objScene->Activate();
      auto const system_info = self_stage().stageController_->GetSystemInformation();
      if (system_info == nullptr) return;
      if (system_info->IsError()) return self_stage().RaiseError(system_info->GetErrorMessage());
      self_stage().ActivateObject(objScene->GetObjectID(), true);
    }
  }

  struct ObjEnemyBossScene_AddArgs {
    using Signature = Parameters<int, int, std::wstring>;
    int          id{};
    int          step{};
    std::wstring path{};
  };

  auto Func_ObjEnemyBossScene_Add(ObjEnemyBossScene_AddArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, step, path]        = params;
    using PathProperty            = typename Ports::PathProperty;
    using StgEnemyBossSceneData   = typename Ports::StgEnemyBossSceneData;
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;

    StgEnemyBossSceneObject* obj = Ports::template cast<StgEnemyBossSceneObject>(self_stage().GetObjectPointer(id));
    if (obj == nullptr) return;

    path = PathProperty::GetUnique(path);

    Local<StgEnemyBossSceneData> data = Ports::template make<StgEnemyBossSceneData>();
    if (data == nullptr) return;
    data->SetPath(path);
    obj->AddData(step, data);
  }

  auto Func_ObjEnemyBossScene_LoadInThread(int id) -> void {
    if (self_stage().objManager_ == nullptr) return;
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;

    StgEnemyBossSceneObject* obj = Ports::template cast<StgEnemyBossSceneObject>(self_stage().GetObjectPointer(id));
    if (obj == nullptr) return;

    obj->LoadAllScriptInThread();
  }

  struct ObjEnemyBossScene_GetInfoArgs {
    using Signature = Parameters<VirtualMachine&, int, int>;
    VirtualMachine& vm;
    int             id{};
    int             type{};
  };

  auto Func_ObjEnemyBossScene_GetInfo(ObjEnemyBossScene_GetInfoArgs params) -> ScriptValue {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [vm, id, type]          = params;
    using StgEnemyBossSceneData   = typename Ports::StgEnemyBossSceneData;
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;

    StgEnemyBossSceneObject* obj = Ports::template cast<StgEnemyBossSceneObject>(self_stage().GetObjectPointer(id));
    if (obj == nullptr) {
      switch (type) {
      case Host::INFO_IS_SPELL                  :
      case Host::INFO_IS_LAST_SPELL             :
      case Host::INFO_IS_DURABLE_SPELL          :
      case Host::INFO_IS_LAST_STEP              : return ScriptValue(vm.get_engine()->get_boolean_type(), false);
      case Host::INFO_TIMER                     :
      case Host::INFO_TIMERF                    :
      case Host::INFO_ORGTIMERF                 :
      case Host::INFO_SPELL_SCORE               :
      case Host::INFO_REMAIN_STEP_COUNT         :
      case Host::INFO_ACTIVE_STEP_LIFE_COUNT    :
      case Host::INFO_ACTIVE_STEP_TOTAL_MAX_LIFE:
      case Host::INFO_ACTIVE_STEP_TOTAL_LIFE    :
      case Host::INFO_PLAYER_SHOOTDOWN_COUNT    :
      case Host::INFO_PLAYER_SPELL_COUNT        :
      case Host::INFO_CURRENT_LIFE              :
      case Host::INFO_CURRENT_LIFE_MAX          : return ScriptValue(vm.get_engine()->get_real_type(), 0.0);
      case Host::INFO_ACTIVE_STEP_LIFE_RATE_LIST: return self_stage().CreateRealArrayValue(std::vector<double>());
      }
      return ScriptValue();
    }

    Local<StgEnemyBossSceneData> sceneData = obj->GetActiveData();
    switch (type) {
    case Host::INFO_IS_SPELL: {
      bool res = false;
      if (sceneData != nullptr) res = sceneData->IsSpellCard();
      return ScriptValue(vm.get_engine()->get_boolean_type(), res);
    }
    case Host::INFO_IS_LAST_SPELL: {
      bool res = false;
      if (sceneData != nullptr) res = sceneData->IsLastSpell();
      return ScriptValue(vm.get_engine()->get_boolean_type(), res);
    }
    case Host::INFO_IS_DURABLE_SPELL: {
      bool res = false;
      if (sceneData != nullptr) res = sceneData->IsDurable();
      return ScriptValue(vm.get_engine()->get_boolean_type(), res);
    }
    case Host::INFO_TIMER: {
      double res = 0;
      if (sceneData != nullptr) {
        int timer = sceneData->GetSpellTimer();
        if (timer < 0) res = 99;
        else {
          int const seconds = timer / 60;
          res               = seconds;
        }
      }
      return self_stage().CreateRealValue(res);
    }
    case Host::INFO_TIMERF: {
      double res = 0;
      if (sceneData != nullptr) { res = sceneData->GetSpellTimer(); }
      return self_stage().CreateRealValue(res);
    }
    case Host::INFO_ORGTIMERF: {
      double res = 0;
      if (sceneData != nullptr) { res = sceneData->GetOriginalSpellTimer(); }
      return self_stage().CreateRealValue(res);
    }
    case Host::INFO_SPELL_SCORE: {
      double res = 0;
      if (sceneData != nullptr) { res = static_cast<double>(sceneData->GetCurrentSpellScore()); }
      return self_stage().CreateRealValue(res);
    }
    case Host::INFO_REMAIN_STEP_COUNT         : return self_stage().CreateRealValue(obj->GetRemainStepCount());
    case Host::INFO_ACTIVE_STEP_LIFE_COUNT    : return self_stage().CreateRealValue(obj->GetActiveStepLifeCount());
    case Host::INFO_ACTIVE_STEP_TOTAL_MAX_LIFE: return self_stage().CreateRealValue(obj->GetActiveStepTotalMaxLife());
    case Host::INFO_ACTIVE_STEP_TOTAL_LIFE    : return self_stage().CreateRealValue(obj->GetActiveStepTotalLife());
    case Host::INFO_ACTIVE_STEP_LIFE_RATE_LIST: {
      auto listLD = obj->GetActiveStepLifeRateList();
      return self_stage().CreateRealArrayValue(listLD);
    }
    case Host::INFO_IS_LAST_STEP: {
      bool res = obj->GetRemainStepCount() == 0;
      res     &= (obj->GetActiveStepTotalLife() == 0);
      return ScriptValue(vm.get_engine()->get_boolean_type(), res);
    }
    case Host::INFO_PLAYER_SHOOTDOWN_COUNT: {
      double res = 0;
      if (sceneData != nullptr) res = sceneData->GetPlayerShootDownCount();
      return self_stage().CreateRealValue(res);
    }
    case Host::INFO_PLAYER_SPELL_COUNT: {
      double res = 0;
      if (sceneData != nullptr) res = sceneData->GetPlayerSpellCount();
      return self_stage().CreateRealValue(res);
    }
    case Host::INFO_CURRENT_LIFE: {
      double res = 0;
      if (sceneData != nullptr) {
        int dataIndex = obj->GetDataIndex();
        res           = obj->GetActiveStepLife(dataIndex);
      }
      return self_stage().CreateRealValue(res);
    }
    case Host::INFO_CURRENT_LIFE_MAX: {
      double res = 0;
      if (sceneData != nullptr) {
        std::vector<double>& listLife = sceneData->GetLifeList();
        for (int iLife = 0; std::cmp_less(iLife, listLife.size()); iLife++) { res += listLife[iLife]; }
      }
      return self_stage().CreateRealValue(res);
    }
    }

    return ScriptValue();
  }

  struct ObjEnemyBossScene_SetSpellTimerArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int timer{};
  };

  auto Func_ObjEnemyBossScene_SetSpellTimer(ObjEnemyBossScene_SetSpellTimerArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, timer]             = params;
    using StgEnemyBossSceneData   = typename Ports::StgEnemyBossSceneData;
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;

    StgEnemyBossSceneObject* obj = Ports::template cast<StgEnemyBossSceneObject>(self_stage().GetObjectPointer(id));
    if (obj == nullptr) return;
    Local<StgEnemyBossSceneData> sceneData = obj->GetActiveData();
    if (sceneData == nullptr) return;

    sceneData->SetSpellTimer(timer);
  }

  auto Func_ObjEnemyBossScene_StartSpell(int id) -> void {
    if (self_stage().objManager_ == nullptr) return;
    using ScriptManager           = typename Ports::ScriptManager;
    using StgEnemyBossSceneData   = typename Ports::StgEnemyBossSceneData;
    using StgEnemyBossSceneObject = typename Ports::StgEnemyBossSceneObject;
    if (!self_stage().scriptManager_) return;
    StgEnemyBossSceneObject* obj = Ports::template cast<StgEnemyBossSceneObject>(self_stage().GetObjectPointer(id));
    if (obj == nullptr) return;
    Local<StgEnemyBossSceneData> sceneData = obj->GetActiveData();
    if (sceneData == nullptr) return;

    sceneData->SetSpellCard(true);
    ScriptManager* scriptManager = self_stage().scriptManager_;
    scriptManager->RequestEventAll(Host::EV_START_BOSS_SPELL);
  }

  auto Func_ObjShot_Create(int type) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    using ShotView = typename Host::ShotViewType;

    if (!self_stage().CheckRunInMainThread()) return {};

    int id = Host::ID_INVALID;
    if (type >= Host::OBJ_SHOT && type <= Host::OBJ_CURVE_LASER) {
      auto& world = self_stage().stage_objects();
      id =
        world.AddNormal(self_stage().GetScriptID(), false, static_cast<typename ShotView::Beam>(type - Host::OBJ_SHOT));
      if (id == Host::ID_INVALID) return id;
      ShotView(world, id).SetOwnerType(
        self_stage().GetScriptType() == Host::TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY
      );
    }
    return id;
  }

  auto Func_ObjShot_Regist(int id) -> void {
    if (self_stage().objManager_ == nullptr) return;
    using ShotView        = typename Host::ShotViewType;
    using StgPlayerObject = typename Ports::StgPlayerObject;
    using StgShotManager  = typename Ports::StgShotManager;
    if (!self_stage().stageController_) return;
    ShotView objShot(self_stage().stage_objects(), id);
    if (objShot.valid()) {
      if (self_stage().GetScriptType() == Host::TYPE_PLAYER) {
        Local<StgPlayerObject> objPlayer = self_stage().stageController_->GetPlayerObject();
        if (objPlayer != nullptr && !objPlayer->IsPermitShot()) return;
      }

      StgShotManager* shotManager = self_stage().stageController_->GetShotManager();
      if (shotManager == nullptr) return;
      shotManager->AddShot(objShot);

      self_stage().ActivateObject(objShot->GetObjectID(), true);
    }
  }

  struct ObjShot_SetAutoDeleteArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetAutoDelete(ObjShot_SetAutoDeleteArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetAutoDelete(setting); });
  }

  auto Func_ObjShot_FadeDelete(int id) -> void {
    shot_call(id, [](auto& shot) { shot.SetFadeDelete(); });
  }

  struct ObjShot_SetDeleteFrameArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int setting{};
  };

  auto Func_ObjShot_SetDeleteFrame(ObjShot_SetDeleteFrameArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetAutoDeleteFrame(setting); });
  }

  struct ObjShot_SetDelayArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int setting{};
  };

  auto Func_ObjShot_SetDelay(ObjShot_SetDelayArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetDelay(setting); });
  }

  struct ObjShot_SetSpellResistArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool bRegist{};
  };

  auto Func_ObjShot_SetSpellResist(ObjShot_SetSpellResistArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, bRegist] = params;
    using ShotView      = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (!obj.valid()) return;

    double life = obj->GetLife();
    if (bRegist) {
      life = ShotView::LIFE_SPELL_REGIST;
    } else {
      if (life >= static_cast<double>(ShotView::LIFE_SPELL_UNREGIST)) life = ShotView::LIFE_SPELL_UNREGIST;
    }
    obj->SetLife(life);
  }

  struct ObjShot_SetGraphicArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int setting{};
  };

  auto Func_ObjShot_SetGraphic(ObjShot_SetGraphicArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetShotDataID(setting); });
  }

  struct ObjShot_SetSourceBlendTypeArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int setting{};
  };

  auto Func_ObjShot_SetSourceBlendType(ObjShot_SetSourceBlendTypeArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetSourceBlendType(setting); });
  }

  struct ObjShot_SetDamageArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double setting{};
  };

  auto Func_ObjShot_SetDamage(ObjShot_SetDamageArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetDamage(setting); });
  }

  struct ObjShot_SetPenetrationArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double setting{};
  };

  auto Func_ObjShot_SetPenetration(ObjShot_SetPenetrationArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetLife(setting); });
  }

  struct ObjShot_SetEraseShotArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetEraseShot(ObjShot_SetEraseShotArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetEraseShot(setting); });
  }

  struct ObjShot_SetSpellFactorArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetSpellFactor(ObjShot_SetSpellFactorArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetSpellFactor(setting); });
  }

  auto Func_ObjShot_ToItem(int id) -> void {
    shot_call(id, [](auto& shot) { shot.ConvertToItem(); });
  }

  struct ObjShot_AddShotA1Args {
    using Signature = Parameters<int, int, int>;
    int id{};
    int idShot{};
    int frame{};
  };

  auto Func_ObjShot_AddShotA1(ObjShot_AddShotA1Args params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, idShot, frame] = params;
    using ShotView            = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (!obj.valid()) return;

    obj->AddShot(frame, idShot, 0, 0);
  }

  struct ObjShot_AddShotA2Args {
    using Signature = Parameters<int, int, int, double, double>;
    int    id{};
    int    idShot{};
    int    frame{};
    double radius{};
    double angle{};
  };

  auto Func_ObjShot_AddShotA2(ObjShot_AddShotA2Args params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, idShot, frame, radius, angle] = params;
    using ShotView                           = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (!obj.valid()) return;

    obj->AddShot(frame, idShot, number<int>(radius), number<int>(angle));
  }

  struct ObjShot_SetIntersectionCircleA1Args {
    using Signature = Parameters<int, int>;
    int id{};
    int radius{};
  };

  auto Func_ObjShot_SetIntersectionCircleA1(ObjShot_SetIntersectionCircleA1Args params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, radius] = params;
    using ShotView     = typename Host::ShotViewType;
    if (!self_stage().stageController_) return;
    ShotView obj(self_stage().stage_objects(), id);
    if (!obj.valid()) return;
    if (obj->GetDelay() > 0) return;

    obj->SetUserIntersectionMode(true);
    int         px = number<int>(obj->GetPositionX()), py = number<int>(obj->GetPositionY());
    auto* const manager = self_stage().stageController_->GetIntersectionManager();
    if (!manager) return;
    manager->AddTarget(collision::Circle{double(px), double(py), double(radius)}, obj.RegisterTarget());
  }

  struct ObjShot_SetIntersectionCircleA2Args {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int px{};
    int py{};
    int radius{};
  };

  auto Func_ObjShot_SetIntersectionCircleA2(ObjShot_SetIntersectionCircleA2Args params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, px, py, radius] = params;
    using ShotView             = typename Host::ShotViewType;
    if (!self_stage().stageController_) return;
    ShotView obj(self_stage().stage_objects(), id);
    if (!obj.valid()) return;
    if (obj->GetDelay() > 0) return;

    obj->SetUserIntersectionMode(true);
    auto* const manager = self_stage().stageController_->GetIntersectionManager();
    if (!manager) return;
    manager->AddTarget(collision::Circle{double(px), double(py), double(radius)}, obj.RegisterTarget());
  }

  struct ObjShot_SetIntersectionLineArgs {
    using Signature = Parameters<int, int, int, int, int, int>;
    int id{};
    int px1{};
    int py1{};
    int px2{};
    int py2{};
    int width{};
  };

  auto Func_ObjShot_SetIntersectionLine(ObjShot_SetIntersectionLineArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, px1, py1, px2, py2, width] = params;
    using ShotView                        = typename Host::ShotViewType;
    if (!self_stage().stageController_) return;
    ShotView obj(self_stage().stage_objects(), id);
    if (!obj.valid()) return;
    if (obj->GetDelay() > 0) return;

    obj->SetUserIntersectionMode(true);
    auto* const manager = self_stage().stageController_->GetIntersectionManager();
    if (!manager) return;
    manager->AddTarget(
      collision::Segment({double(px1), double(py1)}, {double(px2), double(py2)}, double(width)), obj.RegisterTarget()
    );
  }

  struct ObjShot_SetIntersectionEnableArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetIntersectionEnable(ObjShot_SetIntersectionEnableArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetIntersectionEnable(setting); });
  }

  struct ObjShot_SetItemChangeArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool setting{};
  };

  auto Func_ObjShot_SetItemChange(ObjShot_SetItemChangeArgs params) -> void {
    auto& [id, setting] = params;
    shot_call(id, [setting](auto& shot) { shot.SetItemChangeEnable(setting); });
  }

  auto Func_ObjShot_GetDelay(VirtualMachine& vm, int id) -> ScriptValue {
    return shot_read(vm, id, [](auto& shot) { return shot.GetDelay(); });
  }

  auto Func_ObjShot_GetDamage(VirtualMachine& vm, int id) -> ScriptValue {
    return shot_read(vm, id, [](auto& shot) { return shot.GetDamage(); });
  }

  auto Func_ObjShot_GetPenetration(VirtualMachine& vm, int id) -> ScriptValue {
    return shot_read(vm, id, [](auto& shot) { return shot.GetLife(); });
  }

  auto Func_ObjShot_IsSpellResist(VirtualMachine& vm, int id) -> ScriptValue {
    if (self_stage().objManager_ == nullptr) return {};
    using ShotView = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (!obj.valid()) return ScriptValue();

    bool res = obj->GetLife() == static_cast<double>(ShotView::LIFE_SPELL_REGIST);
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }

  auto Func_ObjShot_GetImageID(VirtualMachine& vm, int id) -> ScriptValue {
    return shot_read(vm, id, [](auto& shot) { return shot.GetShotDataID(); });
  }

  struct ObjLaser_SetLengthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int length{};
  };

  auto Func_ObjLaser_SetLength(ObjLaser_SetLengthArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, length] = params;
    using ShotView     = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() == ShotView::Beam::normal) return;

    obj.data.lasers.set_length(obj.slot(), length);
  }

  struct ObjLaser_SetRenderWidthArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int width{};
  };

  auto Func_ObjLaser_SetRenderWidth(ObjLaser_SetRenderWidthArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, width] = params;
    using ShotView    = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() == ShotView::Beam::normal) return;

    obj.data.lasers.set_width(obj.slot(), width);
  }

  struct ObjLaser_SetIntersectionWidthArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double diameter{};
  };

  auto Func_ObjLaser_SetIntersectionWidth(ObjLaser_SetIntersectionWidthArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, diameter] = params;
    using ShotView       = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() == ShotView::Beam::normal) return;

    int width                             = number<int>(diameter) / 2;
    obj.data.lasers.hit_width[obj.slot()] = width;
  }

  struct ObjLaser_SetInvalidLengthArgs {
    using Signature = Parameters<int, int, int>;
    int id{};
    int start{};
    int end{};
  };

  auto Func_ObjLaser_SetInvalidLength(ObjLaser_SetInvalidLengthArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, start, end] = params;
    using ShotView         = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() == ShotView::Beam::normal) return;

    obj.data.lasers.trim_start[obj.slot()] = start;
    obj.data.lasers.trim_end[obj.slot()]   = end;
  }

  struct ObjLaser_SetGrazeInvalidFrameArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int frame{};
  };

  auto Func_ObjLaser_SetGrazeInvalidFrame(ObjLaser_SetGrazeInvalidFrameArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, frame] = params;
    using ShotView    = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() == ShotView::Beam::normal) return;

    obj.data.interval[obj.row] = frame > 0 ? frame : std::numeric_limits<int>::max();
  }

  struct ObjLaser_SetItemDistanceArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double dist{};
  };

  auto Func_ObjLaser_SetItemDistance(ObjLaser_SetItemDistanceArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, dist] = params;
    using ShotView   = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() == ShotView::Beam::normal) return;

    obj.data.lasers.item_spacing[obj.slot()] = dist;
  }

  auto Func_ObjLaser_GetLength(int id) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    using ShotView = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() == ShotView::Beam::normal) return 0;

    int length = obj.data.lasers.length[obj.slot()];
    return number<double>(length);
  }

  auto Func_ObjLaser_GetRenderWidth(int id) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    using ShotView = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() == ShotView::Beam::normal) return 0;

    int width = obj.data.lasers.width[obj.slot()];
    return number<double>(width);
  }

  auto Func_ObjLaser_GetIntersectionWidth(int id) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    using ShotView = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() == ShotView::Beam::normal) return 0;

    int width = obj.data.lasers.hit_width[obj.slot()];
    return number<double>(width);
  }

  struct ObjStLaser_SetAngleArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double angle{};
  };

  auto Func_ObjStLaser_SetAngle(ObjStLaser_SetAngleArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, angle] = params;
    using ShotView    = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() != ShotView::Beam::straight) return;

    obj.data.lasers.direction[obj.slot()] = angle;
  }

  auto Func_ObjStLaser_GetAngle(int id) -> double {
    if (self_stage().objManager_ == nullptr) return {};
    using ShotView = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() != ShotView::Beam::straight) return 0;

    double angle = obj.data.lasers.direction[obj.slot()];
    return number<double>(angle);
  }

  struct ObjStLaser_SetSourceArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool bEnable{};
  };

  auto Func_ObjStLaser_SetSource(ObjStLaser_SetSourceArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, bEnable] = params;
    using ShotView      = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() != ShotView::Beam::straight) return;

    obj.data.lasers.source[obj.slot()] = bEnable;
  }

  struct ObjCrLaser_SetTipDecrementArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double dec{};
  };

  auto Func_ObjCrLaser_SetTipDecrement(ObjCrLaser_SetTipDecrementArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, dec] = params;
    using ShotView  = typename Host::ShotViewType;

    ShotView obj(self_stage().stage_objects(), id);
    if (obj.form() != ShotView::Beam::curve) return;

    dec                             = std::min(dec, 1.0);
    dec                             = std::max(dec, 0.0);
    obj.data.lasers.tip[obj.slot()] = dec;
  }

  auto Func_ObjItem_Create(int kind) -> double {
    using StgItemManager = typename Ports::StgItemManager;
    if (!self_stage().stageController_) return {};
    if (!self_stage().CheckRunInMainThread()) return {};
    auto* const manager = self_stage().stageController_->GetItemManager();
    if (!manager) return Host::ID_INVALID;
    auto type = kind;
    int  id   = type == StgItemManager::ITEM_USER ? manager->CreateItem(type, self_stage().GetScriptID(), false)
                                                  : Host::ID_INVALID;
    return double(id);
  }

  auto Func_ObjItem_Regist(int id) -> void {
    if (!self_stage().stageController_) return;
    if (!self_stage().CheckRunInMainThread()) return;
    auto* const manager = self_stage().stageController_->GetItemManager();
    if (!manager) return;
    manager->AddItem(id);
  }

  struct ObjItem_SetItemIDArgs {
    using Signature = Parameters<int, int>;
    int id{};
    int image{};
  };

  auto Func_ObjItem_SetItemID(ObjItem_SetItemIDArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, image] = params;
    if (!self_stage().stageController_) return;
    auto* const manager = self_stage().stageController_->GetItemManager();
    if (!manager) return;
    if (self_stage().Objects().Item(id)) manager->SetImage({id, image});
  }

  struct ObjItem_SetRenderScoreEnableArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool enabled{};
  };

  auto Func_ObjItem_SetRenderScoreEnable(ObjItem_SetRenderScoreEnableArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, enabled] = params;

    auto& manager = self_stage().Objects();
    if (manager.Item(id)) manager.items_.flags[manager.Index(id)].show_score = enabled;
  }

  struct ObjItem_SetAutoCollectEnableArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool enabled{};
  };

  auto Func_ObjItem_SetAutoCollectEnable(ObjItem_SetAutoCollectEnableArgs params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, enabled] = params;

    auto& manager = self_stage().Objects();
    if (manager.Item(id)) manager.items_.flags[manager.Index(id)].permit = enabled;
  }

  struct ObjItem_SetDefinedMovePatternA1Args {
    using Signature = Parameters<int, int>;
    int id{};
    int pattern{};
  };

  auto Func_ObjItem_SetDefinedMovePatternA1(ObjItem_SetDefinedMovePatternA1Args params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, pattern]  = params;
    using StgMovePattern = stg::MovePattern;

    auto& manager = self_stage().stage_objects();
    if (manager.Item(id)) {
      auto*          mover = manager.Movement(id);
      StgMovePattern move(mover, StgMovePattern::TYPE_OTHER);
      move.SetItemMoveType(pattern);
      mover->SetPattern(move);
    }
  }

  struct ObjItem_GetInfoArgs {
    using Signature = Parameters<VirtualMachine&, int, int>;
    VirtualMachine& vm;
    int             id{};
    int             selector{};
  };

  auto Func_ObjItem_GetInfo(ObjItem_GetInfoArgs params) -> ScriptValue {
    if (self_stage().objManager_ == nullptr) return {};
    auto& [vm, id, selector] = params;

    auto& manager = self_stage().Objects();
    if (selector != Host::INFO_ITEM_SCORE) return {};
    return ScriptValue(
      vm.get_engine()->get_real_type(), manager.Item(id) ? double(manager.items_.score[manager.Index(id)]) : 0.
    );
  }

  struct ObjPlayer_AddIntersectionCircleA1Args {
    using Signature = Parameters<int, int, int, double, double>;
    int    id{};
    int    px{};
    int    py{};
    double rHit{};
    double rGraze{};
  };

  auto Func_ObjPlayer_AddIntersectionCircleA1(ObjPlayer_AddIntersectionCircleA1Args params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, px, py, rHit, rGraze]   = params;
    using DxCircle                     = typename Ports::DxCircle;
    using StgIntersectionTarget_Player = typename Ports::StgIntersectionTarget_Player;
    using StgPlayerObject              = typename Ports::StgPlayerObject;

    Local<StgPlayerObject> obj = Ports::template cast_shared<StgPlayerObject>(self_stage().Objects().acquire(id));
    if (obj == nullptr) return;

    engine::stg::PlayerCore::circles({double(px), double(py)}, rHit, rGraze, [&](auto shape, bool graze) {
      DxCircle                            circle(shape.x, shape.y, shape.r);
      Weak<StgPlayerObject>               weak   = obj;
      Local<StgIntersectionTarget_Player> target = Ports::template make<StgIntersectionTarget_Player>(graze);
      if (target == nullptr) return;
      target->SetObject(weak);
      target->SetCircle(circle);
      obj->AddIntersectionRelativeTarget(target);
    });
  }

  struct ObjPlayer_AddIntersectionCircleA2Args {
    using Signature = Parameters<int, int, int, double>;
    int    id{};
    int    px{};
    int    py{};
    double rGraze{};
  };

  auto Func_ObjPlayer_AddIntersectionCircleA2(ObjPlayer_AddIntersectionCircleA2Args params) -> void {
    if (self_stage().objManager_ == nullptr) return;
    auto& [id, px, py, rGraze]         = params;
    using DxCircle                     = typename Ports::DxCircle;
    using StgIntersectionTarget_Player = typename Ports::StgIntersectionTarget_Player;
    using StgPlayerObject              = typename Ports::StgPlayerObject;

    Local<StgPlayerObject> obj = Ports::template cast_shared<StgPlayerObject>(self_stage().Objects().acquire(id));
    if (obj == nullptr) return;

    engine::stg::PlayerCore::circles({double(px), double(py)}, std::nullopt, rGraze, [&](auto shape, bool graze) {
      DxCircle                            circle(shape.x, shape.y, shape.r);
      Weak<StgPlayerObject>               weak   = obj;
      Local<StgIntersectionTarget_Player> target = Ports::template make<StgIntersectionTarget_Player>(graze);
      if (target == nullptr) return;
      target->SetObject(weak);
      target->SetCircle(circle);
      obj->AddIntersectionRelativeTarget(target);
    });
  }

  auto Func_ObjPlayer_ClearIntersection(int id) -> void {
    if (self_stage().objManager_ == nullptr) return;
    using StgPlayerObject = typename Ports::StgPlayerObject;

    Local<StgPlayerObject> obj = Ports::template cast_shared<StgPlayerObject>(self_stage().Objects().acquire(id));
    if (obj == nullptr) return;
    obj->ClearIntersectionRelativeTarget();
  }

  auto Func_ObjCol_IsIntersected(VirtualMachine& vm, int id) -> ScriptValue {
    if (self_stage().objManager_ == nullptr) return {};
    auto* state = collision_state(id);
    if (!state && !self_stage().Objects().Shot(id)) return {};
    return ScriptValue(vm.get_engine()->get_boolean_type(), state && state->IsIntersected());
  }

  auto Func_ObjCol_GetListOfIntersectedEnemyID(int id) -> ScriptValue {
    if (self_stage().objManager_ == nullptr) return {};
    using StgEnemyObject = typename Ports::StgEnemyObject;

    auto* state = collision_state(id);
    if (!state && !self_stage().Objects().Shot(id)) return {};
    std::vector<double> ids;
    if (state)
      for (auto other: state->GetIntersectedIdList())
        if (Ports::template cast<StgEnemyObject>(self_stage().Objects().GetObjectPointer(other))) ids.push_back(other);
    return self_stage().CreateRealArrayValue(ids);
  }

  auto Func_ObjCol_GetIntersectedCount(int id) -> double {
    auto* state = collision_state(id);
    return state ? double(state->GetIntersectedIdList().size()) : 0.;
  }

  static consteval auto stage_first() {
    return std::array{
      DxAdapter::bind<Host, &StgStageBindings::Func_SaveCommonDataAreaToReplayFile>(
        "SaveCommonDataAreaToReplayFile", &StgStageBindings::Func_SaveCommonDataAreaToReplayFile
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_LoadCommonDataAreaFromReplayFile>(
        "LoadCommonDataAreaFromReplayFile", &StgStageBindings::Func_LoadCommonDataAreaFromReplayFile
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetMainStgScriptPath>(
        "GetMainStgScriptPath", &StgStageBindings::Func_GetMainStgScriptPath
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetMainStgScriptDirectory>(
        "GetMainStgScriptDirectory", &StgStageBindings::Func_GetMainStgScriptDirectory
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetStgFrame>("SetStgFrame", &StgStageBindings::Func_SetStgFrame),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetItemRenderPriorityI>(
        "SetItemRenderPriorityI", &StgStageBindings::Func_SetItemRenderPriorityI
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetShotRenderPriorityI>(
        "SetShotRenderPriorityI", &StgStageBindings::Func_SetShotRenderPriorityI
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetStgFrameRenderPriorityMinI>(
        "GetStgFrameRenderPriorityMinI", &StgStageBindings::Func_GetStgFrameRenderPriorityMinI, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetStgFrameRenderPriorityMaxI>(
        "GetStgFrameRenderPriorityMaxI", &StgStageBindings::Func_GetStgFrameRenderPriorityMaxI, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetItemRenderPriorityI>(
        "GetItemRenderPriorityI", &StgStageBindings::Func_GetItemRenderPriorityI, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetShotRenderPriorityI>(
        "GetShotRenderPriorityI", &StgStageBindings::Func_GetShotRenderPriorityI, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerRenderPriorityI>(
        "GetPlayerRenderPriorityI", &StgStageBindings::Func_GetPlayerRenderPriorityI, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetCameraFocusPermitPriorityI>(
        "GetCameraFocusPermitPriorityI", &StgStageBindings::Func_GetCameraFocusPermitPriorityI, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CloseStgScene>(
        "CloseStgScene", &StgStageBindings::Func_CloseStgScene
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetReplayFps>(
        "GetReplayFps", &StgStageBindings::Func_GetReplayFps, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerObjectID>(
        "GetPlayerObjectID", &StgStageBindings::Func_GetPlayerObjectID, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerSpeed>(
        "SetPlayerSpeed", &StgStageBindings::Func_SetPlayerSpeed, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerClip>(
        "SetPlayerClip", &StgStageBindings::Func_SetPlayerClip, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerLife>(
        "SetPlayerLife", &StgStageBindings::Func_SetPlayerLife, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerSpell>(
        "SetPlayerSpell", &StgStageBindings::Func_SetPlayerSpell, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerPower>(
        "SetPlayerPower", &StgStageBindings::Func_SetPlayerPower, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerInvincibilityFrame>(
        "SetPlayerInvincibilityFrame", &StgStageBindings::Func_SetPlayerInvincibilityFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerDownStateFrame>(
        "SetPlayerDownStateFrame", &StgStageBindings::Func_SetPlayerDownStateFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerRebirthFrame>(
        "SetPlayerRebirthFrame", &StgStageBindings::Func_SetPlayerRebirthFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerRebirthLossFrame>(
        "SetPlayerRebirthLossFrame", &StgStageBindings::Func_SetPlayerRebirthLossFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetPlayerAutoItemCollectLine>(
        "SetPlayerAutoItemCollectLine", &StgStageBindings::Func_SetPlayerAutoItemCollectLine, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetForbidPlayerShot>(
        "SetForbidPlayerShot", &StgStageBindings::Func_SetForbidPlayerShot, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetForbidPlayerSpell>(
        "SetForbidPlayerSpell", &StgStageBindings::Func_SetForbidPlayerSpell, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerX>(
        "GetPlayerX", &StgStageBindings::Func_GetPlayerX, true, NumericBinding::player_x
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerY>(
        "GetPlayerY", &StgStageBindings::Func_GetPlayerY, true, NumericBinding::player_y
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerState>(
        "GetPlayerState", &StgStageBindings::Func_GetPlayerState, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerSpeed>(
        "GetPlayerSpeed", &StgStageBindings::Func_GetPlayerSpeed, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerClip>(
        "GetPlayerClip", &StgStageBindings::Func_GetPlayerClip, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerLife>(
        "GetPlayerLife", &StgStageBindings::Func_GetPlayerLife, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerSpell>(
        "GetPlayerSpell", &StgStageBindings::Func_GetPlayerSpell, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerPower>(
        "GetPlayerPower", &StgStageBindings::Func_GetPlayerPower, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerInvincibilityFrame>(
        "GetPlayerInvincibilityFrame", &StgStageBindings::Func_GetPlayerInvincibilityFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerDownStateFrame>(
        "GetPlayerDownStateFrame", &StgStageBindings::Func_GetPlayerDownStateFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerRebirthFrame>(
        "GetPlayerRebirthFrame", &StgStageBindings::Func_GetPlayerRebirthFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetAngleToPlayer>(
        "GetAngleToPlayer", &StgStageBindings::Func_GetAngleToPlayer, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_IsPermitPlayerShot>(
        "IsPermitPlayerShot", &StgStageBindings::Func_IsPermitPlayerShot, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_IsPermitPlayerSpell>(
        "IsPermitPlayerSpell", &StgStageBindings::Func_IsPermitPlayerSpell, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_IsPlayerLastSpellWait>(
        "IsPlayerLastSpellWait", &StgStageBindings::Func_IsPlayerLastSpellWait, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_IsPlayerSpellActive>(
        "IsPlayerSpellActive", &StgStageBindings::Func_IsPlayerSpellActive, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetPlayerScriptID>(
        "GetPlayerScriptID", &StgStageBindings::Func_GetPlayerScriptID, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetEnemyBossSceneObjectID>(
        "GetEnemyBossSceneObjectID", &StgStageBindings::Func_GetEnemyBossSceneObjectID, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetEnemyBossObjectID>(
        "GetEnemyBossObjectID", &StgStageBindings::Func_GetEnemyBossObjectID
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetAllEnemyID>(
        "GetAllEnemyID", &StgStageBindings::Func_GetAllEnemyID
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetIntersectionRegistedEnemyID>(
        "GetIntersectionRegistedEnemyID", &StgStageBindings::Func_GetIntersectionRegistedEnemyID
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetAllEnemyIntersectionPosition>(
        "GetAllEnemyIntersectionPosition", &StgStageBindings::Func_GetAllEnemyIntersectionPosition
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetEnemyIntersectionPosition>(
        "GetEnemyIntersectionPosition", &StgStageBindings::Func_GetEnemyIntersectionPosition
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetEnemyIntersectionPositionByIdA1>(
        "GetEnemyIntersectionPositionByIdA1", &StgStageBindings::Func_GetEnemyIntersectionPositionByIdA1
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetEnemyIntersectionPositionByIdA2>(
        "GetEnemyIntersectionPositionByIdA2", &StgStageBindings::Func_GetEnemyIntersectionPositionByIdA2
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_LoadEnemyShotData>(
        "LoadEnemyShotData", &StgStageBindings::Func_LoadEnemyShotData
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ReloadEnemyShotData>(
        "ReloadEnemyShotData", &StgStageBindings::Func_ReloadEnemyShotData
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_DeleteShotAll>(
        "DeleteShotAll", &StgStageBindings::Func_DeleteShotAll
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_DeleteShotInCircle>(
        "DeleteShotInCircle", &StgStageBindings::Func_DeleteShotInCircle
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateShotA1>(
        "CreateShotA1", &StgStageBindings::Func_CreateShotA1, true, NumericBinding::shot_a1
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateShotA2>("CreateShotA2", &StgStageBindings::Func_CreateShotA2),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateShotOA1>(
        "CreateShotOA1", &StgStageBindings::Func_CreateShotOA1
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateShotB1>("CreateShotB1", &StgStageBindings::Func_CreateShotB1),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateShotB2>("CreateShotB2", &StgStageBindings::Func_CreateShotB2),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateShotOB1>(
        "CreateShotOB1", &StgStageBindings::Func_CreateShotOB1
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateLooseLaserA1>(
        "CreateLooseLaserA1", &StgStageBindings::Func_CreateLooseLaserA1
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateStraightLaserA1>(
        "CreateStraightLaserA1", &StgStageBindings::Func_CreateStraightLaserA1
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateCurveLaserA1>(
        "CreateCurveLaserA1", &StgStageBindings::Func_CreateCurveLaserA1
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_StgStraightLaserA1>(
        "StgStraightLaserA1", &StgStageBindings::Func_StgStraightLaserA1
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetShotIntersectionCircle>(
        "SetShotIntersectionCircle", &StgStageBindings::Func_SetShotIntersectionCircle
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetShotIntersectionLine>(
        "SetShotIntersectionLine", &StgStageBindings::Func_SetShotIntersectionLine
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetShotIdInCircleA1>(
        "GetShotIdInCircleA1", &StgStageBindings::Func_GetShotIdInCircleA1
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetShotIdInCircleA2>(
        "GetShotIdInCircleA2", &StgStageBindings::Func_GetShotIdInCircleA2
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetShotDelayRenderBlendType>(
        "GetShotDelayRenderBlendType", &StgStageBindings::Func_GetShotDelayRenderBlendType, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetShotDelayRenderBlendType>(
        "SetShotDelayRenderBlendType", &StgStageBindings::Func_SetShotDelayRenderBlendType, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::set_graze_interval>(
        "ObjShot_SetGrazeInvalidFrame", &StgStageBindings::set_graze_interval, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetShotCount>(
        "GetShotCount", &StgStageBindings::Func_GetShotCount, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetShotAutoDeleteClip>(
        "SetShotAutoDeleteClip", &StgStageBindings::Func_SetShotAutoDeleteClip, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_GetShotDataInfoA1>(
        "GetShotDataInfoA1", &StgStageBindings::Func_GetShotDataInfoA1, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_StartShotScript>(
        "StartShotScript", &StgStageBindings::Func_StartShotScript
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateItemA1>(
        "CreateItemA1", &StgStageBindings::Func_CreateItemA1, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateItemA2>(
        "CreateItemA2", &StgStageBindings::Func_CreateItemA2, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateItemU1>(
        "CreateItemU1", &StgStageBindings::Func_CreateItemU1, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateItemU2>(
        "CreateItemU2", &StgStageBindings::Func_CreateItemU2, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CreateItemScore>(
        "CreateItemScore", &StgStageBindings::Func_CreateItemScore, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CollectAllItems>(
        "CollectAllItems", &StgStageBindings::Func_CollectAllItems
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CollectItemsByType>(
        "CollectItemsByType", &StgStageBindings::Func_CollectItemsByType
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CollectItemsInCircle>(
        "CollectItemsInCircle", &StgStageBindings::Func_CollectItemsInCircle
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_CancelCollectItems>(
        "CancelCollectItems", &StgStageBindings::Func_CancelCollectItems
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_StartItemScript>(
        "StartItemScript", &StgStageBindings::Func_StartItemScript
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_SetDefaultBonusItemEnable>(
        "SetDefaultBonusItemEnable", &StgStageBindings::Func_SetDefaultBonusItemEnable
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_LoadItemData>("LoadItemData", &StgStageBindings::Func_LoadItemData),
      DxAdapter::bind<Host, &StgStageBindings::Func_ReloadItemData>(
        "ReloadItemData", &StgStageBindings::Func_ReloadItemData
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_StartSlow>("StartSlow", &StgStageBindings::Func_StartSlow),
      DxAdapter::bind<Host, &StgStageBindings::Func_StopSlow>("StopSlow", &StgStageBindings::Func_StopSlow),
      DxAdapter::bind<Host, &StgStageBindings::Func_IsIntersected_Line_Circle>(
        "IsIntersected_Line_Circle", &StgStageBindings::Func_IsIntersected_Line_Circle, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_IsIntersected_Obj_Obj>(
        "IsIntersected_Obj_Obj", &StgStageBindings::Func_IsIntersected_Obj_Obj, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetX>(
        "ObjMove_SetX", &StgStageBindings::Func_ObjMove_SetX, true, NumericBinding::set_x
      ),
    };
  }

  static consteval auto stage_second() {
    return std::array{
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetY>(
        "ObjMove_SetY", &StgStageBindings::Func_ObjMove_SetY, true, NumericBinding::set_y
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetPosition>(
        "ObjMove_SetPosition", &StgStageBindings::Func_ObjMove_SetPosition, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetSpeed>(
        "ObjMove_SetSpeed", &StgStageBindings::Func_ObjMove_SetSpeed, true, NumericBinding::set_speed
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetAngle>(
        "ObjMove_SetAngle", &StgStageBindings::Func_ObjMove_SetAngle, true, NumericBinding::set_angle
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetAcceleration>(
        "ObjMove_SetAcceleration", &StgStageBindings::Func_ObjMove_SetAcceleration, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetMaxSpeed>(
        "ObjMove_SetMaxSpeed", &StgStageBindings::Func_ObjMove_SetMaxSpeed, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetAngularVelocity>(
        "ObjMove_SetAngularVelocity", &StgStageBindings::Func_ObjMove_SetAngularVelocity, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetDestAtSpeed>(
        "ObjMove_SetDestAtSpeed", &StgStageBindings::Func_ObjMove_SetDestAtSpeed, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetDestAtFrame>(
        "ObjMove_SetDestAtFrame", &StgStageBindings::Func_ObjMove_SetDestAtFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_SetDestAtWeight>(
        "ObjMove_SetDestAtWeight", &StgStageBindings::Func_ObjMove_SetDestAtWeight, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_AddPatternA1>(
        "ObjMove_AddPatternA1", &StgStageBindings::Func_ObjMove_AddPatternA1, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_AddPatternA2>(
        "ObjMove_AddPatternA2", &StgStageBindings::Func_ObjMove_AddPatternA2, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_AddPatternA3>(
        "ObjMove_AddPatternA3", &StgStageBindings::Func_ObjMove_AddPatternA3, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_AddPatternA4>(
        "ObjMove_AddPatternA4", &StgStageBindings::Func_ObjMove_AddPatternA4, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_AddPatternB1>(
        "ObjMove_AddPatternB1", &StgStageBindings::Func_ObjMove_AddPatternB1, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_AddPatternB2>(
        "ObjMove_AddPatternB2", &StgStageBindings::Func_ObjMove_AddPatternB2, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_AddPatternB3>(
        "ObjMove_AddPatternB3", &StgStageBindings::Func_ObjMove_AddPatternB3, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_GetX>(
        "ObjMove_GetX", &StgStageBindings::Func_ObjMove_GetX, true, NumericBinding::get_x
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_GetY>(
        "ObjMove_GetY", &StgStageBindings::Func_ObjMove_GetY, true, NumericBinding::get_y
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_GetSpeed>(
        "ObjMove_GetSpeed", &StgStageBindings::Func_ObjMove_GetSpeed, true, NumericBinding::get_speed
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjMove_GetAngle>(
        "ObjMove_GetAngle", &StgStageBindings::Func_ObjMove_GetAngle, true, NumericBinding::get_angle
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemy_Create>(
        "ObjEnemy_Create", &StgStageBindings::Func_ObjEnemy_Create
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemy_Regist>(
        "ObjEnemy_Regist", &StgStageBindings::Func_ObjEnemy_Regist
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemy_GetInfo>(
        "ObjEnemy_GetInfo", &StgStageBindings::Func_ObjEnemy_GetInfo, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemy_SetLife>(
        "ObjEnemy_SetLife", &StgStageBindings::Func_ObjEnemy_SetLife, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemy_AddLife>(
        "ObjEnemy_AddLife", &StgStageBindings::Func_ObjEnemy_AddLife, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemy_SetDamageRate>(
        "ObjEnemy_SetDamageRate", &StgStageBindings::Func_ObjEnemy_SetDamageRate, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemy_AddIntersectionCircleA>(
        "ObjEnemy_AddIntersectionCircleA", &StgStageBindings::Func_ObjEnemy_AddIntersectionCircleA, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemy_SetIntersectionCircleToShot>(
        "ObjEnemy_SetIntersectionCircleToShot", &StgStageBindings::Func_ObjEnemy_SetIntersectionCircleToShot, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemy_SetIntersectionCircleToPlayer>(
        "ObjEnemy_SetIntersectionCircleToPlayer", &StgStageBindings::Func_ObjEnemy_SetIntersectionCircleToPlayer, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemyBossScene_Create>(
        "ObjEnemyBossScene_Create", &StgStageBindings::Func_ObjEnemyBossScene_Create
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemyBossScene_Regist>(
        "ObjEnemyBossScene_Regist", &StgStageBindings::Func_ObjEnemyBossScene_Regist
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemyBossScene_Add>(
        "ObjEnemyBossScene_Add", &StgStageBindings::Func_ObjEnemyBossScene_Add
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemyBossScene_LoadInThread>(
        "ObjEnemyBossScene_LoadInThread", &StgStageBindings::Func_ObjEnemyBossScene_LoadInThread
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemyBossScene_GetInfo>(
        "ObjEnemyBossScene_GetInfo", &StgStageBindings::Func_ObjEnemyBossScene_GetInfo, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemyBossScene_SetSpellTimer>(
        "ObjEnemyBossScene_SetSpellTimer", &StgStageBindings::Func_ObjEnemyBossScene_SetSpellTimer, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjEnemyBossScene_StartSpell>(
        "ObjEnemyBossScene_StartSpell", &StgStageBindings::Func_ObjEnemyBossScene_StartSpell
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_Create>(
        "ObjShot_Create", &StgStageBindings::Func_ObjShot_Create
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_Regist>(
        "ObjShot_Regist", &StgStageBindings::Func_ObjShot_Regist
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetAutoDelete>(
        "ObjShot_SetAutoDelete", &StgStageBindings::Func_ObjShot_SetAutoDelete, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_FadeDelete>(
        "ObjShot_FadeDelete", &StgStageBindings::Func_ObjShot_FadeDelete, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetDeleteFrame>(
        "ObjShot_SetDeleteFrame", &StgStageBindings::Func_ObjShot_SetDeleteFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetDelay>(
        "ObjShot_SetDelay", &StgStageBindings::Func_ObjShot_SetDelay, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetSpellResist>(
        "ObjShot_SetSpellResist", &StgStageBindings::Func_ObjShot_SetSpellResist, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetGraphic>(
        "ObjShot_SetGraphic", &StgStageBindings::Func_ObjShot_SetGraphic, true
      ),
    };
  }

  static consteval auto stage_last() {
    return std::array{
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetSourceBlendType>(
        "ObjShot_SetSourceBlendType", &StgStageBindings::Func_ObjShot_SetSourceBlendType, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetDamage>(
        "ObjShot_SetDamage", &StgStageBindings::Func_ObjShot_SetDamage, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetPenetration>(
        "ObjShot_SetPenetration", &StgStageBindings::Func_ObjShot_SetPenetration, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetEraseShot>(
        "ObjShot_SetEraseShot", &StgStageBindings::Func_ObjShot_SetEraseShot, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetSpellFactor>(
        "ObjShot_SetSpellFactor", &StgStageBindings::Func_ObjShot_SetSpellFactor, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_ToItem>(
        "ObjShot_ToItem", &StgStageBindings::Func_ObjShot_ToItem
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_AddShotA1>(
        "ObjShot_AddShotA1", &StgStageBindings::Func_ObjShot_AddShotA1, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_AddShotA2>(
        "ObjShot_AddShotA2", &StgStageBindings::Func_ObjShot_AddShotA2, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetIntersectionCircleA1>(
        "ObjShot_SetIntersectionCircleA1", &StgStageBindings::Func_ObjShot_SetIntersectionCircleA1, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetIntersectionCircleA2>(
        "ObjShot_SetIntersectionCircleA2", &StgStageBindings::Func_ObjShot_SetIntersectionCircleA2, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetIntersectionLine>(
        "ObjShot_SetIntersectionLine", &StgStageBindings::Func_ObjShot_SetIntersectionLine, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetIntersectionEnable>(
        "ObjShot_SetIntersectionEnable", &StgStageBindings::Func_ObjShot_SetIntersectionEnable, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_SetItemChange>(
        "ObjShot_SetItemChange", &StgStageBindings::Func_ObjShot_SetItemChange, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_GetDelay>(
        "ObjShot_GetDelay", &StgStageBindings::Func_ObjShot_GetDelay, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_GetDamage>(
        "ObjShot_GetDamage", &StgStageBindings::Func_ObjShot_GetDamage, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_GetPenetration>(
        "ObjShot_GetPenetration", &StgStageBindings::Func_ObjShot_GetPenetration, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_IsSpellResist>(
        "ObjShot_IsSpellResist", &StgStageBindings::Func_ObjShot_IsSpellResist, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjShot_GetImageID>(
        "ObjShot_GetImageID", &StgStageBindings::Func_ObjShot_GetImageID, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjLaser_SetLength>(
        "ObjLaser_SetLength", &StgStageBindings::Func_ObjLaser_SetLength, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjLaser_SetRenderWidth>(
        "ObjLaser_SetRenderWidth", &StgStageBindings::Func_ObjLaser_SetRenderWidth, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjLaser_SetIntersectionWidth>(
        "ObjLaser_SetIntersectionWidth", &StgStageBindings::Func_ObjLaser_SetIntersectionWidth, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjLaser_SetInvalidLength>(
        "ObjLaser_SetInvalidLength", &StgStageBindings::Func_ObjLaser_SetInvalidLength, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjLaser_SetGrazeInvalidFrame>(
        "ObjLaser_SetGrazeInvalidFrame", &StgStageBindings::Func_ObjLaser_SetGrazeInvalidFrame, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjLaser_SetItemDistance>(
        "ObjLaser_SetItemDistance", &StgStageBindings::Func_ObjLaser_SetItemDistance, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjLaser_GetLength>(
        "ObjLaser_GetLength", &StgStageBindings::Func_ObjLaser_GetLength, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjLaser_GetRenderWidth>(
        "ObjLaser_GetRenderWidth", &StgStageBindings::Func_ObjLaser_GetRenderWidth, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjLaser_GetIntersectionWidth>(
        "ObjLaser_GetIntersectionWidth", &StgStageBindings::Func_ObjLaser_GetIntersectionWidth, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjStLaser_SetAngle>(
        "ObjStLaser_SetAngle", &StgStageBindings::Func_ObjStLaser_SetAngle, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjStLaser_GetAngle>(
        "ObjStLaser_GetAngle", &StgStageBindings::Func_ObjStLaser_GetAngle, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjStLaser_SetSource>(
        "ObjStLaser_SetSource", &StgStageBindings::Func_ObjStLaser_SetSource, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjCrLaser_SetTipDecrement>(
        "ObjCrLaser_SetTipDecrement", &StgStageBindings::Func_ObjCrLaser_SetTipDecrement, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjItem_Create>(
        "ObjItem_Create", &StgStageBindings::Func_ObjItem_Create, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjItem_Regist>(
        "ObjItem_Regist", &StgStageBindings::Func_ObjItem_Regist, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjItem_SetItemID>(
        "ObjItem_SetItemID", &StgStageBindings::Func_ObjItem_SetItemID, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjItem_SetRenderScoreEnable>(
        "ObjItem_SetRenderScoreEnable", &StgStageBindings::Func_ObjItem_SetRenderScoreEnable, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjItem_SetAutoCollectEnable>(
        "ObjItem_SetAutoCollectEnable", &StgStageBindings::Func_ObjItem_SetAutoCollectEnable, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjItem_SetDefinedMovePatternA1>(
        "ObjItem_SetDefinedMovePatternA1", &StgStageBindings::Func_ObjItem_SetDefinedMovePatternA1, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjItem_GetInfo>(
        "ObjItem_GetInfo", &StgStageBindings::Func_ObjItem_GetInfo, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjPlayer_AddIntersectionCircleA1>(
        "ObjPlayer_AddIntersectionCircleA1", &StgStageBindings::Func_ObjPlayer_AddIntersectionCircleA1, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjPlayer_AddIntersectionCircleA2>(
        "ObjPlayer_AddIntersectionCircleA2", &StgStageBindings::Func_ObjPlayer_AddIntersectionCircleA2, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjPlayer_ClearIntersection>(
        "ObjPlayer_ClearIntersection", &StgStageBindings::Func_ObjPlayer_ClearIntersection, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjCol_IsIntersected>(
        "ObjCol_IsIntersected", &StgStageBindings::Func_ObjCol_IsIntersected, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjCol_GetListOfIntersectedEnemyID>(
        "ObjCol_GetListOfIntersectedEnemyID", &StgStageBindings::Func_ObjCol_GetListOfIntersectedEnemyID, true
      ),
      DxAdapter::bind<Host, &StgStageBindings::Func_ObjCol_GetIntersectedCount>(
        "ObjCol_GetIntersectedCount", &StgStageBindings::Func_ObjCol_GetIntersectedCount, true
      )
    };
  }
};

inline constexpr std::array stg_stagesystem_constants{dx_constant<0>("__stgSystemFunction__")};
inline constexpr std::array stg_stageitem_constants{
  dx_constant<1100>("EV_GET_ITEM"),
  dx_constant<19>("EV_DELETE_SHOT_TO_ITEM"),
  dx_constant<1001>("EV_GRAZE")
};
inline constexpr std::array stg_stageshot_constants{
  dx_constant<18>("EV_DELETE_SHOT_IMMEDIATE"),
  dx_constant<19>("EV_DELETE_SHOT_TO_ITEM"),
  dx_constant<20>("EV_DELETE_SHOT_FADE")
};

template<class Host, class Ports>
class StgStageShotBindings {
  auto self_stageshot() noexcept -> Host& { return *static_cast<Host*>(this); }

 public:
  template<class T, class P = Ports>
  using Ref = typename P::template Ref<T>;
  template<class T, class P = Ports>
  using Local = typename P::template Local<T>;
  template<class T, class P = Ports>
  using Weak = typename P::template Weak<T>;

  struct SetShotDeleteEventEnableArgs {
    using Signature = Parameters<int, bool>;
    int  type{};
    bool bEnable{};
  };

  auto Func_SetShotDeleteEventEnable(SetShotDeleteEventEnableArgs params) -> void {
    auto& [type, bEnable] = params;
    using StgShotManager  = typename Ports::StgShotManager;
    if (!self_stageshot().stageController_) return;
    StgShotManager* shotManager = self_stageshot().stageController_->GetShotManager();
    if (shotManager == nullptr) return;
    shotManager->SetDeleteEventEnableByType(type, bEnable);
  }

  static consteval auto stageshot_functions() {
    return std::array{DxAdapter::bind<Host, &StgStageShotBindings::Func_SetShotDeleteEventEnable>(
      "SetShotDeleteEventEnable", &StgStageShotBindings::Func_SetShotDeleteEventEnable
    )};
  }
};

inline constexpr std::array stg_stageplayer_constants{
  dx_constant<1000>("EV_REQUEST_SPELL"),
  dx_constant<1001>("EV_GRAZE"),
  dx_constant<1002>("EV_HIT"),
  dx_constant<1100>("EV_GET_ITEM")
};

template<class Host, class Ports>
class StgStagePlayerBindings {
  auto self_stageplayer() noexcept -> Host& { return *static_cast<Host*>(this); }

 public:
  template<class T, class P = Ports>
  using Ref = typename P::template Ref<T>;
  template<class T, class P = Ports>
  using Local = typename P::template Local<T>;
  template<class T, class P = Ports>
  using Weak = typename P::template Weak<T>;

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

  auto Func_CreatePlayerShotA1(CreatePlayerShotA1Args params) -> ScriptValue {
    if (self_stageplayer().objManager_ == nullptr) return {};
    auto& [vm, posX, posY, speed, angle, damage, life, idShot] = params;
    using ShotView                                             = typename Host::ShotViewType;
    using StgPlayerObject                                      = typename Ports::StgPlayerObject;
    if (!self_stageplayer().stageController_) return {};
    auto* const manager = self_stageplayer().stageController_->GetShotManager();
    if (!manager) return {};
    Local<StgPlayerObject> objPlayer = self_stageplayer().stageController_->GetPlayerObject();
    if (objPlayer != nullptr && !objPlayer->IsPermitShot()) return ScriptValue();

    auto&    world = self_stageplayer().stage_objects();
    int      id    = world.AddNormal(self_stageplayer().GetScriptID());
    ShotView obj(world, id);
    if (id != Host::ID_INVALID) {
      manager->AddShot(obj);

      obj->SetOwnerType(ShotView::OWNER_PLAYER);
      obj->SetX(posX);
      obj->SetY(posY);
      obj.motion()->SetSpeed(speed);
      obj.motion()->SetDirectionAngle(angle);
      obj->SetLife(life);
      obj->SetDamage(damage);
      obj->SetShotDataID(idShot);
    }

    return ScriptValue(vm.get_engine()->get_real_type(), number<double>(id));
  }

  auto Func_CallSpell() -> void {
    using StgPlayerObject = typename Ports::StgPlayerObject;
    if (!self_stageplayer().stageController_) return;
    Local<StgPlayerObject> objPlayer = self_stageplayer().stageController_->GetPlayerObject();
    if (objPlayer == nullptr) return;

    objPlayer->CallSpell();
  }

  auto Func_LoadPlayerShotData(std::wstring path) -> bool {
    using PathProperty   = typename Ports::PathProperty;
    using StgShotManager = typename Ports::StgShotManager;
    if (!self_stageplayer().stageController_) return {};
    StgShotManager* shotManager = self_stageplayer().stageController_->GetShotManager();
    if (shotManager == nullptr) return {};

    path = PathProperty::GetUnique(path);

    bool res = shotManager->LoadPlayerShotData(path);
    return res;
  }

  auto Func_ReloadPlayerShotData(std::wstring path) -> bool {
    using PathProperty   = typename Ports::PathProperty;
    using StgShotManager = typename Ports::StgShotManager;
    if (!self_stageplayer().stageController_) return {};
    StgShotManager* shotManager = self_stageplayer().stageController_->GetShotManager();
    if (shotManager == nullptr) return {};

    path = PathProperty::GetUnique(path);

    bool res = shotManager->LoadPlayerShotData(path, true);
    return res;
  }

  auto Func_GetSpellManageObject() -> double {
    using StgPlayerObject            = typename Ports::StgPlayerObject;
    using StgPlayerSpellManageObject = typename Ports::StgPlayerSpellManageObject;
    if (!self_stageplayer().stageController_) return {};
    Local<StgPlayerObject> obj = self_stageplayer().stageController_->GetPlayerObject();
    int                    id  = Host::ID_INVALID;
    if (obj != nullptr) {
      Local<StgPlayerSpellManageObject> objManage = obj->GetSpellManageObject();
      if (objManage != nullptr) { id = objManage->GetObjectID(); }
    }
    return id;
  }

  auto Func_ObjSpell_Create() -> double {
    using StgPlayerSpellObject = typename Ports::StgPlayerSpellObject;
    if (!self_stageplayer().stageController_) return {};
    if (self_stageplayer().objManager_ == nullptr) return {};
    if (!self_stageplayer().CheckRunInMainThread()) return {};

    Local<StgPlayerSpellObject> obj = Ports::template make<StgPlayerSpellObject>(self_stageplayer().stageController_);
    if (obj == nullptr) return {};

    int id = Host::ID_INVALID;
    if (obj != nullptr) {
      obj->SetObjectManager(self_stageplayer().objManager_.get());
      id = self_stageplayer().AddObject(obj, false);
    }
    return id;
  }

  auto Func_ObjSpell_Regist(int id) -> void {
    using StgPlayerSpellObject = typename Ports::StgPlayerSpellObject;
    if (!self_stageplayer().stageController_) return;
    Local<StgPlayerSpellObject> objSpell =
      Ports::template cast_shared<StgPlayerSpellObject>(self_stageplayer().stageController_->GetMainRenderObject(id));
    if (objSpell != nullptr) { self_stageplayer().ActivateObject(objSpell->GetObjectID(), true); }
  }

  struct ObjSpell_SetDamageArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double damage{};
  };

  auto Func_ObjSpell_SetDamage(ObjSpell_SetDamageArgs params) -> void {
    auto& [id, damage]         = params;
    using StgPlayerSpellObject = typename Ports::StgPlayerSpellObject;
    if (!self_stageplayer().stageController_) return;
    Local<StgPlayerSpellObject> objSpell =
      Ports::template cast_shared<StgPlayerSpellObject>(self_stageplayer().stageController_->GetMainRenderObject(id));
    if (objSpell == nullptr) return;

    objSpell->SetDamage(damage);
  }

  struct ObjSpell_SetPenetrationArgs {
    using Signature = Parameters<int, double>;
    int    id{};
    double life{};
  };

  auto Func_ObjSpell_SetPenetration(ObjSpell_SetPenetrationArgs params) -> void {
    auto& [id, life]           = params;
    using StgPlayerSpellObject = typename Ports::StgPlayerSpellObject;
    if (!self_stageplayer().stageController_) return;
    Local<StgPlayerSpellObject> objSpell =
      Ports::template cast_shared<StgPlayerSpellObject>(self_stageplayer().stageController_->GetMainRenderObject(id));
    if (objSpell == nullptr) return;

    objSpell->SetLife(life);
  }

  struct ObjSpell_SetEraseShotArgs {
    using Signature = Parameters<int, bool>;
    int  id{};
    bool bEraseShot{};
  };

  auto Func_ObjSpell_SetEraseShot(ObjSpell_SetEraseShotArgs params) -> void {
    auto& [id, bEraseShot]     = params;
    using StgPlayerSpellObject = typename Ports::StgPlayerSpellObject;
    if (!self_stageplayer().stageController_) return;
    Local<StgPlayerSpellObject> objSpell =
      Ports::template cast_shared<StgPlayerSpellObject>(self_stageplayer().stageController_->GetMainRenderObject(id));
    if (objSpell == nullptr) return;

    objSpell->SetEraseShot(bEraseShot);
  }

  struct ObjSpell_SetIntersectionCircleArgs {
    using Signature = Parameters<int, int, int, int>;
    int id{};
    int px{};
    int py{};
    int radius{};
  };

  auto Func_ObjSpell_SetIntersectionCircle(ObjSpell_SetIntersectionCircleArgs params) -> void {
    auto& [id, px, py, radius]  = params;
    using StgIntersectionTarget = typename Ports::StgIntersectionTarget;
    using StgPlayerSpellObject  = typename Ports::StgPlayerSpellObject;
    if (!self_stageplayer().stageController_) return;
    Local<StgPlayerSpellObject> objSpell =
      Ports::template cast_shared<StgPlayerSpellObject>(self_stageplayer().stageController_->GetMainRenderObject(id));
    if (objSpell == nullptr) return;

    Weak<StgPlayerSpellObject> weak    = objSpell;
    auto* const                manager = self_stageplayer().stageController_->GetIntersectionManager();
    if (!manager) return;
    manager->AddTarget(
      collision::Circle{double(px), double(py), double(radius)},
      weak,
      StgIntersectionTarget::TYPE_PLAYER_SPELL,
      objSpell->IsEraseShot() ? collision::erase_shot : 0
    );
  }

  struct ObjSpell_SetIntersectionLineArgs {
    using Signature = Parameters<int, int, int, int, int, int>;
    int id{};
    int px1{};
    int py1{};
    int px2{};
    int py2{};
    int width{};
  };

  auto Func_ObjSpell_SetIntersectionLine(ObjSpell_SetIntersectionLineArgs params) -> void {
    auto& [id, px1, py1, px2, py2, width] = params;
    using StgIntersectionTarget           = typename Ports::StgIntersectionTarget;
    using StgPlayerSpellObject            = typename Ports::StgPlayerSpellObject;
    if (!self_stageplayer().stageController_) return;
    Local<StgPlayerSpellObject> objSpell =
      Ports::template cast_shared<StgPlayerSpellObject>(self_stageplayer().stageController_->GetMainRenderObject(id));
    if (objSpell == nullptr) return;

    Weak<StgPlayerSpellObject> weak    = objSpell;
    auto* const                manager = self_stageplayer().stageController_->GetIntersectionManager();
    if (!manager) return;
    manager->AddTarget(
      collision::Segment({double(px1), double(py1)}, {double(px2), double(py2)}, double(width)),
      weak,
      StgIntersectionTarget::TYPE_PLAYER_SPELL,
      objSpell->IsEraseShot() ? collision::erase_shot : 0
    );
  }

  static consteval auto stageplayer_functions() {
    return std::array{
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_CreatePlayerShotA1>(
        "CreatePlayerShotA1", &StgStagePlayerBindings::Func_CreatePlayerShotA1
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_CallSpell>(
        "CallSpell", &StgStagePlayerBindings::Func_CallSpell
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_LoadPlayerShotData>(
        "LoadPlayerShotData", &StgStagePlayerBindings::Func_LoadPlayerShotData
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_ReloadPlayerShotData>(
        "ReloadPlayerShotData", &StgStagePlayerBindings::Func_ReloadPlayerShotData
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_GetSpellManageObject>(
        "GetSpellManageObject", &StgStagePlayerBindings::Func_GetSpellManageObject
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_ObjSpell_Create>(
        "ObjSpell_Create", &StgStagePlayerBindings::Func_ObjSpell_Create
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_ObjSpell_Regist>(
        "ObjSpell_Regist", &StgStagePlayerBindings::Func_ObjSpell_Regist
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_ObjSpell_SetDamage>(
        "ObjSpell_SetDamage", &StgStagePlayerBindings::Func_ObjSpell_SetDamage, true
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_ObjSpell_SetPenetration>(
        "ObjSpell_SetPenetration", &StgStagePlayerBindings::Func_ObjSpell_SetPenetration, true
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_ObjSpell_SetEraseShot>(
        "ObjSpell_SetEraseShot", &StgStagePlayerBindings::Func_ObjSpell_SetEraseShot, true
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_ObjSpell_SetIntersectionCircle>(
        "ObjSpell_SetIntersectionCircle", &StgStagePlayerBindings::Func_ObjSpell_SetIntersectionCircle, true
      ),
      DxAdapter::bind<Host, &StgStagePlayerBindings::Func_ObjSpell_SetIntersectionLine>(
        "ObjSpell_SetIntersectionLine", &StgStagePlayerBindings::Func_ObjSpell_SetIntersectionLine, true
      )
    };
  }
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
}  // namespace engine::script
