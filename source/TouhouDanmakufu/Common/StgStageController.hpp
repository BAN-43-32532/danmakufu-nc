#ifndef __TOUHOUDANMAKUFU_DNHSTG_STAGECONTROLLER__
#define __TOUHOUDANMAKUFU_DNHSTG_STAGECONTROLLER__

#include "StgCommon.hpp"
import dnc.engine.stg.session;
#include "StgEnemy.hpp"
#include "StgIntersection.hpp"
#include "StgItem.hpp"
#include "StgPlayer.hpp"
#include "StgShot.hpp"
#include "StgStageScript.hpp"
#include "StgUserExtendScene.hpp"

class StgStageInformation;
class StgStageStartData;
class PseudoSlowInformation;
/**********************************************************
//StgStageController
**********************************************************/
class StgStageController {
public:
	StgStageController(StgSystemController* systemController);
	virtual ~StgStageController();
	void Initialize(ref_count_ptr<StgStageStartData> startData);
	void CloseScene();
	void Work();
	void Render();
	void RenderToTransitionTexture();

	ref_count_ptr<StgStageScriptObjectManager> GetMainObjectManager() { return objectManagerMain_; }
	StgStageScriptManager* GetScriptManagerP() { return scriptManager_.GetPointer(); }
	ref_count_ptr<StgStageScriptManager> GetScriptManagerR() { return scriptManager_; }
	StgEnemyManager* GetEnemyManager() { return enemyManager_.GetPointer(); }
	StgShotManager* GetShotManager() { return shotManager_.GetPointer(); }
	StgItemManager* GetItemManager() { return itemManager_.GetPointer(); }
	StgIntersectionManager* GetIntersectionManager() { return intersectionManager_.GetPointer(); }
	ref_count_ptr<StgPauseScene> GetPauseManager() { return pauseManager_; }

	ref_count_ptr<DxScriptObjectBase>::unsync GetMainRenderObject(int idObject);
	ref_count_ptr<StgPlayerObject>::unsync GetPlayerObject();

	StgSystemController* GetSystemController() { return systemController_; }
	ref_count_ptr<StgSystemInformation> GetSystemInformation() { return infoSystem_; }
	ref_count_ptr<StgStageInformation> GetStageInformation() { return infoStage_; }
	ref_count_ptr<KeyReplayManager> GetKeyReplayManager() { return keyReplayManager_; }

	ref_count_ptr<PseudoSlowInformation> GetSlowInformation() { return infoSlow_; }

private:
	void _SetupReplayTargetCommonDataArea(_int64 idScript);

	StgSystemController* systemController_;
	ref_count_ptr<StgSystemInformation> infoSystem_;
	ref_count_ptr<StgStageInformation> infoStage_;
	ref_count_ptr<PseudoSlowInformation> infoSlow_;

	ref_count_ptr<StgPauseScene> pauseManager_;
	ref_count_ptr<KeyReplayManager> keyReplayManager_;
	ref_count_ptr<StgStageScriptObjectManager> objectManagerMain_;
	ref_count_ptr<StgStageScriptManager> scriptManager_;
	ref_count_ptr<StgEnemyManager> enemyManager_;
	ref_count_ptr<StgShotManager> shotManager_;
	ref_count_ptr<StgItemManager> itemManager_;
	ref_count_ptr<StgIntersectionManager> intersectionManager_;
};

/**********************************************************
//StgStageInformation
**********************************************************/
class StgStageInformation : public engine::stg::StageState {
public:
	enum {
		RESULT_UNKNOWN,
		RESULT_BREAK_OFF,
		RESULT_PLAYER_DOWN,
		RESULT_CLEARED,
	};

public:
	StgStageInformation();
	virtual ~StgStageInformation();
	bool IsEnd() { return this->ended; }
	void SetEnd() { this->ended = true; }
	bool IsPause() { return this->paused; }
	void SetPause(bool bPause) { this->paused = bPause; }
	bool IsReplay() { return this->replay; }
	void SetReplay(bool bReplay) { this->replay = bReplay; }
	int GetCurrentFrame() { return this->frame; }
	void AdvanceFrame() { advance(); }
	int GetStageIndex() { return this->index; }
	void SetStageIndex(int index) { this->index = index; }

	std::shared_ptr<ScriptInformation> GetMainScriptInformation() { return infoMainScript_; }
	void SetMainScriptInformation(std::shared_ptr<ScriptInformation> info) { infoMainScript_ = info; }
	std::shared_ptr<ScriptInformation> GetPlayerScriptInformation() { return infoPlayerScript_; }
	void SetPlayerScriptInformation(std::shared_ptr<ScriptInformation> info) { infoPlayerScript_ = info; }
	ref_count_ptr<StgPlayerInformation> GetPlayerObjectInformation() { return infoPlayerObject_; }
	void SetPlayerObjectInformation(ref_count_ptr<StgPlayerInformation> info) { infoPlayerObject_ = info; }
	std::shared_ptr<ReplayInformation::StageData> GetReplayData() { return replayStageData_; }
	void SetReplayData(std::shared_ptr<ReplayInformation::StageData> data) { replayStageData_ = data; }

	RECT GetStgFrameRect() { return std::bit_cast<RECT>(this->rect); }
	void SetStgFrameRect(RECT rect, bool bUpdateFocusResetValue = true);
	int GetStgFrameMinPriority() { return this->lower; }
	void SetStgFrameMinPriority(int pri) { this->lower = pri; }
	int GetStgFrameMaxPriority() { return this->upper; }
	void SetStgFrameMaxPriority(int pri) { this->upper = pri; }
	int GetShotObjectPriority() { return this->shots; }
	void SetShotObjectPriority(int pri) { this->shots = pri; }
	int GetItemObjectPriority() { return this->items; }
	void SetItemObjectPriority(int pri) { this->items = pri; }
	int GetCameraFocusPermitPriority() { return this->camera; }
	void SetCameraFocusPermitPriority(int pri) { this->camera = pri; }
	RECT GetShotAutoDeleteClip() { return std::bit_cast<RECT>(this->clip); }
	void SetShotAutoDeleteClip(RECT rect) { this->clip = std::bit_cast<engine::stg::Bounds>(rect); }

	std::shared_ptr<MersenneTwister> GetMersenneTwister() { return rand_; }
	void SetMersenneTwisterSeed(int seed) { rand_->Initialize(seed); }
	_int64 GetScore() { return this->score; }
	void SetScore(_int64 score) { this->score = score; }
	void AddScore(_int64 inc) { this->score += inc; }
	_int64 GetGraze() { return this->graze; }
	void SetGraze(_int64 graze) { this->graze = graze; }
	void AddGraze(_int64 inc) { this->graze += inc; }
	_int64 GetPoint() { return this->point; }
	void SetPoint(_int64 point) { this->point = point; }
	void AddPoint(_int64 inc) { this->point += inc; }

	int GetResult() { return int(this->result); }
	void SetResult(int result) { this->result = engine::stg::Result(result); }

	int GetStageStartTime() { return this->start_time; }
	void SetStageStartTime(int time) { this->start_time = time; }

private:
	std::shared_ptr<ScriptInformation> infoMainScript_;
	std::shared_ptr<ScriptInformation> infoPlayerScript_;
	ref_count_ptr<StgPlayerInformation> infoPlayerObject_;
	std::shared_ptr<ReplayInformation::StageData> replayStageData_;

	//STG設定
	std::shared_ptr<MersenneTwister> rand_;
};

/**********************************************************
//StgStageStartData
**********************************************************/
class StgStageStartData : public engine::stg::StageStart<ref_count_ptr<StgStageInformation>,
    std::shared_ptr<ReplayInformation::StageData>, ref_count_ptr<StgPlayerInformation>> {
public:
	StgStageStartData() {}
	virtual ~StgStageStartData() {}

	ref_count_ptr<StgStageInformation> GetStageInformation() { return this->stage; }
	void SetStageInformation(ref_count_ptr<StgStageInformation> info) { this->stage = info; }
	std::shared_ptr<ReplayInformation::StageData> GetStageReplayData() { return this->replay; }
	void SetStageReplayData(std::shared_ptr<ReplayInformation::StageData> data) { this->replay = data; }
	ref_count_ptr<StgStageInformation> GetPrevStageInformation() { return this->previous; }
	void SetPrevStageInformation(ref_count_ptr<StgStageInformation> info) { this->previous = info; }
	ref_count_ptr<StgPlayerInformation> GetPrevPlayerInformation() { return this->player; }
	void SetPrevPlayerInformation(ref_count_ptr<StgPlayerInformation> info) { this->player = info; }

};

/**********************************************************
//PseudoSlowInformation
**********************************************************/
class PseudoSlowInformation : public gstd::FpsControlObject {
public:
	enum {
		OWNER_PLAYER = 0,
		OWNER_ENEMY,
		TARGET_ALL,
	};

public:
	PseudoSlowInformation() = default;
	virtual ~PseudoSlowInformation() {}
	virtual int GetFps();

	bool IsValidFrame(int target);
	void Next();

	void AddSlow(int fps, int owner, int target);
	void RemoveSlow(int owner, int target);

private:
    engine::stg::PseudoSlowInformation slow_;
};
#endif
