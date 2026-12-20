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
class StgPackageScript : public StgControlScript {
public:
	enum {
		TYPE_PACKAGE_MAIN,

		STAGE_STATE_FINISHED,
	};

public:
	StgPackageScript(StgPackageController* packageController);

  using ScriptFn = ::engine::script::ScriptFn;
  [[=ScriptFn{"ClosePackage"}]] void Func_ClosePackage();
  [[=ScriptFn{"InitializeStageScene"}]] void Func_InitializeStageScene();
  [[=ScriptFn{"FinalizeStageScene"}]] void Func_FinalizeStageScene();
  [[=ScriptFn{"StartStageScene"}]] void Func_StartStageScene();
  [[=ScriptFn{"SetStageIndex"}]] void Func_SetStageIndex(int stageIndex);
  [[=ScriptFn{"SetStageMainScript"}]] void Func_SetStageMainScript(std::wstring path);
  [[=ScriptFn{"SetStagePlayerScript"}]] bool Func_SetStagePlayerScript(std::wstring path);
  [[=ScriptFn{"SetStageReplayFile"}]] void Func_SetStageReplayFile(std::wstring pathReplay);
  [[=ScriptFn{"GetStageSceneState", true}]] double Func_GetStageSceneState();
  [[=ScriptFn{"GetStageSceneResult"}]] double Func_GetStageSceneResult();
  [[=ScriptFn{"PauseStageScene"}]] void Func_PauseStageScene(bool bPause);
  [[=ScriptFn{"TerminateStageScene"}]] void Func_TerminateStageScene();

private:
	bool _CheckNextStageExists();
	StgPackageController* packageController_;
};

#endif
