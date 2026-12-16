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

	DnhConfiguration* config = DnhConfiguration::GetInstance();
  EDirectGraphics*  graphics                  = EDirectGraphics::CreateInstance();
  graphics->session.request                   = backend_request;
  graphics->session.dpi                       = initial_dpi;
  graphics->session.device.prefer_warp        = warp;
  graphics->session.device.enable_debug_layer = warp;
  graphics->session.present                   = present;
  if (!graphics->Initialize(main_window)) return false;
  if (warp_scale > 1) {
    auto& session = graphics->session;
    session.resize(session.width * warp_scale, session.height * warp_scale);
    if (session.failed) return false;
  }
  HWND hWndMain = main_window;
  if (hWndMain) {
		WindowLogger::InsertOpenCommandInSystemMenu(hWndMain);
		auto icon = LoadIcon(GetApplicationHandle(), MAKEINTRESOURCE(IDI_ICON));
		SendMessage(hWndMain, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
		SendMessage(hWndMain, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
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

// Optional WARP diagnostics. Keep draw order and depth contents across readbacks.
static auto dump_projected_layers(GraphicsSession& session, std::wstring const& path) -> void {
  session.prepare_frame();
  auto passes = std::move(session.frame.passes);
  session.frame.passes.clear();
  unsigned index = 0;
  for (auto& pass: passes) {
    auto draws = std::move(pass.draws);
    pass.draws.clear();
    session.frame.passes.push_back(pass);
    pass.clear.enabled       = false;
    pass.clear_depth.enabled = false;
    for (auto& item: draws) {
      if (session.frame.passes.empty()) session.frame.passes.push_back(pass);
      auto&       p    = session.frame.passes.back();
      auto const& draw = p.draws.emplace_back(std::move(item));
      if (p.target != session.canvas || !draw.projected || index >= 64 || draw.vertices.empty()) continue;
      auto const& v      = draw.vertices.front();
      auto const& matrix = draw.camera.projection;
      std::printf(
        "layer=%u texture=%u vertices=%zu color=%08x fog=%d near=%g far=%g depth=%d write=%d\n",
        index,
        draw.texture.index,
        draw.vertices.size(),
        v.color,
        draw.fog.enabled,
        draw.fog.start,
        draw.fog.end,
        draw.depth_test,
        draw.depth_write
      );
      if (draw.vertices.size() == 6)
        for (auto const& point: draw.vertices) {
          auto pos  = woo::Vec4{point.x, point.y, point.z, 1};
          auto clip = woo::m::mul(pos, matrix);
          if (clip.w == 0) continue;
          auto eye = woo::m::mul(pos, draw.camera.view);
          std::printf(
            "  %.3f %.3f z=%.2f uv=%.3f,%.3f argb=%08x\n",
            p.viewport.left + p.logical_width * (1 + clip.x / clip.w) / 2,
            p.viewport.top + p.logical_height * (1 - clip.y / clip.w) / 2,
            eye.z,
            point.u,
            point.v,
            point.color
          );
        }
      if (!session.capture(session.canvas, path + L".layer-" + std::to_wstring(index++) + L".bmp", nullptr))
        throw gstd::wexception(L"Layer readback failed");
    }
  }
}

bool EApplication::_Loop() {
  ELogger*         logger        = ELogger::GetInstance();
  ETaskManager*    taskManager   = ETaskManager::GetInstance();
  EFpsController*  fpsController = EFpsController::GetInstance();
  EDirectGraphics* graphics      = EDirectGraphics::GetInstance();

  EDirectInput* input = EDirectInput::GetInstance();
  if (!headless) {
    input->Update();
    fpsController->BeginFrame();
  } else {
    input->ClearKeyState();
    if (hold_shot && sampled_frame)
      input->GetVirtualKey(EDirectInput::KEY_SHOT)->SetKeyState(sampled_frame == 1 ? KEY_PUSH : KEY_HOLD);
    if (auto it = keys.find(frames); it != keys.end()) input->GetVirtualKey(it->second)->SetKeyState(KEY_PULL);
    if (auto it = keys.find(frames + 1); it != keys.end()) input->GetVirtualKey(it->second)->SetKeyState(KEY_PUSH);
  }
  if (
    input->GetKeyState(DIK_LCONTROL) == KEY_HOLD
    && input->GetKeyState(DIK_LSHIFT) == KEY_HOLD
    && input->GetKeyState(DIK_R) == KEY_PUSH
  ) {
    // リセット
    SystemController* systemController = SystemController::CreateInstance();
    systemController->Reset();
  }

  taskManager->CallWorkFunction();

  int stage_tick = sampled_frame + 1;
  if (warp && (sample_only || !stage_captures.empty())) {
    auto task = taskManager->GetTask(typeid(PStgSystemController));
    auto* system = dynamic_cast<StgSystemController*>(task.GetPointer());
    auto* stage = system ? system->GetStageController() : nullptr;
    auto data = stage ? stage->GetStageInformation() : ref_count_ptr<StgStageInformation>();
    stage_tick = data != NULL && data->IsReplay() != live_stage ? data->GetCurrentFrame() : 0;
  }
  bool const capture_frame = warp && captures.contains(frames + 1);
  bool const capture_stage = warp && stage_captures.contains(stage_tick);
  bool const render = warp && (capture_frame || capture_stage ||
      (sample_only ? (stage_limit ? stage_tick == stage_limit : frames + 1 == frame_limit) : stage_tick >= warp_from));
  if (render || (!headless && (screenshot || !fpsController->IsSkip()))) {
    graphics->BeginScene();
    taskManager->CallRenderFunction();
    if (dump_layers && sampled_frame + 1 == stage_limit) dump_projected_layers(graphics->session, dump);
    graphics->EndScene(screenshot);
    auto save = [&](wchar_t const* suffix, int n) {
      return graphics->session.capture(graphics->session.output, dump + suffix + std::to_wstring(n) + L".bmp", nullptr);
    };
    if ((capture_frame && !save(L".f", frames + 1)) || (capture_stage && !save(L".s", stage_tick))) {
      exit_code = 1;
      return false;
    }
    screenshot = false;
  }
  if (!headless) fpsController->EndFrame();

  EDirectSoundManager::GetInstance()->Update();
  if (headless) {
    ++frames;
    if (!stage_limit && frames < frame_limit && IsRun()) return true;
    auto  task         = taskManager->GetTask(typeid(PStgSystemController));
    auto* stg          = dynamic_cast<StgSystemController*>(task.GetPointer());
    auto* package      = stg ? stg->GetPackageController() : nullptr;
    auto  info         = stg ? stg->GetSystemInformation() : ref_count_ptr<StgSystemInformation>();
    auto* stage        = stg ? stg->GetStageController() : nullptr;
    auto  data         = stage ? stage->GetStageInformation() : ref_count_ptr<StgStageInformation>();
    bool  replay       = data != NULL && data->IsReplay();
    bool const tracking = live_stage ? data != NULL && !replay : replay;
    int   stage_frames = tracking ? data->GetCurrentFrame() : 0;
    // Package scripts may start temporary stages before activating a replay.
    if (stage) keys.clear();
    if (tracking && !info->IsError() && stage_frames > sampled_frame) {
      sampled_frame = stage_frames;
      max_shots     = std::max(max_shots, stage->GetShotManager()->GetShotCountAll());
      // FNV-1a over the live virtual keys (left through user2), once per stage frame.
      for (int key = EDirectInput::KEY_LEFT; key <= EDirectInput::KEY_USER2; ++key)
        input_hash = (input_hash ^ input->GetVirtualKeyState(key)) * 1099511628211ULL;
    }
    bool ended  = !IsRun() || (tracking && data->IsEnd());
    bool failed = info == NULL || info->IsError();
    if (stage_limit && !failed && !ended && stage_frames < stage_limit && frames - stage_frames < frame_limit)
      return true;
    exit_code = failed || (stage_limit && (!tracking || !stage_frames || (!ended && stage_frames < stage_limit)));
    if (warp && !graphics->session.capture(graphics->session.output, dump, nullptr, true)) exit_code = 1;
    double life = 0;
    if (stage && !failed) {
      auto player = stage->GetPlayerObject();
      if (player != NULL) life = player->GetLife();
    }
    auto [created, played] = EDirectSoundManager::GetInstance()->voice_counts();
    auto summary           = StringUtility::Format(
      L"headless frames=%d scene=%d package_objects=%d script_threads=%d state=%ls replay=%d stage=%d "
      L"stage_frames=%d score=%lld graze=%lld life=%g max_shots=%d audio_voices_created=%llu "
      L"audio_voices_played=%llu elapsed_ms=%lu",
      frames,
      info != NULL ? info->GetScene() : -1,
      package ? package->GetMainObjectManager()->GetAliveObjectCount() : 0,
      stage && !failed ? stage->GetScriptManagerP()->GetAllScriptThreadCount()
      : package        ? package->GetScriptManager()->GetAllScriptThreadCount()
                       : 0,
      exit_code ? L"error"
      : ended   ? L"ended"
                : L"running",
      replay,
      data != NULL ? data->GetStageIndex() : -1,
      stage_frames,
      data != NULL ? data->GetScore() : 0,
      data != NULL ? data->GetGraze() : 0,
      life,
      max_shots,
      created,
      played,
      timeGetTime() - started
    );
    if (replay && package) {
      auto recording = package->GetPackageInformation()->GetReplayInformation();
      if (recording != NULL) summary += L" replay_file=" + PathProperty::GetFileName(recording->GetPath());
    }
    if (tracking) {
      summary += StringUtility::Format(
        L" seed=%d input_hash=%016llx paused=%d", data->GetMersenneTwister()->GetSeed(), input_hash, data->IsPause()
      );
    }
    Logger::WriteTop(summary);
    printf("%ls\n", summary.c_str());
    fflush(stdout);
    return false;
  }

  // ログ関連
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
	return true;
}
bool EApplication::_Finalize()
{
	Logger::WriteTop(L"アプリケーション終了処理開始");
	SystemController::DeleteInstance();
	ETaskManager::DeleteInstance();
	if (auto* files = FileManager::GetBase()) files->EndLoadThread();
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
bool EDirectGraphics::Initialize(HWND window)
{
	auto* config = DnhConfiguration::GetInstance();
	DirectGraphicsConfig graphics;
	graphics.SetScreenWidth(config->GetScreenWidth());
	graphics.SetScreenHeight(config->GetScreenHeight());
	graphics.SetShowWindow(window != nullptr);
	return DirectGraphics::Initialize(window, graphics);
}
void EDirectGraphics::SetRenderStateFor2D(int blend)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetBlendMode(blend);
	graphics->SetZBufferEnable(false);
	graphics->SetZWriteEnalbe(false);
}
