#include "ScriptManager.hpp"
import std;
#include "../gstd/Order.hpp"

using namespace gstd;
using namespace directx;

/**********************************************************
//ScriptManager
**********************************************************/
ScriptManager::ScriptManager()
{
	mainThreadID_ = GetCurrentThreadId();

	FileManager::GetBase()->AddLoadThreadListener(this);
}
ScriptManager::~ScriptManager()
{
	FileManager::GetBase()->RemoveLoadThreadListener(this);
	FileManager::GetBase()->WaitForThreadLoadComplete();
}

void ScriptManager::Work()
{
	Work(ManagedScript::TYPE_ALL);
}
void ScriptManager::Work(int targetType)
{
    {Lock guard(lock_);listScriptRun_.splice(listScriptRun_.end(),ready_);}
	bHasCloseScriptWork_ = false;
	std::list<ref_count_ptr<ManagedScript>>::iterator itr = listScriptRun_.begin();
	for (; itr != listScriptRun_.end();) {
		ref_count_ptr<ManagedScript> script = (*itr);
		int type = script->GetScriptType();
		if (targetType != ManagedScript::TYPE_ALL && targetType != type) {
			itr++;
			continue;
		}

		if (script->IsEndScript()) {
			if (script->TakeObjectDelete() && script->GetObjectManager() != NULL)
				script->GetObjectManager()->DeleteObjectByScriptID(script->GetScriptID());
			if (script->IsEventExists("Finalize") && !script->Run("Finalize")) return SetError(script->GetErrorMessage());
			{Lock guard(lock_);itr = listScriptRun_.erase(itr);}
			bHasCloseScriptWork_ |= true;
		} else {
			if (script->IsEventExists("MainLoop") && !script->Run("MainLoop")) return SetError(script->GetErrorMessage());
			itr++;

			bHasCloseScriptWork_ |= script->IsEndScript();
		}
	}
}
void ScriptManager::Render()
{
	//ここではオブジェクトの描画を行わない。
}
ref_count_ptr<ManagedScript> ScriptManager::GetScript(_int64 id)
{
    Lock guard(lock_);
    if(auto it=mapScriptLoad_.find(id);it!=mapScriptLoad_.end())return it->second;
    for(auto const& starting:startingScripts_)if(starting->GetScriptID()==id)return starting;
    for(auto const& ready:ready_)if(ready->GetScriptID()==id)return ready;
    for(auto const& active:listScriptRun_)if(active->GetScriptID()==id)return active;
    return {};
}
void ScriptManager::StartScript(_int64 id){
    ref_count_ptr<ManagedScript> script;
    std::wstring claim;
    bool worker=GetCurrentThreadId()!=DWORD(mainThreadID_);
    {
        Lock guard(lock_);
        auto it=mapScriptLoad_.find(id);
        if(it==mapScriptLoad_.end())return;
        script=it->second;
        if(worker&&!script->IsLoad()){
            if (script->loader_ == GetCurrentThreadId()) return SetError(L"Circular script load");
            claim.swap(script->queuedPath_);
        }
    }
    // The FIFO has one consumer. Claim its queued child, leaving a no-op for the original event.
    if(!claim.empty())_LoadScript(std::move(claim),script);
    script->bLoad_.wait(false,std::memory_order_acquire);
    {
        Lock guard(lock_);
        if(!mapScriptLoad_.erase(id))return;
        script->starting_.store(worker,std::memory_order_release);
        if(worker) startingScripts_.push_back(script);
        else listScriptRun_.push_back(script);
    }
    auto initialize = [&] {
        if (!IsError() && script->IsEventExists("Initialize") && !script->Run("Initialize")) SetError(script->GetErrorMessage());
    };
    if(!worker)return initialize();
    struct Starting {
        ScriptManager& manager;
        ref_count_ptr<ManagedScript>& script;
        bool push_ready{};
        ~Starting(){
            Lock guard(manager.lock_);
            manager.startingScripts_.remove(script);
            script->starting_.store(false,std::memory_order_release);
            if(push_ready) manager.ready_.push_back(script);
        }
    };
    Starting reset{*this, script};
    initialize();
    reset.push_ready = !script->IsError() && !IsError();
}
namespace {
void close_target(ref_count_ptr<ManagedScript> const& script, _int64 id, int mainThreadID,
    std::map<_int64, gstd::value>& results, std::vector<ref_count_ptr<ManagedScript>>& cleanup) {
    script->SetEndScript();
    results[id] = script->GetResultValue();
    if (results.size() > ScriptManager::MAX_CLOSED_SCRIPT_RESULT) results.erase(results.begin());
    if (script->IsAutoDeleteObject() && script->GetObjectManager() != NULL) {
        if (mainThreadID == -1 || DWORD(mainThreadID) == GetCurrentThreadId()) cleanup.push_back(script);
        else script->RequestObjectDelete();
    }
}
}
void ScriptManager::CloseScript(_int64 id)
{
    std::vector<ref_count_ptr<ManagedScript>> cleanup;
    {
        Lock guard(lock_);
        auto scan = [&](auto& list) {
            for (auto const& script : list) {
                if (script->GetScriptID() == id) {
                    close_target(script, id, mainThreadID_, mapClosedScriptResult_, cleanup);
                    return true;
                }
            }
            return false;
        };
        if (!scan(listScriptRun_) && !scan(ready_)) scan(startingScripts_);
    }
    for (auto const& script : cleanup) script->GetObjectManager()->DeleteObjectByScriptID(script->GetScriptID());
}
void ScriptManager::CloseScriptOnType(int type)
{
    std::vector<ref_count_ptr<ManagedScript>> cleanup;
    {
        Lock guard(lock_);
        for (auto* list : {&listScriptRun_, &ready_, &startingScripts_}) {
            for (auto const& script : *list) {
                if (script->GetScriptType() == type)
                    close_target(script, script->GetScriptID(), mainThreadID_, mapClosedScriptResult_, cleanup);
            }
        }
    }
    for (auto const& script : cleanup) script->GetObjectManager()->DeleteObjectByScriptID(script->GetScriptID());
}
bool ScriptManager::IsCloseScript(_int64 id)
{
	ref_count_ptr<ManagedScript> script = GetScript(id);
	bool res = script == NULL || script->IsEndScript();
	return res;
}
int ScriptManager::GetAllScriptThreadCount()
{
	int res = 0;
	{
		Lock lock(lock_);
		std::list<ref_count_ptr<ManagedScript>>::iterator itr = listScriptRun_.begin();
		for (; itr != listScriptRun_.end(); itr++) {
			res += (*itr)->GetThreadCount();
		}
	}
	return res;
}
void ScriptManager::TerminateScriptAll(std::wstring message)
{
	{
		Lock lock(lock_);
		std::list<ref_count_ptr<ManagedScript>>::iterator itr = listScriptRun_.begin();
		for (; itr != listScriptRun_.end(); itr++) {
			(*itr)->Terminate(message);
		}
	}
}
_int64 ScriptManager::_LoadScript(std::wstring path, ref_count_ptr<ManagedScript> script)
{
    auto id=script->GetScriptID();
    {Lock guard(lock_);script->loader_=GetCurrentThreadId();}
    bool ok = script->SetSourceFromFile(path) && script->Compile()
        && (!script->IsEventExists("Loading") || script->Run("Loading"));
    if (!ok) {
        Logger::WriteError(script->GetErrorMessage());
        SetError(script->GetErrorMessage());
    }
    Lock guard(lock_);
    if (ok) mapScriptLoad_[id] = script;
    else mapScriptLoad_.erase(id);
    script->Publish();
    if (!ok) return -1;
    return id;
}
_int64 ScriptManager::LoadScript(std::wstring path,ref_count_ptr<ManagedScript> script){
    return _LoadScript(std::move(path),script);
}
_int64 ScriptManager::LoadScript(std::wstring path, int type)
{
	ref_count_ptr<ManagedScript> script = Create(type);
	_int64 res = LoadScript(path, script);
	return res;
}
_int64 ScriptManager::LoadScriptInThread(std::wstring path, ref_count_ptr<ManagedScript> script)
{
    if (path.empty()) { SetError(L"Empty script path"); return -1; }
    auto id=script->GetScriptID();
    {Lock guard(lock_);script->queuedPath_=path;mapScriptLoad_[id]=script;}
    // The queue retains the event through the callback, including nested
    // Loading/Initialize calls. Dropping an unclaimed event also releases it.
    struct ScriptLoad final : FileManager::LoadThreadEvent {
        ScriptCommonDataManager::SharedAccessScope access;
        ScriptLoad(ScriptManager* manager, std::wstring const& path, ref_count_ptr<ManagedScript> const& source)
            : LoadThreadEvent(manager, path, source), access(*source->GetCommonDataManager()) {}
    };
    if (!FileManager::GetBase()->AddLoadThreadEvent(new ScriptLoad(this, path, script))) {
        SetError(L"File loader unavailable");
        Lock guard(lock_);
        mapScriptLoad_.erase(id);
        script->Publish();
        return -1;
    }
    return id;
}
_int64 ScriptManager::LoadScriptInThread(std::wstring path, int type)
{
	ref_count_ptr<ManagedScript> script = Create(type);
	_int64 res = LoadScriptInThread(path, script);
	return res;
}
void ScriptManager::CallFromLoadThread(gstd::ref_count_ptr<gstd::FileManager::LoadThreadEvent> event)
{
    auto script=ref_count_ptr<ManagedScript>::DownCast(event->GetSource());
    if(script==NULL)return;
    std::wstring path;
    {Lock guard(lock_);path.swap(script->queuedPath_);}
    if(path.empty()){if(!script->IsLoad()){SetError(L"Empty script path");script->Publish();}return;}
    _LoadScript(std::move(path), script);
}
void ScriptManager::RequestEventAll(int type, std::span<gstd::value const> listValue)
{
    auto send=[&](auto& listeners){
        for(auto& owner:listeners){
            if(owner->IsEndScript())continue;
            auto keep=owner;
            keep->RequestEvent(type, listValue);
            if (keep->IsError()) return;
        }
    };
    send(listScriptRun_);
    for(auto it=listRelativeManager_.begin();it!=listRelativeManager_.end();){
        auto manager=*it;
        if(manager!=NULL){send(manager->listScriptRun_);++it;}
        else it=listRelativeManager_.erase(it);
    }
}
gstd::value ScriptManager::GetScriptResult(_int64 idScript)
{
	Lock guard(lock_);
	ref_count_ptr<ManagedScript> script = GetScript(idScript);
	if (script != NULL) {
		if (!script->IsLoad() || script->starting_.load(std::memory_order_acquire)) {
			if (auto it = mapClosedScriptResult_.find(idScript); it != mapClosedScriptResult_.end())
				return it->second;
			return {};
		}
		return script->GetResultValue();
	}
	if (auto it = mapClosedScriptResult_.find(idScript); it != mapClosedScriptResult_.end())
		return it->second;
	return {};
}
void ScriptManager::AddRelativeScriptManagerMutual(gstd::ref_count_weak_ptr<ScriptManager> manager1, gstd::ref_count_weak_ptr<ScriptManager> manager2)
{
	manager1->AddRelativeScriptManager(manager2);
	manager2->AddRelativeScriptManager(manager1);
}

/**********************************************************
//ManagedScript
**********************************************************/
namespace {
constexpr auto commonFunctions = ::engine::script::collect_bindings<ManagedScript, gstd::BindingAdapter>();
static_assert(commonFunctions.size() == 13);
}  // namespace
ManagedScript::ManagedScript()
{
	scriptManager_ = NULL;
  _AddFunction<commonFunctions>();

	bLoad_ = false;
}
void ManagedScript::SetScriptManager(ScriptManager* manager)
{
	scriptManager_ = manager;
	mainThreadID_ = scriptManager_->GetMainThreadID();
	idScript_ = scriptManager_->IssueScriptID();
}
gstd::value ManagedScript::RequestEvent(int type, std::span<gstd::value const> listValue)
{
    if(!IsLoad() || starting_.load(std::memory_order_acquire) || !machine_ || (mainThreadID_!=-1 && DWORD(mainThreadID_)!=GetCurrentThreadId()))return {};
    woo::Order::mark(woo::Order::event,type,listValue.size());
    if(bError_ || !machine_->listens())return {};
    return event_.send(type,listValue,valueRes_,[&]{
        machine_->notify();
        if (machine_->get_error()) { _RaiseErrorFromMachine(); scriptManager_->SetError(GetErrorMessage()); }
    });

}

//STG制御共通関数：スクリプト操作
double ManagedScript::Func_LoadScript(std::wstring path) {
  ScriptManager* scriptManager = scriptManager_;

  int                          type   = GetScriptType();
  ref_count_ptr<ManagedScript> target = scriptManager->Create(type);
  target->scriptParam_                = scriptParam_;

  _int64 res = scriptManager->LoadScript(path, target);
  if (res < 0) RaiseError(scriptManager->LoadError());
  return res;
}

double ManagedScript::Func_LoadScriptInThread(std::wstring path) {
  ScriptManager* scriptManager = scriptManager_;

  int                          type   = GetScriptType();
  ref_count_ptr<ManagedScript> target = scriptManager->Create(type);
  target->scriptParam_                = scriptParam_;
  _int64 res                          = scriptManager->LoadScriptInThread(path, target);
  if (res < 0) RaiseError(scriptManager->LoadError());
  return res;
}

void ManagedScript::Func_StartScript(std::int64_t idScript) {
  ScriptManager* scriptManager = scriptManager_;

  scriptManager->StartScript(idScript);
  if (scriptManager->IsError()) RaiseError(scriptManager->LoadError());
}

void ManagedScript::Func_CloseScript(std::int64_t idScript) {
  ScriptManager* scriptManager = scriptManager_;

  scriptManager->CloseScript(idScript);
}

bool ManagedScript::Func_IsCloseScript(std::int64_t idScript) {
  ScriptManager* scriptManager = scriptManager_;

  bool res = scriptManager->IsCloseScript(idScript);
  return res;
}

double ManagedScript::Func_GetOwnScriptID() {
  _int64 res = GetScriptID();
  return res;
}

double ManagedScript::Func_GetEventType() {
  int res = event_.type;
  return res;
}

gstd::value ManagedScript::Func_GetEventArgument(int index) {
  if (index < 0 || index >= event_.args.size()) { RaiseError(L"Invalid script argument index"); return {}; }
  return event_.args[index];
}

void ManagedScript::Func_SetScriptArgument(std::int64_t idScript, double index, gstd::value const& argument) {
  ScriptManager* scriptManager = scriptManager_;

  ref_count_ptr<ManagedScript> target = scriptManager->GetScript(idScript);
  if (target == NULL) return;

  if (!(index >= 0 && index < INT_MAX)) return RaiseError(L"Invalid script argument index.");
  target->SetArgumentValue(argument, int(index));
}

gstd::value ManagedScript::Func_GetScriptResult(std::int64_t idScript) {
  ScriptManager* scriptManager = scriptManager_;

  gstd::value res = scriptManager->GetScriptResult(idScript);
  return res;
}

void ManagedScript::Func_SetAutoDeleteObject(bool bAutoDelete) { SetAutoDeleteObject(bAutoDelete); }

gstd::value ManagedScript::Func_NotifyEvent(std::int64_t idScript, int type, gstd::value const& argument) {
  if (!CheckRunInMainThread()) return {};
  ScriptManager* scriptManager = scriptManager_;

  ref_count_ptr<ManagedScript> target = scriptManager->GetScript(idScript);

  if (target == NULL) return value();

  // A nested call can grow the VM stack. Keep an owning copy on this stack.
  auto arg = argument;
  return target->RequestEvent(type, {&arg, 1});
}

void ManagedScript::Func_NotifyEventAll(int type, gstd::value const& argument) {
  if (!CheckRunInMainThread()) return;

  ScriptManager* scriptManager = scriptManager_;

  auto arg = argument;
  scriptManager->RequestEventAll(type, {&arg, 1});
}
