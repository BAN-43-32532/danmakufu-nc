#include "Application.hpp"
import std;
#include "Logger.hpp"

using namespace gstd;

/**********************************************************
//Application
**********************************************************/
Application* Application::thisBase_ = NULL;
Application::Application()
{
	::InitCommonControls();
}
Application::~Application()
{
	thisBase_ = NULL;
}
bool Application::Initialize()
{
	if (thisBase_ != NULL)
		return false;
	thisBase_ = this;
	hAppInstance_ = ::GetModuleHandle(NULL);
	bAppRun_ = true;
	bAppActive_ = true;
	return true;
}
bool Application::Run()
{
	if (bAppRun_ == false) {
		return false;
	}

	bool ok = _Initialize();
	if (!ok) {
	  Logger::WriteTop(L"初期化中に例外が発生しました。強制終了します。");
	  bAppRun_ = false;
	}

	MSG msg;
	while (true) {
		if (bAppRun_ == false)
			break;
		if (::PeekMessage(&msg, 0, 0, 0, PM_NOREMOVE)) {
			if (!::GetMessage(&msg, NULL, 0, 0))
				break;
			::TranslateMessage(&msg);
			::DispatchMessage(&msg);
		} else {
			if (bAppActive_ == false) {
				Sleep(10);
				continue;
			}
			bool more = _Loop();
            if (auto message = RuntimeFailure::take(); !message.empty()) {
                Logger::WriteTop(message);
                Logger::WriteTop(L"実行中に例外が発生しました。終了します。");
                ok = false;
                break;
            }
            if (!more) break;
		}
	}

	bAppRun_ = false;

	if (!_Finalize()) {
	  Logger::WriteTop(L"正常に終了できませんでした。");
	  return false;
	}
	return ok;
}
