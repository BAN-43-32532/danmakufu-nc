#include "StgSystem.hpp"
import std;
namespace flow = engine::stg;
#include "WooMath.hpp"

#include "StgPackageController.hpp"
#include "StgPlayer.hpp"
#include "StgStageScript.hpp"

/**********************************************************
**********************************************************/
StgSystemController::StgSystemController()
{
}
StgSystemController::~StgSystemController()
{
}
void StgSystemController::Initialize(ref_count_ptr<StgSystemInformation> infoSystem)
{
	infoSystem_ = infoSystem;
	commonDataManager_ = new ScriptCommonDataManager(GetCurrentThreadId());
	scriptEngineCache_ = new ScriptEngineCache();
	infoControlScript_ = new StgControlScriptInformation();
}
void StgSystemController::Start(ref_count_ptr<ScriptInformation> infoPlayer, ref_count_ptr<ReplayInformation> infoReplay)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	gstd::ref_count_ptr<DxCamera> camera3D = graphics->GetCamera();
	gstd::ref_count_ptr<DxCamera2D> camera2D = graphics->GetCamera2D();

	camera3D->SetProjectionMatrix(384, 448, 10, 2000);
	camera2D->Reset();

	scriptEngineCache_->Clear();

	EDirectInput* input = EDirectInput::GetInstance();
	input->ResetVirtualKeyMap();

	ref_count_ptr<ScriptInformation> infoMain = infoSystem_->GetMainScriptInformation();

	EFileManager* fileManager = EFileManager::GetInstance();
	std::wstring archiveMain = infoMain->GetArchivePath();
	if (archiveMain.size() > 0)
		fileManager->AddArchiveFile(archiveMain);

	if (infoPlayer != NULL) {
		std::wstring archivePlayer = infoPlayer->GetArchivePath();
		if (archivePlayer.size() > 0) {
			fileManager->AddArchiveFile(archivePlayer);
		}
	}

    infoSystem_->start(infoSystem_->IsPackageMode(), [&](flow::Scene target) {
        if (target == flow::Scene::package) {
            packageController_ = new StgPackageController(this);
            packageController_->Initialize();
            return;
        }
        ref_count_ptr<ReplayInformation::StageData> record;
        if (infoReplay != NULL) {
            record = infoReplay->GetStageData(0);
            if (record == NULL) return infoSystem_->SetError(L"invalid replay stage index");
        }
        ref_count_ptr<StgStageInformation> stage = new StgStageInformation();
        stage->SetMainScriptInformation(infoMain);
        stage->SetPlayerScriptInformation(infoPlayer);
        StartStgScene(stage, record);
    });
}
void StgSystemController::Work()
{
	if (!infoSystem_->IsError()) _ControlScene();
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
            auto package = packageController_->GetPackageInformation();
            auto source = package->retry_source();
            if (source == NULL || source->GetStageInformation() == NULL) {
                infoSystem_->ResetRetry();
                return infoSystem_->SetError(L"missing retry stage");
            }
            auto old = source->GetStageInformation();
            ref_count_ptr<StgStageStartData> start = new StgStageStartData();
            ref_count_ptr<StgStageInformation> stage = new StgStageInformation();
            stage->SetMainScriptInformation(old->GetMainScriptInformation());
            stage->SetPlayerScriptInformation(old->GetPlayerScriptInformation());
            stage->SetStageIndex(old->GetStageIndex());
            start->SetStageInformation(stage);
            package->SetNextStageData(start);
            infoSystem_->ResetRetry();
            StartStgScene(start);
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
    if (infoSystem_->IsError()) return;
    using Op = flow::SystemStep;
    infoSystem_->render([&](Op op) {
        if (op == Op::objects) RenderScriptObject();
        if (op == Op::render_end && endScene_ != NULL) endScene_->Render();
        if (op == Op::render_save && replaySaveScene_ != NULL) replaySaveScene_->Render();
    });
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
		ref_count_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();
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
	auto orgFocusPos = woo::focus(camera2D->GetFocusPosition());
	auto focusPos = orgFocusPos;

	ref_count_ptr<StgStageInformation> stageInfo = NULL;
	if (bValidStage) {
		stageInfo = stageController_->GetStageInformation();
		RECT rcStgFrame = stageInfo->GetStgFrameRect();

		using focus_type = decltype(std::declval<DxCamera2D&>().GetFocusPosition());
		gstd::ref_count_ptr<focus_type> pos = new focus_type();
		pos->x = (rcStgFrame.right - rcStgFrame.left) / 2;
		pos->y = (rcStgFrame.bottom - rcStgFrame.top) / 2;
		camera2D->SetResetFocus(pos);

		orgFocusPos = woo::focus(camera2D->GetFocusPosition());
		focusPos = orgFocusPos;
	} else {
		stageInfo = new StgStageInformation();

		RECT rect;
		ZeroMemory(&rect, sizeof(RECT));
		rect.right = graphics->GetScreenWidth();
		rect.bottom = graphics->GetScreenHeight();

		stageInfo->SetStgFrameRect(rect);
		if (scene != StgSystemInformation::SCENE_STG) {
			orgFocusPos = woo::focus(camera2D->GetFocusPosition());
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
void StgSystemController::_ControlScene()
{
    using Op = flow::SystemStep;
    ref_count_ptr<StgStageInformation> stage;
    infoSystem_->control(infoSystem_->IsPackageMode(), [&](Op op) {
        switch (op) {
        case Op::package:
            packageController_->Work();
            if (packageController_->GetPackageInformation()->IsEnd()) infoSystem_->SetStgEnd();
            break;
        case Op::package_again: packageController_->Work(); break;
        case Op::stage: stageController_->Work(); break;
        case Op::close: stageController_->CloseScene(); break;
        case Op::transition: stageController_->RenderToTransitionTexture(); break;
        case Op::finish: packageController_->GetPackageInformation()->FinishCurrentStage(); break;
        case Op::go_end: TransStgEndScene(); break;
        case Op::end: if (endScene_ != NULL) endScene_->Work(); break;
        case Op::save: if (replaySaveScene_ != NULL) replaySaveScene_->Work(); break;
        default: break;
        }
    }, [&]() -> flow::StageState* {
        if (stageController_ != NULL) stage = stageController_->GetStageInformation();
        return stage.GetPointer();
    }, [&] {
        auto player = stageController_->GetPlayerObject();
        return player != NULL && player->GetState() == StgPlayerObject::STATE_END;
    });
}
void StgSystemController::StartStgScene(ref_count_ptr<StgStageInformation> infoStage, ref_count_ptr<ReplayInformation::StageData> replayStageData)
{
	ref_count_ptr<StgStageStartData> startData = new StgStageStartData();
	startData->SetStageInformation(infoStage);
	startData->SetStageReplayData(replayStageData);
	StartStgScene(startData);
}
void StgSystemController::StartStgScene(ref_count_ptr<StgStageStartData> startData)
{
	EDirectInput* input = EDirectInput::GetInstance();
	input->ClearKeyState();

    infoSystem_->enter_stage([&] {
        stageController_ = new StgStageController(this);
        stageController_->Initialize(startData);
    });
}
void StgSystemController::TransStgEndScene()
{
    infoSystem_->enter_end(stageController_ != NULL && stageController_->GetStageInformation()->IsReplay(), [&] {
        auto replay = CreateReplayInformation();
        if (replay == NULL) return false;
        infoSystem_->SetActiveReplayInformation(replay);
        endScene_ = new StgEndScene(this);
        endScene_->Start();
        return true;
    });
}
void StgSystemController::TransReplaySaveScene()
{
    infoSystem_->enter_save([&] {
        replaySaveScene_ = new StgReplaySaveScene(this);
        replaySaveScene_->Start();
    });
}
ref_count_ptr<ReplayInformation> StgSystemController::CreateReplayInformation()
{
	ref_count_ptr<ReplayInformation> res = new ReplayInformation();

	if (stageController_ == NULL) { infoSystem_->SetError(L"no stage to record"); return {}; }
	ref_count_ptr<StgStageInformation> infoLastStage = stageController_->GetStageInformation();
	if (infoLastStage == NULL || infoLastStage->GetPlayerScriptInformation() == NULL || infoLastStage->GetReplayData() == NULL)
		{ infoSystem_->SetError(L"incomplete replay stage"); return {}; }
    auto player = infoLastStage->GetPlayerScriptInformation();
    flow::ActiveReplay active;
    active.header.player_file = PathProperty::GetFileName(player->GetScriptPath());
    active.header.player_id = player->GetID();
    active.header.player_replay_name = player->GetReplayName();
    if (infoSystem_->IsPackageMode()) {
        auto package = packageController_->GetPackageInformation();
        auto read = [&](auto const& start) -> std::optional<std::pair<int, ref_count_ptr<ReplayInformation::StageData>>> {
            if (start == NULL) { infoSystem_->SetError(L"missing replay stage"); return {}; }
            auto stage = start->GetStageInformation();
            if (stage == NULL || stage->GetReplayData() == NULL)
                { infoSystem_->SetError(L"incomplete replay stage"); return {}; }
            return std::pair{stage->GetStageIndex(), stage->GetReplayData()};
        };
        if (!active.collect(package->GetStageDataList(), read, [&](int id, auto data) { res->SetStageData(id, data); })) return {};
    } else {
        res->SetStageData(0, infoLastStage->GetReplayData());
        active.append(*infoLastStage->GetReplayData());
    }
    SYSTEMTIME now{};
    GetLocalTime(&now);
    static_cast<flow::ReplayHeader&>(*res) = active.finish(infoLastStage->GetScore(), std::bit_cast<flow::ReplayDate>(now));
    return res;
}
void StgSystemController::TerminateScriptAll()
{
    using G = flow::ScriptGroup;
    using flow::terminate_all;
    terminate_all([&](G group, std::wstring const& reason) {
        auto stop = [&](auto* manager) { if (manager) manager->TerminateScriptAll(reason); };
        if (group == G::package && packageController_ != NULL) stop(packageController_->GetScriptManager().GetPointer());
        if (group == G::stage && stageController_ != NULL) stop(stageController_->GetScriptManagerP());
        if (group == G::pause && stageController_ != NULL) {
            auto pause = stageController_->GetPauseManager();
            if (pause != NULL) stop(pause->GetScriptManager().GetPointer());
        }
        if (group == G::end && endScene_ != NULL) stop(endScene_->GetScriptManager().GetPointer());
        if (group == G::save && replaySaveScene_ != NULL) stop(replaySaveScene_->GetScriptManager().GetPointer());
    });
}
StgSystemInformation::StgSystemInformation() : SystemState(EPathProperty::GetStgDefaultScriptDirectory()) {}
StgSystemInformation::~StgSystemInformation() = default;
std::wstring StgSystemInformation::GetErrorMessage() { return errors.text(); }
bool StgSystemInformation::IsPackageMode() { return infoMain_ != NULL && infoMain_->GetType() == ScriptInformation::TYPE_PACKAGE; }
void StgSystemInformation::ResetRetry() { reset_retry(); }
void StgSystemInformation::SetInvaridRenderPriority(int low, int high) { invalid = {low, high}; }
