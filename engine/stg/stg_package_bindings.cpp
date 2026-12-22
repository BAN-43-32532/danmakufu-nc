module dnc.engine.stg.game;
import std;

namespace engine::stg::game {
bool StgPackageScript::next_stage_ready() {
  auto package = packageController_;
  if (!package) return false;
  auto info = package->GetPackageInformation();
  if (info == nullptr) return false;
  auto next = info->GetNextStageData();
  if (next != nullptr && next->GetStageInformation() != nullptr) return true;
  RaiseError(L"not initialized stage data");
  return false;
}

auto StgPackageScript::Func_ClosePackage() -> void {
  if (!packageController_) return;
  StgPackageController* packageController = packageController_;

  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return;
  infoPackage->SetEnd();
}

auto StgPackageScript::Func_InitializeStageScene() -> void {
  if (!packageController_) return;
  StgPackageController* packageController = packageController_;

  StgSystemController* systemController = packageController->GetSystemController();
  if (systemController == nullptr) return;
  std::shared_ptr<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
  if (infoSystem == nullptr) return;
  infoSystem->SetActiveReplayInformation(nullptr);

  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return;
  infoPackage->InitializeStageData();
}

auto StgPackageScript::Func_FinalizeStageScene() -> void {
  if (!packageController_) return;
  StgPackageController* packageController = packageController_;
  StgSystemController*  systemController  = packageController->GetSystemController();
  if (systemController == nullptr) return;
  std::shared_ptr<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
  if (infoSystem == nullptr) return;

  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return;
  if (
    infoPackage->GetNextStageData() != nullptr && infoPackage->GetNextStageData()->GetPrevStageInformation() == nullptr
  )
    return RaiseError(L"not finished stage");

  std::vector<std::shared_ptr<StgStageStartData>> listStage = infoPackage->GetStageDataList();
  if (listStage.size() > 0) {
    auto const& stageData = listStage.back();
    if (stageData == nullptr) return;
    std::shared_ptr<StgStageInformation> infoStage = stageData->GetStageInformation();
    if (infoStage == nullptr) return;
    bool bReplay = infoStage->IsReplay();
    if (bReplay) return;
  }

  std::shared_ptr<ReplayInformation> infoReplay = systemController->CreateReplayInformation();
  if (infoReplay == nullptr) return RaiseError(infoSystem->GetErrorMessage());
  infoSystem->SetActiveReplayInformation(infoReplay);
}

auto StgPackageScript::Func_StartStageScene() -> void {
  if (!packageController_) return;
  StgPackageController* packageController = packageController_;
  if (!next_stage_ready()) return;

  StgSystemController* systemController = packageController->GetSystemController();
  if (systemController == nullptr) return;
  std::shared_ptr<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
  if (infoSystem == nullptr) return;
  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return;
  std::shared_ptr<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
  if (nextStageData == nullptr) return;
  std::shared_ptr<StgStageInformation> infoStage = nextStageData->GetStageInformation();
  if (infoStage == nullptr) return;

  int                                stageIndex = infoStage->GetStageIndex();
  std::shared_ptr<ReplayInformation> infoReplay = infoPackage->GetReplayInformation();
  std::wstring                       replayPlayerID;
  std::wstring                       replayPlayerScriptFileName;
  if (infoReplay != nullptr) {
    std::shared_ptr<ReplayInformation::StageData> replayStageData = infoReplay->GetStageData(stageIndex);
    if (replayStageData == nullptr) return RaiseError(L"invalid replay stage index");
    nextStageData->SetStageReplayData(replayStageData);

    replayPlayerID             = replayStageData->GetPlayerScriptID();
    replayPlayerScriptFileName = replayStageData->GetPlayerScriptFileName();
  } else {
    std::shared_ptr<ScriptInformation> infoPlayer = infoStage->GetPlayerScriptInformation();
    if (infoPlayer != nullptr) {
      replayPlayerID             = infoPlayer->GetID();
      replayPlayerScriptFileName = PathProperty::GetFileName(infoPlayer->GetScriptPath());
    }
  }

  infoStage->SetPlayerScriptInformation(nullptr);
  std::shared_ptr<ScriptInformation> infoMain = infoSystem->GetMainScriptInformation();
  if (infoMain == nullptr) return;
  std::vector<std::shared_ptr<ScriptInformation>> listPlayer;
  std::vector<std::wstring>                       listPlayerPath = infoMain->GetPlayerList();
  if (listPlayerPath.size() == 0) {
    std::wstring dir = EPathProperty::GetPlayerScriptRootDirectory();
    listPlayer       = ScriptInformation::FindPlayerScriptInformationList(dir);
  } else {
    listPlayer = infoMain->CreatePlayerScriptInformationList(client_ports());
  }

  for (int iPlayer = 0; std::cmp_less(iPlayer, listPlayer.size()); iPlayer++) {
    auto const& tInfo = listPlayer[iPlayer];
    if (tInfo == nullptr) continue;
    if (tInfo->GetID() != replayPlayerID) continue;
    std::wstring tPlayerScriptFileName = PathProperty::GetFileName(tInfo->GetScriptPath());
    if (tPlayerScriptFileName != replayPlayerScriptFileName) continue;

    infoStage->SetPlayerScriptInformation(tInfo);
    break;
  }

  if (infoStage->GetPlayerScriptInformation() == nullptr) return RaiseError(L"player not found");

  systemController->StartStgScene(nextStageData);
  if (infoSystem->IsError()) return RaiseError(infoSystem->GetErrorMessage());
}

auto StgPackageScript::Func_SetStageIndex(int stageIndex) -> void {
  if (!packageController_) return;
  StgPackageController* packageController = packageController_;
  if (!next_stage_ready()) return;

  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return;
  std::shared_ptr<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
  if (nextStageData == nullptr) return;
  std::shared_ptr<StgStageInformation> infoStage = nextStageData->GetStageInformation();
  if (infoStage == nullptr) return;

  std::vector<std::shared_ptr<StgStageStartData>> listStage = infoPackage->GetStageDataList();
  for (auto& stageData: listStage) {
    if (stageData == nullptr || stageData->GetStageInformation() == nullptr) continue;
    if (stageIndex == stageData->GetStageInformation()->GetStageIndex()) return RaiseError(L"stage index already used");
  }

  infoStage->SetStageIndex(stageIndex);
}

auto StgPackageScript::Func_SetStageMainScript(std::wstring const& path) -> void {
  if (!packageController_) return;
  StgPackageController* packageController = packageController_;
  if (!next_stage_ready()) return;

  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return;
  std::shared_ptr<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
  if (nextStageData == nullptr) return;
  std::shared_ptr<StgStageInformation> infoStage = nextStageData->GetStageInformation();
  if (infoStage == nullptr) return;

  std::wstring error;
  auto         infoScript = ScriptInformation::CreateScriptInformation(client_ports(), path, false, &error);
  if (infoScript == nullptr) return RaiseError(error.empty() ? ErrorUtility::GetFileNotFoundErrorMessage(path) : error);
  infoStage->SetMainScriptInformation(infoScript);
}

auto StgPackageScript::Func_SetStagePlayerScript(std::wstring const& path) -> bool {
  if (!packageController_) return {};
  if (!stg_files(*this)) return {};
  StgPackageController* packageController = packageController_;
  if (!next_stage_ready()) return {};

  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return {};
  std::shared_ptr<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
  if (nextStageData == nullptr) return {};
  std::shared_ptr<StgStageInformation> infoStage = nextStageData->GetStageInformation();
  if (infoStage == nullptr) return {};

  if (!stg_files(*this)) return false;
  std::shared_ptr<FileReader> reader = stg_files(*this)->GetFileReader(path);
  if (reader == nullptr || !reader->Open()) {
    std::wstring error = ErrorUtility::GetFileNotFoundErrorMessage(path);
    {
      RaiseError(error);
      return {};
    }
  }

  std::string source;
  if (!read_player_source(*reader, source)) {
    RaiseError(ErrorUtility::GetFileNotFoundErrorMessage(path));
    return false;
  }

  std::shared_ptr<ScriptInformation> infoScript = ScriptInformation::CreateScriptInformation(path, L"", source);
  infoStage->SetPlayerScriptInformation(infoScript);

  return true;
}

auto StgPackageScript::Func_SetStageReplayFile(std::wstring const& pathReplay) -> void {
  if (!packageController_) return;
  StgPackageController* packageController = packageController_;
  if (!next_stage_ready()) return;

  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return;

  std::shared_ptr<ReplayInformation> infoRepray = ReplayInformation::CreateFromFile(pathReplay);
  if (infoRepray == nullptr) {
    std::wstring path = ErrorUtility::GetFileNotFoundErrorMessage(pathReplay);
    return RaiseError(path);
  }
  infoPackage->SetReplayInformation(infoRepray);
}

auto StgPackageScript::Func_GetStageSceneState() -> double {
  if (!packageController_) return {};
  StgPackageController* packageController = packageController_;
  StgSystemController*  systemController  = packageController->GetSystemController();
  if (systemController == nullptr) return {};
  std::shared_ptr<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
  if (infoSystem == nullptr) return {};

  int res   = -1;
  int scene = infoSystem->GetScene();
  if (scene == StgSystemInformation::SCENE_PACKAGE_CONTROL) res = STAGE_STATE_FINISHED;

  return res;
}

auto StgPackageScript::Func_GetStageSceneResult() -> double {
  if (!packageController_) return {};
  StgPackageController* packageController = packageController_;
  if (!next_stage_ready()) return {};

  int                                    res         = StgStageInformation::RESULT_UNKNOWN;
  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return {};
  std::vector<std::shared_ptr<StgStageStartData>> listStage = infoPackage->GetStageDataList();
  if (listStage.size() > 0) {
    auto const& stageData = listStage.back();
    if (stageData == nullptr) return res;
    std::shared_ptr<StgStageInformation> infoStage = stageData->GetStageInformation();
    if (infoStage == nullptr) return res;
    res = infoStage->GetResult();
  }

  return res;
}

auto StgPackageScript::Func_PauseStageScene(bool bPause) -> void {
  if (!packageController_) return;
  StgPackageController* packageController = packageController_;
  StgSystemController*  systemController  = packageController->GetSystemController();
  if (systemController == nullptr) return;
  StgStageController* stageController = systemController->GetStageController();
  if (stageController == nullptr) return;

  StgStageScriptManager* stageScriptManager = stageController->GetScriptManagerP();
  if (!stageScriptManager) return;
  std::shared_ptr<StgStageInformation> infoStage = stageController->GetStageInformation();
  if (infoStage == nullptr) return;
  if (bPause && !infoStage->IsPause()) stageScriptManager->RequestEventAll(StgStageScript::EV_PAUSE_ENTER);
  else if (!bPause && infoStage->IsPause()) stageScriptManager->RequestEventAll(StgStageScript::EV_PAUSE_LEAVE);

  infoStage->SetPause(bPause);
}

auto StgPackageScript::Func_TerminateStageScene() -> void {
  if (!packageController_) return;
  StgPackageController* packageController = packageController_;
  StgSystemController*  systemController  = packageController->GetSystemController();
  if (systemController == nullptr) return;
  StgStageController* stageController = systemController->GetStageController();
  if (stageController == nullptr) return;

  std::shared_ptr<StgStageInformation> infoStage = stageController->GetStageInformation();
  if (infoStage == nullptr) return;
  infoStage->SetResult(StgStageInformation::RESULT_BREAK_OFF);
  infoStage->SetEnd();
}
}  // namespace engine::stg::game
