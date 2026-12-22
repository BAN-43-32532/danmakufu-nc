#ifndef __TOUHOUDANMAKUFU_DNHSTG_STAGECONTROLLER__
#define __TOUHOUDANMAKUFU_DNHSTG_STAGECONTROLLER__

#include "StgCommon.hpp"
import dnc.engine.stg.session;
import dnc.engine.stg.system;
using KeyReplayManager=engine::stg::ReplayKeys<VirtualKeyManager>;
#include "StgEnemy.hpp"
#include "StgIntersection.hpp"
#include "StgItem.hpp"
#include "StgPlayer.hpp"
#include "StgShot.hpp"
#include "StgStageScript.hpp"
#include "StgUserExtendScene.hpp"

class PseudoSlowInformation;
/**********************************************************
//StgStageController
**********************************************************/
class StgStageController {
public:
	StgStageController(StgSystemController* systemController);
	virtual ~StgStageController();
	void Initialize(std::shared_ptr<StgStageStartData> startData);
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
	std::shared_ptr<StgPauseScene> GetPauseManager() { return pauseManager_; }

	ref_count_ptr<DxScriptObjectBase>::unsync GetMainRenderObject(int idObject);
	ref_count_ptr<StgPlayerObject>::unsync GetPlayerObject();

	StgSystemController* GetSystemController() { return systemController_; }
	std::shared_ptr<StgSystemInformation> GetSystemInformation() { return infoSystem_; }
	std::shared_ptr<StgStageInformation> GetStageInformation() { return infoStage_; }
	std::shared_ptr<KeyReplayManager> GetKeyReplayManager() { return keyReplayManager_; }

	ref_count_ptr<PseudoSlowInformation> GetSlowInformation() { return infoSlow_; }

private:
	void _SetupReplayTargetCommonDataArea(_int64 idScript);

	StgSystemController* systemController_;
	std::shared_ptr<StgSystemInformation> infoSystem_;
	std::shared_ptr<StgStageInformation> infoStage_;
	ref_count_ptr<PseudoSlowInformation> infoSlow_;

	std::shared_ptr<StgPauseScene> pauseManager_;
	std::shared_ptr<KeyReplayManager> keyReplayManager_;
	ref_count_ptr<StgStageScriptObjectManager> objectManagerMain_;
	ref_count_ptr<StgStageScriptManager> scriptManager_;
	ref_count_ptr<StgEnemyManager> enemyManager_;
	ref_count_ptr<StgShotManager> shotManager_;
	ref_count_ptr<StgItemManager> itemManager_;
	ref_count_ptr<StgIntersectionManager> intersectionManager_;
};

class StgStageInformation : public engine::stg::StageInformation<RECT> {
public:
 StgStageInformation();
 void SetStgFrameRect(RECT value,bool reset=true);
};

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
