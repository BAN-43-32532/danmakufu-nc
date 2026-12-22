#ifndef __TOUHOUDANMAKUFU_DNHSTG_PACKAGECONTROLLER__
#define __TOUHOUDANMAKUFU_DNHSTG_PACKAGECONTROLLER__

#include "StgCommon.hpp"
import dnc.engine.stg.session;
#include "StgPackageScript.hpp"

class StgPackageInformation;
/**********************************************************
//StgPackageController
**********************************************************/
class StgPackageController {
public:
	StgPackageController(StgSystemController* systemController);
	virtual ~StgPackageController();
	void Initialize();

	void Work();
	void Render();
	void RenderToTransitionTexture();

	StgSystemController* GetSystemController() { return systemController_; }
	ref_count_ptr<StgPackageInformation> GetPackageInformation() { return infoPackage_; }

	ref_count_ptr<StgPackageScriptManager> GetScriptManager() { return scriptManager_; }
	ref_count_ptr<DxScriptObjectManager> GetMainObjectManager() { return scriptManager_->GetObjectManager(); }

private:
	StgSystemController* systemController_;
	ref_count_ptr<StgPackageInformation> infoPackage_;
	ref_count_ptr<StgPackageScriptManager> scriptManager_;
};

/**********************************************************
//StgPackageInformation
**********************************************************/
class StgPackageInformation : public engine::stg::PackageState<ref_count_ptr<StgStageStartData>,
    std::shared_ptr<ReplayInformation>, std::shared_ptr<ScriptInformation>> {
public:
	StgPackageInformation();
	virtual ~StgPackageInformation();

	bool IsEnd() { return this->ended; }
	void SetEnd() { this->ended = true; }

	void InitializeStageData();
	void FinishCurrentStage();
	ref_count_ptr<StgStageStartData> GetNextStageData() { return this->next; }
	void SetNextStageData(ref_count_ptr<StgStageStartData> data) { this->next = data; }
	std::vector<ref_count_ptr<StgStageStartData>>& GetStageDataList() { return this->stages; }

	std::shared_ptr<ReplayInformation> GetReplayInformation() { return this->replay; }
	void SetReplayInformation(std::shared_ptr<ReplayInformation> info) { this->replay = info; }

	std::shared_ptr<ScriptInformation> GetMainScriptInformation() { return this->script; }
	void SetMainScriptInformation(std::shared_ptr<ScriptInformation> info) { this->script = info; }

	int GetPackageStartTime() { return this->start_time; }
	void SetPackageStartTime(int time) { this->start_time = time; }

};

#endif
