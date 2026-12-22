#include "DirectInput.hpp"
import std;
#include "../gstd/EngineServices.hpp"
#include "../Compatibility.hpp"
#include <SDL3/SDL_events.h>
import dnc.engine.platform;
import dnc.engine.runtime.input;
import dnc.engine.unicode;

using namespace gstd;
using namespace directx;
namespace platform = engine::platform;


DirectInput* DirectInput::thisBase_ = nullptr;
DirectInput::DirectInput() : impl_(std::make_unique<engine::runtime::InputHost>()) {}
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
	window_ = hWnd;
  if(!impl_->initialize(hWnd!=nullptr)) Logger::WriteWarn(L"SDL gamepad initialization failed");
	thisBase_ = this;
	return true;
}

void DirectInput::OnEvent(const SDL_Event& event)
{
	impl_->state->consume(event, *impl_->pads);
}

void DirectInput::Update(){impl_->update();}
int DirectInput::GetKeyState(int key){return impl_->key(key);}
int DirectInput::GetMouseState(int key){return impl_->button(key);}
int DirectInput::GetPadState(int slot,int key){return impl_->pad({slot,key});}
int DirectInput::GetMouseMoveX(){return impl_->state?impl_->motion(impl_->state->mouse_motion().x):0;}
int DirectInput::GetMouseMoveY(){return impl_->state?impl_->motion(impl_->state->mouse_motion().y):0;}
int DirectInput::GetMouseMoveZ(){return impl_->state?impl_->motion(impl_->state->mouse_motion().wheel):0;}
POINT DirectInput::GetMousePosition()
{
	POINT point{};
	if (window_ && GetCursorPos(&point)) ScreenToClient(window_, &point);
	return point;
}

void DirectInput::ResetInputState() { ResetMouseState(); ResetKeyState(); ResetPadState(); }
void DirectInput::ResetMouseState() { impl_->state->reset_mouse(); impl_->mouse = {}; }
void DirectInput::ResetKeyState() { impl_->state->reset_keyboard(); impl_->keys = {}; }
void DirectInput::ResetPadState(){impl_->reset_pads();}
int DirectInput::GetPadDeviceCount(){return impl_->pads?static_cast<int>(impl_->pads->count()):0;}
std::wstring DirectInput::GetPadDeviceInformation(int index){
 if(index<0||index>=GetPadDeviceCount())return {};
 return engine::text::from_utf8(impl_->pads->name(index)).value_or(L"");
}
VirtualKey::VirtualKey(int keyboard,int padIndex,int padButton)
 :engine::input::VirtualKey(engine::input::Binding{keyboard,padIndex,padButton}) {}
//VirtualKeyManager
VirtualKeyManager::VirtualKeyManager()=default;
VirtualKeyManager::~VirtualKeyManager()=default;
void VirtualKeyManager::Update(){
 DirectInput::Update();
 for(auto& [id,key]:mapKey_)key->SetKeyState(_GetVirtualKeyState(id));
}
void VirtualKeyManager::ClearKeyState(){
 DirectInput::ResetInputState();
 for(auto& [id,key]:mapKey_)key->SetKeyState(KEY_FREE);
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
