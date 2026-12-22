export module dnc.engine.stg.information;
import std;
import dnc.engine.runtime.client;
import dnc.engine.stg.actors;
import dnc.engine.stg.session;
import dnc.engine.stg.controller;
import dnc.engine.stg.library;
import dnc.engine.stg.records;

export namespace engine::stg {
struct Information {};
template<class T>
concept information_type = std::derived_from<T, Information>;

class ControlScriptInformation: public Information {
  std::vector<std::shared_ptr<ScriptInformation>> players_;
  ReplayInformationManager                        replays_;

 public:
  void LoadFreePlayerList() {
    players_ = ScriptInformation::FindPlayerScriptInformationList(Paths::GetPlayerScriptRootDirectory());
    ScriptInformation::SortPlayerList(players_);
  }

  [[nodiscard]] auto& GetFreePlayerList() noexcept { return players_; }

  void LoadReplayInformation(std::wstring const& main_path) { replays_.UpdateInformationList(main_path); }

  [[nodiscard]] ReplayInformationManager* GetReplayInformationManager() noexcept { return &replays_; }

  [[nodiscard]] ReplayInformationManager const* GetReplayInformationManager() const noexcept { return &replays_; }
};

class PlayerInformation: public Information, public PlayerStats {
 public:
  [[nodiscard]] double GetLife() const noexcept { return life; }

  void SetLife(double input) noexcept { this->life = input; }

  [[nodiscard]] double GetSpell() const noexcept { return spell; }

  void SetSpell(double input) noexcept { this->spell = input; }

  [[nodiscard]] double GetPower() const noexcept { return power; }

  void SetPower(double input) noexcept { this->power = input; }

  [[nodiscard]] int GetRebirthFrame() const noexcept { return rebirth_frame; }

  void SetRebirthFrame(int frame) noexcept { rebirth_frame = frame; }
};

class SystemInformation: public Information, public SystemState {
 public:
  static constexpr int SCENE_NULL            = std::to_underlying(Scene::idle);
  static constexpr int SCENE_PACKAGE_CONTROL = std::to_underlying(Scene::package);
  static constexpr int SCENE_STG             = std::to_underlying(Scene::stage);
  static constexpr int SCENE_REPLAY_SAVE     = std::to_underlying(Scene::save);
  static constexpr int SCENE_END             = std::to_underlying(Scene::end);

 public:
  SystemInformation(): SystemState(Paths::GetStgDefaultScriptDirectory()) {}

  bool IsPackageMode() const noexcept { return infoMain_ && infoMain_->GetType() == ScriptInformation::TYPE_PACKAGE; }

  void ResetRetry() { reset_retry(); }

  [[nodiscard]] int GetScene() const noexcept { return std::to_underlying(this->scene); }

  void SetScene(int input) noexcept { this->scene = static_cast<Scene>(input); }

  [[nodiscard]] bool IsStgEnd() const noexcept { return this->ended; }

  void SetStgEnd() noexcept { this->ended = true; }

  [[nodiscard]] bool IsRetry() const noexcept { return this->retry; }

  void SetRetry() noexcept { this->retry = true; }

  [[nodiscard]] bool IsError() const noexcept { return errors.pending(); }

  void SetError(std::wstring error) { errors.push(std::move(error)); }

  [[nodiscard]] std::wstring GetErrorMessage() const { return errors.text(); }

  [[nodiscard]] std::wstring const& GetPauseScriptPath() const noexcept { return this->pause_path; }

  void SetPauseScriptPath(std::wstring path) { this->pause_path = std::move(path); }

  [[nodiscard]] std::wstring const& GetEndSceneScriptPath() const noexcept { return this->end_path; }

  void SetEndSceneScriptPath(std::wstring path) { this->end_path = std::move(path); }

  [[nodiscard]] std::wstring const& GetReplaySaveSceneScriptPath() const noexcept { return this->save_path; }

  void SetReplaySaveSceneScriptPath(std::wstring path) { this->save_path = std::move(path); }

  [[nodiscard]] std::shared_ptr<ScriptInformation> const& GetMainScriptInformation() const noexcept {
    return infoMain_;
  }

  void SetMainScriptInformation(std::shared_ptr<ScriptInformation> info) { infoMain_ = std::move(info); }

  [[nodiscard]] std::shared_ptr<ReplayInformation> const& GetActiveReplayInformation() const noexcept {
    return infoReplayActive_;
  }

  void SetActiveReplayInformation(std::shared_ptr<ReplayInformation> info) { infoReplayActive_ = std::move(info); }

  void SetInvalidRenderPriority(int lower, int upper) noexcept { invalid = {lower, upper}; }

  [[nodiscard]] int GetInvalidRenderPriorityMin() const noexcept { return this->invalid.first; }

  [[nodiscard]] int GetInvalidRenderPriorityMax() const noexcept { return this->invalid.last; }

  void AddReplayTargetKey(int id) { this->keys.insert(id); }

  [[nodiscard]] std::set<int> const& GetReplayTargetKeyList() const noexcept { return this->keys; }

 private:
  std::shared_ptr<ScriptInformation> infoMain_;
  std::shared_ptr<ReplayInformation> infoReplayActive_;
};

template<class Rectangle>
class StageInformation: public Information, public StageState {
 public:
  explicit StageInformation(runtime::ClientServices services = {}):
    rand_(std::make_unique<runtime::ScriptRandom>(services.seed, services.observe)) {}

  static void accumulate(std::int64_t& total, std::int64_t increment) noexcept {
    total = std::bit_cast<std::int64_t>(static_cast<std::uint64_t>(total) + static_cast<std::uint64_t>(increment));
  }

  static constexpr int RESULT_UNKNOWN     = std::to_underlying(Result::unknown);
  static constexpr int RESULT_BREAK_OFF   = std::to_underlying(Result::aborted);
  static constexpr int RESULT_PLAYER_DOWN = std::to_underlying(Result::down);
  static constexpr int RESULT_CLEARED     = std::to_underlying(Result::cleared);

  [[nodiscard]] bool IsEnd() { return this->ended; }

  void SetEnd() { this->ended = true; }

  [[nodiscard]] bool IsPause() { return this->paused; }

  void SetPause(bool bPause) { this->paused = bPause; }

  [[nodiscard]] bool IsReplay() { return this->replay; }

  void SetReplay(bool bReplay) { this->replay = bReplay; }

  [[nodiscard]] int GetCurrentFrame() { return this->frame; }

  void AdvanceFrame() { advance(); }

  [[nodiscard]] int GetStageIndex() { return this->index; }

  void SetStageIndex(int input) { this->index = input; }

  [[nodiscard]] std::shared_ptr<ScriptInformation> GetMainScriptInformation() { return infoMainScript_; }

  void SetMainScriptInformation(std::shared_ptr<ScriptInformation> info) { infoMainScript_ = std::move(info); }

  [[nodiscard]] std::shared_ptr<ScriptInformation> GetPlayerScriptInformation() { return infoPlayerScript_; }

  void SetPlayerScriptInformation(std::shared_ptr<ScriptInformation> info) { infoPlayerScript_ = std::move(info); }

  [[nodiscard]] std::shared_ptr<PlayerInformation> GetPlayerObjectInformation() { return infoPlayerObject_; }

  void SetPlayerObjectInformation(std::shared_ptr<PlayerInformation> info) { infoPlayerObject_ = std::move(info); }

  [[nodiscard]] std::shared_ptr<ReplayInformation::StageData> GetReplayData() { return replayStageData_; }

  void SetReplayData(std::shared_ptr<ReplayInformation::StageData> data) { replayStageData_ = std::move(data); }

  [[nodiscard]] Rectangle GetStgFrameRect() {
    auto const& area = this->rect;
    return {area.left, area.top, area.right, area.bottom};
  }

  [[nodiscard]] int GetStgFrameMinPriority() { return this->lower; }

  void SetStgFrameMinPriority(int pri) { this->lower = pri; }

  [[nodiscard]] int GetStgFrameMaxPriority() { return this->upper; }

  void SetStgFrameMaxPriority(int pri) { this->upper = pri; }

  [[nodiscard]] int GetShotObjectPriority() { return this->shots; }

  void SetShotObjectPriority(int pri) { this->shots = pri; }

  [[nodiscard]] int GetItemObjectPriority() { return this->items; }

  void SetItemObjectPriority(int pri) { this->items = pri; }

  [[nodiscard]] int GetCameraFocusPermitPriority() { return this->camera; }

  void SetCameraFocusPermitPriority(int pri) { this->camera = pri; }

  [[nodiscard]] Rectangle GetShotAutoDeleteClip() {
    auto const& area = this->clip;
    return {area.left, area.top, area.right, area.bottom};
  }

  void SetShotAutoDeleteClip(Rectangle input) {
    this->clip = {
      static_cast<int>(input.left),
      static_cast<int>(input.top),
      static_cast<int>(input.right),
      static_cast<int>(input.bottom)
    };
  }

  [[nodiscard]] std::shared_ptr<runtime::ScriptRandom> GetMersenneTwister() { return rand_; }

  void SetMersenneTwisterSeed(int seed) {
    if (rand_) rand_->Initialize(static_cast<std::uint32_t>(seed));
  }

  [[nodiscard]] std::int64_t GetScore() { return this->score; }

  void SetScore(std::int64_t input) { this->score = input; }

  void AddScore(std::int64_t inc) { accumulate(this->score, inc); }

  [[nodiscard]] std::int64_t GetGraze() { return this->graze; }

  void SetGraze(std::int64_t input) { this->graze = input; }

  void AddGraze(std::int64_t inc) { accumulate(this->graze, inc); }

  [[nodiscard]] std::int64_t GetPoint() { return this->point; }

  void SetPoint(std::int64_t input) { this->point = input; }

  void AddPoint(std::int64_t inc) { accumulate(this->point, inc); }

  [[nodiscard]] int GetResult() { return std::to_underlying(this->result); }

  void SetResult(int input) { this->result = static_cast<Result>(input); }

  [[nodiscard]] int GetStageStartTime() { return this->start_time; }

  void SetStageStartTime(int time) { this->start_time = time; }

 protected:
  std::shared_ptr<ScriptInformation>            infoMainScript_;
  std::shared_ptr<ScriptInformation>            infoPlayerScript_;
  std::shared_ptr<PlayerInformation>            infoPlayerObject_;
  std::shared_ptr<ReplayInformation::StageData> replayStageData_;

  std::shared_ptr<runtime::ScriptRandom> rand_;
};

template<class Stage>
class StageStartData:
  public Information,
  public StageStart<
    std::shared_ptr<Stage>,
    std::shared_ptr<ReplayInformation::StageData>,
    std::shared_ptr<PlayerInformation>> {
 public:
  [[nodiscard]] std::shared_ptr<Stage> GetStageInformation() { return this->stage; }

  void SetStageInformation(std::shared_ptr<Stage> info) { this->stage = std::move(info); }

  [[nodiscard]] std::shared_ptr<ReplayInformation::StageData> GetStageReplayData() { return this->replay; }

  void SetStageReplayData(std::shared_ptr<ReplayInformation::StageData> data) { this->replay = std::move(data); }

  [[nodiscard]] std::shared_ptr<Stage> GetPrevStageInformation() { return this->previous; }

  void SetPrevStageInformation(std::shared_ptr<Stage> info) { this->previous = std::move(info); }

  [[nodiscard]] std::shared_ptr<PlayerInformation> GetPrevPlayerInformation() { return this->player; }

  void SetPrevPlayerInformation(std::shared_ptr<PlayerInformation> info) { this->player = std::move(info); }
};

template<class Stage>
class PackageInformation:
  public Information,
  public PackageState<
    std::shared_ptr<StageStartData<Stage>>,
    std::shared_ptr<ReplayInformation>,
    std::shared_ptr<ScriptInformation>> {
 public:
  [[nodiscard]] bool IsEnd() { return this->ended; }

  void SetEnd() { this->ended = true; }

 private:
  static auto fresh_stage() -> std::shared_ptr<StageStartData<Stage>> {
    auto next_stage = std::make_unique<StageStartData<Stage>>();
    next_stage->SetStageInformation(std::make_unique<Stage>());
    return next_stage;
  }

 public:
  void InitializeStageData() { this->initialize(fresh_stage()); }

  void FinishCurrentStage() { finish_package_stage(*this, fresh_stage); }

  std::shared_ptr<StageStartData<Stage>> GetNextStageData() { return this->next; }

  void SetNextStageData(std::shared_ptr<StageStartData<Stage>> data) { this->next = std::move(data); }

  std::vector<std::shared_ptr<StageStartData<Stage>>>& GetStageDataList() { return this->stages; }

  [[nodiscard]] std::shared_ptr<ReplayInformation> GetReplayInformation() { return this->replay; }

  void SetReplayInformation(std::shared_ptr<ReplayInformation> info) { this->replay = std::move(info); }

  [[nodiscard]] std::shared_ptr<ScriptInformation> GetMainScriptInformation() { return this->script; }

  void SetMainScriptInformation(std::shared_ptr<ScriptInformation> info) { this->script = std::move(info); }

  [[nodiscard]] int GetPackageStartTime() { return this->start_time; }

  void SetPackageStartTime(int time) { this->start_time = time; }
};
}  // namespace engine::stg
