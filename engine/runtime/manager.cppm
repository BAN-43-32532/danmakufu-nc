export module dnc.engine.runtime.manager;
import std;
import dnc.engine.callback;
import dnc.engine.world;
import dnc.engine.script.vm;
import dnc.engine.script.adapter;
import dnc.engine.runtime.vfs_host;
export import dnc.engine.runtime.client;

export namespace engine::runtime {
template<class Script>
struct ScriptHooks {
  using Ref = std::shared_ptr<Script>;

  static auto id(Ref const& s) { return s->GetScriptID(); }

  static auto type(Ref const& s) { return s->GetScriptType(); }

  static auto loaded(Ref const& s) { return s->IsLoad(); }

  static auto ended(Ref const& s) { return s->IsEndScript(); }

  static auto result(Ref const& s) { return s->GetResultValue(); }

  static void end(Ref const& s) { s->SetEndScript(); }

  static void wait(Ref const& s) { s->bLoad_.wait(false, std::memory_order_acquire); }

  static void publish(Ref const& s) { s->Publish(); }

  static void starting(Ref const& s, bool active) { s->starting_.store(active, std::memory_order_release); }

  static bool initializing(Ref const& s) { return s->starting_.load(std::memory_order_acquire); }

  static bool needs_cleanup(Ref const& s) { return s->IsAutoDeleteObject() && s->GetObjectManager() != nullptr; }

  static void defer_cleanup(Ref const& s) { s->RequestObjectDelete(); }
};

template<class Script, class Host>
class ScriptManagerCore {
 protected:
  using Owner = std::shared_ptr<Script>;
  ScriptManagerHost<Owner, ScriptHooks<Script>, std::list<Owner>> group_{script::CompiledScript::script_sequence()};
  decltype(group_.table())                                        registry_ = group_.table();

 private:
  struct PendingLoad {
    std::shared_ptr<std::remove_reference_t<decltype(registry_)>> table;
    Owner                                                         owner;
    std::uint64_t                                                 ticket{};

    PendingLoad(ScriptManagerCore& manager, Owner const& script, std::wstring const& path):
      table(manager.group_.pin_registry()), owner(script), ticket(table->enqueue(owner, path)) {}

    PendingLoad(PendingLoad const&)            = delete;
    PendingLoad(PendingLoad&&)                 = delete;
    PendingLoad& operator=(PendingLoad const&) = delete;
    PendingLoad& operator=(PendingLoad&&)      = delete;

    ~PendingLoad() {
      if (ticket) table->cancel_pending(owner, ticket);
    }
  };

  VfsHost*      files_{};
  void          (*error_)(std::wstring const&){};
  std::uint64_t thread_ = client_thread_id();

  auto host() noexcept -> Host& { return static_cast<Host&>(*this); }

 public:
  static constexpr int ID_INVALID = -1;

  explicit ScriptManagerCore(ClientServices services): files_(services.files), error_(services.error) {
    if (files_) {
      files_->subscribe(this);
      group_.cancel.emplace([this] {
        files_->unsubscribe(this);
        files_->wait();
      });
    }
  }

  ~ScriptManagerCore() {
    group_.stop_loading();
    group_.detach();
  }

  ScriptManagerCore(ScriptManagerCore const&)            = delete;
  ScriptManagerCore(ScriptManagerCore&&)                 = delete;
  ScriptManagerCore& operator=(ScriptManagerCore const&) = delete;
  ScriptManagerCore& operator=(ScriptManagerCore&&)      = delete;

  [[nodiscard]] std::uint64_t GetMainThreadID() const noexcept { return thread_; }

  [[nodiscard]] auto IssueScriptID() { return registry_.issue(); }

  [[nodiscard]] auto GetScript(std::int64_t id) { return registry_.find(id); }

  void Work(int type) {
    group_.dispatch(type, [&](std::wstring message) { host().SetError(std::move(message)); });
  }

  void StartScript(std::int64_t id) {
    group_.start_script(id, client_thread_id() != thread_, [&](std::wstring const& path, Owner const& script) {
      LoadScript(path, script);
    }, [&](std::wstring message) { host().SetError(std::move(message)); });
  }

  void CloseScript(std::int64_t id) {
    for (auto const& item: registry_.close(id, thread_ == client_thread_id())) group_.cleanup(item);
  }

  void CloseScriptOnType(int type) {
    for (auto const& item: registry_.close_type(type, thread_ == client_thread_id())) group_.cleanup(item);
  }

  [[nodiscard]] bool IsCloseScript(std::int64_t id) { return registry_.closed(id); }

  [[nodiscard]] bool IsHasCloseScliptWork() { return registry_.has_closing(); }

  [[nodiscard]] auto LoadError() { return registry_.error(); }

  [[nodiscard]] auto GetAllScriptThreadCount() {
    return group_.threads([](Owner const& item) { return item->GetThreadCount(); });
  }

  void TerminateScriptAll(std::wstring const& message) {
    group_.terminate([&](Owner const& item) { item->Terminate(message); });
  }

  auto LoadScript(std::wstring const& path, Owner const& script) {
    return group_.load_script(path, script, [&](std::wstring error) {
      if (error_) error_(error);
      host().SetError(std::move(error));
    });
  }

  auto LoadScript(std::wstring const& path, int type) { return LoadScript(path, host().Create(type)); }

  auto LoadScriptInThread(std::wstring const& path, Owner const& script) -> std::int64_t {
    if (!script || !script->GetCommonDataManager()) return -1;
    if (path.empty()) {
      host().SetError(L"Empty script path");
      return -1;
    }
    auto id      = script->GetScriptID();
    auto pending = std::make_unique<PendingLoad>(*this, script, path);
    auto scope   = std::make_unique<ScriptCommonDataManager::SharedAccessScope>(*script->GetCommonDataManager());
    if (
      !files_
      || !files_->post(this, Callback<void()>{[this, script, scope = std::move(scope), load = std::move(pending)] {
      auto source = load->table->claim(script->GetScriptID(), {std::exchange(load->ticket, 0)});
      if (!source.empty()) LoadScript(source, script);
    }})
    ) {
      host().SetError(L"File loader unavailable");
      return -1;
    }
    return id;
  }

  auto LoadScriptInThread(std::wstring const& path, int type) { return LoadScriptInThread(path, host().Create(type)); }

  void RequestEventAll(int type, std::span<value const> args = {}) { group_.notify(type, args); }

  [[nodiscard]] value GetScriptResult(std::int64_t id) { return registry_.result(id); }

  static void AddRelativeScriptManagerMutual(auto const& first, auto const& second) {
    if (first != nullptr && second != nullptr) first->group_.mutual(first->group_, second->group_);
  }
};

template<class Base, class Manager>
class ManagedClient: public Base {
  friend struct ScriptHooks<ManagedClient>;

 protected:
  Manager*             scriptManager_{};
  int                  typeScript_{};
  std::atomic<bool>    bLoad_{}, starting_{}, bEndScript_{}, pendingObjectDelete_{}, bAutoDeleteObject_{};
  world::Events<value> event_{};

  void Publish() {
    bLoad_.store(true, std::memory_order_release);
    bLoad_.notify_all();
  }

 public:
  static constexpr int TYPE_ALL = -1;

  ManagedClient() { this->template add_function<bindings>(); }

  explicit ManagedClient(runtime::ClientServices services): Base(services) { this->template add_function<bindings>(); }

  void SetScriptManager(Manager* manager) {
    scriptManager_ = manager;
    if (!manager) return;
    this->mainThreadID_ = manager->GetMainThreadID();
    this->idScript_     = manager->IssueScriptID();
  }

  int GetScriptType() { return typeScript_; }

  bool IsLoad() { return bLoad_; }

  bool IsEndScript() { return bEndScript_.load(std::memory_order_acquire); }

  void SetEndScript() { bEndScript_.store(true, std::memory_order_release); }

  bool IsAutoDeleteObject() { return bAutoDeleteObject_.load(std::memory_order_acquire); }

  void SetAutoDeleteObject(bool bEneble) { bAutoDeleteObject_.store(bEneble, std::memory_order_release); }

  void RequestObjectDelete() { pendingObjectDelete_.store(true, std::memory_order_release); }

  bool TakeObjectDelete() { return pendingObjectDelete_.exchange(false, std::memory_order_acq_rel); }

  value RequestEvent(int type, std::span<value const> args = {}) {
    if (
      !IsLoad()
      || starting_.load(std::memory_order_acquire)
      || !this->machine_
      || (this->mainThreadID_ != 0 && this->mainThreadID_ != client_thread_id())
    )
      return {};
    if (auto mark = this->client_ports().event) mark(type, args.size());
    if (this->bError_ || !this->machine_->listens()) return {};
    return event_.send(type, args, this->valueRes_, [&] {
      this->machine_->notify();
      if (this->machine_->get_error()) {
        this->report_machine_error();
        if (scriptManager_) scriptManager_->SetError(this->GetErrorMessage());
      }
    });
  }

 private:
  double load(std::wstring const& path, bool worker) {
    if (!scriptManager_) return -1.;
    auto target = scriptManager_->Create(GetScriptType());
    if (!target) return -1.;
    auto const id =
      worker ? scriptManager_->LoadScriptInThread(path, target) : scriptManager_->LoadScript(path, target);
    if (id < 0) this->RaiseError(scriptManager_->LoadError());
    return static_cast<double>(id);
  }

 public:
  double Func_LoadScript(std::wstring path) { return load(path, false); }

  double Func_LoadScriptInThread(std::wstring path) { return load(path, true); }

  void Func_StartScript(std::int64_t id) {
    if (scriptManager_) {
      scriptManager_->StartScript(id);
      if (scriptManager_->IsError()) this->RaiseError(scriptManager_->LoadError());
    }
  }

  void Func_CloseScript(std::int64_t id) {
    if (scriptManager_) scriptManager_->CloseScript(id);
  }

  bool Func_IsCloseScript(std::int64_t id) { return !scriptManager_ || scriptManager_->IsCloseScript(id); }

  double Func_GetOwnScriptID() { return static_cast<double>(this->GetScriptID()); }

  double Func_GetEventType() { return event_.type; }

  value Func_GetEventArgument(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= event_.args.size()) {
      this->RaiseError(L"Invalid script argument index");
      return {};
    }
    return event_.args[static_cast<std::size_t>(index)];
  }

  struct SetScriptArgumentArgs {
    using Signature = script::Parameters<std::int64_t, double, value const&>;
    std::int64_t id{};
    double       index{};
    value const& argument;
  };

  void Func_SetScriptArgument(SetScriptArgumentArgs params) {
    auto const& [id, index, argument] = params;
    if (!scriptManager_) return;
    auto target = scriptManager_->GetScript(id);
    if (!target) return;
    if (!(index >= 0 && index < std::numeric_limits<int>::max()))
      return this->RaiseError(L"Invalid script argument index.");
    target->SetArgumentValue(argument, static_cast<int>(index));
  }

  value Func_GetScriptResult(std::int64_t id) { return scriptManager_ ? scriptManager_->GetScriptResult(id) : value{}; }

  void Func_SetAutoDeleteObject(bool enable) { SetAutoDeleteObject(enable); }

  struct NotifyEventArgs {
    using Signature = script::Parameters<std::int64_t, int, value const&>;
    std::int64_t id{};
    int          type{};
    value const& argument;
  };

  value Func_NotifyEvent(NotifyEventArgs params) {
    auto const& [id, type, argument] = params;
    if (!scriptManager_ || !this->CheckRunInMainThread()) return {};
    auto target = scriptManager_->GetScript(id);
    if (!target) return {};
    auto arg = argument;
    return target->RequestEvent(type, {&arg, 1});
  }

  void Func_NotifyEventAll(int type, value const& argument) {
    if (!scriptManager_ || !this->CheckRunInMainThread()) return;
    auto arg = argument;
    scriptManager_->RequestEventAll(type, {&arg, 1});
  }

  static constexpr std::array bindings{
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_LoadScript>(
      "LoadScript",
      &ManagedClient::Func_LoadScript
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_LoadScriptInThread>(
      "LoadScriptInThread",
      &ManagedClient::Func_LoadScriptInThread
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_StartScript>(
      "StartScript",
      &ManagedClient::Func_StartScript
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_CloseScript>(
      "CloseScript",
      &ManagedClient::Func_CloseScript
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_IsCloseScript>(
      "IsCloseScript",
      &ManagedClient::Func_IsCloseScript,
      true
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_GetOwnScriptID>(
      "GetOwnScriptID",
      &ManagedClient::Func_GetOwnScriptID,
      true
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_GetEventType>(
      "GetEventType",
      &ManagedClient::Func_GetEventType,
      true
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_GetEventArgument>(
      "GetEventArgument",
      &ManagedClient::Func_GetEventArgument,
      true
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_SetScriptArgument>(
      "SetScriptArgument",
      &ManagedClient::Func_SetScriptArgument
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_GetScriptResult>(
      "GetScriptResult",
      &ManagedClient::Func_GetScriptResult
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_SetAutoDeleteObject>(
      "SetAutoDeleteObject",
      &ManagedClient::Func_SetAutoDeleteObject,
      true
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_NotifyEvent>(
      "NotifyEvent",
      &ManagedClient::Func_NotifyEvent
    ),
    script::DxAdapter::bind<ManagedClient, &ManagedClient::Func_NotifyEventAll>(
      "NotifyEventAll",
      &ManagedClient::Func_NotifyEventAll
    )
  };
};
}  // namespace engine::runtime
