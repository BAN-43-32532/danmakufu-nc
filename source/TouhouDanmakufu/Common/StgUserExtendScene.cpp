#include "StgUserExtendScene.hpp"
import std;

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
    if (op == Step::finalize && manager != NULL) {
        manager->CallScriptFinalizeAll();
        manager = NULL;
    }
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
	if (scriptManager_ == NULL)
		return;
	_int64 idScript = scriptManager_->LoadScript(path, type);
	scriptManager_->StartScript(idScript);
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
    _CallScriptMainLoop();
    if (scriptManager_ == NULL) return;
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
ref_count_ptr<ManagedScript> StgUserExtendSceneScriptManager::Create(int type)
{
	ref_count_ptr<ManagedScript> res;
	switch (type) {
	case StgUserExtendSceneScript::TYPE_PAUSE_SCENE:
		res = new StgPauseSceneScript(systemController_);
		break;
	case StgUserExtendSceneScript::TYPE_END_SCENE:
		res = new StgEndSceneScript(systemController_);
		break;
	case StgUserExtendSceneScript::TYPE_REPLAY_SCENE:
		res = new StgReplaySaveScript(systemController_);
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
	std::list<ref_count_ptr<ManagedScript>>::iterator itr = listScriptRun_.begin();
	for (; itr != listScriptRun_.end(); itr++) {
		ref_count_ptr<ManagedScript> script = (*itr);
		if (script->IsEventExists("Finalize") && !script->Run("Finalize")) return systemController_->GetSystemInformation()->SetError(script->GetErrorMessage());
	}
}
gstd::value StgUserExtendSceneScriptManager::GetResultValue()
{
	gstd::value res;
	std::list<ref_count_ptr<ManagedScript>>::iterator itr = listScriptRun_.begin();
	for (; itr != listScriptRun_.end(); itr++) {
		ref_count_ptr<ManagedScript> script = (*itr);
		gstd::value v = script->GetResultValue();
		if (v.has_data()) {
			res = v;
			break;
		}
	}
	return res;
}
bool StgUserExtendSceneScriptManager::IsRealValue(gstd::value val)
{
	if (listScriptRun_.size() == 0)
		return false;
	ref_count_ptr<ManagedScript> script = *listScriptRun_.begin();

	bool res = script->IsRealValue(val);
	return res;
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
namespace {
enum class StgPauseFunctionConstants : int {
  marker [[=::engine::script::ScriptConst{"__stgPauseFunction__"}]] = 0,
};
constexpr auto stgPauseFunctionConstants = ::engine::script::collect_constants<StgPauseFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgPauseFunctionConstants.size() == 1);
}  // namespace
StgPauseSceneScript::StgPauseSceneScript(StgSystemController* controller)
	: StgUserExtendSceneScript(controller)
{
	typeScript_ = TYPE_PAUSE_SCENE;
	_AddFunction<stgPauseFunctionConstants>();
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
namespace {
enum class StgEndFunctionConstants : int {
  marker [[=::engine::script::ScriptConst{"__stgEndFunction__"}]] = 0,
};
constexpr auto stgEndFunctionConstants = ::engine::script::collect_constants<StgEndFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgEndFunctionConstants.size() == 1);
}  // namespace
StgEndSceneScript::StgEndSceneScript(StgSystemController* controller)
	: StgUserExtendSceneScript(controller)
{
	typeScript_ = TYPE_END_SCENE;
	_AddFunction<stgEndFunctionConstants>();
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
namespace {
enum class StgReplaySaveFunctionConstants : int {
  marker [[=::engine::script::ScriptConst{"__stgReplaySaveFunction__"}]] = 0,
};
constexpr auto stgReplaySaveFunctionConstants = ::engine::script::collect_constants<StgReplaySaveFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgReplaySaveFunctionConstants.size() == 1);
}  // namespace
StgReplaySaveScript::StgReplaySaveScript(StgSystemController* controller)
	: StgUserExtendSceneScript(controller)
{
	typeScript_ = TYPE_REPLAY_SCENE;
	_AddFunction<stgReplaySaveFunctionConstants>();
}
StgReplaySaveScript::~StgReplaySaveScript()
{
}
