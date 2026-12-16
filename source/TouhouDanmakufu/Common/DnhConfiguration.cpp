#include "DnhGcLibImpl.hpp"
#include "DnhCommon.hpp"
#include "BackendSettings.hpp"
#include "RecordStorage.hpp"

static_assert(sizeof(int) == 4 && sizeof(bool) == 1);

/**********************************************************
//DnhConfiguration
**********************************************************/
const int DnhConfiguration::VERSION = 1;
DnhConfiguration::DnhConfiguration()
{
	modeScreen_ = DirectGraphics::SCREENMODE_WINDOW;
	sizeWindow_ = WINDOW_SIZE_640x480;
	fpsType_ = FPS_NORMAL;

	//キー登録
	padIndex_ = 0;
	mapKey_[EDirectInput::KEY_LEFT] = new VirtualKey(DIK_LEFT, 0, 0); //キーボード「←」とジョイパッド「←」を登録
	mapKey_[EDirectInput::KEY_RIGHT] = new VirtualKey(DIK_RIGHT, 0, 1); //キーボード「→」とジョイパッド「→」を登録
	mapKey_[EDirectInput::KEY_UP] = new VirtualKey(DIK_UP, 0, 2); //キーボード「↑」とジョイパッド「↑」を登録
	mapKey_[EDirectInput::KEY_DOWN] = new VirtualKey(DIK_DOWN, 0, 3); //キーボード「↓」とジョイパッド「↓」を登録

	mapKey_[EDirectInput::KEY_OK] = new VirtualKey(DIK_Z, 0, 5);
	mapKey_[EDirectInput::KEY_CANCEL] = new VirtualKey(DIK_X, 0, 6);

	mapKey_[EDirectInput::KEY_SHOT] = new VirtualKey(DIK_Z, 0, 5);
	mapKey_[EDirectInput::KEY_BOMB] = new VirtualKey(DIK_X, 0, 6);
	mapKey_[EDirectInput::KEY_SLOWMOVE] = new VirtualKey(DIK_LSHIFT, 0, 7);
	mapKey_[EDirectInput::KEY_USER1] = new VirtualKey(DIK_C, 0, 8);
	mapKey_[EDirectInput::KEY_USER2] = new VirtualKey(DIK_V, 0, 9);

	mapKey_[EDirectInput::KEY_PAUSE] = new VirtualKey(DIK_ESCAPE, 0, 10);

	bLogWindow_ = false;
	bLogFile_ = false;
	bMouseVisible_ = true;

	screenWidth_ = 640;
	screenHeight_ = 480;

	LoadConfigFile();
	_LoadDefintionFile();
}
DnhConfiguration::~DnhConfiguration()
{
}
bool DnhConfiguration::_LoadDefintionFile()
{
	std::wstring path = PathProperty::GetModuleDirectory() + L"th_dnh.def";
	PropertyFile prop;
	if (!prop.Load(path))
		return false;

	pathPackageScript_ = prop.GetString(L"package.script.main", L"");
	if (pathPackageScript_.size() > 0) {
		pathPackageScript_ = PathProperty::GetModuleDirectory() + pathPackageScript_;
	}

	windowTitle_ = prop.GetString(L"window.title", L"");

	screenWidth_ = prop.GetInteger(L"screen.width", 640); // + ::GetSystemMetrics(SM_CXEDGE) + 10
	screenWidth_ = max(screenWidth_, 640); // + ::GetSystemMetrics(SM_CXEDGE) + 10
	screenWidth_ = min(screenWidth_, 1920); // + ::GetSystemMetrics(SM_CXEDGE) + 10

	screenHeight_ = prop.GetInteger(L"screen.height", 480); // +::GetSystemMetrics(SM_CXEDGE) + 10
	screenHeight_ = max(screenHeight_, 480); // +::GetSystemMetrics(SM_CXEDGE) + 10
	screenHeight_ = min(screenHeight_, 1200); // +::GetSystemMetrics(SM_CXEDGE) + 10

	return true;
}
namespace {
bool validConfig(RecordBuffer& record, std::map<int, ref_count_ptr<VirtualKey>> const& keys)
{
	for (auto name : {"version", "modeScreen", "sizeWindow", "fpsType", "padIndex", "mapKey_size"}) {
		if (!record.IsExists(name) && std::string_view(name) == "padIndex") continue;
		if (record.GetEntryType(name) != RecordEntry::TYPE_INTEGER || record.GetEntrySize(name) != sizeof(int)) return false;
	}
	for (auto name : {"bLogWindow", "bLogFile", "bMouseVisible"}) {
		if (!record.IsExists(name) && std::string_view(name) == "bMouseVisible") continue;
		unsigned char value{};
		if (record.GetEntryType(name) != RecordEntry::TYPE_BOOLEAN || record.GetEntrySize(name) != 1 ||
			!record.GetRecord(name, value) || value > 1) return false;
	}
	auto const size = record.GetRecordAsInteger("mapKey_size");
	if (size < 0 || size != record.GetEntrySize("mapKey") || record.GetEntryType("mapKey") != RecordEntry::TYPE_UNKNOWN ||
		size != (1 + 4 * keys.size()) * sizeof(int)) return false;
	auto& bytes = record.GetEntry("mapKey")->GetBufferRef();
	bytes.Seek(0);
	if (bytes.ReadInteger() != keys.size()) return false;
	std::set<int> seen;
	for (size_t i = 0; i < keys.size(); ++i) {
		int id = bytes.ReadInteger();
		if (!keys.contains(id) || !seen.insert(id).second) return false;
		bytes.Seek(bytes.GetOffset() + 3 * sizeof(int));
	}
	return true;
}
}

bool DnhConfiguration::LoadConfigFile()
{
	auto path = PathProperty::GetModuleDirectory() + L"config.dat";
	graphics = backend_settings::defaults();
	auto& record = persisted_;
	record.Clear();
	invalidConfig_ = false;
	if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) return false;
	if (!record_storage::load(path, HEADER_RECORDFILE, record) || !validConfig(record, mapKey_) ||
		record.GetRecordAsInteger("version") != VERSION) {
		invalidConfig_ = true;
		std::fprintf(stderr, "Invalid config.dat, keeping defaults\n");
		return false;
	}
	modeScreen_ = record.GetRecordAsInteger("modeScreen");
	sizeWindow_ = record.GetRecordAsInteger("sizeWindow");
	fpsType_ = record.GetRecordAsInteger("fpsType");
	if (record.IsExists("padIndex")) padIndex_ = record.GetRecordAsInteger("padIndex");
	auto& bytes = record.GetEntry("mapKey")->GetBufferRef();
	bytes.Seek(sizeof(int));
	for (size_t i = 0; i < mapKey_.size(); ++i) {
		int id = bytes.ReadInteger();
		int code = bytes.ReadInteger();
		int pad = bytes.ReadInteger();
		mapKey_.at(id) = new VirtualKey(code, pad, bytes.ReadInteger());
	}
	bLogWindow_ = record.GetRecordAsBoolean("bLogWindow");
	bLogFile_ = record.GetRecordAsBoolean("bLogFile");
	if (record.IsExists("bMouseVisible")) bMouseVisible_ = record.GetRecordAsBoolean("bMouseVisible");
	for (auto& [key, setting] : graphics) {
		if (!record.IsExists(key)) continue;
		std::string candidate;
		if (backend_settings::is_flag(key)) {
			unsigned char bit{};
			if (record.GetEntryType(key) == RecordEntry::TYPE_BOOLEAN && record.GetEntrySize(key) == 1 &&
				record.GetRecord(key, bit) && bit <= 1) candidate = bit ? "1" : "0";
		} else if (record.GetEntryType(key) == RecordEntry::TYPE_STRING_A) {
			candidate = record.GetRecordAsStringA(key);
		}
		if (backend_settings::valid(key, candidate)) setting = candidate;
		else std::fprintf(stderr, "Invalid config.dat %s, falling back to %s\n", key.c_str(), setting.c_str());
	}
	return true;
}
bool DnhConfiguration::SaveConfigFile(bool graphicsOnly)
{
	if (invalidConfig_) return false;
	auto path = PathProperty::GetModuleDirectory() + L"config.dat";
	auto& record = persisted_;
	if (!graphicsOnly || !record.IsExists("version")) {
		record.SetRecordAsInteger("version", VERSION);

		record.SetRecordAsInteger("modeScreen", modeScreen_);
		record.SetRecordAsInteger("sizeWindow", sizeWindow_);
		record.SetRecordAsInteger("fpsType", fpsType_);

		record.SetRecordAsInteger("padIndex", padIndex_);
		ByteBuffer bufKey;
		bufKey.WriteInteger(mapKey_.size());
		std::map<int, ref_count_ptr<VirtualKey>>::iterator itrKey = mapKey_.begin();
		for (; itrKey != mapKey_.end(); itrKey++) {
			int id = itrKey->first;
			ref_count_ptr<VirtualKey> vk = itrKey->second;

			bufKey.WriteInteger(id);
			bufKey.WriteInteger(vk->GetKeyCode());
			bufKey.WriteInteger(padIndex_);
			bufKey.WriteInteger(vk->GetPadButton());
		}
		record.SetRecordAsInteger("mapKey_size", bufKey.GetSize());
		record.SetRecord("mapKey", bufKey.GetPointer(), bufKey.GetSize());

		record.SetRecordAsBoolean("bLogWindow", bLogWindow_);
		record.SetRecordAsBoolean("bLogFile", bLogFile_);
		record.SetRecordAsBoolean("bMouseVisible", bMouseVisible_);

	}
	for (auto const& [key, setting] : graphics) {
		if (!backend_settings::valid(key, setting)) return false;
		if (backend_settings::is_flag(key)) record.SetRecordAsBoolean(key, setting == "1");
		else record.SetRecordAsStringA(key, setting);
	}
	if (!validConfig(record, mapKey_)) return false;
	return record_storage::save(path, HEADER_RECORDFILE, record, [&](auto const& temp) {
		RecordBuffer check;
		return record_storage::load(temp, HEADER_RECORDFILE, check) && validConfig(check, mapKey_) &&
			check.GetRecordAsInteger("version") == VERSION;
	});
}
ref_count_ptr<VirtualKey> DnhConfiguration::GetVirtualKey(int id)
{
	if (mapKey_.find(id) == mapKey_.end())
		return NULL;

	ref_count_ptr<VirtualKey> res = mapKey_[id];
	return res;
}

/**********************************************************
//EDirectInput
**********************************************************/
bool EDirectInput::Initialize(HWND hWnd)
{
	padIndex_ = 0;

	VirtualKeyManager::Initialize(hWnd);

	ResetVirtualKeyMap();

	return true;
}
void EDirectInput::ResetVirtualKeyMap()
{
	ClearKeyMap();

	//キー登録
	DnhConfiguration* config = DnhConfiguration::GetInstance();

	AddKeyMap(KEY_LEFT, config->GetVirtualKey(KEY_LEFT));
	AddKeyMap(KEY_RIGHT, config->GetVirtualKey(KEY_RIGHT));
	AddKeyMap(KEY_UP, config->GetVirtualKey(KEY_UP));
	AddKeyMap(KEY_DOWN, config->GetVirtualKey(KEY_DOWN));

	AddKeyMap(KEY_OK, config->GetVirtualKey(KEY_OK));
	AddKeyMap(KEY_CANCEL, config->GetVirtualKey(KEY_CANCEL));

	AddKeyMap(KEY_SHOT, config->GetVirtualKey(KEY_SHOT));
	AddKeyMap(KEY_BOMB, config->GetVirtualKey(KEY_BOMB));
	AddKeyMap(KEY_SLOWMOVE, config->GetVirtualKey(KEY_SLOWMOVE));
	AddKeyMap(KEY_USER1, config->GetVirtualKey(KEY_USER1));
	AddKeyMap(KEY_USER2, config->GetVirtualKey(KEY_USER2));

	AddKeyMap(KEY_PAUSE, config->GetVirtualKey(KEY_PAUSE));
}
