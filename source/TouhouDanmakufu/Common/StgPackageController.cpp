#include "StgPackageController.hpp"
import std;
import dnc.engine.stg.controller;
#include "StgSystem.hpp"

/**********************************************************
//StgPackageController
**********************************************************/
StgPackageController::StgPackageController(StgSystemController* systemController)
{
	systemController_ = systemController;
}
StgPackageController::~StgPackageController()
{
}
void StgPackageController::Initialize()
{
	infoPackage_ = new StgPackageInformation();
	scriptManager_ = new StgPackageScriptManager(systemController_);

	ref_count_ptr<StgSystemInformation> infoSystem = systemController_->GetSystemInformation();
	std::shared_ptr<ScriptInformation> infoScript = infoSystem->GetMainScriptInformation();
	infoPackage_->SetMainScriptInformation(infoScript);

	//メインスクリプト
	std::wstring pathMainScript = infoScript->GetScriptPath();
	ELogger::WriteTop(StringUtility::Format(L"Package script: [%s]", PathProperty::ReduceModuleDirectory(pathMainScript).c_str()));
    if (!engine::stg::launch(scriptManager_, {pathMainScript, StgPackageScript::TYPE_PACKAGE_MAIN}))
        return infoSystem->SetError(scriptManager_->LoadError());

	infoPackage_->SetPackageStartTime(timeGetTime());
}
void StgPackageController::Work()
{
    engine::stg::package_work([&] { scriptManager_->Work(); }, [&] { return scriptManager_->IsHasCloseScliptWork(); });
}
void StgPackageController::Render()
{
	// scriptManager_->Render();
}
void StgPackageController::RenderToTransitionTexture()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	TextureManager* textureManager = ETextureManager::GetInstance();
	ref_count_ptr<Texture> texture = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);

	graphics->SetRenderTarget(texture);
	graphics->BeginScene(true);

	scriptManager_->Render();

	graphics->EndScene();
	graphics->SetRenderTarget(NULL);
}

/**********************************************************
//StgPackageInformation
**********************************************************/
StgPackageInformation::StgPackageInformation() = default;
StgPackageInformation::~StgPackageInformation() = default;
namespace {
auto fresh_stage() -> ref_count_ptr<StgStageStartData>
{
    ref_count_ptr<StgStageStartData> start = new StgStageStartData();
    start->SetStageInformation(new StgStageInformation());
    return start;
}
}
void StgPackageInformation::InitializeStageData() { initialize(fresh_stage()); }
void StgPackageInformation::FinishCurrentStage()
{
    engine::stg::finish_package_stage(*this, fresh_stage);
}
