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

class StgSystemInformation;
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
	void Initialize(ref_count_ptr<StgSystemInformation> infoSystem);
	void Start(std::shared_ptr<ScriptInformation> infoPlayer, std::shared_ptr<ReplayInformation> infoReplay);
	void Work();
	void Render();
	void RenderScriptObject();
	void RenderScriptObject(int priMin, int priMax);

	ref_count_ptr<StgSystemInformation>& GetSystemInformation() { return infoSystem_; }
	StgStageController* GetStageController() { return stageController_.GetPointer(); }
	StgPackageController* GetPackageController() { return packageController_.GetPointer(); }
	ref_count_ptr<StgControlScriptInformation>& GetControlScriptInformation() { return infoControlScript_; }

	std::shared_ptr<ScriptEngineCache> GetScriptEngineCache() { return scriptEngineCache_; }
	std::shared_ptr<ScriptCommonDataManager> GetCommonDataManager() { return commonDataManager_; }

	void StartStgScene(ref_count_ptr<StgStageInformation> infoStage, std::shared_ptr<ReplayInformation::StageData> replayStageData);
	void StartStgScene(ref_count_ptr<StgStageStartData> startData);

	void TransStgEndScene();
	void TransReplaySaveScene();

	std::shared_ptr<ReplayInformation> CreateReplayInformation();
	void TerminateScriptAll();

protected:
	virtual void DoEnd() = 0;
	virtual void DoRetry() = 0;
	void _ControlScene();

	ref_count_ptr<StgSystemInformation> infoSystem_;
	std::shared_ptr<ScriptEngineCache> scriptEngineCache_;
	std::shared_ptr<ScriptCommonDataManager> commonDataManager_;

	ref_count_ptr<StgEndScene> endScene_;
	ref_count_ptr<StgReplaySaveScene> replaySaveScene_;

	ref_count_ptr<StgStageController> stageController_;

	ref_count_ptr<StgPackageController> packageController_;
	ref_count_ptr<StgControlScriptInformation> infoControlScript_;
};

/**********************************************************
//StgSystemInformation
**********************************************************/
class StgSystemInformation : public engine::stg::SystemState {
public:
	enum {
		SCENE_NULL,
		SCENE_PACKAGE_CONTROL,
		SCENE_STG,
		SCENE_REPLAY_SAVE,
		SCENE_END,
	};

public:
	StgSystemInformation();
	virtual ~StgSystemInformation();

	bool IsPackageMode();
	void ResetRetry();
	int GetScene() { return int(this->scene); }
	void SetScene(int scene) { this->scene = engine::stg::Scene(scene); }
	bool IsStgEnd() { return this->ended; }
	void SetStgEnd() { this->ended = true; }
	bool IsRetry() { return this->retry; }
	void SetRetry() { this->retry = true; }
	bool IsError() { return errors.pending(); }
	void SetError(std::wstring error) { errors.push(std::move(error)); }
	std::wstring GetErrorMessage();

	std::wstring GetPauseScriptPath() { return this->pause_path; }
	void SetPauseScriptPath(std::wstring path) { this->pause_path = path; }
	std::wstring GetEndSceneScriptPath() { return this->end_path; }
	void SetEndSceneScriptPath(std::wstring path) { this->end_path = path; }
	std::wstring GetReplaySaveSceneScriptPath() { return this->save_path; }
	void SetReplaySaveSceneScriptPath(std::wstring path) { this->save_path = path; }

	std::shared_ptr<ScriptInformation> GetMainScriptInformation() { return infoMain_; }
	void SetMainScriptInformation(std::shared_ptr<ScriptInformation> info) { infoMain_ = info; }

	std::shared_ptr<ReplayInformation> GetActiveReplayInformation() { return infoReplayActive_; }
	void SetActiveReplayInformation(std::shared_ptr<ReplayInformation> info) { infoReplayActive_ = info; }

	void SetInvaridRenderPriority(int priMin, int priMax);
	int GetInvaridRenderPriorityMin() { return this->invalid.first; }
	int GetInvaridRenderPriorityMax() { return this->invalid.last; }

	void AddReplayTargetKey(int id) { this->keys.insert(id); }
	std::set<int> GetReplayTargetKeyList() { return this->keys; }

private:
	std::shared_ptr<ScriptInformation> infoMain_;
	std::shared_ptr<ReplayInformation> infoReplayActive_; //アクティブリプレイ情報

};

#endif
