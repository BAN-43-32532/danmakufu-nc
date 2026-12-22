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

bool stg_directory(File& file) { return file.CreateDirectory(); }

auto stg_username(ReplayInformation& replay) { return replay.user_name; }

auto stg_fps() { return &context(); }

auto stg_textures() { return &context(); }

auto stg_input() { return &context(); }

auto stg_ticks() { return context().ticks(); }
}  // namespace

auto bounded_increment(CounterUpdate update) noexcept -> std::int64_t {
  auto [current, amount] = update;
  using Range            = std::numeric_limits<std::int64_t>;
  auto delta             = number<std::int64_t>(amount);
  if (current > 0) return std::min(delta, Range::max() - current);
  if (current < 0) return std::max(delta, Range::min() - current);
  return delta;
}

auto StgControlScript::Func_SaveCommonDataAreaA1(std::wstring const& area) -> bool {
  if (!systemController_) return {};
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return {};

  std::string              sArea             = to_mbcs(area);
  ScriptCommonDataManager* commonDataManager = GetCommonDataManager();
  if (commonDataManager == nullptr) return {};
  std::shared_ptr<ScriptCommonData> commonData = commonDataManager->GetData(sArea);
  if (commonData == nullptr) return false;

  auto const main_info = infoSystem->GetMainScriptInformation();
  if (main_info == nullptr) return {};
  std::wstring pathMain = main_info->GetScriptPath();
  std::wstring pathSave = EPathProperty::GetCommonDataPath(pathMain, area);
  std::wstring dirSave  = PathProperty::GetFileDirectory(pathSave);

  File fDir(dirSave);
  if (!stg_directory(fDir)) return false;

  RecordBuffer record;
  if (!commonData->WriteRecord(record)) return false;
  bool res = record.WriteToFile(pathSave);

  return res;
}

auto StgControlScript::Func_LoadCommonDataAreaA1(std::wstring const& area) -> bool {
  if (!systemController_) return {};
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return {};

  std::string              sArea             = to_mbcs(area);
  ScriptCommonDataManager* commonDataManager = GetCommonDataManager();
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

auto StgControlScript::Func_SaveCommonDataAreaA2(SaveCommonDataAreaA2Args const& params) -> bool {
  auto& [area_name, pathSave] = params;
  if (!systemController_) return {};

  std::string              area              = to_mbcs(area_name);
  ScriptCommonDataManager* commonDataManager = GetCommonDataManager();
  if (commonDataManager == nullptr) return {};
  std::shared_ptr<ScriptCommonData> commonData = commonDataManager->GetData(area);
  if (commonData == nullptr) return false;

  std::wstring dirSave = PathProperty::GetFileDirectory(pathSave);

  File fDir(dirSave);
  if (!stg_directory(fDir)) return false;

  RecordBuffer record;
  if (!commonData->WriteRecord(record)) return false;
  bool res = record.WriteToFile(pathSave, "RecordBufferFile", false);

  return res;
}

auto StgControlScript::Func_LoadCommonDataAreaA2(LoadCommonDataAreaA2Args const& params) -> bool {
  auto& [area_name, pathSave] = params;
  if (!systemController_) return {};

  std::string              area              = to_mbcs(area_name);
  ScriptCommonDataManager* commonDataManager = GetCommonDataManager();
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

auto StgControlScript::Func_AddVirtualKey(AddVirtualKeyArgs params) -> void {
  auto& [id, key, padButton] = params;
  if (!stg_input()) return;
  EDirectInput* input    = stg_input();
  int           padIndex = input->GetPadIndex();

  std::shared_ptr<VirtualKey> vkey = stg_make<VirtualKey>(key, padIndex, padButton);
  if (vkey == nullptr) return;
  input->AddKeyMap(id, vkey);
}

auto StgControlScript::Func_AddReplayTargetVirtualKey(int id) -> void {
  if (!systemController_) return;
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return;
  StgStageController* stageController = systemController_->GetStageController();

  infoSystem->AddReplayTargetKey(id);
  if (stageController != nullptr) {
    auto keyReplayManager = stageController->GetKeyReplayManager();
    if (keyReplayManager != nullptr) keyReplayManager->AddTarget(id);
  }
}

auto StgControlScript::Func_SetSkipModeKey(int id) -> void {
  if (!stg_fps()) return;
  EFpsController* fpsController = stg_fps();
  fpsController->SetFastModeKey(id);
}

auto StgControlScript::Func_GetScore() -> double {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return 0.0;

  auto info = stageController->GetStageInformation();
  return info == nullptr ? 0. : static_cast<double>(info->GetScore());
}

auto StgControlScript::Func_AddScore(double inc) -> void {
  if (!systemController_) return;
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return;

  auto info = stageController->GetStageInformation();
  if (info != nullptr) info->AddScore(bounded_increment({info->GetScore(), inc}));
}

auto StgControlScript::Func_GetGraze() -> double {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return 0.0;

  auto info = stageController->GetStageInformation();
  return info == nullptr ? 0. : static_cast<double>(info->GetGraze());
}

auto StgControlScript::Func_AddGraze(double inc) -> void {
  if (!systemController_) return;
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return;

  auto info = stageController->GetStageInformation();
  if (info != nullptr) info->AddGraze(bounded_increment({info->GetGraze(), inc}));
}

auto StgControlScript::Func_GetPoint() -> double {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return 0.0;

  auto info = stageController->GetStageInformation();
  return info == nullptr ? 0. : static_cast<double>(info->GetPoint());
}

auto StgControlScript::Func_AddPoint(double inc) -> void {
  if (!systemController_) return;
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return;

  auto info = stageController->GetStageInformation();
  if (info != nullptr) info->AddPoint(bounded_increment({info->GetPoint(), inc}));
}

auto StgControlScript::Func_IsReplay() -> bool {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return false;

  auto const stage_info = stageController->GetStageInformation();
  if (stage_info == nullptr) return {};
  bool res = stage_info->IsReplay();
  return res;
}

auto StgControlScript::Func_AddArchiveFile(ScriptValue const& path) -> bool {
  if (!stg_files(*this)) return {};
  auto* files = stg_files(*this);
  auto  epoch = files->MountEpoch();
  if (archive_epoch_ == epoch && archive_key_.shares(path)) return true;
  auto raw = path.as_string();
  if (!files->IsArchiveMounted(raw) && !files->AddArchiveFile(raw, &epoch)) return false;
  archive_key_   = path;
  archive_epoch_ = epoch;
  return true;
}

auto StgControlScript::Func_GetCurrentFps() -> double {
  if (!stg_fps()) return {};
  EFpsController* fpsController = stg_fps();
  double          res           = fpsController->GetCurrentWorkFps();
  return res;
}

auto StgControlScript::Func_GetStageTime() -> double {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return 0.0;

  std::shared_ptr<StgStageInformation> infoStage = stageController->GetStageInformation();
  if (infoStage == nullptr) return {};
  int time = static_cast<int>(stg_ticks());

  int    timeStart = infoStage->GetStageStartTime();
  double res       = timeStart > 0 ? time - timeStart : 0;
  return res;
}

auto StgControlScript::Func_GetStageTimeF() -> double {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return 0.0;

  std::shared_ptr<StgStageInformation> infoStage = stageController->GetStageInformation();
  if (infoStage == nullptr) return {};
  double res = infoStage->GetCurrentFrame();
  return res;
}

auto StgControlScript::Func_GetPackageTime() -> double {
  if (!systemController_) return {};
  StgPackageController* packageController = systemController_->GetPackageController();
  if (packageController == nullptr) return 0.0;

  std::shared_ptr<StgPackageInformation> infoPackage = packageController->GetPackageInformation();
  if (infoPackage == nullptr) return {};
  int time = static_cast<int>(stg_ticks());

  int    timeStart = infoPackage->GetPackageStartTime();
  double res       = timeStart > 0 ? time - timeStart : 0;
  return res;
}

auto StgControlScript::Func_GetStgFrameLeft() -> double {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();

  double res = 0;
  if (stageController != nullptr) {
    auto const stage_info = stageController->GetStageInformation();
    if (stage_info == nullptr) return {};
    RECT rect = stage_info->GetStgFrameRect();
    res       = rect.left;
  }
  return res;
}

auto StgControlScript::Func_GetStgFrameTop() -> double {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();

  double res = 0;
  if (stageController != nullptr) {
    auto const stage_info = stageController->GetStageInformation();
    if (stage_info == nullptr) return {};
    RECT rect = stage_info->GetStgFrameRect();
    res       = rect.top;
  }
  return res;
}

auto StgControlScript::Func_GetStgFrameWidth() -> double {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();

  double res = 0;
  if (stageController != nullptr) {
    auto const stage_info = stageController->GetStageInformation();
    if (stage_info == nullptr) return {};
    RECT rect = stage_info->GetStgFrameRect();
    res       = rect.right - rect.left;
  }
  return res;
}

auto StgControlScript::Func_GetStgFrameHeight() -> double {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();

  double res = 0;
  if (stageController != nullptr) {
    auto const stage_info = stageController->GetStageInformation();
    if (stage_info == nullptr) return {};
    RECT rect = stage_info->GetStgFrameRect();
    res       = rect.bottom - rect.top;
  }
  return res;
}

auto StgControlScript::Func_GetMainPackageScriptPath() -> std::wstring {
  if (!systemController_) return {};
  StgPackageController* packageController = systemController_->GetPackageController();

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

auto StgControlScript::Func_GetScriptPathList(GetScriptPathListArgs params) -> std::vector<std::wstring> {
  auto& [dir, typeScript] = params;
  std::vector<std::wstring> listRes;
  dir = PathProperty::GetFileDirectory(dir);

  std::vector<std::wstring> listFile = File::GetFilePathList(dir);
  for (int iFile = 0; std::cmp_less(iFile, listFile.size()); iFile++) {
    std::wstring path = listFile[iFile];

    std::wstring ext = PathProperty::GetFileExtension(path);
    if (ScriptInformation::IsExcludeExtension(ext)) continue;

    path = PathProperty::GetUnique(path);
    std::shared_ptr<ScriptInformation> infoScript =
      ScriptInformation::CreateScriptInformation(client_ports(), path, true);
    if (infoScript == nullptr) continue;
    if (typeScript != TYPE_SCRIPT_ALL && typeScript != infoScript->GetType()) continue;

    mapScriptInfo_[path] = infoScript;
    listRes.push_back(path);
  }

  return listRes;
}

auto StgControlScript::Func_GetScriptInfoA1(GetScriptInfoA1Args const& params) -> ScriptValue {
  auto& [path, type]                            = params;
  std::shared_ptr<ScriptInformation> infoScript = nullptr;
  if (mapScriptInfo_.find(path) != mapScriptInfo_.end()) infoScript = mapScriptInfo_[path];
  else {
    infoScript           = ScriptInformation::CreateScriptInformation(client_ports(), path, true);
    mapScriptInfo_[path] = infoScript;
  }
  if (infoScript == nullptr) {
    RaiseError(ErrorUtility::GetFileNotFoundErrorMessage(path));
    return {};
  }

  ScriptValue res;
  switch (type) {
  case INFO_SCRIPT_TYPE       : res = CreateRealValue(infoScript->GetType()); break;
  case INFO_SCRIPT_PATH       : res = CreateStringValue(infoScript->GetScriptPath()); break;
  case INFO_SCRIPT_ID         : res = CreateStringValue(infoScript->GetID()); break;
  case INFO_SCRIPT_TITLE      : res = CreateStringValue(infoScript->GetTitle()); break;
  case INFO_SCRIPT_TEXT       : res = CreateStringValue(infoScript->GetText()); break;
  case INFO_SCRIPT_IMAGE      : res = CreateStringValue(infoScript->GetImagePath()); break;
  case INFO_SCRIPT_REPLAY_NAME: res = CreateStringValue(infoScript->GetReplayName()); break;
  default                     : break;
  }

  return res;
}

auto StgControlScript::Func_ClearInvalidRenderPriority() -> void {
  if (!systemController_) return;
  StgSystemController* systemController = systemController_;
  if (systemController == nullptr) return;
  std::shared_ptr<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
  if (infoSystem == nullptr) return;
  infoSystem->SetInvalidRenderPriority(-1, -1);
}

auto StgControlScript::Func_SetInvalidRenderPriorityA1(SetInvalidRenderPriorityA1Args params) -> void {
  auto& [priMin, priMax] = params;
  if (!systemController_) return;
  StgSystemController* systemController = systemController_;
  if (systemController == nullptr) return;
  std::shared_ptr<StgSystemInformation> infoSystem = systemController->GetSystemInformation();
  if (infoSystem == nullptr) return;

  infoSystem->SetInvalidRenderPriority(priMin, priMax);
}

auto StgControlScript::Func_GetReservedRenderTargetName(int index) -> std::wstring {
  if (!stg_textures()) return {};
  ETextureManager* textureManager = stg_textures();
  std::wstring     name           = textureManager->GetReservedRenderTargetName(index);

  return name;
}

auto StgControlScript::Func_RenderToTextureA1(RenderToTextureA1Args const& params) -> void {
  auto& [name, priMin, priMax, bClear] = params;
  if (!systemController_) return;
  if (!ports_.services.graphics || !ports_.graphics) return;
  if (!stg_textures()) return;
  if (!ports_.graphics->rendering()) return;
  ETextureManager*     textureManager   = stg_textures();
  StgSystemController* systemController = systemController_;
  if (systemController == nullptr) return;

  DirectGraphics*          graphics = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture  = find_texture(name);
  if (texture == nullptr) texture = textureManager->GetTexture(name);
  if (texture == nullptr && textureManager->IsDataExists(name)) {
    texture = stg_make<Texture>();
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

auto StgControlScript::Func_RenderToTextureB1(RenderToTextureB1Args const& params) -> void {
  auto& [name, id, bClear] = params;
  if (!ports_.services.graphics || !ports_.graphics) return;
  if (!stg_textures()) return;
  if (!ports_.graphics->rendering()) return;
  ETextureManager* textureManager = stg_textures();

  auto*                 raw = GetObjectPointer(id);
  DxScriptRenderObject* obj = raw ? raw->RenderPart() : nullptr;
  if (obj == nullptr && !Objects().Sprite(id)) return;

  DirectGraphics*          graphics = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture  = find_texture(name);
  if (texture == nullptr) texture = textureManager->GetTexture(name);

  if (texture == nullptr && textureManager->IsDataExists(name)) {
    texture = stg_make<Texture>();
    if (texture == nullptr) return;
    if (!texture->CreateRenderTarget(name)) return;
  }
  if (texture == nullptr) return;

  graphics->SetRenderTarget(texture);
  graphics->BeginScene(bClear);

  if (obj) obj->Render();
  else Objects().DrawSprite(static_cast<unsigned>(id));

  graphics->EndScene();
  graphics->SetRenderTarget(nullptr);
}

auto StgControlScript::Func_SaveSnapShotA1(std::wstring const& path) -> void {
  if (!systemController_) return;
  if (!ports_.services.graphics || !ports_.graphics) return;
  if (!stg_textures()) return;
  if (!ports_.graphics->rendering()) return;
  ETextureManager*     textureManager   = stg_textures();
  StgSystemController* systemController = systemController_;
  if (systemController == nullptr) return;

  DirectGraphics*          graphics = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture  = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);
  if (texture == nullptr) return;

  graphics->SetRenderTarget(texture);
  graphics->BeginScene(true);
  systemController->RenderScriptObject(0, 100);
  graphics->EndScene();
  graphics->SetRenderTarget(nullptr);

  std::wstring dir = PathProperty::GetFileDirectory(path);
  File         fDir(dir);
  if (!stg_directory(fDir)) return;

  RECT rect = {0, 0, graphics->GetScreenWidth(), graphics->GetScreenHeight()};
  ports_.graphics->save_surface(texture.get(), path, &rect);
}

auto StgControlScript::Func_SaveSnapShotA2(SaveSnapShotA2Args const& params) -> void {
  auto& [path, rcLeft, rcTop, rcRight, rcBottom] = params;
  if (!systemController_) return;
  if (!ports_.services.graphics || !ports_.graphics) return;
  if (!stg_textures()) return;
  if (!ports_.graphics->rendering()) return;
  ETextureManager*     textureManager   = stg_textures();
  StgSystemController* systemController = systemController_;
  if (systemController == nullptr) return;

  DirectGraphics*          graphics = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture  = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);
  if (texture == nullptr) return;

  graphics->SetRenderTarget(texture);
  graphics->BeginScene(true);
  systemController->RenderScriptObject(0, 100);
  graphics->EndScene();
  graphics->SetRenderTarget(nullptr);

  std::wstring dir = PathProperty::GetFileDirectory(path);
  File         fDir(dir);
  if (!stg_directory(fDir)) return;

  RECT rect = {rcLeft, rcTop, rcRight, rcBottom};
  ports_.graphics->save_surface(texture.get(), path, &rect);
}

auto StgControlScript::Func_GetPlayerID() -> std::wstring {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return std::wstring();

  auto const stage_info = stageController->GetStageInformation();
  if (stage_info == nullptr) return {};
  auto const player_info = stage_info->GetPlayerScriptInformation();
  if (player_info == nullptr) return {};
  std::wstring id = player_info->GetID();
  return id;
}

auto StgControlScript::Func_GetPlayerReplayName() -> std::wstring {
  if (!systemController_) return {};
  StgStageController* stageController = systemController_->GetStageController();
  if (stageController == nullptr) return std::wstring();

  auto const stage_info = stageController->GetStageInformation();
  if (stage_info == nullptr) return {};
  auto const player_info = stage_info->GetPlayerScriptInformation();
  if (player_info == nullptr) return {};
  std::wstring replayName = player_info->GetReplayName();
  return replayName;
}

auto StgControlScript::Func_SetPauseScriptPath(std::wstring path) -> void {
  if (!systemController_) return;
  std::shared_ptr<StgSystemInformation> info = systemController_->GetSystemInformation();

  info->SetPauseScriptPath(std::move(path));
}

auto StgControlScript::Func_SetEndSceneScriptPath(std::wstring path) -> void {
  if (!systemController_) return;
  std::shared_ptr<StgSystemInformation> info = systemController_->GetSystemInformation();

  info->SetEndSceneScriptPath(std::move(path));
}

auto StgControlScript::Func_SetReplaySaveSceneScriptPath(std::wstring path) -> void {
  if (!systemController_) return;
  std::shared_ptr<StgSystemInformation> info = systemController_->GetSystemInformation();

  info->SetReplaySaveSceneScriptPath(std::move(path));
}

auto StgControlScript::Func_GetLoadFreePlayerScriptList() -> double {
  if (!systemController_) return {};
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return {};

  infoControlScript->LoadFreePlayerList();
  std::vector<std::shared_ptr<ScriptInformation>> listFreePlayer = infoControlScript->GetFreePlayerList();
  int                                             res            = static_cast<int>(listFreePlayer.size());
  return res;
}

auto StgControlScript::Func_GetFreePlayerScriptCount() -> double {
  if (!systemController_) return {};
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return {};
  std::vector<std::shared_ptr<ScriptInformation>> listFreePlayer = infoControlScript->GetFreePlayerList();

  int res = static_cast<int>(listFreePlayer.size());
  return res;
}

auto StgControlScript::Func_GetFreePlayerScriptInfo(GetFreePlayerScriptInfoArgs params) -> ScriptValue {
  auto& [index, type] = params;
  if (!systemController_) return {};
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return {};
  std::vector<std::shared_ptr<ScriptInformation>> listFreePlayer = infoControlScript->GetFreePlayerList();

  if (index < 0 || std::cmp_greater_equal(index, listFreePlayer.size())) {
    RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
    return {};
  }

  auto const& infoPlayer = listFreePlayer[index];
  if (infoPlayer == nullptr) return {};
  ScriptValue res;
  switch (type) {
  case INFO_SCRIPT_PATH       : res = CreateStringValue(infoPlayer->GetScriptPath()); break;
  case INFO_SCRIPT_ID         : res = CreateStringValue(infoPlayer->GetID()); break;
  case INFO_SCRIPT_TITLE      : res = CreateStringValue(infoPlayer->GetTitle()); break;
  case INFO_SCRIPT_TEXT       : res = CreateStringValue(infoPlayer->GetText()); break;
  case INFO_SCRIPT_IMAGE      : res = CreateStringValue(infoPlayer->GetImagePath()); break;
  case INFO_SCRIPT_REPLAY_NAME: res = CreateStringValue(infoPlayer->GetReplayName()); break;
  default                     : break;
  }
  return res;
}

auto StgControlScript::Func_LoadReplayList() -> void {
  if (!systemController_) return;
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return;
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return;

  auto const main_info = infoSystem->GetMainScriptInformation();
  if (main_info == nullptr) return;
  std::wstring pathMainScript = main_info->GetScriptPath();
  infoControlScript->LoadReplayInformation(pathMainScript);
}

auto StgControlScript::Func_GetValidReplayIndices() -> std::vector<double> {
  if (!systemController_) return {};
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return {};
  ReplayInformationManager* replayInfoManager = infoControlScript->GetReplayInformationManager();
  if (replayInfoManager == nullptr) return {};

  std::vector<int> listValidIndices = replayInfoManager->GetIndexList();
  auto             list             = listValidIndices | std::ranges::to<std::vector<double>>();
  return list;
}

auto StgControlScript::Func_IsValidReplayIndex(int index) -> bool {
  if (!systemController_) return {};
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return {};
  ReplayInformationManager* replayInfoManager = infoControlScript->GetReplayInformationManager();
  if (replayInfoManager == nullptr) return {};

  bool res = replayInfoManager->GetInformation(index) != nullptr;
  return res;
}

auto StgControlScript::Func_GetReplayInfo(GetReplayInfoArgs params) -> ScriptValue {
  auto& [index, type] = params;
  if (!systemController_) return {};
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return {};
  ReplayInformationManager* replayInfoManager = infoControlScript->GetReplayInformationManager();
  if (replayInfoManager == nullptr) return {};
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return {};

  std::shared_ptr<ReplayInformation> replayInfo;
  if (index == ReplayInformation::INDEX_ACTIVE) replayInfo = infoSystem->GetActiveReplayInformation();
  else replayInfo = replayInfoManager->GetInformation(index);

  if (replayInfo == nullptr) {
    RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
    return {};
  }

  ScriptValue res;
  switch (type) {
  case REPLAY_FILE_PATH       : res = CreateStringValue(replayInfo->GetPath()); break;
  case REPLAY_DATE_TIME       : res = CreateStringValue(replayInfo->GetDateAsString()); break;
  case REPLAY_USER_NAME       : res = CreateStringValue(stg_username(*replayInfo)); break;
  case REPLAY_TOTAL_SCORE     : res = CreateRealValue(static_cast<double>(replayInfo->GetTotalScore())); break;
  case REPLAY_FPS_AVERAGE     : res = CreateRealValue(replayInfo->GetAverageFps()); break;
  case REPLAY_PLAYER_NAME     : res = CreateStringValue(replayInfo->GetPlayerScriptReplayName()); break;
  case REPLAY_STAGE_INDEX_LIST: {
    std::vector<int>    listStageI = replayInfo->GetStageIndexList();
    std::vector<double> listStageD;
    for (int iStage = 0; std::cmp_less(iStage, listStageI.size()); iStage++) {
      double stage = listStageI[iStage];
      listStageD.push_back(stage);
    }
    res = CreateRealArrayValue(listStageD);
    break;
  }
  case REPLAY_STAGE_START_SCORE_LIST: {
    std::vector<int>    listStage = replayInfo->GetStageIndexList();
    std::vector<double> listScoreD;
    for (int iStage = 0; std::cmp_less(iStage, listStage.size()); iStage++) {
      int                                           stage = listStage[iStage];
      std::shared_ptr<ReplayInformation::StageData> data  = replayInfo->GetStageData(stage);

      double score = static_cast<double>(data->GetStartScore());
      listScoreD.push_back(score);
    }
    res = CreateRealArrayValue(listScoreD);
    break;
  }
  case REPLAY_STAGE_LAST_SCORE_LIST: {
    std::vector<int>    listStage = replayInfo->GetStageIndexList();
    std::vector<double> listScoreD;
    for (int iStage = 0; std::cmp_less(iStage, listStage.size()); iStage++) {
      int                                           stage = listStage[iStage];
      std::shared_ptr<ReplayInformation::StageData> data  = replayInfo->GetStageData(stage);

      double score = static_cast<double>(data->GetLastScore());
      listScoreD.push_back(score);
    }
    res = CreateRealArrayValue(listScoreD);
    break;
  }
  case REPLAY_COMMENT: res = CreateStringValue(replayInfo->GetComment()); break;
  default            : break;
  }
  return res;
}

auto StgControlScript::Func_SetReplayInfo(SetReplayInfoArgs params) -> void {
  auto& [type, data] = params;
  if (!systemController_) return;
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return;
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return;
  std::shared_ptr<ReplayInformation> replayInfo = infoSystem->GetActiveReplayInformation();
  if (replayInfo == nullptr) return RaiseError(L"save target replay not found");

  switch (type) {
  case REPLAY_COMMENT: replayInfo->SetComment(data.as_string()); break;
  default            : break;
  }
}

auto StgControlScript::Func_GetReplayUserData(GetReplayUserDataArgs const& params) -> ScriptValue {
  auto& [index, field] = params;
  if (!systemController_) return {};
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return {};
  ReplayInformationManager* replayInfoManager = infoControlScript->GetReplayInformationManager();
  if (replayInfoManager == nullptr) return {};
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return {};

  std::string key = to_mbcs(field);

  std::shared_ptr<ReplayInformation> replayInfo;
  if (index == ReplayInformation::INDEX_ACTIVE) replayInfo = infoSystem->GetActiveReplayInformation();
  else replayInfo = replayInfoManager->GetInformation(index);

  if (replayInfo == nullptr) {
    RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
    return {};
  }

  ScriptValue res = replayInfo->GetUserData(key);
  return res;
}

auto StgControlScript::Func_SetReplayUserData(SetReplayUserDataArgs const& params) -> void {
  auto& [key_arg, data] = params;
  if (!systemController_) return;
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return;
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return;
  std::shared_ptr<ReplayInformation> replayInfo = infoSystem->GetActiveReplayInformation();
  if (replayInfo == nullptr) return RaiseError(L"save target replay not found");

  std::string key = to_mbcs(key_arg);
  auto const& val = data;
  replayInfo->SetUserData(key, val);
}

auto StgControlScript::Func_IsReplayUserDataExists(IsReplayUserDataExistsArgs const& params) -> bool {
  auto& [index, field] = params;
  if (!systemController_) return {};
  StgControlScriptInformation* infoControlScript = systemController_->GetControlScriptInformation();
  if (infoControlScript == nullptr) return {};
  ReplayInformationManager* replayInfoManager = infoControlScript->GetReplayInformationManager();
  if (replayInfoManager == nullptr) return {};
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return {};

  std::string key = to_mbcs(field);

  std::shared_ptr<ReplayInformation> replayInfo;
  if (index == ReplayInformation::INDEX_ACTIVE) replayInfo = infoSystem->GetActiveReplayInformation();
  else replayInfo = replayInfoManager->GetInformation(index);

  if (replayInfo == nullptr) {
    RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX));
    return {};
  }

  bool res = replayInfo->IsUserDataExists(key);
  return res;
}

auto StgControlScript::Func_SaveReplay(SaveReplayArgs const& params) -> bool {
  auto& [index, userName] = params;
  if (!systemController_) return {};
  std::shared_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
  if (infoSystem == nullptr) return {};
  std::shared_ptr<ScriptInformation> infoMain = infoSystem->GetMainScriptInformation();
  if (infoMain == nullptr) return false;

  std::shared_ptr<ReplayInformation> replayInfoActive = infoSystem->GetActiveReplayInformation();
  if (replayInfoActive == nullptr) {
    RaiseError(L"replay information not found");
    return {};
  }

  if (index <= 0) {
    RaiseError(L"replay index error");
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
}  // namespace engine::stg::game
