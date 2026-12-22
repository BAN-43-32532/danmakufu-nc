#include "ScriptManager.hpp"
import std;
namespace directx {
ScriptManager::ScriptManager() : ScriptManagerCore(gstd::client_services()) {}
void ScriptManager::Work(){Work(ManagedScript::TYPE_ALL);}
void ScriptManager::Render(){}
void ScriptManager::SetError(std::wstring error){registry_.set_error(std::move(error));}
bool ScriptManager::IsError(){return registry_.failed();}
}
