#include "DnhReplay.hpp"
#include "DnhGcLibImpl.hpp"
#include <cmath>
#include <span>

namespace {
// Each level has its own exact boundary. Never let a nested size consume a sibling.
struct ReplayReader {
	std::span<char> rest;

	template<class T> bool take(T& out)
	{
		if (rest.size() < sizeof(T)) return false;
		memcpy(&out, rest.data(), sizeof(T));
		rest = rest.subspan(sizeof(T));
		return true;
	}
	bool block(std::span<char>& out)
	{
		int size;
		if (!take(size) || size < 0 || size > rest.size()) return false;
		out = rest.first(size);
		rest = rest.subspan(size);
		return true;
	}
	bool unpack(RecordBuffer& rec)
	{
		int count;
		if (!take(count) || count < 0 || count > rest.size() / 9) return false;
		rec.Clear();
		for (int i = 0; i < count; ++i) {
			char type;
			std::span<char> name, bytes;
			if (!take(type) || !block(name) || !block(bytes)) return false;
			std::string key(name.data(), name.size());
			if (rec.IsExists(key) || (type == RecordEntry::TYPE_STRING_W && bytes.size() % sizeof(wchar_t))) return false;
			rec.SetRecord(type, key, bytes.data(), static_cast<DWORD>(bytes.size()));
		}
		return rest.empty();
	}
};

bool nested(RecordBuffer& parent, std::string const& key, RecordBuffer& child)
{
	if (parent.GetEntryType(key) != RecordEntry::TYPE_RECORD) return false;
	auto& bytes = parent.GetEntry(key)->GetBufferRef();
	return ReplayReader{{bytes.GetPointer(), static_cast<size_t>(bytes.GetSize())}}.unpack(child);
}

bool strings(RecordBuffer& rec, std::initializer_list<char const*> keys)
{
	for (auto key : keys) {
		auto type = rec.GetEntryType(key);
		if (type != RecordEntry::TYPE_STRING_A && type != RecordEntry::TYPE_STRING_W) return false;
		if (type == RecordEntry::TYPE_STRING_W && rec.GetEntrySize(key) % sizeof(wchar_t)) return false;
	}
	return true;
}

bool field(RecordBuffer& rec, char const* key, int size, int type = RecordEntry::TYPE_UNKNOWN)
{
	return rec.GetEntryType(key) == type && rec.GetEntrySize(key) == size;
}

template<class T>
bool readList(RecordBuffer& rec, char const* countKey, char const* dataKey, std::vector<T>& out)
{
	if (!field(rec, countKey, sizeof(int), RecordEntry::TYPE_INTEGER)) return false;
	int count = rec.GetRecordAsInteger(countKey);
	int size = rec.GetEntrySize(dataKey);
	if (count < 0 || size % sizeof(T) || count != size / sizeof(T) || !field(rec, dataKey, size)) return false;
	out.resize(count);
	return !count || rec.GetRecord(dataKey, out.data(), size);
}

bool loadReplay(std::wstring const& path, RecordBuffer& rec)
{
	File file(path);
	LARGE_INTEGER size{};
	if (!file.Open() || !GetFileSizeEx(file.GetHandle(), &size) || size.QuadPart < 10 || size.QuadPart > INT_MAX) return false;
	char header[6];
	if (file.Read(header, sizeof(header)) != sizeof(header) || memcmp(header, "REPLAY", 6)) return false;
	std::vector<char> bytes(size.QuadPart - 6);
	return file.Read(bytes.data(), static_cast<DWORD>(bytes.size())) == bytes.size() && ReplayReader{bytes}.unpack(rec);
}

bool saveReplay(std::wstring const& path, RecordBuffer& rec)
{
	ByteBuffer bytes;
	char header[] = "REPLAY";
	bytes.Write(header, 6);
	rec.Write(bytes);
	auto temp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L"." +
		std::to_wstring(GetCurrentThreadId()) + L"." + std::to_wstring(GetTickCount64()) + L".tmp";
	auto file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return false;
	DWORD written = 0;
	auto size = static_cast<DWORD>(bytes.GetSize());
	bool complete = WriteFile(file, bytes.GetPointer(), size, &written, nullptr) && written == size && FlushFileBuffers(file);
	// A snapshot can have conflicting name/name_size fields. Do not replace a
	// valid recording unless the file can also be decoded as a whole.
	if (CloseHandle(file) && complete && ReplayInformation::CreateFromFile(temp) != NULL
		&& MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		return true;
	DeleteFileW(temp.c_str());
	return false;
}
} // namespace

/**********************************************************
//ReplayInformation
**********************************************************/
ReplayInformation::ReplayInformation()
{
	userData_ = new ScriptCommonData();
}
ReplayInformation::~ReplayInformation()
{
}
std::vector<int> ReplayInformation::GetStageIndexList()
{
	std::vector<int> res;

	std::map<int, ref_count_ptr<StageData>>::iterator itr = mapStageData_.begin();
	for (; itr != mapStageData_.end(); itr++) {
		int stage = itr->first;
		res.push_back(stage);
	}

	std::sort(res.begin(), res.end());
	return res;
}
std::wstring ReplayInformation::GetDateAsString()
{
	std::wstring res = StringUtility::Format(
		L"%04d/%02d/%02d %02d:%02d",
		date_.wYear, date_.wMonth, date_.wDay,
		date_.wHour, date_.wMinute);

	return res;
}
void ReplayInformation::SetUserData(std::string key, gstd::value val)
{
	userData_->SetValue(key, val);
}
gstd::value ReplayInformation::GetUserData(std::string key)
{
	gstd::value res = userData_->GetValue(key);
	return res;
}
bool ReplayInformation::IsUserDataExists(std::string key)
{
	bool res = userData_->IsExists(key);
	return res;
}

bool ReplayInformation::SaveToFile(std::wstring scriptPath, int index)
{
	if (index <= 0) return false;
	std::wstring dir = EPathProperty::GetReplaySaveDirectory(scriptPath);
	std::wstring scriptName = PathProperty::GetFileNameWithoutExtension(scriptPath);
	std::wstring path = dir + scriptName + StringUtility::Format(L"_replay%02d.dat", index);

	//フォルダ作成
	File fDir(dir);
	fDir.CreateDirectory();

	RecordBuffer rec;
	rec.SetRecordAsInteger("version", 1);
	rec.SetRecordAsStringW("playerScriptID", playerScriptID_);
	rec.SetRecordAsStringW("playerScriptFileName", playerScriptFileName_);
	rec.SetRecordAsStringW("playerScriptReplayName", playerScriptReplayName_);

	rec.SetRecordAsStringW("comment", comment_);
	rec.SetRecordAsStringW("userName", userName_);
	rec.SetRecord("totalScore", totalScore_);
	rec.SetRecordAsDouble("fpsAvarage", fpsAvarage_);
	rec.SetRecord("date", date_);

	RecordBuffer recUserData;
	try {
		userData_->WriteRecord(recUserData);
	} catch (gstd::wexception const&) {
		return false;
	}
	rec.SetRecordAsRecordBuffer("userData", recUserData);

	std::vector<int> listStage = GetStageIndexList();
	rec.SetRecordAsInteger("stageCount", listStage.size());
	rec.SetRecord("stageIndexList", listStage.data(), sizeof(int) * listStage.size());
	for (int iStage = 0; iStage < listStage.size(); iStage++) {
		int stage = listStage[iStage];
		std::string key = StringUtility::Format("stage%d", stage);

		ref_count_ptr<StageData> data = mapStageData_[stage];
		if (data == NULL || data->GetReplayKeyRecord() == NULL) return false;
		if (!KeyReplayManager::ValidateRecord(*data->GetReplayKeyRecord())) return false;
		gstd::RecordBuffer recStage;
		data->WriteRecord(recStage);
		rec.SetRecordAsRecordBuffer(key, recStage);
	}

	return saveReplay(path, rec);
}
ref_count_ptr<ReplayInformation> ReplayInformation::CreateFromFile(std::wstring scriptPath, std::wstring fileName)
{
	std::wstring dir = EPathProperty::GetReplaySaveDirectory(scriptPath);
	// std::string scriptName = PathProperty::GetFileNameWithoutExtension(scriptPath);
	// std::string path = dir + scriptName + StringUtility::Format("_replay%02d.dat", index);
	std::wstring path = dir + fileName;

	ref_count_ptr<ReplayInformation> res = CreateFromFile(path);
	return res;
}
ref_count_ptr<ReplayInformation> ReplayInformation::CreateFromFile(std::wstring path)
{
	RecordBuffer rec;
	if (!loadReplay(path, rec) || !field(rec, "version", 4, RecordEntry::TYPE_INTEGER)
		|| !field(rec, "totalScore", sizeof(_int64)) || !field(rec, "date", sizeof(SYSTEMTIME))
		|| !field(rec, "fpsAvarage", sizeof(double), RecordEntry::TYPE_DOUBLE)
		|| !strings(rec, {"playerScriptID", "playerScriptFileName", "playerScriptReplayName", "comment", "userName"}))
		return NULL;

	int version = rec.GetRecordAsInteger("version");
	if (version != 1)
		return NULL;

	ref_count_ptr<ReplayInformation> res = new ReplayInformation();
	res->path_ = path;
	res->playerScriptID_ = rec.GetRecordAsStringW("playerScriptID");
	res->playerScriptFileName_ = rec.GetRecordAsStringW("playerScriptFileName");
	res->playerScriptReplayName_ = rec.GetRecordAsStringW("playerScriptReplayName");

	res->comment_ = rec.GetRecordAsStringW("comment");
	res->userName_ = rec.GetRecordAsStringW("userName");
	rec.GetRecord("totalScore", res->totalScore_);
	res->fpsAvarage_ = rec.GetRecordAsDouble("fpsAvarage");
	rec.GetRecord("date", res->date_);

	res->userData_->Clear();
	if (rec.IsExists("userData")) {
		RecordBuffer recUserData;
		if (!nested(rec, "userData", recUserData) || !res->userData_->ReadRecord(recUserData, true)) return NULL;
	}

	std::vector<int> listStage;
	if (!readList(rec, "stageCount", "stageIndexList", listStage) || listStage.size() > rec.GetEntryCount()) return NULL;
	for (int iStage = 0; iStage < listStage.size(); iStage++) {
		int stage = listStage[iStage];
		std::string key = StringUtility::Format("stage%d", stage);
		ref_count_ptr<StageData> data = new StageData();
		gstd::RecordBuffer recStage;
		if (res->mapStageData_.contains(stage) || !nested(rec, key, recStage) || !data->ReadRecord(recStage)) return NULL;
		res->mapStageData_[stage] = data;
	}

	return res;
}

//ReplayInformation::StageData
double ReplayInformation::StageData::GetFramePerSecondAvarage()
{
	double res = 0;
	for (int iFrame = 0; iFrame < listFramePerSecond_.size(); iFrame++) {
		res += listFramePerSecond_[iFrame];
	}

	if (listFramePerSecond_.size() > 0)
		res /= listFramePerSecond_.size();
	return res;
}
std::set<std::string> ReplayInformation::StageData::GetCommonDataAreaList()
{
	std::set<std::string> res;
	std::map<std::string, ref_count_ptr<RecordBuffer>>::iterator itrCommonData;
	for (itrCommonData = mapCommonData_.begin(); itrCommonData != mapCommonData_.end(); itrCommonData++) {
		std::string key = itrCommonData->first;
		res.insert(key);
	}
	return res;
}
ref_count_ptr<ScriptCommonData> ReplayInformation::StageData::GetCommonData(std::string area)
{
	ref_count_ptr<ScriptCommonData> res = new ScriptCommonData();
	if (mapCommonData_.find(area) != mapCommonData_.end()) {
		ref_count_ptr<RecordBuffer> record = mapCommonData_[area];
		res->ReadRecord(*record, true);
	}
	return res;
}
void ReplayInformation::StageData::SetCommonData(std::string area, ref_count_ptr<ScriptCommonData> commonData)
{
	ref_count_ptr<RecordBuffer> record = new RecordBuffer();
	if (commonData != NULL)
		commonData->WriteRecord(*record);
	mapCommonData_[area] = record;
}

bool ReplayInformation::StageData::ReadRecord(gstd::RecordBuffer& record)
{
	if (!strings(record, {"mainScriptID", "mainScriptName", "mainScriptRelativePath",
		"playerScriptID", "playerScriptFileName", "playerScriptReplayName"})) return false;
	for (auto key : {"scoreStart", "scoreLast"})
		if (record.IsExists(key) && !field(record, key, sizeof(_int64))) return false;
	for (auto key : {"graze", "point"})
		if (!field(record, key, sizeof(_int64))) return false;
	for (auto key : {"frameEnd", "randSeed", "playerRebirthFrame"})
		if (!field(record, key, 4, RecordEntry::TYPE_INTEGER)) return false;
	for (auto key : {"playerLife", "playerBombCount", "playerPower"})
		if (!field(record, key, sizeof(double), RecordEntry::TYPE_DOUBLE)) return false;
	mainScriptID_ = record.GetRecordAsStringW("mainScriptID");
	mainScriptName_ = record.GetRecordAsStringW("mainScriptName");
	mainScriptRelativePath_ = record.GetRecordAsStringW("mainScriptRelativePath");
	if (record.IsExists("scoreStart"))
		record.GetRecord("scoreStart", &scoreStart_, sizeof(_int64));
	if (record.IsExists("scoreLast"))
		record.GetRecord("scoreLast", &scoreLast_, sizeof(_int64));
	record.GetRecord("graze", &graze_, sizeof(_int64));
	record.GetRecord("point", &point_, sizeof(_int64));
	frameEnd_ = record.GetRecordAsInteger("frameEnd");
	randSeed_ = record.GetRecordAsInteger("randSeed");
	if (frameEnd_ < 0 || !nested(record, "recordKey", *recordKey_) || !KeyReplayManager::ValidateRecord(*recordKey_)) return false;
	if (!readList(record, "countFramePerSecond", "listFramePerSecond", listFramePerSecond_)) return false;
	for (auto fps : listFramePerSecond_)
		if (!std::isfinite(fps) || fps < 0 || fps >= 2147483648.0f) return false;

	//共通データ
	gstd::RecordBuffer recComMap;
	if (!nested(record, "mapCommonData", recComMap)) return false;
	mapCommonData_.clear();
	std::vector<std::string> listKeyCommonData = recComMap.GetKeyList();
	for (int iCommonData = 0; iCommonData < listKeyCommonData.size(); iCommonData++) {
		std::string key = listKeyCommonData[iCommonData];
		ref_count_ptr<RecordBuffer> recComData = new RecordBuffer();
		ScriptCommonData check;
		if (!nested(recComMap, key, *recComData) || !check.ReadRecord(*recComData, true)) return false;
		mapCommonData_[key] = recComData;
	}

	//自機情報
	playerScriptID_ = record.GetRecordAsStringW("playerScriptID");
	playerScriptFileName_ = record.GetRecordAsStringW("playerScriptFileName");
	playerScriptReplayName_ = record.GetRecordAsStringW("playerScriptReplayName");
	playerLife_ = record.GetRecordAsDouble("playerLife");
	playerBombCount_ = record.GetRecordAsDouble("playerBombCount");
	playerPower_ = record.GetRecordAsDouble("playerPower");
	playerRebirthFrame_ = record.GetRecordAsInteger("playerRebirthFrame");
	return true;
}
void ReplayInformation::StageData::WriteRecord(gstd::RecordBuffer& record)
{
	record.SetRecordAsStringW("mainScriptID", mainScriptID_);
	record.SetRecordAsStringW("mainScriptName", mainScriptName_);
	record.SetRecordAsStringW("mainScriptRelativePath", mainScriptRelativePath_);
	record.SetRecord("scoreStart", &scoreStart_, sizeof(_int64));
	record.SetRecord("scoreLast", &scoreLast_, sizeof(_int64));
	record.SetRecord("graze", &graze_, sizeof(_int64));
	record.SetRecord("point", &point_, sizeof(_int64));
	record.SetRecordAsInteger("frameEnd", frameEnd_);
	record.SetRecordAsInteger("randSeed", randSeed_);
	record.SetRecordAsRecordBuffer("recordKey", *recordKey_);

	int countFramePerSecond = listFramePerSecond_.size();
	record.SetRecordAsInteger("countFramePerSecond", countFramePerSecond);
	record.SetRecord("listFramePerSecond", listFramePerSecond_.data(), sizeof(float) * listFramePerSecond_.size());

	//共通データ
	gstd::RecordBuffer recComMap;
	std::map<std::string, ref_count_ptr<RecordBuffer>>::iterator itrCommonData;
	for (itrCommonData = mapCommonData_.begin(); itrCommonData != mapCommonData_.end(); itrCommonData++) {
		std::string key = itrCommonData->first;
		ref_count_ptr<RecordBuffer> recComData = itrCommonData->second;
		recComMap.SetRecordAsRecordBuffer(key, *recComData);
	}
	record.SetRecordAsRecordBuffer("mapCommonData", recComMap);

	//自機情報
	record.SetRecordAsStringW("playerScriptID", playerScriptID_);
	record.SetRecordAsStringW("playerScriptFileName", playerScriptFileName_);
	record.SetRecordAsStringW("playerScriptReplayName", playerScriptReplayName_);
	record.SetRecordAsDouble("playerLife", playerLife_);
	record.SetRecordAsDouble("playerBombCount", playerBombCount_);
	record.SetRecordAsDouble("playerPower", playerPower_);
	record.SetRecordAsInteger("playerRebirthFrame", playerRebirthFrame_);
}

/**********************************************************
//ReplayInformationManager
**********************************************************/
ReplayInformationManager::ReplayInformationManager()
{
}
ReplayInformationManager::~ReplayInformationManager()
{
}
void ReplayInformationManager::UpdateInformationList(std::wstring pathScript)
{
	mapInfo_.clear();

	std::wstring scriptName = PathProperty::GetFileNameWithoutExtension(pathScript);
	std::wstring fileNameHead = scriptName + L"_replay";
	std::wstring dir = EPathProperty::GetReplaySaveDirectory(pathScript);
	std::vector<std::wstring> listPath = File::GetFilePathList(dir);

	// Prefer the spelling emitted by SaveReplay over a one-digit alias.
	std::vector<std::wstring> users;
	for (auto const& path : listPath) {
		auto name = PathProperty::GetFileName(path);
		if (!name.starts_with(fileNameHead) || name.size() <= fileNameHead.size() + 4 ||
			_wcsicmp(name.c_str() + name.size() - 4, L".dat")) continue;
		auto suffix = name.substr(fileNameHead.size(), name.size() - fileNameHead.size() - 4);
		if (suffix.find_first_not_of(L"0123456789") != std::wstring::npos) {
			users.push_back(path);
			continue;
		}
		if (suffix.size() > 2 && suffix.front() == L'0') continue;
		int index = 0;
		for (auto ch : suffix) {
			int digit = ch - L'0';
			if (index > (INT_MAX - digit) / 10) { index = 0; break; }
			index = index * 10 + digit;
		}
		if (index < ReplayInformation::INDEX_DIGIT_MIN || (suffix.size() == 1 && mapInfo_.contains(index))) continue;
		auto info = ReplayInformation::CreateFromFile(path);
		if (info != NULL) mapInfo_[index] = info;
	}
	// Woo's script API accepts any positive int. Reserve explicit numeric saves
	// before assigning free user slots, including when a script saved to 100.
	int index = ReplayInformation::INDEX_USER;
	for (auto const& path : users) {
		auto info = ReplayInformation::CreateFromFile(path);
		if (info == NULL) continue;
		while (mapInfo_.contains(index)) {
			if (index == INT_MAX) return;
			++index;
		}
		mapInfo_[index] = info;
	}
}
std::vector<int> ReplayInformationManager::GetIndexList()
{
	std::vector<int> res;
	std::map<int, ref_count_ptr<ReplayInformation>>::iterator itr;
	for (itr = mapInfo_.begin(); itr != mapInfo_.end(); itr++) {
		int key = itr->first;
		res.push_back(key);
	}
	return res;
}
ref_count_ptr<ReplayInformation> ReplayInformationManager::GetInformation(int index)
{
	if (mapInfo_.find(index) == mapInfo_.end())
		return NULL;
	return mapInfo_[index];
}
