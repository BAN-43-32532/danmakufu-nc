#include "GcLibImpl.hpp"
#include "StgScene.hpp"
#include "System.hpp"
#include "../Common/StgPackageController.hpp"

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
	ELogger* logger = ELogger::GetInstance();
	Logger::WriteTop(L"アプリケーション初期化");

	EFileManager* fileManager = EFileManager::CreateInstance();
	fileManager->Initialize();

	EFpsController* fpsController = EFpsController::CreateInstance();

	std::wstring appName = L"東方弾幕風 ph3 ";
	appName += DNH_VERSION;

	DnhConfiguration* config = DnhConfiguration::CreateInstance();
	std::wstring configWindowTitle = config->GetWindowTitle();
	if (configWindowTitle.size() > 0)
		appName = configWindowTitle;

	//マウス表示
	if (!headless && !config->IsMouseVisible())
		WindowUtility::SetMouseVisible(false);

	//DirectX初期化
	EDirectGraphics* graphics = EDirectGraphics::CreateInstance();
	graphics->Initialize();
	HWND hWndMain = headless ? nullptr : graphics->GetWindowHandle();
	if (!headless) {
		WindowLogger::InsertOpenCommandInSystemMenu(hWndMain);
		::SetWindowText(hWndMain, appName.c_str());
		::SetClassLongPtr(hWndMain, GCLP_HICON, (LONG_PTR)LoadIcon(GetApplicationHandle(), MAKEINTRESOURCE(IDI_ICON)));
		ErrorDialog::SetParentWindowHandle(hWndMain);
	}

	ETextureManager* textureManager = ETextureManager::CreateInstance();
	textureManager->Initialize();

	EShaderManager* shaderManager = EShaderManager::CreateInstance();
	shaderManager->Initialize();

	EMeshManager* meshManager = EMeshManager::CreateInstance();
	meshManager->Initialize();

	EDxTextRenderer* textRenderer = EDxTextRenderer::CreateInstance();
	textRenderer->Initialize();

	EDirectSoundManager* soundManager = EDirectSoundManager::CreateInstance();
	soundManager->Initialize(hWndMain, headless);

	EDirectInput* input = EDirectInput::CreateInstance();
	if (!input->Initialize(hWndMain)) return false;

	ETaskManager* taskManager = ETaskManager::CreateInstance();
	taskManager->Initialize();

	gstd::ref_count_ptr<gstd::TaskInfoPanel> panelTask = new gstd::TaskInfoPanel();
	bool bAddTaskPanel = logger->AddPanel(panelTask, L"Task");
	if (bAddTaskPanel)
		taskManager->SetInfoPanel(panelTask);

	gstd::ref_count_ptr<directx::TextureInfoPanel> panelTexture = new directx::TextureInfoPanel();
	bool bTexturePanel = logger->AddPanel(panelTexture, L"Texture");
	if (bTexturePanel)
		textureManager->SetInfoPanel(panelTexture);

	gstd::ref_count_ptr<directx::DxMeshInfoPanel> panelMesh = new directx::DxMeshInfoPanel();
	bool bMeshPanel = logger->AddPanel(panelMesh, L"Mesh");
	if (bMeshPanel)
		meshManager->SetInfoPanel(panelMesh);

	gstd::ref_count_ptr<directx::SoundInfoPanel> panelSound = new directx::SoundInfoPanel();
	bool bSoundPanel = logger->AddPanel(panelSound, L"Sound");
	if (bSoundPanel)
		soundManager->SetInfoPanel(panelSound);

	gstd::ref_count_ptr<gstd::ScriptCommonDataInfoPanel> panelCommonData = logger->GetScriptCommonDataInfoPanel();
	logger->AddPanel(panelCommonData, L"Common Data");

	gstd::ref_count_ptr<ScriptInfoPanel> panelScript = new ScriptInfoPanel();
	logger->AddPanel(panelScript, L"Script");

	if (!headless && config->IsLogWindow()) {
		logger->LoadState();
		logger->SetWindowVisible(true);
	}

	SystemController* systemController = SystemController::CreateInstance();
	systemController->Reset();

	Logger::WriteTop(L"アプリケーション初期化完了");

	return true;
}
bool EApplication::_Loop()
{
	ELogger* logger = ELogger::GetInstance();
	ETaskManager* taskManager = ETaskManager::GetInstance();
	EFpsController* fpsController = EFpsController::GetInstance();
	EDirectGraphics* graphics = EDirectGraphics::GetInstance();

	HWND hWndFocused = headless ? nullptr : ::GetForegroundWindow();
	HWND hWndGraphics = graphics->GetWindowHandle();
	HWND hWndLogger = ELogger::GetInstance()->GetWindowHandle();
	if (!headless && hWndFocused != hWndGraphics && hWndFocused != hWndLogger) {
		//非アクティブ時は動作しない
		::Sleep(10);
		return true;
	}

	EDirectInput* input = EDirectInput::GetInstance();
	if (!headless) {
		fpsController->BeginFrame();
		input->Update();
	} else {
		input->ClearKeyState();
		if (auto it = keys.find(frames); it != keys.end()) input->GetVirtualKey(it->second)->SetKeyState(KEY_PULL);
		if (auto it = keys.find(frames + 1); it != keys.end()) input->GetVirtualKey(it->second)->SetKeyState(KEY_PUSH);
	}
	if (input->GetKeyState(DIK_LCONTROL) == KEY_HOLD && input->GetKeyState(DIK_LSHIFT) == KEY_HOLD && input->GetKeyState(DIK_R) == KEY_PUSH) {
		//リセット
		SystemController* systemController = SystemController::CreateInstance();
		systemController->Reset();
	}

	taskManager->CallWorkFunction();

	if (!headless && !fpsController->IsSkip()) {
		graphics->BeginScene();
		taskManager->CallRenderFunction();
		graphics->EndScene();
	}

	EDirectSoundManager::GetInstance()->Update();
	if (headless) {
		++frames;
		if (!stage_limit && frames < frame_limit && IsRun()) return true;
		auto task = taskManager->GetTask(typeid(PStgSystemController));
		auto* stg = dynamic_cast<StgSystemController*>(task.GetPointer());
		auto* package = stg ? stg->GetPackageController() : nullptr;
		auto info = stg ? stg->GetSystemInformation() : ref_count_ptr<StgSystemInformation>();
		auto* stage = stg ? stg->GetStageController() : nullptr;
		auto data = stage ? stage->GetStageInformation() : ref_count_ptr<StgStageInformation>();
		bool replay = data != NULL && data->IsReplay();
		int stage_frames = replay ? data->GetCurrentFrame() : 0;
		// Package scripts may start temporary stages before activating a replay.
		if (stage) keys.clear();
		if (replay && !info->IsError() && stage_frames > sampled_frame) {
			sampled_frame = stage_frames;
			max_shots = std::max(max_shots, stage->GetShotManager()->GetShotCountAll());
			// FNV-1a over the live virtual keys (left through user2), once per stage frame.
			for (int key = EDirectInput::KEY_LEFT; key <= EDirectInput::KEY_USER2; ++key)
				input_hash = (input_hash ^ input->GetVirtualKeyState(key)) * 1099511628211ULL;
		}
		bool ended = !IsRun() || (replay && data->IsEnd());
		bool failed = info == NULL || info->IsError();
		if (stage_limit && !failed && !ended && stage_frames < stage_limit &&
			frames - stage_frames < frame_limit) return true;
		exit_code = failed || (stage_limit && (!replay || !stage_frames || (!ended && stage_frames < stage_limit)));
		double life = 0;
		if (stage && !failed) {
			auto player = stage->GetPlayerObject();
			if (player != NULL) life = player->GetLife();
		}
		auto [created, played] = EDirectSoundManager::GetInstance()->voice_counts();
		auto summary = StringUtility::Format(
			L"headless frames=%d scene=%d package_objects=%d script_threads=%d state=%ls replay=%d stage=%d "
			L"stage_frames=%d score=%lld graze=%lld life=%g max_shots=%d audio_voices_created=%llu "
			L"audio_voices_played=%llu elapsed_ms=%lu",
			frames, info != NULL ? info->GetScene() : -1, package ? package->GetMainObjectManager()->GetAliveObjectCount() : 0,
			stage && !failed ? stage->GetScriptManagerP()->GetAllScriptThreadCount() :
				package ? package->GetScriptManager()->GetAllScriptThreadCount() : 0,
			exit_code ? L"error" : ended ? L"ended" : L"running", replay, data != NULL ? data->GetStageIndex() : -1,
			stage_frames, data != NULL ? data->GetScore() : 0, data != NULL ? data->GetGraze() : 0, life,
			max_shots, created, played, timeGetTime() - started);
		if (replay && package) {
			auto recording = package->GetPackageInformation()->GetReplayInformation();
			if (recording != NULL) summary += L" replay_file=" + PathProperty::GetFileName(recording->GetPath());
			summary += StringUtility::Format(L" seed=%d input_hash=%016llx paused=%d",
				data->GetMersenneTwister()->GetSeed(), input_hash, data->IsPause());
		}
		Logger::WriteTop(summary);
		printf("%ls\n", summary.c_str());
		fflush(stdout);
		return false;
	}

	//ログ関連
	SYSTEMTIME time;
	GetLocalTime(&time);
	std::wstring fps = StringUtility::Format(L"Work：%.2ffps、Draw：%.2ffps",
		fpsController->GetCurrentWorkFps(),
		fpsController->GetCurrentRenderFps());
	logger->SetInfo(0, L"fps", fps);

	int widthConfig = graphics->GetConfigData().GetScreenWidth();
	int heightConfig = graphics->GetConfigData().GetScreenHeight();
	int widthScreen = widthConfig * graphics->GetScreenWidthRatio();
	int heightScreen = heightConfig * graphics->GetScreenHeightRatio();

	std::wstring screen = StringUtility::Format(L"width：%d/%d、height：%d/%d",
		widthScreen, widthConfig,
		heightScreen, heightConfig);
	logger->SetInfo(1, L"screen", screen);

	logger->SetInfo(2, L"font cache",
		StringUtility::Format(L"%d", EDxTextRenderer::GetInstance()->GetCacheCount()));

	//高速動作
	int fastModeKey = fpsController->GetFastModeKey();
	if (input->GetKeyState(fastModeKey) == KEY_HOLD) {
		if (!fpsController->IsFastMode())
			fpsController->SetFastMode(true);
	} else if (input->GetKeyState(fastModeKey) == KEY_PULL || input->GetKeyState(fastModeKey) == KEY_FREE) {
		if (fpsController->IsFastMode())
			fpsController->SetFastMode(false);
	}
	// Post-Present maintenance slot. No retirement queue until the renderer migration.
	fpsController->Wait([] { return false; });
	return true;
}
bool EApplication::_Finalize()
{
	Logger::WriteTop(L"アプリケーション終了処理開始");
	SystemController::DeleteInstance();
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

	ELogger* logger = ELogger::GetInstance();
	if (!headless) logger->SaveState();

	Logger::WriteTop(L"アプリケーション終了処理完了");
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
	int screenMode = dnhConfig->GetScreenMode();
	int windowSize = dnhConfig->GetWindowSize();

	bool bUserSize = screenWidth != 640 || screenHeight != 480;
	if (!bUserSize) {
		if (windowSize == DnhConfiguration::WINDOW_SIZE_640x480 && screenWidth > 640)
			windowSize = DnhConfiguration::WINDOW_SIZE_800x600;
		if (windowSize == DnhConfiguration::WINDOW_SIZE_800x600 && screenWidth > 800)
			windowSize = DnhConfiguration::WINDOW_SIZE_960x720;
		if (windowSize == DnhConfiguration::WINDOW_SIZE_960x720 && screenWidth > 960)
			windowSize = DnhConfiguration::WINDOW_SIZE_1280x960;
		if (windowSize == DnhConfiguration::WINDOW_SIZE_1280x960 && screenWidth > 1280)
			windowSize = DnhConfiguration::WINDOW_SIZE_1600x1200;
		if (windowSize == DnhConfiguration::WINDOW_SIZE_1600x1200 && screenWidth > 1600)
			windowSize = DnhConfiguration::WINDOW_SIZE_1920x1200;
	}

	bool bShowWindow = screenMode == DirectGraphics::SCREENMODE_FULLSCREEN || windowSize == DnhConfiguration::WINDOW_SIZE_640x480;

	DirectGraphicsConfig dxConfig;
	dxConfig.SetScreenWidth(screenWidth);
	dxConfig.SetScreenHeight(screenHeight);
	bool headless = EApplication::GetInstance()->headless;
	dxConfig.SetShowWindow(!headless && bShowWindow);
	if (headless) return DirectGraphics::Initialize(nullptr, dxConfig);
	bool res = DirectGraphicsPrimaryWindow::Initialize(dxConfig);

	int wWidth = ::GetSystemMetrics(SM_CXFULLSCREEN);
	int wHeight = ::GetSystemMetrics(SM_CYFULLSCREEN);
	bool bFullScreenEnable = screenWidth <= wWidth && screenHeight <= wHeight;

	//コンフィグ反映
	if (screenMode == DirectGraphics::SCREENMODE_FULLSCREEN && bFullScreenEnable) {
		ChangeScreenMode();
	} else {
		if (windowSize != DnhConfiguration::WINDOW_SIZE_640x480 || bUserSize) {
			int width = screenWidth;
			int height = screenHeight;
			if (!bUserSize) {
				switch (windowSize) {
				case DnhConfiguration::WINDOW_SIZE_800x600:
					width = 800;
					height = 600; // + ::GetSystemMetrics(SM_CXEDGE) + 10 ; + ::GetSystemMetrics(SM_CXEDGE) + 10 ;
					break;
				case DnhConfiguration::WINDOW_SIZE_960x720:
					width = 960;
					height = 720; // + ::GetSystemMetrics(SM_CXEDGE) + 10 ; + ::GetSystemMetrics(SM_CXEDGE) + 10 ;
					break;
				case DnhConfiguration::WINDOW_SIZE_1280x960:
					width = 1280;
					height = 960; // + ::GetSystemMetrics(SM_CXEDGE) + 10 ; + ::GetSystemMetrics(SM_CXEDGE) + 10 ;
					break;
				case DnhConfiguration::WINDOW_SIZE_1600x1200:
					width = 1600;
					height = 1200; // + ::GetSystemMetrics(SM_CXEDGE) + 10 ; + ::GetSystemMetrics(SM_CXEDGE) + 10 ;
					break;
				case DnhConfiguration::WINDOW_SIZE_1920x1200:
					width = 1920;
					height = 1200; // + ::GetSystemMetrics(SM_CXEDGE) + 10 ; + ::GetSystemMetrics(SM_CXEDGE) + 10 ;
					break;
				}
			}

			double ratioWH = (double)screenWidth / (double)screenHeight;
			if (width > wWidth)
				width = wWidth;
			height = (double)width / ratioWH;

			double ratioHW = (double)screenHeight / (double)screenWidth;
			if (height > wHeight)
				height = wHeight;
			width = (double)height / ratioHW;

			int tw = ::GetSystemMetrics(SM_CXEDGE) + 10 + GetSystemMetrics(SM_CXBORDER) + GetSystemMetrics(SM_CXDLGFRAME);
			int th = ::GetSystemMetrics(SM_CYEDGE) + 10 + GetSystemMetrics(SM_CYBORDER) + GetSystemMetrics(SM_CYDLGFRAME) + GetSystemMetrics(SM_CYCAPTION);
			width += tw;
			height += th;

			SetBounds(0, 0, width, height);
			MoveWindowCenter();
		}
	}
	SetWindowVisible(true);

	return res;
}
void EDirectGraphics::SetRenderStateFor2D(int blend)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetBlendMode(blend);
	graphics->SetZBufferEnable(false);
	graphics->SetZWriteEnalbe(false);
}
LRESULT EDirectGraphics::_WindowProcedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg) {
	case WM_SYSCOMMAND:
		int nId = wParam & 0xffff;
		if (nId == WindowLogger::MENU_ID_OPEN)
			ELogger::GetInstance()->ShowLogWindow();
		break;
	}
	return DirectGraphicsPrimaryWindow::_WindowProcedure(hWnd, uMsg, wParam, lParam);
}
