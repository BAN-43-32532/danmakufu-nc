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
	std::vector<std::shared_ptr<ScriptInformation>>& GetFreePlayerList() { return listFreePlayer_; }

	void LoadReplayInformation(std::wstring pathMainScript);
	std::shared_ptr<ReplayInformationManager> GetReplayInformationManager() { return replayManager_; }

private:
	std::vector<std::shared_ptr<ScriptInformation>> listFreePlayer_; //標準自機
	std::shared_ptr<ReplayInformationManager> replayManager_; //リプレイ情報
};

/**********************************************************
//StgControlScript
**********************************************************/
struct StgControlPorts;
FileManager* stg_files(StgControlScript&);
import dnc.engine.script.stg_control_bindings;
class StgControlScript : public ManagedScript, public engine::script::StgControlBindings<StgControlScript,StgControlPorts> {
 friend engine::script::StgControlBindings<StgControlScript,StgControlPorts>;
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


protected:
  gstd::value archive_key_;
  std::uint64_t archive_epoch_{~std::uint64_t{}};
  StgSystemController* systemController_;

	//スクリプト情報のキャッシュ
	std::map<std::wstring, std::shared_ptr<ScriptInformation>> mapScriptInfo_;
};


#endif
