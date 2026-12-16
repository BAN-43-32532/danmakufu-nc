#include "GcLibImpl.hpp"
#include "MainWindow.hpp"
#include "../Common/BackendSettings.hpp"

/**********************************************************
WinMain
**********************************************************/
int WINAPI wWinMain(HINSTANCE hInstance,
	HINSTANCE hPrevInstance,
	LPWSTR lpCmdLine,
	int nCmdShow)
{
	std::wstring_view const arg(lpCmdLine);
	if (arg == L"--get-display") {
        auto options = backend_settings::load();
        std::printf("vsync=%s gpu=%s\n", options["vsync"].c_str(), options["gpu"].c_str());
        return 0;
    }
    if (arg.starts_with(L"--vsync=")) {
        auto const value = arg.substr(8);
        if (value != L"0" && value != L"1") return 2;
        return backend_settings::save_option(L"vsync", std::wstring(value)) ? 0 : 1;
    }
    if (arg.starts_with(L"--gpu=")) {
        auto const value = arg.substr(6);
        if (value != L"auto" && value != L"high_performance" && value != L"integrated") return 2;
        return backend_settings::save_option(L"gpu", std::wstring(value)) ? 0 : 1;
    }
    if (arg == L"--get-backend") {
		auto const name = backend_settings::backend();
		std::printf("backend=%ls\n", name.c_str());
		return 0;
	}
	if (arg == L"--list-backends") {
		for (auto const& choice : backend_settings::choices())
			std::printf("%ls=%d\n", choice.name.c_str(), choice.available);
		return 0;
	}
	if (arg.starts_with(L"--backend=")) {
		for (auto const& choice : backend_settings::choices())
			if (choice.available && choice.name == arg.substr(10))
				return backend_settings::save(choice.name) ? 0 : 1;
		return 2;
	}
	if (!arg.empty()) return 2;
	gstd::DebugUtility::DumpMemoryLeaksOnExit();
	int result = 1;

	try {
		InitCommonControls();
		DnhConfiguration::CreateInstance();
		ConfigLogger* logger = ConfigLogger::CreateInstance();
		logger->Initialize(DnhConfiguration::GetInstance()->IsLogFile());
		Logger::SetTop(logger);
		EPathProperty::CreateInstance();
		MainWindow* wndMain = MainWindow::CreateInstance();
		if (!wndMain->Initialize()) throw gstd::wexception(L"Config dialog creation failed");

		EApplication* app = EApplication::CreateInstance();
		if (app->Initialize() && app->Run()) result = 0;
	} catch (std::exception& e) {
		std::wstring log = StringUtility::ConvertMultiToWide(e.what());
		Logger::WriteTop(log);
	} catch (gstd::wexception& e) {
		Logger::WriteTop(e.what());
	}
	// catch (...) {
	// 	Logger::WriteTop("不明なエラー");
	// }

	EApplication::DeleteInstance();
	MainWindow::DeleteInstance();
	EPathProperty::DeleteInstance();
	ConfigLogger::DeleteInstance();
	DnhConfiguration::DeleteInstance();

	return result;
}
