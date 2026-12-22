#include "StgSystem.hpp"
import std;
import dnc.engine.stg.controller;
namespace flow = engine::stg;

#include "StgPackageController.hpp"
#include "StgPlayer.hpp"
#include "StgStageScript.hpp"

/**********************************************************
**********************************************************/
void StgSystemController::Start(std::shared_ptr<ScriptInformation> infoPlayer, std::shared_ptr<ReplayInformation> infoReplay)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	gstd::ref_count_ptr<DxCamera> camera3D = graphics->GetCamera();
	gstd::ref_count_ptr<DxCamera2D> camera2D = graphics->GetCamera2D();

	camera3D->SetProjectionMatrix(384, 448, 10, 2000);
	camera2D->Reset();

	scriptEngineCache_->Clear();

	EDirectInput* input = EDirectInput::GetInstance();
	input->ResetVirtualKeyMap();

    launch_scene(std::move(infoPlayer),std::move(infoReplay),[](auto const& path) {
        EFileManager::GetInstance()->AddArchiveFile(path);
    });
}
void StgSystemController::Work()
{
	if (!infoSystem_)return;
    if (!infoSystem_->IsError()) control([](auto& player) { return player.GetState() == StgPlayerObject::STATE_END; });
	if (auto error = gstd::RuntimeFailure::take(); !error.empty()) {
	    Logger::WriteError(error);
	    infoSystem_->SetError(error);
	}

    using Op = flow::SystemStep;
    infoSystem_->finish_work([&](Op op) {
        switch (op) {
        case Op::clear_sound: DirectSoundManager::GetBase()->Clear(); break;
        case Op::retry: {
            ShaderManager::GetBase()->Clear();
            if (!infoSystem_->IsPackageMode()) return DoRetry();
            retry();
            break;
        }
        case Op::reset: EFileManager::GetInstance()->ResetArchiveFile(); break;
        case Op::show_error: {
            auto error = infoSystem_->GetErrorMessage();
            if (DirectGraphics::GetBase()->windowed()) ErrorDialog::ShowErrorDialog(error);
            else Logger::WriteError(error);
            break;
        }
        case Op::stop: EFpsController::GetInstance()->SetFastModeKey(DIK_LCONTROL); DoEnd(); break;
        default: break;
        }
    });
}
void StgSystemController::Render()
{
    if (!infoSystem_ || infoSystem_->IsError()) return;
    render_scenes([&]{RenderScriptObject();});
	if (auto error = gstd::RuntimeFailure::take(); !error.empty()) {
		DirectGraphics* graphics = DirectGraphics::GetBase();
		gstd::ref_count_ptr<DxCamera2D> camera2D = graphics->GetCamera2D();
		camera2D->SetEnable(false);
		camera2D->Reset();
		Logger::WriteError(error);
		infoSystem_->SetError(error);
	}
}
void StgSystemController::RenderScriptObject()
{
    bool stage = infoSystem_->scene == flow::Scene::stage && stageController_ != NULL;
    if (stage && stageController_->GetStageInformation()->IsPause() && !infoSystem_->IsPackageMode())
        return stageController_->GetPauseManager()->Render();
    int capacity = 0;
    if (stage) capacity = std::max(0, int(stageController_->GetMainObjectManager()->GetRenderBucketCapacity()) - 1);
    if (infoSystem_->IsPackageMode())
        capacity = std::max(capacity, int(packageController_->GetMainObjectManager()->GetRenderBucketCapacity()) - 1);
    infoSystem_->ranges(capacity, [&](flow::PriorityRange r) { RenderScriptObject(r.first, r.last); });
}
void StgSystemController::RenderScriptObject(int priMin, int priMax)
{
	ref_count_ptr<StgStageScriptObjectManager> objectManagerStage = NULL;
	ref_count_ptr<DxScriptObjectManager> objectManagerPackage = NULL;

	int scene = infoSystem_->GetScene();
	bool bPause = false;
	if (scene == StgSystemInformation::SCENE_STG) {
		std::shared_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();
		bPause = infoStage->IsPause();
	}

	bool bValidStage = (scene == StgSystemInformation::SCENE_STG || !infoSystem_->IsPackageMode()) && stageController_ != NULL && !bPause;
	if (bValidStage) {
		objectManagerStage = stageController_->GetMainObjectManager();
		objectManagerStage->PrepareRenderObject();
	}

	if (infoSystem_->IsPackageMode()) {
		objectManagerPackage = packageController_->GetMainObjectManager();
		objectManagerPackage->PrepareRenderObject();
	}


	DirectGraphics* graphics = DirectGraphics::GetBase();
	gstd::ref_count_ptr<DxCamera> camera3D = graphics->GetCamera();
	gstd::ref_count_ptr<DxCamera2D> camera2D = graphics->GetCamera2D();
	double focusRatioX = camera2D->GetRatioX();
	double focusRatioY = camera2D->GetRatioY();
	double focusAngleZ = camera2D->GetAngleZ();
	auto orgFocusPos = camera2D->GetFocusPosition();
	auto focusPos = orgFocusPos;

	std::shared_ptr<StgStageInformation> stageInfo = NULL;
	if (bValidStage) {
		stageInfo = stageController_->GetStageInformation();
		RECT rcStgFrame = stageInfo->GetStgFrameRect();

		using focus_type = decltype(std::declval<DxCamera2D&>().GetFocusPosition());
		gstd::ref_count_ptr<focus_type> pos = new focus_type();
		pos->x = (rcStgFrame.right - rcStgFrame.left) / 2;
		pos->y = (rcStgFrame.bottom - rcStgFrame.top) / 2;
		camera2D->SetResetFocus(pos);

		orgFocusPos = camera2D->GetFocusPosition();
		focusPos = orgFocusPos;
	} else {
		stageInfo = std::make_unique<StgStageInformation>();

		RECT rect;
		ZeroMemory(&rect, sizeof(RECT));
		rect.right = graphics->GetScreenWidth();
		rect.bottom = graphics->GetScreenHeight();

		stageInfo->SetStgFrameRect(rect);
		if (scene != StgSystemInformation::SCENE_STG) {
			orgFocusPos = camera2D->GetFocusPosition();
			focusPos = orgFocusPos;
		}
	}

	RECT rcStgFrame = stageInfo->GetStgFrameRect();
	int stgWidth = rcStgFrame.right - rcStgFrame.left;
	int stgHeight = rcStgFrame.bottom - rcStgFrame.top;
	POINT stgCenter = { rcStgFrame.left + stgWidth / 2, rcStgFrame.top + stgHeight / 2 };
	int invalidPriMin = infoSystem_->GetInvaridRenderPriorityMin();


	std::vector<bool> listShotValidPriority;
	std::vector<bool> listItemValidPriority;
	if (bValidStage) {
		listShotValidPriority = stageController_->GetShotManager()->GetValidRenderPriorityList();
		listItemValidPriority = stageController_->GetItemManager()->GetValidRenderPriorityList();
	}

	focusPos.x -= stgWidth / 2;
	focusPos.y -= stgHeight / 2;

	bool bFogEnable = false;
	D3DCOLOR fogColor = D3DCOLOR_ARGB(255, 255, 255, 255);
	float fogStart = 0;
	float fogEnd = 0;
	if (objectManagerStage != NULL) {
		bFogEnable = objectManagerStage->IsFogEneble();
		fogColor = objectManagerStage->GetFogColor();
		fogStart = objectManagerStage->GetFogStart();
		fogEnd = objectManagerStage->GetFogEnd();
	} else if (objectManagerPackage != NULL) {
		bFogEnable = objectManagerPackage->IsFogEneble();
		fogColor = objectManagerPackage->GetFogColor();
		fogStart = objectManagerPackage->GetFogStart();
		fogEnd = objectManagerPackage->GetFogEnd();
	}

	graphics->SetVertexFog(bFogEnable, fogColor, fogStart, fogEnd);

	camera2D->SetEnable(false);
	camera2D->Reset();
	graphics->ResetViewPort();

	bool bClearZBufferFor2DCoordinate = false;


    using Layer = flow::Layer;
    flow::render_layers(*stageInfo, {priMin, priMax}, [&](Layer layer, int iPri) {
        if (layer == Layer::enter) {
			if (bValidStage && iPri < invalidPriMin)
				graphics->ClearRenderTarget(rcStgFrame);

			double clipNear = camera3D->GetNearClip();
			double clipFar = camera3D->GetFarClip();

			camera2D->SetEnable(true);
			camera2D->SetRatioX(focusRatioX);
			camera2D->SetRatioY(focusRatioY);
			camera2D->SetAngleZ(focusAngleZ);
			camera2D->SetClip(rcStgFrame);
			camera2D->SetFocus(stgCenter.x + focusPos.x, stgCenter.y + focusPos.y);
			camera3D->SetProjectionMatrix(rcStgFrame.right - rcStgFrame.left, rcStgFrame.bottom - rcStgFrame.top, clipNear, clipFar);
			camera3D->UpdateDeviceProjectionMatrix();

			graphics->SetViewPort(rcStgFrame.left, rcStgFrame.top, stgWidth, stgHeight);


			bClearZBufferFor2DCoordinate = false;
		}

		if (layer == Layer::stage && objectManagerStage != NULL && !bPause) {
			ref_count_ptr<Shader> shader = objectManagerStage->GetShader(iPri);
			if (shader != NULL) {
				shader->Begin();
			}

			if (iPri < listShotValidPriority.size() && listShotValidPriority[iPri]) {
				stageController_->GetShotManager()->Render(iPri);
			}
			if (iPri < listItemValidPriority.size() && listItemValidPriority[iPri]) {
				stageController_->GetItemManager()->Render(iPri);
			}

			if(objectManagerStage!=NULL)objectManagerStage->DrawBucket(graphics,iPri,&bClearZBufferFor2DCoordinate);

			if (shader != NULL) {
				shader->End();
			}
		}

		if (layer == Layer::package && objectManagerPackage != NULL) {
			ref_count_ptr<Shader> shader = objectManagerPackage->GetShader(iPri);
			if (shader != NULL) {
				shader->Begin();
			}

			if(objectManagerPackage!=NULL)objectManagerPackage->DrawBucket(graphics,iPri,&bClearZBufferFor2DCoordinate);
			if (shader != NULL) {
				shader->End();
			}
		}

		if (layer == Layer::center) {
			camera2D->SetFocus(stgCenter.x, stgCenter.y);
			camera2D->SetRatio(1);
			camera2D->SetAngleZ(0);
		}
		if (layer == Layer::exit) {
			camera2D->SetEnable(false);
			camera2D->Reset();
			graphics->ResetViewPort();


			bClearZBufferFor2DCoordinate = false;
		}
    });
	camera2D->SetFocus(orgFocusPos.x, orgFocusPos.y);
	camera2D->SetRatioX(focusRatioX);
	camera2D->SetRatioY(focusRatioY);
	camera2D->SetAngleZ(focusAngleZ);

	if (objectManagerStage != NULL)
		objectManagerStage->ClearRenderObject();
	if (objectManagerPackage != NULL)
		objectManagerPackage->ClearRenderObject();
}
void StgSystemController::StartStgScene(std::shared_ptr<StgStageStartData> startData)
{
 EDirectInput::GetInstance()->ClearKeyState();
 enter(startData);
}
std::shared_ptr<ReplayInformation> StgSystemController::CreateReplayInformation()
{
 return record_replay([]{
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return std::bit_cast<flow::ReplayDate>(now);
 });
}
