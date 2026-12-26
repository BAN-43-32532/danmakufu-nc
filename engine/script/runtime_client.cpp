module dnc.engine.script.client;
import std;
import dnc.engine.script.bind;
import dnc.engine.core.record;
import dnc.engine.core.directory;
import dnc.engine.script.native;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.asset.unicode;
import dnc.engine.core.utility;

namespace engine::runtime {
using script::evaluate_numeric;
using script::to_mbcs;
using script::to_wide;
using utility::PathProperty;

void ScriptEngineCache::clear_contents() { clear(); }

namespace {
constexpr auto sx = std::to_underlying(script::Dialect::ph3sx);
constexpr auto zl = std::to_underlying(script::Dialect::zlabel);

enum class CoreConstant { null_value [[= script::ScriptConst{"NULL"}]] };
enum class StandardConstant {
  inf [[= script::ScriptConst{"INF", sx}]],
  nan [[= script::ScriptConst{"NAN", sx}]],
  float_type_subnormal [[= script::ScriptConst{"FLOAT_TYPE_SUBNORMAL", sx}]],
  float_type_normal [[= script::ScriptConst{"FLOAT_TYPE_NORMAL", sx}]],
  float_type_zero [[= script::ScriptConst{"FLOAT_TYPE_ZERO", sx}]],
  float_type_infinity [[= script::ScriptConst{"FLOAT_TYPE_INFINITY", sx}]],
  float_type_nan [[= script::ScriptConst{"FLOAT_TYPE_NAN", sx}]],
  var_int [[= script::ScriptConst{"VAR_INT", sx}]],
  var_float [[= script::ScriptConst{"VAR_FLOAT", sx}]],
  var_char [[= script::ScriptConst{"VAR_CHAR", sx}]],
  var_bool [[= script::ScriptConst{"VAR_BOOL", sx}]],
  var_array [[= script::ScriptConst{"VAR_ARRAY", sx}]],
  var_string [[= script::ScriptConst{"VAR_STRING", sx}]],
  lerp_linear [[= script::ScriptConst{"LERP_LINEAR", sx}]],
  lerp_smooth [[= script::ScriptConst{"LERP_SMOOTH", sx}]],
  lerp_smoother [[= script::ScriptConst{"LERP_SMOOTHER", sx}]],
  lerp_accelerate [[= script::ScriptConst{"LERP_ACCELERATE", sx}]],
  lerp_decelerate [[= script::ScriptConst{"LERP_DECELERATE", sx}]],
  math_pi [[= script::ScriptConst{"M_PI", sx}]],
  math_pi_2 [[= script::ScriptConst{"M_PI_2", sx}]],
  math_pi_4 [[= script::ScriptConst{"M_PI_4", sx}]],
  math_pi_x2 [[= script::ScriptConst{"M_PI_X2", sx}]],
  math_pi_x4 [[= script::ScriptConst{"M_PI_X4", sx}]],
  math_1_pi [[= script::ScriptConst{"M_1_PI", sx}]],
  math_2_pi [[= script::ScriptConst{"M_2_PI", sx}]],
  math_sqrtpi [[= script::ScriptConst{"M_SQRTPI", sx}]],
  math_1_sqrtpi [[= script::ScriptConst{"M_1_SQRTPI", sx}]],
  math_2_sqrtpi [[= script::ScriptConst{"M_2_SQRTPI", sx}]],
  math_sqrt2 [[= script::ScriptConst{"M_SQRT2", sx}]],
  math_sqrt2_2 [[= script::ScriptConst{"M_SQRT2_2", sx}]],
  math_sqrt2_x2 [[= script::ScriptConst{"M_SQRT2_X2", sx}]],
  math_e [[= script::ScriptConst{"M_E", sx}]],
  math_log2e [[= script::ScriptConst{"M_LOG2E", sx}]],
  math_log10e [[= script::ScriptConst{"M_LOG10E", sx}]],
  math_ln2 [[= script::ScriptConst{"M_LN2", sx}]],
  math_ln10 [[= script::ScriptConst{"M_LN10", sx}]],
  math_phi [[= script::ScriptConst{"M_PHI", sx}]],
  math_1_phi [[= script::ScriptConst{"M_1_PHI", sx}]],
  status_invalid [[= script::ScriptConst{"STATUS_INVALID", sx}]],
  status_loading [[= script::ScriptConst{"STATUS_LOADING", sx}]],
  status_loaded [[= script::ScriptConst{"STATUS_LOADED", sx}]],
  status_running [[= script::ScriptConst{"STATUS_RUNNING", sx}]],
  status_paused [[= script::ScriptConst{"STATUS_PAUSED", sx}]],
  status_closing [[= script::ScriptConst{"STATUS_CLOSING", sx}]],
};

template<int I>
value constant_value(script_machine* vm, int, value const*) {
  using namespace std::numbers;
  [[maybe_unused]] constexpr double sqrtp = 1.772453850905516;
  constexpr auto key = static_cast<StandardConstant>(I);
  if constexpr (key == StandardConstant::inf) return {vm->get_engine()->get_real_type(), std::numeric_limits<double>::infinity()};
  if constexpr (key == StandardConstant::nan) return {vm->get_engine()->get_real_type(), std::numeric_limits<double>::quiet_NaN()};
  if constexpr (key == StandardConstant::float_type_subnormal) return value::integer(std::fpclassify(std::numeric_limits<double>::denorm_min()));
  if constexpr (key == StandardConstant::float_type_normal) return value::integer(std::fpclassify(1.));
  if constexpr (key == StandardConstant::float_type_zero) return value::integer(std::fpclassify(0.));
  if constexpr (key == StandardConstant::float_type_infinity) return value::integer(std::fpclassify(std::numeric_limits<double>::infinity()));
  if constexpr (key == StandardConstant::float_type_nan) return value::integer(std::fpclassify(std::numeric_limits<double>::quiet_NaN()));
  if constexpr (key == StandardConstant::var_int) return value::integer(1);
  if constexpr (key == StandardConstant::var_float) return value::integer(2);
  if constexpr (key == StandardConstant::var_char) return value::integer(4);
  if constexpr (key == StandardConstant::var_bool) return value::integer(8);
  if constexpr (key == StandardConstant::var_array) return value::integer(16);
  if constexpr (key == StandardConstant::var_string) return value::integer(64);
  if constexpr (key == StandardConstant::lerp_linear) return value::integer(0);
  if constexpr (key == StandardConstant::lerp_smooth) return value::integer(1);
  if constexpr (key == StandardConstant::lerp_smoother) return value::integer(2);
  if constexpr (key == StandardConstant::lerp_accelerate) return value::integer(3);
  if constexpr (key == StandardConstant::lerp_decelerate) return value::integer(4);
  if constexpr (key == StandardConstant::math_pi) return {vm->get_engine()->get_real_type(), pi};
  if constexpr (key == StandardConstant::math_pi_2) return {vm->get_engine()->get_real_type(), pi / 2};
  if constexpr (key == StandardConstant::math_pi_4) return {vm->get_engine()->get_real_type(), pi / 4};
  if constexpr (key == StandardConstant::math_pi_x2) return {vm->get_engine()->get_real_type(), 2 * pi};
  if constexpr (key == StandardConstant::math_pi_x4) return {vm->get_engine()->get_real_type(), 4 * pi};
  if constexpr (key == StandardConstant::math_1_pi) return {vm->get_engine()->get_real_type(), 1 / pi};
  if constexpr (key == StandardConstant::math_2_pi) return {vm->get_engine()->get_real_type(), 2 / pi};
  if constexpr (key == StandardConstant::math_sqrtpi) return {vm->get_engine()->get_real_type(), sqrtp};
  if constexpr (key == StandardConstant::math_1_sqrtpi) return {vm->get_engine()->get_real_type(), 1 / sqrtp};
  if constexpr (key == StandardConstant::math_2_sqrtpi) return {vm->get_engine()->get_real_type(), 2 / sqrtp};
  if constexpr (key == StandardConstant::math_sqrt2) return {vm->get_engine()->get_real_type(), sqrt2};
  if constexpr (key == StandardConstant::math_sqrt2_2) return {vm->get_engine()->get_real_type(), sqrt2 / 2};
  if constexpr (key == StandardConstant::math_sqrt2_x2) return {vm->get_engine()->get_real_type(), 2 * sqrt2};
  if constexpr (key == StandardConstant::math_e) return {vm->get_engine()->get_real_type(), e};
  if constexpr (key == StandardConstant::math_log2e) return {vm->get_engine()->get_real_type(), log2e};
  if constexpr (key == StandardConstant::math_log10e) return {vm->get_engine()->get_real_type(), log10e};
  if constexpr (key == StandardConstant::math_ln2) return {vm->get_engine()->get_real_type(), ln2};
  if constexpr (key == StandardConstant::math_ln10) return {vm->get_engine()->get_real_type(), ln10};
  if constexpr (key == StandardConstant::math_phi) return {vm->get_engine()->get_real_type(), phi};
  if constexpr (key == StandardConstant::math_1_phi) return {vm->get_engine()->get_real_type(), 1 / phi};
  if constexpr (key == StandardConstant::status_invalid) return value::integer(0);
  if constexpr (key == StandardConstant::status_loading) return value::integer(1);
  if constexpr (key == StandardConstant::status_loaded) return value::integer(2);
  if constexpr (key == StandardConstant::status_running) return value::integer(3);
  if constexpr (key == StandardConstant::status_paused) return value::integer(4);
  if constexpr (key == StandardConstant::status_closing) return value::integer(5);
}

constexpr auto common_function = script::collect_bindings<ScriptClientBase, script::DxAdapter>(
  std::to_underlying(script::Dialect::core), "GetScriptArgument");
constexpr auto common_constants = script::collect_constants<CoreConstant, function,
  [](std::string_view name, auto) { return script::dx_constant<0>(name); }>();
constexpr auto standard_constants = script::collect_constants<StandardConstant, function,
  [](std::string_view name, auto id) { return function{name, constant_value<decltype(id)::value>, 0}; }>();
static_assert(common_function.size() == 48);

struct Timing {
  ClientServices const& ports;
  std::uint8_t          previous{};

  explicit Timing(ClientServices const& source, bool compile = false):
    ports(source), previous(source.enter ? (*source.enter)(compile) : 0) {}

  Timing(Timing const&)                    = delete;
  Timing(Timing&&)                         = delete;
  auto operator=(Timing const&) -> Timing& = delete;
  auto operator=(Timing&&) -> Timing&      = delete;

  ~Timing() {
    if (ports.enter && ports.leave) (*ports.leave)(previous);
  }
};

auto missing(std::wstring const& path) -> std::wstring {
  return L"Cannot open file \"" + PathProperty::reduce_module_directory(path) + L"\"";
}
}  // namespace

auto ScriptClientBase::bindings() -> std::span<function const> { return common_function; }

ScriptClientBase::ScriptClientBase(ClientServices const& services, script::DialectProfile profile):
  services_(services), profile_(services.dialect.value_or(profile)), registry_(profile_.fingerprint()) {
  b_error_          = false;
  engine_           = std::make_unique<ScriptEngineData>();
  machine_          = nullptr;
  client_thread_id_ = 0;
  id_script_        = ID_SCRIPT_FREE;
  value_res_        = value();

  common_data_manager_ = std::make_unique<ScriptCommonDataManager>();
  mt_                  = std::make_unique<ScriptRandom>(services.seed, services.observe);
  add_function<common_function>();
  add_function<common_constants>();
  if (profile_.enabled & (sx | zl)) {
    register_standard();
    add_function<standard_constants>();
  }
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
  if (b_error_) return;
  b_error_               = true;
  std::wstring error_pos = error_line_source(line);

  client_error_ = engine::runtime::source_error(*engine_->lines.get(), line, message, error_pos);
}

void ScriptClientBase::report_compile_error() {
  if (!engine_ || !engine_->compiled_engine()) return;
  int line = engine_->compiled_engine()->get_error_line();
  report_error(line, engine_->compiled_engine()->get_error_message());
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
    auto       full         = expand_source(engine_->get_source());
    engine_->lines          = saved;
    if (full.empty()) return {};
    engine_->set_source(std::move(full));
  }
  return engine::script::error_source(engine_->get_source(), line);
}

std::vector<char> ScriptClientBase::expand_source(std::vector<char>& source) {
  Timing                      timer(services_);
  auto*                       files = services_.files;
  engine::runtime::ScriptHost bridge(files);
  ::engine::script::Cache     cache{std::wstring(script::CompiledScript::directory()), dependency_hash_ ^ overlay_key_};
  cache.times    = services_.hooks.observer().times();
  engine_->lines = std::make_unique<engine::script::LineMap>();
  auto result    = bridge.expand(
    *engine_.get(),
    compilation_,
    *engine_->lines.get(),
    {engine_->get_path(), source, std::move(cache), profile_, cache_ != nullptr}
  );
  if (!result) {
    auto& error = result.error();
    if (error.line) {
      engine_->set_source(std::move(error.source));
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

  return engine_->build(
    {*get_default_script_type_manager(),
     func_,
     services_.hooks,
     profile_,
     dependency_hash_,
     compilation_.hit,
     services_.hooks.observer().times()}
  );
}

bool ScriptClientBase::set_source_from_file(std::wstring path) {
  Timing timer(services_);
  b_error_ = false;
  client_error_.clear();
  execution_.reset();
  machine_ = nullptr;
  if (path.empty()) return fail(missing(path));
  path          = PathProperty::get_unique(path);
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
  engine_->set_path(path);
  engine::runtime::IncludeBatch batch;
  auto                          file = files.include(io::utf8_path(path), engine::runtime::ReadMode::raw, batch);
  if (!file) return fail(missing(path));
  if (cache_ == nullptr) return set_source(file->bytes);
  dependency_hash_      = file->hash ^ file->size;
  engine_->root_size    = file->size;
  engine_->get_source() = std::move(file->bytes);
  return true;
}

bool ScriptClientBase::set_source(std::string source) {
  auto vect = std::ranges::to<std::vector<char>>(source);
  return set_source(vect);
}

bool ScriptClientBase::set_source(std::vector<char>& source) {
  b_error_ = false;
  client_error_.clear();
  execution_.reset();
  machine_ = nullptr;
  Timing timer(services_);
  dependency_hash_ = ::engine::script::fingerprint(std::as_bytes(std::span(source))) ^ source.size();
  auto normalized  = engine::script::IncludeExpander::normalize(source);
  if (engine_->compiled_engine() != nullptr || !engine_->get_source().empty()) {
    auto path = engine_->get_path();
    engine_   = std::make_unique<ScriptEngineData>();
    engine_->set_path(path);
  }
  if (normalized.empty()) return fail(L"Invalid text encoding: " + engine_->get_path());
  engine_->converted_root = !std::string_view(source.data(), source.size()).starts_with("\xff\xfe");
  engine_->set_source(std::move(normalized));
  auto& map_line = engine_->lines;
  return map_line->add(
    engine_->get_path(),
    1,
    script::number<int>(static_cast<double>(std::ranges::count(engine_->get_source(), '\n')) + 1)
  );
}

bool ScriptClientBase::compile_source_unit() {
  if (b_error_) return false;
  if (
    cache_ != nullptr
    && engine_->compiled_engine() != nullptr
    && engine_->bindings != registry_
    && !set_source_from_file(engine_->get_path())
  )
    return false;
  if (engine_->compiled_engine() == nullptr) {
    auto ok = compilation_.compile(*engine_.get(), cache_ != nullptr ? registry_ : 0, [&](bool force) {
      auto source = expand_source(engine_->get_source());
      if (b_error_) return false;
      if (force || !compilation_.hit) engine_->set_source(std::move(source));
      return true;
    }, [&] { return create_engine(); });
    if (!ok) return b_error_ ? false : fail(L"Cannot compile " + engine_->get_path());
    if (engine_->compiled_engine()->get_error()) {
      report_compile_error();
      return false;
    }
    if (cache_ && !engine_->used_fallback && !engine_->get_path().empty())
      cache_->publish(engine_->get_path(), engine_);
  }

  auto ok  = execution_.attach(engine_->compiled_engine(), this);
  machine_ = execution_.get();
  if (!machine_) return fail(L"Cannot create virtual machine");
  if (!ok) report_machine_error();
  return ok;
}

bool ScriptClientBase::run_script() {
  if (b_error_ || !machine_) return false;
  if (execution_.run()) return true;
  report_machine_error();
  return false;
}

bool ScriptClientBase::run_script(std::string target) {
  if (b_error_ || !machine_) return false;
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

bool ScriptClientBase::is_event_exists(std::string const& name) {
  if (b_error_ || !machine_) return false;
  return machine_->has_event(name);
}

int ScriptClientBase::thread_count_now() {
  if (machine_ == nullptr) return 0;
  int res = machine_->get_thread_count();
  return res;
}

bool ScriptClientBase::set_argument_value(value v, int index) {
  if (index < 0 || index == std::numeric_limits<int>::max()) return false;
  std::scoped_lock guard(argument_lock_);
  v.publish();
  arguments_[index] = std::move(v);
  argument_count_   = std::max(argument_count_, index + 1);
  return true;
}

value ScriptClientBase::create_real_value(double r) { return value(&script::real_descriptor, r); }

value ScriptClientBase::create_boolean_value(bool b) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_boolean_type(), b);
  return res;
}

value ScriptClientBase::create_string_value(std::string const& s) {
  script_type_manager* script_types = get_default_script_type_manager();
  std::wstring         wstr         = to_wide(s);
  value                res(script_types->get_string_type(), wstr);
  return res;
}

value ScriptClientBase::create_string_value(std::wstring const& s) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_string_type(), s);
  return res;
}

value ScriptClientBase::create_real_array_value(std::span<double const> list) {
  script_type_manager* script_types = get_default_script_type_manager();
  // The historical empty result carries the empty-string descriptor.
  auto*                type =
    list.empty() ? script_types->get_string_type() : script_types->get_array_type(script_types->get_real_type());
  if (machine_ && list.size() == 2) return machine_->coordinates_.pair(type, list[0], list[1]);
  return value::numbers(type, list);
}

value ScriptClientBase::create_string_array_value(std::vector<std::string>& list) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_string_type(), std::wstring());
  for (auto const& element: list) {
    value data = create_string_value(element);
    res.append(script_types->get_array_type(script_types->get_string_type()), data);
  }

  return res;
}

value ScriptClientBase::create_string_array_value(std::vector<std::wstring>& list) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_string_type(), std::wstring());
  for (auto const& element: list) {
    res.append(
      script_types->get_array_type(script_types->get_string_type()), value(script_types->get_string_type(), element)
    );
  }

  return res;
}

value ScriptClientBase::create_value_array_value(std::vector<value>& list) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_string_type(), std::wstring());
  auto*                type = script_types->get_array_type(script_types->get_real_type());
  for (auto const& data: list) res.append(type, data);
  return res;
}

bool ScriptClientBase::is_real_value(value& v) {
  if (b_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_real_type();
}

bool ScriptClientBase::is_boolean_value(value& v) {
  if (b_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_boolean_type();
}

bool ScriptClientBase::is_string_value(value& v) {
  if (b_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_string_type();
}

bool ScriptClientBase::is_real_array_value(value& v) {
  if (b_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_array_type(script_types->get_real_type());
}

bool ScriptClientBase::check_run_in_main_thread() {
  if (client_thread_id_ == 0 || client_thread_id_ == client_thread_id()) return true;
  report_script_error(L"This function can call in main thread only.\r\n(メインスレッド以外では実行できません。)");
  return false;
}

std::wstring ScriptClientBase::extend_path(std::wstring path) {
  if (!machine_ || !engine_ || !engine_->lines) return path;
  int          line        = machine_->get_current_line();
  std::wstring path_script = std::wstring(compiled_engine()->lines->path_at(line));

  std::ranges::replace(path, L'\\', L'/');
  for (auto pos = path.find(L"./"); pos != path.npos; pos = path.find(L"./", pos + path_script.size()))
    path.replace(pos, 2, path_script);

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
  report_script_error(L"Invalid script argument index.");
  return {};
}

auto ScriptClientBase::Func_GetScriptArgumentCount() -> int {
  std::scoped_lock guard(argument_lock_);
  return argument_count_;
}

auto ScriptClientBase::Func_SetScriptResult(value const& result) -> void {
  result.publish();
  value_res_ = result;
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

auto ScriptClientBase::api_rand(double low, double high) -> double {
  if (!check_run_in_main_thread()) return 0.;
  if (profile_.enabled & sx) ++random_count_;
  return mt_->get_real(low, high);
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
  if (!zero && !space) return {};
  auto result =
    zero ? std::format(L"{:0{}.{}f}", num, zero, fraction) : std::format(L"{:{}.{}f}", num, space, fraction);

  // Woo's CRT rounds exact decimal ties away from zero. If |num| * 2^(p+1)
  // is an odd integer m, the scaled decimal is m * 5^p / 2. Since 5^p is
  // 1 modulo 4, only m = 1 (mod 4) rounded down to an even last digit.
  // A tie cannot require more than the binary significand's precision.
  if (num != 0 && std::isfinite(num)) {
    int        exponent{};
    auto const mantissa = std::frexp(std::abs(num), &exponent);
    auto const bits     = exponent + fraction + 1;
    if (bits > 0 && bits <= std::numeric_limits<double>::digits && std::fmod(std::ldexp(mantissa, bits), 4.0) == 1.0)
      ++result.back();
  }
  return result;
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

auto ScriptClientBase::Func_GetModuleDirectory() -> std::wstring { return PathProperty::get_module_directory(); }

auto ScriptClientBase::Func_GetMainScriptDirectory() -> std::wstring {
  return PathProperty::get_file_directory(compiled_engine()->get_path());
}

auto ScriptClientBase::Func_GetCurrentScriptDirectory(script_machine& vm) -> ScriptString {
  auto&      cache = directory_cache_;
  auto const line  = vm.get_directory_line();
  auto*      map   = engine_->lines.get();
  if (map == cache.map.get() && line >= cache.first && line <= cache.last) return {cache.directory};

  auto const entry = map->lookup(line);
  value      directory(
    vm.get_engine()->get_string_type(),
    PathProperty::get_file_directory(
      profile_.semantics.current_dir == ::engine::script::CurrentDirMode::root_script ? std::wstring(map->root_path())
                                                                                      : entry.path_
    )
  );
  directory.publish();
  cache = {engine_->lines, entry.line_start_, entry.line_end_, std::move(directory)};
  return {cache.directory};
}

auto ScriptClientBase::Func_GetFileDirectory(std::wstring const& path) -> std::wstring {
  return PathProperty::get_file_directory(path);
}

auto ScriptClientBase::Func_GetFilePathList(std::wstring const& path) -> std::vector<std::wstring> {
  return script_listing(PathProperty::get_file_directory(path), false);
}

auto ScriptClientBase::Func_GetDirectoryList(std::wstring const& path) -> std::vector<std::wstring> {
  return script_listing(PathProperty::get_file_directory(path), true);
}

auto ScriptClientBase::Func_GetCurrentDateTimeS() -> std::wstring { return local_datetime(); }

auto ScriptClientBase::Func_WriteLog(std::wstring const& message) -> void {
  if (services_.log) (*services_.log)(message);
}

auto ScriptClientBase::Func_RaiseError(std::wstring const& message) -> void { report_script_error(message); }

auto ScriptClientBase::Func_SetDefaultCommonDataArea(std::wstring const& area) -> void {
  common_data_manager_->set_default_area_name(script::common_key(area));
}

auto ScriptClientBase::Func_SetCommonData(script_machine& vm, value const& key, value const& input) -> void {
  common_data_manager_->access<false, true>(vm, {nullptr, key, input});
}

auto ScriptClientBase::Func_GetCommonData(script_machine& vm, value const& key, value const& input) -> value {
  return common_data_manager_->access<false, false>(vm, {nullptr, key, input});
}

auto ScriptClientBase::Func_ClearCommonData() -> void {
  auto&            manager = *get_common_data_manager();
  std::scoped_lock guard(manager.get_lock());
  if (auto* data = manager.default_area()) data->clear_contents();
}

auto ScriptClientBase::Func_DeleteCommonData(value const& key) -> void {
  auto&            manager = *get_common_data_manager();
  std::scoped_lock guard(manager.get_lock());
  if (auto* data = manager.default_area()) data->delete_value(manager.intern_name(key));
}

auto
ScriptClientBase::api_set_area_common_data(script_machine& vm, value const& area, value const& key, value const& input)
  -> void {
  common_data_manager_->access<true, true>(vm, {&area, key, input});
}

auto
ScriptClientBase::api_get_area_common_data(script_machine& vm, value const& area, value const& key, value const& input)
  -> value {
  return common_data_manager_->access<true, false>(vm, {&area, key, input});
}

auto ScriptClientBase::Func_ClearAreaCommonData(std::wstring const& area) -> void {
  auto data = common_data_manager_->get_data(script::common_key(area));
  if (data != nullptr) data->clear_contents();
}

auto ScriptClientBase::Func_DeleteAreaCommonData(std::wstring const& area, value const& key) -> void {
  auto data = common_data_manager_->get_data(script::common_key(area));
  if (data != nullptr) data->delete_value(script::common_key(key.as_string()));
}

auto ScriptClientBase::Func_CreateCommonDataArea(std::wstring const& area) -> void {
  common_data_manager_->create_area(script::common_key(area));
}

auto ScriptClientBase::Func_CopyCommonDataArea(std::wstring const& dst, std::wstring const& src) -> void {
  common_data_manager_->copy_area(script::common_key(dst), script::common_key(src));
}

auto ScriptClientBase::Func_IsCommonDataAreaExists(std::wstring const& area) -> bool {
  return common_data_manager_->is_exists(script::common_key(area));
}

auto ScriptClientBase::Func_GetCommonDataAreaKeyList() -> std::vector<std::wstring> {
  return common_data_manager_->get_key_list()
       | std::views::transform(script::common_name)
       | std::ranges::to<std::vector>();
}

auto ScriptClientBase::Func_GetCommonDataValueKeyList(std::wstring const& area) -> std::vector<std::wstring> {
  auto data = common_data_manager_->get_data(script::common_key(area));
  if (!data) return {};
  return data->get_key_list() | std::views::transform(script::common_name) | std::ranges::to<std::vector>();
}

InternedKey const& ScriptCommonDataManager::intern_key(value const& key) {
  auto           text = key.points();
  std::u32string converted;
  if (text.empty()) {
    auto              source = key.as_string();
    std::wstring_view rest   = source;
    while (!rest.empty()) converted.push_back(engine::text::take_point(rest));
    text = converted;
  }
  auto        hint   = key.hint();
  auto const& cached = intern(text, hint, [&] { return script::common_key(key.as_string()); });
  if (hint != cached.slot) key.remember(static_cast<std::uint32_t>(cached.slot));
  return cached;
}

ScriptCommonData::~ScriptCommonData() = default;

ScriptCommonDataManager::~ScriptCommonDataManager() = default;

bool ScriptCommonData::read_record(RecordBuffer& record, bool replay) {
  auto values = engine::runtime::read_common(record, *ScriptClientBase::get_default_script_type_manager(), replay);
  if (!values) return false;
  std::scoped_lock guard(*gate_);
  tokens_.clear();
  fields_.replace(std::move(*values));
  gate_->invalidate();
  return true;
}

bool ScriptCommonData::write_record(RecordBuffer& record) {
  std::scoped_lock guard(*gate_);
  return engine::runtime::write_common(record, fields_.rows());
}
}  // namespace engine::runtime

engine::runtime::ScriptCommonDataManager::ScriptCommonDataManager(std::uint64_t main_thread_id):
  main_thread_id_(main_thread_id) {}

void engine::runtime::ScriptCommonDataManager::clear_contents() { clear(); }

void engine::runtime::ScriptCommonDataManager::create_area(std::string const& name) { create(name); }

void engine::runtime::ScriptCommonDataManager::copy_area(std::string const& dest, std::string const& src) {
  copy({dest, src});
}

namespace engine::runtime {
auto ScriptCommonDataManager::load_handle(std::string const& name, std::string const& key, value const* initial)
  -> std::int64_t {
  std::lock_guard lock(gate());
  auto area = get(name);
  if (!area) return 0;
  if (!area->contains(key)) {
    if (!initial) return 0;
    area->set(key, *initial);
  }
  if (auto it = area->tokens_.find(key); it != area->tokens_.end()) return it->second;
  std::size_t index{};
  for (; index < slots_.size(); ++index) {
    auto& slot = slots_[index];
    auto old = slot.area.lock();
    if (!old || old != get(slot.name) || !old->tokens_.contains(slot.key)) break;
  }
  if (index >= 0xffffffffu) return 0;
  if (index == slots_.size()) slots_.emplace_back();
  static std::atomic<std::uint64_t> generation{1};
  auto gen = generation.fetch_add(1, std::memory_order_relaxed);
  if (gen > 0x7fffffff) return 0;
  auto token = (gen << 32) | (index + 1);
  slots_[index] = {area, name, key, token};
  area->tokens_[key] = token;
  return static_cast<std::int64_t>(token);
}

auto ScriptCommonDataManager::access_handle(std::int64_t id, value* read, value const* write) -> bool {
  std::lock_guard lock(gate());
  auto index = static_cast<std::uint32_t>(id) - 1u;
  if (index >= slots_.size()) return false;
  auto const& slot = slots_[index];
  if (slot.token != static_cast<std::uint64_t>(id)) return false;
  auto area = slot.area.lock();
  if (!area || area != get(slot.name)) return false;
  auto it = area->tokens_.find(slot.key);
  if (it == area->tokens_.end() || it->second != slot.token || !area->contains(slot.key)) return false;
  if (read) *read = area->get(slot.key);
  if (write) area->set(slot.key, *write);
  return true;
}

namespace {
using Node = record::CommonValue;

// Common keys still use the legacy CP932 or escaped Unicode key scheme.
auto area_key(std::string_view key) -> std::string {
  return script::common_key(script::to_script_text(key));
}

auto point_string(auto& types, std::u32string_view input) -> value {
  auto* type = types.get_string_type();
  auto result = value::from_cell(script::Value::sequence(type));
  for (auto ch : input) result.append(type, value{types.get_char_type(), ch});
  return result;
}

auto to_node(value const& v, unsigned depth, unsigned& budget) -> std::optional<Node> {
  if (!depth || !budget || !v.has_data()) return {};
  --budget;
  if (v.is_integer()) return Node{v.as_int()};
  if (v.numeric()) return Node{v.as_real()};
  if (!v.owns_array()) {
    if (v.get_type() == &script::char_descriptor) {
      if (v.as_char() > 0xffff || !text::scalar(v.as_char())) return {};
      return Node{static_cast<std::uint16_t>(v.as_char())};
    }
    return Node{v.as_boolean()};
  }
  std::vector<Node> list;
  if (v.get_type()->get_element() == &script::char_descriptor) {
    // Script strings use Unicode scalars internally. Native files count UTF-16 units.
    auto unit = [&](std::uint16_t ch) { list.push_back(Node{ch}); };
    for (auto ch : v.points()) {
      if (!text::scalar(ch) || !budget) return {};
      --budget;
      if (ch <= 0xffff) unit(static_cast<std::uint16_t>(ch));
      else {
        if (!budget) return {};
        --budget;
        ch -= 0x10000;
        unit(static_cast<std::uint16_t>(0xd800 + (ch >> 10)));
        unit(static_cast<std::uint16_t>(0xdc00 + (ch & 0x3ff)));
      }
    }
    return Node{std::move(list)};
  }
  for (unsigned i{}; i < v.length_as_array(); ++i) {
    auto item = to_node(v.index_as_array(i), depth - 1, budget);
    if (!item) return {};
    list.push_back(std::move(*item));
  }
  return Node{std::move(list)};
}

auto from_node(script_type_manager& types, Node const& node) -> value {
  auto const& data = node.value;
  switch (data.index()) {
    case 0: return value::integer(std::get<0>(data));
    case 1: return {types.get_real_type(), std::get<1>(data)};
    case 2: return {types.get_char_type(), static_cast<char32_t>(std::get<2>(data))};
    case 3: return {types.get_boolean_type(), std::get<3>(data)};
    default: {
      auto const& list = std::get<4>(data);
      if (!list.empty() && std::ranges::all_of(list, [](auto const& v) { return v.value.index() == 2; })) {
        std::u32string points;
        points.reserve(list.size());
        for (std::size_t i{}; i < list.size(); ++i) {
          char32_t ch = std::get<2>(list[i].value);
          if (ch >= 0xd800 && ch <= 0xdbff) {
            if (++i == list.size()) return {};
            auto low = std::get<2>(list[i].value);
            if (low < 0xdc00 || low > 0xdfff) return {};
            ch = 0x10000 + ((ch - 0xd800) << 10) + low - 0xdc00;
          }
          if (!text::scalar(ch)) return {};
          points.push_back(ch);
        }
        return point_string(types, points);
      }
      auto first = list.empty() ? value{} : from_node(types, list.front());
      auto* type = types.get_array_type(list.empty() ? nullptr : first.get_type());
      auto result = value::from_cell(script::Value::sequence(type));
      for (std::size_t i{}; i < list.size(); ++i) {
        auto item = i ? from_node(types, list[i]) : first;
        if (!item.has_data()) return {};
        result.append(type, item);
      }
      return result;
    }
  }
}
}  // namespace

bool ScriptClientBase::common_file(std::string_view area, std::string_view path, bool save) {
  constexpr std::string_view magic{"DNHCDR\0\0", 8};
  if (path.empty() || path.contains('\0')) return false;
  auto name = area_key(area);
  auto& manager = *common_data_manager_;
  if (save) {
    bool wide = profile_.active == script::Dialect::zlabel;
    record::UntypedRecordFile data{.version = wide ? 0x26d0010004000000ULL : 0x026d0005ULL,
                                    .entries = {}, .version_bytes = wide ? 8u : 4u};
    {
      std::lock_guard lock(manager.gate());
      auto src = manager.get_data(name);
      if (!src) return false;
      unsigned budget = 1u << 20;
      for (auto const& key : src->get_key_list()) {
        auto item = src->get_value(key);
        auto& entry = data.entries.emplace_back(key, std::vector<char>{});
        if (!item.has_data()) continue;
        auto node = to_node(item, 64, budget);
        if (!node) return false;
        auto encoded = record::encode_common(*node);
        if (!encoded) return false;
        entry.data = std::move(*encoded);
      }
    }
    auto encoded = record::encode_untyped_record(data, magic);
    if (!encoded) return false;
    std::error_code ec;
    auto native = io::native_path(path);
    auto parent = std::filesystem::path(native).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    return !ec && io::atomic_write(native, std::as_bytes(std::span(*encoded)), true, {}, {}).has_value();
  }
  auto data = record::read_untyped_record(path, magic);
  auto dest = manager.make_area();
  if (!data) {
    RecordBuffer classic;
    if (!classic.read_from_file(path) || !dest->read_record(classic)) return false;
  } else {
    for (auto const& [key, bytes] : data->entries) {
      value item;
      if (!bytes.empty()) {
        auto node = record::decode_common(bytes);
        if (!node) return false;
        item = from_node(*get_default_script_type_manager(), *node);
        if (!item.has_data()) return false;
      }
      dest->set_value(key, std::move(item));
    }
  }
  manager.set_data(name, std::move(dest));
  return true;
}

namespace {
// Use the upstream C-locale classification independently of the host locale.
namespace ascii {
constexpr bool upper(char32_t c) { return c >= 'A' && c <= 'Z'; }
constexpr bool lower(char32_t c) { return c >= 'a' && c <= 'z'; }
constexpr bool alpha(char32_t c) { return upper(c) || lower(c); }
constexpr bool digit(char32_t c) { return c >= '0' && c <= '9'; }
constexpr bool alnum(char32_t c) { return alpha(c) || digit(c); }
constexpr bool space(char32_t c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
constexpr char32_t to_lower(char32_t c) { return upper(c) ? c + ('a' - 'A') : c; }
constexpr char32_t to_upper(char32_t c) { return lower(c) ? c - ('a' - 'A') : c; }
constexpr bool hex(char32_t c) { return digit(c) || (to_lower(c) >= 'a' && to_lower(c) <= 'f'); }
}  // namespace ascii

// Script patterns cannot throw through the VM. Bound both recursion and search work.
class Pattern {
  using Text = std::u32string_view;
  using Range = std::pair<char32_t, char32_t>;
  using Groups = std::vector<Text>;
  struct Atom {
    char32_t kind{};
    bool negate{}, lazy{};
    unsigned capture{}, min{1}, max{1};
    std::vector<Range> ranges;
    std::vector<std::vector<Atom>> alternatives;
  };
  Text source_, input_;
  std::size_t cursor_{};
  unsigned captures_{}, fuel_{2'000'000};
  bool valid_{true};
  Atom root_;

  char32_t peek() const { return cursor_ < source_.size() ? source_[cursor_] : 0; }
  char32_t next() {
    if (cursor_ == source_.size()) { valid_ = false; return 0; }
    return source_[cursor_++];
  }
  bool take(char32_t ch) {
    if (peek() != ch) return false;
    ++cursor_;
    return true;
  }
  unsigned count() {
    unsigned n{};
    if (!ascii::digit(peek())) valid_ = false;
    while (peek() >= U'0' && peek() <= U'9') {
      if (n > 100000) { valid_ = false; return 0; }
      n = n * 10 + next() - U'0';
    }
    return n;
  }
  void character(Atom& atom) {
    auto ch = next();
    if (ch == U'\\') {
      ch = next();
      if (Text{U"dDsSwW"}.contains(ch)) {
        bool invert = ascii::upper(ch);
        auto c = ascii::to_lower(ch);
        auto test = [&](char32_t v) {
          return (c == U'd' ? v >= '0' && v <= '9' : c == U'w' ? word(v) : bool(ascii::space(v))) != invert;
        };
        constexpr unsigned limit = 128;
        for (unsigned i{}; i < limit;) {
          if (!test(static_cast<char32_t>(i))) { ++i; continue; }
          auto first = i++;
          while (i < limit && test(static_cast<char32_t>(i))) ++i;
          atom.ranges.emplace_back(first, i - 1);
        }
        if (invert) atom.ranges.emplace_back(limit, 0x10ffff);
        return;
      }
      if (ch == 'n') ch = '\n';
      else if (ch == 't') ch = '\t';
      else if (ch == 'r') ch = '\r';
      else if (ch == 'u' || ch == 'x') {
        int digits = ch == 'u' ? 4 : 2;
        ch = 0;
        while (digits--) {
          auto d = next();
          if (!ascii::hex(d)) { valid_ = false; return; }
          ch = static_cast<char32_t>(16 * ch + (d <= '9' ? d - '0' : ascii::to_lower(d) - 'a' + 10));
        }
      }
    }
    atom.ranges.emplace_back(ch, ch);
  }
  static bool word(char32_t c) { return c == '_' || (c < 128 && ascii::alnum(c)); }

  void parse(Atom& group, unsigned depth) {
    if (depth > 32) { valid_ = false; return; }
    do {
      auto& row = group.alternatives.emplace_back();
      while (valid_ && peek() && peek() != ')' && peek() != '|') {
        auto& atom = row.emplace_back();
        if (take('(')) {
          atom.kind = '(';
          if (take('?')) {
            if (!take(':')) {
              atom.kind = next();
              if (atom.kind != '=' && atom.kind != '!') valid_ = false;
            }
          } else atom.capture = ++captures_;
          parse(atom, depth + 1);
          if (!take(')')) valid_ = false;
        } else if (take('[')) {
          atom.negate = take('^');
          while (valid_ && peek() && peek() != ']') {
            character(atom);
            if (valid_ && peek() == '-' && source_.substr(cursor_, 2) != U"-]") {
              ++cursor_;
              auto first = atom.ranges.back().first;
              character(atom);
              if (atom.ranges.back().second < first) valid_ = false;
              atom.ranges.back().first = first;
            }
          }
          if (!take(']')) valid_ = false;
        } else if (Text{U"^$."}.contains(peek())) atom.kind = next();
        else if (Text{U"*+?{"}.contains(peek())) { valid_ = false; return; }
        else if (source_.substr(cursor_, 2) == U"\\b" || source_.substr(cursor_, 2) == U"\\B") {
          ++cursor_;
          atom.kind = next();
        } else if (peek() == U'\\' && cursor_ + 1 < source_.size()
                   && source_[cursor_ + 1] >= '1' && source_[cursor_ + 1] <= '9') {
          ++cursor_;
          atom.kind = 'R';
          atom.capture = count();
          if (!atom.capture || atom.capture > captures_) valid_ = false;
        } else character(atom);
        if (take('*')) { atom.min = 0; atom.max = 1u << 30; }
        else if (take('+')) atom.max = 1u << 30;
        else if (take('?')) atom.min = 0;
        else if (take('{')) {
          atom.min = count();
          atom.max = take(',') ? (peek() == '}' ? 1u << 30 : count()) : atom.min;
          if (!take('}') || atom.min > atom.max) valid_ = false;
        } else continue;
        atom.lazy = take('?');
      }
    } while (valid_ && take('|'));
  }

  using Done = std::function_ref<bool(std::size_t)>;
  bool accepts(Atom const& atom, std::size_t pos) const {
    auto ch = input_[pos];
    if (atom.kind == '.') return ch != '\n' && ch != '\r';
    return atom.negate != std::ranges::any_of(atom.ranges, [&](auto range) {
      return ch >= range.first && ch <= range.second;
    });
  }

  bool match(std::span<Atom const> row, std::size_t pos, Groups& groups, Done done, unsigned depth, unsigned n = 0) {
    if (!valid_ || !fuel_ || depth > 256) return valid_ = false;
    --fuel_;
    if (row.empty()) return done(pos);
    auto const& atom = row.front();
    auto rest = [&](std::size_t end) { return match(row.subspan(1), end, groups, done, depth + 1); };
    if (atom.kind == '^') return !pos && rest(pos);
    if (atom.kind == '$') return pos == input_.size() && rest(pos);
    if (atom.kind == 'b' || atom.kind == 'B') {
      bool boundary = (pos && word(input_[pos - 1])) != (pos < input_.size() && word(input_[pos]));
      return boundary == (atom.kind == 'b') && rest(pos);
    }
    if (atom.kind == '=' || atom.kind == '!') {
      for (auto const& branch : atom.alternatives)
        if (match(branch, pos, groups, [](std::size_t) { return true; }, depth + 1))
          return atom.kind == '=' && rest(pos);
      return atom.kind == '!' && rest(pos);
    }
    if (atom.kind == '(') {
      if (atom.lazy && n >= atom.min && rest(pos)) return true;
      if (n < atom.max) {
        auto saved = groups;
        auto resume = [&](std::size_t end) {
          if (atom.capture) groups[atom.capture] = input_.substr(pos, end - pos);
          if (end == pos) return n + 1 >= atom.min && rest(end);
          return match(row, end, groups, done, depth + 1, n + 1);
        };
        for (auto const& branch : atom.alternatives) {
          if (match(branch, pos, groups, resume, depth + 1)) return true;
          groups = saved;
        }
      }
      return !atom.lazy && n >= atom.min && rest(pos);
    }
    auto reference = atom.kind == 'R' ? groups[atom.capture] : Text{};
    auto width = atom.kind == 'R' ? reference.size() : 1;
    if (!width) return (reference.data() || !atom.min) && rest(pos);
    unsigned repeats{};
    auto end = pos;
    while (repeats < atom.max && width <= input_.size() - end) {
      if (width > fuel_) return valid_ = false;
      fuel_ -= static_cast<unsigned>(width);
      if (atom.kind == 'R' ? input_.substr(end, width) != reference : !accepts(atom, end)) break;
      if (atom.lazy && repeats >= atom.min && rest(end)) return true;
      end += width;
      ++repeats;
    }
    if (repeats < atom.min) return false;
    if (atom.lazy) return rest(end);
    while (valid_) {
      if (rest(end)) return true;
      if (repeats == atom.min) break;
      --repeats;
      end -= width;
    }
    return false;
  }

 public:
  Pattern(Text pattern, Text input): source_(pattern), input_(input) {
    if (source_.size() > 4096) valid_ = false;
    parse(root_, 0);
    valid_ = valid_ && cursor_ == source_.size() && captures_ < 128;
  }

  bool search(std::size_t start, auto&& found) {
    Groups groups(captures_ + 1);
    for (auto i = start; valid_ && i <= input_.size(); ++i) {
      for (auto const& row : root_.alternatives) {
        std::ranges::fill(groups, Text{});
        auto accept = [&](std::size_t end) {
          groups[0] = input_.substr(i, end - i);
          found(i, end, groups);
          return true;
        };
        if (match(row, i, groups, accept, 0)) return true;
      }
    }
    return false;
  }
  bool valid() const { return valid_; }
};

double normalized(double angle, double period) {
  auto r = std::fmod(angle, period);
  return r < 0 ? r + period : r;
}

double delta_angle(double start, double end, double period) {
  auto delta = normalized(end - start, period);
  return delta > period / 2 ? delta - period : delta;
}

double ease(double t, std::int64_t mode) {
  switch (mode) {
    case 1: return t * t * (3 - 2 * t);
    case 2: return t * t * t * (t * (6 * t - 15) + 10);
    case 3: return t * t;
    case 4: return 1 - (1 - t) * (1 - t);
    default: return t;
  }
}
}  // namespace

struct ScriptApi {
  ScriptClientBase& client;

  static auto script_receiver(void* owner) -> ScriptApi { return {*static_cast<ScriptClientBase*>(owner)}; }

  using Domain = script::Domain;
  static constexpr script::Effects pure{}, alloc{.allocates = true}, state{Domain::state, Domain::state};
  static constexpr script::Effects read{Domain::state, Domain::none, true}, write{Domain::state, Domain::state, true};
  static constexpr script::Effects clock_read{Domain::state, Domain::none}, opaque = script::Effects::unknown();
  static constexpr double pi = std::numbers::pi, tau = 2 * pi, rad = pi / 180;
  static constexpr std::int64_t bound = 1 << 20;

  static auto bad(script_machine& vm) -> value {
    vm.raise_error(L"Invalid standard library argument");
    return {};
  }

  static auto real(double n) -> value { return value{&script::real_descriptor, n}; }

  static auto list(script_machine& vm, script::TypeData* type, auto const& cells) -> value {
    auto* descriptor = vm.get_engine()->get_array_type(type);
    auto result = value::from_cell(script::Value::sequence(descriptor));
    for (auto const& cell: cells) result.append(descriptor, cell);
    return result;
  }

  static auto pair(script_machine& vm, double x, double y) -> value {
    return list(vm, vm.get_engine()->get_real_type(), std::array{real(x), real(y)});
  }

  static auto blend(script_machine& vm, value const& l, value const& r, double f, unsigned depth = 64) -> value {
    if (!depth) return bad(vm);
    if (!l.owns_array() || !r.owns_array()) return real(l.as_real() + (r.as_real() - l.as_real()) * f);
    if (l.length_as_array() != r.length_as_array()) return bad(vm);
    std::vector<value> out;
    for (unsigned i{}; i < l.length_as_array(); ++i) {
      out.push_back(blend(vm, l.index_as_array(i), r.index_as_array(i), f, depth - 1));
      if (!out.back().has_data()) return {};
    }
    return list(vm, l.get_type()->get_element(), out);
  }

  static auto ellipse(script_machine& vm, double x, double y, std::int64_t n, double w, double ry,
                      double start, double tilt, bool equidistant) -> value {
    std::vector<value> points;
    n = std::max<std::int64_t>(0, n);
    if (n > bound) return bad(vm);
    if (n) {
      double angle = start * rad;
      double c = std::cos(tilt * rad), s = std::sin(tilt * rad);
      auto point = [&](double theta) {
        auto u = w * std::cos(theta), v = ry * std::sin(theta);
        points.push_back(pair(vm, x + u * c - v * s, y + u * s + v * c));
      };
      if (equidistant) {
        constexpr double step = 1. / 360;
        auto arc = [&](double d) { return std::hypot(w * std::sin(d), ry * std::cos(d)); };
        constexpr int samples = static_cast<int>(tau / step + .5);
        double length{}, run{};
        for (int i{}; i < samples; ++i) length += arc(angle += step);
        for (int i{}; i < samples && length > 0; ++i) {
          angle += step;
          if (std::floor(double(n) * run / length) >= double(points.size()) && std::cmp_less(points.size(), n)) point(angle);
          run += arc(angle);
        }
        // Degenerate axes or more points than integration steps can undersupply the upstream list.
        while (std::cmp_less(points.size(), n)) point(angle);
      } else {
        for (std::int64_t i{}; i < n; ++i) point(angle + double(i) * (tau / double(n)));
      }
    }
    return list(vm, vm.get_engine()->get_array_type(vm.get_engine()->get_real_type()), points);
  }

  auto draw(bool local, double low, double high) -> double {
    ++(local ? client.private_count_ : client.random_count_);
    return (local ? client.private_random_ : *client.mt_).get_real(low, high);
  }

  auto draw_int(bool local, std::int64_t low, std::int64_t high) -> std::int64_t {
    return real(draw(local, double(low), double(high) + .9999999)).as_int();
  }

  template<class T>
  auto draws(script_machine& vm, bool local, std::int64_t n, T low, T high) -> value {
    if (!local && !client.check_run_in_main_thread()) return {};
    if (n < 0 || n > bound) return bad(vm);
    std::vector<value> result;
    result.reserve(static_cast<std::size_t>(n));
    while (n--) {
      if constexpr (std::integral<T>) result.push_back(value::integer(draw_int(local, low, high)));
      else result.push_back(real(draw(local, low, high)));
    }
    auto* engine = vm.get_engine();
    return list(vm, std::integral<T> ? engine->get_int_type() : engine->get_real_type(), result);
  }

  auto sample(script_machine& vm, value const& input, bool local, bool shuffle_all) -> value {
    if (!local && !client.check_run_in_main_thread()) return {};
    if (!input.owns_array()) return bad(vm);
    auto n = input.length_as_array();
    auto pick = [&](unsigned size) {
      return std::min(size - 1, static_cast<unsigned>(draw(local, 0, size - .0000001)));
    };
    if (!shuffle_all) return n ? input.index_as_array(pick(n)) : bad(vm);
    std::vector<value> src, out;
    for (unsigned i{}; i < n; ++i) src.push_back(input.index_as_array(i));
    while (!src.empty()) {
      auto it = src.begin() + (src.size() == 1 ? 0u : pick(static_cast<unsigned>(src.size())));
      out.push_back(*it);
      src.erase(it);
    }
    return list(vm, input.get_type()->get_element(), out);
  }

  static auto magnitude(std::int64_t input) -> std::uint64_t {
    auto n = static_cast<std::uint64_t>(input);
    return input < 0 ? 0ULL - n : n;
  }

  static auto digits(script_machine& vm, std::uint64_t n, std::optional<std::int64_t> width) -> value {
    std::vector<value> items;
    while (width ? std::cmp_less(items.size(), *width) : n != 0) {
      items.push_back(value::integer(static_cast<std::int64_t>(n % 10)));
      n /= 10;
    }
    std::ranges::reverse(items);
    return list(vm, vm.get_engine()->get_int_type(), items);
  }

  static auto parse_integer(std::string_view digits, std::int64_t radix) -> std::int64_t {
    while (!digits.empty() && ascii::space(digits.front())) digits.remove_prefix(1);
    bool negative = digits.starts_with('-');
    if (negative || digits.starts_with('+')) digits.remove_prefix(1);
    if ((radix == 0 || radix == 16) && (digits.starts_with("0x") || digits.starts_with("0X"))) {
      radix = 16;
      digits.remove_prefix(2);
    } else if (!radix) radix = digits.starts_with('0') ? 8 : 10;
    // Native atoi accepts a numeric prefix and saturates on signed overflow.
    std::uint64_t magnitude{};
    auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), magnitude, static_cast<int>(radix));
    constexpr auto limit = std::numeric_limits<std::int64_t>::max();
    if (parsed.ec == std::errc::result_out_of_range || magnitude > static_cast<std::uint64_t>(limit))
      return negative ? -limit - 1 : limit;
    auto n = static_cast<std::int64_t>(magnitude);
    return negative ? -n : n;
  }

  static auto codepoints(value const& v) -> std::u32string {
    if (!v.points().empty()) return std::u32string{v.points()};
    if (v.owns_array() && !v.length_as_array()) return std::u32string{};
    auto formatted = value{ScriptClientBase::get_default_script_type_manager()->get_string_type(), v.utf8()};
    return std::u32string{formatted.points()};
  }

  static bool all_chars(value const& input, auto predicate) {
    if (!input.owns_array()) return predicate(input.as_char());
    if (!input.points().empty()) return std::ranges::all_of(input.points(), predicate);
    return std::ranges::all_of(codepoints(input), predicate);
  }

  static auto change_case(script_machine& vm, value const& input, auto convert) -> value {
    if (!input.owns_array()) return value{vm.get_engine()->get_char_type(), convert(input.as_char())};
    auto text = codepoints(input);
    for (auto& ch: text) ch = convert(ch);
    return point_string(*vm.get_engine(), text);
  }

  static auto regex(script_machine& vm, value const& source, value const& expression,
                    value const* substitute, bool repeated) -> value {
    auto* engine = vm.get_engine();
    auto input = codepoints(source), pattern = codepoints(expression);
    auto replacement = substitute ? codepoints(*substitute) : std::u32string{};
    Pattern regex{pattern, input};
    std::vector<value> result;
    std::u32string output;
    std::size_t head{}, start{}, captured{};
    auto consume = [&](std::size_t begin, std::size_t end, auto const& groups) {
      if (substitute) {
        output.append(input, head, begin - head);
        for (std::size_t i{}; i < replacement.size() && output.size() < bound; ++i) {
          if (replacement[i] != '$' || i + 1 == replacement.size()) { output += replacement[i]; continue; }
          auto ch = replacement[++i];
          if (ch == '$') output += '$';
          else if (ch == '&') output += groups[0];
          else if (ch == 96) output.append(input, 0, begin);
          else if (ch == 39) output.append(input, end);
          else if (ch >= '0' && ch <= '9') {
            unsigned index = ch - '0';
            if (i + 1 < replacement.size() && ascii::digit(replacement[i + 1]))
              index = index * 10 + replacement[++i] - '0';
            if (index < groups.size()) output += groups[index];
          } else { output += '$'; output += ch; }
        }
      } else {
        std::vector<value> row;
        for (auto part : groups) {
          captured += 1 + part.size();
          if (captured > bound) return;
          row.push_back(point_string(*engine, part));
        }
        if (!repeated && !substitute) result = std::move(row);
        else result.push_back(list(vm, engine->get_string_type(), row));
      }
      head = end;
      start = end + (begin == end);
    };
    while (regex.search(start, consume)) {
      if (captured > bound) return bad(vm);
      if (!repeated && !substitute) break;
      if (output.size() >= bound || result.size() >= bound) return bad(vm);
    }
    if (!regex.valid()) return bad(vm);
    if (substitute) return point_string(*engine, output.append(input, head));
    return list(vm, repeated ? engine->get_array_type(engine->get_string_type()) :
                                              engine->get_string_type(), result);
  }

  [[= script::ScriptFn{"Float_GetSign", true, {}, sx, pure}]]
  auto Float_GetSign(double x) -> double { return std::signbit(x) ? -1. : 1.; }

  [[= script::ScriptFn{"Float_CopySign", true, {}, sx, pure}]]
  auto Float_CopySign(double x, double y) -> double { return std::copysign(x, y); }

  [[= script::ScriptFn{"clamp", true, {}, sx, pure}]]
  auto clamp(double x, double y, double z) -> double { return std::min(std::max(x, y), z); }

  [[= script::ScriptFn{"logn", true, {}, sx, pure}]]
  auto logn(double x, double y) -> double { return std::log(x) / std::log(y); }

  [[= script::ScriptFn{"nroot", true, {}, sx, pure}]]
  auto nroot(double x, double y) -> double { return y == 0 ? 1. : std::pow(x, 1. / y); }

  [[= script::ScriptFn{"gamma", true, {}, sx, pure}]]
  auto gamma(double x) -> double { return std::tgamma(x); }

  [[= script::ScriptFn{"ToDegrees", true, {}, sx, pure}]]
  auto ToDegrees(double x) -> double { return x / rad; }

  [[= script::ScriptFn{"ToRadians", true, {}, sx, pure}]]
  auto ToRadians(double x) -> double { return x * rad; }

  [[= script::ScriptFn{"triangular", true, {}, zl, pure}]]
  auto triangular(double x) -> double { return x * (x + 1.) / 2.; }

  [[= script::ScriptFn{"tetrahedral", true, {}, zl, pure}]]
  auto tetrahedral(double x) -> double { return x * (x + 1.) * (x + 2.) / 6.; }

  [[= script::ScriptFn{"hypot", true, {}, sx, pure}]]
  auto hypot(double x, double y) -> double { return std::hypot(x, y); }

  [[= script::ScriptFn{"cas", true, {}, zl, pure}]]
  auto cas(double x) -> double { return std::cos(x * rad) + std::sin(x * rad); }

  [[= script::ScriptFn{"rcas", true, {}, zl, pure}]]
  auto rcas(double x) -> double { return std::cos(x) + std::sin(x); }

  [[= script::ScriptFn{"ratan2", true, {}, sx, pure}]]
  auto ratan2(double x, double y) -> double { return std::atan2(x, y); }

  [[= script::ScriptFn{"sqrt", true, {}, sx, pure}]]
  auto sqrt(double x) -> double { return std::sqrt(x); }

  [[= script::ScriptFn{"cbrt", true, {}, sx, pure}]]
  auto cbrt(double x) -> double { return std::cbrt(x); }

  [[= script::ScriptFn{"log2", true, {}, sx, pure}]]
  auto log2(double x) -> double { return std::log2(x); }

  [[= script::ScriptFn{"exp", true, {}, sx, pure}]]
  auto exp(double x) -> double { return std::exp(x); }

  [[= script::ScriptFn{"erf", true, {}, sx, pure}]]
  auto erf(double x) -> double { return std::erf(x); }

  [[= script::ScriptFn{"sinh", true, {}, zl, pure}]]
  auto sinh(double x) -> double { return std::sinh(x); }

  [[= script::ScriptFn{"cosh", true, {}, zl, pure}]]
  auto cosh(double x) -> double { return std::cosh(x); }

  [[= script::ScriptFn{"tanh", true, {}, zl, pure}]]
  auto tanh(double x) -> double { return std::tanh(x); }

  [[= script::ScriptFn{"asinh", true, {}, zl, pure}]]
  auto asinh(double x) -> double { return std::asinh(x); }

  [[= script::ScriptFn{"acosh", true, {}, zl, pure}]]
  auto acosh(double x) -> double { return std::acosh(x); }

  [[= script::ScriptFn{"atanh", true, {}, zl, pure}]]
  auto atanh(double x) -> double { return std::atanh(x); }

  [[= script::ScriptFn{"rcos", true, {}, sx, pure}]]
  auto rcos(double x) -> double { return std::cos(x); }

  [[= script::ScriptFn{"racos", true, {}, sx, pure}]]
  auto racos(double x) -> double { return std::acos(x); }

  [[= script::ScriptFn{"sec", true, {}, zl, pure}]]
  auto sec(double x) -> double { return 1. / std::cos(x * rad); }

  [[= script::ScriptFn{"asec", true, {}, zl, pure}]]
  auto asec(double x) -> double { return std::acos(1. / x) / rad; }

  [[= script::ScriptFn{"rsec", true, {}, zl, pure}]]
  auto rsec(double x) -> double { return 1. / std::cos(x); }

  [[= script::ScriptFn{"rasec", true, {}, zl, pure}]]
  auto rasec(double x) -> double { return std::acos(1. / x); }

  [[= script::ScriptFn{"sech", true, {}, zl, pure}]]
  auto sech(double x) -> double { return 1. / std::cosh(x); }

  [[= script::ScriptFn{"asech", true, {}, zl, pure}]]
  auto asech(double x) -> double { return std::acosh(1. / x); }

  [[= script::ScriptFn{"rsin", true, {}, sx, pure}]]
  auto rsin(double x) -> double { return std::sin(x); }

  [[= script::ScriptFn{"rasin", true, {}, sx, pure}]]
  auto rasin(double x) -> double { return std::asin(x); }

  [[= script::ScriptFn{"csc", true, {}, zl, pure}]]
  auto csc(double x) -> double { return 1. / std::sin(x * rad); }

  [[= script::ScriptFn{"acsc", true, {}, zl, pure}]]
  auto acsc(double x) -> double { return std::asin(1. / x) / rad; }

  [[= script::ScriptFn{"rcsc", true, {}, zl, pure}]]
  auto rcsc(double x) -> double { return 1. / std::sin(x); }

  [[= script::ScriptFn{"racsc", true, {}, zl, pure}]]
  auto racsc(double x) -> double { return std::asin(1. / x); }

  [[= script::ScriptFn{"csch", true, {}, zl, pure}]]
  auto csch(double x) -> double { return 1. / std::sinh(x); }

  [[= script::ScriptFn{"acsch", true, {}, zl, pure}]]
  auto acsch(double x) -> double { return std::asinh(1. / x); }

  [[= script::ScriptFn{"rtan", true, {}, sx, pure}]]
  auto rtan(double x) -> double { return std::tan(x); }

  [[= script::ScriptFn{"ratan", true, {}, sx, pure}]]
  auto ratan(double x) -> double { return std::atan(x); }

  [[= script::ScriptFn{"cot", true, {}, zl, pure}]]
  auto cot(double x) -> double { return 1. / std::tan(x * rad); }

  [[= script::ScriptFn{"acot", true, {}, zl, pure}]]
  auto acot(double x) -> double { return std::atan(1. / x) / rad; }

  [[= script::ScriptFn{"rcot", true, {}, zl, pure}]]
  auto rcot(double x) -> double { return 1. / std::tan(x); }

  [[= script::ScriptFn{"racot", true, {}, zl, pure}]]
  auto racot(double x) -> double { return std::atan(1. / x); }

  [[= script::ScriptFn{"coth", true, {}, zl, pure}]]
  auto coth(double x) -> double { return 1. / std::tanh(x); }

  [[= script::ScriptFn{"acoth", true, {}, zl, pure}]]
  auto acoth(double x) -> double { return std::atanh(1. / x); }

  [[= script::ScriptFn{"Kinematic_U_VAD", true, {}, zl, pure}]]
  auto Kinematic_U_VAD(double x, double y, double z) -> double { return std::sqrt(x * x - 2 * y * z); }

  [[= script::ScriptFn{"Kinematic_U_VAT", true, {}, zl, pure}]]
  auto Kinematic_U_VAT(double x, double y, double z) -> double { return x - y * z; }

  [[= script::ScriptFn{"Kinematic_U_VDT", true, {}, zl, pure}]]
  auto Kinematic_U_VDT(double x, double y, double z) -> double { return 2 * y / z - x; }

  [[= script::ScriptFn{"Kinematic_U_ADT", true, {}, zl, pure}]]
  auto Kinematic_U_ADT(double x, double y, double z) -> double { return y / z - x * z / 2; }

  [[= script::ScriptFn{"Kinematic_V_UAD", true, {}, zl, pure}]]
  auto Kinematic_V_UAD(double x, double y, double z) -> double { return std::sqrt(x * x + 2 * y * z); }

  [[= script::ScriptFn{"Kinematic_V_UAT", true, {}, zl, pure}]]
  auto Kinematic_V_UAT(double x, double y, double z) -> double { return x + y * z; }

  [[= script::ScriptFn{"Kinematic_V_UDT", true, {}, zl, pure}]]
  auto Kinematic_V_UDT(double x, double y, double z) -> double { return 2 * y / z - x; }

  [[= script::ScriptFn{"Kinematic_V_ADT", true, {}, zl, pure}]]
  auto Kinematic_V_ADT(double x, double y, double z) -> double { return y / z + x * z / 2; }

  [[= script::ScriptFn{"Kinematic_A_UVD", true, {}, zl, pure}]]
  auto Kinematic_A_UVD(double x, double y, double z) -> double { return (y * y - x * x) / (2 * z); }

  [[= script::ScriptFn{"Kinematic_A_UVT", true, {}, zl, pure}]]
  auto Kinematic_A_UVT(double x, double y, double z) -> double { return (y - x) / z; }

  [[= script::ScriptFn{"Kinematic_A_UDT", true, {}, zl, pure}]]
  auto Kinematic_A_UDT(double x, double y, double z) -> double { return 2 * (y - x * z) / (z * z); }

  [[= script::ScriptFn{"Kinematic_A_VDT", true, {}, zl, pure}]]
  auto Kinematic_A_VDT(double x, double y, double z) -> double { return 2 * (x * z - y) / (z * z); }

  [[= script::ScriptFn{"Kinematic_D_UVA", true, {}, zl, pure}]]
  auto Kinematic_D_UVA(double x, double y, double z) -> double { return (y * y - x * x) / (2 * z); }

  [[= script::ScriptFn{"Kinematic_D_UVT", true, {}, zl, pure}]]
  auto Kinematic_D_UVT(double x, double y, double z) -> double { return z / 2 * (x + y); }

  [[= script::ScriptFn{"Kinematic_D_UAT", true, {}, zl, pure}]]
  auto Kinematic_D_UAT(double x, double y, double z) -> double { return x * z + y * z * z / 2; }

  [[= script::ScriptFn{"Kinematic_D_VAT", true, {}, zl, pure}]]
  auto Kinematic_D_VAT(double x, double y, double z) -> double { return x * z - y * z * z / 2; }

  [[= script::ScriptFn{"Kinematic_T_UVA", true, {}, zl, pure}]]
  auto Kinematic_T_UVA(double x, double y, double z) -> double { return (y - x) / z; }

  [[= script::ScriptFn{"Kinematic_T_UVD", true, {}, zl, pure}]]
  auto Kinematic_T_UVD(double x, double y, double z) -> double { return 2 * z / (x + y); }

  [[= script::ScriptFn{"Kinematic_T_UAD", true, {}, zl, pure}]]
  auto Kinematic_T_UAD(double x, double y, double z) -> double { return (-x + std::sqrt(x * x + 2 * y * z)) / y; }

  [[= script::ScriptFn{"Kinematic_T_VAD", true, {}, zl, pure}]]
  auto Kinematic_T_VAD(double x, double y, double z) -> double { return (x - std::sqrt(x * x - 2 * y * z)) / y; }

  [[= script::ScriptFn{"distance", true, {}, sx, pure}]]
  auto distance(double x, double y, double z, double w) -> double { return std::hypot(z - x, w - y); }

  [[= script::ScriptFn{"distancesq", true, {}, sx, pure}]]
  auto distancesq(double x, double y, double z, double w) -> double { return (z - x) * (z - x) + (w - y) * (w - y); }

  [[= script::ScriptFn{"Float_IsNan", true, {}, sx, pure}]]
  auto Float_IsNan(double x) -> bool { return std::isnan(x); }

  [[= script::ScriptFn{"Float_IsInf", true, {}, sx, pure}]]
  auto Float_IsInf(double x) -> bool { return std::isinf(x); }

  [[= script::ScriptFn{"Float_Classify", true, {}, sx, pure}]]
  auto Float_Classify(double x) -> int { return std::fpclassify(x); }

  [[= script::ScriptFn{"nsimplex", true, {}, zl, pure}]]
  auto nsimplex(script_machine& vm, double x, std::int64_t size) -> double {
    size = std::max<std::int64_t>(0, size);
    if (size > bound) {
      bad(vm);
      return 0;
    }
    double product = 1;
    for (std::int64_t i{}; i < size; ++i) product *= x + static_cast<double>(i);
    return product / std::tgamma(static_cast<double>(size) + 1);
  }

  [[= script::ScriptFn{"NormalizeAngle", true, {}, sx, pure}]]
  auto NormalizeAngle(double x) -> double { return normalized(x, 360.); }

  [[= script::ScriptFn{"ReflectAngle", true, {}, sx, pure}]]
  auto ReflectAngle(double x, double y) -> double { return normalized(2 * y - x, 360.); }

  [[= script::ScriptFn{"AngularDistance", true, {}, sx, pure}]]
  auto AngularDistance(double x, double y) -> double { return delta_angle(x, y, 360.); }

  [[= script::ScriptFn{"dottheta", true, {}, sx, pure}]]
  auto dottheta(double x, double y, double z, double w) -> double { return std::atan2(w - y, z - x) / rad; }

  [[= script::ScriptFn{"sincos", true, {}, sx, alloc}]]
  auto sincos(script_machine& vm, double x) -> value {
    auto d = x * rad;
    return pair(vm, std::sin(d), std::cos(d));
  }

  [[= script::ScriptFn{"cossin", true, {}, zl, alloc}]]
  auto cossin(script_machine& vm, double x) -> value {
    auto d = x * rad;
    return pair(vm, std::cos(d), std::sin(d));
  }

  [[= script::ScriptFn{"PolarToCartesian", true, {}, zl, alloc}]]
  auto PolarToCartesian(script_machine& vm, double x, double y) -> value {
    auto d = y * rad;
    return pair(vm, x * std::cos(d), x * std::sin(d));
  }

  [[= script::ScriptFn{"CartesianToPolar", true, {}, zl, alloc}]]
  auto CartesianToPolar(script_machine& vm, double x, double y) -> value { return pair(vm, std::hypot(x, y), std::atan2(y, x) / rad); }

  [[= script::ScriptFn{"NormalizeAngleR", true, {}, sx, pure}]]
  auto NormalizeAngleR(double x) -> double { return normalized(x, tau); }

  [[= script::ScriptFn{"ReflectAngleR", true, {}, sx, pure}]]
  auto ReflectAngleR(double x, double y) -> double { return normalized(2 * y - x, tau); }

  [[= script::ScriptFn{"AngularDistanceR", true, {}, sx, pure}]]
  auto AngularDistanceR(double x, double y) -> double { return delta_angle(x, y, tau); }

  [[= script::ScriptFn{"rdottheta", true, {}, sx, pure}]]
  auto rdottheta(double x, double y, double z, double w) -> double { return std::atan2(w - y, z - x) / 1.; }

  [[= script::ScriptFn{"rsincos", true, {}, sx, alloc}]]
  auto rsincos(script_machine& vm, double x) -> value {
    auto d = x * 1.;
    return pair(vm, std::sin(d), std::cos(d));
  }

  [[= script::ScriptFn{"rcossin", true, {}, zl, alloc}]]
  auto rcossin(script_machine& vm, double x) -> value {
    auto d = x * 1.;
    return pair(vm, std::cos(d), std::sin(d));
  }

  [[= script::ScriptFn{"PolarToCartesianR", true, {}, zl, alloc}]]
  auto PolarToCartesianR(script_machine& vm, double x, double y) -> value {
    auto d = y * 1.;
    return pair(vm, x * std::cos(d), x * std::sin(d));
  }

  [[= script::ScriptFn{"CartesianToPolarR", true, {}, zl, alloc}]]
  auto CartesianToPolarR(script_machine& vm, double x, double y) -> value { return pair(vm, std::hypot(x, y), std::atan2(y, x) / 1.); }

  [[= script::ScriptFn{"Rotate2D", true, {}, sx, alloc}]]
  auto Rotate2DOrigin(script_machine& vm, double x, double y, double z) -> value { return Rotate2D(vm, x, y, z, 0., 0.); }

  [[= script::ScriptFn{"Rotate2D", true, {}, sx, alloc}]]
  auto Rotate2D(script_machine& vm, double x, double y, double z, double w, double oy) -> value {
    double c = std::cos(z * rad), s = std::sin(z * rad);
    return pair(vm, w + (x - w) * c - (y - oy) * s, oy + (x - w) * s + (y - oy) * c);
  }

  [[= script::ScriptFn{"Rotate3D", true, {}, sx, alloc}]]
  auto Rotate3DOrigin(script_machine& vm, double x, double y, double z, double w, double u, double v) -> value { return Rotate3D(vm, x, y, z, w, u, v, 0., 0., 0.); }

  [[= script::ScriptFn{"Rotate3D", true, {}, sx, alloc}]]
  auto Rotate3D(script_machine& vm, double x, double y, double z, double w, double u, double v, double ox, double oy, double oz) -> value {
    double cx = std::cos(-w * rad), ax = std::sin(-w * rad);
    double cy = std::cos(-u * rad), ay = std::sin(-u * rad);
    double cz = std::cos(-v * rad), az = std::sin(-v * rad);

    x -= ox;
    y -= oy;
    z -= oz;
    return list(vm, vm.get_engine()->get_real_type(), std::array{
      real(ox + x * (cy * cz - ax * ay * az) + y * (cy * az + ax * ay * cz) - z * cx * ay),
      real(oy - x * cx * az + y * cx * cz + z * ax),
      real(oz + x * (ay * cz + ax * cy * az) + y * (ay * az - ax * cy * cz) + z * cx * cy)});
  }

  [[= script::ScriptFn{"Interpolate_Modulate", true, {}, sx, pure}]]
  auto Interpolate_Modulate(double x, double y, double z, double w) -> double { return x + (w + std::sin(tau * w) * z / tau) * (y - x); }

  [[= script::ScriptFn{"Interpolate_Overshoot", true, {}, sx, pure}]]
  auto Interpolate_Overshoot(double x, double y, double z, double w) -> double { return x + (w + std::sin(pi * w) * z / pi) * (y - x); }

  [[= script::ScriptFn{"Interpolate_QuadraticBezier", true, {}, sx, pure}]]
  auto Interpolate_QuadraticBezier(double x, double y, double z, double w) -> double { return x * (1 - w) * (1 - w) + w * (y * w + 2 * z * (1 - w)); }

  [[= script::ScriptFn{"Interpolate_CubicBezier", true, {}, sx, pure}]]
  auto Interpolate_CubicBezier(double x, double y, double z, double w, double t) -> double {
    // Both upstream branches square the first control here.
    auto u = 1 - t;
    return x * u * u * u + t * (y * t * t + z * z * w * 3 * u * u);
  }

  [[= script::ScriptFn{"Interpolate_Hermite", true, {}, sx, alloc}]]
  auto Interpolate_Hermite(script_machine& vm, double x, double y, double z, double w, double l1, double d1, double l2, double d2, double t) -> value {
    auto u = t - 1;
    double p = (1 + 2 * t) * u * u, q = t * t * (3 - 2 * t);
    auto m = l1 * t * u * u, n = l2 * t * t * u;
    auto b = d1 * rad, e = d2 * rad;
    return pair(vm, x * p + z * q + std::cos(b) * m + std::cos(e) * n,
                y * p + w * q + std::sin(b) * m + std::sin(e) * n);
  }

  [[= script::ScriptFn{"Interpolate_X_Angle", true, {}, sx, pure}]]
  auto Interpolate_X_Angle(double x, double y, double z, std::int64_t mode) -> double {
    return normalized(x + delta_angle(x, y, 360.) * ease(z, mode), 360.);
  }

  [[= script::ScriptFn{"Interpolate_X_AngleR", true, {}, sx, pure}]]
  auto Interpolate_X_AngleR(double x, double y, double z, std::int64_t mode) -> double {
    return normalized(x + delta_angle(x, y, tau) * ease(z, mode), tau);
  }

  [[= script::ScriptFn{"Interpolate_X_PackedInt", true, {}, sx, pure}]]
  auto Interpolate_X_PackedInt(std::int64_t x, std::int64_t y, double z, std::int64_t mode) -> std::int64_t {
    auto f = ease(z, mode);
    std::uint64_t result{};
    for (unsigned bit{}; bit < 64; bit += 8) {
      double u = double((x >> bit) & 255), v = double((y >> bit) & 255);
      result |= (static_cast<std::uint64_t>(real(u + (v - u) * f).as_int()) & 255) << bit;
    }
    return std::bit_cast<std::int64_t>(result);
  }

  [[= script::ScriptFn{"Interpolate_Linear", true, {}, sx, alloc}]]
  auto Interpolate_Linear(script_machine& vm, value const& x, value const& y, double t) -> value { return blend(vm, x, y, ease(t, 0)); }

  auto scalar_Linear(double x, double y, double t) -> double { return x + (y - x) * ease(t, 0); }

  [[= script::ScriptFn{"Interpolate_Smooth", true, {}, sx, alloc}]]
  auto Interpolate_Smooth(script_machine& vm, value const& x, value const& y, double t) -> value { return blend(vm, x, y, ease(t, 1)); }

  auto scalar_Smooth(double x, double y, double t) -> double { return x + (y - x) * ease(t, 1); }

  [[= script::ScriptFn{"Interpolate_Smoother", true, {}, sx, alloc}]]
  auto Interpolate_Smoother(script_machine& vm, value const& x, value const& y, double t) -> value { return blend(vm, x, y, ease(t, 2)); }

  auto scalar_Smoother(double x, double y, double t) -> double { return x + (y - x) * ease(t, 2); }

  [[= script::ScriptFn{"Interpolate_Accelerate", true, {}, sx, alloc}]]
  auto Interpolate_Accelerate(script_machine& vm, value const& x, value const& y, double t) -> value { return blend(vm, x, y, ease(t, 3)); }

  auto scalar_Accelerate(double x, double y, double t) -> double { return x + (y - x) * ease(t, 3); }

  [[= script::ScriptFn{"Interpolate_Decelerate", true, {}, sx, alloc}]]
  auto Interpolate_Decelerate(script_machine& vm, value const& x, value const& y, double t) -> value { return blend(vm, x, y, ease(t, 4)); }

  auto scalar_Decelerate(double x, double y, double t) -> double { return x + (y - x) * ease(t, 4); }

  [[= script::ScriptFn{"Interpolate_X", true, {}, sx, alloc}]]
  auto Interpolate_X(script_machine& vm, value const& x, value const& y, double t, std::int64_t mode) -> value { return blend(vm, x, y, ease(t, mode)); }

  auto scalar_X(double x, double y, double t, std::int64_t mode) -> double { return x + (y - x) * ease(t, mode); }

  [[= script::ScriptFn{"Interpolate_X_Array", true, {}, sx, alloc}]]
  auto Interpolate_X_Array(script_machine& vm, value const& input, double y, std::int64_t mode) -> value {
    if (!input.owns_array() || !input.length_as_array() || !std::isfinite(y)) return bad(vm);
    auto n = input.length_as_array();
    auto pos = std::fmod(normalized(y, n), n);
    auto i = static_cast<unsigned>(pos);
    return blend(vm, input.index_as_array(i), input.index_as_array((i + 1) % n), ease(pos - i, mode));
  }

  [[= script::ScriptFn{"GetPoints_Line", true, {}, zl, alloc}]]
  auto GetPoints_Line(script_machine& vm, double x, double y, double z, double w, std::int64_t n) -> value {
    std::vector<value> points;
    n = std::max<std::int64_t>(0, n);
    if (n > bound) return bad(vm);
    for (std::int64_t i{}; i < n + 2; ++i) {
      double t = double(i) / double(n + 1);
      points.push_back(pair(vm, x + (z - x) * t, y + (w - y) * t));
    }
    return list(vm, vm.get_engine()->get_array_type(vm.get_engine()->get_real_type()), points);
  }

  [[= script::ScriptFn{"GetPoints_RegularPolygon", true, {}, zl, alloc}]]
  auto GetPoints_RegularPolygon(script_machine& vm, double x, double y, std::int64_t n, std::int64_t skip, std::int64_t mid, double radius, double angle) -> value {
    std::vector<value> points;
    n = std::max<std::int64_t>(0, n);
    if (n > bound) return bad(vm);
    if (n) {
      skip = std::max<std::int64_t>(0, skip);
      mid = std::max<std::int64_t>(0, mid);
      if (mid >= bound || (mid + 1) * n > bound) return bad(vm);
      auto at = [&](std::int64_t i) {
        auto d = angle * rad + double(i) * (tau / double(n) * double(skip));
        return std::pair{x + radius * std::cos(d), y + radius * std::sin(d)};
      };
      for (std::int64_t i{}; i < n; ++i) {
        auto [u, v] = at(i);
        auto [p, q] = at((i + skip % n) % n);
        for (std::int64_t j{}; j <= mid; ++j) {
          auto t = double(j) / double(mid + 1);
          points.push_back(pair(vm, u + (p - u) * t, v + (q - v) * t));
        }
      }
    }
    return list(vm, vm.get_engine()->get_array_type(vm.get_engine()->get_real_type()), points);
  }

  [[= script::ScriptFn{"GetPoints_Circle", true, {}, zl, alloc}]]
  auto GetPoints_Circle(script_machine& vm, double x, double y, std::int64_t n, double w, double start) -> value { return ellipse(vm, x, y, n, w, w, start, 0., false); }

  [[= script::ScriptFn{"GetPoints_Ellipse", true, {}, zl, alloc}]]
  auto GetPoints_Ellipse(script_machine& vm, double x, double y, std::int64_t n, double w, double ry, double start, double tilt) -> value { return ellipse(vm, x, y, n, w, ry, start, tilt, false); }

  [[= script::ScriptFn{"GetPoints_EquidistantEllipse", true, {}, zl, alloc}]]
  auto GetPoints_EquidistantEllipse(script_machine& vm, double x, double y, std::int64_t n, double w, double ry, double start, double tilt) -> value { return ellipse(vm, x, y, n, w, ry, start, tilt, true); }

  [[= script::ScriptFn{"count_rand", true, {}, sx, state}]]
  auto count_rand() -> std::int64_t { return static_cast<std::int64_t>(client.random_count_); }

  [[= script::ScriptFn{"reset_count_rand", true, {}, sx, state}]]
  auto reset_count_rand() -> void { client.random_count_ = 0; }

  [[= script::ScriptFn{"rand_int", true, {}, sx, state}]]
  auto rand_int(std::int64_t low, std::int64_t high) -> std::int64_t {
    if (!client.check_run_in_main_thread()) return {};
    return draw_int(false, low, high);
  }

  [[= script::ScriptFn{"rand_array", true, {}, zl, state}]]
  auto rand_array(script_machine& vm, std::int64_t n, double low, double high) -> value { return draws(vm, false, n, low, high); }

  [[= script::ScriptFn{"rand_int_array", true, {}, zl, state}]]
  auto rand_int_array(script_machine& vm, std::int64_t n, std::int64_t low, std::int64_t high) -> value { return draws(vm, false, n, low, high); }

  [[= script::ScriptFn{"choose", true, {}, zl, state}]]
  auto choose(script_machine& vm, value const& input) -> value { return sample(vm, input, false, false); }

  [[= script::ScriptFn{"shuffle", true, {}, zl, state}]]
  auto shuffle(script_machine& vm, value const& input) -> value { return sample(vm, input, false, true); }

  [[= script::ScriptFn{"count_prand", true, {}, sx, state}]]
  auto count_prand() -> std::int64_t { return static_cast<std::int64_t>(client.private_count_); }

  [[= script::ScriptFn{"reset_count_prand", true, {}, sx, state}]]
  auto reset_count_prand() -> void { client.private_count_ = 0; }

  [[= script::ScriptFn{"prand_int", true, {}, sx, state}]]
  auto prand_int(std::int64_t low, std::int64_t high) -> std::int64_t { return draw_int(true, low, high); }

  [[= script::ScriptFn{"prand_array", true, {}, zl, state}]]
  auto prand_array(script_machine& vm, std::int64_t n, double low, double high) -> value { return draws(vm, true, n, low, high); }

  [[= script::ScriptFn{"prand_int_array", true, {}, zl, state}]]
  auto prand_int_array(script_machine& vm, std::int64_t n, std::int64_t low, std::int64_t high) -> value { return draws(vm, true, n, low, high); }

  [[= script::ScriptFn{"pchoose", true, {}, zl, state}]]
  auto pchoose(script_machine& vm, value const& input) -> value { return sample(vm, input, true, false); }

  [[= script::ScriptFn{"pshuffle", true, {}, zl, state}]]
  auto pshuffle(script_machine& vm, value const& input) -> value { return sample(vm, input, true, true); }

  [[= script::ScriptFn{"prand", true, {}, sx, state}]]
  auto prand(double low, double high) -> double { return draw(true, low, high); }

  [[= script::ScriptFn{"psrand", true, {}, sx, state}]]
  auto psrand(std::int64_t input) -> void {
    auto seed = static_cast<std::uint64_t>(input);
    client.private_random_.initialize_state(static_cast<std::uint32_t>(seed ^ (seed >> 32)));
  }

  [[= script::ScriptFn{"IntToString", true, {}, sx, alloc}]]
  auto IntToString(std::int64_t n) -> std::string { return std::to_string(n); }

  [[= script::ScriptFn{"itoa", true, {}, sx, alloc}]]
  auto itoa(std::int64_t n) -> std::string { return std::to_string(n); }

  [[= script::ScriptFn{"atoi", true, {}, sx, pure}]]
  auto atoiDecimal(std::string_view digits) -> std::int64_t { return parse_integer(digits, 10); }

  [[= script::ScriptFn{"atoi", true, {}, sx, pure}]]
  auto atoiRadix(script_machine& vm, std::string_view digits, std::int64_t radix) -> std::int64_t {
    if (radix != 0 && (radix < 2 || radix > 36)) {
      bad(vm);
      return 0;
    }
    return parse_integer(digits, radix);
  }

  [[= script::ScriptFn{"CountDigits", true, {}, zl, pure}]]
  auto CountDigits(std::int64_t input) -> std::int64_t {
    auto n = magnitude(input);
    std::int64_t count = 1;
    while (n >= 10) { n /= 10; ++count; }
    return count;
  }

  [[= script::ScriptFn{"DigitToArray", true, {}, zl, alloc}]]
  auto DigitToArrayNatural(script_machine& vm, std::int64_t input) -> value { return digits(vm, magnitude(input), {}); }

  [[= script::ScriptFn{"DigitToArray", true, {}, zl, alloc}]]
  auto DigitToArray(script_machine& vm, std::int64_t input, std::int64_t width) -> value {
    if (width < 0 || width > bound) return bad(vm);
    return digits(vm, magnitude(input), width);
  }

  [[= script::ScriptFn{"IsAlpha", true, {}, zl, pure}]]
  auto IsAlpha(value const& input) -> bool { return all_chars(input, ascii::alpha); }

  [[= script::ScriptFn{"IsAlnum", true, {}, zl, pure}]]
  auto IsAlnum(value const& input) -> bool { return all_chars(input, ascii::alnum); }

  [[= script::ScriptFn{"IsUpper", true, {}, zl, pure}]]
  auto IsUpper(value const& input) -> bool { return all_chars(input, ascii::upper); }

  [[= script::ScriptFn{"IsLower", true, {}, zl, pure}]]
  auto IsLower(value const& input) -> bool { return all_chars(input, ascii::lower); }

  [[= script::ScriptFn{"IsAscii", true, {}, zl, pure}]]
  auto IsAscii(value const& input) -> bool { return all_chars(input, [](char32_t c) { return c < 128; }); }

  [[= script::ScriptFn{"ToLower", true, {}, zl, alloc}]]
  auto ToLower(script_machine& vm, value const& input) -> value { return change_case(vm, input, ascii::to_lower); }

  [[= script::ScriptFn{"ToUpper", true, {}, zl, alloc}]]
  auto ToUpper(script_machine& vm, value const& input) -> value { return change_case(vm, input, ascii::to_upper); }

  [[= script::ScriptFn{"SplitString2", true, {}, sx, alloc}]]
  auto SplitString2(script_machine& vm, std::string_view input, std::string_view delimiter) -> value {
    auto* engine = vm.get_engine();
    if (delimiter.empty()) return bad(vm);
    std::vector<value> fields;
    std::size_t start{};
    for (;;) {
      auto end = input.find(delimiter, start);
      fields.push_back(value(engine->get_string_type(), input.substr(start, end - start)));
      if (end == input.npos) break;
      start = end + delimiter.size();
    }
    return list(vm, engine->get_string_type(), fields);
  }

  [[= script::ScriptFn{"RegexMatch", true, {}, sx, alloc}]]
  auto RegexMatch(script_machine& vm, value const& input, value const& pattern) -> value { return regex(vm, input, pattern, nullptr, false); }

  [[= script::ScriptFn{"RegexMatchRepeated", true, {}, sx, alloc}]]
  auto RegexMatchRepeated(script_machine& vm, value const& input, value const& pattern) -> value { return regex(vm, input, pattern, nullptr, true); }

  [[= script::ScriptFn{"RegexReplace", true, {}, sx, alloc}]]
  auto RegexReplace(script_machine& vm, value const& input, value const& pattern, value const& replacement) -> value { return regex(vm, input, pattern, &replacement, false); }

  [[= script::ScriptFn{"StringFormat", true, {}, sx, alloc}]]
  auto StringFormat(script_machine& vm, value const& source, std::string_view types, value const& first, std::span<value const> tail) -> value {
    auto* engine = vm.get_engine();
    auto string = [&](std::string_view v) { return value{engine->get_string_type(), v}; };
    // Interpret the upstream type string without manufacturing a platform va_list.
    auto format = codepoints(source);
    if (types.size() != tail.size() + 1) return string("[invalid argc]");
    std::u32string out;
    std::size_t arg{};
    auto invalid = [&] { return string("[invalid format]"); };
    for (std::size_t i{}; i < format.size(); ++i) {
      if (format[i] != '%') { out += format[i]; continue; }
      if (++i == format.size()) return invalid();
      if (format[i] == '%') { out += '%'; continue; }
      if (arg >= types.size()) return string("[invalid argc]");
      auto flags = i;
      while (i < format.size() && std::u32string_view{U"+-0# "}.contains(format[i])) ++i;
      auto options = std::u32string_view{format}.substr(flags, i - flags);
      auto number_field = [&] {
        int n{};
        while (i < format.size() && format[i] >= '0' && format[i] <= '9') {
          n = n * 10 + format[i++] - '0';
          if (n > 4096) break;
        }
        return n;
      };
      auto width = number_field();
      int precision = -1;
      if (i < format.size() && format[i] == '.') {
        ++i;
        precision = number_field();
      }
      if (width > 4096 || precision > 4096) return invalid();
      while (i < format.size() && std::u32string_view{U"hlI64"}.contains(format[i])) ++i;
      if (i == format.size()) return invalid();
      auto code = format[i];
      auto const& item = arg ? tail[arg - 1] : first;
      auto kind = types[arg++];
      std::u32string prefix, part;
      auto sign = [&](bool negative) {
        if (negative) prefix = U"-";
        else if (options.contains('+')) prefix = U"+";
        else if (options.contains(' ')) prefix = U" ";
      };
      bool numeric = false;
      if (kind == 's' && code == 's') {
        part = codepoints(item);
        if (precision >= 0 && std::cmp_less(precision, part.size())) part.resize(precision);
      } else if (kind == 'f' && std::u32string_view{U"fFeEgG"}.contains(code)) {
        double v = item.as_real();
        numeric = std::isfinite(v);
        sign(std::signbit(v));
        if (precision < 0) precision = 6;
        auto style = code == 'e' || code == 'E' ? std::chars_format::scientific :
                     code == 'g' || code == 'G' ? std::chars_format::general : std::chars_format::fixed;
        std::array<char, 4608> text{};
        auto [last, ec] = std::to_chars(text.data(), text.data() + text.size(), std::abs(v), style, precision);
        if (ec != std::errc{}) return invalid();
        part.assign(text.data(), last);
        if (ascii::upper(code)) for (auto& ch : part) ch = ascii::to_upper(ch);
        if (options.contains('#') && precision == 0 && style == std::chars_format::fixed) part += '.';
      } else if (kind == 'd' || kind == 'l') {
        auto v = item.as_int();
        if (kind == 'd') v = static_cast<std::int32_t>(v);
        if (code == 'c') part += static_cast<char32_t>(v);
        else {
          if (!std::u32string_view{U"diuoxX"}.contains(code)) return invalid();
          bool decimal = code == 'i' || code == 'd';
          numeric = precision < 0;
          if (decimal) sign(v < 0);
          auto magnitude = static_cast<std::uint64_t>(v);
          if (decimal && v < 0) magnitude = 0 - magnitude;
          if (!decimal && kind == 'd') magnitude = static_cast<std::uint32_t>(magnitude);
          int base = code == 'o' ? 8 : code == 'x' || code == 'X' ? 16 : 10;
          std::array<char, 32> text{};
          auto result = std::to_chars(text.data(), text.data() + text.size(), magnitude, base);
          if (precision || magnitude) part.assign(text.data(), result.ptr);
          if (code == 'X') for (auto& ch : part) ch = ascii::to_upper(ch);
          if (std::cmp_greater(precision, part.size())) part.insert(0, precision - part.size(), '0');
          if (options.contains('#') && base == 16 && magnitude) prefix = code == 'x' ? U"0x" : U"0X";
          if (options.contains('#') && base == 8 && !part.starts_with('0')) prefix = U"0";
        }
      } else return invalid();
      auto size = prefix.size() + part.size();
      if (std::cmp_greater(width, size)) {
        if (options.contains('-')) part.append(width - size, ' ');
        else if (numeric && options.contains('0')) part.insert(0, width - size, '0');
        else out.append(width - size, ' ');
      }
      out += prefix;
      out += part;
      if (out.size() > bound) return bad(vm);
    }
    return point_string(*engine, out);
  }

  [[= script::ScriptFn{"GetParentScriptDirectory", true, {}, sx, read}]]
  auto GetParentScriptDirectory() -> std::string {
    auto const& dir = client.services_.parent_directory;
    return dir.empty() ? PathProperty::get_file_directory(io::utf8_path(client.engine_->get_path())) : dir;
  }

  [[= script::ScriptFn{"GetCurrentScriptPath", true, {}, zl, read}]]
  auto GetCurrentScriptPath(script_machine& vm) -> std::string {
    auto& unit = *client.engine_;
    return io::utf8_path(unit.lines ? unit.lines->lookup(vm.get_current_line()).path_ : unit.get_path());
  }

  [[= script::ScriptFn{"GetWorkingDirectory", true, {}, sx, read}]]
  auto GetWorkingDirectory(script_machine& vm) -> std::string {
    std::error_code ec;
    auto path = std::filesystem::current_path(ec);
    if (ec) { bad(vm); return {}; }
    return io::utf8_path(path.native());
  }

  [[= script::ScriptFn{"GetModuleName", true, {}, sx, read}]]
  auto GetModuleName() -> std::string { return PathProperty::module_name(); }

  [[= script::ScriptFn{"GetFileName", true, {}, sx, read}]]
  auto GetFileName(std::string_view path) -> std::string { return PathProperty::get_file_name(path); }

  [[= script::ScriptFn{"GetFileNameWithoutExtension", true, {}, sx, read}]]
  auto GetFileNameWithoutExtension(std::string_view path) -> std::string { return PathProperty::get_file_name_without_extension(path); }

  [[= script::ScriptFn{"GetFileTopDirectory", true, {}, sx, read}]]
  auto GetFileTopDirectory(std::string_view path) -> std::string { return PathProperty::get_directory_name(path); }

  [[= script::ScriptFn{"GetFileExtension", true, {}, sx, read}]]
  auto GetFileExtension(std::string_view path) -> std::string { return PathProperty::get_file_extension(path); }

  [[= script::ScriptFn{"GetFileDirectoryFromModule", true, {}, sx, read}]]
  auto GetFileDirectoryFromModule(std::string_view path) -> std::string {
    return PathProperty::reduce_module_directory(PathProperty::get_file_directory(path));
  }

  [[= script::ScriptFn{"IsFileExists", true, {}, sx, read}]]
  auto IsFileExists(std::string_view path) -> bool {
    if (path.empty() || path.contains('\0')) return false;
    std::error_code ec;
    auto& ports = client.services_;
    return std::filesystem::is_regular_file(io::native_path(path), ec) ||
           (ports.files && ports.files->resolve(std::string(path)));
  }

  [[= script::ScriptFn{"IsDirectoryExists", true, {}, sx, read}]]
  auto IsDirectoryExists(std::string_view path) -> bool {
    if (path.empty() || path.contains('\0')) return false;
    std::error_code ec;
    auto& ports = client.services_;
    return std::filesystem::is_directory(io::native_path(path), ec) ||
           (ports.archive_directory && ports.archive_directory(path));
  }

  [[= script::ScriptFn{"GetSystemTimeMilliS", true, {}, sx, clock_read}]]
  auto GetSystemTimeMilliS() -> std::int64_t {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
  }

  [[= script::ScriptFn{"GetSystemTimeMicroS", true, {}, zl, clock_read}]]
  auto GetSystemTimeMicroS() -> std::int64_t {
    using namespace std::chrono;
    return duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
  }

  [[= script::ScriptFn{"GetSystemTimeNanoS", true, {}, sx, clock_read}]]
  auto GetSystemTimeNanoS() -> std::int64_t {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(system_clock::now().time_since_epoch()).count();
  }

  [[= script::ScriptFn{"WriteLog", true, {}, sx, state}]]
  auto WriteLog(value const& first, std::span<value const> tail) -> void {
    auto message = first.utf8();
    for (auto const& item: tail) {
      message += ',';
      message += item.utf8();
    }
    client.Func_WriteLog(script::to_script_text(message));
  }

  [[= script::ScriptFn{"RaiseMessageWindow", false, {}, sx, opaque}]]
  auto RaiseMessageWindow(value const& a, value const& b) -> std::int64_t {
    client.Func_WriteLog(script::to_script_text(a.utf8() + ',' + b.utf8()));
    return 1;
  }

  [[= script::ScriptFn{"RaiseMessageWindow", false, {}, sx, opaque}]]
  auto RaiseMessageWindowWithFlags(value const& a, value const& b, value const& c) -> std::int64_t {
    client.Func_WriteLog(script::to_script_text(a.utf8() + ',' + b.utf8() + ',' + c.utf8()));
    return 1;
  }

  [[= script::ScriptFn{"GetCommonData", true, {}, sx, read}]]
  auto GetCommonData(script_machine& vm, value const& key) -> value { return client.Func_GetCommonData(vm, key, {}); }

  [[= script::ScriptFn{"GetAreaCommonData", true, {}, sx, read}]]
  auto GetAreaCommonData(script_machine& vm, value const& area, value const& key) -> value { return client.api_get_area_common_data(vm, area, key, {}); }

  [[= script::ScriptFn{"DeleteWholeAreaCommonData", true, {}, sx, write}]]
  auto DeleteWholeAreaCommonData(std::string_view area) -> void { client.common_data_manager_->erase(area_key(area)); }

  [[= script::ScriptFn{"LoadAreaCommonDataValuePointer", true, {}, sx, write}]]
  auto LoadAreaCommonDataValuePointerInitial(std::string_view area, std::string_view key, value const& initial) -> std::int64_t {
    auto& manager = *client.common_data_manager_;
    return manager.load_handle(area_key(area), area_key(key), &initial);
  }

  [[= script::ScriptFn{"LoadAreaCommonDataValuePointer", true, {}, sx, write}]]
  auto LoadAreaCommonDataValuePointer(std::string_view area, std::string_view key) -> std::int64_t {
    auto& manager = *client.common_data_manager_;
    return manager.load_handle(area_key(area), area_key(key), nullptr);
  }

  [[= script::ScriptFn{"LoadCommonDataValuePointer", true, {}, sx, write}]]
  auto LoadCommonDataValuePointerInitial(std::string_view key, value const& initial) -> std::int64_t {
    auto& manager = *client.common_data_manager_;
    return manager.load_handle(manager.get_default_area_name(), area_key(key), &initial);
  }

  [[= script::ScriptFn{"LoadCommonDataValuePointer", true, {}, sx, write}]]
  auto LoadCommonDataValuePointer(std::string_view key) -> std::int64_t {
    auto& manager = *client.common_data_manager_;
    return manager.load_handle(manager.get_default_area_name(), area_key(key), nullptr);
  }

  [[= script::ScriptFn{"IsValidCommonDataValuePointer", true, {}, sx, read}]]
  auto IsValidCommonDataValuePointer(std::int64_t id) -> bool {
    return client.common_data_manager_->access_handle(id, nullptr, nullptr);
  }

  [[= script::ScriptFn{"SetCommonDataPtr", true, {}, sx, write}]]
  auto SetCommonDataPtr(std::int64_t id, value const& input) -> void { client.common_data_manager_->access_handle(id, nullptr, &input); }

  [[= script::ScriptFn{"GetCommonDataPtr", true, {}, sx, read}]]
  auto GetCommonDataPtrEmpty(std::int64_t id) -> value { return GetCommonDataPtr(id, {}); }

  [[= script::ScriptFn{"GetCommonDataPtr", true, {}, sx, read}]]
  auto GetCommonDataPtr(std::int64_t id, value const& fallback) -> value {
    auto result = fallback;
    client.common_data_manager_->access_handle(id, &result, nullptr);
    return result;
  }

  [[= script::ScriptFn{"SaveCommonDataAreaA2", false, {}, sx, write}]]
  auto SaveCommonDataAreaA2(std::string_view area, std::string_view path) -> bool { return client.common_file(area, path, true); }

  [[= script::ScriptFn{"LoadCommonDataAreaA2", false, {}, sx, write}]]
  auto LoadCommonDataAreaA2(std::string_view area, std::string_view path) -> bool { return client.common_file(area, path, false); }
};

namespace {
constexpr auto standard_function = [] consteval {
  auto entries = script::collect_bindings<ScriptApi, script::DxAdapter>(sx | zl);
  // Scalar fast paths share their script entry with the recursive array implementation.
  auto attach = [&]<auto fn>(std::string_view name) {
    auto numeric = script::DxAdapter::bind<ScriptApi, fn>(name, fn, true);
    for (auto& entry: entries.storage) {
      if (entry.name != name) continue;
      if (entry.arguments != numeric.arguments) script::binding_trait_error();
      entry.direct = numeric.direct;
      entry.direct_values = numeric.direct_values;
      entry.scalar_overload = true;
      return;
    }
    script::binding_trait_error();
  };
  attach.template operator()<&ScriptApi::scalar_Linear>("Interpolate_Linear");
  attach.template operator()<&ScriptApi::scalar_Smooth>("Interpolate_Smooth");
  attach.template operator()<&ScriptApi::scalar_Smoother>("Interpolate_Smoother");
  attach.template operator()<&ScriptApi::scalar_Accelerate>("Interpolate_Accelerate");
  attach.template operator()<&ScriptApi::scalar_Decelerate>("Interpolate_Decelerate");
  attach.template operator()<&ScriptApi::scalar_X>("Interpolate_X");
  return entries;
}();
static_assert(standard_function.size() == 180);
}  // namespace

void ScriptClientBase::register_standard() {
  add_function<standard_function>();
}
}  // namespace engine::runtime
