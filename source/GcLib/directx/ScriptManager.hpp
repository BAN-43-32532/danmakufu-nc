#ifndef __DIRECTX_SCRIPTMANAGER__
#define __DIRECTX_SCRIPTMANAGER__

#include "DxScript.hpp"

namespace directx {

class ManagedScript;
/**********************************************************
//ScriptManager
**********************************************************/
class ScriptManager : public gstd::FileManager::LoadThreadListener {
public:
	enum {
		MAX_CLOSED_SCRIPT_RESULT = 100,
		ID_INVALID = -1,
	};

public:
	ScriptManager();
	virtual ~ScriptManager();
	virtual void Work();
	virtual void Work(int targetType);
	virtual void Render();

	virtual void SetError(std::wstring error) { gstd::Lock guard(lock_); error_ = error; }
	virtual bool IsError() { gstd::Lock guard(lock_); return !error_.empty(); }
	std::wstring LoadError() { gstd::Lock guard(lock_); return error_; }

	int GetMainThreadID() { return mainThreadID_; }
	_int64 IssueScriptID()
	{
		{
			gstd::Lock lock(lock_);
			return sequence_?++*sequence_:++localId_;
		}
	}

	gstd::ref_count_ptr<ManagedScript> GetScript(_int64 id);
	void StartScript(_int64 id);
	void CloseScript(_int64 id);
	void CloseScriptOnType(int type);
	bool IsCloseScript(_int64 id);
	int IsHasCloseScliptWork() { return bHasCloseScriptWork_; }
	int GetAllScriptThreadCount();
	void TerminateScriptAll(std::wstring message);

	_int64 LoadScript(std::wstring path, gstd::ref_count_ptr<ManagedScript> script);
	_int64 LoadScript(std::wstring path, int type);
	_int64 LoadScriptInThread(std::wstring path, gstd::ref_count_ptr<ManagedScript> script);
	_int64 LoadScriptInThread(std::wstring path, int type);
	virtual void CallFromLoadThread(gstd::ref_count_ptr<gstd::FileManager::LoadThreadEvent> event);

	virtual gstd::ref_count_ptr<ManagedScript> Create(int type) = 0;
	virtual void RequestEventAll(int type, std::span<gstd::value const> listValue = {});
	gstd::value GetScriptResult(_int64 idScript);
	void AddRelativeScriptManager(gstd::ref_count_weak_ptr<ScriptManager> manager) { listRelativeManager_.push_back(manager); }
	static void AddRelativeScriptManagerMutual(gstd::ref_count_weak_ptr<ScriptManager> manager1, gstd::ref_count_weak_ptr<ScriptManager> manager2);

protected:
	gstd::CriticalSection lock_;
	std::atomic<std::int64_t>* sequence_ = gstd::script_engine::script_sequence();
    _int64 localId_{};
	bool bHasCloseScriptWork_;

	std::wstring error_;
	std::map<_int64, gstd::ref_count_ptr<ManagedScript>> mapScriptLoad_;
	std::list<gstd::ref_count_ptr<ManagedScript>> listScriptRun_, ready_, startingScripts_;
	std::map<_int64, gstd::value> mapClosedScriptResult_;
	std::list<gstd::ref_count_weak_ptr<ScriptManager>> listRelativeManager_;

	int mainThreadID_;

	_int64 _LoadScript(std::wstring path, gstd::ref_count_ptr<ManagedScript> script);
};

/**********************************************************
	//ManagedScript
	**********************************************************/
class ManagedScriptParameter {
public:
	ManagedScriptParameter() {}
	virtual ~ManagedScriptParameter() {}
};
class ManagedScript : public DxScript, public gstd::FileManager::LoadObject {
	friend ScriptManager;

public:
	enum {
		TYPE_ALL = -1,
	};

public:
	ManagedScript();
	virtual void SetScriptManager(ScriptManager* manager);
	virtual void SetScriptParameter(gstd::ref_count_ptr<ManagedScriptParameter> param) { scriptParam_ = param; }
	gstd::ref_count_ptr<ManagedScriptParameter> GetScriptParameter() { return scriptParam_; }

	int GetScriptType() { return typeScript_; }
	bool IsLoad() { return bLoad_; }
	bool IsEndScript() { return bEndScript_.load(std::memory_order_acquire); }
	void SetEndScript() { bEndScript_.store(true, std::memory_order_release); }
	bool IsAutoDeleteObject() { return bAutoDeleteObject_.load(std::memory_order_acquire); }
	void SetAutoDeleteObject(bool bEneble) { bAutoDeleteObject_.store(bEneble, std::memory_order_release); }
	void RequestObjectDelete() { pendingObjectDelete_.store(true, std::memory_order_release); }
	bool TakeObjectDelete() { return pendingObjectDelete_.exchange(false, std::memory_order_acq_rel); }

	gstd::value RequestEvent(int type, std::span<gstd::value const> listValue = {});

  using ScriptFn = ::engine::script::ScriptFn;
  [[=ScriptFn{"LoadScript"}]] double Func_LoadScript(std::wstring path);
  [[=ScriptFn{"LoadScriptInThread"}]] double Func_LoadScriptInThread(std::wstring path);
  [[=ScriptFn{"StartScript"}]] void Func_StartScript(std::int64_t idScript);
  [[=ScriptFn{"CloseScript"}]] void Func_CloseScript(std::int64_t idScript);
  [[=ScriptFn{"IsCloseScript", true}]] bool Func_IsCloseScript(std::int64_t idScript);
  [[=ScriptFn{"GetOwnScriptID", true}]] double Func_GetOwnScriptID();
  [[=ScriptFn{"GetEventType", true}]] double Func_GetEventType();
  [[=ScriptFn{"GetEventArgument", true}]] gstd::value Func_GetEventArgument(int index);
  [[=ScriptFn{"SetScriptArgument"}]] void Func_SetScriptArgument(std::int64_t idScript, double index, gstd::value const& argument);
  [[=ScriptFn{"GetScriptResult"}]] gstd::value Func_GetScriptResult(std::int64_t idScript);
  [[=ScriptFn{"SetAutoDeleteObject", true}]] void Func_SetAutoDeleteObject(bool bAutoDelete);
  [[=ScriptFn{"NotifyEvent"}]] gstd::value Func_NotifyEvent(std::int64_t idScript, int type, gstd::value const& argument);
  [[=ScriptFn{"NotifyEventAll"}]] void Func_NotifyEventAll(int type, gstd::value const& argument);

protected:
	ScriptManager* scriptManager_;

	int typeScript_;
	gstd::ref_count_ptr<ManagedScriptParameter> scriptParam_;
	std::atomic<bool> bLoad_{}, starting_{};
    std::wstring queuedPath_;
    DWORD loader_{};
    void Publish(){bLoad_.store(true,std::memory_order_release);bLoad_.notify_all();}
	std::atomic<bool> bEndScript_{}, pendingObjectDelete_{}, bAutoDeleteObject_{};

	engine::world::Events<gstd::value> event_;
};

} // namespace directx

#endif
