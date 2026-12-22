#pragma once
#include "DxScript.hpp"
import dnc.engine.runtime.manager;

namespace directx {
class ScriptManager;
using ManagedScript = engine::runtime::ManagedClient<DxScript,ScriptManager>;

class ScriptManager : public engine::runtime::ScriptManagerCore<ManagedScript,ScriptManager> {
public:
 ScriptManager();
 virtual ~ScriptManager() = default;
 using ScriptManagerCore::Work;
 virtual void Work();
 virtual void Render();
 virtual void SetError(std::wstring error);
 virtual bool IsError();
 virtual std::shared_ptr<ManagedScript> Create(int type) = 0;
};
}
