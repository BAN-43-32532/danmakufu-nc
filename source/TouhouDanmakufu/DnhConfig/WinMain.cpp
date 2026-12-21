#include "GcLibImpl.hpp"
import std;
#include "MainWindow.hpp"
#include "../Common/BackendSettings.hpp"

int WINAPI wWinMain(HINSTANCE hInstance,
	HINSTANCE hPrevInstance,
	LPWSTR lpCmdLine,
	int nCmdShow)
{
	auto const tokensOpt = engine::text::split_command_line(lpCmdLine ? lpCmdLine : L"");
	if (!tokensOpt)
		return 2;
	if (!tokensOpt->empty()) {
		auto const& tokens = *tokensOpt;
		DnhConfiguration config;
		if (tokens.size() == 1 && (tokens[0] == L"--precompile-cache" || tokens[0] == L"--clear-cache")) {
			CacheJob job;
			CacheResult result{};
			if (!job.start(tokens[0] == L"--precompile-cache", ui::index(ui::encodings, config.graphics.at("script_codepage")))) return 1;
			while (!job.poll(result))
				Sleep(10);
			std::printf("cache ok=%u\n%s\n", static_cast<unsigned>(result.success),
				engine::text::to_utf8(result.status[ui::index(ui::languages, config.graphics.at("ui_language"))]).value_or("Cache operation failed").c_str());
			return result.success ? 0 : 1;
		}
		if (tokens.size() == 1 && tokens[0] == L"--list-backends") {
			for (auto const& c : backend_settings::choices())
				std::printf("%ls=%d\n", c.name.c_str(), c.available);
			return 0;
		}
		auto& options = config.graphics;
		if (tokens.size() == 1 && tokens[0] == L"--get-options") {
			std::printf("ui_language=%s script_codepage=%s\n", options.at("ui_language").c_str(), options.at("script_codepage").c_str());
			return 0;
		}
		if (tokens.size() == 1 && tokens[0] == L"--get-mute") {
			std::printf("mute=%s\n", options.at("mute").c_str());
			return 0;
		}
		if (tokens.size() == 1 && tokens[0] == L"--get-display") {
			std::printf("vsync=%s gpu=%s\n", options.at("vsync").c_str(), options.at("gpu").c_str());
			return 0;
		}
		if (tokens.size() == 1 && tokens[0] == L"--get-graphics") {
			std::printf("sprite_filter=%s filter=%s cas=%s cas_sharpness=%s fxaa=%s fxaa_strength=%s gpu_boost=%s\n",
				options.at("sprite_filter").c_str(), options.at("filter").c_str(), options.at("cas").c_str(), options.at("cas_sharpness").c_str(),
				options.at("fxaa").c_str(), options.at("fxaa_strength").c_str(), options.at("gpu_boost").c_str());
			return 0;
		}
		if (tokens.size() == 1 && tokens[0] == L"--get-backend") {
			std::printf("backend=%s\n", options.at("backend").c_str());
			return 0;
		}
		for (std::wstring_view arg : tokens) {
			auto split = arg.find(L'=');
			if (!arg.starts_with(L"--") || split == arg.npos || split < 3 ||
				arg.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.=") != arg.npos)
				return 2;
			std::string key(arg.begin() + 2, arg.begin() + split);
			std::string setting(arg.begin() + split + 1, arg.end());
			if (!backend_settings::valid(key, setting))
				return 2;
			if (key == "backend") {
				bool available = false;
				for (auto const& c : backend_settings::choices()) {
					if (c.name == arg.substr(split + 1))
						available = c.available;
				}
				if (!available)
					return 2;
			}
			options.at(key) = setting;
		}
		return config.SaveConfigFile(true) ? 0 : 1;
	}
	gstd::DebugUtility::DumpMemoryLeaksOnExit();
	int result = 1;

	INITCOMMONCONTROLSEX icc{sizeof(INITCOMMONCONTROLSEX),
		ICC_STANDARD_CLASSES | ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_LINK_CLASS};
	if (!InitCommonControlsEx(&icc)) return 1;
	DnhConfiguration::CreateInstance();
	ConfigLogger* logger = ConfigLogger::CreateInstance();
	logger->Initialize(DnhConfiguration::GetInstance()->IsLogFile());
	Logger::SetTop(logger);
	MainWindow* wndMain = MainWindow::CreateInstance();
	if (!wndMain->Initialize()) Logger::WriteError(L"Config dialog creation failed");
	else if (EApplication* app = EApplication::CreateInstance(); app->Initialize() && app->Run()) result = 0;
	EApplication::DeleteInstance();
	MainWindow::DeleteInstance();
	ConfigLogger::DeleteInstance();
	DnhConfiguration::DeleteInstance();

	return result;
}
