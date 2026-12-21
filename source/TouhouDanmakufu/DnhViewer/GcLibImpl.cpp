#include "GcLibImpl.hpp"
#include "DebugWindow.hpp"
#include "MainWindow.hpp"

/**********************************************************
//EApplication
**********************************************************/
EApplication::EApplication()
{
}
EApplication::~EApplication()
{
}
bool EApplication::_Initialize()
{
	Logger::WriteTop(L"Initializing application.");

	EFileManager* fileManager = EFileManager::CreateInstance();
	fileManager->Initialize();

	EFpsController* fpsController = EFpsController::CreateInstance();

	EDirectGraphics* graphics = EDirectGraphics::CreateInstance();
	graphics->Initialize();
	HWND hWndMain = MainWindow::GetInstance()->GetWindowHandle();
	// ::SetWindowText(hWndMain, "DnhViewer");
	// ::SetClassLong(hWndMain, GCL_HICON, (LONG)LoadIcon(GetApplicationHandle(), MAKEINTRESOURCE(IDI_ICON)));

	ErrorDialog::SetParentWindowHandle(hWndMain);

	ETextureManager* textureManager = ETextureManager::CreateInstance();
	textureManager->Initialize();

	EShaderManager* shaderManager = EShaderManager::CreateInstance();
	shaderManager->Initialize();

	EMeshManager* meshManager = EMeshManager::CreateInstance();
	meshManager->Initialize();

	EDxTextRenderer* textRenderer = EDxTextRenderer::CreateInstance();
	textRenderer->Initialize();

	EDirectSoundManager* soundManager = EDirectSoundManager::CreateInstance();
	soundManager->Initialize(hWndMain);

	EDirectInput* input = EDirectInput::CreateInstance();
	input->Initialize(hWndMain);

	ETaskManager* taskManager = ETaskManager::CreateInstance();
	taskManager->Initialize();

	// SystemController* systemController = SystemController::CreateInstance();
	// systemController->Reset();

	//常駐タスク登録
	ref_count_ptr<SystemResidentTask> taskResident = new SystemResidentTask();
	taskManager->AddTask(taskResident);
	taskManager->AddRenderFunction(TTaskFunction<SystemResidentTask>::Create(taskResident, &SystemResidentTask::RenderFps),
		SystemResidentTask::TASK_PRI_RENDER_FPS);

	//デバッグタスク登録
	ref_count_ptr<DebugTask> taskDebug = new DebugTask();
	taskManager->AddTask(taskDebug);
	taskManager->AddWorkFunction(TTaskFunction<DebugTask>::Create(taskDebug, &DebugTask::Work),
		DebugTask::TASK_PRI_WORK);

	MainWindow* wndMain = MainWindow::GetInstance();
	::SetForegroundWindow(wndMain->GetWindowHandle());

	Logger::WriteTop(L"Application initialized.");

	return true;
}
bool EApplication::_Loop()
{
	ETaskManager* taskManager = ETaskManager::GetInstance();
	EFpsController* fpsController = EFpsController::GetInstance();
	EDirectGraphics* graphics = EDirectGraphics::GetInstance();

	MainWindow* mainWindow = MainWindow::GetInstance();
	HWND hWndFocused = ::GetForegroundWindow();
	HWND hWndGraphics = mainWindow->GetWindowHandle();
	HWND hWndDebug = mainWindow->GetDebugWindow()->GetWindowHandle();
	if (hWndFocused != hWndGraphics && hWndFocused != hWndDebug) {
		//非アクティブ時は動作しない
		::Sleep(10);
		return true;
	}

	EDirectInput* input = EDirectInput::GetInstance();
	fpsController->WaitForSample([](std::uint64_t) { return false; });
	input->Update();
	fpsController->BeginFrame();
	if (input->GetKeyState(DIK_R) == KEY_PUSH) {
		//リセット
		// SystemController* systemController = SystemController::CreateInstance();
		// systemController->Reset();
	}

	taskManager->CallWorkFunction();

	if (!fpsController->IsSkip()) {
		graphics->BeginScene();
		taskManager->CallRenderFunction();
		graphics->EndScene();
	}

	fpsController->EndFrame();

	//高速動作
	int fastModeKey = fpsController->GetFastModeKey();
	if (input->GetKeyState(fastModeKey) == KEY_HOLD) {
		if (!fpsController->IsFastMode())
			fpsController->SetFastMode(true);
	} else if (input->GetKeyState(fastModeKey) == KEY_PULL) {
		if (fpsController->IsFastMode())
			fpsController->SetFastMode(false);
	}
	return true;
}
bool EApplication::_Finalize()
{
	Logger::WriteTop(L"Finalizing application.");
	MainWindow::GetInstance()->SetStgController(NULL);
	ETaskManager::DeleteInstance();
	EFileManager::GetInstance()->EndLoadThread();
	EDirectInput::DeleteInstance();
	EDirectSoundManager::DeleteInstance();
	EDxTextRenderer::DeleteInstance();
	EMeshManager::DeleteInstance();
	EShaderManager::DeleteInstance();
	ETextureManager::DeleteInstance();
	EDirectGraphics::DeleteInstance();
	EFpsController::DeleteInstance();
	EFileManager::DeleteInstance();


	Logger::WriteTop(L"Application finalized.");
	return true;
}

/**********************************************************
//EDirectGraphics
**********************************************************/
EDirectGraphics::EDirectGraphics()
{
}
EDirectGraphics::~EDirectGraphics()
{
}
bool EDirectGraphics::Initialize()
{
	DnhConfiguration* dnhConfig = DnhConfiguration::GetInstance();
	int screenWidth = dnhConfig->GetScreenWidth();
	int screenHeight = dnhConfig->GetScreenHeight();

	HWND hWndGraph = MainWindow::GetInstance()->GetGraphicsWindow()->GetWindowHandle();
	DirectGraphicsConfig config;
	config.SetScreenWidth(screenWidth);
	config.SetScreenHeight(screenHeight);
	return DirectGraphics::Initialize(hWndGraph, config);
}
void EDirectGraphics::SetRenderStateFor2D(int blend)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetBlendMode(blend);
	graphics->SetZBufferEnable(false);
	graphics->SetZWriteEnalbe(false);
}
