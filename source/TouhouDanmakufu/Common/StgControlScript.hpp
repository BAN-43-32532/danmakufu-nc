#ifndef __TOUHOUDANMAKUFU_DNHSTG_CONTROLSCRIPT__
#define __TOUHOUDANMAKUFU_DNHSTG_CONTROLSCRIPT__

#include "StgCommon.hpp"

class StgControlScript;
/**********************************************************
//StgControlScriptManager
**********************************************************/
class StgControlScriptManager : public ScriptManager {
};

/**********************************************************
//StgControlScriptInformation
**********************************************************/
class StgControlScriptInformation {
public:
	StgControlScriptInformation();
	virtual ~StgControlScriptInformation();
	void LoadFreePlayerList();
	std::vector<ref_count_ptr<ScriptInformation>>& GetFreePlayerList() { return listFreePlayer_; }

	void LoadReplayInformation(std::wstring pathMainScript);
	ref_count_ptr<ReplayInformationManager> GetReplayInformationManager() { return replayManager_; }

private:
	std::vector<ref_count_ptr<ScriptInformation>> listFreePlayer_; //標準自機
	ref_count_ptr<ReplayInformationManager> replayManager_; //リプレイ情報
};

/**********************************************************
//StgControlScript
**********************************************************/
class StgControlScript : public ManagedScript {
	friend StgControlScriptManager;

public:
	enum {
		//イベント
		EV_USER_COUNT = 100000,
		EV_USER = 1000000,
		EV_USER_SYSTEM = 2000000,
		EV_USER_STAGE = 3000000,
		EV_USER_PLAYER = 4000000,
		EV_USER_PACKAGE = 5000000,

		TYPE_SCRIPT_ALL = -1,
		TYPE_SCRIPT_PLAYER = ScriptInformation::TYPE_PLAYER,
		TYPE_SCRIPT_SINGLE = ScriptInformation::TYPE_SINGLE,
		TYPE_SCRIPT_PLURAL = ScriptInformation::TYPE_PLURAL,
		TYPE_SCRIPT_STAGE = ScriptInformation::TYPE_STAGE,
		TYPE_SCRIPT_PACKAGE = ScriptInformation::TYPE_PACKAGE,

		INFO_SCRIPT_TYPE,
		INFO_SCRIPT_PATH,
		INFO_SCRIPT_ID,
		INFO_SCRIPT_TITLE,
		INFO_SCRIPT_TEXT,
		INFO_SCRIPT_IMAGE,
		INFO_SCRIPT_REPLAY_NAME,

		REPLAY_FILE_PATH,
		REPLAY_DATE_TIME,
		REPLAY_USER_NAME,
		REPLAY_TOTAL_SCORE,
		REPLAY_FPS_AVERAGE,
		REPLAY_PLAYER_NAME,
		REPLAY_STAGE_INDEX_LIST,
		REPLAY_STAGE_START_SCORE_LIST,
		REPLAY_STAGE_LAST_SCORE_LIST,
		REPLAY_COMMENT,

		RESULT_CANCEL,
		RESULT_END,
		RESULT_RETRY,
		RESULT_SAVE_REPLAY,
	};

public:
	StgControlScript(StgSystemController* systemController);

  using ScriptFn = ::engine::script::ScriptFn;
  [[=ScriptFn{"SaveCommonDataAreaA1"}]] bool Func_SaveCommonDataAreaA1(std::wstring area);
  [[=ScriptFn{"LoadCommonDataAreaA1"}]] bool Func_LoadCommonDataAreaA1(std::wstring area);
  [[=ScriptFn{"SaveCommonDataAreaA2"}]] bool Func_SaveCommonDataAreaA2(std::wstring area_name, std::wstring pathSave);
  [[=ScriptFn{"LoadCommonDataAreaA2"}]] bool Func_LoadCommonDataAreaA2(std::wstring area_name, std::wstring pathSave);
  [[=ScriptFn{"AddVirtualKey"}]] void Func_AddVirtualKey(int id, int key, int padButton);
  [[=ScriptFn{"AddReplayTargetVirtualKey"}]] void Func_AddReplayTargetVirtualKey(int id);
  [[=ScriptFn{"SetSkipModeKey"}]] void Func_SetSkipModeKey(int id);
  [[=ScriptFn{"GetScore", true}]] double Func_GetScore();
  [[=ScriptFn{"AddScore", true}]] void Func_AddScore(double inc);
  [[=ScriptFn{"GetGraze", true}]] double Func_GetGraze();
  [[=ScriptFn{"AddGraze", true}]] void Func_AddGraze(double inc);
  [[=ScriptFn{"GetPoint", true}]] double Func_GetPoint();
  [[=ScriptFn{"AddPoint", true}]] void Func_AddPoint(double inc);
  [[=ScriptFn{"IsReplay", true}]] bool Func_IsReplay();
  [[=ScriptFn{"AddArchiveFile"}]] bool Func_AddArchiveFile(gstd::value const& path);
  [[=ScriptFn{"GetCurrentFps", true}]] double Func_GetCurrentFps();
  [[=ScriptFn{"GetStageTime", true}]] double Func_GetStageTime();
  [[=ScriptFn{"GetStageTimeF", true}]] double Func_GetStageTimeF();
  [[=ScriptFn{"GetPackageTime", true}]] double Func_GetPackageTime();
  [[=ScriptFn{"GetStgFrameLeft", true}]] double Func_GetStgFrameLeft();
  [[=ScriptFn{"GetStgFrameTop", true}]] double Func_GetStgFrameTop();
  [[=ScriptFn{"GetStgFrameWidth", true}]] double Func_GetStgFrameWidth();
  [[=ScriptFn{"GetStgFrameHeight", true}]] double Func_GetStgFrameHeight();
  [[=ScriptFn{"GetMainPackageScriptPath", true}]] std::wstring Func_GetMainPackageScriptPath();
  [[=ScriptFn{"GetScriptPathList"}]] std::vector<std::wstring> Func_GetScriptPathList(std::wstring dir, int typeScript);
  [[=ScriptFn{"GetScriptInfoA1"}]] gstd::value Func_GetScriptInfoA1(std::wstring path, int type);
  [[=ScriptFn{"ClearInvalidRenderPriority"}]] void Func_ClearInvalidRenderPriority();
  [[=ScriptFn{"SetInvalidRenderPriorityA1"}]] void Func_SetInvalidRenderPriorityA1(int priMin, int priMax);
  [[=ScriptFn{"GetReservedRenderTargetName"}]] std::wstring Func_GetReservedRenderTargetName(int index);
  [[=ScriptFn{"RenderToTextureA1"}]] void Func_RenderToTextureA1(std::wstring name, int priMin, int priMax, bool bClear);
  [[=ScriptFn{"RenderToTextureB1"}]] void Func_RenderToTextureB1(std::wstring name, int id, bool bClear);
  [[=ScriptFn{"SaveSnapShotA1"}]] void Func_SaveSnapShotA1(std::wstring path);
  [[=ScriptFn{"SaveSnapShotA2"}]] void Func_SaveSnapShotA2(std::wstring path, int rcLeft, int rcTop, int rcRight, int rcBottom);
  [[=ScriptFn{"GetPlayerID", true}]] std::wstring Func_GetPlayerID();
  [[=ScriptFn{"GetPlayerReplayName", true}]] std::wstring Func_GetPlayerReplayName();
  [[=ScriptFn{"SetPauseScriptPath"}]] void Func_SetPauseScriptPath(std::wstring path);
  [[=ScriptFn{"SetEndSceneScriptPath"}]] void Func_SetEndSceneScriptPath(std::wstring path);
  [[=ScriptFn{"SetReplaySaveSceneScriptPath"}]] void Func_SetReplaySaveSceneScriptPath(std::wstring path);
  [[=ScriptFn{"GetLoadFreePlayerScriptList"}]] double Func_GetLoadFreePlayerScriptList();
  [[=ScriptFn{"GetFreePlayerScriptCount", true}]] double Func_GetFreePlayerScriptCount();
  [[=ScriptFn{"GetFreePlayerScriptInfo"}]] gstd::value Func_GetFreePlayerScriptInfo(int index, int type);
  [[=ScriptFn{"LoadReplayList"}]] void Func_LoadReplayList();
  [[=ScriptFn{"GetValidReplayIndices"}]] std::vector<double> Func_GetValidReplayIndices();
  [[=ScriptFn{"IsValidReplayIndex", true}]] bool Func_IsValidReplayIndex(int index);
  [[=ScriptFn{"GetReplayInfo"}]] gstd::value Func_GetReplayInfo(int index, int type);
  [[=ScriptFn{"SetReplayInfo"}]] void Func_SetReplayInfo(int type, gstd::value const& data);
  [[=ScriptFn{"GetReplayUserData"}]] gstd::value Func_GetReplayUserData(int index, std::wstring field);
  [[=ScriptFn{"SetReplayUserData"}]] void Func_SetReplayUserData(std::wstring key_arg, gstd::value const& data);
  [[=ScriptFn{"IsReplayUserDataExists"}]] bool Func_IsReplayUserDataExists(int index, std::wstring field);
  [[=ScriptFn{"SaveReplay"}]] bool Func_SaveReplay(int index, std::wstring userName);

protected:
  gstd::value archive_key_;
  std::uint64_t archive_epoch_{~std::uint64_t{}};
  StgSystemController* systemController_;

	//スクリプト情報のキャッシュ
	std::map<std::wstring, ref_count_ptr<ScriptInformation>> mapScriptInfo_;
};


#endif
