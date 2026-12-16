#include "DnhCommon.hpp"
#include "DnhGcLibImpl.hpp"

//Note: watch this file, this one contains information on script interpretation

/**********************************************************
//ScriptInformation
**********************************************************/
const std::wstring ScriptInformation::DEFAULT = L"DEFAULT";

ref_count_ptr<ScriptInformation> ScriptInformation::CreateScriptInformation(std::wstring pathScript, bool bNeedHeader)
{
	ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(pathScript);
	if (reader == NULL || !reader->Open()) {
		Logger::WriteTop(ErrorUtility::GetFileNotFoundErrorMessage(pathScript));
		return NULL;
	}

	std::string source = "";
	int size = reader->GetFileSize();
	source.resize(size);
	reader->Read(&source[0], size);

	ref_count_ptr<ScriptInformation> res = CreateScriptInformation(pathScript, L"", source, bNeedHeader);
	return res;
}
ref_count_ptr<ScriptInformation> ScriptInformation::CreateScriptInformation(std::wstring pathScript, std::wstring pathArchive, std::string source, bool bNeedHeader)
{
	ref_count_ptr<ScriptInformation> res = NULL;

	Scanner scanner(source);
	int encoding = scanner.GetEncoding();
	try {
		bool bScript = false;
		int type = TYPE_SINGLE;
		if (!bNeedHeader) {
			type = TYPE_UNKNOWN;
			bScript = true;
		}
		std::wstring idScript = L"";
		std::wstring title = L"";
		std::wstring text = L"";
		std::wstring pathImage = L"";
		std::wstring pathSystem = DEFAULT;
		std::wstring pathBackground = DEFAULT;
		std::wstring pathBGM = DEFAULT;
		std::vector<std::wstring> listPlayer;
		std::wstring replayName = L"";

		while (scanner.HasNext()) {
			Token& tok = scanner.Next();
			if (tok.GetType() == Token::TK_EOF) { //Eofの識別子が来たらファイルの調査終了
				break;
			} else if (tok.GetType() == Token::TK_SHARP) {
				tok = scanner.Next();
				std::wstring element = tok.GetElement();
				bool bShiftJisDanmakufu = false;
				if (encoding == Encoding::SHIFT_JIS) {
					int start = tok.GetStartPointer();
					int end = tok.GetEndPointer();
					bShiftJisDanmakufu = scanner.CompareMemory(start, end, "東方弾幕風");
				}

				if (element == L"東方弾幕風" || element == L"TouhouDanmakufu" || bShiftJisDanmakufu) {
					bScript = true;
					if (scanner.Next().GetType() != Token::TK_OPENB)
						continue;
					tok = scanner.Next();
					std::wstring strType = tok.GetElement();
					if (scanner.Next().GetType() != Token::TK_CLOSEB)
						throw gstd::wexception();

					if (strType == L"Single")
						type = TYPE_SINGLE;
					else if (strType == L"Plural")
						type = TYPE_PLURAL;
					else if (strType == L"Stage")
						type = TYPE_STAGE;
					else if (strType == L"Package")
						type = TYPE_PACKAGE;
					else if (strType == L"Player")
						type = TYPE_PLAYER;
					else if (!bNeedHeader)
						throw gstd::wexception();
				} else if (element == L"ID") {
					idScript = _GetString(scanner);
				} else if (element == L"Title") {
					title = _GetString(scanner);
				} else if (element == L"Text") {
					text = _GetString(scanner);
				} else if (element == L"Image") {
					pathImage = _GetString(scanner);
				} else if (element == L"System") {
					pathSystem = _GetString(scanner);
				} else if (element == L"Background") {
					pathBackground = _GetString(scanner);
				} else if (element == L"BGM") {
					pathBGM = _GetString(scanner);
				} else if (element == L"Player") {
					listPlayer = _GetStringList(scanner);
				} else if (element == L"ReplayName") {
					replayName = _GetString(scanner);
				}
			}
		}

		if (bScript) {
			//IDがなかった場合はしょうがないのでファイル名にする。
			if (idScript.size() == 0)
				idScript = PathProperty::GetFileNameWithoutExtension(pathScript);

			if (replayName.size() == 0) {
				replayName = idScript;
				if (replayName.size() > 8)
					replayName = replayName.substr(0, 8);
			}

			if (pathImage.size() > 2) {
				if (pathImage[0] == L'.' && (pathImage[1] == L'/' || pathImage[1] == L'\\')) {
					pathImage = pathImage.substr(2);
					pathImage = PathProperty::GetFileDirectory(pathScript) + pathImage;
				}
			}

			res = new ScriptInformation();
			res->SetScriptPath(pathScript);
			res->SetArchivePath(pathArchive);
			res->SetType(type);

			res->SetID(idScript);
			res->SetTitle(title);
			res->SetText(text);
			res->SetImagePath(pathImage);
			res->SetSystemPath(pathSystem);
			res->SetBackgroundPath(pathBackground);
			res->SetBgmPath(pathBGM);
			res->SetPlayerList(listPlayer);
			res->SetReplayName(replayName);
		}
	} catch (...) {
		res = NULL;
	}

	return res;
}
bool ScriptInformation::IsExcludeExtention(std::wstring ext)
{
	bool res = false;
	if (ext == L".dat" || ext == L".mid" || ext == L".wav" || ext == L".mp3" || ext == L".ogg" || ext == L".bmp" || ext == L".png" || ext == L"jpg" || ext == L".mqo" || ext == L".elem") {
		res = true;
	}
	return res;
}
std::wstring ScriptInformation::_GetString(Scanner& scanner)
{
	std::wstring res = DEFAULT;
	scanner.CheckType(scanner.Next(), Token::TK_OPENB);
	Token& tok = scanner.Next();
	if (tok.GetType() == Token::TK_STRING) {
		res = tok.GetString();
	}
	scanner.CheckType(scanner.Next(), Token::TK_CLOSEB);
	return res;
}
std::vector<std::wstring> ScriptInformation::_GetStringList(Scanner& scanner)
{
	std::vector<std::wstring> res;
	scanner.CheckType(scanner.Next(), Token::TK_OPENB);
	while (true) {
		Token& tok = scanner.Next();
		int type = tok.GetType();
		if (type == Token::TK_CLOSEB)
			break;
		else if (type == Token::TK_STRING) {
			std::wstring wstr = tok.GetString();
			res.push_back(wstr);
		}
	}
	return res;
}
std::vector<ref_count_ptr<ScriptInformation>> ScriptInformation::CreatePlayerScriptInformationList()
{
	std::vector<ref_count_ptr<ScriptInformation>> res;
	std::vector<std::wstring> listPlayerPath = GetPlayerList();
	std::wstring dirInfo = PathProperty::GetFileDirectory(GetScriptPath());
	for (int iPath = 0; iPath < listPlayerPath.size(); iPath++) {
		std::wstring pathPlayer = listPlayerPath[iPath];
		std::wstring path = EPathProperty::ExtendRelativeToFull(dirInfo, pathPlayer);

		ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
		if (reader == NULL || !reader->Open()) {
			Logger::WriteTop(ErrorUtility::GetFileNotFoundErrorMessage(path));
			continue;
		}

		std::string source = "";
		int size = reader->GetFileSize();
		source.resize(size);
		reader->Read(&source[0], size);

		ref_count_ptr<ScriptInformation> info = ScriptInformation::CreateScriptInformation(path, L"", source);
		if (info != NULL && info->GetType() == ScriptInformation::TYPE_PLAYER) {
			res.push_back(info);
		}
	}
	return res;
}
std::vector<ref_count_ptr<ScriptInformation>> ScriptInformation::CreateScriptInformationList(std::wstring path, bool bNeedHeader)
{
	std::vector<ref_count_ptr<ScriptInformation>> res;
	File file(path);
	if (!file.Open())
		return res;
	if (file.GetSize() < HEADER_ARCHIVEFILE.size())
		return res;

	std::string header;
	header.resize(HEADER_ARCHIVEFILE.size());
	file.Read(&header[0], header.size());
	if (header == HEADER_ARCHIVEFILE) {
		file.Close();

		ArchiveFile archive(path);
		if (!archive.Open())
			return res;

		std::multimap<std::wstring, ref_count_ptr<ArchiveFileEntry>> mapEntry = archive.GetEntryMap();
		std::multimap<std::wstring, ref_count_ptr<ArchiveFileEntry>>::iterator itr = mapEntry.begin();
		for (; itr != mapEntry.end(); itr++) {
			//明らかに関係なさそうな拡張子は除外
			ref_count_ptr<ArchiveFileEntry> entry = itr->second;
			std::wstring dir = PathProperty::GetFileDirectory(path);
			std::wstring tPath = dir + entry->GetDirectory() + entry->GetName();

			std::wstring ext = PathProperty::GetFileExtension(tPath);
			if (ScriptInformation::IsExcludeExtention(ext))
				continue;

			ref_count_ptr<gstd::ByteBuffer> buffer = ArchiveFile::CreateEntryBuffer(entry);
			std::string source = "";
			int size = buffer->GetSize();
			source.resize(size);
			buffer->Read(&source[0], size);

			ref_count_ptr<ScriptInformation> info = CreateScriptInformation(tPath, path, source, bNeedHeader);
			if (info != NULL)
				res.push_back(info);
		}
	} else {

		//明らかに関係なさそうな拡張子は除外
		std::wstring ext = PathProperty::GetFileExtension(path);
		if (ScriptInformation::IsExcludeExtention(ext))
			return res;

		file.SetFilePointerBegin();
		std::string source = "";
		int size = file.GetSize();
		source.resize(size);
		file.Read(&source[0], size);

		ref_count_ptr<ScriptInformation> info = CreateScriptInformation(path, L"", source, bNeedHeader);
		if (info != NULL)
			res.push_back(info);
	}

	return res;
}
void ScriptInformation::SortPlayerList(std::vector<ref_count_ptr<ScriptInformation>>& players)
{
	std::sort(players.begin(), players.end(), PlayerListSort());
}
std::vector<ref_count_ptr<ScriptInformation>> ScriptInformation::FindPlayerScriptInformationList(std::wstring dir)
{
	std::vector<ref_count_ptr<ScriptInformation>> res;
	WIN32_FIND_DATA data;
	HANDLE hFind;
	std::wstring findDir = dir + L"*.*";
	hFind = FindFirstFile(findDir.c_str(), &data);
	do {
		std::wstring name = data.cFileName;
		if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (name != L".." && name != L".")) {
			//ディレクトリ
			std::wstring tDir = dir + name;
			tDir += L"\\";

			std::vector<ref_count_ptr<ScriptInformation>> list = FindPlayerScriptInformationList(tDir);
			for (std::vector<ref_count_ptr<ScriptInformation>>::iterator itr = list.begin(); itr != list.end(); itr++) {
				res.push_back(*itr);
			}
			continue;
		}
		if (wcscmp(data.cFileName, L"..") == 0 || wcscmp(data.cFileName, L".") == 0)
			continue;

		//ファイル
		std::wstring path = dir + name;

		//スクリプト解析
		std::vector<ref_count_ptr<ScriptInformation>> listInfo = CreateScriptInformationList(path, true);
		for (int iInfo = 0; iInfo < listInfo.size(); iInfo++) {
			ref_count_ptr<ScriptInformation> info = listInfo[iInfo];
			if (info != NULL && info->GetType() == ScriptInformation::TYPE_PLAYER) {
				res.push_back(info);
			}
		}

	} while (FindNextFile(hFind, &data));
	FindClose(hFind);

	return res;
}

/**********************************************************
//ErrorDialog
**********************************************************/
HWND ErrorDialog::hWndParentStatic_ = NULL;
ErrorDialog::ErrorDialog(HWND hParent)
{
	hParent_ = hParent;
}
LRESULT ErrorDialog::_WindowProcedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg) {
	case WM_DESTROY: {
		_FinishMessageLoop();
		break;
	}
	case WM_CLOSE:
		DestroyWindow(hWnd_);
		break;
	case WM_KEYDOWN:
		if (wParam == VK_RETURN) {
			DestroyWindow(hWnd_);
		}
		break;
	case WM_COMMAND: {
		int param = wParam & 0xffff;
		if (param == button_.GetWindowId()) {
			DestroyWindow(hWnd_);
		}

		break;
	}
	case WM_SIZE: {
		RECT rect;
		::GetClientRect(hWnd_, &rect);
		int wx = rect.left;
		int wy = rect.top;
		int wWidth = rect.right - rect.left;
		int wHeight = rect.bottom - rect.top;

		RECT rcButton = button_.GetClientRect();
		int widthButton = rcButton.right - rcButton.left;
		int heightButton = rcButton.bottom - rcButton.top;
		button_.SetBounds(wWidth / 2 - widthButton / 2, wHeight - heightButton - 8, widthButton, heightButton);

		edit_.SetBounds(wx + 8, wy + 8, wWidth - 16, wHeight - heightButton - 24);

		break;
	}
	}
	return _CallPreviousWindowProcedure(hWnd, uMsg, wParam, lParam);
}
bool ErrorDialog::ShowModal(std::wstring msg)
{
	HINSTANCE hInst = ::GetModuleHandle(NULL);
	std::wstring wName = L"ErrorWindow";

	WNDCLASSEX wcex;
	ZeroMemory(&wcex, sizeof(wcex));
	wcex.cbSize = sizeof(WNDCLASSEX);
	wcex.lpfnWndProc = (WNDPROC)WindowBase::_StaticWindowProcedure;
	wcex.hInstance = hInst;
	wcex.hIcon = NULL;
	wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
	wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW);
	wcex.lpszMenuName = NULL;
	wcex.lpszClassName = wName.c_str();
	wcex.hIconSm = NULL;
	RegisterClassEx(&wcex);

	hWnd_ = ::CreateWindow(wcex.lpszClassName,
		wName.c_str(),
		WS_OVERLAPPEDWINDOW,
		0, 0, 480, 320, hParent_, (HMENU)NULL, hInst, NULL);
	::ShowWindow(hWnd_, SW_HIDE);
	this->Attach(hWnd_);

	gstd::WEditBox::Style styleEdit;
	styleEdit.SetStyle(WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOHSCROLL | ES_AUTOVSCROLL | WS_HSCROLL | WS_VSCROLL);
	styleEdit.SetStyleEx(WS_EX_CLIENTEDGE);
	edit_.Create(hWnd_, styleEdit);
	edit_.SetText(msg);

	button_.Create(hWnd_);
	button_.SetText(L"OK");
	button_.SetBounds(0, 0, 88, 20);

	MoveWindowCenter();
	SetWindowVisible(true);
	_RunMessageLoop();
	return true;
}
