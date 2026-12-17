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
	if (!arg.empty()) {
		if (arg == L"--precompile-cache" || arg == L"--clear-cache") {
            CacheJob job;
            CacheResult result;
            job.start(arg==L"--precompile-cache");
            while(!job.poll(result)) Sleep(10);
            std::printf("cache ok=%u\n",static_cast<unsigned>(result.success));
            return result.success?0:1;
        }
        if (arg == L"--list-backends") {
			for (auto const& choice : backend_settings::choices())
				std::printf("%ls=%d\n", choice.name.c_str(), choice.available);
			return 0;
		}
		DnhConfiguration config;
		auto& options = config.graphics;
		if (arg == L"--get-mute") {
            std::printf("mute=%s\n", options.at("mute").c_str());
            return 0;
        }
        if (arg == L"--get-display") {
			std::printf("vsync=%s gpu=%s\n", options.at("vsync").c_str(), options.at("gpu").c_str());
			return 0;
		}
		if (arg == L"--get-backend") {
			std::printf("backend=%s\n", options.at("backend").c_str());
			return 0;
		}
		auto split = arg.find(L'=');
		if (!arg.starts_with(L"--") || split == arg.npos || split < 3 || arg.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789_-=") != arg.npos) return 2;
		std::string key(arg.begin() + 2, arg.begin() + split);
		std::string setting(arg.begin() + split + 1, arg.end());
		if (!backend_settings::valid(key, setting)) return 2;
		if (key == "backend") {
			bool available = false;
			for (auto const& choice : backend_settings::choices())
				if (choice.name == arg.substr(split + 1)) available = choice.available;
			if (!available) return 2;
		}
		options.at(key) = setting;
		return config.SaveConfigFile(true) ? 0 : 1;
	}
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
