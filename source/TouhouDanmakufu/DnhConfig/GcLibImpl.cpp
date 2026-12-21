#include "GcLibImpl.hpp"
import std;
#include "MainWindow.hpp"
#include <SDL3/SDL_events.h>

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

	HWND hWndMain = MainWindow::GetInstance()->GetWindowHandle();
	// ::SetWindowText(hWndMain, "DnhViewer");
	// ::SetClassLong(hWndMain, GCL_HICON, (LONG)LoadIcon(GetApplicationHandle(), MAKEINTRESOURCE(IDI_ICON)));

	EDirectInput* input = EDirectInput::CreateInstance();
	input->Initialize(hWndMain);

	MainWindow* wndMain = MainWindow::GetInstance();
	wndMain->StartUp();
	::SetForegroundWindow(wndMain->GetWindowHandle());

	Logger::WriteTop(L"Application initialized.");

	return true;
}
bool EApplication::_Loop()
{
	MainWindow* mainWindow = MainWindow::GetInstance();
	HWND hWndFocused = ::GetForegroundWindow();
	HWND hWndMain = mainWindow->GetWindowHandle();
	if (hWndFocused != hWndMain) {
		//非アクティブ時は動作しない
		::Sleep(10);
		return true;
	}

	EDirectInput* input = EDirectInput::GetInstance();
	SDL_Event event{};
	while (SDL_PollEvent(&event)) input->OnEvent(event);
	input->Update();
	mainWindow->UpdateKeyAssign();

	::Sleep(10);

	return true;
}
bool EApplication::_Finalize()
{
	Logger::WriteTop(L"Finalizing application.");
	EFileManager::GetInstance()->EndLoadThread();
	EDirectInput::DeleteInstance();
	EFileManager::DeleteInstance();
	Logger::WriteTop(L"Application finalized.");
	return true;
}
