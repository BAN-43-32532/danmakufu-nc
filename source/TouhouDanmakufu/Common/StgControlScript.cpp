#include "StgControlScript.hpp"
import std;
#include "StgSystem.hpp"

/**********************************************************
//StgControlScriptManager
**********************************************************/

/**********************************************************
//StgControlScriptInformation
**********************************************************/
StgControlScriptInformation::StgControlScriptInformation()
{
	replayManager_ = new ReplayInformationManager();
}
StgControlScriptInformation::~StgControlScriptInformation()
{
}
void StgControlScriptInformation::LoadFreePlayerList()
{
	std::wstring dir = EPathProperty::GetPlayerScriptRootDirectory();
	listFreePlayer_ = ScriptInformation::FindPlayerScriptInformationList(dir);

	//ソート
	ScriptInformation::SortPlayerList(listFreePlayer_);
}
void StgControlScriptInformation::LoadReplayInformation(std::wstring pathMainScript)
{
	replayManager_->UpdateInformationList(pathMainScript);
}

/**********************************************************
//StgControlScript
**********************************************************/
namespace {
enum class StgControlFunctionConstants : int {
  KEY_INVALID = EDirectInput::KEY_INVALID,
  vk_left [[=::engine::script::ScriptConst{"VK_LEFT"}]] = EDirectInput::KEY_LEFT,
  vk_right [[=::engine::script::ScriptConst{"VK_RIGHT"}]] = EDirectInput::KEY_RIGHT,
  vk_up [[=::engine::script::ScriptConst{"VK_UP"}]] = EDirectInput::KEY_UP,
  vk_down [[=::engine::script::ScriptConst{"VK_DOWN"}]] = EDirectInput::KEY_DOWN,
  vk_shot [[=::engine::script::ScriptConst{"VK_SHOT"}]] = EDirectInput::KEY_SHOT,
  vk_bomb [[=::engine::script::ScriptConst{"VK_BOMB"}]] = EDirectInput::KEY_BOMB,
  vk_spell [[=::engine::script::ScriptConst{"VK_SPELL"}]] = EDirectInput::KEY_BOMB,
  vk_slowmove [[=::engine::script::ScriptConst{"VK_SLOWMOVE"}]] = EDirectInput::KEY_SLOWMOVE,
  vk_user1 [[=::engine::script::ScriptConst{"VK_USER1"}]] = EDirectInput::KEY_USER1,
  vk_user2 [[=::engine::script::ScriptConst{"VK_USER2"}]] = EDirectInput::KEY_USER2,
  vk_ok [[=::engine::script::ScriptConst{"VK_OK"}]] = EDirectInput::KEY_OK,
  vk_cancel [[=::engine::script::ScriptConst{"VK_CANCEL"}]] = EDirectInput::KEY_CANCEL,
  vk_pause [[=::engine::script::ScriptConst{"VK_PAUSE"}]] = EDirectInput::KEY_PAUSE,
  vk_user_id_stage [[=::engine::script::ScriptConst{"VK_USER_ID_STAGE"}]] = EDirectInput::VK_USER_ID_STAGE,
  vk_user_id_player [[=::engine::script::ScriptConst{"VK_USER_ID_PLAYER"}]] = EDirectInput::VK_USER_ID_PLAYER,
};
constexpr auto stgControlFunctionConstants = ::engine::script::collect_constants<StgControlFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgControlFunctionConstants.size() == 16);
constexpr auto stgControlFunctions = ::engine::script::collect_bindings<StgControlScript, gstd::BindingAdapter>();
static_assert(stgControlFunctions.size() == 50);
enum class StgControlFunctionConstantsTail : int {
  EV_USER_COUNT = StgControlScript::EV_USER_COUNT,
  EV_USER = StgControlScript::EV_USER,
  EV_USER_SYSTEM = StgControlScript::EV_USER_SYSTEM,
  EV_USER_STAGE = StgControlScript::EV_USER_STAGE,
  EV_USER_PLAYER = StgControlScript::EV_USER_PLAYER,
  EV_USER_PACKAGE = StgControlScript::EV_USER_PACKAGE,
  TYPE_SCRIPT_ALL = StgControlScript::TYPE_SCRIPT_ALL,
  TYPE_SCRIPT_PLAYER = StgControlScript::TYPE_SCRIPT_PLAYER,
  TYPE_SCRIPT_SINGLE = StgControlScript::TYPE_SCRIPT_SINGLE,
  TYPE_SCRIPT_PLURAL = StgControlScript::TYPE_SCRIPT_PLURAL,
  TYPE_SCRIPT_STAGE = StgControlScript::TYPE_SCRIPT_STAGE,
  TYPE_SCRIPT_PACKAGE = StgControlScript::TYPE_SCRIPT_PACKAGE,
  INFO_SCRIPT_TYPE = StgControlScript::INFO_SCRIPT_TYPE,
  INFO_SCRIPT_PATH = StgControlScript::INFO_SCRIPT_PATH,
  INFO_SCRIPT_ID = StgControlScript::INFO_SCRIPT_ID,
  INFO_SCRIPT_TITLE = StgControlScript::INFO_SCRIPT_TITLE,
  INFO_SCRIPT_TEXT = StgControlScript::INFO_SCRIPT_TEXT,
  INFO_SCRIPT_IMAGE = StgControlScript::INFO_SCRIPT_IMAGE,
  INFO_SCRIPT_REPLAY_NAME = StgControlScript::INFO_SCRIPT_REPLAY_NAME,
  REPLAY_FILE_PATH = StgControlScript::REPLAY_FILE_PATH,
  REPLAY_DATE_TIME = StgControlScript::REPLAY_DATE_TIME,
  REPLAY_USER_NAME = StgControlScript::REPLAY_USER_NAME,
  REPLAY_TOTAL_SCORE = StgControlScript::REPLAY_TOTAL_SCORE,
  REPLAY_FPS_AVERAGE = StgControlScript::REPLAY_FPS_AVERAGE,
  REPLAY_PLAYER_NAME = StgControlScript::REPLAY_PLAYER_NAME,
  REPLAY_STAGE_INDEX_LIST = StgControlScript::REPLAY_STAGE_INDEX_LIST,
  REPLAY_STAGE_START_SCORE_LIST = StgControlScript::REPLAY_STAGE_START_SCORE_LIST,
  REPLAY_STAGE_LAST_SCORE_LIST = StgControlScript::REPLAY_STAGE_LAST_SCORE_LIST,
  REPLAY_COMMENT = StgControlScript::REPLAY_COMMENT,
  REPLAY_INDEX_ACTIVE = ReplayInformation::INDEX_ACTIVE,
  REPLAY_INDEX_DIGIT_MIN = ReplayInformation::INDEX_DIGIT_MIN,
  REPLAY_INDEX_DIGIT_MAX = ReplayInformation::INDEX_DIGIT_MAX,
  REPLAY_INDEX_USER = ReplayInformation::INDEX_USER,
  RESULT_CANCEL = StgControlScript::RESULT_CANCEL,
  RESULT_END = StgControlScript::RESULT_END,
  RESULT_RETRY = StgControlScript::RESULT_RETRY,
  RESULT_SAVE_REPLAY = StgControlScript::RESULT_SAVE_REPLAY,
};
constexpr auto stgControlFunctionConstantsTail = ::engine::script::collect_constants<StgControlFunctionConstantsTail, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgControlFunctionConstantsTail.size() == 37);
static_assert(stgControlFunctionConstants.size() + stgControlFunctions.size() + stgControlFunctionConstantsTail.size() == 103);
}  // namespace
StgControlScript::StgControlScript(StgSystemController* systemController)
{
	systemController_ = systemController;
	scriptManager_ = NULL;
  _AddFunction<stgControlFunctionConstants>();
  _AddFunction<stgControlFunctions>();
  _AddFunction<stgControlFunctionConstantsTail>();

	bLoad_ = false;
	bEndScript_ = false;
	bAutoDeleteObject_ = false;

	if (!systemController) return; // Offline compilation only builds the binding registry.
	SetScriptEngineCache(systemController->GetScriptEngineCache());
	commonDataManager_ = systemController->GetCommonDataManager();
}

//STG制御共通関数：共通データ
bool StgControlScript::Func_SaveCommonDataAreaA1(std::wstring area) {
  ref_count_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();

  std::string                     sArea             = to_mbcs(area);
  ScriptCommonDataManager*        commonDataManager = GetCommonDataManager();
  ref_count_ptr<ScriptCommonData> commonData        = commonDataManager->GetData(sArea);
  if (commonData == NULL) return false;

  std::wstring pathMain = infoSystem->GetMainScriptInformation()->GetScriptPath();
  std::wstring pathSave = EPathProperty::GetCommonDataPath(pathMain, area);
  std::wstring dirSave  = PathProperty::GetFileDirectory(pathSave);

  File fDir(dirSave);
  fDir.CreateDirectory();

  RecordBuffer record;
  if (!commonData->WriteRecord(record)) return false;
  bool res = record.WriteToFile(pathSave);

  return res;
}

bool StgControlScript::Func_LoadCommonDataAreaA1(std::wstring area) {
  ref_count_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();

  std::string              sArea             = to_mbcs(area);
  ScriptCommonDataManager* commonDataManager = GetCommonDataManager();

  std::wstring pathMain = infoSystem->GetMainScriptInformation()->GetScriptPath();
  std::wstring pathSave = EPathProperty::GetCommonDataPath(pathMain, area);
  RecordBuffer record;
  bool         res = record.ReadFromFile(pathSave);
  if (!res) return false;

  ref_count_ptr<ScriptCommonData> commonData = new ScriptCommonData();
  if (!commonData->ReadRecord(record)) return false;
  commonDataManager->SetData(sArea, commonData);

  return true;
}

bool StgControlScript::Func_SaveCommonDataAreaA2(std::wstring area_name, std::wstring pathSave) {
  ref_count_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();

  std::string                     area              = to_mbcs(area_name);
  ScriptCommonDataManager*        commonDataManager = GetCommonDataManager();
  ref_count_ptr<ScriptCommonData> commonData        = commonDataManager->GetData(area);
  if (commonData == NULL) return false;

  std::wstring dirSave = PathProperty::GetFileDirectory(pathSave);

  File fDir(dirSave);
  fDir.CreateDirectory();

  RecordBuffer record;
  if (!commonData->WriteRecord(record)) return false;
  bool res = record.WriteToFile(pathSave, HEADER_RECORDFILE, false);

  return res;
}

bool StgControlScript::Func_LoadCommonDataAreaA2(std::wstring area_name, std::wstring pathSave) {
  ref_count_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();

  std::string              area              = to_mbcs(area_name);
  ScriptCommonDataManager* commonDataManager = GetCommonDataManager();

  RecordBuffer record;
  bool         res = record.ReadFromFile(pathSave);
  if (!res) return false;

  ref_count_ptr<ScriptCommonData> commonData = new ScriptCommonData();
  if (!commonData->ReadRecord(record)) return false;
  commonDataManager->SetData(area, commonData);

  return true;
}

//STG制御共通関数：キー系
void StgControlScript::Func_AddVirtualKey(int id, int key, int padButton) {
  EDirectInput* input    = EDirectInput::GetInstance();
  int           padIndex = input->GetPadIndex();

  ref_count_ptr<VirtualKey> vkey = new VirtualKey(key, padIndex, padButton);
  input->AddKeyMap(id, vkey);
}

void StgControlScript::Func_AddReplayTargetVirtualKey(int id) {
  ref_count_ptr<StgSystemInformation> infoSystem      = systemController_->GetSystemInformation();
  StgStageController*                 stageController = systemController_->GetStageController();

  infoSystem->AddReplayTargetKey(id);
  if (stageController != NULL) {
    ref_count_ptr<KeyReplayManager> keyReplayManager = stageController->GetKeyReplayManager();
    if (keyReplayManager != NULL) keyReplayManager->AddTarget(id);
  }
}

void StgControlScript::Func_SetSkipModeKey(int id) {
  EFpsController* fpsController = EFpsController::GetInstance();
  fpsController->SetFastModeKey(id);
}

//STG制御共通関数：システム関連
double StgControlScript::Func_GetScore() {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return (double) 0.0;

  double res = stageController->GetStageInformation()->GetScore();
  return res;
}

void StgControlScript::Func_AddScore(double inc) {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return;

  stageController->GetStageInformation()->AddScore(inc);
}

double StgControlScript::Func_GetGraze() {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return (double) 0.0;

  double res = stageController->GetStageInformation()->GetGraze();
  return res;
}

void StgControlScript::Func_AddGraze(double inc) {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return;

  stageController->GetStageInformation()->AddGraze(inc);
}

double StgControlScript::Func_GetPoint() {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return (double) 0.0;

  double res = stageController->GetStageInformation()->GetPoint();
  return res;
}

void StgControlScript::Func_AddPoint(double inc) {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return;

  stageController->GetStageInformation()->AddPoint(inc);
}

bool StgControlScript::Func_IsReplay() {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return false;

  bool res = stageController->GetStageInformation()->IsReplay();
  return res;
}

bool StgControlScript::Func_AddArchiveFile(gstd::value const& path) {
  auto* files = FileManager::GetBase();
  auto  epoch = files->MountEpoch();
  if (archive_epoch_ == epoch && archive_key_.shares(path)) return true;
  auto raw = path.as_string();
  if (!files->IsArchiveMounted(raw) && !files->AddArchiveFile(std::move(raw), &epoch)) return false;
  archive_key_   = path;
  archive_epoch_ = epoch;
  return true;
}

double StgControlScript::Func_GetCurrentFps() {
  EFpsController* fpsController = EFpsController::GetInstance();
  double          res           = fpsController->GetCurrentWorkFps();
  return res;
}

double StgControlScript::Func_GetStageTime() {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return (double) 0;

  ref_count_ptr<StgStageInformation> infoStage = stageController->GetStageInformation();
  int                                time      = timeGetTime();

  int    timeStart = infoStage->GetStageStartTime();
  double res       = timeStart > 0 ? time - timeStart : 0;
  return res;
}

double StgControlScript::Func_GetStageTimeF() {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return (double) 0;

  ref_count_ptr<StgStageInformation> infoStage = stageController->GetStageInformation();
  double                             res       = infoStage->GetCurrentFrame();
  return res;
}

double StgControlScript::Func_GetPackageTime() {
  StgPackageController* packageController = systemController_->GetPackageController();
  if (packageController == NULL) return (double) 0;

  ref_count_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  int                                  time        = timeGetTime();

  int    timeStart = infoPackage->GetPackageStartTime();
  double res       = timeStart > 0 ? time - timeStart : 0;
  return res;
}

double StgControlScript::Func_GetStgFrameLeft() {
  StgStageController* stageController = systemController_->GetStageController();

  double res = 0;
  if (stageController != NULL) {
    RECT rect = stageController->GetStageInformation()->GetStgFrameRect();
    res       = rect.left;
  }
  return res;
}

double StgControlScript::Func_GetStgFrameTop() {
  StgStageController* stageController = systemController_->GetStageController();

  double res = 0;
  if (stageController != NULL) {
    RECT rect = stageController->GetStageInformation()->GetStgFrameRect();
    res       = rect.top;
  }
  return res;
}

double StgControlScript::Func_GetStgFrameWidth() {
  StgStageController* stageController = systemController_->GetStageController();

  double res = 0;
  if (stageController != NULL) {
    RECT rect = stageController->GetStageInformation()->GetStgFrameRect();
    res = res = rect.right - rect.left;
  }
  return res;
}

double StgControlScript::Func_GetStgFrameHeight() {
  StgStageController* stageController = systemController_->GetStageController();

  double res = 0;
  if (stageController != NULL) {
    RECT rect = stageController->GetStageInformation()->GetStgFrameRect();
    res = res = rect.bottom - rect.top;
  }
  return res;
}

std::wstring StgControlScript::Func_GetMainPackageScriptPath() {
  StgPackageController* packageController = systemController_->GetPackageController();

  std::wstring path;
  if (packageController != NULL) {
    ref_count_ptr<ScriptInformation> infoScript =
      packageController->GetPackageInformation()->GetMainScriptInformation();
    path = infoScript->GetScriptPath();
  }

  return path;
}

std::vector<std::wstring> StgControlScript::Func_GetScriptPathList(std::wstring dir, int typeScript) {
  std::vector<std::wstring> listRes;
  dir = PathProperty::GetFileDirectory(dir);

  std::vector<std::wstring> listFile = File::GetFilePathList(dir);
  for (int iFile = 0; iFile < listFile.size(); iFile++) {
    std::wstring path = listFile[iFile];

    // 明らかに関係なさそうな拡張子は除外
    std::wstring ext = PathProperty::GetFileExtension(path);
    if (ScriptInformation::IsExcludeExtention(ext)) continue;

    path                                        = PathProperty::GetUnique(path);
    ref_count_ptr<ScriptInformation> infoScript = ScriptInformation::CreateScriptInformation(path, true);
    if (infoScript == NULL) continue;
    if (typeScript != TYPE_SCRIPT_ALL && typeScript != infoScript->GetType()) continue;

    mapScriptInfo_[path] = infoScript;
    listRes.push_back(path);
  }

  return listRes;
}

gstd::value StgControlScript::Func_GetScriptInfoA1(std::wstring path, int type) {
  ref_count_ptr<ScriptInformation> infoScript = NULL;
  if (mapScriptInfo_.find(path) != mapScriptInfo_.end()) infoScript = mapScriptInfo_[path];
  else {
    infoScript           = ScriptInformation::CreateScriptInformation(path, true);
    mapScriptInfo_[path] = infoScript;
  }
  if (infoScript == NULL) { RaiseError(ErrorUtility::GetFileNotFoundErrorMessage(path)); return {}; }

  value res;
  switch (type) {
  case INFO_SCRIPT_TYPE       : res = CreateRealValue(infoScript->GetType()); break;
  case INFO_SCRIPT_PATH       : res = CreateStringValue(infoScript->GetScriptPath()); break;
  case INFO_SCRIPT_ID         : res = CreateStringValue(infoScript->GetID()); break;
  case INFO_SCRIPT_TITLE      : res = CreateStringValue(infoScript->GetTitle()); break;
  case INFO_SCRIPT_TEXT       : res = CreateStringValue(infoScript->GetText()); break;
  case INFO_SCRIPT_IMAGE      : res = CreateStringValue(infoScript->GetImagePath()); break;
  case INFO_SCRIPT_REPLAY_NAME: res = CreateStringValue(infoScript->GetReplayName()); break;
  }

  return res;
}

//STG共通関数：描画関連
void StgControlScript::Func_ClearInvalidRenderPriority() {
  StgSystemController*                systemController = systemController_;
  ref_count_ptr<StgSystemInformation> infoSystem       = systemController->GetSystemInformation();
  infoSystem->SetInvaridRenderPriority(-1, -1);
}

void StgControlScript::Func_SetInvalidRenderPriorityA1(int priMin, int priMax) {
  StgSystemController*                systemController = systemController_;
  ref_count_ptr<StgSystemInformation> infoSystem       = systemController->GetSystemInformation();

  infoSystem->SetInvaridRenderPriority(priMin, priMax);
}

std::wstring StgControlScript::Func_GetReservedRenderTargetName(int index) {
  ETextureManager* textureManager = ETextureManager::GetInstance();
  std::wstring     name           = textureManager->GetReservedRenderTargetName(index);

  return name;
}

void StgControlScript::Func_RenderToTextureA1(std::wstring name, int priMin, int priMax, bool bClear) {
  if (!DirectGraphics::GetBase()->rendering()) return;
  ETextureManager*     textureManager   = ETextureManager::GetInstance();
  StgSystemController* systemController = systemController_;

  DirectGraphics*        graphics = DirectGraphics::GetBase();
  ref_count_ptr<Texture> texture  = find_texture(name);
  if (texture == NULL) texture = textureManager->GetTexture(name);
  if (texture == NULL && textureManager->IsDataExists(name)) {
    texture = new Texture();
    if (!texture->CreateRenderTarget(name)) return;
  }
  if (texture == NULL) return;

  graphics->SetRenderTarget(texture);
  graphics->BeginScene(bClear);

  systemController->RenderScriptObject(priMin, priMax);

  graphics->EndScene();
  graphics->SetRenderTarget(NULL);
}

void StgControlScript::Func_RenderToTextureB1(std::wstring name, int id, bool bClear) {
  if (!DirectGraphics::GetBase()->rendering()) return;
  ETextureManager* textureManager = ETextureManager::GetInstance();

  DxScriptRenderObject* obj = dynamic_cast<DxScriptRenderObject*>(GetObjectPointer(id));
  if (obj == NULL && !Objects().Sprite(id)) return;

  DirectGraphics*        graphics = DirectGraphics::GetBase();
  ref_count_ptr<Texture> texture  = find_texture(name);
  if (texture == NULL) texture = textureManager->GetTexture(name);

  if (texture == NULL && textureManager->IsDataExists(name)) {
    texture = new Texture();
    if (!texture->CreateRenderTarget(name)) return;
  }
  if (texture == NULL) return;

  graphics->SetRenderTarget(texture);
  graphics->BeginScene(bClear);

  if (obj) obj->Render();
  else Objects().DrawSprite(graphics, id);

  graphics->EndScene();
  graphics->SetRenderTarget(NULL);
}

void StgControlScript::Func_SaveSnapShotA1(std::wstring path) {
  if (!DirectGraphics::GetBase()->rendering()) return;
  ETextureManager*     textureManager   = ETextureManager::GetInstance();
  StgSystemController* systemController = systemController_;

  DirectGraphics*        graphics = DirectGraphics::GetBase();
  ref_count_ptr<Texture> texture  = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);

  graphics->SetRenderTarget(texture);
  graphics->BeginScene(true);
  systemController->RenderScriptObject(0, 100);
  graphics->EndScene();
  graphics->SetRenderTarget(NULL);

  // フォルダ生成
  std::wstring dir = PathProperty::GetFileDirectory(path);
  File         fDir(dir);
  fDir.CreateDirectory();

  // 保存
  RECT rect = {0, 0, graphics->GetScreenWidth(), graphics->GetScreenHeight()};
  DirectGraphics::GetBase()->save_surface(texture.GetPointer(), path, &rect);
}

void StgControlScript::Func_SaveSnapShotA2(std::wstring path, int rcLeft, int rcTop, int rcRight, int rcBottom) {
  if (!DirectGraphics::GetBase()->rendering()) return;
  ETextureManager*     textureManager   = ETextureManager::GetInstance();
  StgSystemController* systemController = systemController_;

  DirectGraphics*        graphics = DirectGraphics::GetBase();
  ref_count_ptr<Texture> texture  = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);

  graphics->SetRenderTarget(texture);
  graphics->BeginScene(true);
  systemController->RenderScriptObject(0, 100);
  graphics->EndScene();
  graphics->SetRenderTarget(NULL);

  // フォルダ生成
  std::wstring dir = PathProperty::GetFileDirectory(path);
  File         fDir(dir);
  fDir.CreateDirectory();

  // 保存
  RECT rect = {rcLeft, rcTop, rcRight, rcBottom};
  DirectGraphics::GetBase()->save_surface(texture.GetPointer(), path, &rect);
}

//STG制御共通関数：自機関連
std::wstring StgControlScript::Func_GetPlayerID() {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return std::wstring();

  std::wstring id = stageController->GetStageInformation()->GetPlayerScriptInformation()->GetID();
  return id;
}

std::wstring StgControlScript::Func_GetPlayerReplayName() {
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == NULL) return std::wstring();

  std::wstring replayName = stageController->GetStageInformation()->GetPlayerScriptInformation()->GetReplayName();
  return replayName;
}

//STG制御共通関数：ユーザスクリプト
void StgControlScript::Func_SetPauseScriptPath(std::wstring path) {
  ref_count_ptr<StgSystemInformation> info = systemController_->GetSystemInformation();

  info->SetPauseScriptPath(path);
}

void StgControlScript::Func_SetEndSceneScriptPath(std::wstring path) {
  ref_count_ptr<StgSystemInformation> info = systemController_->GetSystemInformation();

  info->SetEndSceneScriptPath(path);
}

void StgControlScript::Func_SetReplaySaveSceneScriptPath(std::wstring path) {
  ref_count_ptr<StgSystemInformation> info = systemController_->GetSystemInformation();

  info->SetReplaySaveSceneScriptPath(path);
}

//STG制御共通関数：自機スクリプト
double StgControlScript::Func_GetLoadFreePlayerScriptList() {
  ref_count_ptr<StgControlScriptInformation> infoControlScript = systemController_->GetControlScriptInformation();

  infoControlScript->LoadFreePlayerList();
  std::vector<ref_count_ptr<ScriptInformation>> listFreePlayer = infoControlScript->GetFreePlayerList();
  int                                           res            = listFreePlayer.size();
  return res;
}

double StgControlScript::Func_GetFreePlayerScriptCount() {
  ref_count_ptr<StgControlScriptInformation>    infoControlScript = systemController_->GetControlScriptInformation();
  std::vector<ref_count_ptr<ScriptInformation>> listFreePlayer    = infoControlScript->GetFreePlayerList();

  int res = listFreePlayer.size();
  return res;
}

gstd::value StgControlScript::Func_GetFreePlayerScriptInfo(int index, int type) {
  ref_count_ptr<StgControlScriptInformation>    infoControlScript = systemController_->GetControlScriptInformation();
  std::vector<ref_count_ptr<ScriptInformation>> listFreePlayer    = infoControlScript->GetFreePlayerList();

  if (index < 0 || index >= listFreePlayer.size())
    { RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX)); return {}; }

  ref_count_ptr<ScriptInformation> infoPlayer = listFreePlayer[index];
  value                            res;
  switch (type) {
  case INFO_SCRIPT_PATH       : res = CreateStringValue(infoPlayer->GetScriptPath()); break;
  case INFO_SCRIPT_ID         : res = CreateStringValue(infoPlayer->GetID()); break;
  case INFO_SCRIPT_TITLE      : res = CreateStringValue(infoPlayer->GetTitle()); break;
  case INFO_SCRIPT_TEXT       : res = CreateStringValue(infoPlayer->GetText()); break;
  case INFO_SCRIPT_IMAGE      : res = CreateStringValue(infoPlayer->GetImagePath()); break;
  case INFO_SCRIPT_REPLAY_NAME: res = CreateStringValue(infoPlayer->GetReplayName()); break;
  }
  return res;
}

//STG制御共通関数：リプレイ関連
void StgControlScript::Func_LoadReplayList() {
  ref_count_ptr<StgControlScriptInformation> infoControlScript = systemController_->GetControlScriptInformation();
  ref_count_ptr<StgSystemInformation>        infoSystem        = systemController_->GetSystemInformation();

  std::wstring pathMainScript = infoSystem->GetMainScriptInformation()->GetScriptPath();
  infoControlScript->LoadReplayInformation(pathMainScript);
}

std::vector<double> StgControlScript::Func_GetValidReplayIndices() {
  ref_count_ptr<StgControlScriptInformation> infoControlScript = systemController_->GetControlScriptInformation();
  ref_count_ptr<ReplayInformationManager>    replayInfoManager = infoControlScript->GetReplayInformationManager();

  std::vector<int>    listValidIndices = replayInfoManager->GetIndexList();
  std::vector<double> list;
  for (int iList = 0; iList < listValidIndices.size(); iList++) list.push_back(listValidIndices[iList]);

  return list;
}

bool StgControlScript::Func_IsValidReplayIndex(int index) {
  ref_count_ptr<StgControlScriptInformation> infoControlScript = systemController_->GetControlScriptInformation();
  ref_count_ptr<ReplayInformationManager>    replayInfoManager = infoControlScript->GetReplayInformationManager();

  bool res = replayInfoManager->GetInformation(index) != NULL;
  return res;
}

gstd::value StgControlScript::Func_GetReplayInfo(int index, int type) {
  ref_count_ptr<StgControlScriptInformation> infoControlScript = systemController_->GetControlScriptInformation();
  ref_count_ptr<ReplayInformationManager>    replayInfoManager = infoControlScript->GetReplayInformationManager();
  ref_count_ptr<StgSystemInformation>        infoSystem        = systemController_->GetSystemInformation();

  ref_count_ptr<ReplayInformation> replayInfo;
  if (index == ReplayInformation::INDEX_ACTIVE) replayInfo = infoSystem->GetActiveReplayInformation();
  else replayInfo = replayInfoManager->GetInformation(index);

  if (replayInfo == NULL) { RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX)); return {}; }

  value res;
  switch (type) {
  case REPLAY_FILE_PATH       : res = CreateStringValue(replayInfo->GetPath()); break;
  case REPLAY_DATE_TIME       : res = CreateStringValue(replayInfo->GetDateAsString()); break;
  case REPLAY_USER_NAME       : res = CreateStringValue(replayInfo->GetUserName()); break;
  case REPLAY_TOTAL_SCORE     : res = CreateRealValue(replayInfo->GetTotalScore()); break;
  case REPLAY_FPS_AVERAGE     : res = CreateRealValue(replayInfo->GetAvarageFps()); break;
  case REPLAY_PLAYER_NAME     : res = CreateStringValue(replayInfo->GetPlayerScriptReplayName()); break;
  case REPLAY_STAGE_INDEX_LIST: {
    std::vector<int>    listStageI = replayInfo->GetStageIndexList();
    std::vector<double> listStageD;
    for (int iStage = 0; iStage < listStageI.size(); iStage++) {
      double stage = listStageI[iStage];
      listStageD.push_back(stage);
    }
    res = CreateRealArrayValue(listStageD);
    break;
  }
  case REPLAY_STAGE_START_SCORE_LIST: {
    std::vector<int>    listStage = replayInfo->GetStageIndexList();
    std::vector<double> listScoreD;
    for (int iStage = 0; iStage < listStage.size(); iStage++) {
      int                                         stage = listStage[iStage];
      ref_count_ptr<ReplayInformation::StageData> data  = replayInfo->GetStageData(stage);

      double score = data->GetStartScore();
      listScoreD.push_back(score);
    }
    res = CreateRealArrayValue(listScoreD);
    break;
  }
  case REPLAY_STAGE_LAST_SCORE_LIST: {
    std::vector<int>    listStage = replayInfo->GetStageIndexList();
    std::vector<double> listScoreD;
    for (int iStage = 0; iStage < listStage.size(); iStage++) {
      int                                         stage = listStage[iStage];
      ref_count_ptr<ReplayInformation::StageData> data  = replayInfo->GetStageData(stage);

      double score = data->GetLastScore();
      listScoreD.push_back(score);
    }
    res = CreateRealArrayValue(listScoreD);
    break;
  }
  case REPLAY_COMMENT: res = CreateStringValue(replayInfo->GetComment()); break;
  }
  return res;
}

void StgControlScript::Func_SetReplayInfo(int type, gstd::value const& data) {
  ref_count_ptr<StgControlScriptInformation> infoControlScript = systemController_->GetControlScriptInformation();
  ref_count_ptr<ReplayInformationManager>    replayInfoManager = infoControlScript->GetReplayInformationManager();
  ref_count_ptr<StgSystemInformation>        infoSystem        = systemController_->GetSystemInformation();
  ref_count_ptr<ReplayInformation>           replayInfo        = infoSystem->GetActiveReplayInformation();
  if (replayInfo == NULL) return RaiseError(L"save target replay not found");

  switch (type) {
  case REPLAY_COMMENT: replayInfo->SetComment(data.as_string()); break;
  }
}

gstd::value StgControlScript::Func_GetReplayUserData(int index, std::wstring field) {
  ref_count_ptr<StgControlScriptInformation> infoControlScript = systemController_->GetControlScriptInformation();
  ref_count_ptr<ReplayInformationManager>    replayInfoManager = infoControlScript->GetReplayInformationManager();
  ref_count_ptr<StgSystemInformation>        infoSystem        = systemController_->GetSystemInformation();

  std::string key = to_mbcs(field);

  ref_count_ptr<ReplayInformation> replayInfo;
  if (index == ReplayInformation::INDEX_ACTIVE) replayInfo = infoSystem->GetActiveReplayInformation();
  else replayInfo = replayInfoManager->GetInformation(index);

  if (replayInfo == NULL) { RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX)); return {}; }

  gstd::value res = replayInfo->GetUserData(key);
  return res;
}

void StgControlScript::Func_SetReplayUserData(std::wstring key_arg, gstd::value const& data) {
  ref_count_ptr<StgControlScriptInformation> infoControlScript = systemController_->GetControlScriptInformation();
  ref_count_ptr<ReplayInformationManager>    replayInfoManager = infoControlScript->GetReplayInformationManager();
  ref_count_ptr<StgSystemInformation>        infoSystem        = systemController_->GetSystemInformation();
  ref_count_ptr<ReplayInformation>           replayInfo        = infoSystem->GetActiveReplayInformation();
  if (replayInfo == NULL) return RaiseError(L"save target replay not found");

  std::string key = to_mbcs(key_arg);
  auto const& val = data;
  replayInfo->SetUserData(key, val);
}

bool StgControlScript::Func_IsReplayUserDataExists(int index, std::wstring field) {
  ref_count_ptr<StgControlScriptInformation> infoControlScript = systemController_->GetControlScriptInformation();
  ref_count_ptr<ReplayInformationManager>    replayInfoManager = infoControlScript->GetReplayInformationManager();
  ref_count_ptr<StgSystemInformation>        infoSystem        = systemController_->GetSystemInformation();

  std::string key = to_mbcs(field);

  ref_count_ptr<ReplayInformation> replayInfo;
  if (index == ReplayInformation::INDEX_ACTIVE) replayInfo = infoSystem->GetActiveReplayInformation();
  else replayInfo = replayInfoManager->GetInformation(index);

  if (replayInfo == NULL) { RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX)); return {}; }

  bool res = replayInfo->IsUserDataExists(key);
  return res;
}

bool StgControlScript::Func_SaveReplay(int index, std::wstring userName) {
  ref_count_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  ref_count_ptr<ScriptInformation>    infoMain = systemController_->GetSystemInformation()->GetMainScriptInformation();

  ref_count_ptr<ReplayInformation> replayInfoActive = infoSystem->GetActiveReplayInformation();
  if (replayInfoActive == NULL) { RaiseError(L"replay information not found"); return {}; }

  if (index <= 0) { RaiseError(L"replay index error"); return {}; }

  replayInfoActive->SetUserName(userName);

  bool res = replayInfoActive->SaveToFile(infoMain->GetScriptPath(), index);
  if (!res) ELogger::WriteError(L"SaveReplay failed: " + PathProperty::ReduceModuleDirectory(infoMain->GetScriptPath()) + L" slot " + std::to_wstring(index));
  return res;
}
