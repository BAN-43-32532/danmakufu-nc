#include "StgScene.hpp"
import std;
#include "System.hpp"

/**********************************************************
//EStgSystemController
**********************************************************/
void EStgSystemController::DoEnd()
{
	::SystemController::GetInstance()->GetSceneManager()->TransScriptSelectScene_Last();
}
void EStgSystemController::DoRetry()
{
	SceneManager* sceneManager = ::SystemController::GetInstance()->GetSceneManager();
	std::shared_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();
	sceneManager->TransStgScene(infoStage->GetMainScriptInformation(), infoStage->GetPlayerScriptInformation(), NULL);
}

/**********************************************************
//PStgSystemController
**********************************************************/
void PStgSystemController::DoEnd()
{
	if (auto window = static_cast<EApplication*>(Application::GetBase())->main_window) ShowWindow(window, SW_HIDE);
	static_cast<EApplication*>(Application::GetBase())->End();
}
void PStgSystemController::DoRetry()
{
	::SystemController::GetInstance()->Reset();
}
