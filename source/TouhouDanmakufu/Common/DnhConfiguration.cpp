#include "DnhGcLibImpl.hpp"
import std;
import dnc.engine.unicode;
#include "DnhCommon.hpp"

DnhConfiguration::DnhConfiguration()
	: Configuration(PathProperty::GetModuleDirectory(), codepageOverride) {}

bool DnhConfiguration::LoadConfigFile()
{
	mapKey_.clear();
	return Configuration::LoadConfigFile();
}
bool DnhConfiguration::SaveConfigFile(bool graphicsOnly)
{
	if (!graphicsOnly)
		for (auto& [id, value] : mapKey_) *key(id) = *value;
	return Configuration::SaveConfigFile(graphicsOnly);
}
ref_count_ptr<VirtualKey> DnhConfiguration::GetVirtualKey(int id)
{
	auto* value = key(id);
	if (!value) return NULL;
	auto& result = mapKey_[id];
	if (result == NULL)
		result = new VirtualKey(value->GetKeyCode(), value->GetPadIndex(), value->GetPadButton());
	return result;
}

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

	for (int id = KEY_LEFT; id <= KEY_PAUSE; ++id) AddKeyMap(id, config->GetVirtualKey(id));
}
