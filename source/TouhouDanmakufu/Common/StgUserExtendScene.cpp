#include "StgUserExtendScene.hpp"
import std;
import dnc.engine.stg.controller;
import dnc.engine.script.stg_control_bindings;

#include "StgStageScript.hpp"
#include "StgSystem.hpp"

// StgUserExtendScene
namespace {
using Extension = engine::stg::Extension;
using Choice = engine::stg::Choice;
static_assert(int(Choice::cancel)==StgControlScript::RESULT_CANCEL && int(Choice::save)==StgControlScript::RESULT_SAVE_REPLAY);
static_assert(StgUserExtendScene::pause_enter == StgStageScript::EV_PAUSE_ENTER);
static_assert(StgUserExtendScene::pause_leave == StgStageScript::EV_PAUSE_LEAVE);
}
void StgUserExtendScene::Work()
{
    tick([] { if (auto* input = EDirectInput::GetInstance()) input->ResetInputState(); });
}
// StgUserExtendSceneScriptManager
StgUserExtendSceneScriptManager::StgUserExtendSceneScriptManager(StgSystemController* controller)
{
	systemController_ = controller;
	objectManager_ = new DxScriptObjectManager();
}
StgUserExtendSceneScriptManager::~StgUserExtendSceneScriptManager()
{
    group_.stop_loading();
}
void StgUserExtendSceneScriptManager::Work()
{
	if (!IsError()) StgControlScriptManager::Work();
	if (IsError()) return systemController_->GetSystemInformation()->SetError(LoadError());
	objectManager_->WorkObject();
}
void StgUserExtendSceneScriptManager::Render()
{
	objectManager_->RenderObject();
}
std::shared_ptr<ManagedScript> StgUserExtendSceneScriptManager::Create(int type)
{
	std::shared_ptr<ManagedScript> res;
	switch (type) {
	case StgUserExtendSceneScript::TYPE_PAUSE_SCENE:
		res = std::make_unique<StgPauseSceneScript>(systemController_);
		break;
	case StgUserExtendSceneScript::TYPE_END_SCENE:
		res = std::make_unique<StgEndSceneScript>(systemController_);
		break;
	case StgUserExtendSceneScript::TYPE_REPLAY_SCENE:
		res = std::make_unique<StgReplaySaveScript>(systemController_);
		break;
	}

	if (res != NULL) {
		res->SetObjectManager(objectManager_);
		res->SetScriptManager(this);
	}

	return res;
}
void StgUserExtendSceneScriptManager::CallScriptFinalizeAll()
{
    auto report = [&](auto const& error) { systemController_->GetSystemInformation()->SetError(error); };
    engine::stg::finalize_scripts(group_.running(), report);
}
gstd::value StgUserExtendSceneScriptManager::GetResultValue()
{
    return engine::stg::first_result(group_.running());
}
bool StgUserExtendSceneScriptManager::IsRealValue(gstd::value val)
{
    auto const& scripts=group_.running();
    return !scripts.empty() && scripts.front()!=NULL && scripts.front()->IsRealValue(val);
}

// StgUserExtendSceneScript
StgUserExtendSceneScript::StgUserExtendSceneScript(StgSystemController* systemController)
	: StgControlScript(systemController)
{
	StgStageController* stageController = systemController_->GetStageController();

	StgStageScriptManager* scriptManager = stageController->GetScriptManagerP();

	mainThreadID_ = scriptManager->GetMainThreadID();
}
StgUserExtendSceneScript::~StgUserExtendSceneScript()
{
}

// StgPauseScene
StgPauseScene::StgPauseScene(StgSystemController* controller)
	: StgUserExtendScene(controller, Extension::pause)
{
}
// StgPauseSceneScript
StgPauseSceneScript::StgPauseSceneScript(StgSystemController* controller)
	: StgUserExtendSceneScript(controller)
{
	typeScript_ = TYPE_PAUSE_SCENE;
	add_function<engine::script::pause_marker>();
}
StgPauseSceneScript::~StgPauseSceneScript()
{
}

//一時停止専用関数：一時停止操作

// StgEndScene
StgEndScene::StgEndScene(StgSystemController* controller)
	: StgUserExtendScene(controller, Extension::end)
{
}
// StgEndSceneScript
StgEndSceneScript::StgEndSceneScript(StgSystemController* controller)
	: StgUserExtendSceneScript(controller)
{
	typeScript_ = TYPE_END_SCENE;
	add_function<engine::script::end_marker>();
}
StgEndSceneScript::~StgEndSceneScript()
{
}

// StgReplaySaveScene
StgReplaySaveScene::StgReplaySaveScene(StgSystemController* controller)
	: StgUserExtendScene(controller, Extension::save)
{
}
// StgReplaySaveScript
StgReplaySaveScript::StgReplaySaveScript(StgSystemController* controller)
	: StgUserExtendSceneScript(controller)
{
	typeScript_ = TYPE_REPLAY_SCENE;
	add_function<engine::script::save_marker>();
}
StgReplaySaveScript::~StgReplaySaveScript()
{
}
