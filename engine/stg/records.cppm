export module dnc.engine.stg.records;
import std;
import dnc.engine.core.record;
import dnc.engine.runtime.client;
import dnc.engine.script.vm;
export import dnc.engine.stg.replay;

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

  double GetAvarageFps() { return average_fps; }

  void SetAvarageFps(double input) { average_fps = input; }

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

  double GetFramePerSecondAvarage();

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
