module dnc.engine.stg.game;
import std;

namespace engine::stg::game {
static constexpr int half(int extent) noexcept { return extent / 2; }

StgStageController::StgStageController(StgSystemController* systemController) {
  systemController_ = systemController;
  if (systemController_) infoSystem_ = systemController_->GetSystemInformation();
}

StgStageController::~StgStageController() {
  intersectionManager_ = nullptr;
  itemManager_         = nullptr;
  shotManager_         = nullptr;
  enemyManager_        = nullptr;
  objectManagerMain_   = nullptr;
  scriptManager_       = nullptr;
}

void StgStageController::Initialize(std::shared_ptr<StgStageStartData> const& startData) {
  if (!startData || !systemController_ || !infoSystem_ || !startData->GetStageInformation()) return;
  context().perform(Action::reset_fpu);
  EDirectInput* input = &context();
  input->ClearKeyState();
  DirectGraphics* graphics = &context();
  auto*           camera3D = &graphics->projection();
  camera3D->reset();
  camera3D->set_projection(384, 448, 10, 2000);

  context().reset_plane();
  std::shared_ptr<StgStageInformation>          infoStage       = startData->GetStageInformation();
  std::shared_ptr<ReplayInformation::StageData> replayStageData = startData->GetStageReplayData();
  std::shared_ptr<StgStageInformation>          prevStageData   = startData->GetPrevStageInformation();
  std::shared_ptr<StgPlayerInformation>         prevPlayerInfo  = startData->GetPrevPlayerInformation();
  infoStage_                                                    = std::move(infoStage);
  infoStage_->SetReplay(replayStageData != nullptr);
  static_assert(
    engine::stg::replay_keys
    == std::array<int, 11>{
      EDirectInput::KEY_LEFT,
      EDirectInput::KEY_RIGHT,
      EDirectInput::KEY_UP,
      EDirectInput::KEY_DOWN,
      EDirectInput::KEY_SHOT,
      EDirectInput::KEY_BOMB,
      EDirectInput::KEY_SLOWMOVE,
      EDirectInput::KEY_USER1,
      EDirectInput::KEY_USER2,
      EDirectInput::KEY_OK,
      EDirectInput::KEY_CANCEL
    }
  );
  keyReplayManager_ = std::make_unique<KeyReplayManager>(&context());
  engine::stg::configure_keys(*keyReplayManager_, infoStage_->IsReplay(), infoSystem_->GetReplayTargetKeyList());
  if (replayStageData == nullptr) replayStageData = std::make_unique<ReplayInformation::StageData>();
  infoStage_->SetReplayData(replayStageData);
  infoSlow_ = std::make_unique<PseudoSlowInformation>();

  if (auto& slow = context().slow; slow) (*slow)(true, infoSlow_);
  if (prevStageData != nullptr) infoStage_->inherit(*prevStageData);
  if (!engine::stg::prepare_replay(
        *infoStage_, *replayStageData, *keyReplayManager_, systemController_->liveStageSeed, [&] {
    std::shared_ptr<ScriptInformation> infoParent =
      systemController_->GetSystemInformation()->GetMainScriptInformation();
    std::shared_ptr<ScriptInformation> infoMain           = infoStage_->GetMainScriptInformation();
    std::wstring                       pathParentScript   = infoParent->GetScriptPath();
    std::wstring                       pathMainScript     = infoMain->GetScriptPath();
    std::wstring                       filenameMainScript = PathProperty::GetFileName(pathMainScript);
    std::wstring pathMainScriptRelative = PathProperty::GetRelativeDirectory(pathParentScript, pathMainScript);
    replayStageData->SetMainScriptID(infoMain->GetID());
    replayStageData->SetMainScriptName(filenameMainScript);
    replayStageData->SetMainScriptRelativePath(pathMainScriptRelative);
  }, [&](engine::stg::PlayerStats stats) {
    prevPlayerInfo                                          = std::make_unique<StgPlayerInformation>();
    static_cast<engine::stg::PlayerStats&>(*prevPlayerInfo) = stats;
  }
      ))
    return infoSystem_->SetError(L"invalid replay key record");
  objectManagerMain_                      = std::make_unique<StgStageScriptObjectManager>(this);
  scriptManager_                          = std::make_unique<StgStageScriptManager>(this);
  enemyManager_                           = std::make_unique<StgEnemyManager>(this);
  shotManager_                            = std::make_unique<StgShotManager>(this);
  itemManager_                            = std::make_unique<StgItemManager>(this);
  intersectionManager_                    = std::make_unique<StgIntersectionManager>();
  pauseManager_                           = std::make_unique<StgPauseScene>(systemController_);
  StgPackageController* packageController = systemController_->GetPackageController();
  if (packageController != nullptr) {
    auto                           packageScriptManager = packageController->GetScriptManager();
    std::shared_ptr<ScriptManager> stageScriptManager   = scriptManager_;
    ScriptManager::AddRelativeScriptManagerMutual(packageScriptManager, stageScriptManager);
  }
  std::shared_ptr<StgStageScriptObjectManager> objectManager = scriptManager_->GetObjectManager();
  std::shared_ptr<ScriptInformation>           infoMain      = infoStage_->GetMainScriptInformation();
  if (!infoMain) {
    infoSystem_->SetError(L"missing main script");
    return;
  }
  std::wstring dirInfo = PathProperty::GetFileDirectory(infoMain->GetScriptPath());
  ELogger::WriteTop(
    std::format(L"Main script: [{}]", PathProperty::ReduceModuleDirectory(infoMain->GetScriptPath()).c_str())
  );
  std::wstring pathSystemScript = infoMain->GetSystemPath();
  if (pathSystemScript == ScriptInformation::DEFAULT)
    pathSystemScript = EPathProperty::GetStgDefaultScriptDirectory() + L"Default_System.txt";
  if (pathSystemScript.size() > 0) {
    pathSystemScript = EPathProperty::ExtendRelativeToFull(dirInfo, pathSystemScript);
    ELogger::WriteTop(
      std::format(L"System script: [{}]", PathProperty::ReduceModuleDirectory(pathSystemScript).c_str())
    );
    if (!engine::stg::launch(scriptManager_, {pathSystemScript, StgStageScript::TYPE_SYSTEM})) return;
  }
  std::shared_ptr<StgPlayerObject>   objPlayer  = nullptr;
  std::shared_ptr<ScriptInformation> infoPlayer = infoStage_->GetPlayerScriptInformation();
  if (infoPlayer == nullptr) return infoSystem_->SetError(L"player not found");
  std::wstring pathPlayerScript = infoPlayer->GetScriptPath();
  if (pathPlayerScript.size() > 0) {
    ELogger::WriteTop(
      std::format(L"Player script: [{}]", PathProperty::ReduceModuleDirectory(pathPlayerScript).c_str())
    );
    int idPlayer = objectManager->CreatePlayerObject();
    objPlayer    = as_stg_shared<StgPlayerObject>(GetMainRenderObject(idPlayer));
    if (
      objPlayer == nullptr
      || !engine::stg::launch(scriptManager_, {pathPlayerScript, StgStageScript::TYPE_PLAYER}, [&](auto id) {
      stage_SetupReplayTargetCommonDataArea(id);
      auto base = scriptManager_->GetScript(id);
      if (base == nullptr || base->GetScriptType() != StgStageScript::TYPE_PLAYER) return false;
      auto* script = static_cast<StgStagePlayerScript*>(base.get());
      objPlayer->SetScript(script);
      scriptManager_->SetPlayerScriptID(id);
      return true;
    })
    )
      return;
    if (prevPlayerInfo != nullptr) objPlayer->SetPlayerInformation(prevPlayerInfo);
  }
  if (objPlayer != nullptr) infoStage_->SetPlayerObjectInformation(objPlayer->GetPlayerInformation());
  auto main = engine::stg::stage_script(
    {engine::stg::ScriptType(infoMain->GetType()),
     infoMain->GetScriptPath(),
     EPathProperty::GetSystemResourceDirectory()}
  );
  if (!main.path.empty() && !engine::stg::launch(scriptManager_, {main.path, StgStageScript::TYPE_STAGE}, [&](auto id) {
    if (main.load_common) stage_SetupReplayTargetCommonDataArea(id);
    return true;
  }))
    return;
  std::wstring pathBack = infoMain->GetBackgroundPath();
  if (pathBack == ScriptInformation::DEFAULT) pathBack = L"";
  if (pathBack.size() > 0) {
    pathBack = EPathProperty::ExtendRelativeToFull(dirInfo, pathBack);
    ELogger::WriteTop(std::format(L"Background script: [{}]", PathProperty::ReduceModuleDirectory(pathBack).c_str()));
    if (!engine::stg::launch(scriptManager_, {pathBack, StgStageScript::TYPE_STAGE})) return;
  }
  std::wstring pathBGM = infoMain->GetBgmPath();
  if (pathBGM == ScriptInformation::DEFAULT) pathBGM = L"";
  if (pathBGM.size() > 0) {
    pathBGM = EPathProperty::ExtendRelativeToFull(dirInfo, pathBGM);
    ELogger::WriteTop(std::format(L"BGM: [{}]", PathProperty::ReduceModuleDirectory(pathBGM).c_str()));
    std::shared_ptr<SoundPlayer> player = context().GetPlayer(pathBGM);
    if (player != nullptr) {
      player->SetSoundDivision(0);
      SoundPlayer::PlayStyle style;
      style.SetLoopEnable(true);
      player->Play(style);
    }
  }
  if (!infoStage_->IsReplay()) {
    objPlayer = GetPlayerObject();
    if (objPlayer != nullptr) {
      replayStageData->SetPlayerLife(objPlayer->GetLife());
      replayStageData->SetPlayerBombCount(objPlayer->GetSpell());
      replayStageData->SetPlayerPower(objPlayer->GetPower());
      replayStageData->SetPlayerRebirthFrame(objPlayer->GetRebirthFrame());
    }
    pathPlayerScript                  = infoPlayer->GetScriptPath();
    std::wstring filenamePlayerScript = PathProperty::GetFileName(pathPlayerScript);
    replayStageData->SetPlayerScriptFileName(filenamePlayerScript);
    replayStageData->SetPlayerScriptID(infoPlayer->GetID());
    replayStageData->SetPlayerScriptReplayName(infoPlayer->GetReplayName());
  }
  infoStage_->SetStageStartTime(static_cast<int>(context().ticks()));
}

void StgStageController::CloseScene() {
  if (auto& slow = context().slow; slow) (*slow)(false, infoSlow_);
  if (!infoStage_->IsReplay()) {
    std::shared_ptr<RecordBuffer> recKey = std::make_unique<RecordBuffer>();
    keyReplayManager_->WriteRecord(*recKey);
    std::shared_ptr<ReplayInformation::StageData> replayStageData = infoStage_->GetReplayData();
    replayStageData->SetReplayKeyRecord(recKey);
    infoStage_->close(*replayStageData, static_cast<int>(context().ticks()));
  }
}

void StgStageController::stage_SetupReplayTargetCommonDataArea(std::int64_t idScript) {
  auto base = scriptManager_->GetScript(idScript);
  if (base == nullptr) return;
  auto* script = static_cast<StgStageScript*>(base.get());
  value res    = script->RequestEvent(StgStageScript::EV_REQUEST_REPLAY_TARGET_COMMON_AREA);
  auto  areas  = engine::stg::requested_areas(res);
  if (areas.empty()) return;
  auto record = infoStage_->GetReplayData();
  auto common = systemController_->GetCommonDataManager();
  if (record != nullptr && common != nullptr)
    engine::stg::synchronize_areas(*common, *record, infoStage_->IsReplay(), areas);
}

void StgStageController::Work() {
  using P                         = engine::stg::Phase;
  auto*                   input   = &context();
  bool                    package = infoSystem_->IsPackageMode();
  engine::stg::FrameInput keys{
    package,
    !package && !input->IsTargetKeyCode(DIK_BACK) && input->GetKeyState(DIK_BACK) == KEY_PUSH,
    input->GetVirtualKeyState(EDirectInput::KEY_PAUSE) == KEY_PUSH
  };
  auto phase = [](int n) {
    if (context().phase) (*context().phase)(n);
  };
  infoStage_->work(keys, [&](P op) {
    switch (op) {
    case P::retry: infoSystem_->SetRetry(); break;
    case P::observe:
      if (context().trace) {
        context().trace->mark(Trace::stage, infoStage_->GetStageIndex(), infoStage_->GetCurrentFrame());
        context().trace->mark(Trace::pause, infoStage_->IsPause());
      }
      break;
    case P::pause     : pauseManager_->Start(); break;
    case P::resume    : pauseManager_->Finish(); break;
    case P::pause_work: pauseManager_->Work(); break;
    case P::keys:
      keyReplayManager_->Update();
      if (context().trace)
        for (int key = EDirectInput::KEY_LEFT; key <= EDirectInput::KEY_USER2; ++key)
          context().trace->mark(Trace::replay, key, input->GetVirtualKeyState(key));
      break;
    case P::system: scriptManager_->Work(StgStageScript::TYPE_SYSTEM); break;
    case P::stage : scriptManager_->Work(StgStageScript::TYPE_STAGE); break;
    case P::shot  : scriptManager_->Work(StgStageScript::TYPE_SHOT); break;
    case P::item  : scriptManager_->Work(StgStageScript::TYPE_ITEM); break;
    case P::move_player:
      if (auto player = GetPlayerObject(); player != nullptr) player->Move();
      break;
    case P::player: scriptManager_->Work(StgStageScript::TYPE_PLAYER); break;
    case P::objects:
      phase(1);
      objectManagerMain_->WorkObject();
      break;
    case P::enemies: enemyManager_->Work(); break;
    case P::shots  : shotManager_->Work(); break;
    case P::items  : itemManager_->Work(); break;
    case P::enemy_hits:
      phase(2);
      enemyManager_->RegistIntersectionTarget();
      break;
    case P::shot_hits  : shotManager_->RegistIntersectionTarget(); break;
    case P::collisions : intersectionManager_->Work(); break;
    case P::finish_hits: phase(0); break;
    case P::sample     : infoStage_->GetReplayData()->AddFramePerSecond(context().GetCurrentFps()); break;
    default            : break;
    }
  });
}

void StgStageController::Render() {
  infoStage_->render([&](engine::stg::Phase op) {
    if (op == engine::stg::Phase::render) objectManagerMain_->RenderObject();
    else pauseManager_->Render();
  });
}

void StgStageController::RenderToTransitionTexture() {
  if (!context().rendering()) return;
  DirectGraphics*          graphics       = &context();
  TextureManager*          textureManager = &context();
  std::shared_ptr<Texture> texture        = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);

  graphics->SetRenderTarget(texture);
  graphics->BeginScene(true);
  systemController_->RenderScriptObject();
  graphics->EndScene();
  graphics->SetRenderTarget(nullptr);
}

std::shared_ptr<DxScriptObjectBase> StgStageController::GetMainRenderObject(int idObject) {
  return objectManagerMain_->GetObject(idObject);
}

std::shared_ptr<StgPlayerObject> StgStageController::GetPlayerObject() {
  int idPlayer = objectManagerMain_->GetPlayerObjectID();
  if (idPlayer == DxScript::ID_INVALID) return nullptr;
  return as_stg_shared<StgPlayerObject>(GetMainRenderObject(idPlayer));
}

StgStageInformation::StgStageInformation(): StageInformation(context().client) {
  SetStgFrameRect(GetStgFrameRect());
  rand_->Initialize(context().ticks(true));
}

void StgStageInformation::SetStgFrameRect(RECT value, bool reset) {
  rect = {value.left, value.top, value.right, value.bottom};
  if (!reset) return;
  context().focus = math::Vec2{number<float>(rect.half_width()), number<float>(rect.half_height())};
  context().reset_plane();
}

int PseudoSlowInformation::GetFps() { return slow_.fps(); }

bool PseudoSlowInformation::IsValidFrame(int target) { return slow_.valid(target); }

void PseudoSlowInformation::Next() { slow_.next(); }

void PseudoSlowInformation::AddSlow(int fps, int owner, int target) {
  if (owner != OWNER_PLAYER && owner != OWNER_ENEMY) return;
  slow_.add(fps, engine::stg::SlowOwner(owner), target);
}

void PseudoSlowInformation::RemoveSlow(int owner, int target) {
  if (owner != OWNER_PLAYER && owner != OWNER_ENEMY) return;
  slow_.remove(engine::stg::SlowOwner(owner), target);
}

void StgPackageController::Initialize() {
  initialize(StgPackageScript::TYPE_PACKAGE_MAIN, [](auto const& path) {
    ELogger::WriteTop(std::format(L"Package script: [{}]", PathProperty::ReduceModuleDirectory(path).c_str()));
  }, [] { return std::bit_cast<int>(context().ticks()); });
}

void StgPackageController::RenderToTransitionTexture() {
  auto manager = GetScriptManager();
  if (!manager) return;
  DirectGraphics*          graphics       = &context();
  TextureManager*          textureManager = &context();
  std::shared_ptr<Texture> texture        = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);
  graphics->SetRenderTarget(texture);
  graphics->BeginScene(true);
  manager->Render();
  graphics->EndScene();
  graphics->SetRenderTarget(nullptr);
}

namespace {
using Extension = engine::stg::Extension;
using Choice    = engine::stg::Choice;
static_assert(
  int(Choice::cancel) == StgControlScript::RESULT_CANCEL && int(Choice::save) == StgControlScript::RESULT_SAVE_REPLAY
);
static_assert(StgUserExtendScene::pause_enter == StgStageScript::EV_PAUSE_ENTER);
static_assert(StgUserExtendScene::pause_leave == StgStageScript::EV_PAUSE_LEAVE);
}  // namespace

void StgUserExtendScene::Work() {
  tick([] {
    if (auto* input = &context()) input->ResetInputState();
  });
}

StgUserExtendSceneScriptManager::StgUserExtendSceneScriptManager(StgSystemController* controller) {
  systemController_ = controller;
  make.emplace([this](int type) { return create_script(type); });
  objectManager_ = std::make_unique<DxScriptObjectManager>(&context());
  watch(*objectManager_);
}

StgUserExtendSceneScriptManager::~StgUserExtendSceneScriptManager() { group_.stop_loading(); }

void StgUserExtendSceneScriptManager::Work() {
  if (!IsError()) StgControlScriptManager::run_all();
  if (IsError()) return systemController_->GetSystemInformation()->SetError(LoadError());
  objectManager_->WorkObject();
}

void StgUserExtendSceneScriptManager::Render() { objectManager_->RenderObject(); }

std::shared_ptr<ManagedScript> StgUserExtendSceneScriptManager::create_script(int type) {
  std::shared_ptr<ManagedScript> res;
  switch (type) {
  case StgUserExtendSceneScript::TYPE_PAUSE_SCENE:
    res = std::make_unique<StgPauseSceneScript>(systemController_);
    break;
  case StgUserExtendSceneScript::TYPE_END_SCENE: res = std::make_unique<StgEndSceneScript>(systemController_); break;
  case StgUserExtendSceneScript::TYPE_REPLAY_SCENE:
    res = std::make_unique<StgReplaySaveScript>(systemController_);
    break;
  default: break;
  }
  if (res != nullptr) {
    res->SetObjectManager(objectManager_);
    res->SetScriptManager(this);
  }
  return res;
}

void StgUserExtendSceneScriptManager::CallScriptFinalizeAll() {
  auto report = [&](auto const& error) { systemController_->GetSystemInformation()->SetError(error); };
  engine::stg::finalize_scripts(group_.running(), report);
}

value StgUserExtendSceneScriptManager::GetResultValue() { return engine::stg::first_result(group_.running()); }

bool StgUserExtendSceneScriptManager::IsRealValue(value val) {
  auto const& scripts = group_.running();
  return !scripts.empty() && scripts.front() != nullptr && scripts.front()->IsRealValue(val);
}

StgUserExtendSceneScript::StgUserExtendSceneScript(StgSystemController* systemController):
  StgControlScript(systemController) {
  auto* stageController = systemController_ ? systemController_->GetStageController() : nullptr;
  auto* scriptManager   = stageController ? stageController->GetScriptManagerP() : nullptr;
  if (scriptManager) mainThreadID_ = scriptManager->GetMainThreadID();
}

StgPauseScene::StgPauseScene(StgSystemController* controller): StgUserExtendScene(controller, Extension::pause) {}

StgPauseSceneScript::StgPauseSceneScript(StgSystemController* controller): StgUserExtendSceneScript(controller) {
  typeScript_ = TYPE_PAUSE_SCENE;
  register_pause_marker(*this);
}

StgEndScene::StgEndScene(StgSystemController* controller): StgUserExtendScene(controller, Extension::end) {}

StgEndSceneScript::StgEndSceneScript(StgSystemController* controller): StgUserExtendSceneScript(controller) {
  typeScript_ = TYPE_END_SCENE;
  register_end_marker(*this);
}

StgReplaySaveScene::StgReplaySaveScene(StgSystemController* controller):
  StgUserExtendScene(controller, Extension::save) {}

StgReplaySaveScript::StgReplaySaveScript(StgSystemController* controller): StgUserExtendSceneScript(controller) {
  typeScript_ = TYPE_REPLAY_SCENE;
  register_save_marker(*this);
}

namespace flow = engine::stg;

void StgSystemController::Start(
  std::shared_ptr<ScriptInformation>        infoPlayer,
  std::shared_ptr<ReplayInformation> const& infoReplay
) {
  DirectGraphics* graphics = &context();
  auto*           camera3D = &graphics->projection();

  camera3D->set_projection(384, 448, 10, 2000);
  context().reset_plane();
  if (scriptEngineCache_) scriptEngineCache_->Clear();
  EDirectInput* input = &context();
  input->ResetVirtualKeyMap();
  launch_scene(std::move(infoPlayer), infoReplay, [](auto const& path) { context().AddArchiveFile(path); });
}

void StgSystemController::Work() {
  if (!infoSystem_) return;
  if (!infoSystem_->IsError()) control([](auto& player) { return player.GetState() == StgPlayerObject::STATE_END; });
  if (auto& fetch = context().error; fetch)
    if (auto error = (*fetch)(); !error.empty()) {
      Logger::WriteError(error);
      infoSystem_->SetError(error);
    }
  using Op = flow::SystemStep;
  infoSystem_->finish_work([&](Op op) {
    switch (op) {
    case Op::clear_sound: context().perform(Action::clear_sounds); break;
    case Op::retry      : {
      context().perform(Action::clear_shaders);
      if (!infoSystem_->IsPackageMode()) return DoRetry();
      retry();
      break;
    }
    case Op::reset     : context().perform(Action::reset_archives); break;
    case Op::show_error: {
      auto error = infoSystem_->GetErrorMessage();
      if (context().dialog) (*context().dialog)(error);
      else Logger::WriteError(error);
      break;
    }
    case Op::stop:
      context().SetFastModeKey(DIK_LCONTROL);
      DoEnd();
      break;
    default: break;
    }
  });
}

void StgSystemController::Render() {
  if (!infoSystem_ || infoSystem_->IsError()) return;
  render_scenes([&] { RenderScriptObject(); });
  if (auto& fetch = context().error; fetch)
    if (auto error = (*fetch)(); !error.empty()) {
      DirectGraphics* graphics = &context();
      auto*           camera2D = &graphics->plane();
      camera2D->bEnable_       = false;
      context().reset_plane();
      Logger::WriteError(error);
      infoSystem_->SetError(error);
    }
}

void StgSystemController::RenderScriptObject() {
  bool stage = infoSystem_->scene == flow::Scene::stage && stageController_ != nullptr;
  if (stage && stageController_->GetStageInformation()->IsPause() && !infoSystem_->IsPackageMode())
    return stageController_->GetPauseManager()->Render();
  int capacity = 0;
  if (stage) capacity = std::max(0, int(stageController_->GetMainObjectManager()->GetRenderBucketCapacity()) - 1);
  if (infoSystem_->IsPackageMode())
    capacity = std::max(capacity, int(packageController_->GetMainObjectManager()->GetRenderBucketCapacity()) - 1);
  infoSystem_->ranges(capacity, [&](flow::PriorityRange r) { RenderScriptObject(r.first, r.last); });
}

void StgSystemController::RenderScriptObject(int priMin, int priMax) {
  std::shared_ptr<StgStageScriptObjectManager> objectManagerStage   = nullptr;
  std::shared_ptr<DxScriptObjectManager>       objectManagerPackage = nullptr;
  int                                          scene                = infoSystem_->GetScene();
  bool                                         bPause               = false;
  if (scene == StgSystemInformation::SCENE_STG) {
    std::shared_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();
    bPause                                         = infoStage->IsPause();
  }
  bool bValidStage = (scene == StgSystemInformation::SCENE_STG || !infoSystem_->IsPackageMode())
                  && stageController_ != nullptr
                  && !bPause;
  if (bValidStage) {
    objectManagerStage = stageController_->GetMainObjectManager();
    objectManagerStage->PrepareRenderObject();
  }
  if (infoSystem_->IsPackageMode()) {
    objectManagerPackage = packageController_->GetMainObjectManager();
    objectManagerPackage->PrepareRenderObject();
  }
  DirectGraphics*                      graphics    = &context();
  auto*                                camera3D    = &graphics->projection();
  auto*                                camera2D    = &graphics->plane();
  double                               focusRatioX = camera2D->ratioX_;
  double                               focusRatioY = camera2D->ratioY_;
  double                               focusAngleZ = camera2D->angleZ_;
  auto                                 orgFocusPos = camera2D->pos_;
  auto                                 focusPos    = orgFocusPos;
  std::shared_ptr<StgStageInformation> stageInfo   = nullptr;
  if (bValidStage) {
    stageInfo       = stageController_->GetStageInformation();
    RECT rcStgFrame = stageInfo->GetStgFrameRect();
    context().focus = math::Vec2{
      static_cast<float>(half(rcStgFrame.right - rcStgFrame.left)),
      static_cast<float>(half(rcStgFrame.bottom - rcStgFrame.top))
    };
    orgFocusPos = camera2D->pos_;
    focusPos    = orgFocusPos;
  } else {
    stageInfo = std::make_unique<StgStageInformation>();
    RECT rect;
    rect        = {};
    rect.right  = graphics->GetScreenWidth();
    rect.bottom = graphics->GetScreenHeight();
    stageInfo->SetStgFrameRect(rect);
    if (scene != StgSystemInformation::SCENE_STG) {
      orgFocusPos = camera2D->pos_;
      focusPos    = orgFocusPos;
    }
  }
  RECT              rcStgFrame    = stageInfo->GetStgFrameRect();
  int               stgWidth      = rcStgFrame.right - rcStgFrame.left;
  int               stgHeight     = rcStgFrame.bottom - rcStgFrame.top;
  POINT             stgCenter     = {rcStgFrame.left + stgWidth / 2, rcStgFrame.top + stgHeight / 2};
  int               invalidPriMin = infoSystem_->GetInvalidRenderPriorityMin();
  std::vector<bool> listShotValidPriority;
  std::vector<bool> listItemValidPriority;
  if (bValidStage) {
    listShotValidPriority = stageController_->GetShotManager()->GetValidRenderPriorityList();
    listItemValidPriority = stageController_->GetItemManager()->GetValidRenderPriorityList();
  }
  focusPos.x         -= static_cast<float>(half(stgWidth));
  focusPos.y         -= static_cast<float>(half(stgHeight));
  bool     bFogEnable = false;
  D3DCOLOR fogColor   = 0xffffffffu;
  float    fogStart   = 0;
  float    fogEnd     = 0;
  if (objectManagerStage != nullptr) {
    bFogEnable = objectManagerStage->IsFogEnable();
    fogColor   = objectManagerStage->GetFogColor();
    fogStart   = objectManagerStage->GetFogStart();
    fogEnd     = objectManagerStage->GetFogEnd();
  } else if (objectManagerPackage != nullptr) {
    bFogEnable = objectManagerPackage->IsFogEnable();
    fogColor   = objectManagerPackage->GetFogColor();
    fogStart   = objectManagerPackage->GetFogStart();
    fogEnd     = objectManagerPackage->GetFogEnd();
  }
  graphics->SetVertexFog(bFogEnable, fogColor, fogStart, fogEnd);
  camera2D->bEnable_ = false;
  context().reset_plane();
  graphics->ResetViewPort();
  bool bClearZBufferFor2DCoordinate = false;
  using Layer                       = flow::Layer;
  flow::render_layers(*stageInfo, {priMin, priMax}, [&](Layer layer, int iPri) {
    if (layer == Layer::enter) {
      // Early ph3 clears the playfield after the lower-priority frame art.
      // Narrow ArchiveFile tables predate Woo. Preserve Woo compositing for
      // wide, mixed and loose packages, and for explicit partial renders.
      // Snapshots replay the whole scene on the transition target.
      if (bValidStage) {
        auto* files = graphics->client.files;
        bool const
          early_frame = invalidPriMin < 0
                     && priMin == 0
                     && iPri == stageInfo->lower
                     && graphics->services.graphics
                     && (!graphics->services.graphics->target
                         || (graphics->target && graphics->target->data && graphics->target->data->name == Services::TARGET_TRANSITION))
                     && files
                     && files->narrow_archives_only();
        if (early_frame || iPri < invalidPriMin) graphics->ClearRenderTarget(rcStgFrame);
      }
      double clipNear    = camera3D->clipNear_;
      double clipFar     = camera3D->clipFar_;
      camera2D->bEnable_ = true;
      camera2D->ratioX_  = focusRatioX;
      camera2D->ratioY_  = focusRatioY;
      camera2D->angleZ_  = focusAngleZ;
      camera2D->clip     = {rcStgFrame.left, rcStgFrame.top, stgWidth, stgHeight};
      camera2D->pos_     = {static_cast<float>(stgCenter.x) + focusPos.x, static_cast<float>(stgCenter.y) + focusPos.y};
      camera3D->set_projection(
        static_cast<float>(stgWidth), static_cast<float>(stgHeight), number<float>(clipNear), number<float>(clipFar)
      );
      if (graphics->services.graphics) graphics->services.graphics->projection = camera3D->matProjection_;
      graphics->SetViewPort(rcStgFrame.left, rcStgFrame.top, stgWidth, stgHeight);
      bClearZBufferFor2DCoordinate = false;
    }
    if (layer == Layer::stage && objectManagerStage != nullptr && !bPause) {
      std::shared_ptr<Shader> shader = objectManagerStage->GetShader(iPri);
      if (shader != nullptr) { shader->Begin(); }
      if (iPri >= 0 && std::cmp_less(iPri, listShotValidPriority.size()) && listShotValidPriority[iPri]) {
        stageController_->GetShotManager()->Render(iPri);
      }
      if (iPri >= 0 && std::cmp_less(iPri, listItemValidPriority.size()) && listItemValidPriority[iPri]) {
        stageController_->GetItemManager()->Render(iPri);
      }
      if (objectManagerStage != nullptr) objectManagerStage->DrawBucket(iPri, &bClearZBufferFor2DCoordinate);
      if (shader != nullptr) { shader->End(); }
    }
    if (layer == Layer::package && objectManagerPackage != nullptr) {
      std::shared_ptr<Shader> shader = objectManagerPackage->GetShader(iPri);
      if (shader != nullptr) { shader->Begin(); }
      if (objectManagerPackage != nullptr) objectManagerPackage->DrawBucket(iPri, &bClearZBufferFor2DCoordinate);
      if (shader != nullptr) { shader->End(); }
    }
    if (layer == Layer::center) {
      camera2D->pos_    = {static_cast<float>(stgCenter.x), static_cast<float>(stgCenter.y)};
      camera2D->ratioX_ = camera2D->ratioY_ = 1;
      camera2D->angleZ_                     = 0;
    }
    if (layer == Layer::exit) {
      camera2D->bEnable_ = false;
      context().reset_plane();
      graphics->ResetViewPort();
      bClearZBufferFor2DCoordinate = false;
    }
  });
  camera2D->pos_    = {orgFocusPos.x, orgFocusPos.y};
  camera2D->ratioX_ = focusRatioX;
  camera2D->ratioY_ = focusRatioY;
  camera2D->angleZ_ = focusAngleZ;
  if (objectManagerStage != nullptr) objectManagerStage->ClearRenderObject();
  if (objectManagerPackage != nullptr) objectManagerPackage->ClearRenderObject();
}

void StgSystemController::StartStgScene(std::shared_ptr<StgStageStartData> const& startData) {
  context().ClearKeyState();
  enter(startData);
}

std::shared_ptr<ReplayInformation> StgSystemController::CreateReplayInformation() {
  return record_replay([] { return context().date ? (*context().date)() : ReplayDate{}; });
}
}  // namespace engine::stg::game
