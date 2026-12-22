#include "System.hpp"
import std;
#include "ScriptSelectScene.hpp"
#include "StgScene.hpp"
#include "TitleScene.hpp"

/**********************************************************
//SystemController
**********************************************************/
SystemController::SystemController()
{
	sceneManager_ = new SceneManager();
	transitionManager_ = new TransitionManager();
	infoSystem_ = new SystemInformation();

	//常駐タスク登録
	ETaskManager* taskManager = ETaskManager::GetInstance();
	ref_count_ptr<SystemResidentTask> task = new SystemResidentTask();
	taskManager->AddTask(task);
	taskManager->AddRenderFunction(TTaskFunction<SystemResidentTask>::Create(task, &SystemResidentTask::RenderFps),
		SystemResidentTask::TASK_PRI_RENDER_FPS);
}
SystemController::~SystemController()
{
	transitionManager_ = NULL;
	sceneManager_ = NULL;
}
void SystemController::Reset()
{
	EFileManager* fileManager = EFileManager::GetInstance();
	fileManager->ResetArchiveFile();

	DnhConfiguration* config = DnhConfiguration::CreateInstance();
	std::wstring pathPackageScript = config->GetPackageScriptPath();
	if (pathPackageScript.size() == 0) {
		infoSystem_->UpdateFreePlayerScriptInformationList();
		sceneManager_->TransTitleScene();
	} else {
		std::wstring error;
        auto info = ScriptInformation::CreateScriptInformation(gstd::client_services(),pathPackageScript,false,&error);
        if (info == NULL) return ShowErrorDialog(error.empty() ? ErrorUtility::GetFileNotFoundErrorMessage(pathPackageScript) : error);
        sceneManager_->TransPackageScene(info, true);
	}
}
void SystemController::ClearTaskWithoutSystem()
{
	std::set<const std::type_info*> listInfo;
	listInfo.insert(&typeid(SystemTransitionEffectTask));
	listInfo.insert(&typeid(SystemResidentTask));

	ETaskManager* taskManager = ETaskManager::GetInstance();
	taskManager->RemoveTaskWithoutTypeInfo(listInfo);
}
void SystemController::ShowErrorDialog(std::wstring msg)
{
	if (static_cast<EApplication*>(Application::GetBase())->headless)
	    return gstd::RuntimeFailure::report(std::move(msg));
	HWND hParent = EDirectGraphics::GetInstance()->GetAttachedWindowHandle();
	ErrorDialog dialog(hParent);
	dialog.ShowModal(msg);
}

/**********************************************************
//SceneManager
**********************************************************/
SceneManager::SceneManager()
{
}
SceneManager::~SceneManager()
{
}
void SceneManager::TransTitleScene()
{
	EDirectInput* input = EDirectInput::GetInstance();
	input->ClearKeyState();

	TransitionManager* transitionManager = SystemController::GetInstance()->GetTransitionManager();
	transitionManager->DoFadeOut();
	SystemController::GetInstance()->ClearTaskWithoutSystem();

	ETaskManager* taskManager = ETaskManager::GetInstance();
	ref_count_ptr<TitleScene> task = new TitleScene();
	taskManager->AddTask(task);
	taskManager->AddWorkFunction(TTaskFunction<TitleScene>::Create(task, &TitleScene::Work),
		TitleScene::TASK_PRI_WORK);
	taskManager->AddRenderFunction(TTaskFunction<TitleScene>::Create(task, &TitleScene::Render),
		TitleScene::TASK_PRI_RENDER);
}
void SceneManager::TransScriptSelectScene(int type)
{
	EDirectInput* input = EDirectInput::GetInstance();
	input->ClearKeyState();

	TransitionManager* transitionManager = SystemController::GetInstance()->GetTransitionManager();
	transitionManager->DoFadeOut();
	SystemController::GetInstance()->ClearTaskWithoutSystem();

	ETaskManager* taskManager = ETaskManager::GetInstance();
	ref_count_ptr<ScriptSelectScene> task = new ScriptSelectScene();
	taskManager->AddTask(task);
	taskManager->AddWorkFunction(TTaskFunction<ScriptSelectScene>::Create(task, &ScriptSelectScene::Work),
		ScriptSelectScene::TASK_PRI_WORK);
	taskManager->AddRenderFunction(TTaskFunction<ScriptSelectScene>::Create(task, &ScriptSelectScene::Render),
		ScriptSelectScene::TASK_PRI_RENDER);

	ref_count_ptr<ScriptSelectModel> model = NULL;
	if (type == ScriptSelectScene::TYPE_SINGLE
		|| type == ScriptSelectScene::TYPE_PLURAL
		|| type == ScriptSelectScene::TYPE_STAGE
		|| type == ScriptSelectScene::TYPE_PACKAGE
		|| type == ScriptSelectScene::TYPE_DIR
		|| type == ScriptSelectScene::TYPE_ALL) {
		std::wstring dir = EPathProperty::GetStgScriptRootDirectory();
		SystemInformation* systemInfo = SystemController::GetInstance()->GetSystemInformation();
		if (type == ScriptSelectScene::TYPE_DIR)
			dir = systemInfo->GetLastScriptSearchDirectory();
		ScriptSelectFileModel* fileModel = new ScriptSelectFileModel(type, dir);
		std::wstring pathWait = systemInfo->GetLastSelectedScriptPath();
		fileModel->SetWaitPath(pathWait);
		model = fileModel;
	}
	task->SetModel(model);
}
void SceneManager::TransScriptSelectScene_All()
{
	TransScriptSelectScene(ScriptSelectScene::TYPE_ALL);
}
void SceneManager::TransScriptSelectScene_Single()
{
	TransScriptSelectScene(ScriptSelectScene::TYPE_SINGLE);
}
void SceneManager::TransScriptSelectScene_Plural()
{
	TransScriptSelectScene(ScriptSelectScene::TYPE_PLURAL);
}
void SceneManager::TransScriptSelectScene_Stage()
{
	TransScriptSelectScene(ScriptSelectScene::TYPE_STAGE);
}
void SceneManager::TransScriptSelectScene_Package()
{
	TransScriptSelectScene(ScriptSelectScene::TYPE_PACKAGE);
}
void SceneManager::TransScriptSelectScene_Directory()
{
	TransScriptSelectScene(ScriptSelectScene::TYPE_DIR);
}
void SceneManager::TransScriptSelectScene_Last()
{
	int type = SystemController::GetInstance()->GetSystemInformation()->GetLastSelectScriptSceneType();
	TransScriptSelectScene(type);
}
void SceneManager::TransStgScene(std::shared_ptr<ScriptInformation> infoMain, std::shared_ptr<ScriptInformation> infoPlayer, std::shared_ptr<ReplayInformation> infoReplay)
{
	EDirectInput* input = EDirectInput::GetInstance();
	input->ClearKeyState();

	//STGシーン初期化
	std::shared_ptr<StgSystemInformation> infoStgSystem = std::make_unique<StgSystemInformation>();
	infoStgSystem->SetMainScriptInformation(infoMain);
	ref_count_ptr<StgSystemController> task = new EStgSystemController();

	//STGタスク初期化
	ETaskManager* taskManager = ETaskManager::GetInstance();
	task->Initialize(infoStgSystem);
	task->Start(infoPlayer, infoReplay);
	if (infoStgSystem->IsError()) {
	    auto error = infoStgSystem->GetErrorMessage();
	    Logger::WriteError(error);
	    SystemController::GetInstance()->ShowErrorDialog(error);
	    if (!ErrorDialog::headless) TransScriptSelectScene_Last();
	    return;
	}

	//タスククリア
	TransitionManager* transitionManager = SystemController::GetInstance()->GetTransitionManager();
	transitionManager->DoFadeOut();
	SystemController::GetInstance()->ClearTaskWithoutSystem();

	//STGタスク登録
	taskManager->AddTask(task);
	taskManager->AddWorkFunction(TTaskFunction<StgSystemController>::Create(task, &StgSystemController::Work),
		StgSystemController::TASK_PRI_WORK);
	taskManager->AddRenderFunction(TTaskFunction<StgSystemController>::Create(task, &StgSystemController::Render),
		StgSystemController::TASK_PRI_RENDER);
}

void SceneManager::TransStgScene(std::shared_ptr<ScriptInformation> infoMain, std::shared_ptr<ReplayInformation> infoReplay)
{
	std::wstring replayPlayerID = infoReplay->GetPlayerScriptID();
	std::wstring replayPlayerScriptFileName = infoReplay->GetPlayerScriptFileName();

	//自機を検索
	std::shared_ptr<ScriptInformation> infoPlayer;
	std::vector<std::shared_ptr<ScriptInformation>> listPlayer;
	std::vector<std::wstring> listPlayerPath = infoMain->GetPlayerList();
	if (listPlayerPath.size() == 0) {
		listPlayer = SystemController::GetInstance()->GetSystemInformation()->GetFreePlayerScriptInformationList();
	} else {
		listPlayer = infoMain->CreatePlayerScriptInformationList(gstd::client_services());
	}

	for (int iPlayer = 0; iPlayer < listPlayer.size(); iPlayer++) {
		std::shared_ptr<ScriptInformation> tInfo = listPlayer[iPlayer];
		if (tInfo->GetID() != replayPlayerID)
			continue;
		std::wstring tPlayerScriptFileName = PathProperty::GetFileName(tInfo->GetScriptPath());
		if (tPlayerScriptFileName != replayPlayerScriptFileName)
			continue;

		infoPlayer = tInfo;
		break;
	}

	if (infoPlayer == NULL) {
		std::wstring log = StringUtility::Format(L"Player script not found: [%s]", PathProperty::ReduceModuleDirectory(replayPlayerScriptFileName).c_str());
		Logger::WriteError(log);
		SystemController::GetInstance()->ShowErrorDialog(log);
		if (!ErrorDialog::headless) TransScriptSelectScene_Last();
		return;
	}

	TransStgScene(infoMain, infoPlayer, infoReplay);
}
void SceneManager::TransPackageScene(std::shared_ptr<ScriptInformation> infoMain, bool bOnlyPackage)
{
	EDirectInput* input = EDirectInput::GetInstance();
	input->ClearKeyState();

	//STGシーン初期化
	std::shared_ptr<StgSystemInformation> infoStgSystem = std::make_unique<StgSystemInformation>();
	infoStgSystem->SetMainScriptInformation(infoMain);
	ref_count_ptr<StgSystemController> task = NULL;
	if (!bOnlyPackage)
		task = new EStgSystemController();
	else
		task = new PStgSystemController();
	task->liveStageSeed = static_cast<EApplication*>(Application::GetBase())->stage_seed;

	//STGタスク初期化
	ETaskManager* taskManager = ETaskManager::GetInstance();
	task->Initialize(infoStgSystem);
	task->Start(NULL, NULL);
	if (infoStgSystem->IsError()) {
	    auto error = infoStgSystem->GetErrorMessage();
	    Logger::WriteError(error);
	    SystemController::GetInstance()->ShowErrorDialog(error);
	    if (bOnlyPackage) Application::GetBase()->End();
	    else if (!ErrorDialog::headless) TransScriptSelectScene_Last();
	    return;
	}

	//タスククリア
	TransitionManager* transitionManager = SystemController::GetInstance()->GetTransitionManager();
	transitionManager->DoFadeOut();
	SystemController::GetInstance()->ClearTaskWithoutSystem();

	//STGタスク登録
	taskManager->AddTask(task);
	taskManager->AddWorkFunction(TTaskFunction<StgSystemController>::Create(task, &StgSystemController::Work),
		StgSystemController::TASK_PRI_WORK);
	taskManager->AddRenderFunction(TTaskFunction<StgSystemController>::Create(task, &StgSystemController::Render),
		StgSystemController::TASK_PRI_RENDER);
}

/**********************************************************
//TransitionManager
**********************************************************/
TransitionManager::TransitionManager()
{
}
TransitionManager::~TransitionManager()
{
}
void TransitionManager::_CreateCurrentSceneTexture()
{
	DirectGraphics* graphics = EDirectGraphics::GetInstance();
	WorkRenderTaskManager* taskManager = ETaskManager::GetInstance();
	TextureManager* textureManager = ETextureManager::GetInstance();
	ref_count_ptr<Texture> texture = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);

	graphics->SetRenderTarget(texture);
	graphics->ClearRenderTarget();
	graphics->BeginScene();
	taskManager->CallRenderFunction();
	graphics->EndScene();
	graphics->SetRenderTarget(NULL);
}
void TransitionManager::_AddTask(ref_count_ptr<TransitionEffect> effect)
{
	WorkRenderTaskManager* taskManager = ETaskManager::GetInstance();
	taskManager->RemoveTask(typeid(SystemTransitionEffectTask));

	ref_count_ptr<SystemTransitionEffectTask> task = new SystemTransitionEffectTask();
	task->SetTransition(effect);
	taskManager->AddTask(task);
	taskManager->AddWorkFunction(TTaskFunction<SystemTransitionEffectTask>::Create(task, &SystemTransitionEffectTask::Work),
		TASK_PRI);
	taskManager->AddRenderFunction(TTaskFunction<SystemTransitionEffectTask>::Create(task, &SystemTransitionEffectTask::Render),
		TASK_PRI);
}
void TransitionManager::DoFadeOut()
{
	if (static_cast<EApplication*>(Application::GetBase())->headless) return;
	TextureManager* textureManager = ETextureManager::GetInstance();
	ref_count_ptr<Texture> texture = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);
	_CreateCurrentSceneTexture();

	ref_count_ptr<TransitionEffect_FadeOut> effect = new TransitionEffect_FadeOut();
	effect->Initialize(10, texture);
	_AddTask(effect);

	EFpsController* fpsController = EFpsController::GetInstance();
	fpsController->SetCriticalFrame();
}

//SystemTransitionEffectTask
void SystemTransitionEffectTask::Work()
{
	TransitionEffectTask::Work();
	if (effect_ != NULL && effect_->IsEnd()) {
		WorkRenderTaskManager* taskManager = ETaskManager::GetInstance();
		taskManager->RemoveTask(this);
		return;
	}
}
void SystemTransitionEffectTask::Render()
{
	TransitionEffectTask::Render();
}

/**********************************************************
//SystemInformation
**********************************************************/
SystemInformation::SystemInformation()
{
	lastTitleSelectedIndex_ = 0;
	dirLastScriptSearch_ = EPathProperty::GetStgScriptRootDirectory();

	lastPlayerSelectIndex_ = 0;
}
SystemInformation::~SystemInformation()
{
}
void SystemInformation::_SearchFreePlayerScript(std::wstring dir)
{
	listFreePlayer_ = ScriptInformation::FindPlayerScriptInformationList(dir);
	for (int iPlayer = 0; iPlayer < listFreePlayer_.size(); iPlayer++) {
		std::shared_ptr<ScriptInformation> info = listFreePlayer_[iPlayer];
		std::wstring path = info->GetScriptPath();
		std::wstring log = StringUtility::Format(L"Player script: [%s]", PathProperty::ReduceModuleDirectory(path).c_str());
		ELogger::WriteTop(log);
	}
}
void SystemInformation::UpdateFreePlayerScriptInformationList()
{
	listFreePlayer_.clear();
	std::wstring dir = EPathProperty::GetPlayerScriptRootDirectory();
	_SearchFreePlayerScript(dir);

	//ソート
	ScriptInformation::SortPlayerList(listFreePlayer_);
}

/**********************************************************
//SystemResidentTask
**********************************************************/
SystemResidentTask::SystemResidentTask()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	int screenWidth = graphics->GetScreenWidth();
	int screenHeight = graphics->GetScreenHeight();

	textFps_.SetFontColorTop(D3DCOLOR_ARGB(255, 160, 160, 255));
	textFps_.SetFontColorBottom(D3DCOLOR_ARGB(255, 64, 64, 255));
	textFps_.SetFontBorderType(directx::DxFont::BORDER_FULL);
	textFps_.SetFontBorderColor(D3DCOLOR_ARGB(255, 255, 255, 255));
	textFps_.SetFontBorderWidth(2);
	textFps_.SetFontSize(14);
	textFps_.SetFontBold(true);
	textFps_.SetMaxWidth(screenWidth - 8);
	textFps_.SetHorizontalAlignment(DxText::ALIGNMENT_RIGHT);
	textFps_.SetPosition(0, screenHeight - 20);
}
SystemResidentTask::~SystemResidentTask()
{
}
void SystemResidentTask::RenderFps()
{
	WorkRenderTaskManager* taskManager = ETaskManager::GetInstance();
	if (taskManager->GetTask(typeid(EStgSystemController)) != NULL)
		return;
	if (taskManager->GetTask(typeid(PStgSystemController)) != NULL)
		return;

	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetBlendMode(DirectGraphics::MODE_BLEND_ALPHA);
	graphics->SetZBufferEnable(false);
	graphics->SetZWriteEnalbe(false);
	graphics->SetFogEnable(false);

	EFpsController* fpsController = EFpsController::GetInstance();
	float fps = fpsController->GetCurrentWorkFps();
	textFps_.SetText(StringUtility::Format(L"%.2ffps", fps));
	textFps_.Render();
}
