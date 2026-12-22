#ifndef __TOUHOUDANMAKUFU_DNHSTG_USER_EXTEND_SCENE__
#define __TOUHOUDANMAKUFU_DNHSTG_USER_EXTEND_SCENE__

#include "StgCommon.hpp"
import dnc.engine.stg.session;
#include "StgControlScript.hpp"

/**********************************************************
//StgUserExtendScene
**********************************************************/
class StgUserExtendSceneScriptManager;
class StgUserExtendScene {
public:
	StgUserExtendScene(StgSystemController* controller, engine::stg::Extension kind);
	virtual ~StgUserExtendScene();
	ref_count_ptr<StgUserExtendSceneScriptManager> GetScriptManager() { return scriptManager_; }

	virtual void Work();
	virtual void Render();

	virtual void Start();
	virtual void Finish();

protected:
    engine::stg::Extension kind_;
	void _InitializeTransitionTexture();
	void _InitializeScript(std::wstring path, int type);
	void _CallScriptMainLoop();
	void _AddRelativeManager();

	StgSystemController* systemController_;
	ref_count_ptr<StgUserExtendSceneScriptManager> scriptManager_;
};

/**********************************************************
//StgUserExtendSceneScriptManager
**********************************************************/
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
	virtual ~StgPauseScene();


};

class StgPauseSceneScript : public StgUserExtendSceneScript {
public:
	enum {

	};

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
	virtual ~StgEndScene();


};

/**********************************************************
//StgEndSceneScript
**********************************************************/
class StgEndSceneScript : public StgUserExtendSceneScript {
public:
	enum {

	};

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
	virtual ~StgReplaySaveScene();


};

/**********************************************************
//StgReplaySaveScript
**********************************************************/
class StgReplaySaveScript : public StgUserExtendSceneScript {
public:
	enum {

	};

public:
	StgReplaySaveScript(StgSystemController* controller);
	virtual ~StgReplaySaveScript();
};

#endif
