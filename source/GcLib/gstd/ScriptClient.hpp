#ifndef __GSTD_SCRIPTCLIENT__
#define __GSTD_SCRIPTCLIENT__

#include "File.hpp"
#include "GstdConstant.hpp"
#include "GstdUtility.hpp"
#include "Logger.hpp"
#include "MersenneTwister.hpp"
#include "Script.hpp"
#include "Thread.hpp"
import dnc.engine.world;

namespace gstd {

class ScriptFileLineMap;
class ScriptCommonDataManager;
/**********************************************************
//ScriptEngineData
**********************************************************/
class ScriptEngineData {
public:
	ScriptEngineData();
	virtual ~ScriptEngineData();

	void SetPath(std::wstring path) { path_ = path; }
	std::wstring GetPath() { return path_; }
  bool manifest{}; std::uint64_t root_digest{}, bindings{}, seed{};
  unsigned root_size{}; int root_lines{};
  ::engine::script::Expansion dependencies;
	void SetSource(std::vector<char> source);
	std::vector<char>& GetSource() { return source_; }
	int GetEncoding() { return encoding_; }
	void SetEngine(gstd::ref_count_ptr<script_engine> engine) { engine_ = engine; }
	gstd::ref_count_ptr<script_engine> GetEngine() { return engine_; }
	auto LineMap() const noexcept { return mapLine_.GetPointer(); }
	gstd::ref_count_ptr<ScriptFileLineMap> GetScriptFileLineMap() { return mapLine_; }
	void SetScriptFileLineMap(gstd::ref_count_ptr<ScriptFileLineMap> mapLine) { mapLine_ = mapLine; }

protected:
	std::wstring path_;
	int encoding_;
	std::vector<char> source_;
	gstd::ref_count_ptr<script_engine> engine_;
	gstd::ref_count_ptr<ScriptFileLineMap> mapLine_;
};

/**********************************************************
//ScriptEngineCache
**********************************************************/
class ScriptEngineCache {
public:
	ScriptEngineCache();
	virtual ~ScriptEngineCache();
	void Clear();

	void AddCache(std::wstring name, ref_count_ptr<ScriptEngineData> data);
	ref_count_ptr<ScriptEngineData> GetCache(std::wstring const& name, std::uint64_t key);
    std::mutex gate_;

protected:
	std::map<std::wstring, ref_count_ptr<ScriptEngineData>> cache_;
};

/**********************************************************
//ScriptBase
**********************************************************/
class ScriptClientBase {
  friend struct BindingAdapter;
  using ScriptFn = ::engine::script::ScriptFn;
private:
	static script_type_manager typeManagerDefault_;

public:
	enum {
		ID_SCRIPT_FREE = -1,
	};

 static script_type_manager* GetDefaultScriptTypeManager() { return &typeManagerDefault_; }

public:
    explicit ScriptClientBase(::engine::script::DialectProfile profile={});
    // Entries borrow static names and executable callbacks for the lifetime of the program.
    auto RegisterOverlay(std::span<::engine::script::ApiOverlayEntry<function> const> entries)
        -> std::expected<void,std::string> {
        if(machine_ || engine_->GetEngine()!=NULL || !engine_->GetSource().empty())
            return std::unexpected("Script registration is closed");
        auto resolved=::engine::script::resolve_bindings<function>(func_,entries,profile_);
        if(!resolved)return std::unexpected(std::move(resolved.error()));
        for(auto const& spec:entries){
            std::array<std::uint64_t,3> fields{spec.allow_override,spec.dialects,signature({&spec.entry,1})};
            overlay_key_=::engine::script::fingerprint(std::as_bytes(std::span(fields)),overlay_key_);
        }
        func_=std::move(*resolved);
        registry_=profile_.fingerprint(signature(func_)^overlay_key_);
        return {};
    }
	virtual ~ScriptClientBase();
	void SetScriptEngineCache(gstd::ref_count_ptr<ScriptEngineCache> cache) { cache_ = cache; }
	gstd::ref_count_ptr<ScriptEngineData> GetEngine() { return engine_; }
	virtual bool SetSourceFromFile(std::wstring path);
	virtual bool SetSource(std::vector<char>& source);
	virtual bool SetSource(std::string source);

	std::wstring GetPath() { return engine_->GetPath(); }
	void SetPath(std::wstring path) { engine_->SetPath(path); }

	virtual bool Compile();
	virtual bool Run();
	virtual bool Run(std::string target);
	bool IsEventExists(std::string name);
	bool IsError() const noexcept { return bError_; }
	std::wstring const& GetErrorMessage() const noexcept { return errorMessage_; }
	void RaiseError(std::wstring error) {
	    if (machine_) machine_->raise_error(error);
	    else fail(std::move(error));
	}
	void Terminate(std::wstring error) { machine_->terminate(error); }
	_int64 GetScriptID() { return idScript_; }
	int GetThreadCount();

	void AddArgumentValue(value v) { std::lock_guard guard(argument_lock_);SetArgumentValue(std::move(v),argument_count_); }
	bool SetArgumentValue(value v, int index = 0);
	value GetResultValue() { return valueRes_; }

	value CreateRealValue(double r);
	value CreateBooleanValue(bool b);
	value CreateStringValue(std::string s);
	value CreateStringValue(std::wstring s);
	value CreateRealArrayValue(std::span<double const> list);
	value CreateStringArrayValue(std::vector<std::string>& list);
	value CreateStringArrayValue(std::vector<std::wstring>& list);
	value CreateValueArrayValue(std::vector<value>& list);
	bool IsRealValue(value& v);
	bool IsBooleanValue(value& v);
	bool IsStringValue(value& v);
	bool IsRealArrayValue(value& v);

	[[nodiscard]] bool CheckRunInMainThread();
	ScriptCommonDataManager* GetCommonDataManager() { return commonDataManager_.GetPointer(); }

	//共通関数：スクリプト引数結果
  [[=ScriptFn{"GetScriptArgument"}]] auto Func_GetScriptArgument(double raw) -> value;
  [[=ScriptFn{"GetScriptArgumentCount"}]] auto Func_GetScriptArgumentCount() -> int;
  [[=ScriptFn{"SetScriptResult"}]] auto Func_SetScriptResult(value const& result) -> void;
  [[=ScriptFn{"min", true, NumericBinding::min}]] static auto Func_Min(double x, double y) -> double;
  [[=ScriptFn{"max", true, NumericBinding::max}]] static auto Func_Max(double x, double y) -> double;
  [[=ScriptFn{"log", true, NumericBinding::log}]] static auto Func_Log(double x) -> double;
  [[=ScriptFn{"log10", true, NumericBinding::log10}]] static auto Func_Log10(double x) -> double;
  [[=ScriptFn{"cos", true, NumericBinding::cos}]] static auto Func_Cos(double x) -> double;
  [[=ScriptFn{"sin", true, NumericBinding::sin}]] static auto Func_Sin(double x) -> double;
  [[=ScriptFn{"tan", true, NumericBinding::tan}]] static auto Func_Tan(double x) -> double;
  [[=ScriptFn{"acos", true, NumericBinding::acos}]] static auto Func_Acos(double x) -> double;
  [[=ScriptFn{"asin", true, NumericBinding::asin}]] static auto Func_Asin(double x) -> double;
  [[=ScriptFn{"atan", true, NumericBinding::atan}]] static auto Func_Atan(double x) -> double;
  [[=ScriptFn{"atan2", true, NumericBinding::atan2}]] static auto Func_Atan2(double x, double y) -> double;
  [[=ScriptFn{"rand", true}]] auto Func_Rand(double low, double high) -> double;
  [[=ScriptFn{"ToString", true}]] static auto Func_ToString(script_machine& vm, value const& input) -> ScriptString;
  [[=ScriptFn{"IntToString", true}]] static auto Func_IntToString(int number) -> std::wstring;
  [[=ScriptFn{"itoa", true}]] static auto Func_ItoA(int number) -> std::wstring;
  [[=ScriptFn{"rtoa", true}]] static auto Func_RtoA(double number) -> std::wstring;
  [[=ScriptFn{"rtos", true}]] static auto Func_RtoS(std::wstring format, double num) -> std::wstring;
  [[=ScriptFn{"vtos", true}]] static auto Func_VtoS(std::wstring format, value const& input) -> std::wstring;
  [[=ScriptFn{"atoi", true}]] static auto Func_AtoI(std::wstring text) -> int;
  [[=ScriptFn{"ator", true}]] static auto Func_AtoR(std::wstring text) -> double;
  [[=ScriptFn{"TrimString"}]] static auto Func_TrimString(std::wstring text) -> std::wstring;
  [[=ScriptFn{"SplitString"}]] static auto Func_SplitString(std::wstring text, std::wstring delimiter) -> std::vector<std::wstring>;
  [[=ScriptFn{"GetModuleDirectory"}]] static auto Func_GetModuleDirectory() -> std::wstring;
  [[=ScriptFn{"GetMainScriptDirectory"}]] auto Func_GetMainScriptDirectory() -> std::wstring;
  [[=ScriptFn{"GetCurrentScriptDirectory"}]] auto Func_GetCurrentScriptDirectory(script_machine& vm) -> ScriptString;
  [[=ScriptFn{"GetFileDirectory"}]] static auto Func_GetFileDirectory(std::wstring path) -> std::wstring;
  [[=ScriptFn{"GetFilePathList"}]] static auto Func_GetFilePathList(std::wstring path) -> std::vector<std::wstring>;
  [[=ScriptFn{"GetDirectoryList"}]] static auto Func_GetDirectoryList(std::wstring path) -> std::vector<std::wstring>;
  [[=ScriptFn{"GetCurrentDateTimeS"}]] static auto Func_GetCurrentDateTimeS() -> std::wstring;
  [[=ScriptFn{"WriteLog"}]] static auto Func_WriteLog(std::wstring message) -> void;
  [[=ScriptFn{"RaiseError"}]] auto Func_RaiseError(std::wstring message) -> void;
  [[=ScriptFn{"SetDefaultCommonDataArea"}]] auto Func_SetDefaultCommonDataArea(std::wstring area) -> void;
  [[=ScriptFn{"SetCommonData", true}]] auto Func_SetCommonData(script_machine& vm, value const& key, value const& input) -> void;
  [[=ScriptFn{"GetCommonData", true}]] auto Func_GetCommonData(script_machine& vm, value const& key, value const& input) -> value;
  [[=ScriptFn{"ClearCommonData"}]] auto Func_ClearCommonData() -> void;
  [[=ScriptFn{"DeleteCommonData", true}]] auto Func_DeleteCommonData(value const& key) -> void;
  [[=ScriptFn{"SetAreaCommonData", true}]] auto Func_SetAreaCommonData(script_machine& vm, value const& area, value const& key, value const& input) -> void;
  [[=ScriptFn{"GetAreaCommonData", true}]] auto Func_GetAreaCommonData(script_machine& vm, value const& area, value const& key, value const& input) -> value;
  [[=ScriptFn{"ClearAreaCommonData"}]] auto Func_ClearAreaCommonData(std::wstring area) -> void;
  [[=ScriptFn{"DeleteAreaCommonData", true}]] auto Func_DeleteAreaCommonData(std::wstring area, value const& key) -> void;
  [[=ScriptFn{"CreateCommonDataArea", true}]] auto Func_CreateCommonDataArea(std::wstring area) -> void;
  [[=ScriptFn{"CopyCommonDataArea"}]] auto Func_CopyCommonDataArea(std::wstring dst, std::wstring src) -> void;
  [[=ScriptFn{"IsCommonDataAreaExists", true}]] auto Func_IsCommonDataAreaExists(std::wstring area) -> bool;
  [[=ScriptFn{"GetCommonDataAreaKeyList"}]] auto Func_GetCommonDataAreaKeyList() -> std::vector<std::string>;
  [[=ScriptFn{"GetCommonDataValueKeyList"}]] auto Func_GetCommonDataValueKeyList(std::wstring area) -> std::vector<std::string>;

  // Compatibility callbacks for callers registering these bindings separately.
  static value Func_Rand(script_machine* vm, int, value const* args) {
    auto& self = *static_cast<ScriptClientBase*>(vm->data);
    auto result = self.Func_Rand(args[0].as_real(), args[1].as_real());
    return vm->get_error() ? value{} : value(vm->get_engine()->get_real_type(), result);
  }
  static value Func_GetAreaCommonData(script_machine* vm, int, value const* args) {
    return static_cast<ScriptClientBase*>(vm->data)->Func_GetAreaCommonData(*vm, args[0], args[1], args[2]);
  }
  static value Func_SetAreaCommonData(script_machine* vm, int, value const* args) {
    static_cast<ScriptClientBase*>(vm->data)->Func_SetAreaCommonData(*vm, args[0], args[1], args[2]);
    return {};
  }

protected:
	bool bError_;
	std::wstring errorMessage_;
	bool fail(std::wstring message) {
	    if (!bError_) errorMessage_ = std::move(message);
	    bError_ = true;
	    return false;
	}
	gstd::ref_count_ptr<ScriptEngineCache> cache_;
	std::uint64_t dependency_hash_{};
  bool manifest_hit_{},expand_text_{};
 gstd::ref_count_ptr<ScriptEngineData> engine_;
  struct DirectoryCache {
    ref_count_ptr<ScriptFileLineMap> map;
    int first{}, last{};
    value directory;
  } directory_cache_;
	script_machine* machine_;

	std::vector<function> func_;
    ::engine::script::DialectProfile const profile_;
    std::uint64_t registry_{},overlay_key_{};
    static auto signature(std::span<function const> table) -> std::uint64_t {
        auto key=std::uint64_t(table.size());
        for(auto const& fn:table){
            key=::engine::script::fingerprint(std::as_bytes(std::span(std::string_view(fn.name))),key);
            std::array<std::uint64_t,10> fields{fn.effects.bits(),reinterpret_cast<std::uintptr_t>(fn.func)-reinterpret_cast<std::uintptr_t>(&signature),fn.arguments,
                unsigned(fn.numeric),fn.literal,fn.leaf,unsigned(fn.number),unsigned(fn.return_kind),fn.direct ? reinterpret_cast<std::uintptr_t>(fn.direct)-reinterpret_cast<std::uintptr_t>(&signature):0,fn.dialects};
            key=::engine::script::fingerprint(std::as_bytes(std::span(fields)),key);
        }
        return key;
    }
	ref_count_ptr<MersenneTwister> mt_;
	gstd::ref_count_ptr<ScriptCommonDataManager> commonDataManager_;
	int mainThreadID_;
	_int64 idScript_;

	gstd::CriticalSection criticalSection_;

	std::recursive_mutex argument_lock_;
    std::map<int,value> arguments_;
    int argument_count_{};
	gstd::value valueRes_;

	void _AddFunction(std::string_view name, callback f, unsigned arguments);
	// Only immutable, static-lifetime tables can share a process-local signature.
    template<auto& Table> void _AddFunction() {
        static_assert(std::is_const_v<std::remove_reference_t<decltype(Table)>>);
        static const auto key=signature(Table);
        static const bool core=std::ranges::all_of(Table,[](auto const& f){return f.dialects==1;});
        if(core && ::engine::script::matches(profile_.enabled,::engine::script::Dialect::core))
            func_.insert(func_.end(),std::begin(Table),std::end(Table));
        else for(auto const& f:Table) if(f.dialects&profile_.enabled)func_.push_back(f);
        registry_=::engine::script::fingerprint(std::as_bytes(std::span(&key,1)),registry_);
    }
	void _RaiseErrorFromEngine();
	void _RaiseErrorFromMachine();
	void _RaiseError(int line, std::wstring message);
	std::wstring _GetErrorLineSource(int line);
	virtual std::vector<char> _Include(std::vector<char>& source);
	virtual bool _CreateEngine();
	std::wstring _ExtendPath(std::wstring path);
};

/**********************************************************
//ScriptFileLineMap
**********************************************************/
class ScriptFileLineMap {
public:
	struct Entry {
		int lineStart_;
		int lineEnd_;
		int lineStartOriginal_;
		int lineEndOriginal_;
		std::wstring path_;
	};

public:
	ScriptFileLineMap();
	virtual ~ScriptFileLineMap();
	bool AddEntry(std::wstring path, int lineAdd, int lineCount);
	Entry GetEntry(int line);
	std::wstring GetPath(int line);
	std::list<Entry> GetEntryList() { return listEntry_; }

protected:
	std::list<Entry> listEntry_;
};

/**********************************************************
//ScriptCommonDataManager
**********************************************************/
class ScriptCommonData;
using InternedKey = engine::world::Key;
// Areas can outlive their manager. The manager disconnects its counter under
// this same gate before destroying it. Imported areas keep their own gate.
struct CommonDataGate : CriticalSection {
    std::atomic<std::uint64_t>* epoch{};
    void invalidate() const noexcept {
        if (epoch) epoch->fetch_add(1, std::memory_order_release);
    }
};

class ScriptCommonDataManager {
public:
    explicit ScriptCommonDataManager(DWORD main_thread_id = 0);
    auto StructureEpoch() const noexcept -> std::uint64_t {
        return structure_epoch_.load(std::memory_order_acquire);
    }
    auto ExclusiveMainThread() const noexcept -> bool {
        return main_thread_id_ && GetCurrentThreadId() == main_thread_id_
            && shared_access_.load(std::memory_order_acquire) == 0;
    }

    class SharedAccessScope {
        ScriptCommonDataManager& manager_;
    public:
        explicit SharedAccessScope(ScriptCommonDataManager& manager) noexcept : manager_(manager) {
            manager_.shared_access_.fetch_add(1, std::memory_order_acq_rel);
        }
        SharedAccessScope(SharedAccessScope const&) = delete;
        auto operator=(SharedAccessScope const&) -> SharedAccessScope& = delete;
        ~SharedAccessScope() { manager_.shared_access_.fetch_sub(1, std::memory_order_release); }
    };

    template<bool named, bool write>
    auto access(script_machine& vm, value const* area, value const& key, value const& input) -> value;
	virtual ~ScriptCommonDataManager();
	void Clear();

	InternedKey const& Key(value const& key);
    auto& Cached(engine::world::Site<value>& site, value const& key){
        return site.resolve(key,names_.identity(),[&]() -> auto& {return Key(key);});
    }
    std::string const& Intern(value const& key) {return Key(key).name;}
    ScriptCommonData* Borrow(InternedKey const& area) {
        auto* ref=areas_.locate(area,false);
        return ref?ref->GetPointer():nullptr;
    }
    ScriptCommonData* Default(){
        if(!default_)default_=areas_.find(nameAreaDefailt_);
        return default_?default_->GetPointer():nullptr;
    }
 std::string GetDefaultAreaName() {Lock guard(*lock_);return nameAreaDefailt_;}
    void SetDefaultAreaName(std::string name) {
        Lock guard(*lock_);
        if (nameAreaDefailt_ == name) return;
        default_ = nullptr;
        nameAreaDefailt_ = std::move(name);
        lock_->invalidate();
    }
	bool IsExists(std::string name);
	void CreateArea(std::string name);
	void CopyArea(std::string nameDest, std::string nameSrc);
	gstd::ref_count_ptr<ScriptCommonData> GetData(std::string const& name);
	void SetData(std::string name, gstd::ref_count_ptr<ScriptCommonData> commonData);
	std::vector<std::string> GetKeyList();

	gstd::CriticalSection& GetLock() { return *lock_; }

protected:
    std::atomic<std::uint64_t> structure_epoch_{1};
    DWORD main_thread_id_{0};
    std::atomic<std::uint32_t> shared_access_{0};
    std::shared_ptr<CommonDataGate> lock_ = std::make_unique<CommonDataGate>();
	engine::world::Names names_;
    gstd::ref_count_ptr<ScriptCommonData>* default_{};
 std::string nameAreaDefailt_;
	engine::world::Slots<gstd::ref_count_ptr<ScriptCommonData>> areas_;
};

/**********************************************************
//ScriptCommonData
**********************************************************/
class ScriptCommonData {
    friend class ScriptCommonDataManager;
    std::shared_ptr<CommonDataGate> gate_;
public:
    explicit ScriptCommonData(std::shared_ptr<CommonDataGate> gate = std::make_unique<CommonDataGate>())
        : gate_(std::move(gate)) {}
    ScriptCommonData(ScriptCommonData const&)=delete;
    ScriptCommonData& operator=(ScriptCommonData const&)=delete;
    virtual ~ScriptCommonData() {
        Lock guard(*gate_);
        gate_->invalidate();
    }
    void Clear() {
        Lock guard(*gate_);
        fields_.clear();
        gate_->invalidate();
    }
	bool IsExists(std::string name){Lock guard(*gate_);return fields_.find(name)!=nullptr;}
	gstd::value GetValue(std::string const& name, gstd::value const& fallback = {});
	void SetValue(std::string name, gstd::value v);
	void DeleteValue(std::string name);
	void Copy(gstd::ref_count_ptr<ScriptCommonData> dataSrc);
	std::vector<std::string> GetKeyList();

	bool ReadRecord(gstd::RecordBuffer& record, bool replay = false);
	bool WriteRecord(gstd::RecordBuffer& record);

protected:
    engine::world::Slots<value> fields_;
	gstd::value _ReadRecord(gstd::ByteBuffer& buffer, int depth);
	bool _WriteRecord(gstd::ByteBuffer& buffer, gstd::value& comValue);
};


} // namespace gstd

#endif
