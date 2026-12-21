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
	  Logger::WriteError(L"Initialization failed.");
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
                Logger::WriteError(message);
                Logger::WriteError(L"Runtime failure.");
                ok = false;
                break;
            }
            if (!more) break;
		}
	}

	bAppRun_ = false;

	if (!_Finalize()) {
	  Logger::WriteError(L"Finalization failed.");
	  return false;
	}
	return ok;
}
