export module dnc.engine.runtime.client;
import std;
import dnc.engine.native;
import dnc.engine.core.types;
import dnc.engine.script;
import dnc.engine.script.adapter;
import dnc.engine.script.dialect;
import dnc.engine.script.vm;
import dnc.engine.world;
import dnc.engine.core.record;
import dnc.engine.core.runtime;
import dnc.engine.script.host;
import dnc.engine.script.client;
import dnc.engine.runtime.vfs_host;
export import dnc.engine.runtime.script_host;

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
