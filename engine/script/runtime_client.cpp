module dnc.engine.script.client;
import std;
import dnc.engine.script.native;
import dnc.engine.core.types;
import dnc.engine.core.math;
import dnc.engine.assets.unicode;
import dnc.engine.core.utility;

namespace engine::runtime {
using script::evaluate_numeric;
using script::to_mbcs;
using script::to_wide;
using utility::PathProperty;

void ScriptEngineCache::Clear() { clear(); }

namespace {
constexpr std::array commonFunction{
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetScriptArgument>(
    "GetScriptArgument",
    &ScriptClientBase::Func_GetScriptArgument
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetScriptArgumentCount>(
    "GetScriptArgumentCount",
    &ScriptClientBase::Func_GetScriptArgumentCount
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_SetScriptResult>(
    "SetScriptResult",
    &ScriptClientBase::Func_SetScriptResult
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Min>(
    "min",
    &ScriptClientBase::Func_Min,
    true,
    NumericBinding::min
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Max>(
    "max",
    &ScriptClientBase::Func_Max,
    true,
    NumericBinding::max
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Log>(
    "log",
    &ScriptClientBase::Func_Log,
    true,
    NumericBinding::log
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Log10>(
    "log10",
    &ScriptClientBase::Func_Log10,
    true,
    NumericBinding::log10
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Cos>(
    "cos",
    &ScriptClientBase::Func_Cos,
    true,
    NumericBinding::cos
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Sin>(
    "sin",
    &ScriptClientBase::Func_Sin,
    true,
    NumericBinding::sin
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Tan>(
    "tan",
    &ScriptClientBase::Func_Tan,
    true,
    NumericBinding::tan
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Acos>(
    "acos",
    &ScriptClientBase::Func_Acos,
    true,
    NumericBinding::acos
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Asin>(
    "asin",
    &ScriptClientBase::Func_Asin,
    true,
    NumericBinding::asin
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Atan>(
    "atan",
    &ScriptClientBase::Func_Atan,
    true,
    NumericBinding::atan
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_Atan2>(
    "atan2",
    &ScriptClientBase::Func_Atan2,
    true,
    NumericBinding::atan2
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::api_Rand>("rand", &ScriptClientBase::api_Rand, true),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_ToString>(
    "ToString",
    &ScriptClientBase::Func_ToString,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_IntToString>(
    "IntToString",
    &ScriptClientBase::Func_IntToString,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_ItoA>("itoa", &ScriptClientBase::Func_ItoA, true),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_RtoA>("rtoa", &ScriptClientBase::Func_RtoA, true),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_RtoS>("rtos", &ScriptClientBase::Func_RtoS, true),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_VtoS>("vtos", &ScriptClientBase::Func_VtoS, true),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_AtoI>("atoi", &ScriptClientBase::Func_AtoI, true),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_AtoR>("ator", &ScriptClientBase::Func_AtoR, true),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_TrimString>(
    "TrimString",
    &ScriptClientBase::Func_TrimString
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_SplitString>(
    "SplitString",
    &ScriptClientBase::Func_SplitString
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetModuleDirectory>(
    "GetModuleDirectory",
    &ScriptClientBase::Func_GetModuleDirectory
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetMainScriptDirectory>(
    "GetMainScriptDirectory",
    &ScriptClientBase::Func_GetMainScriptDirectory
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetCurrentScriptDirectory>(
    "GetCurrentScriptDirectory",
    &ScriptClientBase::Func_GetCurrentScriptDirectory
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetFileDirectory>(
    "GetFileDirectory",
    &ScriptClientBase::Func_GetFileDirectory
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetFilePathList>(
    "GetFilePathList",
    &ScriptClientBase::Func_GetFilePathList
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetDirectoryList>(
    "GetDirectoryList",
    &ScriptClientBase::Func_GetDirectoryList
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetCurrentDateTimeS>(
    "GetCurrentDateTimeS",
    &ScriptClientBase::Func_GetCurrentDateTimeS
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_WriteLog>(
    "WriteLog",
    &ScriptClientBase::Func_WriteLog
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_RaiseError>(
    "RaiseError",
    &ScriptClientBase::Func_RaiseError
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_SetDefaultCommonDataArea>(
    "SetDefaultCommonDataArea",
    &ScriptClientBase::Func_SetDefaultCommonDataArea
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_SetCommonData>(
    "SetCommonData",
    &ScriptClientBase::Func_SetCommonData,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetCommonData>(
    "GetCommonData",
    &ScriptClientBase::Func_GetCommonData,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_ClearCommonData>(
    "ClearCommonData",
    &ScriptClientBase::Func_ClearCommonData
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_DeleteCommonData>(
    "DeleteCommonData",
    &ScriptClientBase::Func_DeleteCommonData,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::api_SetAreaCommonData>(
    "SetAreaCommonData",
    &ScriptClientBase::api_SetAreaCommonData,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::api_GetAreaCommonData>(
    "GetAreaCommonData",
    &ScriptClientBase::api_GetAreaCommonData,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_ClearAreaCommonData>(
    "ClearAreaCommonData",
    &ScriptClientBase::Func_ClearAreaCommonData
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_DeleteAreaCommonData>(
    "DeleteAreaCommonData",
    &ScriptClientBase::Func_DeleteAreaCommonData,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_CreateCommonDataArea>(
    "CreateCommonDataArea",
    &ScriptClientBase::Func_CreateCommonDataArea,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_CopyCommonDataArea>(
    "CopyCommonDataArea",
    &ScriptClientBase::Func_CopyCommonDataArea
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_IsCommonDataAreaExists>(
    "IsCommonDataAreaExists",
    &ScriptClientBase::Func_IsCommonDataAreaExists,
    true
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetCommonDataAreaKeyList>(
    "GetCommonDataAreaKeyList",
    &ScriptClientBase::Func_GetCommonDataAreaKeyList
  ),
  script::DxAdapter::bind<ScriptClientBase, &ScriptClientBase::Func_GetCommonDataValueKeyList>(
    "GetCommonDataValueKeyList",
    &ScriptClientBase::Func_GetCommonDataValueKeyList
  ),
};
constexpr std::array commonConstants{script::dx_constant<0>("NULL")};
static_assert(commonFunction.size() == 48);

struct Timing {
  ClientServices const& ports;
  std::uint8_t          previous{};

  explicit Timing(ClientServices const& source, bool compile = false):
    ports(source), previous(source.enter ? source.enter(compile) : 0) {}

  Timing(Timing const&)                    = delete;
  Timing(Timing&&)                         = delete;
  auto operator=(Timing const&) -> Timing& = delete;
  auto operator=(Timing&&) -> Timing&      = delete;

  ~Timing() {
    if (ports.enter && ports.leave) ports.leave(previous);
  }
};

auto missing(std::wstring const& path) -> std::wstring {
  return L"Cannot open file \"" + PathProperty::ReduceModuleDirectory(path) + L"\"";
}
}  // namespace

auto ScriptClientBase::bindings() -> std::span<function const> { return commonFunction; }

ScriptClientBase::ScriptClientBase(ClientServices services, script::DialectProfile profile):
  services_(services), profile_(profile), registry_(profile.fingerprint()) {
  bError_       = false;
  engine_       = std::make_unique<ScriptEngineData>();
  machine_      = nullptr;
  mainThreadID_ = 0;
  idScript_     = ID_SCRIPT_FREE;
  valueRes_     = value();

  commonDataManager_ = std::make_unique<ScriptCommonDataManager>();
  mt_                = std::make_unique<ScriptRandom>(services.seed, services.observe);
  add_function<commonFunction>();
  add_function<commonConstants>();
}

ScriptClientBase::~ScriptClientBase() {
  execution_.reset();
  machine_ = nullptr;
  engine_.reset();
}

void ScriptClientBase::add_function(std::string_view name, callback f, unsigned arguments) {
  func_.emplace_back(name, f, arguments);
  auto key  = signature({&func_.back(), 1});
  registry_ = ::engine::script::fingerprint(std::as_bytes(std::span(&key, 1)), registry_);
}

void ScriptClientBase::report_error(int line, std::wstring const& message) {
  if (bError_) return;
  bError_               = true;
  std::wstring errorPos = error_line_source(line);

  errorMessage_ = engine::runtime::source_error(*engine_->lines.get(), line, message, errorPos);
}

void ScriptClientBase::report_compile_error() {
  if (!engine_ || !engine_->GetEngine()) return;
  int line = engine_->GetEngine()->get_error_line();
  report_error(line, engine_->GetEngine()->get_error_message());
}

void ScriptClientBase::report_machine_error() {
  if (!machine_) return;
  int line = machine_->get_error_line();
  report_error(line, machine_->get_error_message());
}

std::wstring ScriptClientBase::error_line_source(int line) {
  if (line <= 0) return {};
  if (engine_->manifest) {
    engine_->manifest       = false;
    dependency_hash_        = engine_->root_digest;
    compilation_.force_text = true;
    auto const saved        = engine_->lines;
    auto       full         = expand_source(engine_->GetSource());
    engine_->lines          = saved;
    if (full.empty()) return {};
    engine_->SetSource(std::move(full));
  }
  return engine::script::error_source(engine_->GetSource(), line);
}

std::vector<char> ScriptClientBase::expand_source(std::vector<char>& source) {
  Timing                      timer(services_);
  auto*                       files = services_.files;
  engine::runtime::ScriptHost bridge(files);
  ::engine::script::Cache     cache{std::wstring(script::CompiledScript::directory()), dependency_hash_ ^ overlay_key_};
  if (auto times = services_.hooks.observer.cache_times) cache.times = times(false);
  engine_->lines = std::make_unique<engine::script::LineMap>();
  auto result    = bridge.expand(
    *engine_.get(),
    compilation_,
    *engine_->lines.get(),
    {engine_->GetPath(), source, std::move(cache), profile_, cache_ != nullptr}
  );
  if (!result) {
    auto& error = result.error();
    if (error.line) {
      engine_->SetSource(std::move(error.source));
      report_error(error.line, error.message);
    } else fail(error.message);
    return {};
  }
  return std::move(*result);
}

bool ScriptClientBase::create_engine() {
  Timing timer(services_, true);
  execution_.reset();
  machine_ = nullptr;

  auto times = services_.hooks.observer.cache_times;
  return engine_->build(
    {*GetDefaultScriptTypeManager(),
     func_,
     services_.hooks,
     profile_,
     dependency_hash_,
     compilation_.hit,
     times ? times(false) : nullptr}
  );
}

bool ScriptClientBase::SetSourceFromFile(std::wstring path) {
  Timing timer(services_);
  bError_ = false;
  errorMessage_.clear();
  execution_.reset();
  machine_ = nullptr;
  if (path.empty()) return fail(missing(path));
  path          = PathProperty::GetUnique(path);
  auto* manager = services_.files;
  if (!manager) return fail(missing(path));
  auto& files = *manager;
  if (cache_ != nullptr) {
    auto                        cached = cache_->find(path, registry_);
    engine::runtime::ScriptHost bridge(&files);
    if (cached != nullptr && bridge.verify(compilation_, *cached.get(), path)) {
      engine_ = std::move(cached);
      return true;
    }
  }
  engine_ = std::make_unique<ScriptEngineData>();
  engine_->SetPath(path);
  engine::runtime::IncludeBatch batch;
  auto                          file = files.include(path, engine::runtime::ReadMode::raw, batch);
  if (!file) return fail(missing(path));
  if (cache_ == nullptr) return SetSource(file->bytes);
  dependency_hash_     = file->hash ^ file->size;
  engine_->root_size   = file->size;
  engine_->GetSource() = std::move(file->bytes);
  return true;
}

bool ScriptClientBase::SetSource(std::string source) {
  auto vect = std::ranges::to<std::vector<char>>(source);
  return SetSource(vect);
}

bool ScriptClientBase::SetSource(std::vector<char>& source) {
  bError_ = false;
  errorMessage_.clear();
  execution_.reset();
  machine_ = nullptr;
  Timing timer(services_);
  dependency_hash_ = ::engine::script::fingerprint(std::as_bytes(std::span(source))) ^ source.size();
  auto normalized  = engine::script::IncludeExpander::normalize(source);
  if (engine_->GetEngine() != nullptr || !engine_->GetSource().empty()) {
    auto path = engine_->GetPath();
    engine_   = std::make_unique<ScriptEngineData>();
    engine_->SetPath(path);
  }
  if (normalized.empty()) return fail(L"Invalid text encoding: " + engine_->GetPath());
  engine_->SetSource(std::move(normalized));
  auto& mapLine = engine_->lines;
  return mapLine->add(
    engine_->GetPath(), 1, script::number<int>(static_cast<double>(std::ranges::count(engine_->GetSource(), '\n')) + 1)
  );
}

bool ScriptClientBase::Compile() {
  if (bError_) return false;
  if (
    cache_ != nullptr
    && engine_->GetEngine() != nullptr
    && engine_->bindings != registry_
    && !SetSourceFromFile(engine_->GetPath())
  )
    return false;
  if (engine_->GetEngine() == nullptr) {
    auto ok = compilation_.compile(*engine_.get(), cache_ != nullptr ? registry_ : 0, [&](bool force) {
      auto source = expand_source(engine_->GetSource());
      if (bError_) return false;
      if (force || !compilation_.hit) engine_->SetSource(std::move(source));
      return true;
    }, [&] { return create_engine(); });
    if (!ok) return bError_ ? false : fail(L"Cannot compile " + engine_->GetPath());
    if (engine_->GetEngine()->get_error()) {
      report_compile_error();
      return false;
    }
    if (cache_ != nullptr && engine_->GetPath().size() != 0) { cache_->publish(engine_->GetPath(), engine_); }
  }

  auto ok  = execution_.attach(engine_->GetEngine(), this);
  machine_ = execution_.get();
  if (!machine_) return fail(L"Cannot create virtual machine");
  if (!ok) report_machine_error();
  return ok;
}

bool ScriptClientBase::Run() {
  if (bError_ || !machine_) return false;
  if (execution_.run()) return true;
  report_machine_error();
  return false;
}

bool ScriptClientBase::Run(std::string target) {
  if (bError_ || !machine_) return false;
  if (!machine_->has_event(target)) {
    std::wstring error;
    error += L"@ not found[" + to_wide(target) + L"]";
    error += L"(イベントが存在しません[" + to_wide(target) + L"])";
    report_error(0, error);
    return false;
  }

  if (execution_.run(target)) return true;
  report_machine_error();
  return false;
}

bool ScriptClientBase::IsEventExists(std::string const& name) {
  if (bError_ || !machine_) return false;
  return machine_->has_event(name);
}

int ScriptClientBase::GetThreadCount() {
  if (machine_ == nullptr) return 0;
  int res = machine_->get_thread_count();
  return res;
}

bool ScriptClientBase::SetArgumentValue(value v, int index) {
  if (index < 0 || index == std::numeric_limits<int>::max()) return false;
  std::scoped_lock guard(argument_lock_);
  v.publish();
  arguments_[index] = std::move(v);
  argument_count_   = std::max(argument_count_, index + 1);
  return true;
}

value ScriptClientBase::CreateRealValue(double r) { return value(&script::real_descriptor, r); }

value ScriptClientBase::CreateBooleanValue(bool b) {
  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  value                res(typeManager->get_boolean_type(), b);
  return res;
}

value ScriptClientBase::CreateStringValue(std::string const& s) {
  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  std::wstring         wstr        = to_wide(s);
  value                res(typeManager->get_string_type(), wstr);
  return res;
}

value ScriptClientBase::CreateStringValue(std::wstring const& s) {
  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  value                res(typeManager->get_string_type(), s);
  return res;
}

value ScriptClientBase::CreateRealArrayValue(std::span<double const> list) {
  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  // The historical empty result carries the empty-string descriptor.
  auto*                type =
    list.empty() ? typeManager->get_string_type() : typeManager->get_array_type(typeManager->get_real_type());
  if (machine_ && list.size() == 2) return machine_->coordinates_.pair(type, list[0], list[1]);
  return value::numbers(type, list);
}

value ScriptClientBase::CreateStringArrayValue(std::vector<std::string>& list) {
  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  value                res(typeManager->get_string_type(), std::wstring());
  for (auto const& element: list) {
    value data = CreateStringValue(element);
    res.append(typeManager->get_array_type(typeManager->get_string_type()), data);
  }

  return res;
}

value ScriptClientBase::CreateStringArrayValue(std::vector<std::wstring>& list) {
  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  value                res(typeManager->get_string_type(), std::wstring());
  for (auto const& element: list) {
    res.append(
      typeManager->get_array_type(typeManager->get_string_type()), value(typeManager->get_string_type(), element)
    );
  }

  return res;
}

value ScriptClientBase::CreateValueArrayValue(std::vector<value>& list) {
  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  value                res(typeManager->get_string_type(), std::wstring());
  auto*                type = typeManager->get_array_type(typeManager->get_real_type());
  for (auto const& data: list) res.append(type, data);
  return res;
}

bool ScriptClientBase::IsRealValue(value& v) {
  if (bError_) return false;
  if (!v.has_data()) return false;

  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  return v.get_type() == typeManager->get_real_type();
}

bool ScriptClientBase::IsBooleanValue(value& v) {
  if (bError_) return false;
  if (!v.has_data()) return false;

  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  return v.get_type() == typeManager->get_boolean_type();
}

bool ScriptClientBase::IsStringValue(value& v) {
  if (bError_) return false;
  if (!v.has_data()) return false;

  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  return v.get_type() == typeManager->get_string_type();
}

bool ScriptClientBase::IsRealArrayValue(value& v) {
  if (bError_) return false;
  if (!v.has_data()) return false;

  script_type_manager* typeManager = GetDefaultScriptTypeManager();
  return v.get_type() == typeManager->get_array_type(typeManager->get_real_type());
}

bool ScriptClientBase::CheckRunInMainThread() {
  if (mainThreadID_ == 0 || mainThreadID_ == client_thread_id()) return true;
  RaiseError(L"This function can call in main thread only.\r\n(メインスレッド以外では実行できません。)");
  return false;
}

std::wstring ScriptClientBase::extend_path(std::wstring path) {
  if (!machine_ || !engine_ || !engine_->lines) return path;
  int          line       = machine_->get_current_line();
  std::wstring pathScript = std::wstring(GetEngine()->lines->path_at(line));

  std::ranges::replace(path, L'\\', L'/');
  for (auto pos = path.find(L"./"); pos != path.npos; pos = path.find(L"./", pos + pathScript.size()))
    path.replace(pos, 2, pathScript);

  return path;
}

// 共通関数：スクリプト引数結果
auto ScriptClientBase::Func_GetScriptArgument(double raw) -> value {
  {
    std::scoped_lock guard(argument_lock_);
    if (raw >= 0 && raw < argument_count_ && raw <= std::numeric_limits<int>::max()) {
      auto it = arguments_.find(static_cast<int>(raw));
      return it == arguments_.end() ? value{} : it->second;
    }
  }
  RaiseError(L"Invalid script argument index.");
  return {};
}

auto ScriptClientBase::Func_GetScriptArgumentCount() -> int {
  std::scoped_lock guard(argument_lock_);
  return argument_count_;
}

auto ScriptClientBase::Func_SetScriptResult(value const& result) -> void {
  result.publish();
  valueRes_ = result;
}

auto ScriptClientBase::Func_Min(double x, double y) -> double { return evaluate_numeric(NumericBinding::min, x, y); }

auto ScriptClientBase::Func_Max(double x, double y) -> double { return evaluate_numeric(NumericBinding::max, x, y); }

auto ScriptClientBase::Func_Log(double x) -> double { return evaluate_numeric(NumericBinding::log, x, 0.); }

auto ScriptClientBase::Func_Log10(double x) -> double { return evaluate_numeric(NumericBinding::log10, x, 0.); }

auto ScriptClientBase::Func_Cos(double x) -> double { return evaluate_numeric(NumericBinding::cos, x, 0.); }

auto ScriptClientBase::Func_Sin(double x) -> double { return evaluate_numeric(NumericBinding::sin, x, 0.); }

auto ScriptClientBase::Func_Tan(double x) -> double { return evaluate_numeric(NumericBinding::tan, x, 0.); }

auto ScriptClientBase::Func_Acos(double x) -> double { return evaluate_numeric(NumericBinding::acos, x, 0.); }

auto ScriptClientBase::Func_Asin(double x) -> double { return evaluate_numeric(NumericBinding::asin, x, 0.); }

auto ScriptClientBase::Func_Atan(double x) -> double { return evaluate_numeric(NumericBinding::atan, x, 0.); }

auto ScriptClientBase::Func_Atan2(double x, double y) -> double {
  return evaluate_numeric(NumericBinding::atan2, x, y);
}

auto ScriptClientBase::api_Rand(double low, double high) -> double {
  if (!CheckRunInMainThread()) return 0.;
  return mt_->GetReal(low, high);
}

auto ScriptClientBase::Func_ToString(script_machine& vm, value const& input) -> ScriptString {
  auto*      type   = vm.get_engine()->get_string_type();
  auto const points = input.points();
  if (input.get_type() == type && !points.empty() && std::ranges::all_of(points, engine::text::scalar)) return {input};
  return {value(type, input.as_string())};
}

auto ScriptClientBase::Func_IntToString(int number) -> std::wstring { return std::to_wstring(number); }

auto ScriptClientBase::Func_ItoA(int number) -> std::wstring { return std::to_wstring(number); }

auto ScriptClientBase::Func_RtoA(double number) -> std::wstring { return std::format(L"{:.6f}", number); }

auto ScriptClientBase::Func_RtoS(std::wstring const& format, double num) -> std::wstring {
  int  space{}, zero{}, fraction{};
  bool decimal{};
  if (format.size() > 65536) return L"error format";
  for (auto ch: format) {
    if (ch > 127) return L"error format";
    if (ch == L'#') ++space;
    if (ch == L'.' && std::exchange(decimal, true)) return L"error format";
    if (ch == L'0') ++(decimal ? fraction : zero);
  }
  if (zero > 0) return std::format(L"{:0{}.{}f}", num, zero, fraction);
  if (space > 0) return std::format(L"{:{}.{}f}", num, space, fraction);
  return {};
}

auto ScriptClientBase::Func_VtoS(std::wstring const& format, value const& input) -> std::wstring {
  std::wstring_view pattern = format;
  bool              left    = pattern.starts_with(L'-');
  if (left) pattern.remove_prefix(1);
  bool pad  = !left && pattern.starts_with(L'0');
  auto read = [&]() -> int {
    int n{};
    while (!pattern.empty() && pattern.front() >= L'0' && pattern.front() <= L'9') {
      n = n * 10 + static_cast<int>(pattern.front() - L'0');
      if (n > 65536) return -1;
      pattern.remove_prefix(1);
    }
    return n;
  };
  int width     = read();
  int precision = -1;
  if (width < 0) return L"error format";
  if (pattern.starts_with(L'.')) {
    pattern.remove_prefix(1);
    precision = read();
    if (precision < 0) return L"error format";
  }
  if (pattern.empty()) return {};
  if (pattern == L"f") {
    if (precision < 0) precision = 6;
    if (left) return std::format(L"{:<{}.{}f}", input.as_real(), width, precision);
    if (pad) return std::format(L"{:0{}.{}f}", input.as_real(), width, precision);
    return std::format(L"{:{}.{}f}", input.as_real(), width, precision);
  }
  if (pattern == L"s") {
    auto bytes = to_mbcs(input.as_string());
    if (precision >= 0 && std::cmp_less(precision, bytes.size())) bytes.resize(static_cast<unsigned>(precision));
    if (std::cmp_greater(width, bytes.size()))
      bytes.insert(left ? bytes.size() : 0, static_cast<unsigned>(width) - bytes.size(), ' ');
    return to_wide(bytes);
  }
  if (pattern != L"d") return L"error format";
  auto n   = script::number<int>(input.as_real());
  auto str = std::to_wstring(n);
  if (precision == 0 && n == 0) str.clear();
  auto digits = str.size() - static_cast<unsigned>(n < 0);
  if (std::cmp_greater(precision, digits))
    str.insert(static_cast<unsigned>(n < 0), static_cast<unsigned>(precision) - digits, L'0');
  if (std::cmp_greater(width, str.size())) {
    bool zeros = pad && precision < 0;
    str.insert(
      left ? str.size() : static_cast<unsigned>(zeros && n < 0),
      static_cast<unsigned>(width) - str.size(),
      zeros ? L'0' : L' '
    );
  }
  return str;
}

auto ScriptClientBase::Func_AtoI(std::wstring const& text) -> int { return utility::number<int>(text); }

auto ScriptClientBase::Func_AtoR(std::wstring const& text) -> double { return utility::number<double>(text); }

auto ScriptClientBase::Func_TrimString(std::wstring const& text) -> std::wstring {
  return text::trim_legacy_wide(text);
}

auto ScriptClientBase::Func_SplitString(std::wstring const& text, std::wstring const& delimiter)
  -> std::vector<std::wstring> {
  return utility::split(text, delimiter);
}

auto ScriptClientBase::Func_GetModuleDirectory() -> std::wstring { return PathProperty::GetModuleDirectory(); }

auto ScriptClientBase::Func_GetMainScriptDirectory() -> std::wstring {
  return PathProperty::GetFileDirectory(GetEngine()->GetPath());
}

auto ScriptClientBase::Func_GetCurrentScriptDirectory(script_machine& vm) -> ScriptString {
  auto&      cache = directory_cache_;
  auto const line  = vm.get_current_line();
  auto*      map   = engine_->lines.get();
  if (map == cache.map.get() && line >= cache.first && line <= cache.last) return {cache.directory};

  auto const entry = map->lookup(line);
  value      directory(
    vm.get_engine()->get_string_type(),
    PathProperty::GetFileDirectory(
      profile_.semantics.current_dir == ::engine::script::CurrentDirMode::root_script ? std::wstring(map->root_path())
                                                                                      : entry.path_
    )
  );
  directory.publish();
  cache = {engine_->lines, entry.lineStart_, entry.lineEnd_, std::move(directory)};
  return {cache.directory};
}

auto ScriptClientBase::Func_GetFileDirectory(std::wstring const& path) -> std::wstring {
  return PathProperty::GetFileDirectory(path);
}

auto ScriptClientBase::Func_GetFilePathList(std::wstring const& path) -> std::vector<std::wstring> {
  return script_listing(PathProperty::GetFileDirectory(path), false);
}

auto ScriptClientBase::Func_GetDirectoryList(std::wstring const& path) -> std::vector<std::wstring> {
  return script_listing(PathProperty::GetFileDirectory(path), true);
}

auto ScriptClientBase::Func_GetCurrentDateTimeS() -> std::wstring { return local_datetime(); }

auto ScriptClientBase::Func_WriteLog(std::wstring const& message) -> void {
  if (services_.log) services_.log(message);
}

auto ScriptClientBase::Func_RaiseError(std::wstring const& message) -> void { RaiseError(message); }

auto ScriptClientBase::Func_SetDefaultCommonDataArea(std::wstring const& area) -> void {
  commonDataManager_->SetDefaultAreaName(to_mbcs(area));
}

auto ScriptClientBase::Func_SetCommonData(script_machine& vm, value const& key, value const& input) -> void {
  commonDataManager_->access<false, true>(vm, {nullptr, key, input});
}

auto ScriptClientBase::Func_GetCommonData(script_machine& vm, value const& key, value const& input) -> value {
  return commonDataManager_->access<false, false>(vm, {nullptr, key, input});
}

auto ScriptClientBase::Func_ClearCommonData() -> void {
  auto&            manager = *GetCommonDataManager();
  std::scoped_lock guard(manager.GetLock());
  if (auto* data = manager.Default()) data->Clear();
}

auto ScriptClientBase::Func_DeleteCommonData(value const& key) -> void {
  auto&            manager = *GetCommonDataManager();
  std::scoped_lock guard(manager.GetLock());
  if (auto* data = manager.Default()) data->DeleteValue(manager.Intern(key));
}

auto
ScriptClientBase::api_SetAreaCommonData(script_machine& vm, value const& area, value const& key, value const& input)
  -> void {
  commonDataManager_->access<true, true>(vm, {&area, key, input});
}

auto
ScriptClientBase::api_GetAreaCommonData(script_machine& vm, value const& area, value const& key, value const& input)
  -> value {
  return commonDataManager_->access<true, false>(vm, {&area, key, input});
}

auto ScriptClientBase::Func_ClearAreaCommonData(std::wstring const& area) -> void {
  auto data = commonDataManager_->GetData(to_mbcs(area));
  if (data != nullptr) data->Clear();
}

auto ScriptClientBase::Func_DeleteAreaCommonData(std::wstring const& area, value const& key) -> void {
  auto data = commonDataManager_->GetData(to_mbcs(area));
  if (data != nullptr) data->DeleteValue(to_mbcs(key.as_string()));
}

auto ScriptClientBase::Func_CreateCommonDataArea(std::wstring const& area) -> void {
  commonDataManager_->CreateArea(to_mbcs(area));
}

auto ScriptClientBase::Func_CopyCommonDataArea(std::wstring const& dst, std::wstring const& src) -> void {
  commonDataManager_->CopyArea(to_mbcs(dst), to_mbcs(src));
}

auto ScriptClientBase::Func_IsCommonDataAreaExists(std::wstring const& area) -> bool {
  return commonDataManager_->IsExists(to_mbcs(area));
}

auto ScriptClientBase::Func_GetCommonDataAreaKeyList() -> std::vector<std::string> {
  return commonDataManager_->GetKeyList();
}

auto ScriptClientBase::Func_GetCommonDataValueKeyList(std::wstring const& area) -> std::vector<std::string> {
  auto data = commonDataManager_->GetData(to_mbcs(area));
  return data != nullptr ? data->GetKeyList() : std::vector<std::string>{};
}

InternedKey const& ScriptCommonDataManager::Key(value const& key) {
  auto           text = key.points();
  std::u32string converted;
  if (text.empty()) {
    auto              source = key.as_string();
    std::wstring_view rest   = source;
    while (!rest.empty()) converted.push_back(engine::text::take_point(rest));
    text = converted;
  }
  auto        hint   = key.hint();
  auto const& cached = intern(text, hint, [&] { return to_mbcs(key.as_string()); });
  if (hint != cached.slot) key.remember(static_cast<std::uint32_t>(cached.slot));
  return cached;
}

ScriptCommonData::~ScriptCommonData() = default;

ScriptCommonDataManager::~ScriptCommonDataManager() = default;

bool ScriptCommonData::ReadRecord(RecordBuffer& record, bool replay) {
  auto values = engine::runtime::read_common(record, *ScriptClientBase::GetDefaultScriptTypeManager(), replay);
  if (!values) return false;
  std::scoped_lock guard(*gate_);
  fields_.replace(std::move(*values));
  gate_->invalidate();
  return true;
}

bool ScriptCommonData::WriteRecord(RecordBuffer& record) {
  std::scoped_lock guard(*gate_);
  return engine::runtime::write_common(record, fields_.rows());
}
}  // namespace engine::runtime

engine::runtime::ScriptCommonDataManager::ScriptCommonDataManager(std::uint64_t main_thread_id):
  main_thread_id_(main_thread_id) {}

void engine::runtime::ScriptCommonDataManager::Clear() { clear(); }

void engine::runtime::ScriptCommonDataManager::CreateArea(std::string const& name) { create(name); }

void engine::runtime::ScriptCommonDataManager::CopyArea(std::string const& dest, std::string const& src) {
  copy({dest, src});
}
