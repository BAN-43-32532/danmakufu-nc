#include"MainWindow.hpp"
#include"GcLibImpl.hpp"
#include "../Common/BackendSettings.hpp"

namespace {
constexpr int first_backend = 1200;
}

/**********************************************************
//MainWindow
**********************************************************/
MainWindow::MainWindow()
{

}
MainWindow::~MainWindow()
{

}
bool MainWindow::Initialize()
{
	hWnd_ = ::CreateDialog(GetModuleHandleW(nullptr),
							MAKEINTRESOURCE(IDD_DIALOG_MAIN),
							NULL,(DLGPROC)_StaticWindowProcedure);

//	::SetClassLong(hWnd_, GCL_HICON, 
//		( LONG )(HICON)LoadImage(Application::GetApplicationHandle(), MAKEINTRESOURCE(IDI_ICON), IMAGE_ICON, 32, 32, 0));

	if (!Attach(hWnd_)) return false;
	::ShowWindow(hWnd_, SW_HIDE);

	//タブ
	HWND hTab = GetDlgItem(hWnd_, IDC_TAB_MAIN);
	wndTab_ = new WTabControll();
	wndTab_->Attach(hTab);

	//DevicePanel
	panelDevice_ = new DevicePanel();
	if (!panelDevice_->Initialize(hTab)) return false;
	wndTab_->AddTab(L"Device", panelDevice_);

	//KeyPanel
	panelKey_ = new KeyPanel();
	if (!panelKey_->Initialize(hTab)) return false;
	wndTab_->AddTab(L"Key", panelKey_);

	//OptionPanel
	panelOption_ = new OptionPanel();
	if (!panelOption_->Initialize(hTab)) return false;
	wndTab_->AddTab(L"Option", panelOption_);

	//初期化完了
	ReadConfiguration();
	MoveWindowCenter();
	wndTab_->ShowPage();

	wndTab_->LocateParts();
	::ShowWindow(hWnd_, SW_SHOW);

	return true;
}
bool MainWindow::StartUp()
{
	panelKey_->StartUp();
	return true;
}
LRESULT MainWindow::_WindowProcedure(HWND hWnd,UINT uMsg,WPARAM wParam,LPARAM lParam)
{
	switch (uMsg)
	{
		case WM_CLOSE:
		{
            if (panelDevice_ != NULL && panelDevice_->busy()) return 0;
			::DestroyWindow(hWnd);
			break;
		}
		case WM_DESTROY:
		{
			::PostQuitMessage(0);
			break;
		}
		case WM_COMMAND:
		{
			if (panelDevice_ != NULL && panelDevice_->busy()) return 0;
            switch(wParam & 0xffff)
			{
				case ID_MENUITEM_MAIN_EXIT:
				case IDCANCEL:
					::DestroyWindow(hWnd_);
					break;

				case IDOK:
					if (!Save()) break;
					::DestroyWindow(hWnd_);
					break;

				case ID_BUTTON_EXECUTE:
				{
					if (!Save()) break;
					_RunExecutor();
					::DestroyWindow(hWnd_);
					break;
				}
			}
			break;
		}

		case WM_NOTIFY:
		{
			switch (((NMHDR *)lParam)->code)
			{
				case TCN_SELCHANGE:
					wndTab_->ShowPage();
					break;
			}
			break;
		}

	}
	return _CallPreviousWindowProcedure(hWnd, uMsg, wParam, lParam);
}
void MainWindow::_RunExecutor()
{
	PROCESS_INFORMATION infoProcess;
	ZeroMemory(&infoProcess, sizeof(infoProcess));

	STARTUPINFO si;
	ZeroMemory(&si, sizeof(si));
	si.cb = sizeof(STARTUPINFO);

	auto const directory = PathProperty::GetModuleDirectory();
	auto path = directory + L"dnh_woo2.exe";
	if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
		path = directory + L"th_dnh.exe";
	auto const res = CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, 0,
		nullptr, directory.c_str(), &si, &infoProcess);
	if(res == 0)
	{
		std::wstring log = StringUtility::Format(L"実行失敗\r\n%s", ErrorUtility::GetLastErrorMessage().c_str());
		Logger::WriteTop(log);
		return;
	}

	::CloseHandle(infoProcess.hProcess);
	::CloseHandle(infoProcess.hThread);
}

bool MainWindow::Save()
{
	if (!panelDevice_->save_backend()) return false;
	WriteConfiguration();
	DnhConfiguration* config = DnhConfiguration::GetInstance();
	if (!config->SaveConfigFile()) {
		MessageBoxW(hWnd_, L"Cannot write config.dat", L"DNH Woo Config", MB_ICONERROR);
		return false;
	}

	return true;
}
void MainWindow::UpdateKeyAssign()
{
	if(!panelKey_->IsWindowVisible())return;
	panelKey_->UpdateKeyAssign();

}
void MainWindow::ReadConfiguration()
{
	panelDevice_->ReadConfiguration();
	panelKey_->ReadConfiguration();
	panelOption_->ReadConfiguration();
}
void MainWindow::WriteConfiguration()
{
	panelDevice_->WriteConfiguration();
	panelKey_->WriteConfiguration();
	panelOption_->WriteConfiguration();
}

/**********************************************************
//DevicePanel
**********************************************************/
DevicePanel::DevicePanel()
{
}
DevicePanel::~DevicePanel()
{

}
bool DevicePanel::Initialize(HWND hParent)
{
	hWnd_ = ::CreateDialog(GetModuleHandleW(nullptr),
							MAKEINTRESOURCE(IDD_PANEL_DEVICE),
							hParent,(DLGPROC)_StaticWindowProcedure);
	if (!Attach(hWnd_)) return false;

	comboWindowSize_.Attach(::GetDlgItem(hWnd_, IDC_COMBO_WINDOWSIZE));
	comboWindowSize_.AddString(L"640x480");
	comboWindowSize_.AddString(L"800x600");
	comboWindowSize_.AddString(L"960x720");
	comboWindowSize_.AddString(L"1280x960");
	comboWindowSize_.AddString(L"1600x1200");
	comboWindowSize_.AddString(L"1920x1440");

	auto& options = DnhConfiguration::GetInstance()->graphics;
    CheckDlgButton(hWnd_, IDC_MUTE, options["mute"] == "1" ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hWnd_, IDC_VSYNC, options["vsync"] == "1" ? BST_CHECKED : BST_UNCHECKED);
    for (auto label : {L"Auto", L"High performance", L"Integrated"})
        SendDlgItemMessageW(hWnd_, IDC_GPU, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendDlgItemMessageW(hWnd_, IDC_GPU, CB_SETCURSEL, options["gpu"] == "integrated" ? 2 : options["gpu"] == "high_performance" ? 1 : 0, 0);
    std::wstring selected(options.at("backend").begin(), options.at("backend").end());
	int checked = first_backend;
	for (auto const& choice : backend_settings::choices()) {
		auto const index = static_cast<int>(backends_.size());
		auto const id = first_backend + index;
		auto label = choice.name;
		CharUpperBuffW(label.data(), static_cast<DWORD>(label.size()));
		if (!index) label = L"Auto";
		RECT rect{12 + 60 * index, 109, 68 + 60 * index, 122};
		MapDialogRect(hWnd_, &rect);
		auto const style = WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | (index ? 0 : WS_GROUP | WS_TABSTOP);
		auto button = CreateWindowExW(0, L"BUTTON", label.c_str(), style, rect.left, rect.top,
			rect.right - rect.left, rect.bottom - rect.top, hWnd_,
			reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
		if (!button) return false;
		SendMessageW(button, WM_SETFONT, SendMessageW(hWnd_, WM_GETFONT, 0, 0), FALSE);
		EnableWindow(button, choice.available);
		if (choice.available && selected == choice.name) checked = id;
		backends_.push_back(choice.name);
	}
	CheckRadioButton(hWnd_, first_backend, first_backend + static_cast<int>(backends_.size()) - 1, checked);
	return true;
}

auto DevicePanel::save_backend() const -> bool {
	int id = first_backend;
	for (auto const& name : backends_) {
		if (IsWindowEnabled(GetDlgItem(hWnd_, id)) && IsDlgButtonChecked(hWnd_, id) == BST_CHECKED)
			{
                auto const gpu = SendDlgItemMessageW(hWnd_, IDC_GPU, CB_GETCURSEL, 0, 0);
                auto& options = DnhConfiguration::GetInstance()->graphics;
                options["backend"].assign(name.begin(), name.end());
                options["mute"] = IsDlgButtonChecked(hWnd_, IDC_MUTE) == BST_CHECKED ? "1" : "0";
                options["vsync"] = IsDlgButtonChecked(hWnd_, IDC_VSYNC) == BST_CHECKED ? "1" : "0";
                options["gpu"] = gpu == 2 ? "integrated" : gpu == 1 ? "high_performance" : "auto";
                return true;
            }
		++id;
	}
	return false;
}

LRESULT DevicePanel::_WindowProcedure(HWND hWnd,UINT uMsg,WPARAM wParam,LPARAM lParam)
{
    constexpr UINT_PTR cache_timer=IDC_CACHE_STATUS;
    auto enable=[&](BOOL on) {
        for(int id : {IDC_PRECOMPILE, IDC_CLEAR_CACHE}) EnableWindow(GetDlgItem(hWnd,id),on);
    };
    if(uMsg==WM_COMMAND && (LOWORD(wParam)==IDC_PRECOMPILE || LOWORD(wParam)==IDC_CLEAR_CACHE)) {
        if(cache_.busy()) return 0;
        bool compile=LOWORD(wParam)==IDC_PRECOMPILE;
        try {
            // Human-visible status polling only. Compilation and disk I/O run off the GUI thread.
            if (!SetTimer(hWnd,cache_timer,100,nullptr)) {
                SetDlgItemTextW(hWnd,IDC_CACHE_STATUS,L"无法创建状态计时器。");
                return 0;
            }
            cache_.start(compile);
            enable(FALSE);
            SetDlgItemTextW(hWnd,IDC_CACHE_STATUS,compile?L"正在预编译当前作品…":L"正在清除缓存…");
        } catch (...) {
            KillTimer(hWnd,cache_timer);
            SetDlgItemTextW(hWnd,IDC_CACHE_STATUS,L"无法启动缓存任务。");
        }
        return 0;
    }
    if(uMsg==WM_TIMER && wParam==cache_timer) {
        CacheResult result;
        try {
            if(!cache_.poll(result)) return 0;
        } catch (...) { result.status=L"缓存任务失败。"; }
        KillTimer(hWnd,cache_timer);
        enable(TRUE);
        SetDlgItemTextW(hWnd,IDC_CACHE_STATUS,result.status.c_str());
        return 0;
    }
	return WPanel::_WindowProcedure(hWnd, uMsg, wParam, lParam);
}
void DevicePanel::ReadConfiguration()
{
	DnhConfiguration* config = DnhConfiguration::GetInstance();
	int screenMode = config->GetScreenMode();
	switch(screenMode)
	{
	case DirectGraphics::SCREENMODE_FULLSCREEN:
		SendDlgItemMessage(hWnd_, IDC_RADIO_FULLSCREEN ,BM_SETCHECK, 1, 0);
		break;
	default:
		SendDlgItemMessage(hWnd_, IDC_RADIO_WINDOW ,BM_SETCHECK, 1, 0);
		break;
	}

	int windowSize = config->GetWindowSize();
	comboWindowSize_.SetSelectedIndex(windowSize);

	int fpsType = config->GetFpsType();
	switch(fpsType)
	{
	case DnhConfiguration::FPS_NORMAL:
		SendDlgItemMessage(hWnd_, IDC_RADIO_FPS_1 ,BM_SETCHECK, 1, 0);
		break;
	case DnhConfiguration::FPS_1_2:
		SendDlgItemMessage(hWnd_, IDC_RADIO_FPS_2 ,BM_SETCHECK, 1, 0);
		break;
	case DnhConfiguration::FPS_1_3:
		SendDlgItemMessage(hWnd_, IDC_RADIO_FPS_3 ,BM_SETCHECK, 1, 0);
		break;
	case DnhConfiguration::FPS_AUTO:
		SendDlgItemMessage(hWnd_, IDC_RADIO_FPS_AUTO ,BM_SETCHECK, 1, 0);
		break;
	}

}
void DevicePanel::WriteConfiguration()
{
	DnhConfiguration* config = DnhConfiguration::GetInstance();
	int screenMode = DirectGraphics::SCREENMODE_WINDOW;
	if(SendDlgItemMessage(hWnd_, IDC_RADIO_FULLSCREEN, BM_GETCHECK, 0, 0))
		screenMode = DirectGraphics::SCREENMODE_FULLSCREEN;
	config->SetScreenMode(screenMode);

	int windowSize = comboWindowSize_.GetSelectedIndex();
	config->SetWindowSize(windowSize);

	int fpsType = DnhConfiguration::FPS_NORMAL;
	if(SendDlgItemMessage(hWnd_, IDC_RADIO_FPS_1, BM_GETCHECK, 0, 0))
		fpsType = DnhConfiguration::FPS_NORMAL;
	else if(SendDlgItemMessage(hWnd_, IDC_RADIO_FPS_2, BM_GETCHECK, 0, 0))
		fpsType = DnhConfiguration::FPS_1_2;
	else if(SendDlgItemMessage(hWnd_, IDC_RADIO_FPS_3, BM_GETCHECK, 0, 0))
		fpsType = DnhConfiguration::FPS_1_3;
	else if(SendDlgItemMessage(hWnd_, IDC_RADIO_FPS_AUTO, BM_GETCHECK, 0, 0))
		fpsType = DnhConfiguration::FPS_AUTO;
	config->SetFpsType(fpsType);
}

/**********************************************************
//KeyPanel
**********************************************************/
KeyPanel::KeyPanel()
{
}
KeyPanel::~KeyPanel()
{

}
bool KeyPanel::Initialize(HWND hParent)
{
	hWnd_ = ::CreateDialog(GetModuleHandleW(nullptr),
							MAKEINTRESOURCE(IDD_PANEL_KEY),
							hParent,(DLGPROC)_StaticWindowProcedure);
	if (!Attach(hWnd_)) return false;

	comboPadIndex_.Attach(::GetDlgItem(hWnd_, IDC_COMBO_PADINDEX));

	HWND hListKey = ::GetDlgItem(hWnd_, IDC_LIST_KEY);
	DWORD dwStyle = ListView_GetExtendedListViewStyle(hListKey);
	dwStyle |= LVS_EX_FULLROWSELECT|LVS_EX_GRIDLINES;
	ListView_SetExtendedListViewStyle(hListKey, dwStyle);
//	HIMAGELIST hImageList = ImageList_Create(32 , 22 , ILC_COLOR4 |ILC_MASK , 2 , 1);
//	ListView_SetImageList(hList, hImageList, LVSIL_SMALL) ;

	viewKey_ = new KeyListView();
	viewKey_->Attach(hListKey);
	viewKey_->AddColumn(0, COL_ACTION, L"Action(動作) [操作]");
	viewKey_->AddColumn(0, COL_KEY_ASSIGN, L"Keyboard(キーボード) [键盘按键]");
	viewKey_->AddColumn(0, COL_PAD_ASSIGN, L"Pad(パッド) [手柄按键]");

	std::map<int, std::wstring> mapViewText;
	mapViewText[EDirectInput::KEY_LEFT] = L"Left(左)";
	mapViewText[EDirectInput::KEY_RIGHT] = L"Right(右)";
	mapViewText[EDirectInput::KEY_UP] = L"Up(上)";
	mapViewText[EDirectInput::KEY_DOWN] = L"Down(下)";
	mapViewText[EDirectInput::KEY_OK] = L"Decide(決定) [确认]";
	mapViewText[EDirectInput::KEY_CANCEL] = L"Cancel(キャンセル) [取消]";
	mapViewText[EDirectInput::KEY_SHOT] = L"Shot(ショット) [射击键]";
	mapViewText[EDirectInput::KEY_BOMB] = L"Spell(スペル) [施放符卡]";
	mapViewText[EDirectInput::KEY_SLOWMOVE] = L"Slow-Moving(低速移動) [低速移动]";
	mapViewText[EDirectInput::KEY_USER1] = L"User1(ユーザ定義1) [自定义按键1]";
	mapViewText[EDirectInput::KEY_USER2] = L"User2(ユーザ定義2) [自定义按键2]";
	mapViewText[EDirectInput::KEY_PAUSE] = L"Pause(ポーズ) [暂停]";
	for(int iView = 0 ; iView < mapViewText.size() ; iView++)
	{
		std::wstring text = mapViewText[iView];
		viewKey_->SetText(iView, COL_ACTION, text);
		_UpdateText(iView);
	}
	LocateParts();

	return true;
}
void KeyPanel::LocateParts()
{
	if (viewKey_ == NULL) return;
	auto const list = viewKey_->GetWindowHandle();
	auto const width = viewKey_->GetClientWidth();
	auto const action = width * 36 / 100;
	auto const keyboard = width * 34 / 100;
	ListView_SetColumnWidth(list, COL_ACTION, action);
	ListView_SetColumnWidth(list, COL_KEY_ASSIGN, keyboard);
	ListView_SetColumnWidth(list, COL_PAD_ASSIGN, width - action - keyboard);
}
bool KeyPanel::StartUp()
{
	EDirectInput* input = EDirectInput::GetInstance();
	int padCount = input->GetPadDeviceCount();
	for(int iPad = 0; iPad < padCount ; iPad++)
	{
		auto name = input->GetPadDeviceInformation(iPad);
		std::wstring strPad = StringUtility::Format(L"%d : %s", iPad+1, name.c_str());
		comboPadIndex_.AddString(strPad);
	}
	if(padCount == 0)
	{
		comboPadIndex_.AddString(L"(none)");
		comboPadIndex_.SetWindowEnable(false);
	}

	DnhConfiguration* config = DnhConfiguration::GetInstance();
	int padIndex = config->GetPadIndex();
	padIndex = min(padIndex, padCount-1);
	padIndex = max(padIndex, 0);
	comboPadIndex_.SetSelectedIndex(padIndex);

	return true;
}

LRESULT KeyPanel::_WindowProcedure(HWND hWnd,UINT uMsg,WPARAM wParam,LPARAM lParam)
{
	return WPanel::_WindowProcedure(hWnd, uMsg, wParam, lParam);
}
void KeyPanel::_UpdateText(int row)
{
	DnhConfiguration* config = DnhConfiguration::GetInstance();
	ref_count_ptr<VirtualKey> vk = config->GetVirtualKey(row);
	if(vk == NULL)return;

	int keyCode = vk->GetKeyCode();
	std::wstring strKey = listKeyCode_.GetCodeText(keyCode);
	viewKey_->SetText(row, COL_KEY_ASSIGN, strKey);

	int padButton = vk->GetPadButton();
	std::wstring strPad = StringUtility::Format(L"PAD %02d", padButton);
	viewKey_->SetText(row, COL_PAD_ASSIGN, strPad);
	
}
void KeyPanel::UpdateKeyAssign()
{
	auto const key = std::exchange(viewKey_->pressed, -1);
	int row = viewKey_->GetSelectedRow();
	if (row < 0) return;
	auto* input = EDirectInput::GetInstance();
	auto vk = DnhConfiguration::GetInstance()->GetVirtualKey(row);
	bool bChange = listKeyCode_.IsValidCode(key);
	if (bChange) vk->SetKeyCode(key);

	int pushPadIndex = comboPadIndex_.GetSelectedIndex();
	int pushPadButton = -1;
	for(int iButton = 0 ; iButton < DirectInput::MAX_PAD_BUTTON ; iButton++)
	{
		int state = input->GetPadState(pushPadIndex, iButton);
		if(state != KEY_PUSH)continue;

		pushPadButton = iButton;
		bChange = true;
		break;
	}
	if(pushPadButton >= 0)
	{
		vk->SetPadIndex(pushPadIndex);
		vk->SetPadButton(pushPadButton);
	}

	if(bChange)
	{
		_UpdateText(row);

		int nextRow = row + 1;
		if(nextRow >= viewKey_->GetRowCount())
			nextRow = 0;
		viewKey_->SetSelectedRow(nextRow);
	}
}

void KeyPanel::ReadConfiguration()
{
}
void KeyPanel::WriteConfiguration()
{
	DnhConfiguration* config = DnhConfiguration::GetInstance();
	int padIndex = comboPadIndex_.GetSelectedIndex();
	if (IsWindowEnabled(comboPadIndex_.GetWindowHandle())) config->SetPadIndex(padIndex);
}

//KeyPanel::KeyListView
LRESULT KeyPanel::KeyListView::_WindowProcedure(HWND hWnd,UINT uMsg,WPARAM wParam,LPARAM lParam)
{
	switch (uMsg)
	{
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

/**********************************************************
//OptionPanel
**********************************************************/
OptionPanel::OptionPanel()
{
}
OptionPanel::~OptionPanel()
{

}
bool OptionPanel::Initialize(HWND hParent)
{
	hWnd_ = ::CreateDialog(GetModuleHandleW(nullptr),
							MAKEINTRESOURCE(IDD_PANEL_OPTION),
							hParent,(DLGPROC)_StaticWindowProcedure);
	if (!Attach(hWnd_)) return false;

	HWND hListOption = ::GetDlgItem(hWnd_, IDC_LIST_OPTION);
	DWORD dwStyle = ListView_GetExtendedListViewStyle(hListOption);
	dwStyle |= LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES;
	ListView_SetExtendedListViewStyle(hListOption, dwStyle);

	viewOption_ = new WListView();
	viewOption_->Attach(hListOption);
	viewOption_->AddColumn(0, 0, L"Option(オプション) [选项]");
	viewOption_->SetText(ROW_LOG_WINDOW, 0, L"Show LogWindow(ログウィンドウを表示する) [显示调试窗口]");
	viewOption_->SetText(ROW_LOG_FILE, 0, L"Save LogFile(ログファイルを保存する) [保存调试日志]");
	viewOption_->SetText(ROW_MOUSE_UNVISIBLE, 0, L"Hide Mouse Cursor(マウスカーソルを非表示にする) [隐藏鼠标图标]");
	LocateParts();

	return true;
}
void OptionPanel::LocateParts()
{
	if (viewOption_ != NULL)
		ListView_SetColumnWidth(viewOption_->GetWindowHandle(), 0, viewOption_->GetClientWidth());
}
LRESULT OptionPanel::_WindowProcedure(HWND hWnd,UINT uMsg,WPARAM wParam,LPARAM lParam)
{
	return WPanel::_WindowProcedure(hWnd, uMsg, wParam, lParam);
}
void OptionPanel::ReadConfiguration()
{
	DnhConfiguration* config = DnhConfiguration::GetInstance();
	HWND hListOption = viewOption_->GetWindowHandle();
	if(config->IsLogWindow())
		ListView_SetItemState(hListOption, ROW_LOG_WINDOW, INDEXTOSTATEIMAGEMASK(2),LVIS_STATEIMAGEMASK);
	if(config->IsLogFile())
		ListView_SetItemState(hListOption, ROW_LOG_FILE, INDEXTOSTATEIMAGEMASK(2),LVIS_STATEIMAGEMASK);
	if(!config->IsMouseVisible())
		ListView_SetItemState(hListOption, ROW_MOUSE_UNVISIBLE, INDEXTOSTATEIMAGEMASK(2),LVIS_STATEIMAGEMASK);
}
void OptionPanel::WriteConfiguration()
{
	DnhConfiguration* config = DnhConfiguration::GetInstance();
	HWND hListOption = viewOption_->GetWindowHandle();
	config->SetLogWindow(ListView_GetCheckState(hListOption, ROW_LOG_WINDOW) ? true : false);
	config->SetLogFile(ListView_GetCheckState(hListOption, ROW_LOG_FILE) ? true : false);
	config->SetMouseVisible(ListView_GetCheckState(hListOption, ROW_MOUSE_UNVISIBLE) ? false : true);
}

