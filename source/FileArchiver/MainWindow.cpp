#include "MainWindow.hpp"
#include "LibImpl.hpp"
#include <bit>
#include <string_view>

/**********************************************************
//MainWindow
**********************************************************/

MainWindow::MainWindow() = default;
MainWindow::~MainWindow()
{
	//コンパイル中なら停止
	Stop();
	Join();
}
bool MainWindow::Initialize()
{
	hWnd_ = ::CreateDialog((HINSTANCE)GetWindowLong(NULL, GWL_HINSTANCE),
	                       MAKEINTRESOURCE(IDD_DIALOG_MAIN),
	                       NULL, (DLGPROC)_StaticWindowProcedure);

	SetClassLong(hWnd_, GCL_HICON,
		(LONG)(HICON)LoadImage(Application::GetApplicationHandle(), MAKEINTRESOURCE(IDI_ICON), IMAGE_ICON, 32, 32, 0));

	this->Attach(hWnd_);
	ShowWindow(hWnd_, SW_HIDE);

	//Windowを画面の中央に移動
	SetBounds(0, 0, 640, 480);
	SetWindowText(hWnd_, WINDOW_TITLE.c_str());

	RECT drect, mrect;
	HWND hDesk = ::GetDesktopWindow();
	::GetWindowRect(hDesk, &drect);
	::GetWindowRect(hWnd_, &mrect);
	int left = drect.right / 2 - (mrect.right - mrect.left) / 2;
	int top = drect.bottom / 2 - (mrect.bottom - mrect.top) / 2;
	::MoveWindow(hWnd_, left, top, mrect.right - mrect.left, mrect.bottom - mrect.top, TRUE);

	//逆コンパイルボタン
	buttonDecompile_.Attach(GetDlgItem(hWnd_, IDC_BUTTON_DECOMPILE));
	buttonDecompile_.SetWindowEnable(false);

	//リスト
	HWND hList = GetDlgItem(hWnd_, IDC_LIST_FILE);
	DWORD dwStyle = ListView_GetExtendedListViewStyle(hList);
	dwStyle |= LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES;
	ListView_SetExtendedListViewStyle(hList, dwStyle);
	wndListFile_.Attach(hList);
	wndListFile_.AddColumn(160, COL_FILENAME, L"File");
	wndListFile_.AddColumn(160, COL_DIRECTORY, L"Directory");
	wndListFile_.AddColumn(256, COL_FULLPATH, L"Path");

	//ステータスバー
	wndStatus_.Create(hWnd_);
	std::vector<int> sizeStatus;
	sizeStatus.push_back(1600);
	wndStatus_.SetPartsSize(sizeStatus);

	//設定読み込み
	_LoadEnvironment();

	DragAcceptFiles(hWnd_, TRUE);

	ShowWindow(hWnd_, SW_SHOW);

	return true;
}
void MainWindow::_LoadEnvironment()
{
	std::wstring path = PathProperty::GetModuleDirectory() + PATH_ENVIRONMENT;
	RecordBuffer record;
	if (!record.ReadFromFile(path))
		return;
}
void MainWindow::_SaveEnvironment()
{
	std::wstring path = PathProperty::GetModuleDirectory() + PATH_ENVIRONMENT;
	RecordBuffer record;

	record.WriteToFile(path);
}
LRESULT MainWindow::_WindowProcedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg) {
	case WM_CLOSE: {
		::DestroyWindow(hWnd);
		break;
	}
	case WM_DESTROY: {
		//設定保存
		_SaveEnvironment();
		::PostQuitMessage(0);
		break;
	}

	case WM_COMMAND: {
		int id = wParam & 0xffff;
		switch (id) {
		case IDCANCEL: //閉じるボタン
		case ID_MENUITEM_EXIT:
			::DestroyWindow(hWnd);
			break;

		case IDC_BUTTON_ADD:
		case ID_MENUITEM_ADD:
			_AddFileFromDialog();
			break;

		case IDC_BUTTON_DELETE:
			_RemoveFile();
			break;

		case IDC_BUTTON_ARCHIVE:
			_StartArchive();
			break;

		case ID_MENUITEM_VERSION: {
			std::wstring version = WINDOW_TITLE;
			::MessageBox(hWnd_, version.c_str(), L"Version", MB_OK);
			break;
		}
		}

		break;
	}

	case WM_DROPFILES:
		return _DropFiles(wParam, lParam);

	case WM_SIZE: {
		RECT rect;
		::GetClientRect(hWnd_, &rect);
		int wx = rect.left;
		int wy = rect.top;
		int wWidth = rect.right - rect.left;
		int wHeight = rect.bottom - rect.top;

		int leftList = 12;
		int topList = 12;
		int widthList = wWidth - 112;
		int heightList = wHeight - 76;

		::MoveWindow(GetDlgItem(hWnd_, IDC_LIST_FILE),
			leftList, topList, widthList, heightList, TRUE);

		::SetWindowPos(GetDlgItem(hWnd_, IDC_BUTTON_ADD), NULL,
			leftList + widthList + 8,
			topList, 0, 0, SWP_NOSIZE);

		::SetWindowPos(GetDlgItem(hWnd_, IDC_BUTTON_DELETE), NULL,
			leftList + widthList + 8, topList + 32,
			0, 0, SWP_NOSIZE);

		::SetWindowPos(GetDlgItem(hWnd_, IDC_BUTTON_DECOMPILE), NULL,
			wWidth - 148, wHeight - 54,
			0, 0, SWP_NOSIZE);

		wndStatus_.SetBounds(wParam, lParam);

		break;
	}
	}
	return _CallPreviousWindowProcedure(hWnd, uMsg, wParam, lParam);
}
BOOL MainWindow::_DropFiles(WPARAM wParam, LPARAM lParam)
{
	auto const drop = std::bit_cast<HDROP>(wParam);
	auto const count = DragQueryFileW(drop, 0xffffffffu, nullptr, 0);
	for (UINT index = 0; index < count; ++index) {
		auto const size = DragQueryFileW(drop, index, nullptr, 0);
		if (!size || size == 0xffffffffu) continue;
		std::wstring path(size + 1, L'\0');
		if (DragQueryFileW(drop, index, path.data(), size + 1) != size) continue;
		path.resize(size);
		_AddFile(PathProperty::GetFileDirectory(path), path);
	}
	DragFinish(drop);

	buttonDecompile_.SetWindowEnable(listFile_.size() > 0);

	return FALSE;
}
void MainWindow::_AddFileFromDialog()
{
	const int maxFileCount = 64;
	std::vector<wchar_t> selection(MAX_PATH * maxFileCount + 1);
	OPENFILENAME ofn{};
	ofn.lStructSize = sizeof(OPENFILENAME);
	ofn.hwndOwner = hWnd_;
	ofn.nMaxFile = MAX_PATH * maxFileCount;
	ofn.lpstrFile = selection.data();
	ofn.lpstrTitle = L"ファイルの追加";
	ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_HIDEREADONLY;
	if (!GetOpenFileName(&ofn))
		return;

	// The extra zero after nMaxFile also terminates a full single selection.
	auto const root = std::wstring(selection.data());
	auto const* next = selection.data() + root.size() + 1;
	if (root.empty()) return;
	if (*next == L'\0') {
		_AddFile(PathProperty::GetFileDirectory(root), root);
	} else {
		auto const* const limit = selection.data() + selection.size();
		while (next < limit && *next) {
			std::wstring_view const name(next);
			auto const path = (root + L"\\").append(name);
			_AddFile(PathProperty::GetFileDirectory(path), path);
			next += name.size() + 1;
		}
	}

	buttonDecompile_.SetWindowEnable(listFile_.size() > 0);
}
void MainWindow::_AddFile(std::wstring dirBase, std::wstring path)
{
	dirBase = PathProperty::ReplaceYenToSlash(dirBase);
	path = PathProperty::ReplaceYenToSlash(path);

	File filePath(path);
	if (filePath.IsDirectory()) {
		path += L"/";
		WIN32_FIND_DATA data{};
		std::wstring findDir = path + L"*.*";
		auto const search = FindFirstFile(findDir.c_str(), &data);
		if (search == INVALID_HANDLE_VALUE) return;
		do {
			std::wstring_view const name(data.cFileName);
			if (name == L"." || name == L".." || (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
			_AddFile(dirBase, path + data.cFileName);
		} while (FindNextFile(search, &data));
		FindClose(search);
	} else {
		if (!_IsValidFilePath(dirBase, path))
			return;

		std::wstring filename = PathProperty::GetFileName(path);
		std::wstring dir = _CreateRelativeDirectory(dirBase, path);

		int row = wndListFile_.GetRowCount();
		wndListFile_.SetText(row, COL_FILENAME, filename);
		wndListFile_.SetText(row, COL_DIRECTORY, dir);
		wndListFile_.SetText(row, COL_FULLPATH, path);

		std::wstring key = dir + filename;
		listFile_.insert(key);
	}
}
void MainWindow::_RemoveFile()
{
	HWND hList = wndListFile_.GetWindowHandle();
	int item = -1;
	while ((item = ListView_GetNextItem(hList, item, LVNI_SELECTED)) != -1) {
		std::wstring name = wndListFile_.GetText(item, COL_FILENAME);
		std::wstring dir = wndListFile_.GetText(item, COL_DIRECTORY);

		wndListFile_.DeleteRow(item);

		std::wstring key = dir + name;
		listFile_.erase(key);
		item = -1;
	}

	buttonDecompile_.SetWindowEnable(listFile_.size() > 0);
}
bool MainWindow::_IsValidFilePath(std::wstring dirBase, std::wstring path)
{
	if (path.size() == 0)
		return false;
	bool res = true;

	File file(path);
	if (file.IsDirectory())
		return true;

	std::wstring key = _CreateKey(dirBase, path);
	res &= listFile_.find(key) == listFile_.end();
	if (!res)
		Logger::WriteError(StringUtility::Format(L"Duplicate file [%s]", PathProperty::ReduceModuleDirectory(key).c_str()));
	return res;
}
std::wstring MainWindow::_CreateKey(std::wstring dirBase, std::wstring path)
{
	std::wstring name = PathProperty::GetFileName(path);
	std::wstring dir = _CreateRelativeDirectory(dirBase, path);
	std::wstring key = dir + name;
	return key;
}
std::wstring MainWindow::_CreateRelativeDirectory(std::wstring dirBase, std::wstring path)
{
	std::wstring dirFull = PathProperty::GetFileDirectory(path);
	return dirFull.starts_with(dirBase) ? dirFull.substr(dirBase.size()) : dirFull;
}
void MainWindow::_StartArchive()
{
	std::wstring path;
	path.resize(MAX_PATH * 4);
	OPENFILENAME ofn{};
	ofn.lStructSize = sizeof(OPENFILENAME);
	ofn.hwndOwner = hWnd_;
	ofn.nMaxFile = static_cast<DWORD>(path.size());
	ofn.lpstrFile = path.data();
	ofn.Flags = OFN_EXPLORER | OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT;
	ofn.nFilterIndex = 2;
	ofn.lpstrDefExt = L".dat";
	ofn.lpstrFilter = L"全てのファイル (*.*)\0*.*\0datファイル[*dat]\0*.dat\0";
	ofn.lpstrTitle = L"アーカイブファイルの作成";
	if (GetSaveFileName(&ofn)) {
		EnableWindow(GetDlgItem(hWnd_, IDC_BUTTON_ADD), FALSE);
		EnableWindow(GetDlgItem(hWnd_, IDC_BUTTON_DELETE), FALSE);
		EnableWindow(GetDlgItem(hWnd_, IDC_BUTTON_DECOMPILE), FALSE);
		wndListFile_.SetWindowEnable(false);

		HMENU hMenu = GetMenu(hWnd_);
		HMENU hSubMenu = GetSubMenu(hMenu, 0);
		EnableMenuItem(hSubMenu, ID_MENUITEM_ADD, MF_GRAYED);

		pathArchive_.assign(path.c_str());
		Start();
	}
}

void MainWindow::_Run()
{
	//アーカイブ実行
	_Archive();

	EnableWindow(GetDlgItem(hWnd_, IDC_EDIT_OPTION), TRUE);
	EnableWindow(GetDlgItem(hWnd_, IDC_BUTTON_ADD), TRUE);
	EnableWindow(GetDlgItem(hWnd_, IDC_BUTTON_DELETE), TRUE);
	EnableWindow(GetDlgItem(hWnd_, IDC_BUTTON_DECOMPILE), TRUE);
	wndListFile_.SetWindowEnable(true);

	HMENU hMenu = GetMenu(hWnd_);
	HMENU hSubMenu = GetSubMenu(hMenu, 0);
	EnableMenuItem(hSubMenu, ID_MENUITEM_ADD, MF_ENABLED);
}
void MainWindow::_Archive()
{
	std::set<std::wstring> listUnArchiveExt;
	listUnArchiveExt.insert(L".jpg");
	listUnArchiveExt.insert(L".png");
	listUnArchiveExt.insert(L".wav");
	listUnArchiveExt.insert(L".ogg");
	listUnArchiveExt.insert(L".mp3");

	gstd::FileArchiver writer;
	int countRow = wndListFile_.GetRowCount();
	for (int iRow = 0; iRow < countRow && GetStatus() == RUN; iRow++) {
		std::wstring path = wndListFile_.GetText(iRow, COL_FULLPATH);
		std::wstring name = wndListFile_.GetText(iRow, COL_FILENAME);
		std::wstring dir = wndListFile_.GetText(iRow, COL_DIRECTORY);
		std::wstring ext = PathProperty::GetFileExtension(path);

		gstd::ref_count_ptr<gstd::ArchiveFileEntry> entry = new gstd::ArchiveFileEntry;
		entry->SetName(path);
		entry->SetDirectory(dir);
		if (listUnArchiveExt.find(ext) == listUnArchiveExt.end())
			entry->SetCompressType(gstd::ArchiveFileEntry::CT_COMPRESS);
		writer.AddEntry(entry);
	}

	try {
		writer.CreateArchiveFile(pathArchive_);

		std::wstring log = StringUtility::Format(L"Archive created. [%s]", PathProperty::ReduceModuleDirectory(pathArchive_).c_str());
		Logger::WriteTop(log);
		MessageBox(hWnd_, log.c_str(), L"success", MB_OK);
	} catch (gstd::wexception e) {
		std::wstring log = StringUtility::Format(L"Failed to create archive [%s]", e.what());
		Logger::WriteError(log);
		MessageBox(hWnd_, log.c_str(), L"error", MB_OK);
	}
}
