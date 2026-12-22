module dnc.engine.stg.game;
import std;

namespace engine::stg::game {
using script::to_mbcs;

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
  if (objManager_ == nullptr) return nullptr;
  auto& world = static_cast<StgStageScriptObjectManager&>(Objects());
  if (!world.Shot(id)) return as_stg<StgIntersectionObject>(world.GetObjectPointer(id));
  if (auto* hit = world.Hit(id, false).get()) return hit;
  return world.Extras().records.find(id);
}

auto target_distance(TargetPosition point, TargetPosition origin) noexcept -> std::int64_t {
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

double StgStageScript::CreateNormalShot(StgStageScript* script, double const* args) {
  using ShotView = ShotViewType;
  if (!script || !args || !script->stageController_ || script->objManager_ == nullptr) return ID_INVALID;
  StgStageController* stageController = script->stageController_;

  auto* shots = stageController->GetShotManager();
  if (!shots) return ID_INVALID;
  auto&    world = static_cast<StgStageScriptObjectManager&>(script->Objects());
  int      id    = world.AddNormal(script->GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    shots->AddShot(obj);
    double posX      = args[0];
    double posY      = args[1];
    double speed     = args[2];
    double angle     = args[3];
    int    idShot    = number<int>(args[4]);
    int    delay     = number<int>(args[5]);
    int    typeOwner = script->GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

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

int StgStageScript::create_item(ItemRequest request) {
  using StgMovePattern                     = stg::MovePattern;
  auto [custom, type, x, y, score, target] = request;
  if (!stageController_) return ID_INVALID;
  if (!CheckRunInMainThread()) return ID_INVALID;
  auto* items = stageController_->GetItemManager();
  if (!items) return ID_INVALID;
  auto id = items->CreateItem(custom ? StgItemManager::ITEM_USER : type, GetScriptID());
  if (id != ID_INVALID) {
    auto objects = stageController_->GetMainObjectManager();
    if (objects == nullptr) return ID_INVALID;
    auto* mover = objects->Movement(id);
    if (!mover) return ID_INVALID;
    if (!mover->GetPattern()) return ID_INVALID;
    mover->SetPositionX(x);
    mover->SetPositionY(y);
    objects->items_.score[objects->Index(id)] = score;
    auto dest = target ? POINT{(*target)[0], (*target)[1]} : POINT{x, number<int>(double(y) - 128)};
    mover->GetPattern()->SetToPosition({double(dest.x), double(dest.y)});
    if (custom) {
      items->SetImage({id, type});
      mover = objects->Movement(id);
      if (!mover || !mover->GetPattern()) return ID_INVALID;
      mover->GetPattern()->SetItemMoveType(StgMovePattern::MOVE_TOPOSITION_A);
    }
  }
  return id;
}

auto StgStageScript::Func_SaveCommonDataAreaToReplayFile(std::wstring const& name) -> bool {
  if (!stageController_) return {};
  std::shared_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();
  if (infoStage == nullptr) return {};
  std::shared_ptr<ReplayInformation::StageData> replayStageData   = infoStage->GetReplayData();
  ScriptCommonDataManager*                      commonDataManager = GetCommonDataManager();
  if (commonDataManager == nullptr) return {};

  if (infoStage->IsReplay()) {
    RaiseError(L"call only in normal play (not replay)");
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

auto StgStageScript::Func_LoadCommonDataAreaFromReplayFile(std::wstring const& name) -> bool {
  if (!stageController_) return {};
  std::shared_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();
  if (infoStage == nullptr) return {};
  std::shared_ptr<ReplayInformation::StageData> replayStageData   = infoStage->GetReplayData();
  ScriptCommonDataManager*                      commonDataManager = GetCommonDataManager();
  if (commonDataManager == nullptr) return {};

  if (!infoStage->IsReplay()) {
    RaiseError(L"call only in replay");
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

auto StgStageScript::Func_GetMainStgScriptPath() -> std::wstring {
  if (!stageController_) return {};
  auto const stage_info = stageController_->GetStageInformation();
  if (stage_info == nullptr) return {};
  std::shared_ptr<ScriptInformation> infoMain = stage_info->GetMainScriptInformation();
  if (infoMain == nullptr) return {};

  std::wstring path = infoMain->GetScriptPath();
  path              = PathProperty::GetUnique(path);

  return path;
}

auto StgStageScript::Func_GetMainStgScriptDirectory() -> std::wstring {
  if (!stageController_) return {};
  auto const stage_info = stageController_->GetStageInformation();
  if (stage_info == nullptr) return {};
  std::shared_ptr<ScriptInformation> infoMain = stage_info->GetMainScriptInformation();
  if (infoMain == nullptr) return {};

  std::wstring path = infoMain->GetScriptPath();
  path              = PathProperty::GetUnique(path);

  std::wstring dir = PathProperty::GetFileDirectory(path);

  return dir;
}

auto StgStageScript::Func_SetStgFrame(SetStgFrameArgs params) -> void {
  auto& [left, top, right, bottom, min, max] = params;
  if (!stageController_) return;
  RECT rect{};
  rect.left   = number<int>(left);
  rect.top    = number<int>(top);
  rect.right  = number<int>(right);
  rect.bottom = number<int>(bottom);

  std::shared_ptr<StgStageInformation> stageInfo = stageController_->GetStageInformation();
  if (stageInfo == nullptr) return;
  stageInfo->SetStgFrameRect(rect);
  stageInfo->SetStgFrameMinPriority(min);
  stageInfo->SetStgFrameMaxPriority(max);
}

bool StgStageScript::valid_priority(int priority) {
  if (priority < 0 || objManager_ == nullptr) return false;
  return priority < objManager_->GetRenderBucketCapacity();
}

auto StgStageScript::Func_SetItemRenderPriorityI(int pri) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgStageInformation> info = stageController_->GetStageInformation();
  if (info == nullptr) return;

  if (info != nullptr && valid_priority(pri)) info->SetItemObjectPriority(pri);
}

auto StgStageScript::Func_SetShotRenderPriorityI(int pri) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgStageInformation> info = stageController_->GetStageInformation();
  if (info == nullptr) return;

  if (info != nullptr && valid_priority(pri)) info->SetShotObjectPriority(pri);
}

auto StgStageScript::Func_GetStgFrameRenderPriorityMinI() -> double {
  if (!stageController_) return {};
  auto const stage_info = stageController_->GetStageInformation();
  if (stage_info == nullptr) return {};
  double res = stage_info->GetStgFrameMinPriority();
  return res;
}

auto StgStageScript::Func_GetStgFrameRenderPriorityMaxI() -> double {
  if (!stageController_) return {};
  auto const stage_info = stageController_->GetStageInformation();
  if (stage_info == nullptr) return {};
  double res = stage_info->GetStgFrameMaxPriority();
  return res;
}

auto StgStageScript::Func_GetItemRenderPriorityI() -> double {
  if (!stageController_) return {};
  auto const stage_info = stageController_->GetStageInformation();
  if (stage_info == nullptr) return {};
  double res = stage_info->GetItemObjectPriority();
  return res;
}

auto StgStageScript::Func_GetShotRenderPriorityI() -> double {
  if (!stageController_) return {};
  auto const stage_info = stageController_->GetStageInformation();
  if (stage_info == nullptr) return {};
  double res = stage_info->GetShotObjectPriority();
  return res;
}

auto StgStageScript::Func_GetPlayerRenderPriorityI() -> double {
  if (objManager_ == nullptr) return {};
  std::shared_ptr<StgStageScriptObjectManager> objectManager = GetStgObjectManager();
  if (objectManager == nullptr) return {};
  int idObjPlayer = objectManager->GetPlayerObjectID();

  double           res = 30;
  StgPlayerObject* obj = as_stg<StgPlayerObject>(GetObjectPointer(idObjPlayer));
  if (obj != nullptr) {
    double pri    = obj->GetRenderPriority();
    int    vacket = objectManager->GetRenderBucketCapacity();
    res           = pri * (vacket - 1);
  }
  return res;
}

auto StgStageScript::Func_GetCameraFocusPermitPriorityI() -> double {
  if (!stageController_) return {};
  auto const stage_info = stageController_->GetStageInformation();
  if (stage_info == nullptr) return {};
  double res = stage_info->GetCameraFocusPermitPriority();
  return res;
}

auto StgStageScript::Func_CloseStgScene() -> void {
  if (!stageController_) return;

  std::shared_ptr<StgStageInformation> info = stageController_->GetStageInformation();
  if (info == nullptr) return;
  info->SetEnd();
}

auto StgStageScript::Func_GetReplayFps() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();
  if (infoStage == nullptr) return {};

  int fps = 0;
  if (infoStage->IsReplay()) {
    std::shared_ptr<ReplayInformation::StageData> replayStageData = infoStage->GetReplayData();
    int                                           frame           = infoStage->GetCurrentFrame();
    fps = number<int>(replayStageData->GetFramePerSecond(frame));
  }

  return number<double>(fps);
}

auto StgStageScript::Func_GetPlayerObjectID() -> double {
  std::shared_ptr<StgStageScriptObjectManager> objectManager = GetStgObjectManager();
  if (objectManager == nullptr) return {};
  double res = objectManager->GetPlayerObjectID();
  return res;
}

auto StgStageScript::Func_SetPlayerSpeed(SetPlayerSpeedArgs params) -> void {
  auto& [speedFast, speedSlow] = params;
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetFastSpeed(speedFast);
  obj->SetSlowSpeed(speedSlow);
}

auto StgStageScript::Func_SetPlayerClip(SetPlayerClipArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [left, top, right, bottom]                           = params;
  std::shared_ptr<StgStageScriptObjectManager> objectManager = GetStgObjectManager();
  if (objectManager == nullptr) return;
  int idObjPlayer = objectManager->GetPlayerObjectID();

  StgPlayerObject* obj = as_stg<StgPlayerObject>(GetObjectPointer(idObjPlayer));
  if (obj == nullptr) return;

  RECT rect{};
  rect.left   = number<int>(left);
  rect.top    = number<int>(top);
  rect.right  = number<int>(right);
  rect.bottom = number<int>(bottom);
  obj->SetClip(rect);
}

auto StgStageScript::Func_SetPlayerLife(double life) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetLife(life);
}

auto StgStageScript::Func_SetPlayerSpell(double spell) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetSpell(spell);
}

auto StgStageScript::Func_SetPlayerPower(double power) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetPower(power);
}

auto StgStageScript::Func_SetPlayerInvincibilityFrame(int invi) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetInvincibilityFrame(invi);
}

auto StgStageScript::Func_SetPlayerDownStateFrame(int frame) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetDownStateFrame(frame);
}

auto StgStageScript::Func_SetPlayerRebirthFrame(int frame) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetRebirthFrame(frame);
  obj->SetRebirthFrameMax(frame);
}

auto StgStageScript::Func_SetPlayerRebirthLossFrame(int frame) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetRebirthLossFrame(frame);
}

auto StgStageScript::Func_SetPlayerAutoItemCollectLine(int posY) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetAutoItemCollectY(posY);
}

auto StgStageScript::Func_SetForbidPlayerShot(bool bForbid) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetForbidShot(bForbid);
}

auto StgStageScript::Func_SetForbidPlayerSpell(bool bForbid) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  if (obj == nullptr) return;

  obj->SetForbidSpell(bForbid);
}

auto StgStageScript::Func_GetPlayerX() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  double                           res = obj != nullptr ? obj->GetX() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerY() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  double                           res = obj != nullptr ? obj->GetY() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerState() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  double                           res = obj != nullptr ? obj->GetState() : StgPlayerObject::STATE_END;
  return res;
}

auto StgStageScript::Func_GetPlayerSpeed() -> std::vector<double> {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();

  std::vector<double> listValue;
  listValue.push_back(obj->GetFastSpeed());
  listValue.push_back(obj->GetSlowSpeed());

  return listValue;
}

auto StgStageScript::Func_GetPlayerClip() -> std::vector<double> {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();

  RECT                clip = obj->GetClip();
  std::vector<double> listValue;
  listValue.push_back(clip.left);
  listValue.push_back(clip.top);
  listValue.push_back(clip.right);
  listValue.push_back(clip.bottom);

  return listValue;
}

auto StgStageScript::Func_GetPlayerLife() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  double                           res = obj != nullptr ? obj->GetLife() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerSpell() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  double                           res = obj != nullptr ? obj->GetSpell() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerPower() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  double                           res = obj != nullptr ? obj->GetPower() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerInvincibilityFrame() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  double                           res = obj != nullptr ? obj->GetInvincibilityFrame() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerDownStateFrame() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  double                           res = obj != nullptr ? obj->GetDownStateFrame() : 0;
  return res;
}

auto StgStageScript::Func_GetPlayerRebirthFrame() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  double                           res = obj != nullptr ? obj->GetRebirthFrame() : 0;
  return res;
}

auto StgStageScript::Func_GetAngleToPlayer(int id) -> double {
  if (objManager_ == nullptr) return {};
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> objPlayer = stageController_->GetPlayerObject();
  if (objPlayer == nullptr) return -1.0;
  double px = objPlayer->GetPositionX();
  double py = objPlayer->GetPositionY();

  math::Vec3 pos;
  if (!Objects().Position(id, pos)) return -1.0;
  double tx = pos.x;
  double ty = pos.y;

  double angle = ::engine::math::atan2(py - ty, px - tx) * 180 / std::numbers::pi;
  return number<double>(angle);
}

auto StgStageScript::Func_IsPermitPlayerShot() -> bool {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  bool                             res = obj != nullptr ? obj->IsPermitShot() : false;
  return res;
}

auto StgStageScript::Func_IsPermitPlayerSpell() -> bool {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  bool                             res = obj != nullptr ? obj->IsPermitSpell() : false;
  return res;
}

auto StgStageScript::Func_IsPlayerLastSpellWait() -> bool {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  bool                             res = obj != nullptr ? obj->IsWaitLastSpell() : false;
  return res;
}

auto StgStageScript::Func_IsPlayerSpellActive() -> bool {
  if (!stageController_) return {};
  bool                             res       = false;
  std::shared_ptr<StgPlayerObject> objPlayer = stageController_->GetPlayerObject();
  if (objPlayer != nullptr) {
    std::shared_ptr<StgPlayerSpellManageObject> objSpell = objPlayer->GetSpellManageObject();
    res                                                  = (objSpell != nullptr && !objSpell->IsDeleted());
  }
  return res;
}

auto StgStageScript::Func_GetPlayerScriptID() -> double {
  if (!stageController_) return {};
  StgStageScriptManager* scriptManager = stageController_->GetScriptManagerP();

  std::int64_t res = scriptManager->GetPlayerScriptID();
  return static_cast<double>(res);
}

auto StgStageScript::Func_GetEnemyBossSceneObjectID() -> double {
  if (!stageController_) return {};
  StgEnemyManager* enemyManager = stageController_->GetEnemyManager();

  int                                      res = ID_INVALID;
  std::shared_ptr<StgEnemyBossSceneObject> obj = enemyManager->GetBossSceneObject();
  if (obj != nullptr && !obj->IsDeleted()) res = obj->GetObjectID();

  return res;
}

auto StgStageScript::Func_GetEnemyBossObjectID() -> std::vector<double> {
  if (!stageController_) return {};
  StgEnemyManager*                         enemyManager = stageController_->GetEnemyManager();
  std::shared_ptr<StgEnemyBossSceneObject> scene        = enemyManager->GetBossSceneObject();

  std::vector<double> listLD;
  if (scene != nullptr) {
    std::shared_ptr<StgEnemyBossSceneData> data = scene->GetActiveData();
    if (data != nullptr) {
      std::vector<std::shared_ptr<StgEnemyBossObject>> listEnemy = data->GetEnemyObjectList();
      for (int iEnemy = 0; std::cmp_less(iEnemy, listEnemy.size()); iEnemy++) {
        auto const& obj = listEnemy[iEnemy];
        if (obj->IsDeleted()) continue;
        int id = obj->GetObjectID();
        listLD.push_back(id);
      }
    }
  }

  return listLD;
}

auto StgStageScript::Func_GetAllEnemyID() -> std::vector<double> {
  if (!stageController_) return {};
  StgEnemyManager* enemyManager = stageController_->GetEnemyManager();

  auto& listEnemy = enemyManager->GetEnemyList();

  std::vector<double> listLD;
  auto                itr = listEnemy.begin();
  for (; itr != listEnemy.end(); itr++) {
    auto const& obj = (*itr);
    if (obj->IsDeleted()) continue;
    int id = obj->GetObjectID();
    listLD.push_back(id);
  }

  return listLD;
}

auto StgStageScript::Func_GetIntersectionRegistedEnemyID() -> std::vector<double> {
  if (!stageController_) return {};
  StgIntersectionManager* interSectionManager = stageController_->GetIntersectionManager();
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

auto StgStageScript::Func_GetAllEnemyIntersectionPosition() -> std::vector<ScriptValue> {
  if (!stageController_) return {};
  StgIntersectionManager* interSectionManager = stageController_->GetIntersectionManager();
  if (interSectionManager == nullptr) return {};

  std::vector<ScriptValue> listV;
  auto const*              listPoint = interSectionManager->GetAllEnemyTargetPoint();
  for (std::size_t iPoint = 0; std::cmp_less(iPoint, listPoint->size()); iPoint++) {
    auto const&         target = listPoint->at(iPoint);
    POINT               pos{target.x, target.y};
    std::vector<double> listLD;
    listLD.push_back(pos.x);
    listLD.push_back(pos.y);
    ScriptValue v = CreateRealArrayValue(listLD);
    listV.push_back(v);
  }
  return listV;
}

auto StgStageScript::Func_GetEnemyIntersectionPosition(GetEnemyIntersectionPositionArgs params)
  -> std::vector<ScriptValue> {
  auto& [x, y, countRes] = params;
  if (!stageController_) return {};
  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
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
    listV.push_back(CreateRealArrayValue(std::array{double(pos.x), double(pos.y)}));
  }
  return listV;
}

auto StgStageScript::Func_GetEnemyIntersectionPositionByIdA1(int id) -> std::vector<ScriptValue> {
  if (objManager_ == nullptr) return {};
  if (!stageController_) return {};

  StgEnemyObject* obj = as_stg<StgEnemyObject>(GetObjectPointer(id));

  std::vector<ScriptValue> listV;
  if (obj != nullptr) {
    std::map<std::int64_t, POINT> mapPos;
    int                           enemyX = number<int>(obj->GetPositionX());
    int                           enemyY = number<int>(obj->GetPositionY());

    StgIntersectionManager* interSectionManager = stageController_->GetIntersectionManager();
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
      ScriptValue v = CreateRealArrayValue(listLD);
      listV.push_back(v);
    }
  }

  return listV;
}

auto StgStageScript::Func_GetEnemyIntersectionPositionByIdA2(GetEnemyIntersectionPositionByIdA2Args params)
  -> std::vector<ScriptValue> {
  auto& [id, tX, tY] = params;
  if (!stageController_) return {};

  StgEnemyObject* obj = as_stg<StgEnemyObject>(GetObjectPointer(id));

  std::vector<ScriptValue> listV;
  if (obj != nullptr) {
    std::map<std::int64_t, POINT> mapPos;

    StgIntersectionManager* interSectionManager = stageController_->GetIntersectionManager();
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
      ScriptValue v = CreateRealArrayValue(listLD);
      listV.push_back(v);
    }
  }

  return listV;
}

auto StgStageScript::Func_LoadEnemyShotData(std::wstring path) -> bool {
  if (!stageController_) return {};
  StgShotManager* shotManager = stageController_->GetShotManager();
  if (shotManager == nullptr) return {};

  path = PathProperty::GetUnique(path);

  bool res = shotManager->LoadEnemyShotData(path);

  return res;
}

auto StgStageScript::Func_ReloadEnemyShotData(std::wstring path) -> bool {
  if (!stageController_) return {};
  StgShotManager* shotManager = stageController_->GetShotManager();
  if (shotManager == nullptr) return {};

  path = PathProperty::GetUnique(path);

  bool res = shotManager->LoadEnemyShotData(path, true);

  return res;
}

auto StgStageScript::Func_DeleteShotAll(DeleteShotAllArgs params) -> void {
  auto& [typeDel, typeTo] = params;
  using ShotView          = ShotViewType;
  if (!stageController_) return;
  switch (typeDel) {
  case TYPE_ALL  : typeDel = StgShotManager::DEL_TYPE_ALL; break;
  case TYPE_SHOT : typeDel = StgShotManager::DEL_TYPE_SHOT; break;
  case TYPE_CHILD: typeDel = StgShotManager::DEL_TYPE_CHILD; break;
  default        : break;
  }

  switch (typeTo) {
  case TYPE_IMMEDIATE: typeTo = StgShotManager::TO_TYPE_IMMEDIATE; break;
  case TYPE_FADE     : typeTo = StgShotManager::TO_TYPE_FADE; break;
  case TYPE_ITEM     : typeTo = StgShotManager::TO_TYPE_ITEM; break;
  default            : break;
  }

  auto* const manager = stageController_->GetShotManager();
  if (!manager) return;
  manager->DeleteInCircle({typeDel, typeTo, ShotView::OWNER_ENEMY, 0, 0, 256 * 256});
}

auto StgStageScript::Func_DeleteShotInCircle(DeleteShotInCircleArgs params) -> void {
  auto& [typeDel, typeTo, posX, posY, radius] = params;
  using ShotView                              = ShotViewType;
  if (!stageController_) return;
  switch (typeDel) {
  case TYPE_ALL  : typeDel = StgShotManager::DEL_TYPE_ALL; break;
  case TYPE_SHOT : typeDel = StgShotManager::DEL_TYPE_SHOT; break;
  case TYPE_CHILD: typeDel = StgShotManager::DEL_TYPE_CHILD; break;
  default        : break;
  }

  switch (typeTo) {
  case TYPE_IMMEDIATE: typeTo = StgShotManager::TO_TYPE_IMMEDIATE; break;
  case TYPE_FADE     : typeTo = StgShotManager::TO_TYPE_FADE; break;
  case TYPE_ITEM     : typeTo = StgShotManager::TO_TYPE_ITEM; break;
  default            : break;
  }

  auto* const manager = stageController_->GetShotManager();
  if (!manager) return;
  manager->DeleteInCircle({typeDel, typeTo, ShotView::OWNER_ENEMY, posX, posY, radius});
}

auto StgStageScript::Func_CreateShotA1(CreateShotA1Args params) -> double {
  auto& [x, y, speed, angle, shot, delay] = params;

  double const args[]{x, y, speed, angle, shot, delay};
  return CreateNormalShot(&(*this), args);
}

auto StgStageScript::Func_CreateShotA2(CreateShotA2Args params) -> double {
  if (objManager_ == nullptr) return {};
  auto& [posX, posY, speed, angle, accele, maxSpeed, idShot, delay] = params;
  using ShotView                                                    = ShotViewType;
  if (!stageController_) return {};
  auto* const manager = stageController_->GetShotManager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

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

auto StgStageScript::Func_CreateShotOA1(CreateShotOA1Args params) -> double {
  if (objManager_ == nullptr) return {};
  auto& [tId, speed, angle, idShot, delay] = params;
  using ShotView                           = ShotViewType;
  if (!stageController_) return {};
  auto* const manager = stageController_->GetShotManager();
  if (!manager) return ID_INVALID;
  math::Vec3 target;
  if (!Objects().Position(tId, target)) return number<double>(ID_INVALID);

  double posX = target.x;
  double posY = target.y;

  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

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

auto StgStageScript::Func_CreateShotB1(CreateShotB1Args params) -> double {
  if (objManager_ == nullptr) return {};
  auto& [posX, posY, speedX, speedY, idShot, delay] = params;
  using ShotView                                    = ShotViewType;
  using StgMovePattern                              = stg::MovePattern;
  if (!stageController_) return {};
  auto* const manager = stageController_->GetShotManager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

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

auto StgStageScript::Func_CreateShotB2(CreateShotB2Args params) -> double {
  if (objManager_ == nullptr) return {};
  auto& [posX, posY, speedX, speedY, accelX, accelY, maxSpeedX, maxSpeedY, idShot, delay] = params;
  using ShotView                                                                          = ShotViewType;
  using StgMovePattern                                                                    = stg::MovePattern;
  if (!stageController_) return {};
  auto* const manager = stageController_->GetShotManager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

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

auto StgStageScript::Func_CreateShotOB1(CreateShotOB1Args params) -> double {
  if (objManager_ == nullptr) return {};
  auto& [tId, speedX, speedY, idShot, delay] = params;
  using ShotView                             = ShotViewType;
  using StgMovePattern                       = stg::MovePattern;
  if (!stageController_) return {};
  auto* const manager = stageController_->GetShotManager();
  if (!manager) return ID_INVALID;
  math::Vec3 target;
  if (!Objects().Position(tId, target)) return number<double>(ID_INVALID);

  double posX = target.x;
  double posY = target.y;

  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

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

auto StgStageScript::Func_CreateLooseLaserA1(CreateLooseLaserA1Args params) -> double {
  if (objManager_ == nullptr) return {};
  auto& [posX, posY, speed, angle, length, width, idShot, delay] = params;
  using ShotView                                                 = ShotViewType;
  if (!stageController_) return {};
  auto* const manager = stageController_->GetShotManager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID(), true, ShotView::Beam::loose);
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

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

auto StgStageScript::Func_CreateStraightLaserA1(CreateStraightLaserA1Args params) -> double {
  if (objManager_ == nullptr) return {};
  auto& [posX, posY, angle, length, width, deleteFrame, idShot, delay] = params;
  using ShotView                                                       = ShotViewType;
  if (!stageController_) return {};
  auto* const manager = stageController_->GetShotManager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID(), true, ShotView::Beam::straight);
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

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

auto StgStageScript::Func_CreateCurveLaserA1(CreateCurveLaserA1Args params) -> double {
  if (objManager_ == nullptr) return {};
  auto& [posX, posY, speed, angle, length, width, idShot, delay] = params;
  using ShotView                                                 = ShotViewType;
  if (!stageController_) return {};
  auto* const manager = stageController_->GetShotManager();
  if (!manager) return ID_INVALID;
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID(), true, ShotView::Beam::curve);
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    manager->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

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

auto StgStageScript::Func_StgStraightLaserA1(StgStraightLaserA1Args params) -> double {
  auto& [posX, posY, angle, length, width, deleteFrame, idShot, delay] = params;
  return Func_CreateStraightLaserA1({posX, posY, angle, length, width, deleteFrame, idShot, delay});
}

auto StgStageScript::Func_SetShotIntersectionCircle(SetShotIntersectionCircleArgs params) -> void {
  auto& [px, py, radius] = params;
  if (!stageController_) return;
  int typeTarget =
    GetScriptType() == TYPE_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT : StgIntersectionTarget::TYPE_ENEMY_SHOT;

  auto* const manager = stageController_->GetIntersectionManager();
  if (!manager) return;
  manager->AddTarget(
    collision::Circle{double(px), double(py), double(radius)},
    {0, 0, collision::OwnerKind::detached, static_cast<collision::TargetType>(typeTarget)}
  );
}

auto StgStageScript::Func_SetShotIntersectionLine(SetShotIntersectionLineArgs params) -> void {
  auto& [px1, py1, px2, py2, width] = params;
  if (!stageController_) return;
  int typeTarget =
    GetScriptType() == TYPE_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT : StgIntersectionTarget::TYPE_ENEMY_SHOT;

  auto* const manager = stageController_->GetIntersectionManager();
  if (!manager) return;
  manager->AddTarget(
    collision::Segment({double(px1), double(py1)}, {double(px2), double(py2)}, double(width)),
    {0, 0, collision::OwnerKind::detached, static_cast<collision::TargetType>(typeTarget)}
  );
}

auto StgStageScript::Func_GetShotIdInCircleA1(GetShotIdInCircleA1Args params) -> std::vector<double> {
  auto& [px, py, radius] = params;
  using ShotView         = ShotViewType;
  if (!stageController_) return {};
  StgShotManager* shotManager = stageController_->GetShotManager();
  if (shotManager == nullptr) return {};
  int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_ENEMY : ShotView::OWNER_PLAYER;

  std::vector<int> listID = shotManager->GetShotIdInCircle(typeOwner, px, py, radius);
  return listID | std::ranges::to<std::vector<double>>();
}

auto StgStageScript::Func_GetShotIdInCircleA2(GetShotIdInCircleA2Args params) -> std::vector<double> {
  auto& [px, py, radius, target] = params;
  using ShotView                 = ShotViewType;
  if (!stageController_) return {};
  StgShotManager* shotManager = stageController_->GetShotManager();
  if (shotManager == nullptr) return {};

  int typeOwner = ShotView::OWNER_NULL;
  switch (target) {
  case TARGET_ALL   : typeOwner = ShotView::OWNER_NULL; break;
  case TARGET_PLAYER: typeOwner = ShotView::OWNER_PLAYER; break;
  case TARGET_ENEMY : typeOwner = ShotView::OWNER_ENEMY; break;
  default           : break;
  }

  std::vector<int> listID = shotManager->GetShotIdInCircle(typeOwner, px, py, radius);
  return listID | std::ranges::to<std::vector<double>>();
}

auto StgStageScript::Func_GetShotDelayRenderBlendType() -> int { return stageController_ ? delay_blend() : 0; }

auto StgStageScript::Func_SetShotDelayRenderBlendType(int blend) -> void {
  if (stageController_) delay_blend() = blend;
}

auto StgStageScript::Func_ObjShot_SetGrazeInvalidFrame(ObjShot_SetGrazeInvalidFrameArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, frames] = params;
  using ShotView     = ShotViewType;

  auto& world = Objects();
  if (world.Shot(id) && world.shots_.form(world.Index(id)) == ShotView::Beam::normal)
    world.shots_.interval[world.Index(id)] = std::max(1, frames);
}

auto StgStageScript::Func_GetShotCount(int target) -> double {
  using ShotView = ShotViewType;
  if (!stageController_) return {};
  StgShotManager* shotManager = stageController_->GetShotManager();
  if (shotManager == nullptr) return {};

  int typeOwner = ShotView::OWNER_NULL;
  switch (target) {
  case TARGET_ALL   : typeOwner = ShotView::OWNER_NULL; break;
  case TARGET_PLAYER: typeOwner = ShotView::OWNER_PLAYER; break;
  case TARGET_ENEMY : typeOwner = ShotView::OWNER_ENEMY; break;
  default           : break;
  }

  int res = shotManager->GetShotCount(typeOwner);
  return res;
}

auto StgStageScript::Func_SetShotAutoDeleteClip(SetShotAutoDeleteClipArgs params) -> void {
  auto& [left, top, right, bottom] = params;
  if (!stageController_) return;
  std::shared_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();
  if (infoStage == nullptr) return;

  RECT rect{};
  rect.left   = number<int>(-left);
  rect.top    = number<int>(-top);
  rect.right  = number<int>(right);
  rect.bottom = number<int>(bottom);
  infoStage->SetShotAutoDeleteClip(rect);
}

auto StgStageScript::Func_GetShotDataInfoA1(GetShotDataInfoA1Args params) -> ScriptValue {
  auto& [vm, idShot, target, type] = params;
  if (!stageController_) return {};
  std::shared_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();
  if (infoStage == nullptr) return {};

  StgShotManager* shotManager = stageController_->GetShotManager();
  if (shotManager == nullptr) return {};
  StgShotDataList* dataList =
    (target == TARGET_PLAYER) ? shotManager->GetPlayerShotDataList() : shotManager->GetEnemyShotDataList();

  std::shared_ptr<StgShotData> shotData = nullptr;
  if (dataList != nullptr) shotData = dataList->GetData(idShot);

  if (shotData == nullptr) {
    RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
    return {};
  }

  ScriptValue res;
  switch (type) {
  case INFO_RECT: {
    RECT                rect = shotData->GetRect(0);
    std::vector<double> list;
    list.push_back(rect.left);
    list.push_back(rect.top);
    list.push_back(rect.right);
    list.push_back(rect.bottom);
    res = CreateRealArrayValue(list);
    break;
  }

  case INFO_DELAY_COLOR: {
    D3DCOLOR color  = shotData->GetDelayColor();
    int      colorR = ColorAccess::GetColorR(color);
    int      colorG = ColorAccess::GetColorG(color);
    int      colorB = ColorAccess::GetColorB(color);

    std::vector<double> list;
    list.push_back(colorR);
    list.push_back(colorG);
    list.push_back(colorB);
    res = CreateRealArrayValue(list);
    break;
  }

  case INFO_BLEND: {
    int blendType = shotData->GetRenderType();
    res           = ScriptValue(vm.get_engine()->get_real_type(), number<double>(blendType));
    break;
  }

  case INFO_COLLISION: {
    double      radius     = 0;
    auto const* listCircle = shotData->GetIntersectionCircleList();
    if (listCircle->size() > 0) { radius = listCircle->at(0).radius; }
    res = ScriptValue(vm.get_engine()->get_real_type(), number<double>(radius));
    break;
  }

  case INFO_COLLISION_LIST: {
    auto const*              listCircle = shotData->GetIntersectionCircleList();
    std::vector<ScriptValue> listValue;
    for (int iCircle = 0; std::cmp_less(iCircle, listCircle->size()); iCircle++) {
      auto const&         circle = listCircle->at(iCircle);
      std::vector<double> list;
      list.push_back(circle.radius);
      list.push_back(circle.dx);
      list.push_back(circle.dy);
      ScriptValue val = CreateRealArrayValue(list);
      listValue.push_back(val);
    }
    res = CreateValueArrayValue(listValue);
    break;
  }
  default: break;
  }

  return res;
}

auto StgStageScript::Func_StartShotScript(std::wstring path) -> void {
  if (!stageController_) return;
  StgStageScriptManager* scriptManager = stageController_->GetScriptManagerP();

  if (scriptManager->GetShotScriptID() != StgControlScriptManager::ID_INVALID)
    return RaiseError(L"already started shot script");

  path = PathProperty::GetUnique(path);

  std::int64_t idScript = scriptManager->LoadScript(path, TYPE_SHOT);
  scriptManager->StartScript(idScript);
  if (scriptManager->IsError()) return RaiseError(scriptManager->LoadError());
  scriptManager->SetShotScriptID(idScript);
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
  if (!stageController_) return {};
  if (!CheckRunInMainThread()) return {};
  auto* stage   = stageController_;
  auto  objects = stage->GetMainObjectManager();
  auto* items   = stage->GetItemManager();
  if (objects == nullptr || !items) return ID_INVALID;
  int id = items->CreateItem(StgItemManager::ITEM_SCORE, GetScriptID());
  if (id == ID_INVALID) return id;
  auto* move = objects->Movement(id);
  if (!move) return ID_INVALID;
  move->SetPositionX(x);
  move->SetPositionY(y);
  objects->items_.score[objects->Index(id)] = number<std::int64_t>(input_score);
  return double(id);
}

auto StgStageScript::Func_CollectAllItems() -> void {
  if (!stageController_) return;
  StgItemManager* itemManager = stageController_->GetItemManager();
  if (itemManager == nullptr) return;
  itemManager->CollectItemsAll();
}

auto StgStageScript::Func_CollectItemsByType(int type) -> void {
  if (!stageController_) return;
  StgItemManager* itemManager = stageController_->GetItemManager();
  if (itemManager == nullptr) return;

  itemManager->CollectItemsByType(type);
}

auto StgStageScript::Func_CollectItemsInCircle(CollectItemsInCircleArgs params) -> void {
  auto& [cx, cy, cr] = params;
  if (!stageController_) return;
  StgItemManager* itemManager = stageController_->GetItemManager();
  if (itemManager == nullptr) return;

  DxCircle circle(cx, cy, cr);
  itemManager->CollectItemsInCircle(circle);
}

auto StgStageScript::Func_CancelCollectItems() -> void {
  if (!stageController_) return;
  StgItemManager* itemManager = stageController_->GetItemManager();
  if (itemManager == nullptr) return;

  itemManager->CancelCollectItems();
}

auto StgStageScript::Func_StartItemScript(std::wstring path) -> void {
  if (!stageController_) return;
  StgStageScriptManager* scriptManager = stageController_->GetScriptManagerP();

  if (scriptManager->GetItemScriptID() != StgControlScriptManager::ID_INVALID)
    return RaiseError(L"already started item script");

  path = PathProperty::GetUnique(path);

  std::int64_t idScript = scriptManager->LoadScript(path, TYPE_ITEM);
  scriptManager->StartScript(idScript);
  if (scriptManager->IsError()) return RaiseError(scriptManager->LoadError());
  scriptManager->SetItemScriptID(idScript);
}

auto StgStageScript::Func_SetDefaultBonusItemEnable(bool bEnable) -> void {
  if (!stageController_) return;
  StgItemManager* itemManager = stageController_->GetItemManager();
  if (itemManager == nullptr) return;

  itemManager->SetDefaultBonusItemEnable(bEnable);
}

auto StgStageScript::Func_LoadItemData(std::wstring path) -> bool {
  if (!stageController_) return {};
  StgItemManager* itemManager = stageController_->GetItemManager();
  if (itemManager == nullptr) return {};

  path = PathProperty::GetUnique(path);

  bool res = itemManager->LoadItemData(path);
  return res;
}

auto StgStageScript::Func_ReloadItemData(std::wstring path) -> bool {
  if (!stageController_) return {};
  StgItemManager* itemManager = stageController_->GetItemManager();
  if (itemManager == nullptr) return {};

  path = PathProperty::GetUnique(path);

  bool res = itemManager->LoadItemData(path, true);
  return res;
}

auto StgStageScript::Func_StartSlow(StartSlowArgs params) -> void {
  auto& [selector, fps] = params;
  if (!stageController_) return;
  (void) selector;

  int slowTarget = PseudoSlowInformation::TARGET_ALL;
  int typeOwner =
    GetScriptType() == TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER : PseudoSlowInformation::OWNER_ENEMY;

  std::shared_ptr<PseudoSlowInformation> infoSlow = stageController_->GetSlowInformation();
  infoSlow->AddSlow(fps, typeOwner, slowTarget);
}

auto StgStageScript::Func_StopSlow(double selector) -> void {
  if (!stageController_) return;
  (void) selector;

  int slowTarget = PseudoSlowInformation::TARGET_ALL;
  int typeOwner =
    GetScriptType() == TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER : PseudoSlowInformation::OWNER_ENEMY;

  std::shared_ptr<PseudoSlowInformation> infoSlow = stageController_->GetSlowInformation();
  infoSlow->RemoveSlow(typeOwner, slowTarget);
}

auto StgStageScript::Func_IsIntersected_Line_Circle(IsIntersected_Line_CircleArgs params) -> bool {
  auto& [x1, y1, x2, y2, width, x, y, radius] = params;
  DxWidthLine line(x1, y1, x2, y2, width);

  DxCircle circle(x, y, radius);

  bool res = DxMath::IsIntersected(circle, line);
  return res;
}

auto StgStageScript::Func_IsIntersected_Obj_Obj(IsIntersected_Obj_ObjArgs params) -> bool {
  if (objManager_ == nullptr) return {};
  auto& [id1, id2] = params;
  using ShotView   = ShotViewType;
  ShotView obj1(stage_objects(), id1);
  if (!obj1.valid()) return false;

  ShotView obj2(stage_objects(), id2);
  if (!obj2.valid()) return false;

  StgShapes a, b;
  obj1.GetIntersectionTargetList(a);
  obj2.GetIntersectionTargetList(b);
  return StgIntersectionManager::IsIntersected(a, b);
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
  if (objManager_ == nullptr) return;
  auto& [id, speed] = params;

  auto* obj = stage_objects().Movement(id);
  if (obj) obj->SetSpeed(speed);
}

auto StgStageScript::Func_ObjMove_SetAngle(ObjMove_SetAngleArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, angle] = params;

  auto* obj = stage_objects().Movement(id);
  if (obj) obj->SetDirectionAngle(angle);
}

auto StgStageScript::Func_ObjMove_SetAcceleration(ObjMove_SetAccelerationArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, param] = params;

  auto* obj = stage_objects().Movement(id);
  if (obj) obj->AnglePattern()->SetAcceleration(param);
}

auto StgStageScript::Func_ObjMove_SetMaxSpeed(ObjMove_SetMaxSpeedArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, param] = params;

  auto* obj = stage_objects().Movement(id);
  if (obj) obj->AnglePattern()->SetMaxSpeed(param);
}

auto StgStageScript::Func_ObjMove_SetAngularVelocity(ObjMove_SetAngularVelocityArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, param] = params;

  auto* obj = stage_objects().Movement(id);
  if (obj) obj->AnglePattern()->SetAngularVelocity(param);
}

auto StgStageScript::Func_ObjMove_SetDestAtSpeed(ObjMove_SetDestAtSpeedArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, tx, ty, speed] = params;
  using StgMovePattern      = stg::MovePattern;

  auto* obj = stage_objects().Movement(id);
  if (obj == nullptr) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.SetAtSpeed(tx, ty, speed);
  obj->SetPattern(pattern);
}

auto StgStageScript::Func_ObjMove_SetDestAtFrame(ObjMove_SetDestAtFrameArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, tx, ty, frame] = params;
  using StgMovePattern      = stg::MovePattern;

  auto* obj = stage_objects().Movement(id);
  if (obj == nullptr) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.SetAtFrame(tx, ty, frame);
  obj->SetPattern(pattern);
}

auto StgStageScript::Func_ObjMove_SetDestAtWeight(ObjMove_SetDestAtWeightArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, tx, ty, weight, maxSpeed] = params;
  using StgMovePattern                 = stg::MovePattern;

  auto* obj = stage_objects().Movement(id);
  if (obj == nullptr) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.SetAtWait(tx, ty, weight, maxSpeed);
  obj->SetPattern(pattern);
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
  if (self.GetObjectManager() == nullptr) return {};
  auto* motion = static_cast<StgStageScriptObjectManager&>(self.Objects()).Movement(id);
  return motion ? getter(*motion) : 0.;
}
}  // namespace

auto StgStageScript::Func_ObjMove_GetX(int id) -> double {
  using MotionState = MotionStateType;
  return move_read(*this, id, [](MotionState& body) { return body.GetPositionX(); });
}

auto StgStageScript::Func_ObjMove_GetY(int id) -> double {
  using MotionState = MotionStateType;
  return move_read(*this, id, [](MotionState& body) { return body.GetPositionY(); });
}

auto StgStageScript::Func_ObjMove_GetSpeed(int id) -> double {
  using MotionState = MotionStateType;
  return move_read(*this, id, [](MotionState& body) { return body.GetSpeed(); });
}

auto StgStageScript::Func_ObjMove_GetAngle(int id) -> double {
  using MotionState = MotionStateType;
  return move_read(*this, id, [](MotionState& body) { return body.GetDirectionAngle(); });
}

auto StgStageScript::Func_ObjEnemy_Create(int type) -> double {
  if (!stageController_) return {};
  if (objManager_ == nullptr) return {};
  StgEnemyManager* enemyManager = stageController_->GetEnemyManager();

  std::shared_ptr<DxScriptObjectBase> obj;
  if (type == OBJ_ENEMY) {
    obj = stg_make<StgEnemyObject>(stageController_);
    if (obj == nullptr) return {};
  } else if (type == OBJ_ENEMY_BOSS) {
    std::shared_ptr<StgEnemyBossSceneObject> objScene = enemyManager->GetBossSceneObject();
    if (objScene == nullptr) {
      RaiseError(L"ObjEnemyBossScene has not been created.");
      return ID_INVALID;
    }

    std::shared_ptr<StgEnemyBossSceneData> data = objScene->GetActiveData();
    int                                    id   = data != nullptr ? data->GetEnemyBossIdInCreate() : ID_INVALID;
    if (id < 0) RaiseError(L"Cannot create any more ObjEnemyBoss objects.");
    return id;
  }

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->SetObjectManager(objManager_.get());
    id = AddObject(obj, false);
  }
  return id;
}

auto StgStageScript::Func_ObjEnemy_Regist(int id) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgEnemyObject> objEnemy = as_stg_shared<StgEnemyObject>(stageController_->GetMainRenderObject(id));
  if (objEnemy != nullptr) {
    StgEnemyManager* enemyManager = stageController_->GetEnemyManager();
    enemyManager->AddEnemy(objEnemy);
    objEnemy->Activate();

    ActivateObject(objEnemy->GetObjectID(), true);
  }
}

auto StgStageScript::Func_ObjEnemy_GetInfo(ObjEnemy_GetInfoArgs params) -> ScriptValue {
  if (objManager_ == nullptr) return {};
  auto& [vm, id, type] = params;
  StgEnemyObject* obj  = as_stg<StgEnemyObject>(GetObjectPointer(id));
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
  case INFO_LIFE: return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->GetLife()));
  case INFO_DAMAGE_RATE_SHOT:
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->GetShotDamageRate()));
  case INFO_DAMAGE_RATE_SPELL:
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->GetSpellDamageRate()));
  case INFO_SHOT_HIT_COUNT:
    return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(obj->GetIntersectedPlayerShotCount()));
  default: break;
  }

  return ScriptValue();
}

auto StgStageScript::Func_ObjEnemy_SetLife(ObjEnemy_SetLifeArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, param]   = params;
  StgEnemyObject* obj = as_stg<StgEnemyObject>(GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->SetLife(param);
}

auto StgStageScript::Func_ObjEnemy_AddLife(ObjEnemy_AddLifeArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, inc]     = params;
  StgEnemyObject* obj = as_stg<StgEnemyObject>(GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->AddLife(inc);
}

auto StgStageScript::Func_ObjEnemy_SetDamageRate(ObjEnemy_SetDamageRateArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, rateShot, rateSpell] = params;
  StgEnemyObject* obj             = as_stg<StgEnemyObject>(GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->SetDamageRate({rateShot, rateSpell});
}

auto StgStageScript::Func_ObjEnemy_AddIntersectionCircleA(ObjEnemy_AddIntersectionCircleAArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, px, py, radius] = params;
  auto const& obj            = as_stg_shared<StgEnemyObject>(Objects().acquire(id));
  if (obj == nullptr) return;

  DxCircle circle(px, py, radius);

  std::weak_ptr<StgEnemyObject>                 wObj   = obj;
  std::shared_ptr<StgIntersectionTarget_Circle> target = stg_make<StgIntersectionTarget_Circle>();
  if (target == nullptr) return;
  target->SetTargetType(StgIntersectionTarget::TYPE_ENEMY);
  target->SetObject(wObj);
  target->SetCircle(circle);
  obj->AddIntersectionRelativeTarget(target);
}

auto StgStageScript::Func_ObjEnemy_SetIntersectionCircleToShot(ObjEnemy_SetIntersectionCircleToShotArgs params)
  -> void {
  if (objManager_ == nullptr) return;
  auto& [id, px, py, radius] = params;
  if (!stageController_) return;
  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  if (intersectionManager == nullptr) return;

  auto const& obj = as_stg_shared<StgEnemyObject>(Objects().acquire(id));
  if (obj == nullptr) return;

  std::weak_ptr<StgEnemyObject> weak = obj;
  intersectionManager->AddEnemyTargetToShot({double(px), double(py), radius}, weak);
}

auto StgStageScript::Func_ObjEnemy_SetIntersectionCircleToPlayer(ObjEnemy_SetIntersectionCircleToPlayerArgs params)
  -> void {
  if (objManager_ == nullptr) return;
  auto& [id, px, py, radius] = params;
  if (!stageController_) return;
  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  if (intersectionManager == nullptr) return;

  auto const& obj = as_stg_shared<StgEnemyObject>(Objects().acquire(id));
  if (obj == nullptr) return;

  std::weak_ptr<StgEnemyObject> weak = obj;
  intersectionManager->AddEnemyTargetToPlayer({double(px), double(py), radius}, weak);
}

auto StgStageScript::Func_ObjEnemyBossScene_Create() -> double {
  if (!stageController_) return {};
  if (objManager_ == nullptr) return {};
  if (!CheckRunInMainThread()) return {};

  std::shared_ptr<DxScriptObjectBase> obj = stg_make<StgEnemyBossSceneObject>(stageController_);
  if (obj == nullptr) return {};

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->SetObjectManager(objManager_.get());
    id = AddObject(obj, false);
  }
  return id;
}

auto StgStageScript::Func_ObjEnemyBossScene_Regist(int id) -> void {
  if (!stageController_) return;
  StgEnemyManager* enemyManager = stageController_->GetEnemyManager();

  std::shared_ptr<StgEnemyBossSceneObject> objScene =
    as_stg_shared<StgEnemyBossSceneObject>(stageController_->GetMainRenderObject(id));
  if (objScene != nullptr) {
    if (!enemyManager->SetBossSceneObject(objScene)) return RaiseError(L"ObjEnemyBossScene already exists.");
    objScene->Activate();
    auto const system_info = stageController_->GetSystemInformation();
    if (system_info == nullptr) return;
    if (system_info->IsError()) return RaiseError(system_info->GetErrorMessage());
    ActivateObject(objScene->GetObjectID(), true);
  }
}

auto StgStageScript::Func_ObjEnemyBossScene_Add(ObjEnemyBossScene_AddArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, step, path]       = params;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(GetObjectPointer(id));
  if (obj == nullptr) return;

  path = PathProperty::GetUnique(path);

  std::shared_ptr<StgEnemyBossSceneData> data = stg_make<StgEnemyBossSceneData>();
  if (data == nullptr) return;
  data->SetPath(path);
  obj->AddData(step, data);
}

auto StgStageScript::Func_ObjEnemyBossScene_LoadInThread(int id) -> void {
  if (objManager_ == nullptr) return;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->LoadAllScriptInThread();
}

auto StgStageScript::Func_ObjEnemyBossScene_GetInfo(ObjEnemyBossScene_GetInfoArgs params) -> ScriptValue {
  if (objManager_ == nullptr) return {};
  auto& [vm, id, type]         = params;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(GetObjectPointer(id));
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
    case INFO_ACTIVE_STEP_LIFE_RATE_LIST: return CreateRealArrayValue(std::vector<double>());
    default                             : break;
    }
    return ScriptValue();
  }

  std::shared_ptr<StgEnemyBossSceneData> sceneData = obj->GetActiveData();
  switch (type) {
  case INFO_IS_SPELL: {
    bool res = false;
    if (sceneData != nullptr) res = sceneData->IsSpellCard();
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_IS_LAST_SPELL: {
    bool res = false;
    if (sceneData != nullptr) res = sceneData->IsLastSpell();
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_IS_DURABLE_SPELL: {
    bool res = false;
    if (sceneData != nullptr) res = sceneData->IsDurable();
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_TIMER: {
    double res = 0;
    if (sceneData != nullptr) {
      int timer = sceneData->GetSpellTimer();
      if (timer < 0) res = 99;
      else {
        int const seconds = timer / 60;
        res               = seconds;
      }
    }
    return CreateRealValue(res);
  }
  case INFO_TIMERF: {
    double res = 0;
    if (sceneData != nullptr) { res = sceneData->GetSpellTimer(); }
    return CreateRealValue(res);
  }
  case INFO_ORGTIMERF: {
    double res = 0;
    if (sceneData != nullptr) { res = sceneData->GetOriginalSpellTimer(); }
    return CreateRealValue(res);
  }
  case INFO_SPELL_SCORE: {
    double res = 0;
    if (sceneData != nullptr) { res = static_cast<double>(sceneData->GetCurrentSpellScore()); }
    return CreateRealValue(res);
  }
  case INFO_REMAIN_STEP_COUNT         : return CreateRealValue(obj->GetRemainStepCount());
  case INFO_ACTIVE_STEP_LIFE_COUNT    : return CreateRealValue(obj->GetActiveStepLifeCount());
  case INFO_ACTIVE_STEP_TOTAL_MAX_LIFE: return CreateRealValue(obj->GetActiveStepTotalMaxLife());
  case INFO_ACTIVE_STEP_TOTAL_LIFE    : return CreateRealValue(obj->GetActiveStepTotalLife());
  case INFO_ACTIVE_STEP_LIFE_RATE_LIST: {
    auto listLD = obj->GetActiveStepLifeRateList();
    return CreateRealArrayValue(listLD);
  }
  case INFO_IS_LAST_STEP: {
    bool res = obj->GetRemainStepCount() == 0;
    res     &= (obj->GetActiveStepTotalLife() == 0);
    return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_PLAYER_SHOOTDOWN_COUNT: {
    double res = 0;
    if (sceneData != nullptr) res = sceneData->GetPlayerShootDownCount();
    return CreateRealValue(res);
  }
  case INFO_PLAYER_SPELL_COUNT: {
    double res = 0;
    if (sceneData != nullptr) res = sceneData->GetPlayerSpellCount();
    return CreateRealValue(res);
  }
  case INFO_CURRENT_LIFE: {
    double res = 0;
    if (sceneData != nullptr) {
      int dataIndex = obj->GetDataIndex();
      res           = obj->GetActiveStepLife(dataIndex);
    }
    return CreateRealValue(res);
  }
  case INFO_CURRENT_LIFE_MAX: {
    double res = 0;
    if (sceneData != nullptr) {
      std::vector<double>& listLife = sceneData->GetLifeList();
      for (int iLife = 0; std::cmp_less(iLife, listLife.size()); iLife++) { res += listLife[iLife]; }
    }
    return CreateRealValue(res);
  }
  default: break;
  }

  return ScriptValue();
}

auto StgStageScript::Func_ObjEnemyBossScene_SetSpellTimer(ObjEnemyBossScene_SetSpellTimerArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, timer]            = params;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(GetObjectPointer(id));
  if (obj == nullptr) return;
  std::shared_ptr<StgEnemyBossSceneData> sceneData = obj->GetActiveData();
  if (sceneData == nullptr) return;

  sceneData->SetSpellTimer(timer);
}

auto StgStageScript::Func_ObjEnemyBossScene_StartSpell(int id) -> void {
  if (objManager_ == nullptr) return;
  if (!scriptManager_) return;
  StgEnemyBossSceneObject* obj = as_stg<StgEnemyBossSceneObject>(GetObjectPointer(id));
  if (obj == nullptr) return;
  std::shared_ptr<StgEnemyBossSceneData> sceneData = obj->GetActiveData();
  if (sceneData == nullptr) return;

  sceneData->SetSpellCard(true);
  ScriptManager* scriptManager = scriptManager_;
  scriptManager->RequestEventAll(EV_START_BOSS_SPELL);
}

auto StgStageScript::Func_ObjShot_Create(int type) -> double {
  if (objManager_ == nullptr) return {};
  using ShotView = ShotViewType;

  if (!CheckRunInMainThread()) return {};

  int id = ID_INVALID;
  if (type >= OBJ_SHOT && type <= OBJ_CURVE_LASER) {
    auto& world = stage_objects();
    id          = world.AddNormal(GetScriptID(), false, static_cast<ShotView::Beam>(type - OBJ_SHOT));
    if (id == ID_INVALID) return id;
    ShotView(world, id).SetOwnerType(GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY);
  }
  return id;
}

auto StgStageScript::Func_ObjShot_Regist(int id) -> void {
  if (objManager_ == nullptr) return;
  using ShotView = ShotViewType;
  if (!stageController_) return;
  ShotView objShot(stage_objects(), id);
  if (objShot.valid()) {
    if (GetScriptType() == TYPE_PLAYER) {
      std::shared_ptr<StgPlayerObject> objPlayer = stageController_->GetPlayerObject();
      if (objPlayer != nullptr && !objPlayer->IsPermitShot()) return;
    }

    StgShotManager* shotManager = stageController_->GetShotManager();
    if (shotManager == nullptr) return;
    shotManager->AddShot(objShot);

    ActivateObject(objShot->GetObjectID(), true);
  }
}

auto StgStageScript::Func_ObjShot_SetAutoDelete(ObjShot_SetAutoDeleteArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetAutoDelete(setting); });
}

auto StgStageScript::Func_ObjShot_FadeDelete(int id) -> void {
  shot_call(id, [](auto& shot) { shot.SetFadeDelete(); });
}

auto StgStageScript::Func_ObjShot_SetDeleteFrame(ObjShot_SetDeleteFrameArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetAutoDeleteFrame(setting); });
}

auto StgStageScript::Func_ObjShot_SetDelay(ObjShot_SetDelayArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetDelay(setting); });
}

auto StgStageScript::Func_ObjShot_SetSpellResist(ObjShot_SetSpellResistArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, bRegist] = params;
  using ShotView      = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  double life = obj->GetLife();
  if (bRegist) {
    life = ShotView::LIFE_SPELL_REGIST;
  } else {
    if (life >= static_cast<double>(ShotView::LIFE_SPELL_UNREGIST)) life = ShotView::LIFE_SPELL_UNREGIST;
  }
  obj->SetLife(life);
}

auto StgStageScript::Func_ObjShot_SetGraphic(ObjShot_SetGraphicArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetShotDataID(setting); });
}

auto StgStageScript::Func_ObjShot_SetSourceBlendType(ObjShot_SetSourceBlendTypeArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetSourceBlendType(setting); });
}

auto StgStageScript::Func_ObjShot_SetDamage(ObjShot_SetDamageArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetDamage(setting); });
}

auto StgStageScript::Func_ObjShot_SetPenetration(ObjShot_SetPenetrationArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetLife(setting); });
}

auto StgStageScript::Func_ObjShot_SetEraseShot(ObjShot_SetEraseShotArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetEraseShot(setting); });
}

auto StgStageScript::Func_ObjShot_SetSpellFactor(ObjShot_SetSpellFactorArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetSpellFactor(setting); });
}

auto StgStageScript::Func_ObjShot_ToItem(int id) -> void {
  shot_call(id, [](auto& shot) { shot.ConvertToItem(); });
}

auto StgStageScript::Func_ObjShot_AddShotA1(ObjShot_AddShotA1Args params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, idShot, frame] = params;
  using ShotView            = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  obj->AddShot(frame, idShot, 0, 0);
}

auto StgStageScript::Func_ObjShot_AddShotA2(ObjShot_AddShotA2Args params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, idShot, frame, radius, angle] = params;
  using ShotView                           = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  obj->AddShot(frame, idShot, number<int>(radius), number<int>(angle));
}

auto StgStageScript::Func_ObjShot_SetIntersectionCircleA1(ObjShot_SetIntersectionCircleA1Args params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, radius] = params;
  using ShotView     = ShotViewType;
  if (!stageController_) return;
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;
  if (obj->GetDelay() > 0) return;

  obj->SetUserIntersectionMode(true);
  int         px = number<int>(obj->GetPositionX()), py = number<int>(obj->GetPositionY());
  auto* const manager = stageController_->GetIntersectionManager();
  if (!manager) return;
  manager->AddTarget(collision::Circle{double(px), double(py), double(radius)}, obj.RegisterTarget());
}

auto StgStageScript::Func_ObjShot_SetIntersectionCircleA2(ObjShot_SetIntersectionCircleA2Args params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, px, py, radius] = params;
  using ShotView             = ShotViewType;
  if (!stageController_) return;
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;
  if (obj->GetDelay() > 0) return;

  obj->SetUserIntersectionMode(true);
  auto* const manager = stageController_->GetIntersectionManager();
  if (!manager) return;
  manager->AddTarget(collision::Circle{double(px), double(py), double(radius)}, obj.RegisterTarget());
}

auto StgStageScript::Func_ObjShot_SetIntersectionLine(ObjShot_SetIntersectionLineArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, px1, py1, px2, py2, width] = params;
  using ShotView                        = ShotViewType;
  if (!stageController_) return;
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;
  if (obj->GetDelay() > 0) return;

  obj->SetUserIntersectionMode(true);
  auto* const manager = stageController_->GetIntersectionManager();
  if (!manager) return;
  manager->AddTarget(
    collision::Segment({double(px1), double(py1)}, {double(px2), double(py2)}, double(width)), obj.RegisterTarget()
  );
}

auto StgStageScript::Func_ObjShot_SetIntersectionEnable(ObjShot_SetIntersectionEnableArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetIntersectionEnable(setting); });
}

auto StgStageScript::Func_ObjShot_SetItemChange(ObjShot_SetItemChangeArgs params) -> void {
  auto& [id, setting] = params;
  shot_call(id, [setting](auto& shot) { shot.SetItemChangeEnable(setting); });
}

auto StgStageScript::Func_ObjShot_GetDelay(VirtualMachine& vm, int id) -> ScriptValue {
  return shot_read(vm, id, [](auto& shot) { return shot.GetDelay(); });
}

auto StgStageScript::Func_ObjShot_GetDamage(VirtualMachine& vm, int id) -> ScriptValue {
  return shot_read(vm, id, [](auto& shot) { return shot.GetDamage(); });
}

auto StgStageScript::Func_ObjShot_GetPenetration(VirtualMachine& vm, int id) -> ScriptValue {
  return shot_read(vm, id, [](auto& shot) { return shot.GetLife(); });
}

auto StgStageScript::Func_ObjShot_IsSpellResist(VirtualMachine& vm, int id) -> ScriptValue {
  if (objManager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return ScriptValue();

  bool res = obj->GetLife() == static_cast<double>(ShotView::LIFE_SPELL_REGIST);
  return ScriptValue(vm.get_engine()->get_boolean_type(), res);
}

auto StgStageScript::Func_ObjShot_GetImageID(VirtualMachine& vm, int id) -> ScriptValue {
  return shot_read(vm, id, [](auto& shot) { return shot.GetShotDataID(); });
}

auto StgStageScript::Func_ObjLaser_SetLength(ObjLaser_SetLengthArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, length] = params;
  using ShotView     = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.set_length(obj.slot(), length);
}

auto StgStageScript::Func_ObjLaser_SetRenderWidth(ObjLaser_SetRenderWidthArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, width] = params;
  using ShotView    = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.set_width(obj.slot(), width);
}

auto StgStageScript::Func_ObjLaser_SetIntersectionWidth(ObjLaser_SetIntersectionWidthArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, diameter] = params;
  using ShotView       = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  int width                             = number<int>(diameter) / 2;
  obj.data.lasers.hit_width[obj.slot()] = width;
}

auto StgStageScript::Func_ObjLaser_SetInvalidLength(ObjLaser_SetInvalidLengthArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, start, end] = params;
  using ShotView         = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.trim_start[obj.slot()] = start;
  obj.data.lasers.trim_end[obj.slot()]   = end;
}

auto StgStageScript::Func_ObjLaser_SetGrazeInvalidFrame(ObjLaser_SetGrazeInvalidFrameArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, frame] = params;
  using ShotView    = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.interval[obj.row] = frame > 0 ? frame : std::numeric_limits<int>::max();
}

auto StgStageScript::Func_ObjLaser_SetItemDistance(ObjLaser_SetItemDistanceArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, dist] = params;
  using ShotView   = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.item_spacing[obj.slot()] = dist;
}

auto StgStageScript::Func_ObjLaser_GetLength(int id) -> double {
  if (objManager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return 0;

  int length = obj.data.lasers.length[obj.slot()];
  return number<double>(length);
}

auto StgStageScript::Func_ObjLaser_GetRenderWidth(int id) -> double {
  if (objManager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return 0;

  int width = obj.data.lasers.width[obj.slot()];
  return number<double>(width);
}

auto StgStageScript::Func_ObjLaser_GetIntersectionWidth(int id) -> double {
  if (objManager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return 0;

  int width = obj.data.lasers.hit_width[obj.slot()];
  return number<double>(width);
}

auto StgStageScript::Func_ObjStLaser_SetAngle(ObjStLaser_SetAngleArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, angle] = params;
  using ShotView    = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return;

  obj.data.lasers.direction[obj.slot()] = angle;
}

auto StgStageScript::Func_ObjStLaser_GetAngle(int id) -> double {
  if (objManager_ == nullptr) return {};
  using ShotView = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return 0;

  double angle = obj.data.lasers.direction[obj.slot()];
  return number<double>(angle);
}

auto StgStageScript::Func_ObjStLaser_SetSource(ObjStLaser_SetSourceArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, bEnable] = params;
  using ShotView      = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return;

  obj.data.lasers.source[obj.slot()] = bEnable;
}

auto StgStageScript::Func_ObjCrLaser_SetTipDecrement(ObjCrLaser_SetTipDecrementArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, dec] = params;
  using ShotView  = ShotViewType;

  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::curve) return;

  dec                             = std::min(dec, 1.0);
  dec                             = std::max(dec, 0.0);
  obj.data.lasers.tip[obj.slot()] = dec;
}

auto StgStageScript::Func_ObjItem_Create(int kind) -> double {
  if (!stageController_) return {};
  if (!CheckRunInMainThread()) return {};
  auto* const manager = stageController_->GetItemManager();
  if (!manager) return ID_INVALID;
  auto type = kind;
  int  id   = type == StgItemManager::ITEM_USER ? manager->CreateItem(type, GetScriptID(), false) : ID_INVALID;
  return double(id);
}

auto StgStageScript::Func_ObjItem_Regist(int id) -> void {
  if (!stageController_) return;
  if (!CheckRunInMainThread()) return;
  auto* const manager = stageController_->GetItemManager();
  if (!manager) return;
  manager->AddItem(id);
}

auto StgStageScript::Func_ObjItem_SetItemID(ObjItem_SetItemIDArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, image] = params;
  if (!stageController_) return;
  auto* const manager = stageController_->GetItemManager();
  if (!manager) return;
  if (Objects().Item(id)) manager->SetImage({id, image});
}

auto StgStageScript::Func_ObjItem_SetRenderScoreEnable(ObjItem_SetRenderScoreEnableArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, enabled] = params;

  auto& manager = Objects();
  if (manager.Item(id)) manager.items_.flags[manager.Index(id)].show_score = enabled;
}

auto StgStageScript::Func_ObjItem_SetAutoCollectEnable(ObjItem_SetAutoCollectEnableArgs params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, enabled] = params;

  auto& manager = Objects();
  if (manager.Item(id)) manager.items_.flags[manager.Index(id)].permit = enabled;
}

auto StgStageScript::Func_ObjItem_SetDefinedMovePatternA1(ObjItem_SetDefinedMovePatternA1Args params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, pattern]  = params;
  using StgMovePattern = stg::MovePattern;

  auto& manager = stage_objects();
  if (manager.Item(id)) {
    auto*          mover = manager.Movement(id);
    StgMovePattern move(mover, StgMovePattern::TYPE_OTHER);
    move.SetItemMoveType(pattern);
    mover->SetPattern(move);
  }
}

auto StgStageScript::Func_ObjItem_GetInfo(ObjItem_GetInfoArgs params) -> ScriptValue {
  if (objManager_ == nullptr) return {};
  auto& [vm, id, selector] = params;

  auto& manager = Objects();
  if (selector != INFO_ITEM_SCORE) return {};
  return ScriptValue(
    vm.get_engine()->get_real_type(), manager.Item(id) ? double(manager.items_.score[manager.Index(id)]) : 0.
  );
}

auto StgStageScript::Func_ObjPlayer_AddIntersectionCircleA1(ObjPlayer_AddIntersectionCircleA1Args params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, px, py, rHit, rGraze]     = params;
  std::shared_ptr<StgPlayerObject> obj = as_stg_shared<StgPlayerObject>(Objects().acquire(id));
  if (obj == nullptr) return;

  engine::stg::PlayerCore::circles({double(px), double(py)}, rHit, rGraze, [&](auto shape, bool graze) {
    DxCircle                                      circle(shape.x, shape.y, shape.r);
    std::weak_ptr<StgPlayerObject>                weak   = obj;
    std::shared_ptr<StgIntersectionTarget_Player> target = stg_make<StgIntersectionTarget_Player>(graze);
    if (target == nullptr) return;
    target->SetObject(weak);
    target->SetCircle(circle);
    obj->AddIntersectionRelativeTarget(target);
  });
}

auto StgStageScript::Func_ObjPlayer_AddIntersectionCircleA2(ObjPlayer_AddIntersectionCircleA2Args params) -> void {
  if (objManager_ == nullptr) return;
  auto& [id, px, py, rGraze]           = params;
  std::shared_ptr<StgPlayerObject> obj = as_stg_shared<StgPlayerObject>(Objects().acquire(id));
  if (obj == nullptr) return;

  engine::stg::PlayerCore::circles({double(px), double(py)}, std::nullopt, rGraze, [&](auto shape, bool graze) {
    DxCircle                                      circle(shape.x, shape.y, shape.r);
    std::weak_ptr<StgPlayerObject>                weak   = obj;
    std::shared_ptr<StgIntersectionTarget_Player> target = stg_make<StgIntersectionTarget_Player>(graze);
    if (target == nullptr) return;
    target->SetObject(weak);
    target->SetCircle(circle);
    obj->AddIntersectionRelativeTarget(target);
  });
}

auto StgStageScript::Func_ObjPlayer_ClearIntersection(int id) -> void {
  if (objManager_ == nullptr) return;
  std::shared_ptr<StgPlayerObject> obj = as_stg_shared<StgPlayerObject>(Objects().acquire(id));
  if (obj == nullptr) return;
  obj->ClearIntersectionRelativeTarget();
}

auto StgStageScript::Func_ObjCol_IsIntersected(VirtualMachine& vm, int id) -> ScriptValue {
  if (objManager_ == nullptr) return {};
  auto* state = collision_state(id);
  if (!state && !Objects().Shot(id)) return {};
  return ScriptValue(vm.get_engine()->get_boolean_type(), state && state->IsIntersected());
}

auto StgStageScript::Func_ObjCol_GetListOfIntersectedEnemyID(int id) -> ScriptValue {
  if (objManager_ == nullptr) return {};
  auto* state = collision_state(id);
  if (!state && !Objects().Shot(id)) return {};
  std::vector<double> ids;
  if (state)
    for (auto other: state->GetIntersectedIdList())
      if (as_stg<StgEnemyObject>(Objects().GetObjectPointer(other))) ids.push_back(other);
  return CreateRealArrayValue(ids);
}

auto StgStageScript::Func_ObjCol_GetIntersectedCount(int id) -> double {
  auto* state = collision_state(id);
  return state ? double(state->GetIntersectedIdList().size()) : 0.;
}

auto StgStageShotScript::Func_SetShotDeleteEventEnable(SetShotDeleteEventEnableArgs params) -> void {
  auto& [type, bEnable] = params;
  if (!stageController_) return;
  StgShotManager* shotManager = stageController_->GetShotManager();
  if (shotManager == nullptr) return;
  shotManager->SetDeleteEventEnableByType(type, bEnable);
}

auto StgStagePlayerScript::Func_CreatePlayerShotA1(CreatePlayerShotA1Args params) -> ScriptValue {
  if (objManager_ == nullptr) return {};
  auto& [vm, posX, posY, speed, angle, damage, life, idShot] = params;
  using ShotView                                             = ShotViewType;
  if (!stageController_) return {};
  auto* const manager = stageController_->GetShotManager();
  if (!manager) return {};
  std::shared_ptr<StgPlayerObject> objPlayer = stageController_->GetPlayerObject();
  if (objPlayer != nullptr && !objPlayer->IsPermitShot()) return ScriptValue();

  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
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

auto StgStagePlayerScript::Func_CallSpell() -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerObject> objPlayer = stageController_->GetPlayerObject();
  if (objPlayer == nullptr) return;

  objPlayer->CallSpell();
}

auto StgStagePlayerScript::Func_LoadPlayerShotData(std::wstring path) -> bool {
  if (!stageController_) return {};
  StgShotManager* shotManager = stageController_->GetShotManager();
  if (shotManager == nullptr) return {};

  path = PathProperty::GetUnique(path);

  bool res = shotManager->LoadPlayerShotData(path);
  return res;
}

auto StgStagePlayerScript::Func_ReloadPlayerShotData(std::wstring path) -> bool {
  if (!stageController_) return {};
  StgShotManager* shotManager = stageController_->GetShotManager();
  if (shotManager == nullptr) return {};

  path = PathProperty::GetUnique(path);

  bool res = shotManager->LoadPlayerShotData(path, true);
  return res;
}

auto StgStagePlayerScript::Func_GetSpellManageObject() -> double {
  if (!stageController_) return {};
  std::shared_ptr<StgPlayerObject> obj = stageController_->GetPlayerObject();
  int                              id  = ID_INVALID;
  if (obj != nullptr) {
    std::shared_ptr<StgPlayerSpellManageObject> objManage = obj->GetSpellManageObject();
    if (objManage != nullptr) { id = objManage->GetObjectID(); }
  }
  return id;
}

auto StgStagePlayerScript::Func_ObjSpell_Create() -> double {
  if (!stageController_) return {};
  if (objManager_ == nullptr) return {};
  if (!CheckRunInMainThread()) return {};

  std::shared_ptr<StgPlayerSpellObject> obj = stg_make<StgPlayerSpellObject>(stageController_);
  if (obj == nullptr) return {};

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->SetObjectManager(objManager_.get());
    id = AddObject(obj, false);
  }
  return id;
}

auto StgStagePlayerScript::Func_ObjSpell_Regist(int id) -> void {
  if (!stageController_) return;
  std::shared_ptr<StgPlayerSpellObject> objSpell =
    as_stg_shared<StgPlayerSpellObject>(stageController_->GetMainRenderObject(id));
  if (objSpell != nullptr) { ActivateObject(objSpell->GetObjectID(), true); }
}

auto StgStagePlayerScript::Func_ObjSpell_SetDamage(ObjSpell_SetDamageArgs params) -> void {
  auto& [id, damage] = params;
  if (!stageController_) return;
  std::shared_ptr<StgPlayerSpellObject> objSpell =
    as_stg_shared<StgPlayerSpellObject>(stageController_->GetMainRenderObject(id));
  if (objSpell == nullptr) return;

  objSpell->SetDamage(damage);
}

auto StgStagePlayerScript::Func_ObjSpell_SetPenetration(ObjSpell_SetPenetrationArgs params) -> void {
  auto& [id, life] = params;
  if (!stageController_) return;
  std::shared_ptr<StgPlayerSpellObject> objSpell =
    as_stg_shared<StgPlayerSpellObject>(stageController_->GetMainRenderObject(id));
  if (objSpell == nullptr) return;

  objSpell->SetLife(life);
}

auto StgStagePlayerScript::Func_ObjSpell_SetEraseShot(ObjSpell_SetEraseShotArgs params) -> void {
  auto& [id, bEraseShot] = params;
  if (!stageController_) return;
  std::shared_ptr<StgPlayerSpellObject> objSpell =
    as_stg_shared<StgPlayerSpellObject>(stageController_->GetMainRenderObject(id));
  if (objSpell == nullptr) return;

  objSpell->SetEraseShot(bEraseShot);
}

auto StgStagePlayerScript::Func_ObjSpell_SetIntersectionCircle(ObjSpell_SetIntersectionCircleArgs params) -> void {
  auto& [id, px, py, radius] = params;
  if (!stageController_) return;
  std::shared_ptr<StgPlayerSpellObject> objSpell =
    as_stg_shared<StgPlayerSpellObject>(stageController_->GetMainRenderObject(id));
  if (objSpell == nullptr) return;

  std::weak_ptr<StgPlayerSpellObject> weak    = objSpell;
  auto* const                         manager = stageController_->GetIntersectionManager();
  if (!manager) return;
  manager->AddTarget(
    collision::Circle{double(px), double(py), double(radius)},
    weak,
    StgIntersectionTarget::TYPE_PLAYER_SPELL,
    objSpell->IsEraseShot() ? collision::erase_shot : 0
  );
}

auto StgStagePlayerScript::Func_ObjSpell_SetIntersectionLine(ObjSpell_SetIntersectionLineArgs params) -> void {
  auto& [id, px1, py1, px2, py2, width] = params;
  if (!stageController_) return;
  std::shared_ptr<StgPlayerSpellObject> objSpell =
    as_stg_shared<StgPlayerSpellObject>(stageController_->GetMainRenderObject(id));
  if (objSpell == nullptr) return;

  std::weak_ptr<StgPlayerSpellObject> weak    = objSpell;
  auto* const                         manager = stageController_->GetIntersectionManager();
  if (!manager) return;
  manager->AddTarget(
    collision::Segment({double(px1), double(py1)}, {double(px2), double(py2)}, double(width)),
    weak,
    StgIntersectionTarget::TYPE_PLAYER_SPELL,
    objSpell->IsEraseShot() ? collision::erase_shot : 0
  );
}
}  // namespace engine::stg::game
