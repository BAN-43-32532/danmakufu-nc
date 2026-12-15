#include "DirectInput.hpp"
import dnh.engine.platform;

using namespace gstd;
using namespace directx;
namespace platform = engine::platform;

struct DirectInput::Impl {
	platform::InputState state;
	platform::GamepadHub pads;
	HWND window{};
};

DirectInput* DirectInput::thisBase_ = nullptr;
DirectInput::DirectInput() : impl_(std::make_unique<Impl>()) {}
DirectInput::~DirectInput()
{
	if (impl_->window) {
		WindowBase::SetInputHandler(impl_->window, nullptr);
		RAWINPUTDEVICE devices[] = {{1, 6, RIDEV_REMOVE, nullptr}, {1, 2, RIDEV_REMOVE, nullptr}};
		RegisterRawInputDevices(devices, 2, sizeof(RAWINPUTDEVICE));
	}
	if (thisBase_ == this) thisBase_ = nullptr;
}

bool DirectInput::Initialize(HWND hWnd)
{
	if (thisBase_) return false;
	if (hWnd) {
		RAWINPUTDEVICE devices[] = {{1, 6, 0, hWnd}, {1, 2, 0, hWnd}};
		if (!RegisterRawInputDevices(devices, 2, sizeof(RAWINPUTDEVICE))) {
			Logger::WriteTop(StringUtility::Format(L"Raw Input registration failed (%lu)", GetLastError()));
			return false;
		}
		impl_->window = hWnd;
		if (!WindowBase::SetInputHandler(hWnd, [](UINT message, WPARAM wParam, LPARAM lParam) {
			if (thisBase_) thisBase_->OnInputMessage(message, wParam, lParam);
		})) return false;
		if (!impl_->pads.initialize()) Logger::WriteTop(L"SDL gamepad initialization failed");
	}
	thisBase_ = this;
	return true;
}

void DirectInput::OnInputMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
	auto& state = impl_->state;
	if (message == WM_ACTIVATEAPP) {
		if (!wParam) state.reset_live_state();
		return;
	}
	if (message != WM_INPUT || GET_RAWINPUT_CODE_WPARAM(wParam) != RIM_INPUT) return;
	RAWINPUT raw{};
	UINT size = sizeof(raw);
	if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == UINT(-1)) return;
	if (raw.header.dwType == RIM_TYPEKEYBOARD) {
		auto& key = raw.data.keyboard;
		if (key.VKey == 255 || key.MakeCode == KEYBOARD_OVERRUN_MAKE_CODE) return;
		auto code = key.MakeCode ? key.MakeCode : MapVirtualKeyW(key.VKey, MAPVK_VK_TO_VSC);
		if (key.Flags & RI_KEY_E0) {
			if (code == 0x2a || code == 0x36) return; // Synthetic shift around Print Screen.
			code |= 0x80;
		}
		if (key.VKey == VK_NUMLOCK) code = DIK_NUMLOCK;
		if ((key.Flags & RI_KEY_E1) || key.VKey == VK_PAUSE) code = DIK_PAUSE;
		if (key.VKey == VK_SNAPSHOT) code = DIK_SYSRQ;
		auto scan = platform::dik_to_scancode(static_cast<std::uint8_t>(code));
		if (key.Flags & RI_KEY_BREAK) state.on_key_up(scan);
		else state.on_key_down(scan);
	} else if (raw.header.dwType == RIM_TYPEMOUSE) {
		auto& mouse = raw.data.mouse;
		if (!(mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) state.on_mouse_motion({mouse.lLastX, mouse.lLastY});
		for (int i = 0; i < MAX_MOUSE_BUTTON; ++i) {
			if (mouse.usButtonFlags & (RI_MOUSE_BUTTON_1_DOWN << (2 * i))) state.on_mouse_button(i, true);
			if (mouse.usButtonFlags & (RI_MOUSE_BUTTON_1_UP << (2 * i))) state.on_mouse_button(i, false);
		}
		auto delta = static_cast<SHORT>(mouse.usButtonData);
		constexpr USHORT horizontalWheel = 0x0800; // RI_MOUSE_HWHEEL in the Windows SDK
		if (mouse.usButtonFlags & RI_MOUSE_WHEEL) state.on_mouse_motion({.wheel = delta});
		if (mouse.usButtonFlags & horizontalWheel) state.on_mouse_motion({.horizontal = delta});
	}
}

void DirectInput::Update()
{
	impl_->pads.poll(impl_->state);
	impl_->state.commit_frame();
}

int DirectInput::GetKeyState(int key)
{
	if (key < 0 || key >= MAX_KEY) return KEY_FREE;
	return static_cast<int>(impl_->state.key(platform::dik_to_scancode(static_cast<std::uint8_t>(key))));
}
int DirectInput::GetMouseState(int button) { return static_cast<int>(impl_->state.mouse_button(button)); }
int DirectInput::GetPadState(int slot, int button) { return static_cast<int>(impl_->state.pad_button(slot, button)); }
int DirectInput::GetMouseMoveX() { return static_cast<int>(impl_->state.mouse_motion().x); }
int DirectInput::GetMouseMoveY() { return static_cast<int>(impl_->state.mouse_motion().y); }
int DirectInput::GetMouseMoveZ() { return static_cast<int>(impl_->state.mouse_motion().wheel); }

POINT DirectInput::GetMousePosition()
{
	POINT point{};
	if (impl_->window && GetCursorPos(&point)) ScreenToClient(impl_->window, &point);
	return point;
}

void DirectInput::ResetInputState() { ResetMouseState(); ResetKeyState(); ResetPadState(); }
void DirectInput::ResetMouseState() { impl_->state.reset_mouse(); }
void DirectInput::ResetKeyState() { impl_->state.reset_keyboard(); }
void DirectInput::ResetPadState() { impl_->state.reset_pads(); }
int DirectInput::GetPadDeviceCount() { return static_cast<int>(impl_->pads.count()); }
std::wstring DirectInput::GetPadDeviceInformation(int index)
{
	auto name = impl_->pads.name(index);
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
	listTarget_.push_back(key);
	mapLastKeyState_[key] = KEY_FREE;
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
			key->SetKeyState(lastKeyState);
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
		int keyCode = vKey->GetKeyCode();
		if (key == keyCode) {
			res = true;
			break;
		}
	}
	return res;
}
void KeyReplayManager::ReadRecord(gstd::RecordBuffer& record)
{
	int countReplayData = record.GetRecordAsInteger("count");

	ByteBuffer buffer;
	buffer.SetSize(sizeof(ReplayData) * countReplayData);
	record.GetRecord("data", buffer.GetPointer(), buffer.GetSize());

	for (int iRec = 0; iRec < countReplayData; iRec++) {
		ReplayData data;
		buffer.Read(&data, sizeof(ReplayData));
		listReplayData_.push_back(data);
	}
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
