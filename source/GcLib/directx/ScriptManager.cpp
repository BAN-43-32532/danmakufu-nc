#include "ScriptManager.hpp"
import std;
namespace directx {
ScriptManager::ScriptManager() : ScriptManagerCore(gstd::client_services()) {}
void ScriptManager::Work(){Work(ManagedScript::TYPE_ALL);}
void ScriptManager::Render(){}
}
