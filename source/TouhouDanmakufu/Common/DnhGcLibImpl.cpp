#include "DnhGcLibImpl.hpp"
import std;
#include "DnhCommon.hpp"

/**********************************************************
//ELogger
**********************************************************/
ELogger::ELogger()
{
}
void ELogger::Initialize(bool bFile, bool)
{
	FileLogger::Initialize(bFile);
	Clear();
	Logger::SetTop(this);
}

/**********************************************************
//EFpsController
**********************************************************/
EFpsController::EFpsController()
{
	DnhConfiguration* config = DnhConfiguration::GetInstance();
	int fpsType = config->GetFpsType();
	if (fpsType == DnhConfiguration::FPS_NORMAL || fpsType == DnhConfiguration::FPS_1_2 || fpsType == DnhConfiguration::FPS_1_3) {
		StaticFpsController* controller = new StaticFpsController();
		if (fpsType == DnhConfiguration::FPS_1_2)
			controller->SetSkipRate(1);
		else if (fpsType == DnhConfiguration::FPS_1_3)
			controller->SetSkipRate(2);
		controller_ = controller;
	} else {
		AutoSkipFpsController* controller = new AutoSkipFpsController();
		controller_ = controller;
	}

	SetFps(STANDARD_FPS);
	fastModeKey_ = DIK_LCONTROL;
}

/**********************************************************
//EFileManager
**********************************************************/
void EFileManager::ResetArchiveFile()
{
	ClearArchives();
}

/**********************************************************
//ETaskManager
**********************************************************/
bool ETaskManager::Initialize()
{
	InitializeFunctionDivision(TASK_WORK_PRI_MAX, TASK_RENDER_PRI_MAX);
	return true;
}

/**********************************************************
//ETextureManager
**********************************************************/
ETextureManager::~ETextureManager() = default;

bool ETextureManager::Initialize()
{
	bool res = TextureManager::Initialize();

	for (int iRender = 0; iRender < MAX_RESERVED_RENDERTARGET; iRender++) {
		std::wstring name = GetReservedRenderTargetName(iRender);
		ref_count_ptr<Texture> texture = new Texture();
		res &= texture->CreateRenderTarget(name);
		Add(name, texture);
	}

	if (!res) gstd::RuntimeFailure::report(L"ETextureManager: Initialization failed.");
	return res;
}
std::wstring ETextureManager::GetReservedRenderTargetName(int index)
{
	std::wstring res = L"__RESERVED_RENDER_TARGET__";
	res += StringUtility::Format(L"%d", index);
	return res;
}
