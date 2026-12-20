#include "DnhGcLibImpl.hpp"
import std;
import dnc.engine.unicode;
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
	constexpr struct { int id, key, pad; } kDefaultKeys[] = {
		{EDirectInput::KEY_LEFT, DIK_LEFT, 0}, {EDirectInput::KEY_RIGHT, DIK_RIGHT, 1},
		{EDirectInput::KEY_UP, DIK_UP, 2}, {EDirectInput::KEY_DOWN, DIK_DOWN, 3},
		{EDirectInput::KEY_OK, DIK_Z, 5}, {EDirectInput::KEY_CANCEL, DIK_X, 6},
		{EDirectInput::KEY_SHOT, DIK_Z, 5}, {EDirectInput::KEY_BOMB, DIK_X, 6},
		{EDirectInput::KEY_SLOWMOVE, DIK_LSHIFT, 7}, {EDirectInput::KEY_USER1, DIK_C, 8},
		{EDirectInput::KEY_USER2, DIK_V, 9}, {EDirectInput::KEY_PAUSE, DIK_ESCAPE, 10},
	};
	for (auto const& k : kDefaultKeys)
		mapKey_[k.id] = new VirtualKey(k.key, 0, k.pad);

	bLogWindow_ = false;
	bLogFile_ = false;
	bMouseVisible_ = true;

	screenWidth_ = 640;
	screenHeight_ = 480;

	LoadConfigFile();
	engine::text::set_script_codepage(codepageOverride.empty() ? graphics.at("script_codepage") : codepageOverride);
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
	if (!pathPackageScript_.empty())
		pathPackageScript_ = PathProperty::GetModuleDirectory() + pathPackageScript_;

	windowTitle_ = prop.GetString(L"window.title", L"");

	screenWidth_ = std::clamp(prop.GetInteger(L"screen.width", 640), 640, 1920);
	screenHeight_ = std::clamp(prop.GetInteger(L"screen.height", 480), 480, 1200);

	return true;
}
namespace {
bool validConfig(RecordBuffer& record, std::map<int, ref_count_ptr<VirtualKey>> const& keys)
{
	for (auto name : {"version", "modeScreen", "sizeWindow", "fpsType", "padIndex", "mapKey_size"}) {
		if (!record.IsExists(name) && std::string_view(name) == "padIndex") continue;
		if (record.GetEntryType(name) != RecordEntry::TYPE_INTEGER || record.GetEntrySize(name) != sizeof(int)) return false;
	}
	struct Range {
		std::string_view key;
		int lo, hi;
	};
	for (Range r : {
		Range{"modeScreen", DirectGraphics::SCREENMODE_FULLSCREEN, DirectGraphics::SCREENMODE_WINDOW},
		Range{"sizeWindow", DnhConfiguration::WINDOW_SIZE_640x480, DnhConfiguration::WINDOW_SIZE_1920x1200},
		Range{"fpsType", DnhConfiguration::FPS_NORMAL, DnhConfiguration::FPS_AUTO},
	}) {
		int const v = record.GetRecordAsInteger(std::string(r.key));
		if (v < r.lo || v > r.hi)
			return false;
	}
	if (record.IsExists("padIndex")) {
		int const pad = record.GetRecordAsInteger("padIndex");
		if (pad < 0 || pad >= DirectInput::MAX_JOYPAD)
			return false;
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

struct FileTime {
	bool exists;
	std::optional<std::uint64_t> modified;
};

auto query_mtime(std::wstring const& path) -> FileTime
{
	WIN32_FILE_ATTRIBUTE_DATA data{};
	if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
		return {GetLastError() != ERROR_FILE_NOT_FOUND, {}};
	auto const time = data.ftLastWriteTime;
	return {true, (std::uint64_t(time.dwHighDateTime) << 32) | time.dwLowDateTime};
}

void apply_native_fields(RecordBuffer& record, DnhConfiguration& cfg, auto& keys)
{
	cfg.SetScreenMode(record.GetRecordAsInteger("modeScreen"));
	cfg.SetWindowSize(record.GetRecordAsInteger("sizeWindow"));
	cfg.SetFpsType(record.GetRecordAsInteger("fpsType"));
	if (record.IsExists("padIndex")) cfg.SetPadIndex(record.GetRecordAsInteger("padIndex"));
	auto& bytes = record.GetEntry("mapKey")->GetBufferRef();
	bytes.Seek(sizeof(int));
	for (size_t i = 0; i < keys.size(); ++i) {
		int id = bytes.ReadInteger();
		int code = bytes.ReadInteger();
		int pad = bytes.ReadInteger();
		keys.at(id) = new VirtualKey(code, pad, bytes.ReadInteger());
	}
	cfg.SetLogWindow(record.GetRecordAsBoolean("bLogWindow"));
	cfg.SetLogFile(record.GetRecordAsBoolean("bLogFile"));
	if (record.IsExists("bMouseVisible")) cfg.SetMouseVisible(record.GetRecordAsBoolean("bMouseVisible"));
}

void write_native_fields(RecordBuffer& record, DnhConfiguration& cfg, auto const& keys, int version,
                         RecordBuffer* original = nullptr)
{
	record.SetRecordAsInteger("version", version);
	record.SetRecordAsInteger("modeScreen", cfg.GetScreenMode());
	record.SetRecordAsInteger("sizeWindow", cfg.GetWindowSize());
	record.SetRecordAsInteger("fpsType", cfg.GetFpsType());
	record.SetRecordAsInteger("padIndex", cfg.GetPadIndex());
	// A graphics edit must preserve the original key order and individual pad indices.
	if (original) {
		auto& bytes = original->GetEntry("mapKey")->GetBufferRef();
		record.SetRecordAsInteger("mapKey_size", bytes.GetSize());
		record.SetRecord("mapKey", bytes.GetPointer(), bytes.GetSize());
	} else {
		ByteBuffer bytes;
		bytes.WriteInteger(keys.size());
		for (auto const& [id, vk] : keys) {
			bytes.WriteInteger(id);
			bytes.WriteInteger(vk->GetKeyCode());
			bytes.WriteInteger(cfg.GetPadIndex());
			bytes.WriteInteger(vk->GetPadButton());
		}
		record.SetRecordAsInteger("mapKey_size", bytes.GetSize());
		record.SetRecord("mapKey", bytes.GetPointer(), bytes.GetSize());
	}
	record.SetRecordAsBoolean("bLogWindow", cfg.IsLogWindow());
	record.SetRecordAsBoolean("bLogFile", cfg.IsLogFile());
	record.SetRecordAsBoolean("bMouseVisible", cfg.IsMouseVisible());
}

void apply_graphics_fields(RecordBuffer& record, backend_settings::Options& graphics)
{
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
		else if (key != "ui_language") std::fprintf(stderr, "Invalid setting %s, falling back to %s\n", key.c_str(), setting.c_str());
	}
}
}

bool DnhConfiguration::LoadConfigFile()
{
	auto const root = PathProperty::GetModuleDirectory();
	auto const main = root + L"dnc_config.dat", native = root + L"config.dat";
	graphics = backend_settings::defaults();
	persisted_.Clear();
	invalidConfig_ = false;
	auto const primary = query_mtime(main);
	auto const source = primary.exists ? primary : query_mtime(native);
	if (!source.exists) return false;
	auto load = [&](auto const& path, RecordBuffer& record) {
		return record_storage::load(path, HEADER_RECORDFILE, record) && validConfig(record, mapKey_)
			&& record.GetRecordAsInteger("version") == VERSION;
	};
	if (!source.modified || !load(primary.exists ? main : native, persisted_)) {
		persisted_.Clear();
		invalidConfig_ = true;
		std::fprintf(stderr, "Invalid or unreadable %s, keeping defaults\n", primary.exists ? "dnc_config.dat" : "config.dat");
		return false;
	}
	apply_native_fields(persisted_, *this, mapKey_);
	apply_graphics_fields(persisted_, graphics);
	if (primary.exists) {
		auto const other = query_mtime(native);
		if (other.exists && (!other.modified || other.modified > primary.modified)) {
			RecordBuffer legacy;
			if (other.modified && load(native, legacy)) {
				apply_native_fields(legacy, *this, mapKey_);
				write_native_fields(persisted_, *this, mapKey_, VERSION, &legacy);
			} else std::fprintf(stderr, "Ignoring invalid or unreadable config.dat\n");
		}
	}
	return true;
}

bool DnhConfiguration::SaveConfigFile(bool graphicsOnly)
{
	if (graphicsOnly && invalidConfig_) return false;
	if (invalidConfig_) persisted_.Clear();
	auto& record = persisted_;
	if (!graphicsOnly || !record.IsExists("version")) write_native_fields(record, *this, mapKey_, VERSION);
	else {
		if (!record.IsExists("padIndex")) record.SetRecordAsInteger("padIndex", padIndex_);
		if (!record.IsExists("bMouseVisible")) record.SetRecordAsBoolean("bMouseVisible", bMouseVisible_);
	}
	for (auto const& [key, setting] : graphics) {
		if (!backend_settings::valid(key, setting)) return false;
		if (backend_settings::is_flag(key)) record.SetRecordAsBoolean(key, setting == "1");
		else record.SetRecordAsStringA(key, setting);
	}
	if (!validConfig(record, mapKey_)) return false;
	auto const root = PathProperty::GetModuleDirectory();
	auto verify = [&](auto const& temp) {
		RecordBuffer check;
		return record_storage::load(temp, HEADER_RECORDFILE, check) && validConfig(check, mapKey_)
			&& check.GetRecordAsInteger("version") == VERSION;
	};
	if (!graphicsOnly) {
		RecordBuffer nativeOnly;
		write_native_fields(nativeOnly, *this, mapKey_, VERSION);
		if (!record_storage::save(root + L"config.dat", HEADER_RECORDFILE, nativeOnly, verify)) return false;
	}
	if (!record_storage::save(root + L"dnc_config.dat", HEADER_RECORDFILE, record, verify)) return false;
	invalidConfig_ = false;
	return true;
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
