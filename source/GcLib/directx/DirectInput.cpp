#include "DirectInput.hpp"
import std;
#include "../gstd/EngineServices.hpp"
#include "../Compatibility.hpp"
#include <SDL3/SDL_events.h>
import dnc.engine.platform;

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
	if (hWnd && !impl_->pads->initialize()) Logger::WriteWarn(L"SDL gamepad initialization failed");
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

VirtualKey::VirtualKey(int keyboard,int padIndex,int padButton)
 :engine::input::VirtualKey(engine::input::Binding{keyboard,padIndex,padButton}) {}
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

	int state = GetKeyState(key->GetKeyCode());
	return state == KEY_FREE ? GetPadState(key->GetPadIndex(), key->GetPadButton()) : state;
}

int VirtualKeyManager::GetVirtualKeyState(int id)
{
	auto const it = mapKey_.find(id);
	return it == mapKey_.end() ? KEY_FREE : it->second->GetKeyState();
}

gstd::ref_count_ptr<VirtualKey> VirtualKeyManager::GetVirtualKey(int id)
{
	auto const it = mapKey_.find(id);
	return it == mapKey_.end() ? gstd::ref_count_ptr<VirtualKey>{} : it->second;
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
KeyReplayManager::KeyReplayManager(VirtualKeyManager* input):input_(input){}
KeyReplayManager::~KeyReplayManager() = default;
void KeyReplayManager::AddTarget(int key){replay_.add(key);}
void KeyReplayManager::Update(){
 replay_.update(state_==STATE_REPLAY,[&](int id){return input_->GetVirtualKeyState(id);},
  [&](int id,int state){auto key=input_->GetVirtualKey(id);if(key!=NULL)key->SetKeyState(state);});
}
bool KeyReplayManager::IsTargetKeyCode(int key){
 for(auto id:replay_.targets()){
  auto vk=input_->GetVirtualKey(id);
  if(vk!=NULL&&vk->GetKeyCode()==key)return true;
 }
 return false;
}
bool KeyReplayManager::ValidateRecord(gstd::RecordBuffer& record){return engine::input::KeyReplayManager::valid(record);}
bool KeyReplayManager::ReadRecord(gstd::RecordBuffer& record){return replay_.read(record);}
void KeyReplayManager::WriteRecord(gstd::RecordBuffer& record){if(!replay_.write(record))record.Clear();}
