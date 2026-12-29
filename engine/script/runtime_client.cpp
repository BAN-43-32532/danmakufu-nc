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

auto ScriptEngineCache::clear_contents() -> void { clear(); }

namespace {
auto client_profile(ClientServices const& services, script::DialectProfile fallback) -> script::DialectProfile {
  auto profile{services.dialect.value_or(fallback)};
  // Explicit ph3sx v1.30 already sets integer_decimal_literals=false and early_ph3sx_delete_event=true.
  // Keep runtime v1.30 archive refinement when an auto-detected ph3sx package mounts a v1.30 archive later.
  if (
    profile.active == script::Dialect::ph3sx
    && !profile.semantics.early_ph3sx_delete_event
    && services.files
    && services.files->has_v130_archive()
  ) {
    profile.syntax.integer_decimal_literals    = false;
    profile.semantics.early_ph3sx_delete_event = true;
    profile.semantics.early_ph3sx_pattern_args = true;
    profile.semantics.direct_damage_rate       = false;
    profile.semantics.early_ph3sx_int_division = true;
  }
  return profile;
}

constexpr auto sx = std::to_underlying(script::Dialect::ph3sx);
constexpr auto zl = std::to_underlying(script::Dialect::zlabel);

enum class CoreConstant { null_value[[= script::ScriptConst{.name = "NULL"}]] };

constexpr auto common_function = script::collect_bindings<ScriptClientBase, script::DxAdapter>(
  std::to_underlying(script::Dialect::core),
  "GetScriptArgument"
);
constexpr auto common_constants = script::collect_constants<CoreConstant, function, [](std::string_view name, auto) {
  return script::dx_constant<0>(name);
}>();
static_assert(common_function.size() == 48);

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
  return L"Cannot open file \"" + PathProperty::reduce_module_directory(path) + L"\"";
}
}  // namespace

auto ScriptClientBase::bindings() -> std::span<function const> { return common_function; }

ScriptClientBase::ScriptClientBase(ClientServices const& services, script::DialectProfile profile):
  services_(services), profile_(client_profile(services, profile)), registry_(profile_.fingerprint()) {
  has_error_        = false;
  engine_           = std::make_unique<ScriptEngineData>();
  machine_          = nullptr;
  client_thread_id_ = 0;
  id_script_        = ID_SCRIPT_FREE;
  value_res_        = value();

  common_data_manager_ = std::make_unique<ScriptCommonDataManager>();
  mt_                  = std::make_unique<ScriptRandom>(services.seed, services.observe);
  mt_->set_mode(profile_.semantics.rng);
  private_random_.set_mode(profile_.semantics.rng);
  add_function<common_function>();
  add_function<common_constants>();
  if (profile_.enabled & (sx | zl)) register_standard();
}

ScriptClientBase::~ScriptClientBase() {
  execution_.reset();
  machine_ = nullptr;
  engine_.reset();
}

auto ScriptClientBase::add_function(std::string_view name, callback f, unsigned arguments) -> void {
  func_.emplace_back(name, f, arguments);
  auto key  = signature({&func_.back(), 1});
  registry_ = ::engine::script::fingerprint(std::as_bytes(std::span(&key, 1)), registry_);
}

auto ScriptClientBase::report_error(int line, std::wstring const& message) -> void {
  if (has_error_) return;
  has_error_             = true;
  std::wstring error_pos = error_line_source(line);

  client_error_ = engine::runtime::source_error(*engine_->lines.get(), line, message, error_pos);
}

auto ScriptClientBase::report_compile_error() -> void {
  if (!engine_ || !engine_->compiled_engine()) return;
  int line = engine_->compiled_engine()->get_error_line();
  report_error(line, engine_->compiled_engine()->get_error_message());
}

auto ScriptClientBase::report_machine_error() -> void {
  if (!machine_) return;
  int line = machine_->get_error_line();
  report_error(line, machine_->get_error_message());
}

auto ScriptClientBase::error_line_source(int line) -> std::wstring {
  if (line <= 0) return {};
  if (engine_->manifest) {
    // A manifest can be shared by multiple machines. Re-expand only for this
    // diagnostic without replacing their source, cache state or line mappings.
    script::SourceStamp stamp{};
    stamp.converted_root = engine_->converted_root;
    script::Compilation compilation{.digest = engine_->root_digest, .force_text = true};
    script::LineMap     lines;
    ScriptHost          host{services_.files};
    script::Cache       cache{std::wstring(script::CompiledScript::directory()), engine_->root_digest ^ overlay_key_};
    auto                source = host.expand(
      stamp,
      compilation,
      lines,
      {engine_->get_path(), engine_->get_source(), std::move(cache), profile_, false, include_scope_}
    );
    return source ? script::error_source(*source, line) : std::wstring{};
  }
  return engine::script::error_source(engine_->get_source(), line);
}

auto ScriptClientBase::expand_source(std::vector<char>& source) -> std::vector<char> {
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
    {engine_->get_path(), source, std::move(cache), profile_, cache_ != nullptr, include_scope_}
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

auto ScriptClientBase::create_engine() -> bool {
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

auto ScriptClientBase::set_source_from_file(std::wstring path) -> bool {
  Timing timer(services_);
  has_error_ = false;
  client_error_.clear();
  execution_.reset();
  machine_ = nullptr;
  if (path.empty()) return fail(missing(path));
  path          = PathProperty::get_unique(path);
  auto* manager = services_.files;
  if (!manager) return fail(missing(path));
  auto& files = *manager;
  if (cache_ != nullptr) {
    if (auto ready = cache_->prepared(path, registry_, files.catalog().ticket())) {
      dependency_hash_ = ready->dependencies.digest;
      engine_          = std::move(ready);
      return true;
    }
    auto                        cached = cache_->find(path, registry_);
    engine::runtime::ScriptHost bridge(&files);
    if (cached != nullptr && bridge.verify(compilation_, *cached.get(), path)) {
      dependency_hash_ = cached->dependencies.digest;
      engine_          = std::move(cached);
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

auto ScriptClientBase::set_source(std::string source) -> bool {
  auto vect = std::ranges::to<std::vector<char>>(source);
  return set_source(vect);
}

auto ScriptClientBase::set_source(std::vector<char>& source) -> bool {
  has_error_ = false;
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

auto ScriptClientBase::compile_source_unit() -> bool {
  if (has_error_) return false;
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
      if (has_error_) return false;
      if (force || !compilation_.hit) engine_->set_source(std::move(source));
      return true;
    }, [&] { return create_engine(); });
    if (!ok) return has_error_ ? false : fail(L"Cannot compile " + engine_->get_path());
    if (engine_->compiled_engine()->get_error()) {
      report_compile_error();
      return false;
    }
    if (cache_ && !engine_->used_fallback && !engine_->get_path().empty())
      cache_->publish(engine_->get_path(), engine_);
  }

  if (services_.preload && !engine_->assets.paths.empty()) services_.preload(engine_->assets);
  return reset();
}

auto ScriptClientBase::reset() -> bool {
  has_error_ = false;
  client_error_.clear();
  paused_    = false;
  value_res_ = {};
  auto ok    = execution_.attach(engine_->compiled_engine(), this);
  machine_   = execution_.get();
  if (!machine_) return fail(L"Cannot create virtual machine");
  if (event_context_) machine_->bind_events(*event_context_, value_res_);
  if (!ok) report_machine_error();
  return ok;
}

auto ScriptClientBase::run_script() -> bool {
  if (has_error_ || !machine_) return false;
  if (execution_.run()) return true;
  report_machine_error();
  return false;
}

auto ScriptClientBase::run_script(std::string target) -> bool {
  if (has_error_ || !machine_) return false;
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

auto ScriptClientBase::is_event_exists(std::string const& name) -> bool {
  if (has_error_ || !machine_) return false;
  return machine_->has_event(name);
}

auto ScriptClientBase::thread_count_now() -> int {
  if (machine_ == nullptr) return 0;
  int res = machine_->get_thread_count();
  return res;
}

auto ScriptClientBase::set_argument_value(value v, int index) -> bool {
  if (index < 0 || index == std::numeric_limits<int>::max()) return false;
  std::scoped_lock guard(argument_lock_);
  v.publish();
  arguments_[index] = std::move(v);
  argument_count_   = std::ranges::max(argument_count_, index + 1);
  return true;
}

auto ScriptClientBase::create_real_value(double r) -> value { return value(&script::real_descriptor, r); }

auto ScriptClientBase::create_boolean_value(bool b) -> value {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_boolean_type(), b);
  return res;
}

auto ScriptClientBase::create_string_value(std::string const& s) -> value {
  script_type_manager* script_types = get_default_script_type_manager();
  std::wstring         wstr         = to_wide(s);
  value                res(script_types->get_string_type(), wstr);
  return res;
}

auto ScriptClientBase::create_string_value(std::wstring const& s) -> value {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_string_type(), s);
  return res;
}

auto ScriptClientBase::create_real_array_value(std::span<double const> list) -> value {
  script_type_manager* script_types = get_default_script_type_manager();
  // The historical empty result carries the empty-string descriptor.
  auto* type = list.empty() && !typed_script() ? script_types->get_string_type()
                                               : script_types->get_array_type(script_types->get_real_type());
  if (machine_ && list.size() == 2) return machine_->coordinates.pair(type, list[0], list[1]);
  return value::numbers(type, list);
}

auto ScriptClientBase::create_string_array_value(std::vector<std::string>& list) -> value {
  auto* types = get_default_script_type_manager();
  auto* type  = types->get_array_type(types->get_string_type());
  if (list.empty() && !typed_script()) return value{types->get_string_type(), std::wstring{}};
  auto res = value::from_cell(script::Value::sequence(type));
  for (auto const& s: list) res.append(type, create_string_value(s));
  return res;
}

auto ScriptClientBase::create_string_array_value(std::vector<std::wstring>& list) -> value {
  auto* types = get_default_script_type_manager();
  auto* type  = types->get_array_type(types->get_string_type());
  if (list.empty() && !typed_script()) return value{types->get_string_type(), std::wstring{}};
  auto res = value::from_cell(script::Value::sequence(type));
  for (auto const& s: list) res.append(type, create_string_value(s));
  return res;
}

auto ScriptClientBase::create_value_array_value(std::vector<value>& list) -> value {
  auto* types = get_default_script_type_manager();
  if (list.empty() && !typed_script()) return value{types->get_string_type(), std::wstring{}};
  auto* element = typed_script() ? (list.empty() ? nullptr : list.front().get_type()) : types->get_real_type();
  auto* type    = types->get_array_type(element);
  auto  result  = value::from_cell(script::Value::sequence(type));
  for (auto const& item: list) {
    if (typed_script() && element && element != item.get_type()) report_script_error(L"Invalid value type for append");
    result.append(type, item);
  }
  return result;
}

auto ScriptClientBase::is_real_value(value& v) -> bool {
  if (has_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_real_type();
}

auto ScriptClientBase::is_boolean_value(value& v) -> bool {
  if (has_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_boolean_type();
}

auto ScriptClientBase::is_string_value(value& v) -> bool {
  if (has_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_string_type();
}

auto ScriptClientBase::is_real_array_value(value& v) -> bool {
  if (has_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_array_type(script_types->get_real_type());
}

auto ScriptClientBase::check_run_in_main_thread() -> bool {
  if (client_thread_id_ == 0 || client_thread_id_ == client_thread_id()) return true;
  report_script_error(L"This function can call in main thread only.\r\n(メインスレッド以外では実行できません。)");
  return false;
}

auto ScriptClientBase::extend_path(std::wstring path) -> std::wstring {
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
  if (profile_.enabled & sx) ++counts().shared;
  return mt_->get_real(low, high);
}

auto ScriptClientBase::Func_ToString(script_machine& vm, value const& input) -> ScriptString {
  auto*      type   = vm.get_engine()->get_string_type();
  auto const points = input.points();
  if (input.get_type() == type && !points.empty() && std::ranges::all_of(points, engine::text::scalar)) return {input};
  if (!input.has_data() && profile_.semantics.typed_int64) return {value(type, std::wstring{L"(NULL)"})};
  return {value(type, input.as_string())};
}

auto ScriptClientBase::Func_IntToString(int number) -> std::wstring { return std::to_wstring(number); }

auto ScriptClientBase::Func_ItoA(int number) -> std::wstring { return std::to_wstring(number); }

auto ScriptClientBase::Func_RtoA(double number) -> std::wstring { return std::format(L"{:.6f}", number); }

auto ScriptClientBase::Func_RtoS(std::wstring const& format, double num) -> std::wstring {
  auto const invalid = typed_script() ? L"[invalid format]" : L"error format";
  int        space{}, zero{}, fraction{};
  bool       decimal{};
  if (format.size() > 65536) return invalid;
  for (auto ch: format) {
    if (ch > 127 || (typed_script() && !std::wstring_view{L"#.0"}.contains(ch))) return invalid;
    if (ch == L'#') ++space;
    if (ch == L'.' && std::exchange(decimal, true)) return invalid;
    if (ch == L'0') ++(decimal ? fraction : zero);
  }
  if (!zero && !space) return typed_script() ? invalid : L"";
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
  auto const        invalid = typed_script() ? L"[invalid format]" : L"error format";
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
  if (width < 0) return invalid;
  if (pattern.starts_with(L'.')) {
    pattern.remove_prefix(1);
    precision = read();
    if (precision < 0) return invalid;
  }
  if (pattern.empty()) return typed_script() ? invalid : L"";
  if (pattern == L"f") {
    if (precision < 0) precision = 6;
    if (left) return std::format(L"{:<{}.{}f}", input.as_real(typed_script()), width, precision);
    if (pad) return std::format(L"{:0{}.{}f}", input.as_real(typed_script()), width, precision);
    return std::format(L"{:{}.{}f}", input.as_real(typed_script()), width, precision);
  }
  if (pattern == L"s") {
    auto bytes = typed_script() ? text::to_utf8(input.as_string()).value_or("") : to_mbcs(input.as_string());
    if (precision >= 0 && std::cmp_less(precision, bytes.size())) {
      auto end = static_cast<std::size_t>(precision);
      if (typed_script())
        while (end && (bytes[end] & 0xc0) == 0x80) --end;
      bytes.resize(end);
    }
    if (std::cmp_greater(width, bytes.size()))
      bytes.insert(left ? bytes.size() : 0, static_cast<unsigned>(width) - bytes.size(), ' ');
    return typed_script() ? text::from_utf8(bytes).value_or(L"") : to_wide(bytes);
  }
  if (pattern != L"d") return invalid;
  auto n   = typed_script() ? input.as_int() : script::number<int>(input.as_real());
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

auto ScriptClientBase::Func_AtoR(std::wstring const& input) -> double {
  return script::parse_script_real(text::to_utf8(input).value_or(""), true);
}

auto ScriptClientBase::Func_TrimString(std::wstring const& text) -> std::wstring {
  return text::trim_legacy_wide(text);
}

auto ScriptClientBase::Func_SplitString(std::wstring const& text, std::wstring const& delimiter)
  -> std::vector<std::wstring> {
  if (!typed_script()) return utility::split(text, delimiter);
  std::vector<std::wstring> parts;
  std::size_t               start{};
  for (;;) {
    auto const end = text.find_first_of(delimiter, start);
    parts.emplace_back(text, start, end - start);
    if (end == std::wstring::npos) return parts;
    start = end + 1;
  }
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
                                                                                      : entry.path
    )
  );
  directory.publish();
  cache = {engine_->lines, entry.line_start, entry.line_end, std::move(directory)};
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
  if (services_.log) services_.log(message);
}

auto ScriptClientBase::Func_RaiseError(std::wstring const& message) -> void { report_script_error(message); }

auto ScriptClientBase::Func_SetDefaultCommonDataArea(std::wstring const& area) -> void {
  common_data_manager_->set_default_area_name(script::common_key(area));
}

auto ScriptClientBase::Func_SetCommonData(script_machine& vm, value const& key, value const& input) -> void {
  common_data_manager_->access<false, true>(vm, {nullptr, key, input});
}

auto ScriptClientBase::Func_GetCommonData(script_machine& vm, value const& key, value const& input) -> value {
  fence_stage(&key);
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
  fence_stage(&key, &area);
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

auto ScriptCommonDataManager::intern_key(value const& key) -> InternedKey const& {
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

auto ScriptCommonData::read_record(RecordBuffer& record, bool replay) -> bool {
  auto values = engine::runtime::read_common(record, *ScriptClientBase::get_default_script_type_manager(), replay);
  if (!values) return false;
  std::scoped_lock guard(*gate_);
  tokens_.clear();
  fields_.replace(std::move(*values));
  gate_->invalidate();
  return true;
}

auto ScriptCommonData::write_record(RecordBuffer& record) -> bool {
  std::scoped_lock guard(*gate_);
  return engine::runtime::write_common(record, fields_.rows());
}
}  // namespace engine::runtime

engine::runtime::ScriptCommonDataManager::ScriptCommonDataManager(std::uint64_t main_thread_id):
  main_thread_id_(main_thread_id) {}

auto engine::runtime::ScriptCommonDataManager::clear_contents() -> void { clear(); }

auto engine::runtime::ScriptCommonDataManager::create_area(std::string const& name) -> void { create(name); }

auto engine::runtime::ScriptCommonDataManager::copy_area(std::string const& dest, std::string const& src) -> void {
  copy({dest, src});
}

namespace engine::runtime {
auto ScriptCommonDataManager::sweep_handles() -> void {
  // Amortize reclamation over new registrations. Don't wait on another store while pruning.
  std::erase_if(slots_, [&](auto const& entry) {
    auto const& [id, slot] = entry;
    auto area              = slot.area.lock();
    if (!area || area != get(slot.name)) return true;
    std::unique_lock lock{*area->gate_, std::try_to_lock};
    if (!lock) return false;
    auto const found = area->tokens_.find(slot.key);
    return found == area->tokens_.end() || found->second != id;
  });
  next_sweep_ = 2 * (slots_.size() + 1);
}

auto ScriptCommonDataManager::load_handle(std::string const& name, std::string const& key, value const* initial)
  -> std::int64_t {
  auto area = get(name);
  if (!area) return 0;
  std::unique_lock manager{gate(), std::defer_lock};
  std::unique_lock owner{*area->gate_, std::defer_lock};
  if (&gate() == area->gate_.get()) manager.lock();
  else std::lock(manager, owner);
  if (area != get(name)) return 0;
  if (!area->contains(key)) {
    if (!initial) return 0;
    area->set(key, *initial);
  }
  auto& token = area->tokens_[key];
  if (!token) {
    // Reserve the entire 32-bit range for non-handle script values.
    static std::atomic<std::uint64_t> generation{1ull << 32u};
    auto const                        id = generation.fetch_add(1, std::memory_order_relaxed);
    if (!std::in_range<std::int64_t>(id)) return 0;
    token = id;
  }
  if (slots_.size() >= next_sweep_) sweep_handles();
  auto [it, added] = slots_.try_emplace(token, area, name, key);
  if (!added && it->second.name != name) it->second.name = name;
  return static_cast<std::int64_t>(token);
}

auto ScriptCommonDataManager::access_handle(std::int64_t id, value* read, value const* write) -> bool {
  auto const       token = static_cast<std::uint64_t>(id);
  std::unique_lock manager{gate()};
  auto const       pos = slots_.find(token);
  if (pos == slots_.end()) return false;
  auto area = pos->second.area.lock();
  if (!area) return false;
  std::unique_lock<ScriptCommonData::Gate> other;
  if (&gate() != area->gate_.get()) {
    other = std::unique_lock{*area->gate_, std::defer_lock};
    manager.unlock();
    std::lock(manager, other);
  }
  auto const current_slot = slots_.find(token);
  if (current_slot == slots_.end()) return false;
  auto const& slot = current_slot->second;
  if (area != get(slot.name)) return false;
  auto const it = area->tokens_.find(slot.key);
  if (it == area->tokens_.end() || it->second != token) return false;
  if (read) *read = area->get(slot.key);
  if (write) area->set(slot.key, *write);
  return true;
}

namespace {
auto write_typed(record::CommonWriter& out, value const& v) -> bool {
  if (!v.has_data()) return false;
  if (v.is_integer()) return out.write_integer(v.as_int());
  if (v.numeric()) return out.write_real(v.as_real());
  if (!v.owns_array()) {
    if (v.get_type() != &script::char_descriptor) return out.write_bool(v.as_boolean());
    auto const ch = v.as_char();
    return ch <= 0xffff && text::scalar(ch) && out.write_char(static_cast<std::uint16_t>(ch));
  }
  if (v.get_type()->get_element() == &script::char_descriptor) {
    // Native files count UTF-16 code units, including both halves of a surrogate pair.
    auto const points = v.points();
    if (points.size() > out.budget()) return false;
    auto const units =
      points.size() + static_cast<std::size_t>(std::ranges::count_if(points, [](auto ch) { return ch > 0xffff; }));
    if (!out.begin_array(static_cast<std::uint32_t>(units))) return false;
    for (auto ch: points) {
      if (!text::scalar(ch)) return false;
      if (ch > 0xffff) {
        ch -= 0x10000;
        if (!out.write_char(static_cast<std::uint16_t>(0xd800 + (ch >> 10)))) return false;
        ch = 0xdc00 + (ch & 0x3ff);
      }
      if (!out.write_char(static_cast<std::uint16_t>(ch))) return false;
    }
    return true;
  }
  auto const n = v.length_as_array();
  if (!out.begin_array(n)) return false;
  for (unsigned i{}; i < n; ++i)
    if (!write_typed(out, v.index_as_array(i))) return false;
  return true;
}

auto read_typed(script_type_manager& types, record::CommonReader& in) -> value {
  auto tag = in.read_tag();
  if (!tag) return {};
  using enum record::CommonValue::Kind;
  switch (*tag) {
  case integer: {
    auto v = in.read_integer();
    return v ? value::integer(*v) : value{};
  }
  case real: {
    auto v = in.read_real();
    return v ? value{types.get_real_type(), *v} : value{};
  }
  case character: {
    auto v = in.read_char();
    return v && text::scalar(*v) ? value{types.get_char_type(), static_cast<char32_t>(*v)} : value{};
  }
  case boolean: {
    auto v = in.read_bool();
    return v ? value{types.get_boolean_type(), *v} : value{};
  }
  case array: {
    auto n = in.read_array_len();
    if (!n) return {};
    if (in.char_sequence(*n)) {
      auto* type   = types.get_string_type();
      auto  result = value::from_cell(script::Value::sequence(type));
      for (std::uint32_t i{}; i < *n; ++i) {
        auto unit = in.read_char();
        if (!unit) return {};
        char32_t ch = *unit;
        if (ch >= 0xd800 && ch <= 0xdbff) {
          if (++i == *n) return {};
          auto low = in.read_char();
          if (!low || *low < 0xdc00 || *low > 0xdfff) return {};
          ch = 0x10000 + ((ch - 0xd800) << 10) + *low - 0xdc00;
        }
        if (!text::scalar(ch)) return {};
        result.append(type, value{types.get_char_type(), ch});
      }
      return result;
    }
    auto first = *n ? read_typed(types, in) : value{};
    if (*n && !first.has_data()) return {};
    auto* type   = types.get_array_type(*n ? first.get_type() : nullptr);
    auto  result = value::from_cell(script::Value::sequence(type));
    if (*n) result.append(type, first);
    for (std::uint32_t i{1}; i < *n; ++i) {
      auto item = read_typed(types, in);
      if (!item.has_data()) return {};
      result.append(type, item);
    }
    return result;
  }
  }
  return {};
}
}  // namespace

auto ScriptCommonData::typed_value(std::string const& key, record::CommonWriter& out) -> bool {
  auto item = get_value(key);
  return !item.has_data() || (write_typed(out, item) && out.finished());
}

auto ScriptCommonData::read_typed_value(std::string const& key, record::Bytes payload, unsigned& budget) -> bool {
  value item;
  if (!payload.empty()) {
    record::CommonReader in{payload, limit::max_record_depth, budget};
    item = read_typed(*ScriptClientBase::get_default_script_type_manager(), in);
    if (!item.has_data() || !in.finished()) return false;
    budget = in.budget();
  }
  set_value(key, std::move(item));
  return true;
}

auto ScriptClientBase::common_file(std::string_view area, std::string_view path, bool save) -> bool {
  constexpr std::string_view magic{"DNHCDR\0\0", 8};
  if (path.empty() || path.contains('\0')) return false;
  auto  name    = area_key(area);
  auto& manager = *common_data_manager_;
  if (save) {
    bool                      wide = profile_.active == script::Dialect::zlabel;
    record::UntypedRecordFile data{
      .version = wide ? record::zlabel_version : record::ph3sx_version, .entries = {}, .version_bytes = wide ? 8u : 4u
    };
    {
      std::lock_guard lock(manager.gate());
      auto            src = manager.get_data(name);
      if (!src) return false;
      auto budget = limit::max_record_items;
      for (auto const& key: src->get_key_list()) {
        auto& bytes = data.entries.emplace_back(key, std::vector<char>{}).data;
        if (wide) bytes.resize(4);
        record::CommonWriter out{bytes, limit::max_record_depth, budget};
        if (!src->typed_value(key, out)) return false;
        budget = out.budget();
        if (wide) {
          auto const size = static_cast<std::uint32_t>(bytes.size() - 4);
          std::ranges::copy(std::bit_cast<std::array<char, 4>>(size), bytes.begin());
        }
      }
    }
    auto encoded = record::encode_untyped_record(data, magic);
    if (!encoded) return false;
    std::error_code ec;
    auto            native = io::native_path(path);
    auto            parent = std::filesystem::path(native).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    if (services_.saves) return !ec && services_.saves->submit(path, *encoded, true);
    return !ec && io::atomic_write(native, std::as_bytes(std::span(*encoded)), true).has_value();
  }
  if (services_.saves) services_.saves->wait(path);
  auto data = record::read_untyped_record(path, {.magic = magic});
  auto dest = manager.make_area();
  if (!data) {
    RecordBuffer classic;
    if (!classic.read_from_file(path) || !dest->read_record(classic)) return false;
  } else {
    using enum record::CommonEntryFormat;
    auto format = data->version_bytes == 8 ? zlabel_sized : ph3sx_plain;
    // Early dnc zlabel saves omitted every prefix. Never mix layouts or retry a
    // malformed sized field as plain once any native field has been identified.
    if (format == zlabel_sized && std::ranges::none_of(data->entries, [](auto const& entry) {
      return record::common_payload(entry.data, zlabel_sized).has_value();
    }))
      format = ph3sx_plain;
    auto budget = limit::max_record_items;
    for (auto const& [key, bytes]: data->entries) {
      auto payload = record::common_payload(bytes, format);
      if (!payload || !dest->read_typed_value(key, *payload, budget)) return false;
    }
  }
  manager.set_data(name, std::move(dest));
  return true;
}
}  // namespace engine::runtime
