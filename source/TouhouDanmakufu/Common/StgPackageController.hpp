#ifndef __TOUHOUDANMAKUFU_DNHSTG_PACKAGECONTROLLER__
#define __TOUHOUDANMAKUFU_DNHSTG_PACKAGECONTROLLER__

#include "StgCommon.hpp"
import dnc.engine.stg.session;
#include "StgPackageScript.hpp"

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
	std::shared_ptr<StgPackageInformation> GetPackageInformation() { return infoPackage_; }

	ref_count_ptr<StgPackageScriptManager> GetScriptManager() { return scriptManager_; }
	ref_count_ptr<DxScriptObjectManager> GetMainObjectManager() { return scriptManager_->GetObjectManager(); }

private:
	StgSystemController* systemController_;
	std::shared_ptr<StgPackageInformation> infoPackage_;
	ref_count_ptr<StgPackageScriptManager> scriptManager_;
};

#endif
