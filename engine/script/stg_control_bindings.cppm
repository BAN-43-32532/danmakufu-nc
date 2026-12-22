export module dnc.engine.script.stg_control_bindings;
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
struct CounterUpdate {
  std::int64_t current{};
  double       amount{};
};

[[nodiscard]] auto          bounded_increment(CounterUpdate update) noexcept -> std::int64_t;
inline constexpr std::array pause_marker{dx_constant<0>("__stgPauseFunction__")};
inline constexpr std::array end_marker{dx_constant<0>("__stgEndFunction__")};
inline constexpr std::array save_marker{dx_constant<0>("__stgReplaySaveFunction__")};
inline constexpr std::array stg_control_constants{
  dx_constant<-1>("KEY_INVALID"),
  dx_constant<0>("VK_LEFT"),
  dx_constant<1>("VK_RIGHT"),
  dx_constant<2>("VK_UP"),
  dx_constant<3>("VK_DOWN"),
  dx_constant<6>("VK_SHOT"),
  dx_constant<7>("VK_BOMB"),
  dx_constant<7>("VK_SPELL"),
  dx_constant<8>("VK_SLOWMOVE"),
  dx_constant<9>("VK_USER1"),
  dx_constant<10>("VK_USER2"),
  dx_constant<4>("VK_OK"),
  dx_constant<5>("VK_CANCEL"),
  dx_constant<11>("VK_PAUSE"),
  dx_constant<256>("VK_USER_ID_STAGE"),
  dx_constant<512>("VK_USER_ID_PLAYER")
};
inline constexpr std::array stg_control_constants_tail{
  dx_constant<100000>("EV_USER_COUNT"),
  dx_constant<1000000>("EV_USER"),
  dx_constant<2000000>("EV_USER_SYSTEM"),
  dx_constant<3000000>("EV_USER_STAGE"),
  dx_constant<4000000>("EV_USER_PLAYER"),
  dx_constant<5000000>("EV_USER_PACKAGE"),
  dx_constant<-1>("TYPE_SCRIPT_ALL"),
  dx_constant<1>("TYPE_SCRIPT_PLAYER"),
  dx_constant<2>("TYPE_SCRIPT_SINGLE"),
  dx_constant<3>("TYPE_SCRIPT_PLURAL"),
  dx_constant<4>("TYPE_SCRIPT_STAGE"),
  dx_constant<5>("TYPE_SCRIPT_PACKAGE"),
  dx_constant<6>("INFO_SCRIPT_TYPE"),
  dx_constant<7>("INFO_SCRIPT_PATH"),
  dx_constant<8>("INFO_SCRIPT_ID"),
  dx_constant<9>("INFO_SCRIPT_TITLE"),
  dx_constant<10>("INFO_SCRIPT_TEXT"),
  dx_constant<11>("INFO_SCRIPT_IMAGE"),
  dx_constant<12>("INFO_SCRIPT_REPLAY_NAME"),
  dx_constant<13>("REPLAY_FILE_PATH"),
  dx_constant<14>("REPLAY_DATE_TIME"),
  dx_constant<15>("REPLAY_USER_NAME"),
  dx_constant<16>("REPLAY_TOTAL_SCORE"),
  dx_constant<17>("REPLAY_FPS_AVERAGE"),
  dx_constant<18>("REPLAY_PLAYER_NAME"),
  dx_constant<19>("REPLAY_STAGE_INDEX_LIST"),
  dx_constant<20>("REPLAY_STAGE_START_SCORE_LIST"),
  dx_constant<21>("REPLAY_STAGE_LAST_SCORE_LIST"),
  dx_constant<22>("REPLAY_COMMENT"),
  dx_constant<0>("REPLAY_INDEX_ACTIVE"),
  dx_constant<1>("REPLAY_INDEX_DIGIT_MIN"),
  dx_constant<99>("REPLAY_INDEX_DIGIT_MAX"),
  dx_constant<100>("REPLAY_INDEX_USER"),
  dx_constant<23>("RESULT_CANCEL"),
  dx_constant<24>("RESULT_END"),
  dx_constant<25>("RESULT_RETRY"),
  dx_constant<26>("RESULT_SAVE_REPLAY")
};

template<class Host, class Ports>
class StgControlBindings {
  auto self_control() noexcept -> Host& { return *static_cast<Host*>(this); }

 public:
  template<class T, class P = Ports>
  using Ref = typename P::template Ref<T>;
  template<class T, class P = Ports>
  using Local = typename P::template Local<T>;
  template<class T, class P = Ports>
  using Weak = typename P::template Weak<T>;

  auto Func_SaveCommonDataAreaA1(std::wstring area) -> bool {
    using EPathProperty           = typename Ports::EPathProperty;
    using File                    = typename Ports::File;
    using PathProperty            = typename Ports::PathProperty;
    using RecordBuffer            = typename Ports::RecordBuffer;
    using ScriptCommonData        = typename Ports::ScriptCommonData;
    using ScriptCommonDataManager = typename Ports::ScriptCommonDataManager;
    using StgSystemInformation    = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return {};
    Ref<StgSystemInformation> infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return {};

    std::string              sArea             = to_mbcs(area);
    ScriptCommonDataManager* commonDataManager = self_control().GetCommonDataManager();
    if (commonDataManager == nullptr) return {};
    std::shared_ptr<ScriptCommonData> commonData = commonDataManager->GetData(sArea);
    if (commonData == nullptr) return false;

    auto const main_info = infoSystem->GetMainScriptInformation();
    if (main_info == nullptr) return {};
    std::wstring pathMain = main_info->GetScriptPath();
    std::wstring pathSave = EPathProperty::GetCommonDataPath(pathMain, area);
    std::wstring dirSave  = PathProperty::GetFileDirectory(pathSave);

    File fDir(dirSave);
    if (!Ports::directory(fDir)) return false;

    RecordBuffer record;
    if (!commonData->WriteRecord(record)) return false;
    bool res = record.WriteToFile(pathSave);

    return res;
  }

  auto Func_LoadCommonDataAreaA1(std::wstring area) -> bool {
    using EPathProperty           = typename Ports::EPathProperty;
    using RecordBuffer            = typename Ports::RecordBuffer;
    using ScriptCommonData        = typename Ports::ScriptCommonData;
    using ScriptCommonDataManager = typename Ports::ScriptCommonDataManager;
    using StgSystemInformation    = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return {};
    Ref<StgSystemInformation> infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return {};

    std::string              sArea             = to_mbcs(area);
    ScriptCommonDataManager* commonDataManager = self_control().GetCommonDataManager();
    if (commonDataManager == nullptr) return {};

    auto const main_info = infoSystem->GetMainScriptInformation();
    if (main_info == nullptr) return {};
    std::wstring pathMain = main_info->GetScriptPath();
    std::wstring pathSave = EPathProperty::GetCommonDataPath(pathMain, area);
    RecordBuffer record;
    bool         res = record.ReadFromFile(pathSave);
    if (!res) return false;

    std::shared_ptr<ScriptCommonData> commonData = std::make_unique<ScriptCommonData>();
    if (commonData == nullptr) return {};
    if (!commonData->ReadRecord(record)) return false;
    commonDataManager->SetData(sArea, commonData);

    return true;
  }

  struct SaveCommonDataAreaA2Args {
    using Signature = Parameters<std::wstring, std::wstring>;
    std::wstring area_name{};
    std::wstring pathSave{};
  };

  auto Func_SaveCommonDataAreaA2(SaveCommonDataAreaA2Args params) -> bool {
    auto& [area_name, pathSave]   = params;
    using File                    = typename Ports::File;
    using PathProperty            = typename Ports::PathProperty;
    using RecordBuffer            = typename Ports::RecordBuffer;
    using ScriptCommonData        = typename Ports::ScriptCommonData;
    using ScriptCommonDataManager = typename Ports::ScriptCommonDataManager;

    if (!self_control().systemController_) return {};

    std::string              area              = to_mbcs(area_name);
    ScriptCommonDataManager* commonDataManager = self_control().GetCommonDataManager();
    if (commonDataManager == nullptr) return {};
    std::shared_ptr<ScriptCommonData> commonData = commonDataManager->GetData(area);
    if (commonData == nullptr) return false;

    std::wstring dirSave = PathProperty::GetFileDirectory(pathSave);

    File fDir(dirSave);
    if (!Ports::directory(fDir)) return false;

    RecordBuffer record;
    if (!commonData->WriteRecord(record)) return false;
    bool res = record.WriteToFile(pathSave, "RecordBufferFile", false);

    return res;
  }

  struct LoadCommonDataAreaA2Args {
    using Signature = Parameters<std::wstring, std::wstring>;
    std::wstring area_name{};
    std::wstring pathSave{};
  };

  auto Func_LoadCommonDataAreaA2(LoadCommonDataAreaA2Args params) -> bool {
    auto& [area_name, pathSave]   = params;
    using RecordBuffer            = typename Ports::RecordBuffer;
    using ScriptCommonData        = typename Ports::ScriptCommonData;
    using ScriptCommonDataManager = typename Ports::ScriptCommonDataManager;

    if (!self_control().systemController_) return {};

    std::string              area              = to_mbcs(area_name);
    ScriptCommonDataManager* commonDataManager = self_control().GetCommonDataManager();
    if (commonDataManager == nullptr) return {};

    RecordBuffer record;
    bool         res = record.ReadFromFile(pathSave);
    if (!res) return false;

    std::shared_ptr<ScriptCommonData> commonData = std::make_unique<ScriptCommonData>();
    if (commonData == nullptr) return {};
    if (!commonData->ReadRecord(record)) return false;
    commonDataManager->SetData(area, commonData);

    return true;
  }

  struct AddVirtualKeyArgs {
    using Signature = Parameters<int, int, int>;
    int id{};
    int key{};
    int padButton{};
  };

  auto Func_AddVirtualKey(AddVirtualKeyArgs params) -> void {
    auto& [id, key, padButton] = params;
    using EDirectInput         = typename Ports::EDirectInput;
    using VirtualKey           = typename Ports::VirtualKey;
    if (!Ports::input()) return;
    EDirectInput* input    = Ports::input();
    int           padIndex = input->GetPadIndex();

    Ref<VirtualKey> vkey = Ports::template make<VirtualKey>(key, padIndex, padButton);
    if (vkey == nullptr) return;
    input->AddKeyMap(id, vkey);
  }

  auto Func_AddReplayTargetVirtualKey(int id) -> void {
    using StgStageController   = typename Ports::StgStageController;
    using StgSystemInformation = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return;
    Ref<StgSystemInformation> infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return;
    StgStageController* stageController = self_control().systemController_->GetStageController();

    infoSystem->AddReplayTargetKey(id);
    if (stageController != nullptr) {
      auto keyReplayManager = stageController->GetKeyReplayManager();
      if (keyReplayManager != nullptr) keyReplayManager->AddTarget(id);
    }
  }

  auto Func_SetSkipModeKey(int id) -> void {
    using EFpsController = typename Ports::EFpsController;
    if (!Ports::fps()) return;
    EFpsController* fpsController = Ports::fps();
    fpsController->SetFastModeKey(id);
  }

  auto Func_GetScore() -> double {
    using StgStageController = typename Ports::StgStageController;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return 0.0;

    auto info = stageController->GetStageInformation();
    return info == nullptr ? 0. : static_cast<double>(info->GetScore());
  }

  auto Func_AddScore(double inc) -> void {
    using StgStageController = typename Ports::StgStageController;
    if (!self_control().systemController_) return;
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return;

    auto info = stageController->GetStageInformation();
    if (info != nullptr) info->AddScore(bounded_increment({info->GetScore(), inc}));
  }

  auto Func_GetGraze() -> double {
    using StgStageController = typename Ports::StgStageController;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return 0.0;

    auto info = stageController->GetStageInformation();
    return info == nullptr ? 0. : static_cast<double>(info->GetGraze());
  }

  auto Func_AddGraze(double inc) -> void {
    using StgStageController = typename Ports::StgStageController;
    if (!self_control().systemController_) return;
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return;

    auto info = stageController->GetStageInformation();
    if (info != nullptr) info->AddGraze(bounded_increment({info->GetGraze(), inc}));
  }

  auto Func_GetPoint() -> double {
    using StgStageController = typename Ports::StgStageController;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return 0.0;

    auto info = stageController->GetStageInformation();
    return info == nullptr ? 0. : static_cast<double>(info->GetPoint());
  }

  auto Func_AddPoint(double inc) -> void {
    using StgStageController = typename Ports::StgStageController;
    if (!self_control().systemController_) return;
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return;

    auto info = stageController->GetStageInformation();
    if (info != nullptr) info->AddPoint(bounded_increment({info->GetPoint(), inc}));
  }

  auto Func_IsReplay() -> bool {
    using StgStageController = typename Ports::StgStageController;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return false;

    auto const stage_info = stageController->GetStageInformation();
    if (stage_info == nullptr) return {};
    bool res = stage_info->IsReplay();
    return res;
  }

  auto Func_AddArchiveFile(ScriptValue const& path) -> bool {
    if (!stg_files(self_control())) return {};
    auto* files = stg_files(self_control());
    auto  epoch = files->MountEpoch();
    if (self_control().archive_epoch_ == epoch && self_control().archive_key_.shares(path)) return true;
    auto raw = path.as_string();
    if (!files->IsArchiveMounted(raw) && !files->AddArchiveFile(std::move(raw), &epoch)) return false;
    self_control().archive_key_   = path;
    self_control().archive_epoch_ = epoch;
    return true;
  }

  auto Func_GetCurrentFps() -> double {
    using EFpsController = typename Ports::EFpsController;
    if (!Ports::fps()) return {};
    EFpsController* fpsController = Ports::fps();
    double          res           = fpsController->GetCurrentWorkFps();
    return res;
  }

  auto Func_GetStageTime() -> double {
    using StgStageController  = typename Ports::StgStageController;
    using StgStageInformation = typename Ports::StgStageInformation;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return 0.0;

    Ref<StgStageInformation> infoStage = stageController->GetStageInformation();
    if (infoStage == nullptr) return {};
    int time = Ports::ticks();

    int    timeStart = infoStage->GetStageStartTime();
    double res       = timeStart > 0 ? time - timeStart : 0;
    return res;
  }

  auto Func_GetStageTimeF() -> double {
    using StgStageController  = typename Ports::StgStageController;
    using StgStageInformation = typename Ports::StgStageInformation;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return 0.0;

    Ref<StgStageInformation> infoStage = stageController->GetStageInformation();
    if (infoStage == nullptr) return {};
    double res = infoStage->GetCurrentFrame();
    return res;
  }

  auto Func_GetPackageTime() -> double {
    using StgPackageController  = typename Ports::StgPackageController;
    using StgPackageInformation = typename Ports::StgPackageInformation;
    if (!self_control().systemController_) return {};
    StgPackageController* packageController = self_control().systemController_->GetPackageController();
    if (packageController == nullptr) return 0.0;

    Ref<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
    if (infoPackage == nullptr) return {};
    int time = Ports::ticks();

    int    timeStart = infoPackage->GetPackageStartTime();
    double res       = timeStart > 0 ? time - timeStart : 0;
    return res;
  }

  auto Func_GetStgFrameLeft() -> double {
    using StgStageController = typename Ports::StgStageController;
    using RECT               = typename Ports::RECT;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();

    double res = 0;
    if (stageController != nullptr) {
      auto const stage_info = stageController->GetStageInformation();
      if (stage_info == nullptr) return {};
      RECT rect = stage_info->GetStgFrameRect();
      res       = rect.left;
    }
    return res;
  }

  auto Func_GetStgFrameTop() -> double {
    using StgStageController = typename Ports::StgStageController;
    using RECT               = typename Ports::RECT;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();

    double res = 0;
    if (stageController != nullptr) {
      auto const stage_info = stageController->GetStageInformation();
      if (stage_info == nullptr) return {};
      RECT rect = stage_info->GetStgFrameRect();
      res       = rect.top;
    }
    return res;
  }

  auto Func_GetStgFrameWidth() -> double {
    using StgStageController = typename Ports::StgStageController;
    using RECT               = typename Ports::RECT;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();

    double res = 0;
    if (stageController != nullptr) {
      auto const stage_info = stageController->GetStageInformation();
      if (stage_info == nullptr) return {};
      RECT rect = stage_info->GetStgFrameRect();
      res       = rect.right - rect.left;
    }
    return res;
  }

  auto Func_GetStgFrameHeight() -> double {
    using StgStageController = typename Ports::StgStageController;
    using RECT               = typename Ports::RECT;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();

    double res = 0;
    if (stageController != nullptr) {
      auto const stage_info = stageController->GetStageInformation();
      if (stage_info == nullptr) return {};
      RECT rect = stage_info->GetStgFrameRect();
      res       = rect.bottom - rect.top;
    }
    return res;
  }

  auto Func_GetMainPackageScriptPath() -> std::wstring {
    using ScriptInformation    = typename Ports::ScriptInformation;
    using StgPackageController = typename Ports::StgPackageController;
    if (!self_control().systemController_) return {};
    StgPackageController* packageController = self_control().systemController_->GetPackageController();

    std::wstring path;
    if (packageController != nullptr) {
      auto const package_info = packageController->GetPackageInformation();
      if (package_info == nullptr) return {};
      std::shared_ptr<ScriptInformation> infoScript = package_info->GetMainScriptInformation();
      if (infoScript == nullptr) return {};
      path = infoScript->GetScriptPath();
    }

    return path;
  }

  struct GetScriptPathListArgs {
    using Signature = Parameters<std::wstring, int>;
    std::wstring dir{};
    int          typeScript{};
  };

  auto Func_GetScriptPathList(GetScriptPathListArgs params) -> std::vector<std::wstring> {
    auto& [dir, typeScript] = params;
    using File              = typename Ports::File;
    using PathProperty      = typename Ports::PathProperty;
    using ScriptInformation = typename Ports::ScriptInformation;

    std::vector<std::wstring> listRes;
    dir = PathProperty::GetFileDirectory(dir);

    std::vector<std::wstring> listFile = File::GetFilePathList(dir);
    for (int iFile = 0; std::cmp_less(iFile, listFile.size()); iFile++) {
      std::wstring path = listFile[iFile];

      std::wstring ext = PathProperty::GetFileExtension(path);
      if (ScriptInformation::IsExcludeExtension(ext)) continue;

      path = PathProperty::GetUnique(path);
      std::shared_ptr<ScriptInformation> infoScript =
        ScriptInformation::CreateScriptInformation(self_control().client_ports(), path, true);
      if (infoScript == nullptr) continue;
      if (typeScript != Host::TYPE_SCRIPT_ALL && typeScript != infoScript->GetType()) continue;

      self_control().mapScriptInfo_[path] = infoScript;
      listRes.push_back(path);
    }

    return listRes;
  }

  struct GetScriptInfoA1Args {
    using Signature = Parameters<std::wstring, int>;
    std::wstring path{};
    int          type{};
  };

  auto Func_GetScriptInfoA1(GetScriptInfoA1Args params) -> ScriptValue {
    auto& [path, type]      = params;
    using ErrorUtility      = typename Ports::ErrorUtility;
    using ScriptInformation = typename Ports::ScriptInformation;

    std::shared_ptr<ScriptInformation> infoScript = nullptr;
    if (self_control().mapScriptInfo_.find(path) != self_control().mapScriptInfo_.end())
      infoScript = self_control().mapScriptInfo_[path];
    else {
      infoScript = ScriptInformation::CreateScriptInformation(self_control().client_ports(), path, true);
      self_control().mapScriptInfo_[path] = infoScript;
    }
    if (infoScript == nullptr) {
      self_control().RaiseError(ErrorUtility::GetFileNotFoundErrorMessage(path));
      return {};
    }

    ScriptValue res;
    switch (type) {
    case Host::INFO_SCRIPT_TYPE       : res = self_control().CreateRealValue(infoScript->GetType()); break;
    case Host::INFO_SCRIPT_PATH       : res = self_control().CreateStringValue(infoScript->GetScriptPath()); break;
    case Host::INFO_SCRIPT_ID         : res = self_control().CreateStringValue(infoScript->GetID()); break;
    case Host::INFO_SCRIPT_TITLE      : res = self_control().CreateStringValue(infoScript->GetTitle()); break;
    case Host::INFO_SCRIPT_TEXT       : res = self_control().CreateStringValue(infoScript->GetText()); break;
    case Host::INFO_SCRIPT_IMAGE      : res = self_control().CreateStringValue(infoScript->GetImagePath()); break;
    case Host::INFO_SCRIPT_REPLAY_NAME: res = self_control().CreateStringValue(infoScript->GetReplayName()); break;
    }

    return res;
  }

  auto Func_ClearInvalidRenderPriority() -> void {
    using StgSystemController  = typename Ports::StgSystemController;
    using StgSystemInformation = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return;
    StgSystemController* systemController = self_control().systemController_;
    if (systemController == nullptr) return;
    Ref<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
    if (infoSystem == nullptr) return;
    infoSystem->SetInvalidRenderPriority(-1, -1);
  }

  struct SetInvalidRenderPriorityA1Args {
    using Signature = Parameters<int, int>;
    int priMin{};
    int priMax{};
  };

  auto Func_SetInvalidRenderPriorityA1(SetInvalidRenderPriorityA1Args params) -> void {
    auto& [priMin, priMax]     = params;
    using StgSystemController  = typename Ports::StgSystemController;
    using StgSystemInformation = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return;
    StgSystemController* systemController = self_control().systemController_;
    if (systemController == nullptr) return;
    Ref<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
    if (infoSystem == nullptr) return;

    infoSystem->SetInvalidRenderPriority(priMin, priMax);
  }

  auto Func_GetReservedRenderTargetName(int index) -> std::wstring {
    using ETextureManager = typename Ports::ETextureManager;
    if (!Ports::textures()) return {};
    ETextureManager* textureManager = Ports::textures();
    std::wstring     name           = textureManager->GetReservedRenderTargetName(index);

    return name;
  }

  struct RenderToTextureA1Args {
    using Signature = Parameters<std::wstring, int, int, bool>;
    std::wstring name{};
    int          priMin{};
    int          priMax{};
    bool         bClear{};
  };

  auto Func_RenderToTextureA1(RenderToTextureA1Args params) -> void {
    auto& [name, priMin, priMax, bClear] = params;
    using DirectGraphics                 = typename Ports::DirectGraphics;
    using ETextureManager                = typename Ports::ETextureManager;
    using StgSystemController            = typename Ports::StgSystemController;
    using Texture                        = typename Ports::Texture;
    if (!self_control().systemController_) return;
    if (!self_control().ports.services.graphics || !self_control().ports.graphics) return;
    if (!Ports::textures()) return;
    if (!self_control().ports.graphics->rendering()) return;
    ETextureManager*     textureManager   = Ports::textures();
    StgSystemController* systemController = self_control().systemController_;
    if (systemController == nullptr) return;

    DirectGraphics* graphics = static_cast<DirectGraphics*>(self_control().ports.graphics);
    Ref<Texture>    texture  = self_control().find_texture(name);
    if (texture == nullptr) texture = textureManager->GetTexture(name);
    if (texture == nullptr && textureManager->IsDataExists(name)) {
      texture = Ports::template make<Texture>();
      if (texture == nullptr) return;
      if (!texture->CreateRenderTarget(name)) return;
    }
    if (texture == nullptr) return;

    graphics->SetRenderTarget(texture);
    graphics->BeginScene(bClear);

    systemController->RenderScriptObject(priMin, priMax);

    graphics->EndScene();
    graphics->SetRenderTarget(nullptr);
  }

  struct RenderToTextureB1Args {
    using Signature = Parameters<std::wstring, int, bool>;
    std::wstring name{};
    int          id{};
    bool         bClear{};
  };

  auto Func_RenderToTextureB1(RenderToTextureB1Args params) -> void {
    auto& [name, id, bClear]   = params;
    using DirectGraphics       = typename Ports::DirectGraphics;
    using DxScriptRenderObject = typename Ports::DxScriptRenderObject;
    using ETextureManager      = typename Ports::ETextureManager;
    using Texture              = typename Ports::Texture;
    if (!self_control().ports.services.graphics || !self_control().ports.graphics) return;
    if (!Ports::textures()) return;
    if (!self_control().ports.graphics->rendering()) return;
    ETextureManager* textureManager = Ports::textures();

    auto*                 raw = self_control().GetObjectPointer(id);
    DxScriptRenderObject* obj = raw ? raw->RenderPart() : nullptr;
    if (obj == nullptr && !self_control().Objects().Sprite(id)) return;

    DirectGraphics* graphics = static_cast<DirectGraphics*>(self_control().ports.graphics);
    Ref<Texture>    texture  = self_control().find_texture(name);
    if (texture == nullptr) texture = textureManager->GetTexture(name);

    if (texture == nullptr && textureManager->IsDataExists(name)) {
      texture = Ports::template make<Texture>();
      if (texture == nullptr) return;
      if (!texture->CreateRenderTarget(name)) return;
    }
    if (texture == nullptr) return;

    graphics->SetRenderTarget(texture);
    graphics->BeginScene(bClear);

    if (obj) obj->Render();
    else self_control().Objects().DrawSprite(static_cast<unsigned>(id));

    graphics->EndScene();
    graphics->SetRenderTarget(nullptr);
  }

  auto Func_SaveSnapShotA1(std::wstring path) -> void {
    using DirectGraphics      = typename Ports::DirectGraphics;
    using ETextureManager     = typename Ports::ETextureManager;
    using File                = typename Ports::File;
    using PathProperty        = typename Ports::PathProperty;
    using StgSystemController = typename Ports::StgSystemController;
    using Texture             = typename Ports::Texture;
    using TextureManager      = typename Ports::TextureManager;
    using RECT                = typename Ports::RECT;
    if (!self_control().systemController_) return;
    if (!self_control().ports.services.graphics || !self_control().ports.graphics) return;
    if (!Ports::textures()) return;
    if (!self_control().ports.graphics->rendering()) return;
    ETextureManager*     textureManager   = Ports::textures();
    StgSystemController* systemController = self_control().systemController_;
    if (systemController == nullptr) return;

    DirectGraphics* graphics = static_cast<DirectGraphics*>(self_control().ports.graphics);
    Ref<Texture>    texture  = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);
    if (texture == nullptr) return;

    graphics->SetRenderTarget(texture);
    graphics->BeginScene(true);
    systemController->RenderScriptObject(0, 100);
    graphics->EndScene();
    graphics->SetRenderTarget(nullptr);

    std::wstring dir = PathProperty::GetFileDirectory(path);
    File         fDir(dir);
    if (!Ports::directory(fDir)) return;

    RECT rect = {0, 0, graphics->GetScreenWidth(), graphics->GetScreenHeight()};
    self_control().ports.graphics->save_surface(texture.get(), path, &rect);
  }

  struct SaveSnapShotA2Args {
    using Signature = Parameters<std::wstring, int, int, int, int>;
    std::wstring path{};
    int          rcLeft{};
    int          rcTop{};
    int          rcRight{};
    int          rcBottom{};
  };

  auto Func_SaveSnapShotA2(SaveSnapShotA2Args params) -> void {
    auto& [path, rcLeft, rcTop, rcRight, rcBottom] = params;
    using DirectGraphics                           = typename Ports::DirectGraphics;
    using ETextureManager                          = typename Ports::ETextureManager;
    using File                                     = typename Ports::File;
    using PathProperty                             = typename Ports::PathProperty;
    using StgSystemController                      = typename Ports::StgSystemController;
    using Texture                                  = typename Ports::Texture;
    using TextureManager                           = typename Ports::TextureManager;
    using RECT                                     = typename Ports::RECT;
    if (!self_control().systemController_) return;
    if (!self_control().ports.services.graphics || !self_control().ports.graphics) return;
    if (!Ports::textures()) return;
    if (!self_control().ports.graphics->rendering()) return;
    ETextureManager*     textureManager   = Ports::textures();
    StgSystemController* systemController = self_control().systemController_;
    if (systemController == nullptr) return;

    DirectGraphics* graphics = static_cast<DirectGraphics*>(self_control().ports.graphics);
    Ref<Texture>    texture  = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);
    if (texture == nullptr) return;

    graphics->SetRenderTarget(texture);
    graphics->BeginScene(true);
    systemController->RenderScriptObject(0, 100);
    graphics->EndScene();
    graphics->SetRenderTarget(nullptr);

    std::wstring dir = PathProperty::GetFileDirectory(path);
    File         fDir(dir);
    if (!Ports::directory(fDir)) return;

    RECT rect = {rcLeft, rcTop, rcRight, rcBottom};
    self_control().ports.graphics->save_surface(texture.get(), path, &rect);
  }

  auto Func_GetPlayerID() -> std::wstring {
    using StgStageController = typename Ports::StgStageController;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return std::wstring();

    auto const stage_info = stageController->GetStageInformation();
    if (stage_info == nullptr) return {};
    auto const player_info = stage_info->GetPlayerScriptInformation();
    if (player_info == nullptr) return {};
    std::wstring id = player_info->GetID();
    return id;
  }

  auto Func_GetPlayerReplayName() -> std::wstring {
    using StgStageController = typename Ports::StgStageController;
    if (!self_control().systemController_) return {};
    StgStageController* stageController = self_control().systemController_->GetStageController();
    if (stageController == nullptr) return std::wstring();

    auto const stage_info = stageController->GetStageInformation();
    if (stage_info == nullptr) return {};
    auto const player_info = stage_info->GetPlayerScriptInformation();
    if (player_info == nullptr) return {};
    std::wstring replayName = player_info->GetReplayName();
    return replayName;
  }

  auto Func_SetPauseScriptPath(std::wstring path) -> void {
    using StgSystemInformation = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return;
    Ref<StgSystemInformation> info = self_control().systemController_->GetSystemInformation();

    info->SetPauseScriptPath(path);
  }

  auto Func_SetEndSceneScriptPath(std::wstring path) -> void {
    using StgSystemInformation = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return;
    Ref<StgSystemInformation> info = self_control().systemController_->GetSystemInformation();

    info->SetEndSceneScriptPath(path);
  }

  auto Func_SetReplaySaveSceneScriptPath(std::wstring path) -> void {
    using StgSystemInformation = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return;
    Ref<StgSystemInformation> info = self_control().systemController_->GetSystemInformation();

    info->SetReplaySaveSceneScriptPath(path);
  }

  auto Func_GetLoadFreePlayerScriptList() -> double {
    using ScriptInformation           = typename Ports::ScriptInformation;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    if (!self_control().systemController_) return {};
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return {};

    infoControlScript->LoadFreePlayerList();
    std::vector<std::shared_ptr<ScriptInformation>> listFreePlayer = infoControlScript->GetFreePlayerList();
    int                                             res            = static_cast<int>(listFreePlayer.size());
    return res;
  }

  auto Func_GetFreePlayerScriptCount() -> double {
    using ScriptInformation           = typename Ports::ScriptInformation;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    if (!self_control().systemController_) return {};
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return {};
    std::vector<std::shared_ptr<ScriptInformation>> listFreePlayer = infoControlScript->GetFreePlayerList();

    int res = static_cast<int>(listFreePlayer.size());
    return res;
  }

  struct GetFreePlayerScriptInfoArgs {
    using Signature = Parameters<int, int>;
    int index{};
    int type{};
  };

  auto Func_GetFreePlayerScriptInfo(GetFreePlayerScriptInfoArgs params) -> ScriptValue {
    auto& [index, type]               = params;
    using ErrorUtility                = typename Ports::ErrorUtility;
    using ScriptInformation           = typename Ports::ScriptInformation;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    if (!self_control().systemController_) return {};
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return {};
    std::vector<std::shared_ptr<ScriptInformation>> listFreePlayer = infoControlScript->GetFreePlayerList();

    if (index < 0 || std::cmp_greater_equal(index, listFreePlayer.size())) {
      self_control().RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
      return {};
    }

    std::shared_ptr<ScriptInformation> infoPlayer = listFreePlayer[index];
    if (infoPlayer == nullptr) return {};
    ScriptValue res;
    switch (type) {
    case Host::INFO_SCRIPT_PATH       : res = self_control().CreateStringValue(infoPlayer->GetScriptPath()); break;
    case Host::INFO_SCRIPT_ID         : res = self_control().CreateStringValue(infoPlayer->GetID()); break;
    case Host::INFO_SCRIPT_TITLE      : res = self_control().CreateStringValue(infoPlayer->GetTitle()); break;
    case Host::INFO_SCRIPT_TEXT       : res = self_control().CreateStringValue(infoPlayer->GetText()); break;
    case Host::INFO_SCRIPT_IMAGE      : res = self_control().CreateStringValue(infoPlayer->GetImagePath()); break;
    case Host::INFO_SCRIPT_REPLAY_NAME: res = self_control().CreateStringValue(infoPlayer->GetReplayName()); break;
    }
    return res;
  }

  auto Func_LoadReplayList() -> void {
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    using StgSystemInformation        = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return;
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return;
    Ref<StgSystemInformation> infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return;

    auto const main_info = infoSystem->GetMainScriptInformation();
    if (main_info == nullptr) return;
    std::wstring pathMainScript = main_info->GetScriptPath();
    infoControlScript->LoadReplayInformation(pathMainScript);
  }

  auto Func_GetValidReplayIndices() -> std::vector<double> {
    using ReplayInformationManager    = typename Ports::ReplayInformationManager;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    if (!self_control().systemController_) return {};
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return {};
    std::shared_ptr<ReplayInformationManager> replayInfoManager = infoControlScript->GetReplayInformationManager();
    if (replayInfoManager == nullptr) return {};

    std::vector<int> listValidIndices = replayInfoManager->GetIndexList();
    auto             list             = listValidIndices | std::ranges::to<std::vector<double>>();
    return list;
  }

  auto Func_IsValidReplayIndex(int index) -> bool {
    using ReplayInformationManager    = typename Ports::ReplayInformationManager;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    if (!self_control().systemController_) return {};
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return {};
    std::shared_ptr<ReplayInformationManager> replayInfoManager = infoControlScript->GetReplayInformationManager();
    if (replayInfoManager == nullptr) return {};

    bool res = replayInfoManager->GetInformation(index) != nullptr;
    return res;
  }

  struct GetReplayInfoArgs {
    using Signature = Parameters<int, int>;
    int index{};
    int type{};
  };

  auto Func_GetReplayInfo(GetReplayInfoArgs params) -> ScriptValue {
    auto& [index, type]               = params;
    using ErrorUtility                = typename Ports::ErrorUtility;
    using ReplayInformation           = typename Ports::ReplayInformation;
    using ReplayInformationManager    = typename Ports::ReplayInformationManager;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    using StgSystemInformation        = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return {};
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return {};
    std::shared_ptr<ReplayInformationManager> replayInfoManager = infoControlScript->GetReplayInformationManager();
    if (replayInfoManager == nullptr) return {};
    Ref<StgSystemInformation> infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return {};

    std::shared_ptr<ReplayInformation> replayInfo;
    if (index == ReplayInformation::INDEX_ACTIVE) replayInfo = infoSystem->GetActiveReplayInformation();
    else replayInfo = replayInfoManager->GetInformation(index);

    if (replayInfo == nullptr) {
      self_control().RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
      return {};
    }

    ScriptValue res;
    switch (type) {
    case Host::REPLAY_FILE_PATH: res = self_control().CreateStringValue(replayInfo->GetPath()); break;
    case Host::REPLAY_DATE_TIME: res = self_control().CreateStringValue(replayInfo->GetDateAsString()); break;
    case Host::REPLAY_USER_NAME: res = self_control().CreateStringValue(Ports::username(*replayInfo)); break;
    case Host::REPLAY_TOTAL_SCORE:
      res = self_control().CreateRealValue(static_cast<double>(replayInfo->GetTotalScore()));
      break;
    case Host::REPLAY_FPS_AVERAGE: res = self_control().CreateRealValue(replayInfo->GetAverageFps()); break;
    case Host::REPLAY_PLAYER_NAME:
      res = self_control().CreateStringValue(replayInfo->GetPlayerScriptReplayName());
      break;
    case Host::REPLAY_STAGE_INDEX_LIST: {
      std::vector<int>    listStageI = replayInfo->GetStageIndexList();
      std::vector<double> listStageD;
      for (int iStage = 0; std::cmp_less(iStage, listStageI.size()); iStage++) {
        double stage = listStageI[iStage];
        listStageD.push_back(stage);
      }
      res = self_control().CreateRealArrayValue(listStageD);
      break;
    }
    case Host::REPLAY_STAGE_START_SCORE_LIST: {
      std::vector<int>    listStage = replayInfo->GetStageIndexList();
      std::vector<double> listScoreD;
      for (int iStage = 0; std::cmp_less(iStage, listStage.size()); iStage++) {
        int                                                    stage = listStage[iStage];
        std::shared_ptr<typename ReplayInformation::StageData> data  = replayInfo->GetStageData(stage);

        double score = static_cast<double>(data->GetStartScore());
        listScoreD.push_back(score);
      }
      res = self_control().CreateRealArrayValue(listScoreD);
      break;
    }
    case Host::REPLAY_STAGE_LAST_SCORE_LIST: {
      std::vector<int>    listStage = replayInfo->GetStageIndexList();
      std::vector<double> listScoreD;
      for (int iStage = 0; std::cmp_less(iStage, listStage.size()); iStage++) {
        int                                                    stage = listStage[iStage];
        std::shared_ptr<typename ReplayInformation::StageData> data  = replayInfo->GetStageData(stage);

        double score = static_cast<double>(data->GetLastScore());
        listScoreD.push_back(score);
      }
      res = self_control().CreateRealArrayValue(listScoreD);
      break;
    }
    case Host::REPLAY_COMMENT: res = self_control().CreateStringValue(replayInfo->GetComment()); break;
    }
    return res;
  }

  struct SetReplayInfoArgs {
    using Signature = Parameters<int, ScriptValue const&>;
    int                type{};
    ScriptValue const& data;
  };

  auto Func_SetReplayInfo(SetReplayInfoArgs params) -> void {
    auto& [type, data]                = params;
    using ReplayInformation           = typename Ports::ReplayInformation;
    using ReplayInformationManager    = typename Ports::ReplayInformationManager;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    using StgSystemInformation        = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return;
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return;
    std::shared_ptr<ReplayInformationManager> replayInfoManager = infoControlScript->GetReplayInformationManager();
    Ref<StgSystemInformation>                 infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return;
    std::shared_ptr<ReplayInformation> replayInfo = infoSystem->GetActiveReplayInformation();
    if (replayInfo == nullptr) return self_control().RaiseError(L"save target replay not found");

    switch (type) {
    case Host::REPLAY_COMMENT: replayInfo->SetComment(data.as_string()); break;
    }
  }

  struct GetReplayUserDataArgs {
    using Signature = Parameters<int, std::wstring>;
    int          index{};
    std::wstring field{};
  };

  auto Func_GetReplayUserData(GetReplayUserDataArgs params) -> ScriptValue {
    auto& [index, field]              = params;
    using ErrorUtility                = typename Ports::ErrorUtility;
    using ReplayInformation           = typename Ports::ReplayInformation;
    using ReplayInformationManager    = typename Ports::ReplayInformationManager;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    using StgSystemInformation        = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return {};
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return {};
    std::shared_ptr<ReplayInformationManager> replayInfoManager = infoControlScript->GetReplayInformationManager();
    if (replayInfoManager == nullptr) return {};
    Ref<StgSystemInformation> infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return {};

    std::string key = to_mbcs(field);

    std::shared_ptr<ReplayInformation> replayInfo;
    if (index == ReplayInformation::INDEX_ACTIVE) replayInfo = infoSystem->GetActiveReplayInformation();
    else replayInfo = replayInfoManager->GetInformation(index);

    if (replayInfo == nullptr) {
      self_control().RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
      return {};
    }

    ScriptValue res = replayInfo->GetUserData(key);
    return res;
  }

  struct SetReplayUserDataArgs {
    using Signature = Parameters<std::wstring, ScriptValue const&>;
    std::wstring       key_arg{};
    ScriptValue const& data;
  };

  auto Func_SetReplayUserData(SetReplayUserDataArgs params) -> void {
    auto& [key_arg, data]             = params;
    using ReplayInformation           = typename Ports::ReplayInformation;
    using ReplayInformationManager    = typename Ports::ReplayInformationManager;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    using StgSystemInformation        = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return;
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return;
    std::shared_ptr<ReplayInformationManager> replayInfoManager = infoControlScript->GetReplayInformationManager();
    Ref<StgSystemInformation>                 infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return;
    std::shared_ptr<ReplayInformation> replayInfo = infoSystem->GetActiveReplayInformation();
    if (replayInfo == nullptr) return self_control().RaiseError(L"save target replay not found");

    std::string key = to_mbcs(key_arg);
    auto const& val = data;
    replayInfo->SetUserData(key, val);
  }

  struct IsReplayUserDataExistsArgs {
    using Signature = Parameters<int, std::wstring>;
    int          index{};
    std::wstring field{};
  };

  auto Func_IsReplayUserDataExists(IsReplayUserDataExistsArgs params) -> bool {
    auto& [index, field]              = params;
    using ErrorUtility                = typename Ports::ErrorUtility;
    using ReplayInformation           = typename Ports::ReplayInformation;
    using ReplayInformationManager    = typename Ports::ReplayInformationManager;
    using StgControlScriptInformation = typename Ports::StgControlScriptInformation;
    using StgSystemInformation        = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return {};
    Ref<StgControlScriptInformation> infoControlScript =
      self_control().systemController_->GetControlScriptInformation();
    if (infoControlScript == nullptr) return {};
    std::shared_ptr<ReplayInformationManager> replayInfoManager = infoControlScript->GetReplayInformationManager();
    if (replayInfoManager == nullptr) return {};
    Ref<StgSystemInformation> infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return {};

    std::string key = to_mbcs(field);

    std::shared_ptr<ReplayInformation> replayInfo;
    if (index == ReplayInformation::INDEX_ACTIVE) replayInfo = infoSystem->GetActiveReplayInformation();
    else replayInfo = replayInfoManager->GetInformation(index);

    if (replayInfo == nullptr) {
      self_control().RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
      return {};
    }

    bool res = replayInfo->IsUserDataExists(key);
    return res;
  }

  struct SaveReplayArgs {
    using Signature = Parameters<int, std::wstring>;
    int          index{};
    std::wstring userName{};
  };

  auto Func_SaveReplay(SaveReplayArgs params) -> bool {
    auto& [index, userName]    = params;
    using ELogger              = typename Ports::ELogger;
    using PathProperty         = typename Ports::PathProperty;
    using ReplayInformation    = typename Ports::ReplayInformation;
    using ScriptInformation    = typename Ports::ScriptInformation;
    using StgSystemInformation = typename Ports::StgSystemInformation;
    if (!self_control().systemController_) return {};
    Ref<StgSystemInformation> infoSystem = self_control().systemController_->GetSystemInformation();
    if (infoSystem == nullptr) return {};
    std::shared_ptr<ScriptInformation> infoMain = infoSystem->GetMainScriptInformation();
    if (infoMain == nullptr) return false;

    std::shared_ptr<ReplayInformation> replayInfoActive = infoSystem->GetActiveReplayInformation();
    if (replayInfoActive == nullptr) {
      self_control().RaiseError(L"replay information not found");
      return {};
    }

    if (index <= 0) {
      self_control().RaiseError(L"replay index error");
      return {};
    }

    replayInfoActive->SetUserName(userName);

    bool res = replayInfoActive->SaveToFile(infoMain->GetScriptPath(), index);
    if (!res)
      ELogger::WriteError(
        L"SaveReplay failed: "
        + PathProperty::ReduceModuleDirectory(infoMain->GetScriptPath())
        + L" slot "
        + std::to_wstring(index)
      );
    return res;
  }

  static consteval auto control_functions() {
    return std::array{
      DxAdapter::bind<Host, &StgControlBindings::Func_SaveCommonDataAreaA1>(
        "SaveCommonDataAreaA1", &StgControlBindings::Func_SaveCommonDataAreaA1
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_LoadCommonDataAreaA1>(
        "LoadCommonDataAreaA1", &StgControlBindings::Func_LoadCommonDataAreaA1
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SaveCommonDataAreaA2>(
        "SaveCommonDataAreaA2", &StgControlBindings::Func_SaveCommonDataAreaA2
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_LoadCommonDataAreaA2>(
        "LoadCommonDataAreaA2", &StgControlBindings::Func_LoadCommonDataAreaA2
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_AddVirtualKey>(
        "AddVirtualKey", &StgControlBindings::Func_AddVirtualKey
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_AddReplayTargetVirtualKey>(
        "AddReplayTargetVirtualKey", &StgControlBindings::Func_AddReplayTargetVirtualKey
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SetSkipModeKey>(
        "SetSkipModeKey", &StgControlBindings::Func_SetSkipModeKey
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetScore>("GetScore", &StgControlBindings::Func_GetScore, true),
      DxAdapter::bind<Host, &StgControlBindings::Func_AddScore>("AddScore", &StgControlBindings::Func_AddScore, true),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetGraze>("GetGraze", &StgControlBindings::Func_GetGraze, true),
      DxAdapter::bind<Host, &StgControlBindings::Func_AddGraze>("AddGraze", &StgControlBindings::Func_AddGraze, true),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetPoint>("GetPoint", &StgControlBindings::Func_GetPoint, true),
      DxAdapter::bind<Host, &StgControlBindings::Func_AddPoint>("AddPoint", &StgControlBindings::Func_AddPoint, true),
      DxAdapter::bind<Host, &StgControlBindings::Func_IsReplay>("IsReplay", &StgControlBindings::Func_IsReplay, true),
      DxAdapter::bind<Host, &StgControlBindings::Func_AddArchiveFile>(
        "AddArchiveFile", &StgControlBindings::Func_AddArchiveFile
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetCurrentFps>(
        "GetCurrentFps", &StgControlBindings::Func_GetCurrentFps, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetStageTime>(
        "GetStageTime", &StgControlBindings::Func_GetStageTime, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetStageTimeF>(
        "GetStageTimeF", &StgControlBindings::Func_GetStageTimeF, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetPackageTime>(
        "GetPackageTime", &StgControlBindings::Func_GetPackageTime, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetStgFrameLeft>(
        "GetStgFrameLeft", &StgControlBindings::Func_GetStgFrameLeft, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetStgFrameTop>(
        "GetStgFrameTop", &StgControlBindings::Func_GetStgFrameTop, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetStgFrameWidth>(
        "GetStgFrameWidth", &StgControlBindings::Func_GetStgFrameWidth, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetStgFrameHeight>(
        "GetStgFrameHeight", &StgControlBindings::Func_GetStgFrameHeight, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetMainPackageScriptPath>(
        "GetMainPackageScriptPath", &StgControlBindings::Func_GetMainPackageScriptPath, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetScriptPathList>(
        "GetScriptPathList", &StgControlBindings::Func_GetScriptPathList
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetScriptInfoA1>(
        "GetScriptInfoA1", &StgControlBindings::Func_GetScriptInfoA1
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_ClearInvalidRenderPriority>(
        "ClearInvalidRenderPriority", &StgControlBindings::Func_ClearInvalidRenderPriority
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SetInvalidRenderPriorityA1>(
        "SetInvalidRenderPriorityA1", &StgControlBindings::Func_SetInvalidRenderPriorityA1
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetReservedRenderTargetName>(
        "GetReservedRenderTargetName", &StgControlBindings::Func_GetReservedRenderTargetName
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_RenderToTextureA1>(
        "RenderToTextureA1", &StgControlBindings::Func_RenderToTextureA1
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_RenderToTextureB1>(
        "RenderToTextureB1", &StgControlBindings::Func_RenderToTextureB1
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SaveSnapShotA1>(
        "SaveSnapShotA1", &StgControlBindings::Func_SaveSnapShotA1
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SaveSnapShotA2>(
        "SaveSnapShotA2", &StgControlBindings::Func_SaveSnapShotA2
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetPlayerID>(
        "GetPlayerID", &StgControlBindings::Func_GetPlayerID, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetPlayerReplayName>(
        "GetPlayerReplayName", &StgControlBindings::Func_GetPlayerReplayName, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SetPauseScriptPath>(
        "SetPauseScriptPath", &StgControlBindings::Func_SetPauseScriptPath
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SetEndSceneScriptPath>(
        "SetEndSceneScriptPath", &StgControlBindings::Func_SetEndSceneScriptPath
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SetReplaySaveSceneScriptPath>(
        "SetReplaySaveSceneScriptPath", &StgControlBindings::Func_SetReplaySaveSceneScriptPath
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetLoadFreePlayerScriptList>(
        "GetLoadFreePlayerScriptList", &StgControlBindings::Func_GetLoadFreePlayerScriptList
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetFreePlayerScriptCount>(
        "GetFreePlayerScriptCount", &StgControlBindings::Func_GetFreePlayerScriptCount, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetFreePlayerScriptInfo>(
        "GetFreePlayerScriptInfo", &StgControlBindings::Func_GetFreePlayerScriptInfo
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_LoadReplayList>(
        "LoadReplayList", &StgControlBindings::Func_LoadReplayList
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetValidReplayIndices>(
        "GetValidReplayIndices", &StgControlBindings::Func_GetValidReplayIndices
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_IsValidReplayIndex>(
        "IsValidReplayIndex", &StgControlBindings::Func_IsValidReplayIndex, true
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetReplayInfo>(
        "GetReplayInfo", &StgControlBindings::Func_GetReplayInfo
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SetReplayInfo>(
        "SetReplayInfo", &StgControlBindings::Func_SetReplayInfo
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_GetReplayUserData>(
        "GetReplayUserData", &StgControlBindings::Func_GetReplayUserData
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SetReplayUserData>(
        "SetReplayUserData", &StgControlBindings::Func_SetReplayUserData
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_IsReplayUserDataExists>(
        "IsReplayUserDataExists", &StgControlBindings::Func_IsReplayUserDataExists
      ),
      DxAdapter::bind<Host, &StgControlBindings::Func_SaveReplay>("SaveReplay", &StgControlBindings::Func_SaveReplay)
    };
  }
};
}  // namespace engine::script
