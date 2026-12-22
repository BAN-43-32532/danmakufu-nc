#include "StgUserExtendScene.hpp"
import std;
import dnc.engine.stg.controller;
import dnc.engine.script.stg_control_bindings;

#include "StgStageScript.hpp"
#include "StgSystem.hpp"

// StgUserExtendScene
namespace {
using Extension = engine::stg::Extension;
using Step = engine::stg::ExtensionStep;
using Choice = engine::stg::Choice;
static_assert(int(Choice::cancel)==StgControlScript::RESULT_CANCEL && int(Choice::save)==StgControlScript::RESULT_SAVE_REPLAY);
void release_scene(Step op, StgStageController* stage, ref_count_ptr<StgUserExtendSceneScriptManager>& manager)
{
    if (op == Step::finalize) engine::stg::finish_extension(manager);
    if (op == Step::leave && stage) stage->GetScriptManagerP()->RequestEventAll(StgStageScript::EV_PAUSE_LEAVE);
}
}
StgUserExtendScene::StgUserExtendScene(StgSystemController* controller, Extension kind)
    : kind_(kind), systemController_(controller) {}
StgUserExtendScene::~StgUserExtendScene()
{
}
void StgUserExtendScene::_InitializeTransitionTexture()
{
	//画面キャプチャ
	StgStageController* stageController = systemController_->GetStageController();
	if (stageController != NULL)
		stageController->RenderToTransitionTexture();
}
void StgUserExtendScene::_InitializeScript(std::wstring path, int type)
{
    if (scriptManager_ != NULL && !engine::stg::launch(scriptManager_, {path, type}))
        systemController_->GetSystemInformation()->SetError(scriptManager_->LoadError());
}
void StgUserExtendScene::_CallScriptMainLoop()
{
	if (scriptManager_ == NULL)
		return;
	scriptManager_->Work();
}
void StgUserExtendScene::_AddRelativeManager()
{
	if (scriptManager_ == NULL)
		return;
	ref_count_ptr<ScriptManager> scriptManager = scriptManager_;

	StgStageController* stageController = systemController_->GetStageController();
	if (stageController != NULL) {
		ref_count_ptr<ScriptManager> stageScriptManager = stageController->GetScriptManagerR();
		if (stageScriptManager != NULL)
			ScriptManager::AddRelativeScriptManagerMutual(scriptManager, stageScriptManager);
	}

	StgPackageController* packageController = systemController_->GetPackageController();
	if (packageController != NULL) {
		ref_count_ptr<ScriptManager> packageScriptManager = packageController->GetScriptManager();
		if (packageScriptManager != NULL)
			ScriptManager::AddRelativeScriptManagerMutual(scriptManager, packageScriptManager);
	}
}

void StgUserExtendScene::Work()
{
    if (scriptManager_ == NULL) return;
    auto active = scriptManager_;
    _CallScriptMainLoop();
    if (active != scriptManager_) return;
    auto value = scriptManager_->GetResultValue();
    if (!scriptManager_->IsRealValue(value)) return;
    auto info = systemController_->GetSystemInformation();
    auto* stage = systemController_->GetStageController();
    info->resolve_extension(kind_, stage ? stage->GetStageInformation().GetPointer() : nullptr,
        info->IsPackageMode(), value.as_real(), [&](Step op) {
            if (op == Step::go_end) systemController_->TransStgEndScene();
            else if (op == Step::go_save) systemController_->TransReplaySaveScene();
            else if (op == Step::reset_input) EDirectInput::GetInstance()->ResetInputState();
            else release_scene(op, stage, scriptManager_);
        });
}
void StgUserExtendScene::Render()
{
	if (scriptManager_ == NULL)
		return;
	scriptManager_->Render();
}

void StgUserExtendScene::Start()
{
    auto info = systemController_->GetSystemInformation();
    auto* stage = systemController_->GetStageController();
    info->start_extension(kind_, stage ? stage->GetStageInformation().GetPointer() : nullptr, [&](Step op) {
        switch (op) {
        case Step::enter: if (stage) stage->GetScriptManagerP()->RequestEventAll(StgStageScript::EV_PAUSE_ENTER); break;
        case Step::manager:
            scriptManager_ = NULL;
            scriptManager_ = new StgUserExtendSceneScriptManager(systemController_);
            _AddRelativeManager();
            break;
        case Step::transition: _InitializeTransitionTexture(); break;
        case Step::script:
            _InitializeScript(kind_ == Extension::pause ? info->pause_path :
                kind_ == Extension::end ? info->end_path : info->save_path, int(kind_));
            break;
        default: break;
        }
    });
}
void StgUserExtendScene::Finish()
{
    auto* stage = systemController_->GetStageController();
    systemController_->GetSystemInformation()->finish_extension(kind_,
        stage ? stage->GetStageInformation().GetPointer() : nullptr, scriptManager_ != NULL,
        [&](Step op){ release_scene(op, stage, scriptManager_); });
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
StgPauseScene::~StgPauseScene()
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
StgEndScene::~StgEndScene()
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
StgReplaySaveScene::~StgReplaySaveScene()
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
