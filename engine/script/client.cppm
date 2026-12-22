export module dnc.engine.script.client;
import std;
import dnc.engine.script;
import dnc.engine.script.vm;
import dnc.engine.script.host;
import dnc.engine.core.callback;
import dnc.engine.script.dialect;
import dnc.engine.core.record;
import dnc.engine.sim.world;
import dnc.engine.session.vfs_host;
import dnc.engine.script.native;
import dnc.engine.core.types;
import dnc.engine.core.runtime;

// --- merged from engine/script/adapter.cppm ---

export namespace engine::script {
template<class T>
[[nodiscard]] constexpr auto number(double v) noexcept -> T {
  if constexpr (std::same_as<T, bool>) return v != 0;
  else if constexpr (std::is_arithmetic_v<T>) {
    if (
      !std::isfinite(v)
      || v < static_cast<long double>(std::numeric_limits<T>::lowest())
      || v > static_cast<long double>(std::numeric_limits<T>::max())
    )
      return {};
  }
  return static_cast<T>(v);
}

template<int Number>
constexpr auto dx_constant(std::string_view name) -> NativeFunction {
  return {
    name,
    LiteralBinding{[](VirtualMachine* vm, int, ScriptValue const*) {
    return ScriptValue(vm->get_engine()->get_real_type(), static_cast<double>(Number));
  }, Number},
    0
  };
}

template<class... Args>
struct Parameters {};

struct ScriptString {
  ScriptValue cell;
};

struct DxAdapter {
  [[nodiscard]] static bool has_objects(auto& host) noexcept { return host.objManager_ != nullptr; }

  static constexpr unsigned max_direct_args = ::engine::script::max_direct_args;
  using Entry                               = NativeFunction;
  using Kind                                = ::engine::script::Kind;

  template<class T>
  static constexpr bool scalar = std::is_same_v<T, double>
                              || std::is_same_v<T, float>
                              || std::is_same_v<T, int>
                              || std::is_same_v<T, unsigned>
                              || std::is_same_v<T, std::int64_t>
                              || std::is_same_v<T, bool>;

  template<class T>
  static consteval auto kind() -> Kind {
    if constexpr (std::is_same_v<T, bool>) return Kind::boolean;
    else if constexpr (scalar<T>) return Kind::real;
    else if constexpr (std::is_void_v<T> || std::is_same_v<T, ScriptValue>) return Kind::empty;
    else return Kind::array;
  }

  template<class T>
  static decltype(auto) decode(ScriptValue const& arg) {
    if constexpr (std::is_same_v<T, ScriptValue const&>) return (arg);
    else if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::wstring>) return arg.as_string();
    else if constexpr (std::is_same_v<T, bool>) return arg.as_boolean();
    else {
      static_assert(scalar<T>);
      return number<T>(arg.as_real());
    }
  }

  template<class Host, class T>
  static auto encode(VirtualMachine& vm, T result) -> ScriptValue {
    if constexpr (std::is_same_v<T, ScriptString>) return std::move(result.cell);
    else if constexpr (std::is_same_v<T, ScriptValue>) return result;
    else if constexpr (std::is_same_v<T, bool>) return ScriptValue(vm.get_engine()->get_boolean_type(), result);
    else if constexpr (scalar<T>) return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(result));
    else if constexpr (std::is_same_v<T, std::wstring>) return ScriptValue(vm.get_engine()->get_string_type(), result);
    else if constexpr (std::is_same_v<T, std::vector<double>>)
      return static_cast<Host*>(vm.data)->CreateRealArrayValue(result);
    else if constexpr (std::is_same_v<T, std::vector<ScriptValue>>)
      return static_cast<Host*>(vm.data)->CreateValueArrayValue(result);
    else return static_cast<Host*>(vm.data)->CreateStringArrayValue(result);
  }

  template<class Host, auto fn, class Owner, class R, class... Args>
  struct Thunk {
    template<class T>
    static constexpr bool     context  = std::is_same_v<T, Host&> || std::is_same_v<T, VirtualMachine&>;
    static constexpr unsigned contexts = (0u + ... + unsigned(context<Args>));
    static constexpr unsigned arity    = sizeof...(Args) - contexts;

    template<class T, std::size_t I, class Input>
    static decltype(auto) argument(void* owner, VirtualMachine* vm, Input const* args) {
      static_assert(context<T> == (I < contexts), "Context parameters must precede script arguments");
      if constexpr (std::is_same_v<T, Host&>) return *static_cast<Host*>(owner);
      else if constexpr (std::is_same_v<T, VirtualMachine&>) {
        if constexpr (std::is_same_v<Input, ScriptValue>) return *vm;
        else return *static_cast<Host*>(owner)->machine_;
      } else if constexpr (std::is_same_v<Input, ScriptValue>) return decode<T>(args[I - contexts]);
      else return number<T>(args[I - contexts]);
    }

    template<class Input, std::size_t... I>
    static auto invoke(void* owner, VirtualMachine* vm, Input const* args, std::index_sequence<I...>) -> R {
      if constexpr (requires {
                      (static_cast<Owner*>(static_cast<Host*>(owner))->*fn)(argument<Args, I>(owner, vm, args)...);
                    })
        return (static_cast<Owner*>(static_cast<Host*>(owner))->*fn)(argument<Args, I>(owner, vm, args)...);
      else return (static_cast<Owner*>(static_cast<Host*>(owner))->*fn)({argument<Args, I>(owner, vm, args)...});
    }

    static auto boxed(VirtualMachine* vm, int, ScriptValue const* args) -> ScriptValue {
      if constexpr (std::is_void_v<R>) {
        invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
        return {};
      } else if constexpr (std::is_same_v<R, ScriptValue>) {
        return invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
      } else {
        auto result = invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
        if (vm->get_error()) return {};
        if constexpr (std::is_trivially_copyable_v<R>) return encode<Host>(*vm, result);
        else return encode<Host>(*vm, std::move(result));
      }
    }

    static auto direct(void* owner, double const* args) -> double {
      if constexpr (std::is_void_v<R>) {
        invoke(owner, nullptr, args, std::index_sequence_for<Args...>{});
        return 0.;
      } else return static_cast<double>(invoke(owner, nullptr, args, std::index_sequence_for<Args...>{}));
    }
  };

  template<class Host, auto fn, class Owner, class R, class... Inputs>
  static consteval auto
  bind(std::string_view name, R (Owner::*)(Inputs...), bool leaf = false, NumericBinding numeric = NumericBinding::none)
    -> Entry {
    if constexpr (sizeof...(Inputs) == 1 && (requires { typename std::remove_cvref_t<Inputs>::Signature; } && ...))
      return describe<Host, fn, Owner, R>(name, leaf, numeric, typename std::remove_cvref_t<Inputs>::Signature{}...);
    else return describe<Host, fn, Owner, R>(name, leaf, numeric, Parameters<Inputs...>{});
  }

  template<class Host, auto fn, class Owner, class R, class... Args>
  static consteval auto describe(std::string_view name, bool leaf, NumericBinding numeric, Parameters<Args...>)
    -> Entry {
    using Call = Thunk<Host, fn, Owner, R, Args...>;
    Entry entry(name, Call::boxed, Call::arity, numeric);
    entry.leaf        = leaf;
    entry.effects     = api_effects(name, leaf, numeric);
    entry.return_kind = kind<R>();
    if constexpr (
      Call::arity <= max_direct_args
      && ((Call::template context<Args> || scalar<Args>) && ...)
      && (std::is_void_v<R> || scalar<R>)
    )
      if (leaf && numeric == NumericBinding::none) entry.direct = Call::direct;
    return entry;
  }
};
}  // namespace engine::script

// --- merged from engine/script/client.cppm ---

export namespace engine::script {
struct SourceStamp {
  bool          manifest{};
  std::uint64_t root_digest{}, bindings{}, seed{};
  unsigned      root_size{};
  int           root_lines{};
  Expansion     dependencies;
};

template<class Handle>
class CompilationCache {
  std::mutex                                  mutex_;
  std::map<std::wstring, Handle, std::less<>> compiled_;

 public:
  void clear() {
    decltype(compiled_) retired;
    std::scoped_lock    lock(mutex_);
    compiled_.swap(retired);
  }

  void publish(std::wstring name, Handle data) {
    std::scoped_lock lock(mutex_);
    std::swap(compiled_[std::move(name)], data);
  }

  [[nodiscard]] Handle find(std::wstring_view name, std::uint64_t signature) {
    std::scoped_lock lock(mutex_);
    auto             it = compiled_.find(name);
    if (it == compiled_.end() || it->second == Handle{} || it->second->bindings != signature) return {};
    return it->second;
  }
};

struct Compilation {
  std::uint64_t      digest{};
  bool               hit{}, force_text{};
  [[nodiscard]] bool verify(SourceStamp const& saved, IncludeCallbacks callbacks, std::uint64_t hash) const;
  [[nodiscard]] bool compile(
    SourceStamp&                  unit,
    std::uint64_t                 bindings,
    std::function_ref<bool(bool)> expand,
    std::function_ref<bool()>     build
  );
};

class Execution {
  std::unique_ptr<VirtualMachine> machine_;

 public:
  void reset() noexcept { machine_.reset(); }

  [[nodiscard]] VirtualMachine* get() const noexcept { return machine_.get(); }

  [[nodiscard]] bool attach(CompiledScript* code, void* context);
  [[nodiscard]] bool run(std::optional<std::string_view> event = {});
  void               pause(bool paused);
};

[[nodiscard]] std::wstring error_source(std::span<char const> bytes, int line);

// The registry outlives an in-flight notification, but links never own managers.
template<class Owner, class Cell, class Hooks, class Run = std::vector<Owner>>
class ScriptGroup {
  using Registry = ScriptRegistry<Owner, Cell, Hooks, Run>;

  struct Node {
    Registry          table;
    std::atomic<bool> attached{true}, paused{};

    explicit Node(std::atomic<std::int64_t>* ids): table(ids) {}
  };

  std::shared_ptr<Node>            node_;
  std::vector<std::weak_ptr<Node>> links_;

  static void deliver(std::shared_ptr<Node> const& node, auto& send) {
    if (!node || !node->attached || node->paused) return;
    auto& live     = node->table.running();
    // Keep owners alive across nested broadcasts, including self-close.
    auto  snapshot = std::vector<Owner>(std::from_range, live);
    for (auto const& owner: snapshot) {
      if (!node->attached || node->paused) break;
      if (!Hooks::ended(owner) && !send(owner)) break;
    }
  }

 public:
  explicit ScriptGroup(std::atomic<std::int64_t>* ids = nullptr): node_(std::make_unique<Node>(ids)) {}

  ScriptGroup(ScriptGroup const&)                    = delete;
  ScriptGroup(ScriptGroup&&)                         = delete;
  auto operator=(ScriptGroup const&) -> ScriptGroup& = delete;
  auto operator=(ScriptGroup&&) -> ScriptGroup&      = delete;

  ~ScriptGroup() { detach(); }

  void detach() noexcept { node_->attached = false; }

  [[nodiscard]] auto pin_registry() const noexcept -> std::shared_ptr<Registry> { return {node_, &node_->table}; }

  [[nodiscard]] Registry& table() noexcept { return node_->table; }

  void link(ScriptGroup& other) { links_.emplace_back(other.node_); }

  static void mutual(ScriptGroup& a, ScriptGroup& b) {
    a.link(b);
    b.link(a);
  }

  void pause(bool paused) noexcept { node_->paused = paused; }

  void broadcast(auto send) {
    auto local = node_;
    std::erase_if(links_, [](auto const& weak) {
      auto n = weak.lock();
      return !n || !n->attached;
    });
    auto links = links_;
    deliver(local, send);
    for (auto const& weak: links) {
      if (!local->attached) break;
      deliver(weak.lock(), send);
    }
  }

  void work(int type, auto dispatch) {
    auto node = node_;
    if (!node->attached || node->paused) return;
    node->table.work(type, [&](Owner const& owner, bool ending) {
      if (!node->attached) return false;
      return dispatch(owner, ending, ending ? "Finalize" : "MainLoop");
    });
  }

  [[nodiscard]] int threads(auto count) {
    int total{};
    for (auto const& owner: table().running()) {
      int n  = std::max(0, count(owner));
      total += std::min(n, std::numeric_limits<int>::max() - total);
    }
    return total;
  }

  void terminate(auto stop) {
    auto run = std::vector<Owner>(std::from_range, table().running());
    for (auto const& owner: run) stop(owner);
  }
};
}  // namespace engine::script

// --- merged from engine/runtime/script_host.cppm ---

export namespace engine::runtime {
[[nodiscard]] auto client_thread_id() noexcept -> std::uint64_t;
[[nodiscard]] auto local_datetime() -> std::wstring;
[[nodiscard]] auto script_listing(std::wstring const& dir, bool directories) -> std::vector<std::wstring>;

struct ScriptBuild {
  script::TypeRegistry&                   types;
  std::span<script::NativeFunction const> functions;
  script::VmRuntimeHooks                  hooks{};
  script::DialectProfile                  dialect{};
  std::uint64_t                           digest{};
  bool                                    manifest{};
  std::array<double, 16>*                 times{};
};

class ScriptUnit: public script::SourceStamp {
  struct Code final: script::CompiledScript {
    explicit Code(script::VmRuntimeHooks hooks): CompiledScript(hooks) {}
  };

  std::unique_ptr<Code> program_;
  std::wstring          path_;
  std::vector<char>     source_;

 public:
  std::shared_ptr<script::LineMap> lines = std::make_unique<script::LineMap>();

  [[nodiscard]] auto GetPath() const noexcept -> std::wstring const& { return path_; }

  void SetPath(std::wstring path) { path_ = std::move(path); }

  [[nodiscard]] auto GetSource() noexcept -> std::vector<char>& { return source_; }

  void SetSource(std::vector<char> source) { source_ = std::move(source); }

  [[nodiscard]] auto GetEngine() const noexcept -> script::CompiledScript* { return program_.get(); }

  [[nodiscard]] auto build(ScriptBuild request) -> bool;
};

using ScriptUnits = script::CompilationCache<std::shared_ptr<ScriptUnit>>;

class ScriptHost {
  VfsHost*     files_{};
  IncludeBatch batch_;
  std::wstring root_;

 public:
  explicit ScriptHost(VfsHost* files);
  [[nodiscard]] auto operator()(std::wstring const& path, std::optional<unsigned> size)
    -> std::expected<script::IncludeInput, script::ReadError>;
  [[nodiscard]] auto callbacks() & -> script::IncludeCallbacks;
  [[nodiscard]] auto
  verify(script::Compilation const& compilation, script::SourceStamp const& stamp, std::wstring const& path) -> bool;
  [[nodiscard]] auto expand(
    script::SourceStamp&           stamp,
    script::Compilation&           compilation,
    script::LineMap&               lines,
    struct ExpansionRequest const& request
  ) -> std::expected<std::vector<char>, script::IncludeError>;
};

struct ExpansionRequest {
  std::wstring const&    path;
  std::span<char const>  source;
  script::Cache          cache;
  script::DialectProfile profile;
  bool                   retain{};
};

[[nodiscard]] auto
source_error(script::LineMap const& lines, int line, std::wstring_view message, std::wstring_view source)
  -> std::wstring;
using CommonFields = world::Slots<script::ScriptValue>::Map;
[[nodiscard]] auto read_common(record::RecordBuffer const& record, script::TypeRegistry& types, bool replay)
  -> std::optional<CommonFields>;

[[nodiscard]] auto write_common(record::RecordBuffer& record, auto const& rows) -> bool {
  for (auto const& [key, item]: rows) {
    auto bytes = script::encode_record(item.cell());
    if (bytes.empty() || bytes.size() > std::numeric_limits<int>::max()) return false;
    if (
      !record.SetRecordAsInteger(std::string(key.c_str()) + "_size", static_cast<int>(bytes.size()))
      || !record.SetRecord(key, bytes.data(), bytes.size())
    )
      return false;
  }
  return true;
}

template<class Owner, class Hooks, class Run = std::vector<Owner>>
class ScriptManagerHost: public script::ScriptGroup<Owner, script::ScriptValue, Hooks, Run> {
 public:
  using script::ScriptGroup<Owner, script::ScriptValue, Hooks, Run>::ScriptGroup;
  std::optional<Callback<void()>> cancel;

  void stop_loading() {
    if (auto action = std::exchange(cancel, std::nullopt)) (*action)();
  }

  auto running() -> Run& { return this->table().running(); }

  void dispatch(int type, auto&& fail) {
    this->work(type, [&](Owner const& item, bool ending, char const* event) {
      if (ending && item->TakeObjectDelete()) cleanup(item);
      if (!item->IsEventExists(event) || item->Run(event)) return true;
      fail(item->GetErrorMessage());
      return false;
    });
  }

  static void cleanup(Owner const& item) {
    if (item != nullptr && item->GetObjectManager() != nullptr)
      item->GetObjectManager()->DeleteObjectByScriptID(item->GetScriptID());
  }

  void start_script(std::int64_t id, bool worker, auto&& load, auto&& fail) {
    this->table().start(id, worker, load, [&](Owner const& item) {
      if (item->IsEventExists("Initialize") && !item->Run("Initialize")) fail(item->GetErrorMessage());
      return !item->IsError();
    });
  }

  [[nodiscard]] auto load_script(std::wstring const& path, Owner const& item, auto&& fail) -> std::int64_t {
    if (item == nullptr) return -1;
    auto const id = item->GetScriptID();
    bool const ok =
      item->SetSourceFromFile(path) && item->Compile() && (!item->IsEventExists("Loading") || item->Run("Loading"));
    if (!ok) fail(item->GetErrorMessage());
    this->table().publish(item, ok);
    return ok ? id : -1;
  }

  void notify(int type, std::span<script::ScriptValue const> args) {
    this->broadcast([&](Owner const& item) {
      item->RequestEvent(type, args);
      return !item->IsError();
    });
  }
};
}  // namespace engine::runtime

// --- merged from engine/runtime/client.cppm ---

export namespace engine::runtime {
using script_type_manager = script::TypeRegistry;
using script_machine      = script::VirtualMachine;
using value               = script::ScriptValue;
using function            = script::NativeFunction;
using record::RecordBuffer;
using script::callback;
using script::NumericBinding;
using script::ScriptString;

struct ClientServices {
  void                   (*event)(int, std::size_t){};
  void                   (*error)(std::wstring const&){};
  VfsHost*               files{};
  script::VmRuntimeHooks hooks{};
  std::uint32_t          seed{};
  Random::Observe        observe{};
  void                   (*log)(std::wstring const&){};
  std::uint8_t           (*enter)(bool){};
  void                   (*leave)(std::uint8_t){};
  void                   (*warn)(std::wstring const&){};
};

class ScriptRandom {
  Random          random_;
  Random::Observe observe_{};

 public:
  explicit ScriptRandom(std::uint32_t seed = 0, Random::Observe trace = {}): random_(seed), observe_(trace) {}

  void Initialize(std::uint32_t seed) { random_.initialize(seed); }

  [[nodiscard]] auto GetSeed() const noexcept -> int { return random_.seed(); }

  auto SeedRNG() -> int { return random_.reseed(observe_); }

  auto GetInt(int low = 0, int high = std::numeric_limits<int>::max()) -> int {
    return random_.integer(low, high, observe_);
  }

  auto GetInt64(std::int64_t low = 0, std::int64_t high = std::numeric_limits<std::int64_t>::max()) -> std::int64_t {
    return random_.integer64(low, high, observe_);
  }

  auto GetReal(double low = 0, double high = 3.402822e+38) -> double { return random_.real(low, high, observe_); }
};
class ScriptCommonDataManager;
using ScriptEngineData = engine::runtime::ScriptUnit;

class ScriptEngineCache: public engine::runtime::ScriptUnits {
 public:
  void Clear();
};

class ScriptClientBase {
  friend struct script::DxAdapter;
  ClientServices services_;

 private:
 public:
  static constexpr std::int64_t ID_SCRIPT_FREE = -1;

  static script_type_manager* GetDefaultScriptTypeManager() {
    static script_type_manager registry;
    return &registry;
  }

 public:
  explicit ScriptClientBase(ClientServices services = {}, script::DialectProfile profile = {});
  ScriptClientBase(ScriptClientBase const&)                    = delete;
  ScriptClientBase(ScriptClientBase&&)                         = delete;
  auto operator=(ScriptClientBase const&) -> ScriptClientBase& = delete;
  auto operator=(ScriptClientBase&&) -> ScriptClientBase&      = delete;

  [[nodiscard]] auto client_ports() const noexcept -> ClientServices const& { return services_; }

  [[nodiscard]] static auto bindings() -> std::span<function const>;

  // Entries borrow static names and executable callbacks for the lifetime of the program.
  auto RegisterOverlay(std::span<::engine::script::ApiOverlayEntry<function> const> entries)
    -> std::expected<void, std::string> {
    if (machine_ || engine_->GetEngine() != nullptr || !engine_->GetSource().empty())
      return std::unexpected("Script registration is closed");
    auto resolved = ::engine::script::resolve_bindings<function>(func_, entries, profile_);
    if (!resolved) return std::unexpected(std::move(resolved.error()));
    for (auto const& spec: entries) {
      std::array<std::uint64_t, 3> fields{spec.allow_override, spec.dialects, signature({&spec.entry, 1})};
      overlay_key_ = ::engine::script::fingerprint(std::as_bytes(std::span(fields)), overlay_key_);
    }
    func_     = std::move(*resolved);
    registry_ = profile_.fingerprint(signature(func_) ^ overlay_key_);
    return {};
  }

  virtual ~ScriptClientBase();

  void SetScriptEngineCache(std::shared_ptr<ScriptEngineCache> cache) { cache_ = std::move(cache); }

  std::shared_ptr<ScriptEngineData> GetEngine() { return engine_; }

  virtual bool SetSourceFromFile(std::wstring path);
  virtual bool SetSource(std::vector<char>& source);
  virtual bool SetSource(std::string source);

  std::wstring GetPath() { return engine_->GetPath(); }

  void SetPath(std::wstring path) { engine_->SetPath(std::move(path)); }

  virtual bool Compile();
  virtual bool Run();
  virtual bool Run(std::string target);
  bool         IsEventExists(std::string const& name);

  bool IsError() const noexcept { return bError_; }

  std::wstring const& GetErrorMessage() const noexcept { return errorMessage_; }

  void RaiseError(std::wstring error) {
    if (machine_) machine_->raise_error(error);
    else fail(std::move(error));
  }

  void Terminate(std::wstring const& error) {
    if (machine_) machine_->terminate(error);
  }

  std::int64_t GetScriptID() { return idScript_; }

  int GetThreadCount();

  void AddArgumentValue(value v) {
    std::scoped_lock guard(argument_lock_);
    if (argument_count_ < std::numeric_limits<int>::max()) {
      v.publish();
      arguments_[argument_count_++] = std::move(v);
    }
  }

  bool SetArgumentValue(value v, int index = 0);

  value GetResultValue() { return valueRes_; }

  value CreateRealValue(double r);
  value CreateBooleanValue(bool b);
  value CreateStringValue(std::string const& s);
  value CreateStringValue(std::wstring const& s);
  value CreateRealArrayValue(std::span<double const> list);
  value CreateStringArrayValue(std::vector<std::string>& list);
  value CreateStringArrayValue(std::vector<std::wstring>& list);
  value CreateValueArrayValue(std::vector<value>& list);
  bool  IsRealValue(value& v);
  bool  IsBooleanValue(value& v);
  bool  IsStringValue(value& v);
  bool  IsRealArrayValue(value& v);

  [[nodiscard]] bool CheckRunInMainThread();

  ScriptCommonDataManager* GetCommonDataManager() { return commonDataManager_.get(); }

  // 共通関数：スクリプト引数結果
  auto Func_GetScriptArgument(double raw) -> value;
  auto Func_GetScriptArgumentCount() -> int;
  auto Func_SetScriptResult(value const& result) -> void;
  auto Func_Min(double x, double y) -> double;
  auto Func_Max(double x, double y) -> double;
  auto Func_Log(double x) -> double;
  auto Func_Log10(double x) -> double;
  auto Func_Cos(double x) -> double;
  auto Func_Sin(double x) -> double;
  auto Func_Tan(double x) -> double;
  auto Func_Acos(double x) -> double;
  auto Func_Asin(double x) -> double;
  auto Func_Atan(double x) -> double;
  auto Func_Atan2(double x, double y) -> double;
  auto api_Rand(double low, double high) -> double;
  auto Func_ToString(script_machine& vm, value const& input) -> ScriptString;
  auto Func_IntToString(int number) -> std::wstring;
  auto Func_ItoA(int number) -> std::wstring;
  auto Func_RtoA(double number) -> std::wstring;
  auto Func_RtoS(std::wstring const& format, double num) -> std::wstring;
  auto Func_VtoS(std::wstring const& format, value const& input) -> std::wstring;
  auto Func_AtoI(std::wstring const& text) -> int;
  auto Func_AtoR(std::wstring const& text) -> double;
  auto Func_TrimString(std::wstring const& text) -> std::wstring;
  auto Func_SplitString(std::wstring const& text, std::wstring const& delimiter) -> std::vector<std::wstring>;
  auto Func_GetModuleDirectory() -> std::wstring;
  auto Func_GetMainScriptDirectory() -> std::wstring;
  auto Func_GetCurrentScriptDirectory(script_machine& vm) -> ScriptString;
  auto Func_GetFileDirectory(std::wstring const& path) -> std::wstring;
  auto Func_GetFilePathList(std::wstring const& path) -> std::vector<std::wstring>;
  auto Func_GetDirectoryList(std::wstring const& path) -> std::vector<std::wstring>;
  auto Func_GetCurrentDateTimeS() -> std::wstring;
  auto Func_WriteLog(std::wstring const& message) -> void;
  auto Func_RaiseError(std::wstring const& message) -> void;
  auto Func_SetDefaultCommonDataArea(std::wstring const& area) -> void;
  auto Func_SetCommonData(script_machine& vm, value const& key, value const& input) -> void;
  auto Func_GetCommonData(script_machine& vm, value const& key, value const& input) -> value;
  auto Func_ClearCommonData() -> void;
  auto Func_DeleteCommonData(value const& key) -> void;
  auto api_SetAreaCommonData(script_machine& vm, value const& area, value const& key, value const& input) -> void;
  auto api_GetAreaCommonData(script_machine& vm, value const& area, value const& key, value const& input) -> value;
  auto Func_ClearAreaCommonData(std::wstring const& area) -> void;
  auto Func_DeleteAreaCommonData(std::wstring const& area, value const& key) -> void;
  auto Func_CreateCommonDataArea(std::wstring const& area) -> void;
  auto Func_CopyCommonDataArea(std::wstring const& dst, std::wstring const& src) -> void;
  auto Func_IsCommonDataAreaExists(std::wstring const& area) -> bool;
  auto Func_GetCommonDataAreaKeyList() -> std::vector<std::string>;
  auto Func_GetCommonDataValueKeyList(std::wstring const& area) -> std::vector<std::string>;

  // Compatibility callbacks for callers registering these bindings separately.
  static value Func_Rand(script_machine* vm, int, value const* args) {
    auto& self   = *static_cast<ScriptClientBase*>(vm->data);
    auto  result = self.api_Rand(args[0].as_real(), args[1].as_real());
    return vm->get_error() ? value{} : value(vm->get_engine()->get_real_type(), result);
  }

  static value Func_GetAreaCommonData(script_machine* vm, int, value const* args) {
    return static_cast<ScriptClientBase*>(vm->data)->api_GetAreaCommonData(*vm, args[0], args[1], args[2]);
  }

  static value Func_SetAreaCommonData(script_machine* vm, int, value const* args) {
    static_cast<ScriptClientBase*>(vm->data)->api_SetAreaCommonData(*vm, args[0], args[1], args[2]);
    return {};
  }

 protected:
  bool         bError_{};
  std::wstring errorMessage_;

  bool fail(std::wstring message) {
    if (!bError_) errorMessage_ = std::move(message);
    bError_ = true;
    return false;
  }

  std::shared_ptr<ScriptEngineCache> cache_;
  engine::script::Compilation        compilation_;
  std::uint64_t&                     dependency_hash_ = compilation_.digest;
  std::shared_ptr<ScriptEngineData>  engine_;

  struct DirectoryCache {
    std::shared_ptr<engine::script::LineMap> map;
    int                                      first{}, last{};
    value                                    directory;
  } directory_cache_;

  engine::script::Execution execution_;
  script_machine*           machine_{};

  std::vector<function>                  func_;
  ::engine::script::DialectProfile const profile_;
  std::uint64_t                          registry_{}, overlay_key_{};

  static auto signature(std::span<function const> table) -> std::uint64_t {
    auto key = std::uint64_t(table.size());
    for (auto const& fn: table) {
      key = ::engine::script::fingerprint(std::as_bytes(std::span(std::string_view(fn.name))), key);
      std::array<std::uint64_t, 10> fields{
        fn.effects.bits(),
        std::bit_cast<std::uintptr_t>(fn.func) - std::bit_cast<std::uintptr_t>(&signature),
        fn.arguments,
        unsigned(fn.numeric),
        fn.literal,
        fn.leaf,
        unsigned(fn.number),
        unsigned(fn.return_kind),
        fn.direct ? std::bit_cast<std::uintptr_t>(fn.direct) - std::bit_cast<std::uintptr_t>(&signature) : 0,
        fn.dialects
      };
      key = ::engine::script::fingerprint(std::as_bytes(std::span(fields)), key);
    }
    return key;
  }

  std::shared_ptr<ScriptRandom>            mt_;
  std::shared_ptr<ScriptCommonDataManager> commonDataManager_;
  std::uint64_t                            mainThreadID_{};
  std::int64_t                             idScript_{ID_SCRIPT_FREE};

  std::mutex           argument_lock_;
  std::map<int, value> arguments_;
  int                  argument_count_{};
  value                valueRes_;

  void add_function(std::string_view name, callback f, unsigned arguments);

  // Only immutable, static-lifetime tables can share a process-local signature.
  template<auto& Table>
  void add_function() {
    static_assert(std::is_const_v<std::remove_reference_t<decltype(Table)>>);
    static auto const key  = signature(Table);
    static bool const core = std::ranges::all_of(Table, [](auto const& f) {
      return f.dialects == std::to_underlying(::engine::script::Dialect::core);
    });
    if (core && ::engine::script::matches(profile_.enabled, ::engine::script::Dialect::core)) func_.append_range(Table);
    else
      for (auto const& f: Table)
        if (f.dialects & profile_.enabled) func_.push_back(f);
    registry_ = ::engine::script::fingerprint(std::as_bytes(std::span(&key, 1)), registry_);
  }

  void                      report_compile_error();
  void                      report_machine_error();
  void                      report_error(int line, std::wstring const& message);
  std::wstring              error_line_source(int line);
  virtual std::vector<char> expand_source(std::vector<char>& source);
  virtual bool              create_engine();
  std::wstring              extend_path(std::wstring path);
};

class ScriptCommonData;
using InternedKey = engine::world::Key;
using CommonMutex = std::recursive_mutex;

class ScriptCommonData: public engine::script::CommonArea<value, CommonMutex> {
 public:
  using CommonArea::CommonArea;
  ~ScriptCommonData();
  ScriptCommonData(ScriptCommonData const&)            = delete;
  ScriptCommonData(ScriptCommonData&&)                 = delete;
  ScriptCommonData& operator=(ScriptCommonData const&) = delete;
  ScriptCommonData& operator=(ScriptCommonData&&)      = delete;

  void Clear() { clear(); }

  bool IsExists(std::string const& name) { return contains(name); }

  value GetValue(std::string const& name, value const& fallback = {}) { return get(name, fallback); }

  void SetValue(std::string const& name, value item) { set(name, std::move(item)); }

  void DeleteValue(std::string const& name) { erase(name); }

  void Copy(std::shared_ptr<ScriptCommonData> const& src) {
    if (src != nullptr) copy(*src.get());
  }

  auto GetKeyList() { return keys(); }

  bool ReadRecord(RecordBuffer& record, bool replay = false);
  bool WriteRecord(RecordBuffer& record);
};

class ScriptCommonDataManager:
  public engine::script::BasicCommonDataStore<value, ScriptCommonData, std::shared_ptr<ScriptCommonData>> {
  std::uint64_t main_thread_id_;

 public:
  explicit ScriptCommonDataManager(std::uint64_t main_thread_id = 0);
  ~ScriptCommonDataManager();
  ScriptCommonDataManager(ScriptCommonDataManager const&)            = delete;
  ScriptCommonDataManager(ScriptCommonDataManager&&)                 = delete;
  ScriptCommonDataManager& operator=(ScriptCommonDataManager const&) = delete;
  ScriptCommonDataManager& operator=(ScriptCommonDataManager&&)      = delete;

  auto StructureEpoch() const noexcept { return epoch(); }

  bool ExclusiveMainThread() const noexcept {
    return main_thread_id_ && client_thread_id() == main_thread_id_ && exclusive();
  }

  InternedKey const& Key(value const& key);

  std::string const& Intern(value const& key) { return Key(key).name; }

  struct Access {
    value const* area;
    value const& key;
    value const& input;
  };

  template<bool named, bool write>
  auto access(script_machine& vm, Access request) -> value {
    auto const& [area, key, input] = request;
    return BasicCommonDataStore::access<named, write>(
      main_thread_id_ && client_thread_id() == main_thread_id_,
      vm.data_field_site(),
      vm.data_sites(),
      area,
      key,
      [&](value const& k) -> auto& { return Key(k); },
      input
    );
  }

  auto Default() { return current(); }

  auto GetDefaultAreaName() { return default_name(); }

  void SetDefaultAreaName(std::string name) { select(std::move(name)); }

  bool IsExists(std::string const& name) { return contains(name); }

  void Clear();

  void CreateArea(std::string const& name);

  void CopyArea(std::string const& dest, std::string const& src);

  auto GetData(std::string const& name) { return get(name); }

  void SetData(std::string const& name, std::shared_ptr<ScriptCommonData> data) { set(name, std::move(data)); }

  auto GetKeyList() { return keys(); }

  auto& GetLock() { return gate(); }
};
}  // namespace engine::runtime

// --- merged from engine/runtime/manager.cppm ---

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

  [[nodiscard]] bool IsHasCloseScriptWork() { return registry_.has_closing(); }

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
