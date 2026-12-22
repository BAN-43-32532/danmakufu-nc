export module dnc.engine.stg.system;
import std;
import dnc.engine.core.record;
import dnc.engine.script.client;
import dnc.engine.script.vm;
export import dnc.engine.stg.replay;
import dnc.engine.stg.metadata;
import dnc.engine.core.utility;
import dnc.engine.stg.actors;
import dnc.engine.stg.controller;
import dnc.engine.platform.input_map;

// --- merged from engine/stg/records.cppm ---

export namespace engine::stg {
class ReplayInformation: public ReplayHeader {
 public:
  enum : std::uint8_t {
    INDEX_ACTIVE    = 0,
    INDEX_DIGIT_MIN = 1,
    INDEX_DIGIT_MAX = 99,
    INDEX_USER      = 100,
  };

  class StageData;

 private:
  std::shared_ptr<runtime::ScriptCommonData> userData_;
  std::map<int, std::shared_ptr<StageData>>  mapStageData_;

 public:
  ReplayInformation();

  std::wstring GetPath() { return path; }

  std::wstring GetPlayerScriptID() { return player_id; }

  void SetPlayerScriptID(std::wstring input) { player_id = std::move(input); }

  std::wstring GetPlayerScriptFileName() { return player_file; }

  void SetPlayerScriptFileName(std::wstring input) { player_file = std::move(input); }

  std::wstring GetPlayerScriptReplayName() { return player_replay_name; }

  void SetPlayerScriptReplayName(std::wstring input) { player_replay_name = std::move(input); }

  std::wstring GetComment() { return comment; }

  void SetComment(std::wstring text) { comment = std::move(text); }

  std::wstring GetUserName() { return user_name; }

  void SetUserName(std::wstring input) { user_name = std::move(input); }

  std::int64_t GetTotalScore() { return total_score; }

  void SetTotalScore(std::int64_t input) { total_score = input; }

  double GetAverageFps() { return average_fps; }

  void SetAverageFps(double input) { average_fps = input; }

  std::wstring GetDateAsString();

  void                SetUserData(std::string const& key, script::ScriptValue const& val);
  script::ScriptValue GetUserData(std::string const& key);
  bool                IsUserDataExists(std::string const& key);

  std::shared_ptr<StageData> GetStageData(int stage) {
    auto it = mapStageData_.find(stage);
    return it == mapStageData_.end() ? nullptr : it->second;
  }

  void SetStageData(int stage, std::shared_ptr<StageData> data) { mapStageData_[stage] = std::move(data); }

  std::vector<int> GetStageIndexList();

  bool SaveToFile(std::wstring const& scriptPath, int index);
  static std::shared_ptr<ReplayInformation>
  CreateFromFile(std::wstring const& scriptPath, std::wstring const& fileName);
  static std::shared_ptr<ReplayInformation> CreateFromFile(std::wstring const& path);
};

class ReplayInformation::StageData: public StageReplayData {
 public:
  StageData();

  std::wstring GetMainScriptID() { return main_id; }

  void SetMainScriptID(std::wstring input) { main_id = std::move(input); }

  std::wstring GetMainScriptName() { return main_name; }

  void SetMainScriptName(std::wstring input) { main_name = std::move(input); }

  std::wstring GetMainScriptRelativePath() { return main_path; }

  void SetMainScriptRelativePath(std::wstring input) { main_path = std::move(input); }

  std::int64_t GetStartScore() { return start_score; }

  void SetStartScore(std::int64_t input) { start_score = input; }

  std::int64_t GetLastScore() { return last_score; }

  void SetLastScore(std::int64_t input) { last_score = input; }

  std::int64_t GetGraze() { return graze; }

  void SetGraze(std::int64_t input) { graze = input; }

  std::int64_t GetPoint() { return point; }

  void SetPoint(std::int64_t input) { point = input; }

  int GetEndFrame() { return end_frame; }

  void SetEndFrame(int input) { end_frame = input; }

  int GetRandSeed() { return rand_seed; }

  void SetRandSeed(int input) { rand_seed = input; }

  float GetFramePerSecond(int frame) { return fps_at(frame); }

  void AddFramePerSecond(float frame) { fps.push_back(frame); }

  double GetFramePerSecondAverage();

  std::shared_ptr<record::RecordBuffer> GetReplayKeyRecord() { return recordKey_; }

  void SetReplayKeyRecord(std::shared_ptr<record::RecordBuffer> rec) { recordKey_ = std::move(rec); }

  std::set<std::string>                      GetCommonDataAreaList();
  std::shared_ptr<runtime::ScriptCommonData> GetCommonData(std::string const& area);
  void SetCommonData(std::string const& area, std::shared_ptr<runtime::ScriptCommonData> const& commonData);

  std::wstring GetPlayerScriptID() { return player_id; }

  void SetPlayerScriptID(std::wstring input) { player_id = std::move(input); }

  std::wstring GetPlayerScriptFileName() { return player_file; }

  void SetPlayerScriptFileName(std::wstring input) { player_file = std::move(input); }

  std::wstring GetPlayerScriptReplayName() { return player_replay_name; }

  void SetPlayerScriptReplayName(std::wstring input) { player_replay_name = std::move(input); }

  double GetPlayerLife() { return player_life; }

  void SetPlayerLife(double input) { player_life = input; }

  double GetPlayerBombCount() { return player_bombs; }

  void SetPlayerBombCount(double input) { player_bombs = input; }

  double GetPlayerPower() { return player_power; }

  void SetPlayerPower(double input) { player_power = input; }

  int GetPlayerRebirthFrame() { return rebirth_frame; }

  void SetPlayerRebirthFrame(int input) { rebirth_frame = input; }

 private:
  std::shared_ptr<record::RecordBuffer> recordKey_;
};

class ReplayInformationManager {
 public:
  ReplayInformationManager() = default;

  void                               UpdateInformationList(std::wstring const& pathScript);
  std::vector<int>                   GetIndexList();
  std::shared_ptr<ReplayInformation> GetInformation(int index);

 protected:
  std::map<int, std::shared_ptr<ReplayInformation>> mapInfo_;
};
}  // namespace engine::stg

// --- merged from engine/stg/library.cppm ---

export namespace engine::stg {
class Paths: public utility::PathProperty {
 public:
  [[nodiscard]] static std::wstring GetSystemResourceDirectory();
  [[nodiscard]] static std::wstring GetSystemImageDirectory();
  [[nodiscard]] static std::wstring GetSystemBgmDirectory();
  [[nodiscard]] static std::wstring GetSystemSeDirectory();

  [[nodiscard]] static std::wstring GetStgScriptRootDirectory();
  [[nodiscard]] static std::wstring GetStgDefaultScriptDirectory();
  [[nodiscard]] static std::wstring GetPlayerScriptRootDirectory();

  [[nodiscard]] static std::wstring GetReplaySaveDirectory(std::wstring const& scriptPath);
  [[nodiscard]] static std::wstring GetCommonDataPath(std::wstring const& scriptPath, std::wstring_view area);

  [[nodiscard]] static std::wstring ExtendRelativeToFull(std::wstring_view dir, std::wstring path);
};

class ScriptInformation {
  ScriptMetadata data_;
  using Info = std::shared_ptr<ScriptInformation>;
  using List = std::vector<Info>;
  static auto adapt(std::vector<ScriptMetadata> scripts) -> List;

 public:
  static constexpr int     TYPE_UNKNOWN = std::to_underlying(ScriptType::unknown);
  static constexpr int     TYPE_PLAYER  = std::to_underlying(ScriptType::player);
  static constexpr int     TYPE_SINGLE  = std::to_underlying(ScriptType::single);
  static constexpr int     TYPE_PLURAL  = std::to_underlying(ScriptType::plural);
  static constexpr int     TYPE_STAGE   = std::to_underlying(ScriptType::stage);
  static constexpr int     TYPE_PACKAGE = std::to_underlying(ScriptType::package);
  static constexpr int     MAX_ID       = 8;
  static constexpr wchar_t DEFAULT[]    = L"DEFAULT";

  explicit ScriptInformation(ScriptMetadata data): data_(std::move(data)) {}

  [[nodiscard]] int GetType() const noexcept { return std::to_underlying(data_.type); }

  [[nodiscard]] auto GetScriptPath() const noexcept -> std::wstring const& { return data_.path; }

  [[nodiscard]] auto GetArchivePath() const noexcept -> std::wstring const& { return data_.archive; }

  [[nodiscard]] auto GetID() const noexcept -> std::wstring const& { return data_.id; }

  [[nodiscard]] auto GetTitle() const noexcept -> std::wstring const& { return data_.title; }

  [[nodiscard]] auto GetText() const noexcept -> std::wstring const& { return data_.text; }

  [[nodiscard]] auto GetImagePath() const noexcept -> std::wstring const& { return data_.image; }

  [[nodiscard]] auto GetSystemPath() const noexcept -> std::wstring const& { return data_.system; }

  [[nodiscard]] auto GetBackgroundPath() const noexcept -> std::wstring const& { return data_.background; }

  [[nodiscard]] auto GetBgmPath() const noexcept -> std::wstring const& { return data_.bgm; }

  [[nodiscard]] auto GetReplayName() const noexcept -> std::wstring const& { return data_.replay_name; }

  [[nodiscard]] auto GetPlayerList() const noexcept -> std::vector<std::wstring> const& { return data_.players; }

  [[nodiscard]] static auto CreateScriptInformation(
    runtime::ClientServices const& host,
    std::wstring const&            path,
    bool                           need  = true,
    std::wstring*                  error = nullptr
  ) -> Info;
  [[nodiscard]] static auto CreateScriptInformation(
    std::wstring const& path,
    std::wstring_view   archive,
    std::string const&  bytes,
    bool                need  = true,
    std::wstring*       error = nullptr
  ) -> Info;
  [[nodiscard]] auto        CreatePlayerScriptInformationList(runtime::ClientServices const& host) const -> List;
  [[nodiscard]] static auto CreateScriptInformationList(std::wstring const& path, bool need = true) -> List;
  [[nodiscard]] static auto FindPlayerScriptInformationList(std::wstring const& root) -> List;
  static void               SortPlayerList(List& list);
  [[nodiscard]] static bool IsExcludeExtension(std::wstring_view extension);
};
}  // namespace engine::stg

// --- merged from engine/stg/information.cppm ---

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

// --- merged from engine/stg/system.cppm ---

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
