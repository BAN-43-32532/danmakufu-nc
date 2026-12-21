#ifndef __TOUHOUDANMAKUFU_DNHREPLAY__
#define __TOUHOUDANMAKUFU_DNHREPLAY__

#include "DnhCommon.hpp"
import dnc.engine.stg.replay;

/**********************************************************
//ReplayInformation
**********************************************************/
class ReplayInformation : public engine::stg::ReplayHeader {
public:
	enum {
		INDEX_ACTIVE = 0,
		INDEX_DIGIT_MIN = 1,
		INDEX_DIGIT_MAX = 99,
		INDEX_USER = 100,
	};

	class StageData;

private:
	static ref_count_ptr<ReplayInformation> adapt(engine::stg::ReplayData data);
	friend class ReplayInformationManager;
	ref_count_ptr<ScriptCommonData> userData_;
	std::map<int, ref_count_ptr<StageData>> mapStageData_;

public:
	ReplayInformation();
	virtual ~ReplayInformation() = default;

	std::wstring GetPath() { return this->path; }
	std::wstring GetPlayerScriptID() { return this->player_id; }
	void SetPlayerScriptID(std::wstring id) { this->player_id = id; }
	std::wstring GetPlayerScriptFileName() { return this->player_file; }
	void SetPlayerScriptFileName(std::wstring name) { this->player_file = name; }
	std::wstring GetPlayerScriptReplayName() { return this->player_replay_name; }
	void SetPlayerScriptReplayName(std::wstring name) { this->player_replay_name = name; }

	std::wstring GetComment() { return this->comment; }
	void SetComment(std::wstring comment) { this->comment = comment; }
	std::wstring GetUserName() { return this->user_name; }
	void SetUserName(std::wstring name) { this->user_name = name; }
	_int64 GetTotalScore() { return this->total_score; }
	void SetTotalScore(_int64 score) { this->total_score = score; }
	double GetAvarageFps() { return this->average_fps; }
	void SetAvarageFps(double fps) { this->average_fps = fps; }
	SYSTEMTIME GetDate() { return std::bit_cast<SYSTEMTIME>(this->date); }
	void SetDate(SYSTEMTIME date) { this->date = std::bit_cast<engine::stg::ReplayDate>(date); }
	std::wstring GetDateAsString();

	void SetUserData(std::string key, gstd::value val);
	gstd::value GetUserData(std::string key);
	bool IsUserDataExists(std::string key);

	ref_count_ptr<StageData> GetStageData(int stage) { auto it = mapStageData_.find(stage); return it == mapStageData_.end() ? NULL : it->second; }
	void SetStageData(int stage, ref_count_ptr<StageData> data) { mapStageData_[stage] = data; }
	std::vector<int> GetStageIndexList();

	bool SaveToFile(std::wstring scriptPath, int index);
	static ref_count_ptr<ReplayInformation> CreateFromFile(std::wstring scriptPath, std::wstring fileName);
	static ref_count_ptr<ReplayInformation> CreateFromFile(std::wstring path);
};

class ReplayInformation::StageData : public engine::stg::StageReplayData {
public:
	StageData()
	{
		recordKey_ = new gstd::RecordBuffer();
		recordKey_->SetRecordAsInteger("count", 0);
		recordKey_->SetRecord("data", nullptr, 0);
		this->start_score = 0;
		this->last_score = 0;
	}
	virtual ~StageData() = default;

	std::wstring GetMainScriptID() { return this->main_id; }
	void SetMainScriptID(std::wstring id) { this->main_id = id; }
	std::wstring GetMainScriptName() { return this->main_name; }
	void SetMainScriptName(std::wstring name) { this->main_name = name; }
	std::wstring GetMainScriptRelativePath() { return this->main_path; }
	void SetMainScriptRelativePath(std::wstring path) { this->main_path = path; }
	_int64 GetStartScore() { return this->start_score; }
	void SetStartScore(_int64 score) { this->start_score = score; }
	_int64 GetLastScore() { return this->last_score; }
	void SetLastScore(_int64 score) { this->last_score = score; }
	_int64 GetGraze() { return this->graze; }
	void SetGraze(_int64 graze) { this->graze = graze; }
	_int64 GetPoint() { return this->point; }
	void SetPoint(_int64 point) { this->point = point; }
	int GetEndFrame() { return this->end_frame; }
	void SetEndFrame(int frame) { this->end_frame = frame; }
	int GetRandSeed() { return this->rand_seed; }
	void SetRandSeed(int seed) { this->rand_seed = seed; }
	float GetFramePerSecond(int frame) { return fps_at(frame); }
	void AddFramePerSecond(float frame) { this->fps.push_back(frame); }
	double GetFramePerSecondAvarage();
	ref_count_ptr<gstd::RecordBuffer> GetReplayKeyRecord() { return recordKey_; }
	void SetReplayKeyRecord(ref_count_ptr<gstd::RecordBuffer> rec) { recordKey_ = rec; }
	std::set<std::string> GetCommonDataAreaList();
	ref_count_ptr<ScriptCommonData> GetCommonData(std::string area);
	void SetCommonData(std::string area, ref_count_ptr<ScriptCommonData> commonData);

	std::wstring GetPlayerScriptID() { return this->player_id; }
	void SetPlayerScriptID(std::wstring id) { this->player_id = id; }
	std::wstring GetPlayerScriptFileName() { return this->player_file; }
	void SetPlayerScriptFileName(std::wstring name) { this->player_file = name; }
	std::wstring GetPlayerScriptReplayName() { return this->player_replay_name; }
	void SetPlayerScriptReplayName(std::wstring name) { this->player_replay_name = name; }
	double GetPlayerLife() { return this->player_life; }
	void SetPlayerLife(double life) { this->player_life = life; }
	double GetPlayerBombCount() { return this->player_bombs; }
	void SetPlayerBombCount(double bomb) { this->player_bombs = bomb; }
	double GetPlayerPower() { return this->player_power; }
	void SetPlayerPower(double power) { this->player_power = power; }
	int GetPlayerRebirthFrame() { return this->rebirth_frame; }
	void SetPlayerRebirthFrame(int frame) { this->rebirth_frame = frame; }

private:
	ref_count_ptr<gstd::RecordBuffer> recordKey_;
};

/**********************************************************
//ReplayInformationManager
**********************************************************/
class ReplayInformationManager {
public:
	ReplayInformationManager() = default;
	virtual ~ReplayInformationManager() = default;

	void UpdateInformationList(std::wstring pathScript);
	std::vector<int> GetIndexList();
	ref_count_ptr<ReplayInformation> GetInformation(int index);

protected:
	std::map<int, ref_count_ptr<ReplayInformation>> mapInfo_;
};

#endif
