#include "DirectInput.hpp"
#include "../gstd/EngineServices.hpp"
#include "../Compatibility.hpp"
#include <array>
#include <SDL3/SDL_events.h>
import dnh.engine.platform;

using namespace gstd;
using namespace directx;
namespace platform = engine::platform;

struct DirectInput::Impl {
	struct Local { platform::InputState state; platform::GamepadHub pads; };
  std::unique_ptr<Local> local;
  platform::InputState* state{};
  platform::GamepadHub* pads{};
	std::array<int, MAX_KEY> keys{};
	std::array<int, MAX_MOUSE_BUTTON> mouse{};
	std::array<std::array<int, MAX_PAD_BUTTON + 4>, MAX_JOYPAD> pads_state{};
	HWND window{};
};

DirectInput* DirectInput::thisBase_ = nullptr;
DirectInput::DirectInput() : impl_(std::make_unique<Impl>()) {}
DirectInput::~DirectInput()
{
	if (thisBase_ == this) thisBase_ = nullptr;
}

void DirectInput::BindInput(EngineServices& services) {
  impl_->state=services.input;
  impl_->pads=services.pads;
}

bool DirectInput::Initialize(HWND hWnd)
{
	if (thisBase_) return false;
	impl_->window = hWnd;
  if(!impl_->state || !impl_->pads){
    impl_->local=std::make_unique<Impl::Local>();
    impl_->state=&impl_->local->state;
    impl_->pads=&impl_->local->pads;
  }
	if (hWnd && !impl_->pads->initialize()) Logger::WriteTop(L"SDL gamepad initialization failed");
	thisBase_ = this;
	return true;
}

void DirectInput::OnEvent(const SDL_Event& event)
{
	impl_->state->consume(event, *impl_->pads);
}

void DirectInput::Update()
{
	impl_->pads->poll(*impl_->state);
	impl_->state->commit_frame();
	static_assert(KEY_FREE == 0 && KEY_PUSH == 1 && KEY_PULL == 2 && KEY_HOLD == 3);
	auto update = [](int& previous, platform::key_state value) {
		previous = woo::next_key(value == platform::key_state::push || value == platform::key_state::hold, previous);
	};
	for (int key = 0; key < 255; ++key)
		update(impl_->keys[key], impl_->state->key(platform::dik_to_scancode(static_cast<std::uint8_t>(key))));
	for (int i = 0; i < 3; ++i)
		update(impl_->mouse[i], impl_->state->mouse_button(i));
	for (int pad = 0; pad < MAX_JOYPAD; ++pad)
		for (int i = 0; i < MAX_PAD_BUTTON + 4; ++i)
			update(impl_->pads_state[pad][i], impl_->state->pad_button(pad, i));
}

int DirectInput::GetKeyState(int key)
{
	if (key < 0 || key >= MAX_KEY) return KEY_FREE;
	return impl_->keys[key];
}
int DirectInput::GetMouseState(int button) { return button >= 0 && button < MAX_MOUSE_BUTTON ? impl_->mouse[button] : KEY_FREE; }
int DirectInput::GetPadState(int slot, int button) {
	return slot >= 0 && slot < MAX_JOYPAD && button >= 0 && button < MAX_PAD_BUTTON + 4 ?
		impl_->pads_state[slot][button] : KEY_FREE;
}
int DirectInput::GetMouseMoveX() { return static_cast<int>(impl_->state->mouse_motion().x); }
int DirectInput::GetMouseMoveY() { return static_cast<int>(impl_->state->mouse_motion().y); }
int DirectInput::GetMouseMoveZ() { return static_cast<int>(impl_->state->mouse_motion().wheel); }

POINT DirectInput::GetMousePosition()
{
	POINT point{};
	if (impl_->window && GetCursorPos(&point)) ScreenToClient(impl_->window, &point);
	return point;
}

void DirectInput::ResetInputState() { ResetMouseState(); ResetKeyState(); ResetPadState(); }
void DirectInput::ResetMouseState() { impl_->state->reset_mouse(); impl_->mouse = {}; }
void DirectInput::ResetKeyState() { impl_->state->reset_keyboard(); impl_->keys = {}; }
void DirectInput::ResetPadState()
{
	impl_->state->reset_pads();
	// Woo resets only the device-count prefix of each published pad state.
	auto const count = impl_->pads->count();
	for (size_t pad = 0; pad < count; ++pad)
		for (size_t key = 0; key < count; ++key) impl_->pads_state[pad][key] = KEY_FREE;
}
int DirectInput::GetPadDeviceCount() { return static_cast<int>(impl_->pads->count()); }
std::wstring DirectInput::GetPadDeviceInformation(int index)
{
	auto name = impl_->pads->name(index);
	if (name.empty()) return {};
	int length = static_cast<int>(name.size());
	int size = MultiByteToWideChar(CP_UTF8, 0, name.data(), length, nullptr, 0);
	std::wstring result(size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, name.data(), length, result.data(), size);
	return result;
}

VirtualKey::VirtualKey(int keyboard, int padIndex, int padButton)
{
	keyboard_ = keyboard;
	padIndex_ = padIndex;
	padButton_ = padButton;
	state_ = KEY_FREE;
}
VirtualKey::~VirtualKey()
{
}

//VirtualKeyManager
VirtualKeyManager::VirtualKeyManager()
{
}
VirtualKeyManager::~VirtualKeyManager()
{
}

void VirtualKeyManager::Update()
{
	DirectInput::Update();

	std::map<int, gstd::ref_count_ptr<VirtualKey>>::iterator itr = mapKey_.begin();
	for (; itr != mapKey_.end(); itr++) {
		int id = itr->first;
		gstd::ref_count_ptr<VirtualKey> key = itr->second;

		int state = _GetVirtualKeyState(id);
		key->SetKeyState(state);
	}
}
void VirtualKeyManager::ClearKeyState()
{
	DirectInput::ResetInputState();
	std::map<int, gstd::ref_count_ptr<VirtualKey>>::iterator itr = mapKey_.begin();
	for (; itr != mapKey_.end(); itr++) {
		gstd::ref_count_ptr<VirtualKey> key = itr->second;
		key->SetKeyState(KEY_FREE);
	}
}
int VirtualKeyManager::_GetVirtualKeyState(int id)
{
	if (mapKey_.find(id) == mapKey_.end())
		return KEY_FREE;

	gstd::ref_count_ptr<VirtualKey> key = mapKey_[id];

	int state = GetKeyState(key->keyboard_);
	return state == KEY_FREE ? GetPadState(key->padIndex_, key->padButton_) : state;
}

int VirtualKeyManager::GetVirtualKeyState(int id)
{
	if (mapKey_.find(id) == mapKey_.end())
		return KEY_FREE;
	gstd::ref_count_ptr<VirtualKey> key = mapKey_[id];
	return key->GetKeyState();
}

gstd::ref_count_ptr<VirtualKey> VirtualKeyManager::GetVirtualKey(int id)
{
	if (mapKey_.find(id) == mapKey_.end())
		return NULL;
	return mapKey_[id];
}
bool VirtualKeyManager::IsTargetKeyCode(int key)
{
	bool res = false;
	std::map<int, gstd::ref_count_ptr<VirtualKey>>::iterator itr = mapKey_.begin();
	for (; itr != mapKey_.end(); itr++) {
		gstd::ref_count_ptr<VirtualKey> vKey = itr->second;
		int keyCode = vKey->GetKeyCode();
		if (key == keyCode) {
			res = true;
			break;
		}
	}
	return res;
}

/**********************************************************
//KeyReplayManager
**********************************************************/
KeyReplayManager::KeyReplayManager(VirtualKeyManager* input)
{
	frame_ = 0;
	input_ = input;
	state_ = STATE_RECORD;
}
KeyReplayManager::~KeyReplayManager()
{
}
void KeyReplayManager::AddTarget(int key)
{
	// Scripts can declare a target before binding the virtual key.
	if (mapLastKeyState_.try_emplace(key, KEY_FREE).second)
		listTarget_.push_back(key);
}
void KeyReplayManager::Update()
{
	if (state_ == STATE_RECORD) {
		std::list<int>::iterator itrTarget = listTarget_.begin();
		for (; itrTarget != listTarget_.end(); itrTarget++) {
			int idKey = *itrTarget;
			int keyState = input_->GetVirtualKeyState(idKey);
			bool bInsert = (frame_ == 0 || mapLastKeyState_[idKey] != keyState);
			if (bInsert) {
				ReplayData data;
				data.id_ = idKey;
				data.frame_ = frame_;
				data.state_ = keyState;
				listReplayData_.push_back(data);
			}
			mapLastKeyState_[idKey] = keyState;
		}
	} else if (state_ == STATE_REPLAY) {
		std::list<int>::iterator itrTarget = listTarget_.begin();
		for (; itrTarget != listTarget_.end(); itrTarget++) {
			int idKey = *itrTarget;
			std::list<ReplayData>::iterator itrData = listReplayData_.begin();
			for (; itrData != listReplayData_.end();) {
				ReplayData data = *itrData;
				if (data.frame_ > frame_)
					break;

				if (idKey == data.id_ && data.frame_ == frame_) {
					mapLastKeyState_[idKey] = data.state_;
					itrData = listReplayData_.erase(itrData);
				} else {
					itrData++;
				}
			}

			gstd::ref_count_ptr<VirtualKey> key = input_->GetVirtualKey(idKey);
			int lastKeyState = mapLastKeyState_[idKey];
			if (key != NULL) key->SetKeyState(lastKeyState);
		}
	}
	frame_++;
}
bool KeyReplayManager::IsTargetKeyCode(int key)
{
	bool res = false;
	std::list<int>::iterator itrTarget = listTarget_.begin();
	for (; itrTarget != listTarget_.end(); itrTarget++) {
		int idKey = *itrTarget;
		gstd::ref_count_ptr<VirtualKey> vKey = input_->GetVirtualKey(idKey);
		if (vKey == NULL) continue;
		int keyCode = vKey->GetKeyCode();
		if (key == keyCode) {
			res = true;
			break;
		}
	}
	return res;
}
bool KeyReplayManager::ValidateRecord(gstd::RecordBuffer& record)
{
	static_assert(sizeof(ReplayData) == 12);
	if (record.GetEntryType("count") != RecordEntry::TYPE_INTEGER || record.GetEntrySize("count") != sizeof(int)
		|| record.GetEntryType("data") != RecordEntry::TYPE_UNKNOWN) return false;
	int count = record.GetRecordAsInteger("count");
	int bytes = record.GetEntrySize("data");
	if (count < 0 || bytes % sizeof(ReplayData) || count != bytes / sizeof(ReplayData)) return false;
	auto& buffer = record.GetEntry("data")->GetBufferRef();
	int previous = 0;
	for (int i = 0; i < count; ++i) {
		ReplayData data;
		memcpy(&data, buffer.GetPointer(i * sizeof(data)), sizeof(data));
		if (data.frame_ < previous || data.state_ < KEY_FREE || data.state_ > KEY_HOLD) return false;
		previous = data.frame_;
	}
	return true;
}
bool KeyReplayManager::ReadRecord(gstd::RecordBuffer& record)
{
	if (!ValidateRecord(record)) return false;
	auto& buffer = record.GetEntry("data")->GetBufferRef();
	listReplayData_.clear();
	frame_ = 0;
	for (auto& item : mapLastKeyState_) item.second = KEY_FREE;
	for (int i = 0; i < buffer.GetSize(); i += sizeof(ReplayData)) {
		ReplayData data;
		memcpy(&data, buffer.GetPointer(i), sizeof(data));
		listReplayData_.push_back(data);
	}
	return true;
}
void KeyReplayManager::WriteRecord(gstd::RecordBuffer& record)
{
	int countReplayData = listReplayData_.size();
	record.SetRecordAsInteger("count", countReplayData);

	ByteBuffer buffer;
	std::list<ReplayData>::iterator itrData = listReplayData_.begin();
	for (; itrData != listReplayData_.end(); itrData++) {
		ReplayData data = *itrData;
		buffer.Write(&data, sizeof(ReplayData));
	}

	record.SetRecord("data", buffer.GetPointer(), buffer.GetSize());
}
