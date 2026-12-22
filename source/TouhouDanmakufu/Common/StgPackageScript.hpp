#ifndef __TOUHOUDANMAKUFU_DNHSTG_PACKAGESCRIPT__
#define __TOUHOUDANMAKUFU_DNHSTG_PACKAGESCRIPT__

#include "StgCommon.hpp"
#include "StgControlScript.hpp"
#include "StgStageController.hpp"

/**********************************************************
//StgPackageScriptManager
**********************************************************/
class StgPackageScript;
class StgPackageScriptManager : public StgControlScriptManager {
public:
	StgPackageScriptManager(StgSystemController* controller);
	virtual ~StgPackageScriptManager();
	virtual void Work();
	virtual void Render();
	virtual ref_count_ptr<ManagedScript> Create(int type);

	ref_count_ptr<DxScriptObjectManager> GetObjectManager() { return objectManager_; }

protected:
	StgSystemController* systemController_;
	ref_count_ptr<DxScriptObjectManager> objectManager_;
};

/**********************************************************
//StgPackageScript
**********************************************************/
struct StgPackagePorts;
import dnc.engine.script.stg_package_bindings;
class StgPackageScript : public StgControlScript, public engine::script::StgPackageBindings<StgPackageScript,StgPackagePorts> {
 friend engine::script::StgPackageBindings<StgPackageScript,StgPackagePorts>;
public:
	enum {
		TYPE_PACKAGE_MAIN,

		STAGE_STATE_FINISHED,
	};

public:
	StgPackageScript(StgPackageController* packageController);


private:
	bool _CheckNextStageExists();
	StgPackageController* packageController_;
};

#endif
