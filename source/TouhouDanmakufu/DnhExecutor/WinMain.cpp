#include "GcLibImpl.hpp"
#include <filesystem>
#include <fstream>

/**********************************************************
WinMain
**********************************************************/
int APIENTRY wWinMain(HINSTANCE hInstance,
	HINSTANCE hPrevInstance,
	LPWSTR lpCmdLine,
	int nCmdShow)
{
	gstd::DebugUtility::DumpMemoryLeaksOnExit();
	bool headless = false;
	int limit = 0, stage_limit = 0;
	std::map<int, int> keys;
	for (int i = 1; i < __argc; ++i) {
		std::wstring_view arg = __wargv[i];
		if (arg == L"--headless") headless = true;
		else if (arg == L"--frames" || arg == L"--stage-frames") {
			if (++i >= __argc) return 2;
			wchar_t* end = nullptr;
			long n = wcstol(__wargv[i], &end, 10);
			if (*end || n <= 0 || n == INT_MAX) return 2;
			(arg == L"--frames" ? limit : stage_limit) = n;
		} else if (arg == L"--keys") {
			if (++i >= __argc) return 2;
			std::ifstream file{std::filesystem::path(__wargv[i])};
			const std::map<std::string, int> ids{{"SHOT", EDirectInput::KEY_SHOT}, {"BOMB", EDirectInput::KEY_BOMB},
				{"UP", EDirectInput::KEY_UP}, {"DOWN", EDirectInput::KEY_DOWN}, {"LEFT", EDirectInput::KEY_LEFT},
				{"RIGHT", EDirectInput::KEY_RIGHT}, {"OK", EDirectInput::KEY_OK}};
			int frame;
			std::string key;
			// A one-based menu frame and a virtual key name per tap.
			while (file >> std::ws && !file.eof()) {
				if (!(file >> frame >> key) || frame <= 0 || !ids.contains(key) || !keys.emplace(frame, ids.at(key)).second)
					return 2;
			}
			if (!file.eof() || keys.empty()) return 2;
		}
	}
	if (!headless && (!keys.empty() || stage_limit)) return 2;
	if (!keys.empty() && !stage_limit) stage_limit = 2000;
	int result = headless ? 1 : 0;
	try {
		DnhConfiguration* config = DnhConfiguration::CreateInstance();
		ELogger* logger = ELogger::CreateInstance();
		logger->Initialize(headless || config->IsLogFile(), !headless && config->IsLogWindow());
		EPathProperty::CreateInstance();

		EApplication* app = EApplication::CreateInstance();
		app->headless = headless;
		app->stage_limit = stage_limit;
		app->frame_limit = limit ? limit : stage_limit ? 3000 : 300;
		app->keys = std::move(keys);
		app->started = timeGetTime();
		app->Initialize();
		app->Run();
		if (headless) {
			result = app->exit_code;
			if (result && !app->frames)
				printf("headless frames=0 scene=-1 package_objects=0 script_threads=0 state=startup_failed\n");
		}
	} catch (std::exception& e) {
		std::wstring log = StringUtility::ConvertMultiToWide(e.what());
		Logger::WriteTop(log);
	} catch (gstd::wexception& e) {
		Logger::WriteTop(e.what());
	}
	// catch(...) {
	// 	Logger::WriteTop("不明なエラー");
	// }

	EApplication::DeleteInstance();
	EPathProperty::DeleteInstance();
	ELogger::DeleteInstance();
	DnhConfiguration::DeleteInstance();

	return result;
}
