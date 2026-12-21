#include "ScriptManager.hpp"
import std;
#include "../gstd/Order.hpp"

using namespace gstd;
using namespace directx;

/**********************************************************
//ScriptManager
**********************************************************/
struct directx::ScriptHooks {
    using Ref=ref_count_ptr<ManagedScript>;
    static auto id(Ref const& s){return s->GetScriptID();}
    static auto type(Ref const& s){return s->GetScriptType();}
    static auto loaded(Ref const& s){return s->IsLoad();}
    static auto ended(Ref const& s){return s->IsEndScript();}
    static auto result(Ref const& s){return s->GetResultValue();}
    static void end(Ref const& s){s->SetEndScript();}
    static void wait(Ref const& s){s->bLoad_.wait(false,std::memory_order_acquire);}
    static void publish(Ref const& s){s->Publish();}
    static void starting(Ref const& s,bool active){s->starting_.store(active,std::memory_order_release);}
    static bool initializing(Ref const& s){return s->starting_.load(std::memory_order_acquire);}
    static bool needs_cleanup(Ref const& s){return s->IsAutoDeleteObject() && s->GetObjectManager()!=NULL;}
    static void defer_cleanup(Ref const& s){s->RequestObjectDelete();}
};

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
    registry_.work(targetType,[&](Owner const& script,bool ending){
        if(ending && script->TakeObjectDelete() && script->GetObjectManager()!=NULL)
            script->GetObjectManager()->DeleteObjectByScriptID(script->GetScriptID());
        auto event=ending?"Finalize":"MainLoop";
        if(!script->IsEventExists(event)||script->Run(event))return true;
        SetError(script->GetErrorMessage());
        return false;
    });
}
void ScriptManager::Render()
{
	//ここではオブジェクトの描画を行わない。
}
ref_count_ptr<ManagedScript> ScriptManager::GetScript(_int64 id)
{
    return registry_.find(id);
}
void ScriptManager::StartScript(_int64 id){
    registry_.start(id,GetCurrentThreadId()!=DWORD(mainThreadID_),
        [&](std::wstring path,Owner const& script){_LoadScript(std::move(path),script);},
        [&](Owner const& script){
            if(script->IsEventExists("Initialize")&&!script->Run("Initialize"))SetError(script->GetErrorMessage());
            return !script->IsError();
        });
}
void ScriptManager::CloseScript(_int64 id){
    for(auto const& script:registry_.close(id,mainThreadID_==-1||DWORD(mainThreadID_)==GetCurrentThreadId()))
        script->GetObjectManager()->DeleteObjectByScriptID(script->GetScriptID());
}
void ScriptManager::CloseScriptOnType(int type){
    for(auto const& script:registry_.close_type(type,mainThreadID_==-1||DWORD(mainThreadID_)==GetCurrentThreadId()))
        script->GetObjectManager()->DeleteObjectByScriptID(script->GetScriptID());
}
bool ScriptManager::IsCloseScript(_int64 id){return registry_.closed(id);}
int ScriptManager::GetAllScriptThreadCount(){
    int result=0;
    for(auto const& script:listScriptRun_)result+=script->GetThreadCount();
    return result;
}
void ScriptManager::TerminateScriptAll(std::wstring message){
    for(auto const& script:listScriptRun_)script->Terminate(message);
}
_int64 ScriptManager::_LoadScript(std::wstring path, ref_count_ptr<ManagedScript> script)
{
    auto id=script->GetScriptID();
    bool ok = script->SetSourceFromFile(path) && script->Compile()
        && (!script->IsEventExists("Loading") || script->Run("Loading"));
    if (!ok) {
        Logger::WriteError(script->GetErrorMessage());
        SetError(script->GetErrorMessage());
    }
    registry_.publish(script,ok);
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
    registry_.enqueue(script,path);
    // The queue retains the event through the callback, including nested
    // Loading/Initialize calls. Dropping an unclaimed event also releases it.
    struct ScriptLoad final : FileManager::LoadThreadEvent {
        ScriptCommonDataManager::SharedAccessScope access;
        ScriptLoad(ScriptManager* manager, std::wstring const& path, ref_count_ptr<ManagedScript> const& source)
            : LoadThreadEvent(manager, path, source), access(*source->GetCommonDataManager()) {}
    };
    if (!FileManager::GetBase()->AddLoadThreadEvent(new ScriptLoad(this, path, script))) {
        SetError(L"File loader unavailable");
        registry_.publish(script,false);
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
    auto path=registry_.claim(script->GetScriptID());
    if(path.empty())return;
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
    return registry_.result(idScript);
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
