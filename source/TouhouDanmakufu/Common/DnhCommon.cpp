#include "DnhCommon.hpp"
import std;
#include "DnhGcLibImpl.hpp"
import dnc.engine.unicode;
import dnc.engine.platform;

//Note: watch this file, this one contains information on script interpretation

/**********************************************************
//ScriptInformation
**********************************************************/
const std::wstring ScriptInformation::DEFAULT = L"DEFAULT";

ref_count_ptr<ScriptInformation> ScriptInformation::CreateScriptInformation(std::wstring pathScript, bool bNeedHeader, std::wstring* error)
{
	ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(pathScript);
	if (reader == NULL || !reader->Open()) {
		Logger::WriteWarn(ErrorUtility::GetFileNotFoundErrorMessage(pathScript));
		return NULL;
	}

	int size = reader->GetFileSize();
	if (size < 0) return {};
	std::string source(size, '\0');
	if (size && reader->Read(source.data(), size) != DWORD(size)) return {};
	return CreateScriptInformation(pathScript, L"", std::move(source), bNeedHeader, error);
}
ref_count_ptr<ScriptInformation> ScriptInformation::CreateScriptInformation(std::wstring pathScript, std::wstring pathArchive, std::string source, bool bNeedHeader, std::wstring* error)
{
	ref_count_ptr<ScriptInformation> res = NULL;

	Scanner scanner(source);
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
			if (element == L"東方弾幕風" || element == L"TouhouDanmakufu") {
				bScript = true;
				if (scanner.Next().GetType() != Token::TK_OPENB)
					continue;
				tok = scanner.Next();
				std::wstring strType = tok.GetElement();
				if (scanner.Next().GetType() != Token::TK_CLOSEB) { scanner.Fail(L"Invalid script header"); break; }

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
				else if (!bNeedHeader) { scanner.Fail(L"Unknown script type"); break; }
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

	if (scanner.HasError()) {
        if (error) *error = ErrorUtility::GetParseErrorMessage(pathScript, scanner.GetCurrentLine(), scanner.GetErrorMessage());
        return {};
    }
    if (bScript) {
		//IDがなかった場合はしょうがないのでファイル名にする。
		if (idScript.size() == 0)
			idScript = PathProperty::GetFileNameWithoutExtension(pathScript);

		if (replayName.size() == 0) {
			replayName = engine::text::truncate_points(idScript, 8);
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

	return res;
}
bool ScriptInformation::IsExcludeExtention(std::wstring ext)
{
	return ext == L".dat" || ext == L".mid" || ext == L".wav" || ext == L".mp3" || ext == L".ogg" || ext == L".bmp" || ext == L".png" || ext == L"jpg" || ext == L".mqo" || ext == L".elem";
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
	while (!scanner.HasError()) {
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
			Logger::WriteWarn(ErrorUtility::GetFileNotFoundErrorMessage(path));
			continue;
		}

		std::string source = "";
		int size = reader->GetFileSize();
		source.resize(size);
		if (size) reader->Read(source.data(), size);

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
			if (buffer == NULL) continue;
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
bool ErrorDialog::ShowModal(std::wstring msg)
{
	if (headless) return false;
	auto const text = engine::text::to_utf8(msg).value_or("Unknown error");
	auto const log = PathProperty::GetModuleDirectory() + PathProperty::GetModuleName() + L".log";
	auto const path = GetFileAttributesW(log.c_str()) == INVALID_FILE_ATTRIBUTES
		? std::string{} : engine::text::to_utf8(log).value_or("");
	std::string_view body(text);
	auto take_line = [&] {
		auto line = body.substr(0, body.find_first_of("\r\n"));
		body.remove_prefix(line.size());
		while (!body.empty() && (body.front() == '\r' || body.front() == '\n')) body.remove_prefix(1);
		return line;
	};
	auto const first = take_line();
	bool const split = !body.empty() && first.size() <= 120;
	auto const summary = split ? take_line() : first;
	return engine::platform::show_error_dialog({
		.heading = split ? first : "Application error", .summary = summary, .details = body,
		.log_path = path, .owner_hwnd = owner_
	}) == engine::platform::DialogAction::closed;
}
