#include "StgStageController.hpp"
import std;
import dnc.engine.stg.metadata;
#include "../../GcLib/gstd/Order.hpp"
#include "../../GcLib/gstd/FrameProfile.hpp"
#include "StgSystem.hpp"

/**********************************************************
//StgStageController
**********************************************************/
StgStageController::StgStageController(StgSystemController* systemController)
{
	systemController_ = systemController;
	infoSystem_ = systemController_->GetSystemInformation();
}
StgStageController::~StgStageController()
{
	intersectionManager_ = NULL;
	itemManager_ = NULL;
	shotManager_ = NULL;
	enemyManager_ = NULL;
	objectManagerMain_ = NULL;
	scriptManager_ = NULL;
}
void StgStageController::Initialize(ref_count_ptr<StgStageStartData> startData)
{
	//FPU初期化
	Math::InitializeFPU();

	//キー初期化
	EDirectInput* input = EDirectInput::GetInstance();
	input->ClearKeyState();

	//3Dカメラ
	DirectGraphics* graphics = DirectGraphics::GetBase();
	ref_count_ptr<DxCamera> camera3D = graphics->GetCamera();
	camera3D->Reset();
	camera3D->SetProjectionMatrix(384, 448, 10, 2000);

	//2Dカメラ
	gstd::ref_count_ptr<DxCamera2D> camera2D = graphics->GetCamera2D();
	camera2D->Reset();

	ref_count_ptr<StgStageInformation> infoStage = startData->GetStageInformation();
	ref_count_ptr<ReplayInformation::StageData> replayStageData = startData->GetStageReplayData();
	ref_count_ptr<StgStageInformation> prevStageData = startData->GetPrevStageInformation();
	ref_count_ptr<StgPlayerInformation> prevPlayerInfo = startData->GetPrevPlayerInformation();

	infoStage_ = infoStage;
	infoStage_->SetReplay(replayStageData != NULL);

	//リプレイキー設定
	int replayState = infoStage_->IsReplay() ? KeyReplayManager::STATE_REPLAY : KeyReplayManager::STATE_RECORD;
	keyReplayManager_ = new KeyReplayManager(EDirectInput::GetInstance());
	keyReplayManager_->SetManageState(replayState);
	keyReplayManager_->AddTarget(EDirectInput::KEY_LEFT);
	keyReplayManager_->AddTarget(EDirectInput::KEY_RIGHT);
	keyReplayManager_->AddTarget(EDirectInput::KEY_UP);
	keyReplayManager_->AddTarget(EDirectInput::KEY_DOWN);
	keyReplayManager_->AddTarget(EDirectInput::KEY_SHOT);
	keyReplayManager_->AddTarget(EDirectInput::KEY_BOMB);
	keyReplayManager_->AddTarget(EDirectInput::KEY_SLOWMOVE);
	keyReplayManager_->AddTarget(EDirectInput::KEY_USER1);
	keyReplayManager_->AddTarget(EDirectInput::KEY_USER2);
	keyReplayManager_->AddTarget(EDirectInput::KEY_OK);
	keyReplayManager_->AddTarget(EDirectInput::KEY_CANCEL);
    for (int key : infoSystem_->GetReplayTargetKeyList()) keyReplayManager_->AddTarget(key);
	if (replayStageData == NULL)
		replayStageData = new ReplayInformation::StageData();
	infoStage_->SetReplayData(replayStageData);

	//ステージ要素
	infoSlow_ = new PseudoSlowInformation();
	ref_count_weak_ptr<PseudoSlowInformation> wPtr = infoSlow_;
	EFpsController::GetInstance()->AddFpsControlObject(wPtr);

	//前ステージ情報反映
	if (prevStageData != NULL) infoStage_->inherit(*prevStageData);

	//リプレイ関連(スクリプト初期化前)
	if (!infoStage_->IsReplay()) {
		//乱数
		int randSeed = systemController_->liveStageSeed;
		if (randSeed) infoStage_->SetMersenneTwisterSeed(randSeed);
		else randSeed = infoStage_->GetMersenneTwister()->SeedRNG();
		replayStageData->SetRandSeed(randSeed);

		//ステージ情報
		ref_count_ptr<ScriptInformation> infoParent = systemController_->GetSystemInformation()->GetMainScriptInformation();
		ref_count_ptr<ScriptInformation> infoMain = infoStage_->GetMainScriptInformation();
		std::wstring pathParentScript = infoParent->GetScriptPath();
		std::wstring pathMainScript = infoMain->GetScriptPath();
		std::wstring filenameMainScript = PathProperty::GetFileName(pathMainScript);
		std::wstring pathMainScriptRelative = PathProperty::GetRelativeDirectory(pathParentScript, pathMainScript);

		replayStageData->SetMainScriptID(infoMain->GetID());
		replayStageData->SetMainScriptName(filenameMainScript);
		replayStageData->SetMainScriptRelativePath(pathMainScriptRelative);
		infoStage_->record(*replayStageData);
	} else {
		//乱数
		int randSeed = replayStageData->GetRandSeed();
		infoStage_->GetMersenneTwister()->Initialize(randSeed);

		//リプレイキー
		if (replayStageData->GetReplayKeyRecord() == NULL ||
			!keyReplayManager_->ReadRecord(*replayStageData->GetReplayKeyRecord()))
			return infoSystem_->SetError(L"invalid replay key record");

		//ステージ情報
		infoStage_->restore(*replayStageData);
	}

	objectManagerMain_ = new StgStageScriptObjectManager(this);
	scriptManager_ = new StgStageScriptManager(this);
	enemyManager_ = new StgEnemyManager(this);
	shotManager_ = new StgShotManager(this);
	itemManager_ = new StgItemManager(this);
	intersectionManager_ = new StgIntersectionManager();
	pauseManager_ = new StgPauseScene(systemController_);

	//パッケージスクリプトの場合は、ステージスクリプトと関連付ける
	StgPackageController* packageController = systemController_->GetPackageController();
	if (packageController != NULL) {
		ref_count_ptr<ScriptManager> packageScriptManager = packageController->GetScriptManager();
		ref_count_ptr<ScriptManager> stageScriptManager = scriptManager_;
		ScriptManager::AddRelativeScriptManagerMutual(packageScriptManager, stageScriptManager);
	}

	gstd::ref_count_ptr<StgStageScriptObjectManager> objectManager = scriptManager_->GetObjectManager();

	//メインスクリプト情報
	ref_count_ptr<ScriptInformation> infoMain = infoStage_->GetMainScriptInformation();
	std::wstring dirInfo = PathProperty::GetFileDirectory(infoMain->GetScriptPath());

	ELogger::WriteTop(StringUtility::Format(L"Main script: [%s]", PathProperty::ReduceModuleDirectory(infoMain->GetScriptPath()).c_str()));

	//システムスクリプト
	std::wstring pathSystemScript = infoMain->GetSystemPath();
	if (pathSystemScript == ScriptInformation::DEFAULT)
		pathSystemScript = EPathProperty::GetStgDefaultScriptDirectory() + L"Default_System.txt";
	if (pathSystemScript.size() > 0) {
		pathSystemScript = EPathProperty::ExtendRelativeToFull(dirInfo, pathSystemScript);
		ELogger::WriteTop(StringUtility::Format(L"System script: [%s]", PathProperty::ReduceModuleDirectory(pathSystemScript).c_str()));
		_int64 idScript = scriptManager_->LoadScript(pathSystemScript, StgStageScript::TYPE_SYSTEM);
		scriptManager_->StartScript(idScript);
		if (scriptManager_->IsError()) return;
	}

	//自機スクリプト
	ref_count_ptr<StgPlayerObject>::unsync objPlayer = NULL;
	ref_count_ptr<ScriptInformation> infoPlayer = infoStage_->GetPlayerScriptInformation();
	if (infoPlayer == NULL) return infoSystem_->SetError(L"player not found");
	std::wstring pathPlayerScript = infoPlayer->GetScriptPath();

	if (pathPlayerScript.size() > 0) {
		ELogger::WriteTop(StringUtility::Format(L"Player script: [%s]", PathProperty::ReduceModuleDirectory(pathPlayerScript).c_str()));
		int idPlayer = objectManager->CreatePlayerObject();
		objPlayer = ref_count_ptr<StgPlayerObject>::unsync::DownCast(GetMainRenderObject(idPlayer));

		_int64 idScript = scriptManager_->LoadScript(pathPlayerScript, StgStageScript::TYPE_PLAYER);
		if (scriptManager_->IsError()) return;
		_SetupReplayTargetCommonDataArea(idScript);

		ref_count_ptr<StgStagePlayerScript> script = ref_count_ptr<StgStagePlayerScript>::DownCast(scriptManager_->GetScript(idScript));
		objPlayer->SetScript(script.GetPointer());
		scriptManager_->SetPlayerScriptID(idScript);
		scriptManager_->StartScript(idScript);
		if (scriptManager_->IsError()) return;

		//前ステージ情報反映
		if (prevPlayerInfo != NULL)
			objPlayer->SetPlayerInforamtion(prevPlayerInfo);
	}
	if (objPlayer != NULL)
		infoStage_->SetPlayerObjectInformation(objPlayer->GetPlayerInformation());

	//メインスクリプト
    auto main = engine::stg::stage_script({engine::stg::ScriptType(infoMain->GetType()),
        infoMain->GetScriptPath(), EPathProperty::GetSystemResourceDirectory()});
    if (!main.path.empty()) {
        auto id = scriptManager_->LoadScript(main.path, StgStageScript::TYPE_STAGE);
        if (main.load_common) {
            if (scriptManager_->IsError()) return;
            _SetupReplayTargetCommonDataArea(id);
        }
        scriptManager_->StartScript(id);
        if (scriptManager_->IsError()) return;
    }
	std::wstring pathBack = infoMain->GetBackgroundPath();
	if (pathBack == ScriptInformation::DEFAULT)
		pathBack = L"";
	if (pathBack.size() > 0) {
		pathBack = EPathProperty::ExtendRelativeToFull(dirInfo, pathBack);
		ELogger::WriteTop(StringUtility::Format(L"Background script: [%s]", PathProperty::ReduceModuleDirectory(pathBack).c_str()));
		_int64 idScript = scriptManager_->LoadScript(pathBack, StgStageScript::TYPE_STAGE);
		scriptManager_->StartScript(idScript);
		if (scriptManager_->IsError()) return;
	}

	//音声再生
	std::wstring pathBGM = infoMain->GetBgmPath();
	if (pathBGM == ScriptInformation::DEFAULT)
		pathBGM = L"";
	if (pathBGM.size() > 0) {
		pathBGM = EPathProperty::ExtendRelativeToFull(dirInfo, pathBGM);
		ELogger::WriteTop(StringUtility::Format(L"BGM: [%s]", PathProperty::ReduceModuleDirectory(pathBGM).c_str()));
		ref_count_ptr<SoundPlayer> player = DirectSoundManager::GetBase()->GetPlayer(pathBGM);
		if (player != NULL) {
			player->SetSoundDivision(SoundDivision::DIVISION_BGM);
			SoundPlayer::PlayStyle style;
			style.SetLoopEnable(true);
			player->Play(style);
		}
	}

	//リプレイ関連(スクリプト初期化後)
	if (!infoStage_->IsReplay()) {
		//自機情報
		ref_count_ptr<StgPlayerObject>::unsync objPlayer = GetPlayerObject();
		if (objPlayer != NULL) {
			replayStageData->SetPlayerLife(objPlayer->GetLife());
			replayStageData->SetPlayerBombCount(objPlayer->GetSpell());
			replayStageData->SetPlayerPower(objPlayer->GetPower());
			replayStageData->SetPlayerRebirthFrame(objPlayer->GetRebirthFrame());
		}
		std::wstring pathPlayerScript = infoPlayer->GetScriptPath();
		std::wstring filenamePlayerScript = PathProperty::GetFileName(pathPlayerScript);
		replayStageData->SetPlayerScriptFileName(filenamePlayerScript);
		replayStageData->SetPlayerScriptID(infoPlayer->GetID());
		replayStageData->SetPlayerScriptReplayName(infoPlayer->GetReplayName());
	}

	infoStage_->SetStageStartTime(timeGetTime());
}
void StgStageController::CloseScene()
{
	ref_count_weak_ptr<PseudoSlowInformation> wPtr = infoSlow_;
	EFpsController::GetInstance()->RemoveFpsControlObject(wPtr);

	//リプレイ
	if (!infoStage_->IsReplay()) {
		//キー
		ref_count_ptr<RecordBuffer> recKey = new RecordBuffer();
		keyReplayManager_->WriteRecord(*recKey.GetPointer());

		ref_count_ptr<ReplayInformation::StageData> replayStageData = infoStage_->GetReplayData();
		replayStageData->SetReplayKeyRecord(recKey);

		//最終フレーム
        infoStage_->close(*replayStageData, timeGetTime());
	}
}
void StgStageController::_SetupReplayTargetCommonDataArea(_int64 idScript)
{
	ref_count_ptr<StgStageScript> script = ref_count_ptr<StgStageScript>::DownCast(scriptManager_->GetScript(idScript));
	if (script == NULL)
		return;

	gstd::value res = script->RequestEvent(StgStageScript::EV_REQUEST_REPLAY_TARGET_COMMON_AREA);
	if (!res.has_data())
		return;
	type_data::type_kind kindRes = res.get_type()->get_kind();
	if (kindRes != type_data::tk_array)
		return;

	ref_count_ptr<ReplayInformation::StageData> replayStageData = infoStage_->GetReplayData();
	std::set<std::string> listArea;
	int arrayLength = res.length_as_array();
	for (int iArray = 0; iArray < arrayLength; iArray++) {
		value arrayValue = res.index_as_array(iArray);
		std::string area = to_mbcs(arrayValue.as_string());
		listArea.insert(area);
	}

	gstd::ref_count_ptr<ScriptCommonDataManager> scriptCommonDataManager = systemController_->GetCommonDataManager();
	if (!infoStage_->IsReplay()) {
		std::set<std::string>::iterator itrArea = listArea.begin();
		for (; itrArea != listArea.end(); itrArea++) {
			std::string area = (*itrArea);
			ref_count_ptr<ScriptCommonData> commonData = scriptCommonDataManager->GetData(area);
			replayStageData->SetCommonData(area, commonData);
		}
	} else {
		std::set<std::string>::iterator itrArea = listArea.begin();
		for (; itrArea != listArea.end(); itrArea++) {
			std::string area = (*itrArea);
			ref_count_ptr<ScriptCommonData> commonData = replayStageData->GetCommonData(area);
			scriptCommonDataManager->SetData(area, commonData);
		}
	}
}

void StgStageController::Work()
{
    using P = engine::stg::Phase;
    auto* input = EDirectInput::GetInstance();
    bool package = infoSystem_->IsPackageMode();
    engine::stg::FrameInput keys{package,
        !package && !input->IsTargetKeyCode(DIK_BACK) && input->GetKeyState(DIK_BACK) == KEY_PUSH,
        input->GetVirtualKeyState(EDirectInput::KEY_PAUSE) == KEY_PUSH};
    std::optional<woo::Measure> timer;
    infoStage_->work(keys, [&](P op) {
        switch (op) {
        case P::retry: infoSystem_->SetRetry(); break;
        case P::observe:
            if (woo::Order::active()) {
                woo::Order::mark(woo::Order::stage, infoStage_->GetStageIndex(), infoStage_->GetCurrentFrame());
                woo::Order::mark(woo::Order::pause, infoStage_->IsPause());
            }
            break;
        case P::pause: pauseManager_->Start(); break;
        case P::resume: pauseManager_->Finish(); break;
        case P::pause_work: pauseManager_->Work(); break;
        case P::keys:
            keyReplayManager_->Update();
            if (woo::Order::active()) for (int key=EDirectInput::KEY_LEFT; key<=EDirectInput::KEY_USER2; ++key)
                woo::Order::mark(woo::Order::replay, key, input->GetVirtualKeyState(key));
            break;
        case P::system: scriptManager_->Work(StgStageScript::TYPE_SYSTEM); break;
        case P::stage: scriptManager_->Work(StgStageScript::TYPE_STAGE); break;
        case P::shot: scriptManager_->Work(StgStageScript::TYPE_SHOT); break;
        case P::item: scriptManager_->Work(StgStageScript::TYPE_ITEM); break;
        case P::move_player: if (auto player = GetPlayerObject(); player != NULL) player->Move(); break;
        case P::player: scriptManager_->Work(StgStageScript::TYPE_PLAYER); break;
        case P::objects: timer.emplace(woo::Profile::objects); objectManagerMain_->WorkObject(); break;
        case P::enemies: enemyManager_->Work(); break;
        case P::shots: shotManager_->Work(); break;
        case P::items: itemManager_->Work(); break;
        case P::enemy_hits: timer.emplace(woo::Profile::collisions); enemyManager_->RegistIntersectionTarget(); break;
        case P::shot_hits: shotManager_->RegistIntersectionTarget(); break;
        case P::collisions: intersectionManager_->Work(); break;
        case P::finish_hits: timer.reset(); break;
        case P::sample: infoStage_->GetReplayData()->AddFramePerSecond(EFpsController::GetInstance()->GetCurrentFps()); break;
        default: break;
        }
    });
}
void StgStageController::Render()
{
    infoStage_->render([&](engine::stg::Phase op) {
        if (op == engine::stg::Phase::render) objectManagerMain_->RenderObject();
        else pauseManager_->Render();
    });
}
void StgStageController::RenderToTransitionTexture()
{
	if (!DirectGraphics::GetBase()->rendering()) return;
	DirectGraphics* graphics = DirectGraphics::GetBase();
	TextureManager* textureManager = ETextureManager::GetInstance();
	ref_count_ptr<Texture> texture = textureManager->GetTexture(TextureManager::TARGET_TRANSITION);

	ref_count_ptr<StgStageScriptObjectManager> objectManager = GetMainObjectManager();
	graphics->SetRenderTarget(texture);
	graphics->BeginScene(true);

	//objectManager->RenderObject();
	systemController_->RenderScriptObject();

	graphics->EndScene();
	graphics->SetRenderTarget(NULL);
}

ref_count_ptr<DxScriptObjectBase>::unsync StgStageController::GetMainRenderObject(int idObject)
{
	return objectManagerMain_->GetObject(idObject);
}
ref_count_ptr<StgPlayerObject>::unsync StgStageController::GetPlayerObject()
{
	int idPlayer = objectManagerMain_->GetPlayerObjectID();
	if (idPlayer == DxScript::ID_INVALID)
		return NULL;
	return ref_count_ptr<StgPlayerObject>::unsync::DownCast(GetMainRenderObject(idPlayer));
}

/**********************************************************
//StgStageInformation
**********************************************************/
StgStageInformation::StgStageInformation()
{
    SetStgFrameRect(GetStgFrameRect());
    rand_ = new MersenneTwister();
    rand_->Initialize(woo::Order::clock_seed(timeGetTime()));
}
StgStageInformation::~StgStageInformation() = default;
void StgStageInformation::SetStgFrameRect(RECT value, bool reset)
{
    rect = std::bit_cast<engine::stg::Bounds>(value);
    if (!reset) return;
    auto camera2D = DirectGraphics::GetBase()->GetCamera2D();
    using Focus = decltype(camera2D->GetFocusPosition());
    gstd::ref_count_ptr<Focus> pos = new Focus();
    pos->x = rect.half_width();
    pos->y = rect.half_height();
    camera2D->SetResetFocus(pos);
    camera2D->Reset();
}
int PseudoSlowInformation::GetFps() { return slow_.fps(); }
bool PseudoSlowInformation::IsValidFrame(int target) { return slow_.valid(target); }
void PseudoSlowInformation::Next() { slow_.next(); }
void PseudoSlowInformation::AddSlow(int fps, int owner, int target)
{
    if (owner != OWNER_PLAYER && owner != OWNER_ENEMY) return;
    slow_.add(fps, engine::stg::SlowOwner(owner), target);
}
void PseudoSlowInformation::RemoveSlow(int owner, int target)
{
    if (owner != OWNER_PLAYER && owner != OWNER_ENEMY) return;
    slow_.remove(engine::stg::SlowOwner(owner), target);
}
