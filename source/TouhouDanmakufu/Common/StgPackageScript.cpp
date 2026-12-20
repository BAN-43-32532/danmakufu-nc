#include "StgPackageScript.hpp"
import std;
#include "StgPackageController.hpp"
#include "StgSystem.hpp"

/**********************************************************
//StgPackageScriptManager
**********************************************************/
StgPackageScriptManager::StgPackageScriptManager(StgSystemController* controller)
{
	systemController_ = controller;
	objectManager_ = new DxScriptObjectManager();
}
StgPackageScriptManager::~StgPackageScriptManager()
{
}
void StgPackageScriptManager::Work()
{
	if (!IsError()) StgControlScriptManager::Work();
	if (IsError()) return systemController_->GetSystemInformation()->SetError(LoadError());
	objectManager_->WorkObject();
}
void StgPackageScriptManager::Render()
{
	objectManager_->RenderObject();
}
ref_count_ptr<ManagedScript> StgPackageScriptManager::Create(int type)
{
	ref_count_ptr<ManagedScript> res;
	switch (type) {
	case StgPackageScript::TYPE_PACKAGE_MAIN:
		res = new StgPackageScript(systemController_->GetPackageController());
		break;
	}

	if (res != NULL) {
		res->SetObjectManager(objectManager_);
		res->SetScriptManager(this);
	}

	return res;
}

/**********************************************************
//StgPackageScript
**********************************************************/
namespace {
constexpr auto stgPackageFunctions = ::engine::script::collect_bindings<StgPackageScript, gstd::BindingAdapter>();
static_assert(stgPackageFunctions.size() == 12);
enum class StgPackageFunctionConstants : int {
  STAGE_STATE_FINISHED = StgPackageScript::STAGE_STATE_FINISHED,
  STAGE_RESULT_BREAK_OFF = StgStageInformation::RESULT_BREAK_OFF,
  STAGE_RESULT_PLAYER_DOWN = StgStageInformation::RESULT_PLAYER_DOWN,
  STAGE_RESULT_CLEARED = StgStageInformation::RESULT_CLEARED,
};
constexpr auto stgPackageFunctionConstants = ::engine::script::collect_constants<StgPackageFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgPackageFunctionConstants.size() == 4);
static_assert(stgPackageFunctions.size() + stgPackageFunctionConstants.size() == 16);
}  // namespace
StgPackageScript::StgPackageScript(StgPackageController* packageController)
	: StgControlScript(packageController ? packageController->GetSystemController() : nullptr)
{
  _AddFunction<stgPackageFunctions>();
  _AddFunction<stgPackageFunctionConstants>();

	typeScript_ = TYPE_PACKAGE_MAIN;
	packageController_ = packageController;
}
bool StgPackageScript::_CheckNextStageExists()
{
	ref_count_ptr<StgPackageInformation> infoPackage = packageController_->GetPackageInformation();
	ref_count_ptr<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
	if (nextStageData == NULL)
		{ RaiseError(L"not initialized stage data"); return false; }
		return true;
}

//パッケージ共通関数：パッケージ操作
void StgPackageScript::Func_ClosePackage() {
  StgPackageController* packageController = packageController_;

  ref_count_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  infoPackage->SetEnd();
}

//パッケージ共通関数：ステージ操作
void StgPackageScript::Func_InitializeStageScene() {
  StgPackageController* packageController = packageController_;

  StgSystemController*                systemController = packageController->GetSystemController();
  ref_count_ptr<StgSystemInformation> infoSystem       = systemController->GetSystemInformation();
  infoSystem->SetActiveReplayInformation(NULL);

  ref_count_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  infoPackage->InitializeStageData();
}

void StgPackageScript::Func_FinalizeStageScene() {
  StgPackageController*               packageController = packageController_;
  StgSystemController*                systemController  = packageController->GetSystemController();
  ref_count_ptr<StgSystemInformation> infoSystem        = systemController->GetSystemInformation();

  ref_count_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage->GetNextStageData() != NULL && infoPackage->GetNextStageData()->GetPrevStageInformation() == NULL)
    return RaiseError(L"not finished stage");

  std::vector<ref_count_ptr<StgStageStartData>> listStage = infoPackage->GetStageDataList();
  if (listStage.size() > 0) {
    ref_count_ptr<StgStageStartData>   stageData = listStage[listStage.size() - 1];
    ref_count_ptr<StgStageInformation> infoStage = stageData->GetStageInformation();
    bool                               bReplay   = infoStage->IsReplay();
    if (bReplay) return;
  }

  ref_count_ptr<ReplayInformation> infoReplay = systemController->CreateReplayInformation();
  if (infoReplay == NULL) return RaiseError(infoSystem->GetErrorMessage());
  infoSystem->SetActiveReplayInformation(infoReplay);
}

void StgPackageScript::Func_StartStageScene() {
  StgPackageController* packageController = packageController_;
  if (!_CheckNextStageExists()) return;

  StgSystemController*                 systemController = packageController->GetSystemController();
  ref_count_ptr<StgSystemInformation>  infoSystem       = systemController->GetSystemInformation();
  ref_count_ptr<StgPackageInformation> infoPackage      = packageController->GetPackageInformation();
  ref_count_ptr<StgStageStartData>     nextStageData    = infoPackage->GetNextStageData();
  ref_count_ptr<StgStageInformation>   infoStage        = nextStageData->GetStageInformation();

  int                              stageIndex = infoStage->GetStageIndex();
  ref_count_ptr<ReplayInformation> infoReplay = infoPackage->GetReplayInformation();
  std::wstring                     replayPlayerID;
  std::wstring                     replayPlayerScriptFileName;
  if (infoReplay != NULL) {
    ref_count_ptr<ReplayInformation::StageData> replayStageData = infoReplay->GetStageData(stageIndex);
    if (replayStageData == NULL) return RaiseError(L"invalid replay stage index");
    nextStageData->SetStageReplayData(replayStageData);

    // 自機スクリプト
    replayPlayerID             = replayStageData->GetPlayerScriptID();
    replayPlayerScriptFileName = replayStageData->GetPlayerScriptFileName();
  } else {
    ref_count_ptr<ScriptInformation> infoPlayer = infoStage->GetPlayerScriptInformation();
    if (infoPlayer != NULL) {
      replayPlayerID             = infoPlayer->GetID();
      replayPlayerScriptFileName = PathProperty::GetFileName(infoPlayer->GetScriptPath());
    }
  }

  // 自機を検索
  infoStage->SetPlayerScriptInformation(NULL);
  ref_count_ptr<ScriptInformation>              infoMain = infoSystem->GetMainScriptInformation();
  std::vector<ref_count_ptr<ScriptInformation>> listPlayer;
  std::vector<std::wstring>                     listPlayerPath = infoMain->GetPlayerList();
  if (listPlayerPath.size() == 0) {
    std::wstring dir = EPathProperty::GetPlayerScriptRootDirectory();
    listPlayer       = ScriptInformation::FindPlayerScriptInformationList(dir);
  } else {
    listPlayer = infoMain->CreatePlayerScriptInformationList();
  }

  for (int iPlayer = 0; iPlayer < listPlayer.size(); iPlayer++) {
    ref_count_ptr<ScriptInformation> tInfo = listPlayer[iPlayer];
    if (tInfo->GetID() != replayPlayerID) continue;
    std::wstring tPlayerScriptFileName = PathProperty::GetFileName(tInfo->GetScriptPath());
    if (tPlayerScriptFileName != replayPlayerScriptFileName) continue;

    infoStage->SetPlayerScriptInformation(tInfo);
    break;
  }

  if (infoStage->GetPlayerScriptInformation() == NULL) return RaiseError(L"player not found");

  // packageController->RenderToTransitionTexture();

  systemController->StartStgScene(nextStageData);
  if (infoSystem->IsError()) return RaiseError(infoSystem->GetErrorMessage());
}

void StgPackageScript::Func_SetStageIndex(int stageIndex) {
  StgPackageController* packageController = packageController_;
  if (!_CheckNextStageExists()) return;

  ref_count_ptr<StgPackageInformation> infoPackage   = packageController->GetPackageInformation();
  ref_count_ptr<StgStageStartData>     nextStageData = infoPackage->GetNextStageData();
  ref_count_ptr<StgStageInformation>   infoStage     = nextStageData->GetStageInformation();

  std::vector<ref_count_ptr<StgStageStartData>> listStage = infoPackage->GetStageDataList();
  for (int iStage = 0; iStage < listStage.size(); iStage++) {
    ref_count_ptr<StgStageStartData> stageData = listStage[iStage];
    if (stageIndex == stageData->GetStageInformation()->GetStageIndex()) return RaiseError(L"stage index already used");
  }

  infoStage->SetStageIndex(stageIndex);
}

void StgPackageScript::Func_SetStageMainScript(std::wstring path) {
  StgPackageController* packageController = packageController_;
  if (!_CheckNextStageExists()) return;

  ref_count_ptr<StgPackageInformation> infoPackage   = packageController->GetPackageInformation();
  ref_count_ptr<StgStageStartData>     nextStageData = infoPackage->GetNextStageData();
  ref_count_ptr<StgStageInformation>   infoStage     = nextStageData->GetStageInformation();

  std::wstring error;
  auto infoScript = ScriptInformation::CreateScriptInformation(path, false, &error);
  if (infoScript == NULL) return RaiseError(error.empty() ? ErrorUtility::GetFileNotFoundErrorMessage(path) : error);
  infoStage->SetMainScriptInformation(infoScript);
}

bool StgPackageScript::Func_SetStagePlayerScript(std::wstring path) {
  StgPackageController* packageController = packageController_;
  if (!_CheckNextStageExists()) return {};

  ref_count_ptr<StgPackageInformation> infoPackage   = packageController->GetPackageInformation();
  ref_count_ptr<StgStageStartData>     nextStageData = infoPackage->GetNextStageData();
  ref_count_ptr<StgStageInformation>   infoStage     = nextStageData->GetStageInformation();

  ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
  if (reader == NULL || !reader->Open()) {
    std::wstring error = ErrorUtility::GetFileNotFoundErrorMessage(path);
    { RaiseError(error); return {}; }
  }

  std::string source = "";
  int         size   = reader->GetFileSize();
  source.resize(size);
  reader->Read(&source[0], size);

  ref_count_ptr<ScriptInformation> infoScript = ScriptInformation::CreateScriptInformation(path, L"", source);
  infoStage->SetPlayerScriptInformation(infoScript);

  return true;
}

void StgPackageScript::Func_SetStageReplayFile(std::wstring pathReplay) {
  StgPackageController* packageController = packageController_;
  if (!_CheckNextStageExists()) return;

  ref_count_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();

  ref_count_ptr<ReplayInformation> infoRepray = ReplayInformation::CreateFromFile(pathReplay);
  if (infoRepray == NULL) {
    std::wstring path = ErrorUtility::GetFileNotFoundErrorMessage(pathReplay);
    return RaiseError(path);
  }
  infoPackage->SetReplayInformation(infoRepray);
}

double StgPackageScript::Func_GetStageSceneState() {
  StgPackageController*               packageController = packageController_;
  StgSystemController*                systemController  = packageController->GetSystemController();
  ref_count_ptr<StgSystemInformation> infoSystem        = systemController->GetSystemInformation();

  int res   = -1;
  int scene = infoSystem->GetScene();
  if (scene == StgSystemInformation::SCENE_PACKAGE_CONTROL) res = STAGE_STATE_FINISHED;

  return res;
}

double StgPackageScript::Func_GetStageSceneResult() {
  StgPackageController* packageController = packageController_;
  if (!_CheckNextStageExists()) return {};

  int                                           res         = StgStageInformation::RESULT_UNKNOWN;
  ref_count_ptr<StgPackageInformation>          infoPackage = packageController->GetPackageInformation();
  std::vector<ref_count_ptr<StgStageStartData>> listStage   = infoPackage->GetStageDataList();
  if (listStage.size() > 0) {
    ref_count_ptr<StgStageStartData>   stageData = listStage[listStage.size() - 1];
    ref_count_ptr<StgStageInformation> infoStage = stageData->GetStageInformation();
    res                                          = infoStage->GetResult();
  }

  return res;
}

void StgPackageScript::Func_PauseStageScene(bool bPause) {
  StgPackageController* packageController = packageController_;
  StgSystemController*  systemController  = packageController->GetSystemController();
  StgStageController*   stageController   = systemController->GetStageController();
  if (stageController == NULL) return;

  StgStageScriptManager*             stageScriptManager = stageController->GetScriptManagerP();
  ref_count_ptr<StgStageInformation> infoStage          = stageController->GetStageInformation();
  if (bPause && !infoStage->IsPause()) stageScriptManager->RequestEventAll(StgStageScript::EV_PAUSE_ENTER);
  else if (!bPause && infoStage->IsPause()) stageScriptManager->RequestEventAll(StgStageScript::EV_PAUSE_LEAVE);

  infoStage->SetPause(bPause);
}

void StgPackageScript::Func_TerminateStageScene() {
  StgPackageController* packageController = packageController_;
  StgSystemController*  systemController  = packageController->GetSystemController();
  StgStageController*   stageController   = systemController->GetStageController();
  if (stageController == NULL) return;

  ref_count_ptr<StgStageInformation> infoStage = stageController->GetStageInformation();
  infoStage->SetResult(StgStageInformation::RESULT_BREAK_OFF);
  infoStage->SetEnd();
}
