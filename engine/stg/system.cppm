export module dnc.engine.stg.system;
import std;
import dnc.engine.core.record;
import dnc.engine.platform.input_map;
import dnc.engine.runtime.client;
import dnc.engine.core.utility;
import dnc.engine.stg.records;
import dnc.engine.stg.library;
import dnc.engine.stg.replay;
import dnc.engine.stg.session;
import dnc.engine.stg.information;
import dnc.engine.stg.controller;

export namespace engine::stg {
template<class Input>
class ReplayKeys {
  input::KeyReplayManager replay_;
  Input*                  input_{};
  bool                    playing_{};

 public:
  static constexpr int STATE_RECORD = 0;
  static constexpr int STATE_REPLAY = 1;

  explicit ReplayKeys(Input* device): input_(device) {}

  void SetManageState(int mode) noexcept { playing_ = mode == STATE_REPLAY; }

  void AddTarget(int key) { replay_.add(key); }

  void Update() {
    if (!input_) return;
    replay_.update(playing_, [&](int id) { return input_->GetVirtualKeyState(id); }, [&](int id, int state) {
      if (auto key = input_->GetVirtualKey(id); key != nullptr) key->SetKeyState(state);
    });
  }

  [[nodiscard]] bool IsTargetKeyCode(int code) const {
    return input_ && std::ranges::any_of(replay_.targets(), [&](int id) {
      auto key = input_->GetVirtualKey(id);
      return key != nullptr && key->GetKeyCode() == code;
    });
  }

  [[nodiscard]] bool ReadRecord(record::RecordBuffer const& source) { return replay_.read(source); }

  void WriteRecord(record::RecordBuffer& target) const {
    if (!replay_.write(target)) target.Clear();
  }
};

// Controllers are pinned while invoking scripts. A callback can replace a scene synchronously.
template<class Host, class Stage, class Package, class End, class Save, class Info>
class SystemController {
  using StartData = StageStartData<Info>;
  using Record    = std::shared_ptr<ReplayInformation>;

  auto host() noexcept -> Host& { return static_cast<Host&>(*this); }

 protected:
  std::shared_ptr<SystemInformation>                infoSystem_;
  std::shared_ptr<runtime::ScriptEngineCache>       scriptEngineCache_;
  std::shared_ptr<runtime::ScriptCommonDataManager> commonDataManager_;
  std::shared_ptr<End>                              endScene_;
  std::shared_ptr<Save>                             replaySaveScene_;
  std::shared_ptr<Stage>                            stageController_;
  std::shared_ptr<Package>                          packageController_;
  std::unique_ptr<ControlScriptInformation>         infoControlScript_;

 public:
  int liveStageSeed{};

  void Initialize(std::shared_ptr<SystemInformation> system) {
    infoSystem_        = std::move(system);
    commonDataManager_ = std::make_unique<runtime::ScriptCommonDataManager>(runtime::client_thread_id());
    scriptEngineCache_ = std::make_unique<runtime::ScriptEngineCache>();
    infoControlScript_ = std::make_unique<ControlScriptInformation>();
  }

  [[nodiscard]] auto& GetSystemInformation() noexcept { return infoSystem_; }

  [[nodiscard]] auto stage_owner() const noexcept { return stageController_; }

  [[nodiscard]] Stage* GetStageController() const noexcept { return stageController_.get(); }

  [[nodiscard]] Package* GetPackageController() const noexcept { return packageController_.get(); }

  [[nodiscard]] ControlScriptInformation* GetControlScriptInformation() const noexcept {
    return infoControlScript_.get();
  }

  [[nodiscard]] auto GetScriptEngineCache() const { return scriptEngineCache_; }

  [[nodiscard]] auto GetCommonDataManager() const { return commonDataManager_; }

  void launch_scene(std::shared_ptr<ScriptInformation> player, Record const& replay, auto mount) {
    auto system = infoSystem_;
    if (!system) return;
    auto main = system->GetMainScriptInformation();
    if (!main) return system->SetError(L"missing main script");
    if (!main->GetArchivePath().empty()) mount(main->GetArchivePath());
    if (player && !player->GetArchivePath().empty()) mount(player->GetArchivePath());
    system->start(system->IsPackageMode(), [&](Scene target) {
      if (target == Scene::package) {
        std::shared_ptr<Package> next = std::make_unique<Package>(&host());
        packageController_            = next;
        next->Initialize();
        return;
      }
      std::shared_ptr<ReplayInformation::StageData> record;
      if (replay) {
        record = replay->GetStageData(0);
        if (!record) return system->SetError(L"invalid replay stage index");
      }
      auto stage = std::make_unique<Info>();
      stage->SetMainScriptInformation(main);
      stage->SetPlayerScriptInformation(player);
      StartStgScene(std::move(stage), record);
    });
  }

  void retry() {
    auto                       package = packageController_ ? packageController_->GetPackageInformation() : nullptr;
    std::shared_ptr<StartData> start   = std::make_unique<StartData>();
    start->SetStageInformation(std::make_unique<Info>());
    if (!infoSystem_) return;
    bool const ready = package && retry_package(*package, start);
    infoSystem_->ResetRetry();
    if (!ready) return infoSystem_->SetError(L"missing retry stage");
    host().StartStgScene(start);
  }

  void control(auto ended) {
    if (infoSystem_)
      control_scene(*infoSystem_, packageController_, stageController_, endScene_, replaySaveScene_, [&] {
        TransStgEndScene();
      }, ended);
  }

  void render_scenes(auto objects) {
    if (!infoSystem_ || infoSystem_->IsError()) return;
    infoSystem_->render([&](SystemStep op) {
      if (op == SystemStep::objects) objects();
      if (op == SystemStep::render_end)
        if (auto scene = endScene_) scene->Render();
      if (op == SystemStep::render_save)
        if (auto scene = replaySaveScene_) scene->Render();
    });
  }

  void StartStgScene(std::shared_ptr<Info> stage, std::shared_ptr<ReplayInformation::StageData> replay) {
    auto next = std::make_unique<StartData>();
    next->SetStageInformation(std::move(stage));
    next->SetStageReplayData(std::move(replay));
    host().StartStgScene(std::move(next));
  }

  void enter(std::shared_ptr<StartData> const& data) {
    if (!infoSystem_) return;
    if (!data || !data->GetStageInformation()) return infoSystem_->SetError(L"missing stage data");
    infoSystem_->enter_stage([&] {
      std::shared_ptr<Stage> next = std::make_unique<Stage>(&host());
      stageController_            = next;
      next->Initialize(data);
    });
  }

  void TransStgEndScene() {
    if (!infoSystem_) return;
    auto stage = stageController_ ? stageController_->GetStageInformation() : nullptr;
    infoSystem_->enter_end(stage && stage->IsReplay(), [&] {
      auto replay = host().CreateReplayInformation();
      if (!replay) return false;
      infoSystem_->SetActiveReplayInformation(replay);
      std::shared_ptr<End> next = std::make_unique<End>(&host());
      endScene_                 = next;
      next->Start();
      return true;
    });
  }

  void TransReplaySaveScene() {
    if (!infoSystem_) return;
    infoSystem_->enter_save([&] {
      std::shared_ptr<Save> next = std::make_unique<Save>(&host());
      replaySaveScene_           = next;
      next->Start();
    });
  }

  [[nodiscard]] auto record_replay(auto now) -> Record {
    if (!infoSystem_) return {};
    std::shared_ptr<ReplayInformation> res = std::make_unique<ReplayInformation>();

    if (stageController_ == nullptr) {
      infoSystem_->SetError(L"no stage to record");
      return {};
    }
    std::shared_ptr<Info> infoLastStage = stageController_->GetStageInformation();
    if (
      infoLastStage == nullptr
      || infoLastStage->GetPlayerScriptInformation() == nullptr
      || infoLastStage->GetReplayData() == nullptr
    ) {
      infoSystem_->SetError(L"incomplete replay stage");
      return {};
    }
    auto         player = infoLastStage->GetPlayerScriptInformation();
    ActiveReplay active;
    active.header.player_file        = utility::PathProperty::GetFileName(player->GetScriptPath());
    active.header.player_id          = player->GetID();
    active.header.player_replay_name = player->GetReplayName();
    if (infoSystem_->IsPackageMode()) {
      auto package = packageController_ ? packageController_->GetPackageInformation() : nullptr;
      if (!package) {
        infoSystem_->SetError(L"missing replay package");
        return {};
      }
      auto read =
        [&](auto const& start) -> std::optional<std::pair<int, std::shared_ptr<ReplayInformation::StageData>>> {
        if (start == nullptr) {
          infoSystem_->SetError(L"missing replay stage");
          return {};
        }
        auto stage = start->GetStageInformation();
        if (stage == nullptr || stage->GetReplayData() == nullptr) {
          infoSystem_->SetError(L"incomplete replay stage");
          return {};
        }
        return std::pair{stage->GetStageIndex(), stage->GetReplayData()};
      };
      if (!active.collect(package->GetStageDataList(), read, [&](int id, auto data) { res->SetStageData(id, data); }))
        return {};
    } else {
      res->SetStageData(0, infoLastStage->GetReplayData());
      active.append(*infoLastStage->GetReplayData());
    }

    static_cast<ReplayHeader&>(*res) = active.finish(infoLastStage->GetScore(), now());
    return res;
  }

  void TerminateScriptAll() {
    terminate_all([&](ScriptGroup group, std::wstring const& reason) {
      auto stop = [&](auto manager) {
        if (manager != nullptr) manager->TerminateScriptAll(reason);
      };
      switch (group) {
      case ScriptGroup::package:
        if (packageController_) stop(packageController_->GetScriptManager());
        break;
      case ScriptGroup::stage:
        if (auto current = stageController_) stop(current->GetScriptManagerP());
        break;
      case ScriptGroup::pause:
        if (stageController_)
          if (auto pause = stageController_->GetPauseManager(); pause != nullptr) stop(pause->GetScriptManager());
        break;
      case ScriptGroup::end:
        if (endScene_) stop(endScene_->GetScriptManager());
        break;
      case ScriptGroup::save:
        if (replaySaveScene_) stop(replaySaveScene_->GetScriptManager());
        break;
      }
    });
  }
};

template<class System, class Manager, class Information>
class PackageController {
  System*                      system_{};
  std::shared_ptr<Information> info_;
  std::shared_ptr<Manager>     manager_;

 public:
  explicit PackageController(System* system) noexcept: system_(system) {}

  [[nodiscard]] auto GetSystemController() const noexcept { return system_; }

  [[nodiscard]] auto GetPackageInformation() const noexcept { return info_; }

  [[nodiscard]] auto GetScriptManager() const noexcept { return manager_; }

  [[nodiscard]] auto GetMainObjectManager() const {
    using Objects = decltype(manager_->GetObjectManager());
    return manager_ ? manager_->GetObjectManager() : Objects{};
  }

  void initialize(int role, auto log, auto clock) {
    if (!system_) return;
    auto system = system_->GetSystemInformation();
    if (!system) return;
    auto main = system->GetMainScriptInformation();
    if (!main) return system->SetError(L"missing package script");
    info_        = std::make_unique<Information>();
    manager_     = std::make_unique<Manager>(system_);
    auto current = manager_;
    auto state   = info_;
    state->SetMainScriptInformation(main);
    auto path = main->GetScriptPath();
    log(path);
    if (!launch(current, {path, role})) return system->SetError(current->LoadError());
    state->SetPackageStartTime(clock());
  }

  void Work() {
    auto current = manager_;
    if (!current) return;
    package_work([&] { current->Work(); }, [&] { return current == manager_ && current->IsHasCloseScriptWork(); });
  }

  void Render() const noexcept {}
};

template<class System, class Manager>
class ExtensionController {
  using Step = ExtensionStep;
  System*                  system_{};
  Extension                kind_{};
  std::shared_ptr<Manager> manager_;
  std::uint64_t            epoch_{};

  void release(Step op, auto const& stage) {
    if (op == Step::finalize) finish_extension(manager_);
    if (op == Step::leave && stage)
      if (auto scripts = stage->GetScriptManagerR(); scripts != nullptr) scripts->RequestEventAll(pause_leave);
  }

 public:
  static constexpr int pause_enter = 16;
  static constexpr int pause_leave = 17;

  explicit ExtensionController(System* system, Extension kind) noexcept: system_(system), kind_(kind) {}

  [[nodiscard]] auto GetScriptManager() const noexcept { return manager_; }

  void Start() {
    if (!system_) return;
    auto info = system_->GetSystemInformation();
    if (!info) return;
    auto       stage = system_->stage_owner();
    auto       state = stage ? stage->GetStageInformation() : nullptr;
    auto const token = ++epoch_;
    info->start_extension(kind_, state.get(), [&](Step op) {
      if (token != epoch_) return;
      switch (op) {
      case Step::enter:
        if (stage)
          if (auto scripts = stage->GetScriptManagerR(); scripts != nullptr) scripts->RequestEventAll(pause_enter);
        break;
      case Step::manager: {
        manager_.reset();
        if (token != epoch_) return;
        std::shared_ptr<Manager> current = std::make_unique<Manager>(system_);
        if (token != epoch_) return;
        manager_ = current;
        if (stage) Manager::AddRelativeScriptManagerMutual(current, stage->GetScriptManagerR());
        if (auto package = system_->GetPackageController())
          Manager::AddRelativeScriptManagerMutual(current, package->GetScriptManager());
        break;
      }
      case Step::transition:
        if (stage) stage->RenderToTransitionTexture();
        break;
      case Step::script: {
        auto const& path = kind_ == Extension::pause ? info->pause_path
                         : kind_ == Extension::end   ? info->end_path
                                                     : info->save_path;
        if (auto current = manager_; current && !launch(current, {path, static_cast<int>(kind_)}))
          info->SetError(current->LoadError());
        break;
      }
      default: break;
      }
    });
  }

  void tick(auto reset) {
    auto current = manager_;
    if (!current || !system_) return;
    auto const token = epoch_;
    current->Work();
    if (token != epoch_ || current != manager_) return;
    auto value = current->GetResultValue();
    if (!current->IsRealValue(value)) return;
    auto info = system_->GetSystemInformation();
    if (!info) return;
    auto stage = system_->stage_owner();
    auto state = stage ? stage->GetStageInformation() : nullptr;
    info->resolve_extension(kind_, state.get(), info->IsPackageMode(), value.as_real(), [&](Step op) {
      if (token != epoch_) return;
      if (op == Step::go_end) system_->TransStgEndScene();
      else if (op == Step::go_save) system_->TransReplaySaveScene();
      else if (op == Step::reset_input) reset();
      else release(op, stage);
    });
  }

  void Render() {
    if (auto current = manager_) current->Render();
  }

  void Finish() {
    if (!system_) return;
    auto info = system_->GetSystemInformation();
    if (!info) return;
    auto       stage = system_->stage_owner();
    auto       state = stage ? stage->GetStageInformation() : nullptr;
    auto const token = ++epoch_;
    info->finish_extension(kind_, state.get(), manager_ != nullptr, [&](Step op) {
      if (token == epoch_) release(op, stage);
    });
  }
};
}  // namespace engine::stg
