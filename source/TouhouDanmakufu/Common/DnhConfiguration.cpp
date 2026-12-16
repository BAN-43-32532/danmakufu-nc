#include "DnhGcLibImpl.hpp"
#include "DnhCommon.hpp"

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
bool DnhConfiguration::LoadConfigFile()
{
	std::wstring path = PathProperty::GetModuleDirectory() + L"config.dat";
	RecordBuffer record;
	bool res = record.ReadFromFile(path);
	if (!res)
		return false;

	int version = record.GetRecordAsInteger("version");
	if (version != VERSION)
		return false;

	modeScreen_ = record.GetRecordAsInteger("modeScreen");
	sizeWindow_ = record.GetRecordAsInteger("sizeWindow");
	fpsType_ = record.GetRecordAsInteger("fpsType");

	if (record.IsExists("padIndex"))
		padIndex_ = record.GetRecordAsInteger("padIndex");

	ByteBuffer bufKey;
	int bufKeySize = record.GetRecordAsInteger("mapKey_size");
	bufKey.SetSize(bufKeySize);
	record.GetRecord("mapKey", bufKey.GetPointer(), bufKey.GetSize());
	int mapKeyCount = bufKey.ReadInteger();
	if (mapKeyCount == mapKey_.size()) {
		for (int iKey = 0; iKey < mapKeyCount; iKey++) {
			int id = bufKey.ReadInteger();
			int keyCode = bufKey.ReadInteger();
			int padIndex = bufKey.ReadInteger();
			int padButton = bufKey.ReadInteger();

			mapKey_[id] = new VirtualKey(keyCode, padIndex, padButton);
		}
	}

	bLogWindow_ = record.GetRecordAsBoolean("bLogWindow");
	bLogFile_ = record.GetRecordAsBoolean("bLogFile");
	if (record.IsExists("bMouseVisible"))
		bMouseVisible_ = record.GetRecordAsBoolean("bMouseVisible");

	return res;
}
bool DnhConfiguration::SaveConfigFile()
{
	std::wstring path = PathProperty::GetModuleDirectory() + L"config.dat";
	RecordBuffer record;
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

	return record.WriteToFile(path);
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
