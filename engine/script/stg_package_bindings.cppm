export module dnc.engine.script.stg_package_bindings;
import std;
import dnc.engine.script.dx_bindings;
import dnc.engine.script.vm;
import dnc.engine.script;
import dnc.engine.math;
import dnc.engine.runtime.host;
import dnc.engine.collision;
import dnc.engine.stg.actors;
import dnc.engine.stg.motion;

export namespace engine::script {
[[nodiscard]] auto read_player_source(auto& reader, std::string& source) -> bool {
  int const size = reader.GetFileSize();
  if (size < 0) return false;
  source.resize(static_cast<std::size_t>(size));
  return size == 0 || reader.Read(source.data(), static_cast<std::size_t>(size)) == static_cast<std::size_t>(size);
}

inline constexpr std::array stg_package_constants{
  dx_constant<1>("STAGE_STATE_FINISHED"),
  dx_constant<1>("STAGE_RESULT_BREAK_OFF"),
  dx_constant<2>("STAGE_RESULT_PLAYER_DOWN"),
  dx_constant<3>("STAGE_RESULT_CLEARED")
};

template<class Host, class Ports>
class StgPackageBindings {
  auto self_package() noexcept -> Host& { return *static_cast<Host*>(this); }

 public:
  template<class T, class P = Ports>
  using Ref = typename P::template Ref<T>;
  template<class T, class P = Ports>
  using Local = typename P::template Local<T>;
  template<class T, class P = Ports>
  using Weak = typename P::template Weak<T>;

  [[nodiscard]] bool next_stage_ready() {
    auto package = self_package().packageController_;
    if (!package) return false;
    auto info = package->GetPackageInformation();
    if (info == nullptr) return false;
    auto next = info->GetNextStageData();
    if (next != nullptr && next->GetStageInformation() != nullptr) return true;
    self_package().RaiseError(L"not initialized stage data");
    return false;
  }

  auto Func_ClosePackage() -> void {
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    if (!self_package().packageController_) return;
    StgPackageController* packageController = self_package().packageController_;

    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return;
    infoPackage->SetEnd();
  }

  auto Func_InitializeStageScene() -> void {
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    using StgSystemController   = typename Ports::StgSystemController;
    using StgSystemInformation  = typename Ports::StgSystemInformation;
    if (!self_package().packageController_) return;
    StgPackageController* packageController = self_package().packageController_;

    StgSystemController* systemController = packageController->GetSystemController();
    if (systemController == nullptr) return;
    Ref<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
    if (infoSystem == nullptr) return;
    infoSystem->SetActiveReplayInformation(nullptr);

    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return;
    infoPackage->InitializeStageData();
  }

  auto Func_FinalizeStageScene() -> void {
    using ReplayInformation     = typename Ports::ReplayInformation;
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    using StgStageInformation   = typename Ports::StgStageInformation;
    using StgSystemController   = typename Ports::StgSystemController;
    using StgSystemInformation  = typename Ports::StgSystemInformation;
    using StgStageStartData     = typename Ports::StgStageStartData;
    if (!self_package().packageController_) return;
    StgPackageController* packageController = self_package().packageController_;
    StgSystemController*  systemController  = packageController->GetSystemController();
    if (systemController == nullptr) return;
    Ref<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
    if (infoSystem == nullptr) return;

    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return;
    if (
      infoPackage->GetNextStageData() != nullptr
      && infoPackage->GetNextStageData()->GetPrevStageInformation() == nullptr
    )
      return self_package().RaiseError(L"not finished stage");

    std::vector<Ref<StgStageStartData>> listStage = infoPackage->GetStageDataList();
    if (listStage.size() > 0) {
      Ref<StgStageStartData> stageData = listStage.back();
      if (stageData == nullptr) return;
      Ref<StgStageInformation> infoStage = stageData->GetStageInformation();
      if (infoStage == nullptr) return;
      bool bReplay = infoStage->IsReplay();
      if (bReplay) return;
    }

    std::shared_ptr<ReplayInformation> infoReplay = systemController->CreateReplayInformation();
    if (infoReplay == nullptr) return self_package().RaiseError(infoSystem->GetErrorMessage());
    infoSystem->SetActiveReplayInformation(infoReplay);
  }

  auto Func_StartStageScene() -> void {
    using EPathProperty         = typename Ports::EPathProperty;
    using PathProperty          = typename Ports::PathProperty;
    using ReplayInformation     = typename Ports::ReplayInformation;
    using ScriptInformation     = typename Ports::ScriptInformation;
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    using StgStageInformation   = typename Ports::StgStageInformation;
    using StgSystemController   = typename Ports::StgSystemController;
    using StgSystemInformation  = typename Ports::StgSystemInformation;
    using StgStageStartData     = typename Ports::StgStageStartData;
    if (!self_package().packageController_) return;
    StgPackageController* packageController = self_package().packageController_;
    if (!next_stage_ready()) return;

    StgSystemController* systemController = packageController->GetSystemController();
    if (systemController == nullptr) return;
    Ref<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
    if (infoSystem == nullptr) return;
    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return;
    Ref<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
    if (nextStageData == nullptr) return;
    Ref<StgStageInformation> infoStage = nextStageData->GetStageInformation();
    if (infoStage == nullptr) return;

    int                                stageIndex = infoStage->GetStageIndex();
    std::shared_ptr<ReplayInformation> infoReplay = infoPackage->GetReplayInformation();
    std::wstring                       replayPlayerID;
    std::wstring                       replayPlayerScriptFileName;
    if (infoReplay != nullptr) {
      std::shared_ptr<typename ReplayInformation::StageData> replayStageData = infoReplay->GetStageData(stageIndex);
      if (replayStageData == nullptr) return self_package().RaiseError(L"invalid replay stage index");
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
      listPlayer = infoMain->CreatePlayerScriptInformationList(self_package().client_ports());
    }

    for (int iPlayer = 0; std::cmp_less(iPlayer, listPlayer.size()); iPlayer++) {
      std::shared_ptr<ScriptInformation> tInfo = listPlayer[iPlayer];
      if (tInfo == nullptr) continue;
      if (tInfo->GetID() != replayPlayerID) continue;
      std::wstring tPlayerScriptFileName = PathProperty::GetFileName(tInfo->GetScriptPath());
      if (tPlayerScriptFileName != replayPlayerScriptFileName) continue;

      infoStage->SetPlayerScriptInformation(tInfo);
      break;
    }

    if (infoStage->GetPlayerScriptInformation() == nullptr) return self_package().RaiseError(L"player not found");

    systemController->StartStgScene(nextStageData);
    if (infoSystem->IsError()) return self_package().RaiseError(infoSystem->GetErrorMessage());
  }

  auto Func_SetStageIndex(int stageIndex) -> void {
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    using StgStageInformation   = typename Ports::StgStageInformation;
    using StgStageStartData     = typename Ports::StgStageStartData;
    if (!self_package().packageController_) return;
    StgPackageController* packageController = self_package().packageController_;
    if (!next_stage_ready()) return;

    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return;
    Ref<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
    if (nextStageData == nullptr) return;
    Ref<StgStageInformation> infoStage = nextStageData->GetStageInformation();
    if (infoStage == nullptr) return;

    std::vector<Ref<StgStageStartData>> listStage = infoPackage->GetStageDataList();
    for (auto& stageData: listStage) {
      if (stageData == nullptr || stageData->GetStageInformation() == nullptr) continue;
      if (stageIndex == stageData->GetStageInformation()->GetStageIndex())
        return self_package().RaiseError(L"stage index already used");
    }

    infoStage->SetStageIndex(stageIndex);
  }

  auto Func_SetStageMainScript(std::wstring path) -> void {
    using ErrorUtility          = typename Ports::ErrorUtility;
    using ScriptInformation     = typename Ports::ScriptInformation;
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    using StgStageInformation   = typename Ports::StgStageInformation;
    using StgStageStartData     = typename Ports::StgStageStartData;
    if (!self_package().packageController_) return;
    StgPackageController* packageController = self_package().packageController_;
    if (!next_stage_ready()) return;

    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return;
    Ref<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
    if (nextStageData == nullptr) return;
    Ref<StgStageInformation> infoStage = nextStageData->GetStageInformation();
    if (infoStage == nullptr) return;

    std::wstring error;
    auto infoScript = ScriptInformation::CreateScriptInformation(self_package().client_ports(), path, false, &error);
    if (infoScript == nullptr)
      return self_package().RaiseError(error.empty() ? ErrorUtility::GetFileNotFoundErrorMessage(path) : error);
    infoStage->SetMainScriptInformation(infoScript);
  }

  auto Func_SetStagePlayerScript(std::wstring path) -> bool {
    using ErrorUtility          = typename Ports::ErrorUtility;
    using FileReader            = typename Ports::FileReader;
    using ScriptInformation     = typename Ports::ScriptInformation;
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    using StgStageInformation   = typename Ports::StgStageInformation;
    using StgStageStartData     = typename Ports::StgStageStartData;
    if (!self_package().packageController_) return {};
    if (!stg_files(self_package())) return {};
    StgPackageController* packageController = self_package().packageController_;
    if (!next_stage_ready()) return {};

    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return {};
    Ref<StgStageStartData> nextStageData = infoPackage->GetNextStageData();
    if (nextStageData == nullptr) return {};
    Ref<StgStageInformation> infoStage = nextStageData->GetStageInformation();
    if (infoStage == nullptr) return {};

    if (!stg_files(self_package())) return false;
    Ref<FileReader> reader = stg_files(self_package())->GetFileReader(path);
    if (reader == nullptr || !reader->Open()) {
      std::wstring error = ErrorUtility::GetFileNotFoundErrorMessage(path);
      {
        self_package().RaiseError(error);
        return {};
      }
    }

    std::string source;
    if (!read_player_source(*reader, source)) {
      self_package().RaiseError(ErrorUtility::GetFileNotFoundErrorMessage(path));
      return false;
    }

    std::shared_ptr<ScriptInformation> infoScript = ScriptInformation::CreateScriptInformation(path, L"", source);
    infoStage->SetPlayerScriptInformation(infoScript);

    return true;
  }

  auto Func_SetStageReplayFile(std::wstring pathReplay) -> void {
    using ErrorUtility          = typename Ports::ErrorUtility;
    using ReplayInformation     = typename Ports::ReplayInformation;
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    if (!self_package().packageController_) return;
    StgPackageController* packageController = self_package().packageController_;
    if (!next_stage_ready()) return;

    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return;

    std::shared_ptr<ReplayInformation> infoRepray = ReplayInformation::CreateFromFile(pathReplay);
    if (infoRepray == nullptr) {
      std::wstring path = ErrorUtility::GetFileNotFoundErrorMessage(pathReplay);
      return self_package().RaiseError(path);
    }
    infoPackage->SetReplayInformation(infoRepray);
  }

  auto Func_GetStageSceneState() -> double {
    using StgPackageController = typename Ports::StgPackageController;
    using StgSystemController  = typename Ports::StgSystemController;
    using StgSystemInformation = typename Ports::StgSystemInformation;
    if (!self_package().packageController_) return {};
    StgPackageController* packageController = self_package().packageController_;
    StgSystemController*  systemController  = packageController->GetSystemController();
    if (systemController == nullptr) return {};
    Ref<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
    if (infoSystem == nullptr) return {};

    int res   = -1;
    int scene = infoSystem->GetScene();
    if (scene == StgSystemInformation::SCENE_PACKAGE_CONTROL) res = Host::STAGE_STATE_FINISHED;

    return res;
  }

  auto Func_GetStageSceneResult() -> double {
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    using StgStageInformation   = typename Ports::StgStageInformation;
    using StgStageStartData     = typename Ports::StgStageStartData;
    if (!self_package().packageController_) return {};
    StgPackageController* packageController = self_package().packageController_;
    if (!next_stage_ready()) return {};

    int                        res         = StgStageInformation::RESULT_UNKNOWN;
    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return {};
    std::vector<Ref<StgStageStartData>> listStage = infoPackage->GetStageDataList();
    if (listStage.size() > 0) {
      Ref<StgStageStartData> stageData = listStage.back();
      if (stageData == nullptr) return res;
      Ref<StgStageInformation> infoStage = stageData->GetStageInformation();
      if (infoStage == nullptr) return res;
      res = infoStage->GetResult();
    }

    return res;
  }

  auto Func_PauseStageScene(bool bPause) -> void {
    using StgPackageController  = typename Ports::StgPackageController;
    using StgStageController    = typename Ports::StgStageController;
    using StgStageInformation   = typename Ports::StgStageInformation;
    using StgSystemController   = typename Ports::StgSystemController;
    using StgStageScript        = typename Ports::StgStageScript;
    using StgStageScriptManager = typename Ports::StgStageScriptManager;
    if (!self_package().packageController_) return;
    StgPackageController* packageController = self_package().packageController_;
    StgSystemController*  systemController  = packageController->GetSystemController();
    if (systemController == nullptr) return;
    StgStageController* stageController = systemController->GetStageController();
    if (stageController == nullptr) return;

    StgStageScriptManager* stageScriptManager = stageController->GetScriptManagerP();
    if (!stageScriptManager) return;
    Ref<StgStageInformation> infoStage = stageController->GetStageInformation();
    if (infoStage == nullptr) return;
    if (bPause && !infoStage->IsPause()) stageScriptManager->RequestEventAll(StgStageScript::EV_PAUSE_ENTER);
    else if (!bPause && infoStage->IsPause()) stageScriptManager->RequestEventAll(StgStageScript::EV_PAUSE_LEAVE);

    infoStage->SetPause(bPause);
  }

  auto Func_TerminateStageScene() -> void {
    using StgPackageController = typename Ports::StgPackageController;
    using StgStageController   = typename Ports::StgStageController;
    using StgStageInformation  = typename Ports::StgStageInformation;
    using StgSystemController  = typename Ports::StgSystemController;
    if (!self_package().packageController_) return;
    StgPackageController* packageController = self_package().packageController_;
    StgSystemController*  systemController  = packageController->GetSystemController();
    if (systemController == nullptr) return;
    StgStageController* stageController = systemController->GetStageController();
    if (stageController == nullptr) return;

    Ref<StgStageInformation> infoStage = stageController->GetStageInformation();
    if (infoStage == nullptr) return;
    infoStage->SetResult(StgStageInformation::RESULT_BREAK_OFF);
    infoStage->SetEnd();
  }

  static consteval auto package_functions() {
    return std::array{
      DxAdapter::bind<Host, &StgPackageBindings::Func_ClosePackage>(
        "ClosePackage", &StgPackageBindings::Func_ClosePackage
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_InitializeStageScene>(
        "InitializeStageScene", &StgPackageBindings::Func_InitializeStageScene
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_FinalizeStageScene>(
        "FinalizeStageScene", &StgPackageBindings::Func_FinalizeStageScene
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_StartStageScene>(
        "StartStageScene", &StgPackageBindings::Func_StartStageScene
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_SetStageIndex>(
        "SetStageIndex", &StgPackageBindings::Func_SetStageIndex
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_SetStageMainScript>(
        "SetStageMainScript", &StgPackageBindings::Func_SetStageMainScript
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_SetStagePlayerScript>(
        "SetStagePlayerScript", &StgPackageBindings::Func_SetStagePlayerScript
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_SetStageReplayFile>(
        "SetStageReplayFile", &StgPackageBindings::Func_SetStageReplayFile
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_GetStageSceneState>(
        "GetStageSceneState", &StgPackageBindings::Func_GetStageSceneState, true
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_GetStageSceneResult>(
        "GetStageSceneResult", &StgPackageBindings::Func_GetStageSceneResult
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_PauseStageScene>(
        "PauseStageScene", &StgPackageBindings::Func_PauseStageScene
      ),
      DxAdapter::bind<Host, &StgPackageBindings::Func_TerminateStageScene>(
        "TerminateStageScene", &StgPackageBindings::Func_TerminateStageScene
      )
    };
  }
};
}  // namespace engine::script
