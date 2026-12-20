#include"MainWindow.hpp"
import std;
#include"GcLibImpl.hpp"
#include "../Common/BackendSettings.hpp"

import dnc.engine.platform;
#include "../../../engine/platform/config_controls.hpp"

namespace visual = engine::presentation;
constexpr UINT align_choices_message = WM_APP + 1;

class GraphicsPanel : public WPanel {
	using Preset = visual::VisualPreset;
	bool syncing_{false};
	static constexpr std::string_view sampling[]{"linear", "sharp", "point"};
	static constexpr int first_backend = IDC_BACKEND_AUTO;
	static constexpr std::string_view gpus[]{"auto", "high_performance", "integrated"};
	static constexpr std::string_view filters[]{"sharp_bilinear", "integer_nearest", "easu", "bicubic_lanczos", "compat_bilinear"};
	struct Effect {
		int check, slider, label;
		std::string_view flag, strength;
	};
	static constexpr Effect effects[]{
		{IDC_FXAA, IDC_FXAA_SLIDER, IDC_FXAA_VALUE, "fxaa", "fxaa_strength"},
		{IDC_CAS, IDC_CAS_SLIDER, IDC_CAS_VALUE, "cas", "cas_sharpness"}
	};
	std::vector<backend_settings::Choice> backends_ = backend_settings::choices();

	void refresh(Effect const& effect) {
		bool const enabled = IsDlgButtonChecked(hWnd_, effect.check) == BST_CHECKED;
		auto const pos = SendDlgItemMessageW(hWnd_, effect.slider, TBM_GETPOS, 0, 0);
		SetDlgItemTextW(hWnd_, effect.label, (std::to_wstring(pos) + L"%").c_str());
		for (int id : {effect.slider, effect.label}) EnableWindow(GetDlgItem(hWnd_, id), enabled);
	}

	void select(int id, auto const& items, std::string_view value) {
		SendDlgItemMessageW(hWnd_, id, CB_SETCURSEL, std::ranges::find(items, value) - items, 0);
	}
	auto selected(int id, auto const& items) const -> std::string_view {
		auto index = SendDlgItemMessageW(hWnd_, id, CB_GETCURSEL, 0, 0);
		return items[index == CB_ERR ? 0 : index];
	}
	void show_quality(visual::Options const& options) {
		syncing_ = true;
		select(IDC_SPRITE_FILTER, sampling, options.at("sprite_filter"));
		select(IDC_FILTER, filters, options.at("filter"));
		for (auto const& effect : effects) {
			CheckDlgButton(hWnd_, effect.check, options.at(std::string(effect.flag)) == "1");
			auto pos = visual::parse_percent(options.at(std::string(effect.strength)));
			SendDlgItemMessageW(hWnd_, effect.slider, TBM_SETPOS, TRUE, pos.value_or(0));
			refresh(effect);
		}
		syncing_ = false;
	}
	void read_quality(visual::Options& options) const {
		options["sprite_filter"] = selected(IDC_SPRITE_FILTER, sampling);
		options["filter"] = selected(IDC_FILTER, filters);
		for (auto const& effect : effects) {
			options[std::string(effect.flag)] = IsDlgButtonChecked(hWnd_, effect.check) ? "1" : "0";
			options[std::string(effect.strength)] = std::to_string(SendDlgItemMessageW(hWnd_, effect.slider, TBM_GETPOS, 0, 0));
		}
	}
	void sync_preset() {
		visual::Options options;
		read_quality(options);
		SendDlgItemMessageW(hWnd_, IDC_PRESET, CB_SETCURSEL, static_cast<int>(visual::match_visual_preset(options)), 0);
	}
	LRESULT _WindowProcedure(HWND window, UINT message, WPARAM wp, LPARAM lp) override {
		if (!syncing_ && message == WM_COMMAND && HIWORD(wp) == CBN_SELCHANGE) {
			if (LOWORD(wp) == IDC_PRESET) {
				auto preset = static_cast<Preset>(SendDlgItemMessageW(window, IDC_PRESET, CB_GETCURSEL, 0, 0));
				if (preset < Preset::custom) {
					visual::Options options;
					visual::apply_visual_preset(options, preset);
					show_quality(options);
				}
			} else if (LOWORD(wp) == IDC_SPRITE_FILTER || LOWORD(wp) == IDC_FILTER) sync_preset();
		}
		if (!syncing_ && (message == WM_HSCROLL || (message == WM_COMMAND && HIWORD(wp) == BN_CLICKED)))
			for (auto const& effect : effects)
				if (message == WM_HSCROLL ? GetDlgItem(window, effect.slider) == reinterpret_cast<HWND>(lp)
				                          : LOWORD(wp) == effect.check) {
					refresh(effect);
					sync_preset();
				}
		return WPanel::_WindowProcedure(window, message, wp, lp);
	}

public:
	bool Initialize(HWND parent) {
		if (!Attach(CreateDialogW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_PANEL_GRAPHICS),
		                          parent, _StaticWindowProcedure))) return false;
		for (int i = 0; i < std::ssize(backends_); ++i) {
			auto label = backends_[i].name;
			CharUpperBuffW(label.data(), static_cast<DWORD>(label.size()));
			RECT rect{20 + 82 * i, 21, 93 + 82 * i, 34};
			MapDialogRect(hWnd_, &rect);
			auto const style = WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | (i ? 0 : WS_GROUP | WS_TABSTOP);
			auto button = CreateWindowExW(0, L"BUTTON", i ? label.c_str() : L"Auto", style, rect.left, rect.top,
				rect.right - rect.left, rect.bottom - rect.top, hWnd_, reinterpret_cast<HMENU>(INT_PTR(first_backend + i)),
				GetModuleHandleW(nullptr), nullptr);
			if (!button) return false;
			SendMessageW(button, WM_SETFONT, SendMessageW(hWnd_, WM_GETFONT, 0, 0), FALSE);
			EnableWindow(button, backends_[i].available);
		}
		for (auto const& effect : effects) {
			SendDlgItemMessageW(hWnd_, effect.slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
			SendDlgItemMessageW(hWnd_, effect.slider, TBM_SETTICFREQ, 10, 0);
		}
		return true;
	}

	void ReadConfiguration(DnhConfiguration& config) {
		auto const& options = config.graphics;
		int checked = first_backend;
		for (int i = 0; i < std::ssize(backends_); ++i)
			if (backends_[i].available && std::ranges::equal(backends_[i].name, options.at("backend")))
				checked += i;
		CheckRadioButton(hWnd_, first_backend, first_backend + int(backends_.size()) - 1, checked);
		select(IDC_GPU, gpus, options.at("gpu"));
		CheckDlgButton(hWnd_, IDC_VSYNC, options.at("vsync") == "1");
		CheckDlgButton(hWnd_, IDC_GPU_BOOST, options.at("gpu_boost") == "1");
		show_quality(options);
		sync_preset();
	}

	void WriteConfiguration(DnhConfiguration& config) {
		auto& options = config.graphics;
		for (int i = 0; i < std::ssize(backends_); ++i)
			if (backends_[i].available && IsDlgButtonChecked(hWnd_, first_backend + i))
				options["backend"].assign(backends_[i].name.begin(), backends_[i].name.end());
		options["gpu"] = selected(IDC_GPU, gpus);
		options["vsync"] = IsDlgButtonChecked(hWnd_, IDC_VSYNC) ? "1" : "0";
		options["gpu_boost"] = IsDlgButtonChecked(hWnd_, IDC_GPU_BOOST) ? "1" : "0";
		read_quality(options);
	}
};

MainWindow::MainWindow() = default;
MainWindow::~MainWindow() = default;

bool MainWindow::Initialize() {
	if (!Attach(CreateDialogW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_DIALOG_MAIN),
	                          nullptr, _StaticWindowProcedure))) return false;
	auto tab = GetDlgItem(hWnd_, IDC_TAB_MAIN);
	wndTab_ = new WTabControll();
	if (!wndTab_->Attach(tab)) return false;
	auto add = [&]<class Panel>(ref_count_ptr<Panel>& page, auto label) {
		page = new Panel();
		if (!page->Initialize(tab)) return false;
		wndTab_->AddTab(label, page);
		return true;
	};
	if (!add(panelDevice_, L"Device") || !add(panelGraphics_, L"Graphics") ||
	    !add(panelKey_, L"Key") || !add(panelOption_, L"Option")) return false;
	for (auto name : {L"English", L"简体中文", L"日本語"})
		SendDlgItemMessageW(hWnd_, IDC_LANGUAGE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
	ReadConfiguration();
	MoveWindowCenter();
	wndTab_->ShowPage();
	wndTab_->LocateParts();
	SendMessageW(hWnd_, align_choices_message, 0, 0);
	::ShowWindow(hWnd_, SW_SHOW);
	return true;
}

bool MainWindow::StartUp() { return panelKey_->StartUp(); }

LRESULT MainWindow::_WindowProcedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
	// Run after the dialog manager has rescaled the children.
	if (uMsg == WM_DPICHANGED) PostMessageW(hWnd, align_choices_message, 0, 0);
	if (uMsg == align_choices_message) {
		auto gfx = panelGraphics_->GetWindowHandle();
		auto opt = panelOption_->GetWindowHandle();
		ui::center_choice(GetDlgItem(hWnd, IDC_LANGUAGE), GetDlgItem(hWnd, IDOK));
		ui::center_choice(GetDlgItem(opt, IDC_CODEPAGE), GetDlgItem(opt, IDC_CODEPAGE_LABEL));
		for (auto [box, row] : {std::pair{IDC_GPU, IDC_GPU_LABEL}, {IDC_PRESET, IDC_PRESET_LABEL},
		                        {IDC_SPRITE_FILTER, IDC_SAMPLING_LABEL}, {IDC_FILTER, IDC_SCALING_LABEL}})
			ui::center_choice(GetDlgItem(gfx, box), GetDlgItem(gfx, row));
		return TRUE;
	}
	if (uMsg == WM_COMMAND && LOWORD(wParam) == IDC_LANGUAGE && HIWORD(wParam) == CBN_SELCHANGE) {
		auto index = SendDlgItemMessageW(hWnd, IDC_LANGUAGE, CB_GETCURSEL, 0, 0);
		if (index < 0 || index >= std::ssize(ui::languages)) return TRUE;
		language = static_cast<int>(index);
		ui::Localizer local{language};
		auto dev = panelDevice_->GetWindowHandle(), gfx = panelGraphics_->GetWindowHandle();
		auto key = panelKey_->GetWindowHandle(), opt = panelOption_->GetWindowHandle();
		local.menu(hWnd, ID_MENUITEM_MAIN_EXIT);
		local.tab_titles(wndTab_->GetWindowHandle());
		local.captions(hWnd, ui::main, {ID_BUTTON_EXECUTE, IDOK, IDCANCEL, IDC_LANGUAGE_LABEL});
		local.captions(dev, ui::device, {IDC_STYLE_LABEL, IDC_RADIO_FULLSCREEN, IDC_RADIO_WINDOW,
			IDC_SIZE_LABEL, IDC_RATE_LABEL, IDC_RADIO_FPS_AUTO, IDC_AUDIO_LABEL, IDC_MUTE});
		local.captions(gfx, ui::graphics, {IDC_BACKEND_LABEL, IDC_BACKEND_AUTO, IDC_VSYNC, IDC_GPU_BOOST,
			IDC_QUALITY_LABEL, IDC_PRESET_LABEL, IDC_SAMPLING_LABEL, IDC_SCALING_LABEL, IDC_CAS});
		local.combo(gfx, IDC_GPU, ui::gpu);
		local.combo(gfx, IDC_PRESET, ui::presets);
		local.combo(gfx, IDC_SPRITE_FILTER, ui::sampling);
		local.combo(gfx, IDC_FILTER, ui::filters);
		SetDlgItemTextW(key, IDC_PAD_LABEL, ui::columns[2][language].data());
		if (!IsWindowEnabled(GetDlgItem(key, IDC_COMBO_PADINDEX))) local.combo(key, IDC_COMBO_PADINDEX, {&ui::no_pad, 1});
		local.list(GetDlgItem(key, IDC_LIST_KEY), ui::columns, ui::actions);
		local.list(GetDlgItem(opt, IDC_LIST_OPTION), {&ui::tabs[3], 1}, ui::options);
		local.captions(opt, ui::maintenance, {IDC_CODEPAGE_LABEL, IDC_CACHE_LABEL, IDC_PRECOMPILE, IDC_CLEAR_CACHE, IDC_DOWNLOAD_LINKS});
		local.combo(opt, IDC_CODEPAGE, ui::pages);
		panelOption_->display(language);
		if (::IsWindowVisible(hWnd))
			RedrawWindow(hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
		return TRUE;
	}
	if ((uMsg == WM_CLOSE || uMsg == WM_COMMAND) && panelOption_ != NULL && panelOption_->busy()) return TRUE;
	switch (uMsg) {
	case WM_CLOSE:
		DestroyWindow(hWnd);
		return TRUE;
	case WM_DESTROY:
		PostQuitMessage(0);
		break;
	case WM_COMMAND:
		switch (LOWORD(wParam)) {
		case IDOK:
		case ID_BUTTON_EXECUTE:
			if (!Save()) return TRUE;
			if (LOWORD(wParam) == ID_BUTTON_EXECUTE) _RunExecutor();
			[[fallthrough]];
		case ID_MENUITEM_MAIN_EXIT:
		case IDCANCEL:
			DestroyWindow(hWnd);
			return TRUE;
		}
		break;
	case WM_NOTIFY:
		if (reinterpret_cast<NMHDR*>(lParam)->code == TCN_SELCHANGE) wndTab_->ShowPage();
		break;
	}
	return _CallPreviousWindowProcedure(hWnd, uMsg, wParam, lParam);
}
void MainWindow::_RunExecutor() {
	PROCESS_INFORMATION infoProcess{};
	STARTUPINFO si{.cb = sizeof(STARTUPINFO)};
	auto const directory = PathProperty::GetModuleDirectory();
	auto path = directory + L"dnc.exe";
	if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
		path = directory + L"th_dnh.exe";
	auto const res = CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, 0,
		nullptr, directory.c_str(), &si, &infoProcess);
	if(res == 0) {
		std::wstring log = StringUtility::Format(L"実行失敗\r\n%s", ErrorUtility::GetLastErrorMessage().c_str());
		Logger::WriteTop(log);
		return;
	}

	::CloseHandle(infoProcess.hProcess);
	::CloseHandle(infoProcess.hThread);
}

bool MainWindow::Save() {
	WriteConfiguration();
	if (DnhConfiguration::GetInstance()->SaveConfigFile()) return true;
	engine::platform::show_error_dialog({
		.title = engine::text::to_utf8(ui::title[language]).value_or(""),
		.heading = std::array{"Could not save settings", "无法保存设置", "設定を保存できません"}[language],
		.summary = std::array{"Check write access to config.dat and dnc_config.dat.", "请检查 config.dat 和 dnc_config.dat 的写入权限。", "config.dat と dnc_config.dat の書き込み権限を確認してください。"}[language],
		.owner_hwnd = hWnd_,
		.copy_label = std::array{"Copy Error", "复制错误", "エラーをコピー"}[language],
		.close_label = std::array{"Close", "关闭", "閉じる"}[language]});
	return false;
}

void MainWindow::UpdateKeyAssign() {
	if (panelKey_->IsWindowVisible()) panelKey_->UpdateKeyAssign();
}

void MainWindow::ReadConfiguration() {
	auto& config = *DnhConfiguration::GetInstance();
	SendDlgItemMessageW(hWnd_, IDC_LANGUAGE, CB_SETCURSEL, ui::index(ui::languages, config.graphics.at("ui_language")), 0);
	SendMessageW(hWnd_, WM_COMMAND, MAKEWPARAM(IDC_LANGUAGE, CBN_SELCHANGE), 0);
	panelDevice_->ReadConfiguration(config);
	panelGraphics_->ReadConfiguration(config);
	panelKey_->ReadConfiguration(config);
	panelOption_->ReadConfiguration(config);
}

void MainWindow::WriteConfiguration() {
	auto& config = *DnhConfiguration::GetInstance();
	config.graphics["ui_language"] = ui::languages[language];
	panelDevice_->WriteConfiguration(config);
	panelGraphics_->WriteConfiguration(config);
	panelKey_->WriteConfiguration(config);
	panelOption_->WriteConfiguration(config);
}

bool DevicePanel::Initialize(HWND parent) {
	if (!Attach(CreateDialogW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_PANEL_DEVICE),
	                          parent, _StaticWindowProcedure))) return false;
	comboWindowSize_.Attach(GetDlgItem(hWnd_, IDC_COMBO_WINDOWSIZE));
	for (auto size : {L"640x480", L"800x600", L"960x720", L"1280x960", L"1600x1200", L"1920x1440"})
		comboWindowSize_.AddString(size);
	return true;
}

void DevicePanel::ReadConfiguration(DnhConfiguration& config) {
	CheckRadioButton(hWnd_, IDC_RADIO_FULLSCREEN, IDC_RADIO_WINDOW,
		config.GetScreenMode() == DirectGraphics::SCREENMODE_FULLSCREEN ? IDC_RADIO_FULLSCREEN : IDC_RADIO_WINDOW);
	CheckRadioButton(hWnd_, IDC_RADIO_FPS_1, IDC_RADIO_FPS_AUTO, IDC_RADIO_FPS_1 + config.GetFpsType());
	comboWindowSize_.SetSelectedIndex(config.GetWindowSize());
	CheckDlgButton(hWnd_, IDC_MUTE, config.graphics.at("mute") == "1");
}

void DevicePanel::WriteConfiguration(DnhConfiguration& config) {
	config.SetScreenMode(IsDlgButtonChecked(hWnd_, IDC_RADIO_FULLSCREEN)
		? DirectGraphics::SCREENMODE_FULLSCREEN : DirectGraphics::SCREENMODE_WINDOW);
	if (int size = comboWindowSize_.GetSelectedIndex(); size >= 0) config.SetWindowSize(size);
	for (int id = IDC_RADIO_FPS_1; id <= IDC_RADIO_FPS_AUTO; ++id)
		if (IsDlgButtonChecked(hWnd_, id)) config.SetFpsType(id - IDC_RADIO_FPS_1);
	config.graphics["mute"] = IsDlgButtonChecked(hWnd_, IDC_MUTE) ? "1" : "0";
}

bool KeyPanel::Initialize(HWND hParent) {
	if (!Attach(CreateDialogW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_PANEL_KEY),
	                          hParent, _StaticWindowProcedure))) return false;

	comboPadIndex_.Attach(::GetDlgItem(hWnd_, IDC_COMBO_PADINDEX));

	HWND hListKey = ::GetDlgItem(hWnd_, IDC_LIST_KEY);
	ListView_SetExtendedListViewStyleEx(hListKey, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

	viewKey_ = new KeyListView();
	viewKey_->Attach(hListKey);
	static_assert(EDirectInput::KEY_LEFT == 0 && std::ssize(ui::actions) == EDirectInput::KEY_PAUSE + 1);
	for (int i = 0; i < std::ssize(ui::columns); ++i) viewKey_->AddColumn(0, i, L"");
	for (int i = 0; i < std::ssize(ui::actions); ++i) viewKey_->SetText(i, COL_ACTION, ui::actions[i][0].data());
	LocateParts();

	return true;
}
void KeyPanel::LocateParts() {
	if (viewKey_ == NULL) return;
	auto const list = viewKey_->GetWindowHandle();
	auto const width = viewKey_->GetClientWidth();
	auto const action = width * 36 / 100;
	auto const keyboard = width * 34 / 100;
	ListView_SetColumnWidth(list, COL_ACTION, action);
	ListView_SetColumnWidth(list, COL_KEY_ASSIGN, keyboard);
	ListView_SetColumnWidth(list, COL_PAD_ASSIGN, width - action - keyboard);
}
bool KeyPanel::StartUp() {
	auto* input = EDirectInput::GetInstance();
	auto* config = DnhConfiguration::GetInstance();
	int const count = input->GetPadDeviceCount();
	for (int i = 0; i < count; ++i)
		comboPadIndex_.AddString(StringUtility::Format(L"%d : %s", i + 1, input->GetPadDeviceInformation(i).c_str()));
	if (!count) {
		comboPadIndex_.AddString(ui::no_pad[ui::index(ui::languages, config->graphics.at("ui_language"))].data());
		comboPadIndex_.SetWindowEnable(false);
	}
	comboPadIndex_.SetSelectedIndex(std::clamp(config->GetPadIndex(), 0, (std::max)(0, count - 1)));
	return true;
}

void KeyPanel::_UpdateText(int row, DnhConfiguration& config) {
	auto vk = config.GetVirtualKey(row);
	if (vk == NULL) return;
	viewKey_->SetText(row, COL_KEY_ASSIGN, listKeyCode_.GetCodeText(vk->GetKeyCode()));
	viewKey_->SetText(row, COL_PAD_ASSIGN, StringUtility::Format(L"%02d", vk->GetPadButton()));
}
void KeyPanel::UpdateKeyAssign() {
	auto const key = std::exchange(viewKey_->pressed, -1);
	int row = viewKey_->GetSelectedRow();
	if (row < 0) return;
	auto* input = EDirectInput::GetInstance();
	auto& config = *DnhConfiguration::GetInstance();
	auto vk = config.GetVirtualKey(row);
	bool bChange = listKeyCode_.IsValidCode(key);
	if (bChange) vk->SetKeyCode(key);

	int const pad = comboPadIndex_.GetSelectedIndex();
	for (int button = 0; button < DirectInput::MAX_PAD_BUTTON + 4; ++button) {
		if (input->GetPadState(pad, button) != KEY_PUSH) continue;
		vk->SetPadIndex(pad);
		vk->SetPadButton(button);
		bChange = true;
		break;
	}
	if (bChange) {
		_UpdateText(row, config);
		viewKey_->SetSelectedRow((row + 1) % viewKey_->GetRowCount());
	}
}

void KeyPanel::ReadConfiguration(DnhConfiguration& config) {
	for (int row = 0; row < viewKey_->GetRowCount(); ++row) _UpdateText(row, config);
}
void KeyPanel::WriteConfiguration(DnhConfiguration& config) {
	int padIndex = comboPadIndex_.GetSelectedIndex();
	if (IsWindowEnabled(comboPadIndex_.GetWindowHandle()) && padIndex >= 0) config.SetPadIndex(padIndex);
}

//KeyPanel::KeyListView
LRESULT KeyPanel::KeyListView::_WindowProcedure(HWND hWnd,UINT uMsg,WPARAM wParam,LPARAM lParam) {
	switch (uMsg) {
		case WM_SYSKEYDOWN:
			if (wParam == VK_F4) break;
			[[fallthrough]];
		case WM_KEYDOWN:
			// Woo stores set-1 scan codes with the extended key bit in bit 7.
			if (!(lParam & (1LL << 30))) {
				pressed = static_cast<int>((lParam >> 16) & 0x7f);
				if (lParam & (1LL << 24)) pressed |= 0x80;
				if (wParam == VK_PAUSE) pressed = DIK_PAUSE;
				if (wParam == VK_NUMLOCK) pressed = DIK_NUMLOCK;
			}
			return FALSE;
	}
	return _CallPreviousWindowProcedure(hWnd, uMsg, wParam, lParam);
}

bool OptionPanel::Initialize(HWND hParent) {
	if (!Attach(CreateDialogW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_PANEL_OPTION),
	                          hParent, _StaticWindowProcedure))) return false;

	HWND hListOption = ::GetDlgItem(hWnd_, IDC_LIST_OPTION);
	ListView_SetExtendedListViewStyleEx(hListOption, LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES, LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES);

	viewOption_ = new WListView();
	viewOption_->Attach(hListOption);
	viewOption_->AddColumn(0, 0, L"");
	for (int i = 0; i < std::ssize(ui::options); ++i) viewOption_->SetText(i, 0, ui::options[i][0].data());
	LocateParts();

	return true;
}
void OptionPanel::LocateParts() {
	if (viewOption_ != NULL)
		ListView_SetColumnWidth(viewOption_->GetWindowHandle(), 0, viewOption_->GetClientWidth());
}
LRESULT OptionPanel::_WindowProcedure(HWND hWnd,UINT uMsg,WPARAM wParam,LPARAM lParam) {
    constexpr UINT_PTR cache_timer=IDC_CACHE_STATUS;
    auto status = [&](ui::Text text) { result_ = CacheResult::message(text); display(language_); };
    auto enable=[&](BOOL on) {
        for(int id : {IDC_PRECOMPILE, IDC_CLEAR_CACHE}) EnableWindow(GetDlgItem(hWnd,id),on);
    };
    if(uMsg==WM_COMMAND && (LOWORD(wParam)==IDC_PRECOMPILE || LOWORD(wParam)==IDC_CLEAR_CACHE)) {
        if(cache_.busy()) return 0;
        bool compile=LOWORD(wParam)==IDC_PRECOMPILE;
        // Human-visible status polling only. Compilation and disk I/O run off the GUI thread.
        if (!SetTimer(hWnd,cache_timer,100,nullptr)) {
            status({L"Could not start the timer.", L"无法创建状态计时器。", L"タイマーを開始できません。"});
            return 0;
        }
        if (!cache_.start(compile, page())) {
            KillTimer(hWnd, cache_timer);
            status({L"Could not start the cache task.", L"无法启动缓存任务。", L"処理を開始できません。"});
            return 0;
        }
        enable(FALSE);
        status(compile ? ui::Text{L"Precompiling…", L"正在预编译…", L"事前コンパイル中…"}
                       : ui::Text{L"Clearing cache…", L"正在清除缓存…", L"キャッシュ削除中…"});
        return 0;
    }
    if(uMsg==WM_TIMER && wParam==cache_timer) {
        if(!cache_.poll(result_)) return 0;
        KillTimer(hWnd,cache_timer);
        enable(TRUE);
        display(language_);
        return 0;
    }
	auto* nm = uMsg == WM_NOTIFY ? reinterpret_cast<NMHDR*>(lParam) : nullptr;
	if (nm && nm->idFrom == IDC_DOWNLOAD_LINKS && (nm->code == NM_CLICK || nm->code == NM_RETURN))
		return ui::open_download_link(hWnd, lParam) ? 0 : 1;
	return WPanel::_WindowProcedure(hWnd, uMsg, wParam, lParam);
}

void OptionPanel::ReadConfiguration(DnhConfiguration& config) {
	auto list = viewOption_->GetWindowHandle();
	SendDlgItemMessageW(hWnd_, IDC_CODEPAGE, CB_SETCURSEL, ui::index(ui::encodings, config.graphics.at("script_codepage")), 0);
	ListView_SetCheckState(list, ROW_LOG_WINDOW, config.IsLogWindow());
	ListView_SetCheckState(list, ROW_LOG_FILE, config.IsLogFile());
	ListView_SetCheckState(list, ROW_MOUSE_UNVISIBLE, !config.IsMouseVisible());
	ListView_SetCheckState(list, ROW_AUTO_UPDATE, config.graphics.at("auto_update") == "1");
}

void OptionPanel::WriteConfiguration(DnhConfiguration& config) {
	auto list = viewOption_->GetWindowHandle();
	config.graphics["script_codepage"] = ui::encodings[page()];
	config.SetLogWindow(ListView_GetCheckState(list, ROW_LOG_WINDOW));
	config.SetLogFile(ListView_GetCheckState(list, ROW_LOG_FILE));
	config.SetMouseVisible(!ListView_GetCheckState(list, ROW_MOUSE_UNVISIBLE));
	config.graphics["auto_update"] = ListView_GetCheckState(list, ROW_AUTO_UPDATE) ? "1" : "0";
}
