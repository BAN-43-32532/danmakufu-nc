#ifndef __TOUHOUDANMAKUFU_DNHSTG_SYSTEM__
#define __TOUHOUDANMAKUFU_DNHSTG_SYSTEM__

#include "StgCommon.hpp"
import dnc.engine.stg.session;
#include "StgEnemy.hpp"
#include "StgIntersection.hpp"
#include "StgItem.hpp"
#include "StgPackageController.hpp"
#include "StgPlayer.hpp"
#include "StgShot.hpp"
#include "StgStageController.hpp"
#include "StgStageScript.hpp"
#include "StgUserExtendScene.hpp"

/**********************************************************
//StgSystemController
**********************************************************/
class StgSystemController : public TaskBase {
public:
	enum {
		TASK_PRI_WORK = 4,
		TASK_PRI_RENDER = 4,
	};

public:
	int liveStageSeed{};
	StgSystemController();
	~StgSystemController();
	void Initialize(std::shared_ptr<StgSystemInformation> infoSystem);
	void Start(std::shared_ptr<ScriptInformation> infoPlayer, std::shared_ptr<ReplayInformation> infoReplay);
	void Work();
	void Render();
	void RenderScriptObject();
	void RenderScriptObject(int priMin, int priMax);

	std::shared_ptr<StgSystemInformation>& GetSystemInformation() { return infoSystem_; }
	StgStageController* GetStageController() { return stageController_.GetPointer(); }
	StgPackageController* GetPackageController() { return packageController_.GetPointer(); }
	std::shared_ptr<StgControlScriptInformation>& GetControlScriptInformation() { return infoControlScript_; }

	std::shared_ptr<ScriptEngineCache> GetScriptEngineCache() { return scriptEngineCache_; }
	std::shared_ptr<ScriptCommonDataManager> GetCommonDataManager() { return commonDataManager_; }

	void StartStgScene(std::shared_ptr<StgStageInformation> infoStage, std::shared_ptr<ReplayInformation::StageData> replayStageData);
	void StartStgScene(std::shared_ptr<StgStageStartData> startData);

	void TransStgEndScene();
	void TransReplaySaveScene();

	std::shared_ptr<ReplayInformation> CreateReplayInformation();
	void TerminateScriptAll();

protected:
	virtual void DoEnd() = 0;
	virtual void DoRetry() = 0;
	void _ControlScene();

	std::shared_ptr<StgSystemInformation> infoSystem_;
	std::shared_ptr<ScriptEngineCache> scriptEngineCache_;
	std::shared_ptr<ScriptCommonDataManager> commonDataManager_;

	ref_count_ptr<StgEndScene> endScene_;
	ref_count_ptr<StgReplaySaveScene> replaySaveScene_;

	ref_count_ptr<StgStageController> stageController_;

	ref_count_ptr<StgPackageController> packageController_;
	std::shared_ptr<StgControlScriptInformation> infoControlScript_;
};

#endif
