#ifndef __TOUHOUDANMAKUFU_DNHSTG_USER_EXTEND_SCENE__
#define __TOUHOUDANMAKUFU_DNHSTG_USER_EXTEND_SCENE__

#include "StgCommon.hpp"
import dnc.engine.stg.session;
#include "StgControlScript.hpp"

import dnc.engine.stg.system;
class StgUserExtendSceneScriptManager;
class StgUserExtendScene : public engine::stg::ExtensionController<StgSystemController,StgUserExtendSceneScriptManager> {
public:
    using ExtensionController::ExtensionController;
    void Work();
};

class StgUserExtendSceneScript;
class StgUserExtendSceneScriptManager : public StgControlScriptManager {
public:
	StgUserExtendSceneScriptManager(StgSystemController* controller);
	virtual ~StgUserExtendSceneScriptManager();
	virtual void Work();
	virtual void Render();
	virtual std::shared_ptr<ManagedScript> Create(int type);

	void CallScriptFinalizeAll();
	gstd::value GetResultValue();
	bool IsRealValue(gstd::value val);

protected:
	StgSystemController* systemController_;
	ref_count_ptr<DxScriptObjectManager> objectManager_;
};

/**********************************************************
//StgUserExtendSceneScript
**********************************************************/
class StgUserExtendSceneScript : public StgControlScript {
public:
	enum {
		TYPE_PAUSE_SCENE,
		TYPE_END_SCENE,
		TYPE_REPLAY_SCENE,
	};

public:
	StgUserExtendSceneScript(StgSystemController* controller);
	virtual ~StgUserExtendSceneScript();
};

/**********************************************************
//StgPauseScene
**********************************************************/
class StgPauseSceneScript;
class StgPauseScene : public StgUserExtendScene {
public:
	StgPauseScene(StgSystemController* controller);


};

class StgPauseSceneScript : public StgUserExtendSceneScript {
public:
	StgPauseSceneScript(StgSystemController* controller);
	virtual ~StgPauseSceneScript();
};

/**********************************************************
//StgEndScene
**********************************************************/
class StgEndScript;
class StgEndScene : public StgUserExtendScene {
public:
	StgEndScene(StgSystemController* controller);


};

/**********************************************************
//StgEndSceneScript
**********************************************************/
class StgEndSceneScript : public StgUserExtendSceneScript {
public:
	StgEndSceneScript(StgSystemController* controller);
	virtual ~StgEndSceneScript();
};

/**********************************************************
//StgReplaySaveScene
**********************************************************/
class StgReplaySaveScript;
class StgReplaySaveScene : public StgUserExtendScene {
public:
	StgReplaySaveScene(StgSystemController* controller);


};

/**********************************************************
//StgReplaySaveScript
**********************************************************/
class StgReplaySaveScript : public StgUserExtendSceneScript {
public:
	StgReplaySaveScript(StgSystemController* controller);
	virtual ~StgReplaySaveScript();
};

#endif
