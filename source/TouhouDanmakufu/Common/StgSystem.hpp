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
import dnc.engine.stg.system;
class StgSystemController;
using StgSystemRuntime = engine::stg::SystemController<StgSystemController,StgStageController,StgPackageController,StgEndScene,StgReplaySaveScene,StgStageInformation>;
class StgSystemController : public TaskBase, public StgSystemRuntime {
public:
 enum { TASK_PRI_WORK=4,TASK_PRI_RENDER=4 };
 using StgSystemRuntime::StartStgScene;
 void Start(std::shared_ptr<ScriptInformation> infoPlayer,std::shared_ptr<ReplayInformation> infoReplay);
 void Work();
 void Render();
 void RenderScriptObject();
 void RenderScriptObject(int priMin,int priMax);
 void StartStgScene(std::shared_ptr<StgStageStartData> startData);
 std::shared_ptr<ReplayInformation> CreateReplayInformation();
protected:
 virtual void DoEnd()=0;
 virtual void DoRetry()=0;
};
#endif
