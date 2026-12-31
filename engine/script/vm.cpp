module dnc.engine.script.vm;
import std;
import dnc.engine.core.diag;
import dnc.engine.core.math;
import dnc.engine.asset.unicode;
import dnc.engine.sim.world;

namespace engine::script {
namespace {
struct PhaseScope {
  VmObserver const& observer;
  bool              enabled;
  std::uint8_t      previous{};

  PhaseScope(VmObserver const& hooks, VmPhase phase): observer(hooks), enabled(hooks.profiling()) {
    if (enabled && observer.enter_phase) previous = (*observer.enter_phase)(phase);
  }

  PhaseScope(PhaseScope const&)                    = delete;
  PhaseScope(PhaseScope&&)                         = delete;
  auto operator=(PhaseScope const&) -> PhaseScope& = delete;
  auto operator=(PhaseScope&&) -> PhaseScope&      = delete;

  ~PhaseScope() {
    if (enabled && observer.leave_phase) (*observer.leave_phase)(previous);
  }
};

struct StartupScope {
  decltype(VmObserver::startup) notify{};

  StartupScope(VmObserver const& hooks, bool requested) {
    if (requested && hooks.startup && hooks.profiling()) {
      notify = hooks.startup;
      (*notify)(true);
    }
  }

  StartupScope(StartupScope const&)                    = delete;
  StartupScope(StartupScope&&)                         = delete;
  auto operator=(StartupScope const&) -> StartupScope& = delete;
  auto operator=(StartupScope&&) -> StartupScope&      = delete;

  ~StartupScope() {
    if (notify) (*notify)(false);
  }
};

template<bool Enabled>
struct Dispatch {
  VmObserver const& observer;
  unsigned          op;
  std::int64_t      start{};

  Dispatch(VmObserver const& hooks, unsigned opcode): observer(hooks), op(opcode) {
    if constexpr (Enabled)
      if (observer.begin_dispatch) start = observer.begin_dispatch(observer.context);
  }

  Dispatch(Dispatch const&)                    = delete;
  Dispatch(Dispatch&&)                         = delete;
  auto operator=(Dispatch const&) -> Dispatch& = delete;
  auto operator=(Dispatch&&) -> Dispatch&      = delete;

  ~Dispatch() {
    if constexpr (Enabled)
      if (observer.end_dispatch) observer.end_dispatch(observer.context, op, start);
  }
};
}  // namespace

auto evaluate_numeric(NumericBinding id, double x, double y) noexcept -> double {
  constexpr double pi      = std::numbers::pi;
  auto             degrees = [=](double angle) { return angle * 180 / pi; };
  auto             radians = [=](double angle) { return angle * pi / 180; };
  switch (id) {
  case NumericBinding::min  : return x <= y ? x : y;
  case NumericBinding::max  : return x >= y ? x : y;
  case NumericBinding::power: return ::engine::math::pow(x, y);
  case NumericBinding::log  : return ::engine::math::log(x);
  case NumericBinding::log10: return ::engine::math::log10(x);
  case NumericBinding::sin  : return ::engine::math::sin(radians(x));
  case NumericBinding::cos  : return ::engine::math::cos(radians(x));
  case NumericBinding::tan  : return ::engine::math::tan(radians(x));
  case NumericBinding::asin : return degrees(::engine::math::asin(x));
  case NumericBinding::acos : return degrees(::engine::math::acos(x));
  case NumericBinding::atan : return degrees(::engine::math::atan(x));
  case NumericBinding::atan2: return degrees(::engine::math::atan2(x, y));
  default                   : break;
  }
  std::terminate();
}

namespace {
// A CP932 lead byte followed by a digit cannot begin a legacy key.
// Hex UTF-8 keeps the extension free of NUL and the reserved "_size" suffix.
constexpr std::string_view unicode_key_prefix = "\x81\x30U1:";
constexpr std::string_view key_digits         = "0123456789abcdef";
}  // namespace

auto common_key(std::wstring_view name) -> std::string {
  auto legacy = text::to_codepage(name, 932);
  if (!legacy.contains('\0') && text::from_codepage(legacy, 932) == name) return legacy;
  auto utf8 = text::to_utf8(name);
  if (!utf8) return {};
  std::string key(unicode_key_prefix);
  for (char ch: *utf8) {
    auto const byte = static_cast<unsigned char>(ch);
    key.push_back(key_digits[byte / 16u]);
    key.push_back(key_digits[byte % 16u]);
  }
  return key;
}

auto common_name(std::string_view key) -> std::wstring {
  auto legacy = [&] { return text::from_codepage(key, 932); };
  if (!key.starts_with(unicode_key_prefix)) return legacy();
  auto encoded = key.substr(unicode_key_prefix.size());
  if (encoded.empty() || encoded.size() % 2 != 0) return legacy();
  std::string bytes;
  bytes.reserve(encoded.size() / 2);
  while (!encoded.empty()) {
    auto const high = key_digits.find(encoded[0]);
    auto const low  = key_digits.find(encoded[1]);
    if (high == key_digits.npos || low == key_digits.npos) return legacy();
    bytes.push_back(std::bit_cast<char>(static_cast<unsigned char>(high * 16 + low)));
    encoded.remove_prefix(2);
  }
  auto name = text::from_utf8(bytes);
  if (!name || common_key(*name) != key) return legacy();
  return *std::move(name);
}

auto to_mbcs(std::wstring const& text) -> std::string { return engine::text::to_codepage(text, 932); }

auto to_wide(std::string const& text) -> std::wstring { return engine::text::from_codepage(text, 932); }

ScriptValue::ScriptValue(TypeData* t, std::wstring const& v): cell_(Cell::string(t, v)) {}

namespace {
auto truncate_integer(double value) noexcept -> std::int64_t {
  // Match the MSVC conversion sentinel without casting an out-of-range double.
  if (!(value >= -0x1p63 && value < 0x1p63)) return std::numeric_limits<std::int64_t>::min();
  return static_cast<std::int64_t>(value);
}
}  // namespace

auto ScriptValue::as_int() const -> std::int64_t {
  if (is_integer()) return cell_.integer();
  if (numeric()) return truncate_integer(number() + (number() > 0 ? 0.000001 : -0.000001));
  if (!owns_array()) return cell_.scalar();
  if (get_type()->get_element() != &char_descriptor) return length_as_array();
  auto const text  = utf8();
  auto       start = text.find_first_not_of(" \t\r\n\v\f");
  if (start == text.npos) return 0;
  if (text[start] == '+') {
    ++start;
    if (start == text.size() || text[start] == '-') return 0;
  }
  std::int64_t result{};
  auto         parsed = std::from_chars(text.data() + start, text.data() + text.size(), result);
  return parsed.ec == std::errc{} ? result : 0;
}

auto ScriptValue::array_number(bool typed) const -> double {
  if (get_type()->get_element() != &char_descriptor) return typed ? static_cast<double>(length_as_array()) : 0.;
  return parse_script_real(typed ? utf8() : to_mbcs(as_string()), typed);
}

auto parse_script_real(std::string_view prefix, bool allow_nonfinite) -> double {
  auto start = prefix.find_first_not_of(" \t\r\n\f\v");
  if (start == prefix.npos) return 0.;
  prefix.remove_prefix(start);
  bool const negative = prefix.front() == '-';
  if (negative || prefix.front() == '+') prefix.remove_prefix(1);
  if (prefix.empty() || prefix.front() == '-' || prefix.front() == '+') return 0.;
  bool const hex = prefix.starts_with("0x") || prefix.starts_with("0X");
  if (hex) prefix.remove_prefix(2);
  double number{};
  auto   parsed = std::from_chars(
    prefix.data(), prefix.data() + prefix.size(), number, hex ? std::chars_format::hex : std::chars_format::general
  );
  if (parsed.ec != std::errc{} || (!allow_nonfinite && !std::isfinite(number))) return 0.;
  return negative ? -number : number;
}

auto ScriptValue::as_char() const -> char32_t {
  switch (cell_.kind()) {
  case Kind::integer  : return static_cast<char32_t>(static_cast<char16_t>(cell_.integer()));
  case Kind::real     : return number() >= 0 && number() < 4294967296. ? static_cast<char32_t>(number()) : U'\0';
  case Kind::boolean  : return cell_.scalar() ? U'1' : U'0';
  case Kind::character: return static_cast<char32_t>(cell_.scalar());
  default             : return U'\0';
  }
}

auto ScriptValue::utf8() const -> std::string {
  std::string result;
  utf8({}, result);
  return result;
}

auto ScriptValue::utf8(std::span<char> buffer, std::string& overflow) const -> std::string_view {
  if (!points().empty()) return cell_.utf8(buffer, overflow);
  // Keep Woo formatting for numbers, booleans and non-string arrays.
  overflow = engine::text::to_utf8(as_string()).value_or(std::string{});
  return overflow;
}

auto ScriptValue::as_string() const -> std::wstring {
  std::wstring result;
  switch (cell_.kind()) {
  case Kind::integer  : return std::to_wstring(cell_.integer());
  case Kind::real     : return std::format(L"{:.6f}", number());
  case Kind::character: engine::text::append_point(result, as_char()); return result;
  case Kind::boolean  : return as_boolean() ? L"true" : L"false";
  case Kind::array:
    if (get_type()->get_element() == &char_descriptor) {
      result.reserve(cell_.size());
      if (auto cps = points(); !cps.empty()) {
        for (char32_t cp: cps) {
          if (cp <= 0xffff) result.push_back(static_cast<wchar_t>(cp));
          else engine::text::append_point(result, cp);
        }
        return result;
      }
      for (unsigned i = 0; i < length_as_array(); ++i) engine::text::append_point(result, index_as_array(i).as_char());
      return result;
    }
    result = L"[";
    for (unsigned i = 0; i < length_as_array(); ++i) {
      if (i) result += L',';
      result += index_as_array(i).as_string();
    }
    return result + L"]";
  default: return L"(VOID)";
  }
}

namespace builtin {
auto add(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv) -> ScriptValue {
  ::engine::diag::invariant(argc == 2);
  if (argv[0].owns_array()) {
    if (argv[0].get_type() != argv[1].get_type()) {
      std::wstring diagnostic;
      diagnostic += L"variable type mismatch\r\n";
      diagnostic += L"(型が一致しません)";
      machine->raise_error(diagnostic);
      return ScriptValue();
    }
    if (argv[0].length_as_array() != argv[1].length_as_array()) {
      std::wstring diagnostic;
      diagnostic += L"array length mismatch\r\n";
      diagnostic += L"(長さが一致しません)";
      machine->raise_error(diagnostic);
      return ScriptValue();
    }
    ScriptValue result;
    for (unsigned i = 0; i < argv[1].length_as_array(); ++i) {
      std::array<ScriptValue, 2> v{};
      v[0] = argv[0].index_as_array(i);
      v[1] = argv[1].index_as_array(i);
      result.append(argv[1].get_type(), add(machine, 2, v.data()));
    }
    return result;
  } else return ScriptValue(machine->get_engine()->get_real_type(), argv[0].as_real() + argv[1].as_real());
}

auto subtract(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  ::engine::diag::invariant(argc == 2);
  if (argv[0].owns_array()) {
    if (argv[0].get_type() != argv[1].get_type()) {
      std::wstring diagnostic;
      diagnostic += L"variable type mismatch\r\n";
      diagnostic += L"(型が一致しません)";
      machine->raise_error(diagnostic);
      return ScriptValue();
    }
    if (argv[0].length_as_array() != argv[1].length_as_array()) {
      std::wstring diagnostic;
      diagnostic += L"array length mismatch\r\n";
      diagnostic += L"(長さが一致しません)";
      machine->raise_error(diagnostic);
      return ScriptValue();
    }
    ScriptValue result;
    for (unsigned i = 0; i < argv[1].length_as_array(); ++i) {
      std::array<ScriptValue, 2> v{};
      v[0] = argv[0].index_as_array(i);
      v[1] = argv[1].index_as_array(i);
      result.append(argv[1].get_type(), subtract(machine, 2, v.data()));
    }
    return result;
  } else return ScriptValue(machine->get_engine()->get_real_type(), argv[0].as_real() - argv[1].as_real());
}

auto multiply(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  return ScriptValue(machine->get_engine()->get_real_type(), argv[0].as_real() * argv[1].as_real());
}

auto divide(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  return ScriptValue(machine->get_engine()->get_real_type(), argv[0].as_real() / argv[1].as_real());
}

auto remainder(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  double x = argv[0].as_real();
  double y = argv[1].as_real();
  return ScriptValue(machine->get_engine()->get_real_type(), scalar::remainder(x, y));
}

auto modc(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv) -> ScriptValue {
  double x = argv[0].as_real();
  double y = argv[1].as_real();
  return ScriptValue(machine->get_engine()->get_real_type(), scalar::modc(x, y));
}

auto negative(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  return ScriptValue(machine->get_engine()->get_real_type(), -argv[0].as_real());
}

auto power(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  return ScriptValue(machine->get_engine()->get_real_type(), math::pow(argv[0].as_real(), argv[1].as_real()));
}

auto compare(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  if (machine->get_engine()->dialect_profile().semantics.typed_int64) {
    auto const& a = argv[0];
    auto const& b = argv[1];
    if (!a.has_data() || !b.has_data() || a.owns_array() != b.owns_array()) {
      machine->raise_error(L"Variables of different types are being compared");
      return {};
    }
    auto order = [](auto x, auto y) { return ScriptValue::integer(x == y ? 0 : x < y ? -1 : 1); };
    if (!a.owns_array()) {
      if (a.numeric() || b.numeric()) return order(a.as_real(), b.as_real());
      if (a.is_integer() || b.is_integer()) return order(a.as_int(), b.as_int());
      if (a.get_type() == &char_descriptor || b.get_type() == &char_descriptor) return order(a.as_char(), b.as_char());
      return order(a.as_boolean(), b.as_boolean());
    }
    auto const length = a.length_as_array();
    if (length != b.length_as_array()) return order(length, b.length_as_array());
    for (unsigned i{}; i < length; ++i) {
      std::array pair{a.index_as_array(i), b.index_as_array(i)};
      auto       result = compare(machine, 2, pair.data());
      if (!result.has_data() || result.as_int() != 0) return result;
    }
    return ScriptValue::integer(0);
  }
  if (argv[0].has_data() && argv[0].get_type() == argv[1].get_type()) {
    int r = 0;

    switch (argv[0].get_type()->get_kind()) {
    case TypeData::tk_real: {
      double a = argv[0].as_real();
      double b = argv[1].as_real();
      r        = (a == b) ? 0 : (a < b) ? -1 : 1;
    } break;

    case TypeData::tk_char: {
      char32_t a = argv[0].as_char();
      char32_t b = argv[1].as_char();
      r          = (a == b) ? 0 : (a < b) ? -1 : 1;
    } break;

    case TypeData::tk_boolean: {
      bool a = argv[0].as_boolean();
      bool b = argv[1].as_boolean();
      r      = (a == b) ? 0 : (a < b) ? -1 : 1;
    } break;

    case TypeData::tk_array: {
      auto const left = argv[0].points(), right = argv[1].points();
      if (!left.empty() && !right.empty()) {
        r = left == right ? 0 : left < right ? -1 : 1;
        break;
      }
      for (unsigned i = 0; i < argv[0].length_as_array(); ++i) {
        if (i >= argv[1].length_as_array()) {
          r = +1;  //"123" > "12"
          break;
        }

        std::array<ScriptValue, 2> v{};
        v[0] = argv[0].index_as_array(i);
        v[1] = argv[1].index_as_array(i);
        r    = static_cast<int>(compare(machine, 2, v.data()).as_real());
        if (r != 0) break;
      }
      if (r == 0 && argv[0].length_as_array() < argv[1].length_as_array()) {
        r = -1;  //"12" < "123"
      }
    } break;

    default: std::unreachable();
    }
    return ScriptValue(machine->get_engine()->get_real_type(), static_cast<double>(r));
  } else {
    std::wstring diagnostic;
    diagnostic += L"Variables of different types are being compared\r\n";
    diagnostic += L"(型が違う値同士を比較しようとしました)";
    machine->raise_error(diagnostic);
    return ScriptValue();
  }
}

auto predecessor(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  ::engine::diag::invariant(argc == 1);
  if (!argv->has_data()) {
    machine->raise_error(L"Missing operand");
    return {};
  }
  if (machine->get_engine()->dialect_profile().semantics.typed_int64 && argv->owns_array()) {
    auto result = ScriptValue::from_cell(Value::sequence(argv->get_type()));
    for (unsigned i{}; i < argv->length_as_array(); ++i) {
      auto item = argv->index_as_array(i);
      auto next = predecessor(machine, 1, &item);
      if (!next.has_data()) return {};
      result.append(argv->get_type(), next);
    }
    return result;
  }
  switch (argv[0].get_type()->get_kind()) {
  case TypeData::tk_int:
    return ScriptValue::integer(std::bit_cast<std::int64_t>(static_cast<std::uint64_t>(argv[0].as_int()) - 1));
  case TypeData::tk_real: return ScriptValue(argv[0].get_type(), argv[0].as_real() - 1);
  case TypeData::tk_char: {
    char32_t c = argv[0].as_char();
    --c;
    return ScriptValue(argv[0].get_type(), c);
  }
  case TypeData::tk_boolean: return ScriptValue(argv[0].get_type(), false);
  default:
    std::wstring diagnostic;
    diagnostic += L"This variables does not allow predecessor\r\n";
    diagnostic += L"(この型の値にpredecessorは使えません)";
    machine->raise_error(diagnostic);
    return ScriptValue();
  }
}

auto successor(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  ::engine::diag::invariant(argc == 1);
  if (!argv->has_data()) {
    machine->raise_error(L"Missing operand");
    return {};
  }
  if (machine->get_engine()->dialect_profile().semantics.typed_int64 && argv->owns_array()) {
    auto result = ScriptValue::from_cell(Value::sequence(argv->get_type()));
    for (unsigned i{}; i < argv->length_as_array(); ++i) {
      auto item = argv->index_as_array(i);
      auto next = successor(machine, 1, &item);
      if (!next.has_data()) return {};
      result.append(argv->get_type(), next);
    }
    return result;
  }
  switch (argv[0].get_type()->get_kind()) {
  case TypeData::tk_int:
    return ScriptValue::integer(std::bit_cast<std::int64_t>(static_cast<std::uint64_t>(argv[0].as_int()) + 1));
  case TypeData::tk_real: return ScriptValue(argv[0].get_type(), argv[0].as_real() + 1);

  case TypeData::tk_char: {
    char32_t c = argv[0].as_char();
    ++c;
    return ScriptValue(argv[0].get_type(), c);
  }
  case TypeData::tk_boolean: return ScriptValue(argv[0].get_type(), true);
  default                  : {
    std::wstring diagnostic;
    diagnostic += L"This variables does not allow successor\r\n";
    diagnostic += L"(この型の値にpredecessorは使えません)";
    machine->raise_error(diagnostic);
    return ScriptValue();
  }
  }
}

auto true_(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  return ScriptValue(machine->get_engine()->get_boolean_type(), true);
}

auto false_(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  return ScriptValue(machine->get_engine()->get_boolean_type(), false);
}

auto not_(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv) -> ScriptValue {
  return ScriptValue(machine->get_engine()->get_boolean_type(), !argv[0].as_boolean());
}

auto length(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  ::engine::diag::invariant(argc == 1);
  auto const size = argv[0].owns_array() ? argv[0].length_as_array() : 0u;
  if (machine->get_engine()->dialect_profile().semantics.typed_int64) return ScriptValue::integer(size);
  return ScriptValue(machine->get_engine()->get_real_type(), static_cast<double>(size));
}

struct Subscript {
  ScriptValue const& base;
  ScriptValue const& key;
};

auto subscript(VirtualMachine* vm, Subscript op) -> std::optional<unsigned> {
  auto const& [base, key] = op;
  if (!base.owns_array()) {
    vm->raise_error(L"This variables does not allow to array index operation.\r\n(配列以外にindexを使いました)");
    return {};
  }
  auto const size = base.length_as_array();
  if (vm->get_engine()->dialect_profile().semantics.typed_int64) {
    // ph3sx and zlabel BaseFunction::index narrow as_int() to a Win32 int
    // before resolving negative offsets. Widen again for safe length arithmetic.
    auto i = static_cast<std::int64_t>(static_cast<std::int32_t>(key.as_int()));
    if (i < 0) i += size;
    if (i >= 0 && std::cmp_less(i, size)) return static_cast<unsigned>(i);
  } else {
    auto const i = key.as_real();
    if (!std::isfinite(i) || i != std::trunc(i)) {
      vm->raise_error(L"Array index access does not allow to period.\r\n(小数点以下があります)");
      return {};
    }
    if (i >= 0 && i < size) return static_cast<unsigned>(i);
  }
  vm->raise_error(L"Array index out of bounds.\r\n(配列のサイズを超えています)");
  return {};
}

auto index(VirtualMachine* vm, int, ScriptValue const* args) -> ScriptValue {
  auto const i = subscript(vm, {.base = args[0], .key = args[1]});
  return i ? args[0].index_as_array(*i) : ScriptValue{};
}

auto index_writable(VirtualMachine* vm, int argc, ScriptValue const* args) -> ScriptValue {
  return index(vm, argc, args);
}

auto slice(VirtualMachine* machine, int argc, ScriptValue const* argv) -> ScriptValue {
  ::engine::diag::invariant(argc == 3 || argc == 4);
  auto const type{argv[0].get_type()};
  if (!type || type->get_kind() != TypeData::tk_array) {
    machine->raise_error(L"Array slice requires an array.");
    return {};
  }

  if (machine->get_engine()->dialect_profile().semantics.typed_int64) {
    std::int64_t const size{argv[0].length_as_array()};
    auto const         a{argv[1].as_int()}, b{argv[2].as_int()};
    auto const         step{argc == 4 ? argv[3].as_int() : a <= b ? 1 : -1};
    if (!step || (a < b && step < 0) || (a > b && step > 0)) {
      machine->raise_error(L"Invalid slice step.");
      return {};
    }
    auto result{ScriptValue::from_cell(Value::sequence(type))};
    if (a == b) return result;
    if (a < 0 || b < 0) {
      machine->raise_error(L"Array index out of bounds.");
      return {};
    }
    auto       i{std::ranges::min(a, size)};
    auto const end{std::ranges::min(b, size)};
    while (i != end) {
      result.append(type, argv[0].index_as_array(static_cast<unsigned>(step > 0 ? i : i - 1)));
      if (step > 0 ? step >= end - i : step <= end - i) break;
      i += step;
    }
    return result;
  }
  double index_1 = argv[1].as_real();

  if (!std::isfinite(index_1) || index_1 != std::trunc(index_1)) {
    std::wstring diagnostic;
    diagnostic += L"Array slicing does not allow to period.\r\n";
    diagnostic += L"(開始位置に小数点以下があります)";
    machine->raise_error(diagnostic);
    return ScriptValue();
  }

  double index_2 = argv[2].as_real();

  if (!std::isfinite(index_2) || index_2 != std::trunc(index_2)) {
    std::wstring diagnostic;
    diagnostic += L"Array slicing does not allow to period.\r\n";
    diagnostic += L"(終端位置に小数点以下があります)";
    machine->raise_error(diagnostic);
    return ScriptValue();
  }

  if (index_1 < 0 || index_1 > index_2 || index_2 > argv[0].length_as_array()) {
    std::wstring diagnostic;
    diagnostic += L"Array index out of bounds.\r\n";
    diagnostic += L"(配列のサイズを超えています)";
    machine->raise_error(diagnostic);
    return ScriptValue();
  }

  ScriptValue    result(argv[0].get_type(), std::wstring());
  unsigned const end = static_cast<unsigned>(index_2);
  for (unsigned i = static_cast<unsigned>(index_1); i < end; ++i) {
    result.append(result.get_type(), argv[0].index_as_array(i));
  }

  return result;
}

auto erase(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  ::engine::diag::invariant(argc == 2);

  if (!argv[0].owns_array()) {
    std::wstring diagnostic;
    diagnostic += L"This variables does not allow to array erase operation.\r\n";
    diagnostic += L"(配列以外にeraseを使いました)";
    machine->raise_error(diagnostic);
    return ScriptValue();
  }

  auto const position = subscript(machine, {.base = argv[0], .key = argv[1]});
  if (!position) return {};
  unsigned const length = argv[0].length_as_array();
  auto           result = ScriptValue::from_cell(Value::sequence(argv[0].get_type()));
  auto const     pos    = *position;
  for (unsigned i = 0; i < pos; ++i) { result.append(result.get_type(), argv[0].index_as_array(i)); }
  for (unsigned i = pos + 1; i < length; ++i) { result.append(result.get_type(), argv[0].index_as_array(i)); }
  return result;
}

auto coerce_element(TypeData* target, ScriptValue& item) -> bool {
  if (!item.has_data()) return false;
  if (!target || target == item.get_type()) return true;
  if (target == &real_descriptor && item.is_integer()) {
    item = ScriptValue(target, item.as_real());
    return true;
  }
  if (target == &int_descriptor && item.numeric()) {
    item = ScriptValue::integer(item.as_int());
    return true;
  }
  if (target->get_kind() != TypeData::tk_array || !item.owns_array()) return false;
  if (!target->get_element() || !item.get_type()->get_element() || !item.length_as_array()) return true;
  auto converted = ScriptValue::from_cell(Value::sequence(target));
  for (unsigned i{}; i < item.length_as_array(); ++i) {
    auto element = item.index_as_array(i);
    if (!coerce_element(target->get_element(), element)) return false;
    converted.append(target, element);
  }
  item = std::move(converted);
  return true;
}

// Empty array literals have no element constraint, even when represented by
// a concrete empty descriptor. Use the actual child, not its parent's prototype.
auto coerce_assignment(ScriptValue const& old, ScriptValue& item) -> bool {
  if (!item.has_data()) return false;
  if (old.owns_array() && !old.length_as_array() && item.owns_array()) return true;
  if (old.has_data() && !old.owns_array() && !item.owns_array() && old.get_type() != item.get_type()) {
    if (old.is_integer()) item = ScriptValue::integer(item.as_int());
    else if (old.numeric()) item = ScriptValue(&real_descriptor, item.as_real(true));
    else if (old.get_type() == &char_descriptor)
      item = ScriptValue(
        &char_descriptor,
        item.numeric() ? static_cast<char32_t>(static_cast<char16_t>(truncate_integer(item.number()))) : item.as_char()
      );
    else item = ScriptValue(&bool_descriptor, item.as_boolean());
    return true;
  }
  return coerce_element(old.get_type(), item);
}

auto append(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  ::engine::diag::invariant(argc == 2);

  if (!argv[0].owns_array() || !argv[1].has_data()) {
    machine->raise_error(L"This variables does not allow to array append operation.\r\n(配列以外にappendを使いました)");
    return {};
  }
  auto item = argv[1];
  if (
    argv[0].length_as_array()
    && argv[0].get_type()->get_element() != item.get_type()
    && (!machine->get_engine()->dialect_profile().semantics.typed_int64 || !coerce_element(argv[0].get_type()->get_element(), item))
  ) {
    machine->raise_error(L"variable type mismatch\r\n(型が一致しません)");
    return {};
  }
  ScriptValue result = argv[0];
  result.append(machine->get_engine()->get_array_type(item.get_type()), item);
  return result;
}

auto concatenate(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  ::engine::diag::invariant(argc == 2);

  if (!argv[0].owns_array() || !argv[1].owns_array()) {
    std::wstring diagnostic;
    diagnostic += L"This variables does not allow to array concatenate operation.\r\n";
    diagnostic += L"(配列以外にconcatenateを使いました)";
    machine->raise_error(diagnostic);
    return ScriptValue();
  }

  auto tail = argv[1];
  if (
    argv[0].length_as_array() > 0
    && tail.length_as_array() > 0
    && argv[0].get_type() != tail.get_type()
    && (!machine->get_engine()->dialect_profile().semantics.typed_int64 || !coerce_element(argv[0].get_type(), tail))
  ) {
    std::wstring diagnostic;
    diagnostic += L"variable type mismatch\r\n";
    diagnostic += L"(型が一致しません)";
    machine->raise_error(diagnostic);
    return ScriptValue();
  }

  ScriptValue result = argv[0];
  result.concatenate(tail);
  return result;
}

auto round(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  double r = scalar::round(argv[0].as_real(machine->get_engine()->dialect_profile().semantics.typed_int64));
  return ScriptValue(machine->get_engine()->get_real_type(), r);
}

auto truncate(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  double const r = scalar::truncate(argv[0].as_real(machine->get_engine()->dialect_profile().semantics.typed_int64));
  return ScriptValue(machine->get_engine()->get_real_type(), r);
}

auto ceil(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv) -> ScriptValue {
  return ScriptValue(
    machine->get_engine()->get_real_type(),
    scalar::ceil(argv[0].as_real(machine->get_engine()->dialect_profile().semantics.typed_int64))
  );
}

auto floor(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  return ScriptValue(
    machine->get_engine()->get_real_type(),
    scalar::floor(argv[0].as_real(machine->get_engine()->dialect_profile().semantics.typed_int64))
  );
}

auto absolute(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  double r = scalar::absolute(argv[0].as_real(machine->get_engine()->dialect_profile().semantics.typed_int64));
  return ScriptValue(machine->get_engine()->get_real_type(), r);
}

auto pi(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv) -> ScriptValue {
  return ScriptValue(machine->get_engine()->get_real_type(), std::numbers::pi);
}

auto assert_(VirtualMachine* machine, [[maybe_unused]] int argc, [[maybe_unused]] ScriptValue const* argv)
  -> ScriptValue {
  ::engine::diag::invariant(argc == 2);
  if (!argv[0].as_boolean()) { machine->raise_error(argv[1].as_string()); }
  return ScriptValue();
}

constexpr auto operations = std::to_array<NativeFunction>({
  {"true", true_, 0},
  {"false", false_, 0},
  {"pi", pi, 0},
  {"length", length, 1},
  {"not", not_, 1},
  {"negative", negative, 1},
  {"predecessor", predecessor, 1},
  {"successor", successor, 1},
  {"round", round, 1, Leaf{}},
  {"trunc", truncate, 1, Leaf{}},
  {"truncate", truncate, 1},
  {"ceil", ceil, 1, Leaf{}},
  {"floor", floor, 1, Leaf{}},
  {"absolute", absolute, 1, Leaf{}},
  {"add", add, 2},
  {"subtract", subtract, 2},
  {"multiply", multiply, 2},
  {"divide", divide, 2},
  {"remainder", remainder, 2},
  {"modc", modc, 2, Leaf{}},
  {"power", power, 2, NumericBinding::power},
  {"index_", index, 2},
  {"index!", index_writable, 2},
  {"slice", slice, 3},
  {"erase", erase, 2},
  {"append", append, 2},
  {"concatenate", concatenate, 2},
  {"compare", compare, 2},
  {"assert", assert_, 2}
});
}  // namespace builtin

auto builtins() noexcept -> std::span<NativeFunction const> { return builtin::operations; }

namespace {
using V = ScriptValue;
enum class Arithmetic : std::uint8_t {
  add,
  sub,
  mul,
  div,
  quotient,
  mod,
  power,
  negate,
  left,
  right,
  bit_and,
  bit_or,
  bit_xor,
  invert
};

auto floating(V const& v) -> double { return v.as_real(true); }

template<Arithmetic op>
auto arithmetic(VirtualMachine* vm, int argc, V const* args) -> V {
  using enum Arithmetic;
  auto const& a = args[0];
  auto const& b = args[argc - 1];
  if (op < left && a.owns_array()) {
    // Upstream retains the left array's shape, including an unmatched tail.
    auto       out = V::from_cell(Value::sequence(a.get_type()));
    auto const count =
      b.owns_array() ? std::ranges::min(a.length_as_array(), b.length_as_array()) : a.length_as_array();
    for (unsigned i = 0; i < count; ++i) {
      std::array operands{a.index_as_array(i), b.owns_array() ? b.index_as_array(i) : b};
      auto       item = arithmetic<op>(vm, argc, operands.data());
      if (!item.has_data()) return {};
      out.append(a.get_type(), item);
    }
    for (unsigned i = count; i < a.length_as_array(); ++i) out.append(a.get_type(), a.index_as_array(i));
    return out;
  }
  bool const real = a.numeric() || b.numeric();
  bool const int_div =
    op == div && !real && vm && vm->get_engine()->dialect_profile().semantics.early_ph3sx_int_division;
  if (op < left && (real || (op == div && !int_div))) {
    auto x = floating(a), y = floating(b);
    if constexpr (op == add) return {&real_descriptor, x + y};
    if constexpr (op == sub) return {&real_descriptor, x - y};
    if constexpr (op == mul) return {&real_descriptor, x * y};
    if constexpr (op == div) return {&real_descriptor, x / y};
    if constexpr (op == quotient) return V::integer(truncate_integer(x / y));
    if constexpr (op == negate) return {&real_descriptor, -x};
    if constexpr (op == power) return {&real_descriptor, std::pow(x, y)};
    if constexpr (op == mod) {
      auto r = std::fmod(x, y);
      return {&real_descriptor, r != 0 && (r < 0) != (y < 0) ? r + y : r};
    }
  }
  auto const    x = a.as_int(), y = b.as_int();
  auto const    u = static_cast<std::uint64_t>(x), v = static_cast<std::uint64_t>(y);
  std::uint64_t result{};
  if constexpr (op == add) result = u + v;
  if constexpr (op == sub) result = u - v;
  if constexpr (op == mul) result = u * v;
  if constexpr (op == negate) result = 0 - u;
  if constexpr (op == mod || op == quotient || op == div) {
    if (!y) {
      vm->raise_error(op == mod ? L"Integer modulo by zero" : L"Integer division by zero");
      return {};
    }
    if (y == -1) return V::integer(op == mod ? 0 : std::bit_cast<std::int64_t>(0 - u));
    if constexpr (op == quotient || op == div) return V::integer(x / y);
    auto r = x % y;
    return V::integer(r && (r < 0) != (y < 0) ? r + y : r);
  }
  if constexpr (op == power) {
    return V::integer(truncate_integer(std::pow(static_cast<double>(x), static_cast<double>(y)) + .01));
  }
  if constexpr (op == left) result = u << (v & 63u);
  if constexpr (op == right) {
    auto const sign = 0ULL - (u >> 63u);
    result          = ((u ^ sign) >> (v & 63u)) ^ sign;
  }
  if constexpr (op == bit_and) result = u & v;
  if constexpr (op == bit_or) result = u | v;
  if constexpr (op == bit_xor) result = u ^ v;
  if constexpr (op == invert) result = ~u;
  auto const value = std::bit_cast<std::int64_t>(result);
  if (op >= left && (a.numeric() || a.owns_array() || (op > right && (b.numeric() || b.owns_array()))))
    return {&real_descriptor, static_cast<double>(value)};
  return V::integer(value);
}

template<TypeData::type_kind type>
auto cast(VirtualMachine* vm, int, V const* args) -> V {
  if constexpr (type == TypeData::tk_int) return V::integer(args->as_int());
  if constexpr (type == TypeData::tk_real) return {&real_descriptor, floating(*args)};
  if constexpr (type == TypeData::tk_char) {
    auto ch = args->numeric() ? static_cast<char32_t>(static_cast<char16_t>(truncate_integer(args->number())))
                              : args->as_char();
    return {&char_descriptor, static_cast<char32_t>(ch)};
  }
  if constexpr (type == TypeData::tk_boolean) return {&bool_descriptor, args->as_boolean()};
  return {vm->get_engine()->get_string_type(), args->has_data() ? args->as_string() : std::wstring{L"(NULL)"}};
}

template<TypeData::type_kind kind>
auto convert_array(VirtualMachine* vm, V const& src, unsigned rank) -> V {
  if (!rank) return cast<kind>(vm, 1, &src);
  if (!src.owns_array() || rank > 64) {
    vm->raise_error(L"Expected array");
    return {};
  }
  auto*     engine = vm->get_engine();
  TypeData* type   = kind == TypeData::tk_int     ? &int_descriptor
                   : kind == TypeData::tk_char    ? &char_descriptor
                   : kind == TypeData::tk_boolean ? &bool_descriptor
                   : kind == TypeData::tk_real    ? &real_descriptor
                                                  : engine->get_string_type();
  for (auto i = rank; i; --i) type = engine->get_array_type(type);
  if (src.get_type() == type) return src;
  auto out = V::from_cell(Value::sequence(type));
  for (unsigned i = 0; i < src.length_as_array(); ++i) {
    auto item = convert_array<kind>(vm, src.index_as_array(i), rank - 1);
    if (!item.has_data()) return {};
    out.append(type, item);
  }
  return out;
}

template<TypeData::type_kind kind>
auto array_cast(VirtualMachine* vm, int, V const* args) -> V {
  return convert_array<kind>(vm, args[0], static_cast<unsigned>(args[1].as_int()));
}

auto replace_element(VirtualMachine* vm, int, V const* args) -> V {
  auto       result = args[0];
  auto const index  = builtin::subscript(vm, {.base = result, .key = args[1]});
  if (!index) return {};
  auto next = args[2];
  if (!builtin::coerce_assignment(result.index_as_array(*index), next)) {
    vm->raise_error(L"Invalid nested array assignment");
    return {};
  }
  result.write_index(*index, next);
  return result;
}

auto invalid_call(VirtualMachine* vm) -> V {
  vm->raise_error(L"Invalid built-in argument");
  return {};
}

auto indirect(VirtualMachine* vm, int, V const*) -> V { return invalid_call(vm); }

auto debug_break(VirtualMachine*, int, V const*) -> V { return {}; }

auto sx_kind(TypeData* type, bool recursive = false) -> int {
  if (recursive)
    while (type && type->get_kind() == TypeData::tk_array) type = type->get_element();
  if (!type) return 0;
  switch (type->get_kind()) {
  case TypeData::tk_int    : return 1;
  case TypeData::tk_real   : return 2;
  case TypeData::tk_char   : return 4;
  case TypeData::tk_boolean: return 8;
  case TypeData::tk_array  : return type->get_element() == &char_descriptor ? 64 : 16;
  }
  return 0;
}

auto sx_cast(VirtualMachine* vm, V const& src, std::int64_t code, bool array = false) -> V {
  auto convert = [&]<TypeData::type_kind kind>() {
    if (!array) return cast<kind>(vm, 1, &src);
    if (!src.owns_array()) return invalid_call(vm);
    unsigned rank = 1;
    for (auto* t = src.get_type()->get_element(); t && t->get_kind() == TypeData::tk_array; t = t->get_element())
      if (++rank > 64) return invalid_call(vm);
    return convert_array<kind>(vm, src, rank);
  };
  switch (code) {
  case 1: return convert.operator()<TypeData::tk_int>();
  case 2: return convert.operator()<TypeData::tk_real>();
  case 4: return convert.operator()<TypeData::tk_char>();
  case 8: return convert.operator()<TypeData::tk_boolean>();
  case 64:
    if (!array) return cast<TypeData::tk_array>(vm, 1, &src);
    break;
  default: break;
  }
  return invalid_call(vm);
}

// Both the interpreter and native stores must preserve the established slot type.
auto prepare_assignment(VirtualMachine& vm, V const& dest, V& src) -> bool {
  if (!dest.has_data() || dest.get_type() == src.get_type()) return true;
  if (!src.has_data() || dest.owns_array() != src.owns_array()) return false;
  auto* target = dest.get_type();
  if (dest.owns_array()) {
    auto* from = src.get_type()->get_element();
    auto* to   = target->get_element();
    if (!to) return true;
    while (from && to && from->get_kind() == TypeData::tk_array && to->get_kind() == TypeData::tk_array) {
      from = from->get_element();
      to   = to->get_element();
    }
    if (
      from
      && to
      && from != to
      && !((from == &int_descriptor && to == &real_descriptor) || (from == &real_descriptor && to == &int_descriptor))
    )
      return false;
    if (!src.length_as_array()) {
      src = V::from_cell(Value::sequence(target));
      return true;
    }
    return builtin::coerce_element(target, src);
  }
  src = sx_cast(&vm, src, sx_kind(target));
  return src.has_data();
}

auto convert_element(VirtualMachine* vm, V const& item, TypeData* type, unsigned depth = 64) -> V {
  if (!depth || !item.has_data()) return invalid_call(vm);
  if (!type || item.get_type() == type) return item;
  if (type->get_kind() != TypeData::tk_array)
    return item.owns_array() ? invalid_call(vm) : sx_cast(vm, item, sx_kind(type));
  if (!item.owns_array()) return invalid_call(vm);
  if (!type->get_element()) return item;
  auto out = V::from_cell(Value::sequence(type));
  for (unsigned i{}; i < item.length_as_array(); ++i) {
    auto v = convert_element(vm, item.index_as_array(i), type->get_element(), depth - 1);
    if (!v.has_data()) return {};
    out.append(type, v);
  }
  return out;
}

enum class Collection : std::uint8_t {
  generate,
  range,
  resize,
  reverse,
  sort,
  contains,
  matches,
  indexof,
  all,
  any,
  insert,
  replace,
  remove,
  append,
  join,
  erase
};

auto collection(Collection op, VirtualMachine* vm, int argc, V const* a) -> V {
  using enum Collection;
  constexpr std::int64_t max_count{1ULL << 22u};
  auto*                  engine = vm->get_engine();
  if (op == range) {
    auto i    = argc == 1 ? 0LL : a[0].as_int();
    auto stop = a[argc == 1 ? 0 : 1].as_int();
    auto step = argc == 3 ? a[2].as_int() : stop < i ? -1LL : 1LL;
    if (!step || (stop > i && step < 0) || (stop < i && step > 0)) return invalid_call(vm);
    auto* type = engine->get_array_type(&int_descriptor);
    auto  out  = V::from_cell(Value::sequence(type));
    for (unsigned n{}; step > 0 ? i < stop : i > stop; ++n) {
      if (n >= max_count) return invalid_call(vm);
      out.append(type, V::integer(i));
      if (__builtin_add_overflow(i, step, &i)) break;
    }
    return out;
  }
  if (op != generate && !a->owns_array()) return invalid_call(vm);
  auto* type    = op == generate ? engine->get_array_type(a[1].get_type()) : a->get_type();
  auto  count   = op == generate ? 0u : a->length_as_array();
  auto  compare = [&](V const& x, V const& y) -> std::optional<std::int64_t> {
    std::array pair{x, y};
    auto       result = builtin::compare(vm, 2, pair.data());
    if (!result.has_data() || vm->get_error()) return {};
    return result.as_int();
  };
  if (op == all || op == any) {
    for (unsigned i{}; i < count; ++i)
      if (a->index_as_array(i).as_boolean() == (op == any)) return {&bool_descriptor, op == any};
    return {&bool_descriptor, op == all};
  }
  if (op == contains || op == matches || op == indexof) {
    auto         target = argc == 3 ? a[2].as_int() : 0;
    auto         nth    = target < 0 ? -(target + 1) : target;
    std::int64_t hits{};
    for (unsigned i{}; i < count; ++i) {
      unsigned   j     = target < 0 ? count - 1 - i : i;
      auto const order = compare(a->index_as_array(j), a[1]);
      if (!order) return {};
      if (*order) continue;
      if (op == contains) return {&bool_descriptor, true};
      if (hits++ == nth && op == indexof) return V::integer(j);
    }
    if (op == contains) return {&bool_descriptor, false};
    return V::integer(op == matches ? hits : -1);
  }
  std::vector<V> items;
  items.reserve(count);
  for (unsigned i{}; i < count; ++i) items.push_back(a->index_as_array(i));
  auto element = [&](V const& v) {
    if (!count) type = engine->get_array_type(v.get_type());
    return convert_element(vm, v, type->get_element());
  };
  if (op == resize || op == generate) {
    auto n = std::ranges::max(std::int64_t{0}, a[op == generate ? 0 : 1].as_int());
    if (n > max_count) return invalid_call(vm);
    V fill;
    if (n > count) {
      if (op == generate) fill = a[1];
      else if (argc == 3) fill = element(a[2]);
      else if (auto* inner = type->get_element()) {
        fill = inner->get_kind() == TypeData::tk_array ? V::from_cell(Value::sequence(inner))
                                                       : sx_cast(vm, V::integer(0), sx_kind(inner));
      } else return invalid_call(vm);
    }
    items.resize(static_cast<std::size_t>(n), fill);
  } else if (op == append) {
    items.push_back(element(a[1]));
  } else if (op == join) {
    if (!a[1].owns_array()) return invalid_call(vm);
    if (!count) return a[1];
    for (unsigned i{}; i < a[1].length_as_array(); ++i) items.push_back(element(a[1].index_as_array(i)));
  } else if (op == erase) {
    auto i = a[1].as_int();
    if (i < 0) i += count;
    if (i < 0 || i >= count) return invalid_call(vm);
    items.erase(items.begin() + static_cast<std::ptrdiff_t>(i));
  } else if (op == insert) {
    auto i = a[1].as_int();
    if (i < 0) i += count;
    if (i < 0 || i > count) return invalid_call(vm);
    items.insert(items.begin() + static_cast<std::ptrdiff_t>(i), element(a[2]));
  } else if (op == replace) {
    auto to = element(a[2]);
    if (vm->get_error()) return {};
    for (auto& v: items) {
      auto const order = compare(v, a[1]);
      if (!order) return {};
      if (!*order) v = to;
    }
  } else if (op == remove) {
    std::size_t kept{};
    for (auto& v: items) {
      bool drop{};
      for (int j = 1; j < argc && !drop; ++j) {
        auto const order = compare(v, a[j]);
        if (!order) return {};
        drop = !*order;
      }
      if (!drop) {
        if (&items[kept] != &v) items[kept] = std::move(v);
        ++kept;
      }
    }
    items.resize(kept);
  } else if (op == reverse) std::ranges::reverse(items);
  else {
    // Match upstream selection order, including ties and unordered float values.
    bool descending = argc == 2 && a[1].as_boolean();
    for (unsigned i{}; i < count; ++i) {
      auto pos = i;
      for (auto j = i + 1; j < count; ++j) {
        auto const order = compare(items[pos], items[j]);
        if (!order) return {};
        if (*order == (descending ? -1 : 1)) pos = j;
      }
      std::swap(items[pos], items[i]);
    }
  }
  auto out = V::from_cell(Value::sequence(type));
  for (auto const& v: items) {
    if (!v.has_data()) return invalid_call(vm);
    out.append(type, v);
  }
  return out;
}

template<Collection op>
auto array_op(VirtualMachine* vm, int count, V const* args) -> V {
  return collection(op, vm, count, args);
}

auto c_mod(VirtualMachine* vm, int, V const* a) -> V {
  if (a[0].numeric() || a[1].numeric()) return {&real_descriptor, std::fmod(floating(a[0]), floating(a[1]))};
  auto x = a[0].as_int(), y = a[1].as_int();
  if (!y) return invalid_call(vm);
  return V::integer(y == -1 ? 0 : x % y);
}

constexpr auto variable(NativeFunction f) -> NativeFunction {
  f.variadic = true;
  return f;
}

auto typed_length(VirtualMachine* vm, int argc, V const* args) -> V { return builtin::length(vm, argc, args); }
}  // namespace

auto zlabel_builtins() noexcept -> std::span<NativeFunction const> {
  static constexpr auto functions = std::to_array<NativeFunction>({
    {"round_base",
     []([[maybe_unused]] VirtualMachine* vm, int, V const* a) {
    return V{&real_descriptor, std::floor(a->as_real() / a[1].as_real() + 0.5) * a[1].as_real()};
  }, 2},
    {"ceil_base",
     []([[maybe_unused]] VirtualMachine* vm, int, V const* a) {
    return V{&real_descriptor, std::ceil(a->as_real() / a[1].as_real()) * a[1].as_real()};
  }, 2},
    {"floor_base",
     []([[maybe_unused]] VirtualMachine* vm, int, V const* a) {
    return V{&real_descriptor, std::floor(a->as_real() / a[1].as_real()) * a[1].as_real()};
  }, 2},
    {"apo",
     []([[maybe_unused]] VirtualMachine* vm, int, V const* a) {
    return V{&real_descriptor, a->as_real() > 2 ? std::cos(std::numbers::pi / a->as_real()) : 0.};
  }, 1},
    {"generate", array_op<Collection::generate>, 2},
    {"reverse", array_op<Collection::reverse>, 1},
    {"sort", array_op<Collection::sort>, 1},
    {"sort", array_op<Collection::sort>, 2},
    {"range", array_op<Collection::range>, 1},
    {"range", array_op<Collection::range>, 2},
    {"range", array_op<Collection::range>, 3},
    {"indexof", array_op<Collection::indexof>, 2},
    {"indexof", array_op<Collection::indexof>, 3},
    {"matches", array_op<Collection::matches>, 2},
    {"all", array_op<Collection::all>, 1},
    {"any", array_op<Collection::any>, 1},
  });
  return functions;
}

auto typed_builtins() noexcept -> std::span<NativeFunction const> {
  using enum Arithmetic;
  static constexpr auto functions = std::to_array<NativeFunction>({
    {"abs",
     [](VirtualMachine* machine, int argc, V const* a) {
    if (!a->is_integer()) return builtin::absolute(machine, argc, a);
    auto const n{a->as_int()};
    return V::integer(n < 0 ? std::bit_cast<std::int64_t>(0ull - static_cast<std::uint64_t>(n)) : n);
  }, 1},
    // Range syntax calls the three-operand operator without overload resolution.
    {"$slice", builtin::slice, 3},
    {"slice", builtin::slice, 4},
    {"$unique",
     [](VirtualMachine*, int, V const* a) {
    auto copy = *a;
    copy.unique();
    return copy;
  }, 1},
    {"negative", arithmetic<Arithmetic::negate>, 1},
    {"add", arithmetic<Arithmetic::add>, 2},
    {"subtract", arithmetic<Arithmetic::sub>, 2},
    {"multiply", arithmetic<Arithmetic::mul>, 2},
    {"divide", arithmetic<Arithmetic::div>, 2},
    {"remainder", arithmetic<Arithmetic::mod>, 2},
    {"modc", c_mod, 2},
    {"power", arithmetic<Arithmetic::power>, 2},
    variable({"invoke", indirect, 1}
    ),
    {"as_x", []([[maybe_unused]] VirtualMachine* vm, int, V const* a) { return sx_cast(vm, *a, a[1].as_int()); }, 2},
    {"as_int_array", []([[maybe_unused]] VirtualMachine* vm, int, V const* a) { return sx_cast(vm, *a, 1, true); }, 1},
    {"as_float_array",
     []([[maybe_unused]] VirtualMachine* vm, int, V const* a) { return sx_cast(vm, *a, 2, true); },
     1},
    {"as_bool_array", []([[maybe_unused]] VirtualMachine* vm, int, V const* a) { return sx_cast(vm, *a, 8, true); }, 1},
    {"as_char_array", []([[maybe_unused]] VirtualMachine* vm, int, V const* a) { return sx_cast(vm, *a, 4, true); }, 1},
    {"as_x_array",
     []([[maybe_unused]] VirtualMachine* vm, int, V const* a) { return sx_cast(vm, *a, a[1].as_int(), true); },
     2},
    {"resize", array_op<Collection::resize>, 2},
    {"resize", array_op<Collection::resize>, 3},
    {"contains", array_op<Collection::contains>, 2},
    {"replace", array_op<Collection::replace>, 3},
    variable({"remove", array_op<Collection::remove>, 2}
    ),
    {"insert", array_op<Collection::insert>, 3},
    {"append", array_op<Collection::append>, 2},
    {"erase", array_op<Collection::erase>, 2},
    {"concatenate", array_op<Collection::join>, 2},
    {"compare", builtin::compare, 2},
    {"bit_not", arithmetic<Arithmetic::invert>, 1},
    {"bit_and", arithmetic<Arithmetic::bit_and>, 2},
    {"bit_or", arithmetic<Arithmetic::bit_or>, 2},
    {"bit_xor", arithmetic<Arithmetic::bit_xor>, 2},
    {"bit_left", arithmetic<Arithmetic::left>, 2},
    {"bit_right", arithmetic<Arithmetic::right>, 2},
    {"typeof",
     []([[maybe_unused]] VirtualMachine* vm, int, V const* a) { return V::integer(sx_kind(a->get_type())); },
     1},
    {"ftypeof",
     []([[maybe_unused]] VirtualMachine* vm, int, V const* a) { return V::integer(sx_kind(a->get_type(), true)); },
     1},
    {"__DEBUG_BREAK", debug_break, 0},
    {"$add", arithmetic<add>, 2},
    {"$subtract", arithmetic<sub>, 2},
    {"$multiply", arithmetic<mul>, 2},
    {"$divide", arithmetic<div>, 2},
    {"$quotient", arithmetic<quotient>, 2},
    {"$remainder", arithmetic<mod>, 2},
    {"$power", arithmetic<power>, 2},
    {"$negative", arithmetic<negate>, 1},
    {"$left", arithmetic<left>, 2},
    {"$right", arithmetic<right>, 2},
    {"$and", arithmetic<bit_and>, 2},
    {"$or", arithmetic<bit_or>, 2},
    {"$xor", arithmetic<bit_xor>, 2},
    {"$invert", arithmetic<invert>, 1},
    {"$array_as_int", array_cast<TypeData::tk_int>, 2},
    {"$array_as_float", array_cast<TypeData::tk_real>, 2},
    {"$array_as_bool", array_cast<TypeData::tk_boolean>, 2},
    {"$array_as_char", array_cast<TypeData::tk_char>, 2},
    {"$array_as_string", array_cast<TypeData::tk_array>, 2},
    {"as_int", cast<TypeData::tk_int>, 1},
    {"as_float", cast<TypeData::tk_real>, 1},
    {"as_real", cast<TypeData::tk_real>, 1},
    {"as_bool", cast<TypeData::tk_boolean>, 1},
    {"as_char", cast<TypeData::tk_char>, 1},
    {"as_string", cast<TypeData::tk_array>, 1},
    {"$length", typed_length, 1},
    {"$replace", replace_element, 3}
  });
  return functions;
}

TypeRegistry::TypeRegistry() {
  real_type    = &real_descriptor;
  char_type    = &char_descriptor;
  boolean_type = &bool_descriptor;
  auto array   = [&](TypeData* element) { return &types.emplace_back(TypeData::tk_array, element); };
  string_type  = array(char_type);
  reals_       = array(real_type);
  booleans_    = array(boolean_type);
  strings_     = array(string_type);
}

auto TypeRegistry::get_array_type(TypeData* element) -> TypeData* {
  if (element == real_type) return reals_;
  if (element == char_type) return string_type;
  if (element == boolean_type) return booleans_;
  if (element == string_type) return strings_;
  std::lock_guard guard(types_lock_);
  auto [slot, added] = arrays_.try_emplace(element);
  if (added) slot->second = &types.emplace_back(TypeData::tk_array, element);
  return slot->second;
}

// The parser retains Woo's name and scope rules. No parser or callback pointer
// crosses the boundary to the flat program.
auto CompiledScript::lower() -> void {
  std::uint32_t id   = 0;
  std::size_t   size = 0;
  for (auto& b: blocks) {
    b.id  = id++;
    size += static_cast<unsigned>(b.codes.size());
  }
  program.code.reserve(size);
  program.blocks.reserve(blocks.size());
  for (auto& b: blocks) {
    Region r;
    r.begin  = static_cast<unsigned>(program.code.size());
    r.length = static_cast<unsigned>(b.codes.size());
    r.level  = b.level;
    if (b.lexical_parent) r.lexical_parent = b.lexical_parent->id;
    r.arguments   = static_cast<std::uint32_t>(b.arguments);
    r.name        = b.name;
    r.kind        = b.func ? (b.external_binding ? Routine::binding : Routine::builtin) : static_cast<Routine>(b.kind);
    r.leaf        = b.leaf;
    r.variadic    = b.variadic;
    r.effects     = b.effects;
    r.return_kind = dialect_.semantics.typed_int64 && b.func == builtin::compare ? Kind::integer : b.return_kind;
    r.direct_numeric  = b.direct != nullptr && b.return_kind != Kind::integer;
    r.scalar_overload = b.scalar_overload;
    r.event           = events.contains(b.name) && events.at(b.name) == &b;
    program.blocks.push_back(std::move(r));
    for (unsigned i = 0; i < static_cast<unsigned>(b.codes.size()); ++i) {
      auto const& c = b.codes[i];
      Instruction x{};
      x.command = c.command;
      x.line    = c.line;
      switch (c.command) {
      case pc_call:
      case pc_call_and_push_result:
        if (
          c.command == pc_call_and_push_result
          && !c.arg
          && (c.sub->literal || c.sub->func == builtin::true_ || c.sub->func == builtin::false_)
        ) {
          x.command = pc_push_value;
          x.operand = static_cast<unsigned>(program.literals.size());
          if (c.sub->literal && dialect_.semantics.typed_int64) {
            auto& literal   = program.literals.emplace_back();
            literal.kind    = Kind::integer;
            literal.integer = c.sub->number;
          } else if (c.sub->literal) program.literals.push_back({Kind::real, static_cast<double>(c.sub->number), {}});
          else program.literals.push_back({Kind::boolean, c.sub->func == builtin::true_ ? 1. : 0., {}});
          ++program.folded;
        } else {
          x.operand = c.sub->id;
          x.arg     = c.arg;
        }
        break;
      case pc_push_variable         :
      case pc_push_variable_writable:
      case pc_assign                :
      case pc_assign_writable:
        x.operand = static_cast<std::uint32_t>(c.operand);
        x.arg     = c.arg;
        break;
      case pc_loop_back : x.operand = static_cast<std::uint32_t>(c.operand); break;
      case pc_push_value: {
        Literal v;
        v.form = Literal::Form::scalar;
        switch (c.data.get_type()->get_kind()) {
        case TypeData::tk_int:
          v.kind    = Kind::integer;
          v.integer = c.data.as_int();
          break;
        case TypeData::tk_real:
          v.kind   = Kind::real;
          v.number = c.data.number();
          break;
        case TypeData::tk_char:
          v.kind   = Kind::character;
          v.number = c.data.as_char();
          break;
        case TypeData::tk_boolean:
          v.kind   = Kind::boolean;
          v.number = c.data.as_boolean();
          break;
        case TypeData::tk_array:
          v.kind = Kind::array;
          v.form = c.data.get_type()->get_element() ? Literal::Form::string : Literal::Form::null_array;
          if (v.form == Literal::Form::string) v.text = c.data.as_string();
          break;
        }
        x.operand = static_cast<unsigned>(program.literals.size());
        program.literals.push_back(std::move(v));
        break;
      }
      default: break;
      }
      program.code.push_back(x);
    }
    codes_t{}.swap(b.codes);
  }
  if (auto status = analyze(program, false, dialect_.semantics.early_ph3sx_int_division); !status) {
    error_         = true;
    error_line_    = status.error().line;
    error_message_ = to_wide(std::string(status.error().message));
  }
}

// Install guarded arithmetic instructions after cache validation. The original
// sequence remains executable for dynamic types, bounds errors and CoW aliases.
static auto specialize(std::span<Instruction> body, Program const& program) -> void {
  using enum Op;
  using enum Primitive;
  auto same   = [](auto const& a, auto const& b) { return a.operand == b.operand && a.arg == b.arg; };
  auto binary = [](auto const& op) {
    return op.command == pc_call_and_push_result && op.primitive >= add && op.primitive <= div && op.arg == 2;
  };
  for (std::size_t i = 0; i < body.size(); ++i) {
    auto* p = body.data() + i;
    auto  n = body.size() - i;
    // Thread the yield continuation through a plain back edge. Keep the
    // original instruction and line so jumps into a yield run stay valid.
    if (p->command == pc_yield) {
      p->operand = n >= 2 && p[1].command == pc_loop_back ? p[1].operand : static_cast<unsigned>(i + 1);
    }
    if (p->command == pc_loop_count) p->arg = n >= 2 && p[1].command == pc_yield;
    if (p->command == pc_push_variable || p->command == pc_push_value) {
      p->numeric = n >= 3
                && (p[1].command == pc_push_value || p[1].command == pc_push_variable)
                && p[2].command == pc_call_and_push_result
                && p[2].arg == 2
                && p[2].primitive >= add
                && p[2].primitive <= compare;
    }
    if (p->command == pc_push_value) {
      p->primitive = none;
      if (n >= 2 && binary(p[1]) && program.literals[p->operand].kind == Kind::real) p->primitive = p[1].primitive;
    } else if (p->command == pc_push_variable) {
      p->primitive = none;
      if (
        n >= 3
        && p[1].command == pc_call_and_push_result
        && (p[1].primitive == successor || p[1].primitive == predecessor)
        && p[2].command == pc_assign
        && same(*p, p[2])
      )
        p->primitive = p[1].primitive;
      else if (
        n >= 4
        && (p[1].command == pc_push_value || p[1].command == pc_push_variable)
        && binary(p[2])
        && p[3].command == pc_assign
        && same(*p, p[3])
      )
        p->primitive = p[2].primitive;
    } else if (
      p->command == pc_push_variable_writable
      && n >= 9
      && p[1].command == pc_push_value
      && p[2].command == pc_check_index
      && p[3].command == pc_push_variable
      && same(*p, p[3])
      && p[4].command == pc_push_value
      && p[5].command == pc_call_and_push_result
      && p[5].primitive == index
      && p[6].command == pc_push_value
      && binary(p[7])
      && p[8].command == pc_assign_writable
      && same(*p, p[8])
    )
      p->primitive = p[7].primitive;
  }
}

// Values 0 and 1 belong to the portable type lattice. Higher numbers
// are process-local call-site annotations added only after IR serialization.
static constexpr unsigned inline_wait = 2, first_leaf = 3;
static constexpr unsigned logical_not = expression_head - 1;
static_assert(first_leaf + static_cast<unsigned>(NumericBinding::vertex) < logical_not);

static auto numeric_binary(Primitive op, double x, double y) -> double {
  using enum Primitive;
  switch (op) {
  case add: return x + y;
  case sub: return x - y;
  case mul: return x * y;
  default : return x / y;
  }
}

struct RegionCall {
  void*                         owner;
  VmObserver const*             profile;
  ObjectLeafFn                  object_leaf;
  int*                          line;
  VirtualMachine*               machine;
  CompiledScript::Block* const* targets;
  ::engine::world::SlotGuard    guard{};

  auto leaf_id(unsigned id) const noexcept -> unsigned {
    auto const& ids{machine->get_engine()->leaf_ids};
    return id < ids.size() ? ids[id] : 0u;
  }
};

namespace {
template<NumericBinding id>
auto direct_leaf(Batch* packet, unsigned tag, double const* args, int line) noexcept -> double {
  auto& site = *static_cast<RegionCall*>(packet->context);
  if constexpr (id <= NumericBinding::atan2) {
    constexpr bool binary = id == NumericBinding::min
                         || id == NumericBinding::max
                         || id == NumericBinding::atan2
                         || id == NumericBinding::power;
    return evaluate_numeric(id, args[0], binary ? args[1] : 0.);
  } else {
    *site.line  = line;
    auto result = site.object_leaf(id, site.owner, args, &site.guard, tag);
    if (site.guard.rejected()) [[unlikely]] {
      packet->reject_slot(tag);
      return 0.;
    }
    packet->failed = site.machine->get_error() || site.machine->get_stopped();
    return result;
  }
}

auto region_leaf(Batch* packet, unsigned ordinal, double const* args, int line) noexcept -> double {
  auto&      site     = *static_cast<RegionCall*>(packet->context);
  auto const id       = static_cast<NumericBinding>(ordinal & 255u);
  auto*      profile  = site.profile;
  *site.line          = line;
  auto const previous = profile && profile->begin_binding ? profile->begin_binding(profile->context) : std::uint8_t{};
  bool const binary   = id == NumericBinding::min
                     || id == NumericBinding::max
                     || id == NumericBinding::atan2
                     || id == NumericBinding::power;
  auto const result   = id <= NumericBinding::atan2 ? evaluate_numeric(id, args[0], binary ? args[1] : 0.)
                                                    : site.object_leaf(id, site.owner, args, &site.guard, ordinal);
  packet->failed      = site.machine->get_error() || site.machine->get_stopped();
  if (profile) {
    if (profile->end_binding)
      profile->end_binding(profile->context, site.guard.rejected() ? 0u : site.leaf_id(ordinal & 255u), previous);
  }
  if (site.guard.rejected()) [[unlikely]]
    packet->reject_slot(ordinal);
  return result;
}
}  // namespace

struct NativeCalls {
  using Cell = Value;

  // Start real C++ object lifetimes for the callback. The source VM slots
  // and constant pool retain ownership throughout the non-reentrant call.
  struct Arguments {
    std::array<ScriptValue, max_generic_args> storage{};
    ScriptValue*                              slots;
    unsigned                                  size;

    Arguments(void const* raw, unsigned count) noexcept: slots(count ? storage.data() : nullptr), size(count) {
      auto const* words = static_cast<std::uint64_t const*>(raw);
      for (unsigned i = 0; i < size; ++i) slots[i].cell_ = Cell::from_raw(words[i]);
    }

    ~Arguments() {
      for (unsigned i = 0; i < size; ++i) { slots[i].cell_.into_raw(); }
    }
  };

  // Both Win64 bridges use the same call PC, profiling boundary and failure protocol.
  template<class Result, class Invoke>
  [[gnu::always_inline]] static inline auto
  // Native ABI fixes the argument order.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  invoke(Batch* batch, std::uint32_t meta, std::uint32_t pc, Invoke call) noexcept -> Result {
    auto& site       = *static_cast<RegionCall*>(batch->context);
    auto& vm         = *site.machine;
    auto* target     = site.targets[meta & LeafMeta::target_mask];
    auto* profile    = target->external_binding ? site.profile : nullptr;
    batch->active_pc = pc;
    vm.error_line    = vm.engine->program.code[pc].line;
    vm.native_pc_    = pc + 1;
    Result     result{};
    auto const previous = profile && profile->begin_binding ? profile->begin_binding(profile->context) : std::uint8_t{};
    if (target->effects.barrier()) site.guard.reset();
    result = call(site, *target);
    if (profile) [[unlikely]] {
      if (profile->end_binding) profile->end_binding(profile->context, target->binding_id, previous);
    }
    vm.native_pc_ = ~0u;
    if (!vm.get_stopped()) vm.resuming = false;
    batch->failed = vm.get_error() || vm.get_stopped();
    return result;
  }

  // Keep the argument buffer out of advance's frame, including under LTO.
  [[gnu::noinline]] static auto
  unbox(DirectNumericFn fn, void* owner, ScriptValue const* argv, unsigned count, double& result) -> bool {
    std::array<double, max_direct_args> args{};
    for (unsigned i = 0; i < count; ++i) {
      if (!argv[i].numeric()) return false;
      args[i] = argv[i].number();
    }
    result = fn(owner, args.data());
    return true;
  }

  static auto direct_leaf(Batch* batch, std::uint32_t meta, double const* args, std::uint32_t pc) noexcept -> double {
    return invoke<double>(batch, meta, pc, [args](RegionCall& site, auto& target) {
      if (site.machine->events_) {
        if (target.event_op == EventOp::type) return static_cast<double>(site.machine->events_->type);
        if (target.event_op == EventOp::count) return static_cast<double>(site.machine->events_->args.size());
      }
      return target.direct(target.direct_vm ? site.machine : site.owner, args);
    });
  }

  static auto leaf(Batch* batch, std::uint32_t meta, void const* raw, std::uint32_t pc) noexcept -> std::uint64_t {
    bool const arithmetic = (meta & LeafMeta::arithmetic_bit) != 0;
    auto const argc       = LeafMeta::arguments(meta);
    if (argc > (arithmetic ? max_arithmetic_args : max_generic_args)) {
      batch->failed = true;
      return Cell::empty_tag;
    }
    Arguments args(raw, argc);
    if (arithmetic) {
      for (unsigned i{}; i < argc; ++i) {
        auto const& v = args.slots[i];
        if (!v.numeric() && (!v.is_integer() || v.cell().boxed_integer())) return Cell::empty_tag;
      }
    }
    auto result = invoke<ScriptValue>(batch, meta, pc, [&](RegionCall& site, auto& target) {
      if (site.machine->events_ && target.event_op != EventOp::none && target.event_op != EventOp::notify)
        return site.machine->event_value(target.event_op, args.slots);
      if (target.literal) return ScriptValue(&real_descriptor, static_cast<double>(target.number));
      return target.func(site.machine, static_cast<int>(argc), args.slots);
    });
    if (arithmetic && result.cell().boxed_integer()) return Cell::empty_tag;
    if (batch->failed || (meta & LeafMeta::discard_bit)) return 0;
    return result.cell_.into_raw();
  }

  // Native ABI fixes the argument order.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  static auto assign(Batch* batch, void* slot, std::uint64_t bits, std::uint32_t flags) noexcept -> bool {
    auto&      site  = *static_cast<RegionCall*>(batch->context);
    auto&      vm    = *site.machine;
    auto&      dst   = *static_cast<ScriptValue*>(slot);
    auto const pc    = flags & 0x7fffffffu;
    batch->active_pc = pc;
    ScriptValue src(Cell::from_raw(bits));
    if (!(flags >> 31u)) {
      // Retain once for the destination before releasing a possibly aliased slot.
      auto retained = src;
      src.cell_.into_raw();
      src = std::move(retained);
    }
    if (
      vm.engine->dialect_profile().semantics.typed_int64
        ? !prepare_assignment(vm, dst, src)
        : dst.has_data()
            && dst.get_type() != src.get_type()
            && !(dst.owns_array() && src.owns_array() && (dst.length_as_array() || src.length_as_array()))
    ) {
      vm.error_line = vm.engine->program.code[pc].line;
      vm.raise_error(L"A variable was changing it's value type.\r\n(代入によって型が変えられようとしました)");
      batch->failed = true;
      return false;
    }
    for (auto& op: vm.writes_)
      if (&op.owner->variables.at[op.slot] == &dst) op.rebound = true;
    dst = std::move(src);
    return true;
  }

  static auto update(ScriptValue& var, auto c, auto const& constants) noexcept -> bool {
    if (!var.numbers()) return false;
    auto const& dst = constants[c[1].operand];
    auto const& src = constants[c[4].operand];
    auto const& rhs = constants[c[6].operand];
    if (!dst.numeric() || !src.numeric() || !rhs.numeric()) return false;
    auto const a = dst.number(), b = src.number();
    auto const n = var.length_as_array();
    if (!(a >= 0 && a < n && b >= 0 && b < n && static_cast<unsigned>(a) == a && static_cast<unsigned>(b) == b))
      return false;
    auto const x = var.index_as_array(static_cast<unsigned>(b)).number();
    var.write_index(
      static_cast<unsigned>(a), ScriptValue(&real_descriptor, numeric_binary(c->primitive, x, rhs.number()))
    );
    return true;
  }

  static auto update_array(Batch* batch, void* slot, unsigned pc) noexcept -> bool {
    auto* engine = static_cast<RegionCall*>(batch->context)->machine->get_engine();
    auto& var    = *static_cast<ScriptValue*>(slot);
    return var.cell_.writable() && update(var, engine->program.code.data() + pc, engine->constants);
  }

  // Native ABI fixes the argument order.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  static auto index(std::uint64_t bits, double n, std::uint64_t* out) noexcept -> bool {
    auto base = Cell::from_raw(bits);
    bool ok   = base.is_array() && n >= 0 && n < static_cast<double>(base.size()) && n == std::trunc(n);
    if (ok) {
      auto item = base.at(static_cast<unsigned>(n));
      ok        = item.is_real() || item.kind() == Kind::boolean || item.kind() == Kind::character;
      if (ok) *out = item.into_raw();
    }
    base.into_raw();
    return ok;
  }

  // Native ABI fixes the argument order.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  static auto boolean(std::uint64_t bits, std::uint32_t owned) noexcept -> std::uint32_t {
    ScriptValue v(Cell::from_raw(bits));
    auto const  result = v.as_boolean();
    if (!owned) v.cell_.into_raw();
    return result;
  }
};

auto CompiledScript::link(bool cached) -> void {
  if (cached) {
    auto known = restored.size();
    for (std::size_t i = known; i < program.blocks.size(); ++i) {
      auto const& r = program.blocks[i];
      auto*       b = new_block(static_cast<int>(r.level), static_cast<BlockKind>(r.kind));
      b->arguments  = static_cast<int>(r.arguments);
      if (r.event) events[r.name] = b;
    }
  }
  targets.reserve(program.blocks.size());
  auto bind = [&](auto& b) {
    b.id = static_cast<unsigned>(targets.size());
    targets.push_back(&b);
    auto& r = program.blocks[b.id];
    // Cached bindings omit the diagnostic name. The portable IR retains it.
    if (b.external_binding) {
      b.woo_broadcast = r.name == "NotifyEventAll";
      if (r.name == "GetEventType" && !b.arguments) b.event_op = EventOp::type;
      if (r.name == "GetEventArgument" && b.arguments == 1) b.event_op = EventOp::argument;
      if (r.name == "GetEventArgumentCount" && !b.arguments) b.event_op = EventOp::count;
      if (r.name == "SetScriptResult" && b.arguments == 1) b.event_op = EventOp::result;
      if (r.name == "NotifyEvent" || r.name == "NotifyEventOwn") b.event_op = EventOp::notify;
    }
    if (cached && r.lexical_parent) b.lexical_parent = targets[r.lexical_parent];
    if (cached && r.kind == Routine::binding) {
      r.variadic        = b.variadic;
      r.leaf            = b.leaf;
      r.effects         = b.effects;
      r.return_kind     = b.return_kind;
      r.direct_numeric  = b.direct != nullptr && b.return_kind != Kind::integer;
      r.scalar_overload = b.scalar_overload;
    }
    if (!cached) specialize(std::span(program.code).subspan(r.begin, r.length), program);
    b.body        = std::span(program.code).subspan(r.begin, r.length);
    b.local_slots = r.local_slots;
    b.borrowed    = !r.may_yield && !r.escapes;
    b.fast        = r.kind == Routine::task ? r.synchronous() : b.borrowed;
    b.scalar_task = b.fast && r.kind == Routine::task && scalar_update(b.body, b.level);
  };
  if (cached) std::ranges::for_each(restored, bind);
  else std::ranges::for_each(blocks, bind);
  constants.reserve(program.literals.size());
  for (auto const& l: program.literals) {
    switch (l.kind) {
    case Kind::integer  : constants.push_back(ScriptValue::integer(l.integer)); break;
    case Kind::real     : constants.emplace_back(get_real_type(), l.number); break;
    case Kind::character: constants.emplace_back(get_char_type(), static_cast<char32_t>(l.number)); break;
    case Kind::boolean  : constants.emplace_back(get_boolean_type(), l.number != 0); break;
    case Kind::array    : {
      using enum Literal::Form;
      if (l.form == string) constants.emplace_back(get_string_type(), l.text);
      else if (l.form == null_array)
        constants.push_back(ScriptValue::from_cell(Value::sequence(get_array_type(nullptr))));
      else if (l.form == integer_array) {
        auto* type  = get_array_type(get_int_type());
        auto  items = ScriptValue::from_cell(Value::sequence(type));
        for (auto x: l.integers) items.append(type, ScriptValue::integer(x));
        constants.push_back(std::move(items));
      } else if (l.form == real_array)
        constants.push_back(ScriptValue::numbers(get_array_type(get_real_type()), l.numbers));
      else {
        auto*       element = l.form == bool_array ? get_boolean_type() : get_char_type();
        auto*       array   = get_array_type(element);
        ScriptValue items;
        for (double x: l.numbers)
          items.append(
            array, l.form == bool_array ? ScriptValue(element, x != 0.) : ScriptValue(element, static_cast<char32_t>(x))
          );
        constants.push_back(std::move(items));
      }
      break;
    }
    default: break;
    }
  }
  auto const& observer = hooks_.observer();
  route_events();
  if (observer.profiling() && observer.record_compile_stats) (*observer.record_compile_stats)(program, cached);
}

// Rebuild only from linked code, including on a cache hit. Targets in the
// switch table point to the selector pop, which direct dispatch must skip.
auto CompiledScript::route_events() -> void {
  using enum Op;
  auto const listener = events.find("Event");
  if (listener == events.end()) return;
  router_.dynamic_fallback = true;
  auto body                = listener->second->body;
  if (
    dialect_.syntax.case_fallthrough
    || body.size() < 3
    || body[0].command != pc_call_and_push_result
    || body[0].arg
    || targets[body[0].operand]->event_op != EventOp::type
    || body[1].command != pc_dup
    || !body[1].arg
  )
    return;
  auto const& sw = program.switches[body[1].arg - 1];
  if (body[sw.default_pc].command != pc_pop) return;

  // Each explicit arm must exit at the end of the event. A partial switch
  // (dynamic label, trailing statement or another alternative) is not safe.
  auto const labels = std::span{program.switch_arms}.subspan(sw.arms_begin, sw.arms_count);
  for (auto const& label: labels) {
    if (
      !(label.key >= std::numeric_limits<int>::min() && label.key <= std::numeric_limits<int>::max())
      || std::trunc(label.key) != label.key
      || !label.target
      || label.target >= sw.default_pc
    )
      return;
    auto const& test = body[label.target - 1];
    if (test.command != pc_case_if_not || test.operand <= label.target + 1 || test.operand > sw.default_pc) return;
    auto const& exit = body[test.operand - 1];
    if (exit.command != pc_case_next || exit.operand != body.size()) return;
  }

  // Follow synchronous calls only. A non-fast task owns its own continuation.
  // Use a work list so recursive functions do not recurse on the C++ stack.
  std::vector<unsigned>                     visited(targets.size());
  std::vector<std::span<Instruction const>> pending;
  unsigned                                  generation{};
  auto                                      analyze_arm = [&](int event_id, unsigned entry, unsigned end) {
    EventArm arm{.code = event_id, .entry_pc = entry};
    auto     branch = body.subspan(entry, end - entry);
    if (branch.size() == 1 && branch.front().command == pc_call && !branch.front().arg) {
      auto* sub = targets[branch.front().operand];
      if (!sub->func && sub->kind == bk_normal) branch = sub->body;
    }
    if (
      branch.size() == 2
      && branch[0].command == pc_push_value
      && branch[1].command == pc_call
      && branch[1].arg == 1
      && targets[branch[1].operand]->event_op == EventOp::result
    ) {
      auto const& lit = program.literals[branch[0].operand];
      if (
        lit.kind == Kind::real
        || lit.kind == Kind::integer
        || lit.kind == Kind::boolean
        || lit.form == Literal::Form::string
      )
        arm.const_literal = branch[0].operand;
    }
    ++generation;
    pending.push_back(branch);
    while (!pending.empty()) {
      auto ops = pending.back();
      pending.pop_back();
      for (auto const& op: ops) {
        if (op.command == pc_yield) arm.may_yield = true;
        if (op.command != pc_call && op.command != pc_call_and_push_result) continue;
        if (visited[op.operand] == generation) continue;
        visited[op.operand] = generation;
        auto const& callee  = *targets[op.operand];
        if (callee.func) {
          // A notification can reenter and stop this VM. Keep its continuation.
          if (
            callee.event_op == EventOp::notify
            || (callee.event_op == EventOp::none && (callee.func == indirect || callee.effects.reenters || callee.effects.suspends || callee.woo_broadcast))
          )
            arm.may_yield = true;
        } else if (callee.kind == bk_microthread && !callee.fast) {
          arm.spawns_task = true;
        } else pending.push_back(callee.body);
      }
    }
    return arm;
  };
  router_.arms.reserve(labels.size());
  for (auto const& label: labels) {
    auto const event_id = static_cast<int>(label.key);
    auto const key      = static_cast<unsigned>(event_id);
    if (key < EventRouter::system_event_limit) router_.system_mask[key / 64] |= 1ULL << (key % 64);
    router_.arms.push_back(analyze_arm(event_id, label.target + 1, body[label.target - 1].operand - 1));
  }
  if (body[sw.default_pc].arg || sw.default_pc + 1 < body.size())
    router_.others = analyze_arm(0, sw.default_pc + 1, static_cast<unsigned>(body.size()));
  router_.enabled          = true;
  router_.dynamic_fallback = false;
  // The Woo sender may run its suspended scope even when its switch has no matching arm.
  // Index possible senders once. Only the active sender needs delivery on a miss.
  router_.woo_sender = dialect_.active == Dialect::ph3_woo && std::ranges::any_of(program.code, [this](auto const& op) {
    return op.command == pc_call && targets[op.operand]->woo_broadcast;
  });
}

static auto resolve_symbols(Options mode, VmObserver const& observer) {
  auto& symbols          = mode.symbols;
  symbols.numeric_bridge = region_leaf;
  symbols.generic_leaf   = NativeCalls::leaf;
  symbols.direct_leaf    = NativeCalls::direct_leaf;
  symbols.value_assign   = NativeCalls::assign;
  symbols.array_index    = NativeCalls::index;
  symbols.array_update   = NativeCalls::update_array;
  symbols.value_to_bool  = NativeCalls::boolean;
  // Detailed runs retain per-binding accounting through the bridge.
  if (!observer.detail()) {
    [&]<std::size_t... I>(std::index_sequence<I...>) {
      ((symbols.numeric_direct[I + 1] = direct_leaf<static_cast<NumericBinding>(I + 1)>), ...);
    }(std::make_index_sequence<static_cast<unsigned>(NumericBinding::player_y)>{});
  }
  return mode;
}

auto CompiledScript::prime_cache() -> void {
  if (!Installation::active_) return;
  auto const& observer  = Installation::active_->hooks_.observer();
  auto&       options   = Installation::active_->runtime_.options;
  auto const& directory = Installation::active_->runtime_.directory;
  options               = resolve_symbols(options, observer);
  if (!options.queue) return;
  PhaseScope measure(observer, VmPhase::cache);

  CacheTimer prime(observer.times(), 15);
  options.queue->prime({directory, 0}, options);
}

CompiledScript::CompiledScript(): hooks_(Installation::active_ ? Installation::active_->hooks_ : VmRuntimeHooks{}) {}

auto CompiledScript::compile(
  TypeRegistry&                   registry,
  std::span<char const>           source,
  std::span<NativeFunction const> functions,
  Cache                           cache,
  DialectProfile                  dialect
) -> bool {
  // Code and block addresses are immutable once published. A manifest miss
  // precedes block creation, so the caller may retry with expanded text.
  if (main_block) return false;
  if (!hooks_.object_leaf && std::ranges::any_of(functions, [](NativeFunction const& f) {
    return f.numeric > NumericBinding::atan2;
  })) {
    error_         = true;
    error_message_ = L"Object binding requires a host callback";
    return false;
  }
  type_manager = &registry;
  dialect_     = dialect;
  need_source_ = false;
  build(source, functions, std::move(cache));
  return !error_ && !need_source_;
}

auto CompiledScript::build(std::span<char const> source, std::span<NativeFunction const> functions, Cache cache)
  -> void {
  auto const  count    = functions.size();
  auto const& observer = hooks_.observer();
  main_block           = nullptr;
  auto mode            = Installation::active_ ? Installation::active_->runtime_.options : Options{};
  if (!mode.symbols.numeric_bridge) mode = resolve_symbols(std::move(mode), observer);
  jit         = mode.mode;
  bool cached = false, prefetched = false;
  if (!cache.directory.empty()) {
    PhaseScope timer(observer, VmPhase::cache);
    {
      CacheTimer registry(cache.times, 12);
      cache.key = dialect_.fingerprint(cache.key);
      for (std::size_t i = 0; i < count; ++i) {
        auto const& f = functions[i];
        cache.key     = fingerprint(std::as_bytes(std::span(std::string_view(f.name))), cache.key);
        std::array<std::uint32_t, 9> abi{
          f.arguments,
          static_cast<unsigned>(f.numeric),
          f.literal,
          f.leaf,
          f.effects.bits(),
          static_cast<unsigned>(f.return_kind),
          f.direct != nullptr,
          f.direct_values != nullptr,
          static_cast<unsigned>(f.variadic)
            | (static_cast<unsigned>(dialect_.semantics.typed_int64 && f.integral_result) << 1u)
            | (static_cast<unsigned>(f.scalar_overload) << 2u)
            | (static_cast<unsigned>(f.direct_vm) << 3u)
            | (static_cast<unsigned>(f.integral_input) << 4u)
        };
        cache.key = fingerprint(std::as_bytes(std::span(abi)), cache.key);
        if (f.literal) cache.key = fingerprint(std::as_bytes(std::span(&f.number, 1)), cache.key);
      }
    }
    if (mode.queue) {
      CacheTimer schedule(cache.times, 15);
      prefetched = mode.queue->take(cache, mode, program, native, observer.times(true));
    }
    cached = prefetched || cache.read(program);
    if (!cached && mode.queue) mode.queue->missed();
  }
  auto const builtin_count = builtins().size()
                           + (matches(dialect_.enabled, Dialect::ph3sx) ? typed_builtins().size() : 0)
                           + (matches(dialect_.enabled, Dialect::zlabel) ? zlabel_builtins().size() : 0);
  if (cached && program.blocks.size() < 1 + builtin_count + count) {
    cached = prefetched = false;
    program             = {};
    native              = Native{};
  }
  if (!cached && cache.manifest) {
    need_source_ = true;
    return;
  }
  if (cached) restored.reserve(program.blocks.size());
  main_block = new_block(0, bk_normal);
  parse(source, functions, cached);
  if (error_) return;
  auto prepare_native = [&] {
    for (auto const& v: constants) v.publish();
    if (!cached) {
      for (unsigned i = 0; i < program.code.size(); ++i) {
        auto const& op = program.code[i];
        if (op.command != pc_call && op.command != pc_call_and_push_result) continue;
        auto const* target = targets[op.operand];
        if (
          target->numeric != NumericBinding::none
          || target->func == builtin::not_
          || (!op.arg && target->leaf)
          || (op.command == pc_call && op.arg == 1 && target->body.size() == 6)
        )
          program.leaves.push_back(i);
      }
    }
    {
      CacheTimer annotate(cache.times, 9);
      using enum Op;
      for (auto pc: program.leaves) {
        auto& op = program.code[pc];
        if (op.command != pc_call && op.command != pc_call_and_push_result) continue;
        auto const* target = targets[op.operand];
        if (target->func == builtin::not_ && op.command == pc_call_and_push_result && op.arg == 1) {
          op.numeric = logical_not;
          continue;
        }
        if (
          target->numeric != NumericBinding::none
          && !target->effects.reenters
          && !target->effects.suspends
          && op.arg == static_cast<unsigned>(target->arguments)
          && op.arg <= 6
        ) {
          op.numeric    = static_cast<unsigned char>(first_leaf + static_cast<unsigned>(target->numeric));
          auto const id = target->numeric;
          using K       = Kind;
          op.inferred   = id == NumericBinding::deleted ? K::boolean
                        : (id <= NumericBinding::get_angle
                           || id == NumericBinding::render_z
                           || id == NumericBinding::shot_a1
                           || id == NumericBinding::player_x
                           || id == NumericBinding::player_y)
                          ? K::real
                          : K::empty;
          continue;
        }
        // A private first parameter used only as a loop counter cannot
        // escape. Its caller's argument slot is an equivalent continuation.
        auto const b = target->body;
        if (
          !dialect_.semantics.typed_int64
          && op.command == pc_call
          && op.arg == 1
          && target->kind != bk_microthread
          && b.size() == 6
          && b[0].command == pc_assign
          && b[0].operand == target->level
          && target->level
          && b[1].command == pc_push_variable
          && b[1].operand == b[0].operand
          && b[1].arg == b[0].arg
          && b[2].command == pc_loop_count
          && b[2].operand == 5
          && b[3].command == pc_yield
          && b[4].command == pc_loop_back
          && b[4].operand == 2
          && b[5].command == pc_pop
        )
          op.numeric = inline_wait;
      }
    }
    if (!prefetched || !native.stats().loaded) native.prepare(program, cache, mode);
    bool const upgrade = !program.indexed && jit != Jit::off;
    if (upgrade) native.index(program);
    if ((!cached || upgrade) && !cache.directory.empty()) {
      PhaseScope timer(observer, VmPhase::cache);

      CacheTimer store(observer.times(), 14);
      cache.write(program);
    }
    if (jit != Jit::off) native.mark(program);
    if (observer.profiling() && observer.record_native) (*observer.record_native)(native.stats());
  };
  if (cached) {
    PhaseScope timer(observer, VmPhase::cache);
    {
      CacheTimer linking(cache.times, 8);
      link(true);
    }
    prepare_native();
    return;
  }
  lower();
  if (error_) return;
  link(false);
  cache.times = nullptr;
  prepare_native();
}

CompiledScript::~CompiledScript() { blocks.clear(); }

VirtualMachine::VirtualMachine(CompiledScript* the_engine) {
  ::engine::diag::invariant(!the_engine->get_error());
  engine = the_engine;
  if (auto it = engine->events.find("Event"); it != engine->events.end()) listener_ = it->second;

  error                 = false;
  termination_requested = false;
}

VirtualMachine::~VirtualMachine() {
  if (retirement) arena.retire(*retirement);
}

auto VirtualMachine::new_environment(environment* parent, CompiledScript::Block* b) -> VirtualMachine::environment* {
  auto* result = arena.acquire();
  if (!parent) first_using_environment = result;
  result->inherit(parent, b->level, first_using_environment);
  result->ref_count  = 1;
  result->sub        = b;
  result->ip         = 0;
  result->has_result = false;
  return result;
}

auto VirtualMachine::release_frame(environment* frame) -> void {
  while (--frame->ref_count == 0) {
    if (!writes_.empty()) std::erase_if(writes_, [frame](auto const& op) { return op.frame == frame; });
    auto*      parent   = frame->parent;
    bool const borrowed = frame->sub->borrowed;
    arena.recycle(frame);
    // Synchronous, nonescaping frames did not retain their parent.
    if (borrowed || !parent) break;
    frame = parent;
  }
}

auto VirtualMachine::run() -> void {
  if (first_using_environment) return;
  PhaseScope timer(engine->hooks_.observer(), VmPhase::bytecode);
  if (termination_requested) return;

  ::engine::diag::invariant(!error);
  if (first_using_environment == nullptr) {
    StartupScope startup(engine->hooks_.observer(), true);
    error_line = -1;
    threads.clear();
    threads.insert(0, new_environment(nullptr, engine->main_block));
    if (!engine->hooks_.observer().ordered()) threads[0]->reserve_locals(engine->main_block->local_slots);
    current_thread_index = 0;
    finished             = false;
    stopped              = false;
    resuming             = false;

    while (!finished && !termination_requested) { advance(timer.enabled); }
  }
}

auto VirtualMachine::resume() -> void {
  PhaseScope timer(engine->hooks_.observer(), VmPhase::bytecode);
  if (termination_requested) return;

  ::engine::diag::invariant(!error);
  ::engine::diag::invariant(stopped);
  stopped  = false;
  finished = false;
  resuming = true;
  while (!finished && !termination_requested) { advance(timer.enabled); }
}

auto VirtualMachine::call(std::string_view event_name, CompiledScript::Block* event) -> void {
  StartupScope startup(
    engine->hooks_.observer(), !event_name.empty() && (event_name == "Initialize" || event_name == "Loading")
  );
  if (!event) {
    auto it = engine->events.find(event_name);
    if (it == engine->events.end()) return;
    event = it->second;
  }
  interrupt(event, 0);
}

auto VirtualMachine::event_value(EventOp op, ScriptValue const* args) -> ScriptValue {
  if (!args && (op == EventOp::argument || op == EventOp::result)) {
    raise_error(L"Missing event argument");
    return {};
  }
  switch (op) {
  case EventOp::type :
  case EventOp::count: {
    auto const n = op == EventOp::type ? events_->type : static_cast<int>(events_->args.size());
    return engine->dialect_profile().semantics.typed_int64 ? ScriptValue::integer(n)
                                                           : ScriptValue(&real_descriptor, static_cast<double>(n));
  }
  case EventOp::argument: {
    auto const n = args->as_real();
    if (std::isfinite(n)) {
      if (engine->dialect_profile().semantics.typed_int64) {
        auto const idx = args->as_int();
        if (idx >= 0 && std::cmp_less(idx, events_->args.size())) return events_->args[static_cast<std::size_t>(idx)];
      } else if (n >= 0 && n < static_cast<double>(events_->args.size())) {
        return events_->args[static_cast<std::size_t>(n)];
      }
    }
    raise_error(L"Invalid script argument index");
    return {};
  }
  case EventOp::result:
    args->publish();
    *result_ = *args;
    return {};
  default: std::unreachable();
  }
}

auto VirtualMachine::woo_broadcast() const noexcept -> bool {
  if (synchronous_ || call_frames_.empty() || engine->dialect_profile().active != Dialect::ph3_woo) return false;
  auto const* caller = threads[current_thread_index];
  if (!caller->ip || caller->ip > caller->sub->body.size()) return false;
  auto const& op = caller->sub->body[caller->ip - 1];
  return op.command == CompiledScript::pc_call && engine->targets[op.operand]->woo_broadcast;
}

auto VirtualMachine::notify_event(int type, ScriptValue& result) -> bool {
  if (!listener_ || error || termination_requested || stopped) return false;
  auto const& router = subscribed_events();
  if (ordered() || !router.enabled) {
    interrupt(listener_, 0);
    return true;
  }
  auto const* arm = router.find(type);
  if (!arm) {
    if (!woo_broadcast()) return false;
    interrupt(listener_, 0);
    return true;
  }
  if (!first_using_environment) run();
  if (error || termination_requested || stopped) return false;
  bool const broadcast = woo_broadcast();
  if (arm->const_literal != ~0u && !broadcast) {
    result = engine->constants[arm->const_literal];
    result.publish();
  } else if (!arm->may_yield && !arm->spawns_task && !broadcast) {
    run_sync(arm->entry_pc);
  } else interrupt(listener_, arm->entry_pc);
  return true;
}

auto VirtualMachine::run_sync(unsigned pc) -> void {
  PhaseScope timer(engine->hooks_.observer(), VmPhase::bytecode);
  auto*      entry = new_environment(first_using_environment, listener_);
  if (!listener_->borrowed) ++first_using_environment->ref_count;
  entry->reserve_locals(listener_->local_slots);
  entry->ip   = pc;
  auto* saved = std::exchange(synchronous_, entry);
  finished    = false;
  advance(timer.enabled, nullptr, entry);
  // On failure there may be outstanding synchronous callees above the entry.
  while (synchronous_ != first_using_environment) {
    auto* frame  = synchronous_;
    synchronous_ = frame->parent;
    release_frame(frame);
  }
  synchronous_ = saved;
  finished     = error || termination_requested || stopped;
}

auto VirtualMachine::interrupt(CompiledScript::Block* event, unsigned pc) -> void {
  PhaseScope timer(engine->hooks_.observer(), VmPhase::bytecode);
  if (termination_requested || !event) return;
  ::engine::diag::invariant(!error && !stopped);
  if (!first_using_environment) run();
  if (error || termination_requested) return;
  auto*      parent    = threads[0];
  // Woo stops at the suspended scope's parent. Both a nested statement block
  // and a named event can be suspended while a task broadcasts. Keep a
  // function that is waiting for a result on its own continuation.
  bool const broadcast = event == listener_
                      && (parent->sub->kind == CompiledScript::bk_normal || parent->sub->kind == CompiledScript::bk_sub)
                      && parent->ip < parent->sub->body.size()
                      && woo_broadcast();
  auto*      saved     = std::exchange(synchronous_, nullptr);
  auto*      entry     = new_environment(parent, event);
  entry->ip            = pc;
  if (!engine->hooks_.observer().ordered()) entry->reserve_locals(event->local_slots);
  call_frames_.push_back({.entry = entry, .caller = current_thread_index});
  if (!event->borrowed) ++parent->ref_count;
  current_thread_index = 0;
  threads[0]           = entry;

  finished = false;
  while (!finished && !termination_requested) { advance(timer.enabled); }
  // The event is over. Keep the task cursor tracked while servicing a Woo
  // broadcast or reporting the suspended frame's final PC to the order trace.
  call_frames_.back().entry = nullptr;
  if (
    !error
    && !termination_requested
    && !stopped
    && (broadcast || (engine->hooks_.observer().ordered() && parent->ip >= parent->sub->body.size()))
  ) {
    finished = false;
    advance(timer.enabled, parent);
  }
  if (error || termination_requested) {
    // Unwind only this invocation. A callback owns its detached arguments,
    // and a suspended child may retain a captured frame.
    while (threads[0] != parent) {
      auto* frame = threads[0];
      threads[0]  = frame->parent;
      release_frame(frame);
    }
  }
  if (!stopped) current_thread_index = call_frames_.back().caller;
  call_frames_.pop_back();
  synchronous_ = saved;
  finished     = error || termination_requested || stopped;
}

auto VirtualMachine::has_event(std::string_view event_name) -> bool {
  ::engine::diag::invariant(!error);
  return event_name == "Event" ? listener_ != nullptr : engine->events.contains(event_name);
}

auto VirtualMachine::get_directory_line() -> int {
  auto const  line   = get_current_line();
  auto const& breaks = engine->program.literal_newlines;
  return line - static_cast<int>(std::ranges::upper_bound(breaks, line) - breaks.begin());
}

auto VirtualMachine::collect_preview(PreviewQuery& query) const noexcept -> void {
  using enum Op;
  if (stopped || termination_requested || !threads.size()) return;
  if (
    error
    || resuming
    || synchronous_
    || native_pc_ != ~0u
    || !call_frames_.empty()
    || threads[0] != first_using_environment
  ) {
    query.conflict = true;
    return;
  }
  auto const& ir        = engine->bytecode();
  // Unrelated counters and pure arithmetic in MainLoop cannot compete with a position write.
  // Follow direct calls within the same instruction budget; unresolved control flow is a barrier.
  auto        may_write = [&](this auto const& self, std::span<Instruction const> body, std::size_t& budget) -> bool {
    if (body.size() > budget) return true;
    budget -= body.size();
    for (auto i = 0uz; i < body.size(); ++i) {
      auto const& op = body[i];
      if (op.command != pc_call && op.command != pc_call_and_push_result) continue;
      if (op.operand >= ir.blocks.size()) return true;
      auto const& callee = ir.blocks[op.operand];
      if (callee.kind == Routine::builtin) continue;
      if (callee.kind != Routine::binding) {
        if (
          callee.begin > ir.code.size()
          || callee.length > ir.code.size() - callee.begin
          || self(std::span{ir.code}.subspan(callee.begin, callee.length), budget)
        )
          return true;
        continue;
      }
      auto const& name = callee.name;
      if (
        !name.starts_with("ObjMove_Set")
        && !name.starts_with("ObjMove_AddPattern")
        && !name.starts_with("ObjRender_Set")
        && name != "ObjPrimitive_SetVertexPosition"
      ) {
        if (callee.may_reenter) return true;
        continue;
      }
      if (!query.target || !op.arg || i < op.arg) return true;
      auto const args = body.subspan(i - op.arg, op.arg);
      if (
        !std::ranges::all_of(
          args, [](auto const& arg) { return arg.command == Op::pc_push_value || arg.command == Op::pc_push_variable; }
        )
        || args.front().command != pc_push_value
        || args.front().operand >= ir.literals.size()
      )
        return true;
      auto const& literal = ir.literals[args.front().operand];
      if (literal.kind != Kind::real || std::trunc(literal.number) == query.target->id) return true;
    }
    return false;
  };
  auto const main_loop = engine->events.find("MainLoop");
  auto       budget    = PreviewProgram::instruction_limit;
  if (main_loop != engine->events.end() && may_write(main_loop->second->body, budget)) {
    query.conflict = true;
    return;
  }
  auto inspect = [&](environment* frame) -> std::optional<PreviewProgram> {
    if (!frame->parent || frame->awaiting_result || frame->stack.length || !frame->variables.length) return {};
    auto const& caller = *frame->parent;
    if (caller.stack.length < 2) return {};
    auto const& counter  = frame->variables.at[0];
    auto const& limit    = caller.stack.at[caller.stack.length - 2];
    auto const& previous = caller.stack.at[caller.stack.length - 1];
    if (!counter.numeric() || !limit.numeric() || !previous.numeric() || counter.number() != previous.number())
      return {};
    auto candidate = PreviewProgram::induction(
      ir, frame->sub->id, frame->ip, caller.sub->body, caller.ip, counter.number(), limit.number()
    );
    if (!candidate) return {};
    candidate->source = query.target;
    for (auto const& op: candidate->body) {
      if (op.command != pc_push_variable || op.operand == candidate->level) continue;
      auto* scope = op.operand ? frame->owner(op.operand) : first_using_environment;
      if (!scope || op.arg >= scope->variables.length || candidate->constant_count >= candidate->constants.size())
        return {};
      auto const& value = scope->variables.at[op.arg];
      if (!value.numeric()) return {};
      // Only capture immutable outer arguments or a single literal initializer.
      auto initialized = false;
      for (auto i = 0uz; i < ir.code.size(); ++i) {
        auto const& code = ir.code[i];
        if (code.operand != op.operand || code.arg != op.arg) continue;
        if (code.command == pc_assign_writable || code.command == pc_push_variable_writable) return {};
        if (code.command != pc_assign) continue;
        if (initialized || !i || ir.code[i - 1].command != pc_push_value) return {};
        initialized = true;
      }
      candidate->constants[candidate->constant_count++] = {
        .scope = op.operand, .slot = op.arg, .value = value.number()
      };
    }
    return candidate;
  };
  for (auto i = 1uz; i < threads.size() && !query.conflict; ++i) {
    auto* frame = threads[i];
    if (!frame || !frame->sub) {
      query.conflict = true;
      break;
    }
    auto const candidate = inspect(frame);
    auto const first     = candidate ? candidate->evaluate(0.) : std::nullopt;
    auto const next      = candidate ? candidate->evaluate(1.) : std::nullopt;
    if (!first || !next || first->id != next->id) {
      auto limit     = PreviewProgram::instruction_limit;
      query.conflict = may_write(frame->sub->body, limit);
      continue;
    }
    if (query.target && query.target->id != first->id) continue;
    if (query.result) query.conflict = true;
    else query.result = candidate;
  }
}

auto VirtualMachine::get_current_line() -> int {
  environment* current = active_frame();
  if (native_pc_ != ~0u) {
    auto const  end  = current->sub->body.data() + current->sub->body.size();
    auto const* next = engine->program.code.data() + native_pc_;
    return next == end ? error_line : next->line;
  }
  if (current->ip >= current->sub->body.size()) return error_line;
  auto const* c = &current->sub->body[current->ip];
  return c->line;
}

auto VirtualMachine::advance(bool profiling, environment* suspended_scope, environment* sync_entry) -> void {
  ::engine::diag::invariant(first_using_environment);
  auto const& globals     = first_using_environment->variables;
  auto        native_view = engine->native.snapshot();
  auto const& hooks{engine->hooks_.observer()};
  VmObserver  active;
  if (profiling) {
    active = hooks;
    if (active.current_context) active.context = active.current_context();
    // A diagnostic session can start after the program has already been linked.
    if (engine->leaf_ids.empty() && active.binding_id && active.detail()) {
      engine->leaf_ids.resize(NativeRuntimeSymbols::generic_id);
      for (auto* target: engine->targets) {
        if (!target->external_binding) continue;
        target->binding_id = active.binding_id(target->name);
        if (target->numeric != NumericBinding::none)
          engine->leaf_ids[static_cast<unsigned>(target->numeric)] = target->binding_id;
      }
    }
  }
  auto const& observer{profiling ? active : hooks};
  auto        step = [&]<bool observe, bool traced, bool op_detail = false>() {
    // Elided scheduler positions exist only until the caller returns. A queued
    // child resumes later with its physical index, even if it captured the caller.
    unsigned elided{};
    bool     entering_function{};
    using enum Op;
    // Stage timing includes whole VM calls. Only detailed probes split out individual native bindings.
    auto const* profile = traced && (op_detail || !observer.current_context || observer.detail()) ? &observer : nullptr;
    RegionCall  callsite{data, profile, engine->hooks_.object_leaf, &error_line, this, engine->targets.data()};
    do {
      ::engine::diag::invariant(current_thread_index < threads.size());
      environment* current = active_frame();
      // An event may yield back to a task whose expression still needs its result.
      if (current->awaiting_result) {
        yield();
        continue;
      }
      auto const body = current->sub->body;
      if constexpr (observe) {
        // The order trace records logical PCs, including each original push/append pair.
        unsigned pc = entering_function ? 0 : current->ip;
        if (pc) {
          for (auto const& op: body.first(pc))
            if (op.command == pc_push_value) {
              auto const& literal = engine->program.literals[op.operand];
              pc                 += static_cast<unsigned>(2 * (literal.numbers.size() + literal.integers.size()));
            }
        }
        (*observer.order_mark_task)(current_thread_index + elided, pc);
        entering_function = false;
      }
      if (current->ip >= body.size()) {
        if (current == sync_entry || current == suspended_scope) {
          // The outer invocation owns this suspended frame.
          finished = true;
          break;
        }
        environment* removing = current;
        current               = current->parent;

        if (!current) {
          finished = true;
        } else {
          if (sync_entry) synchronous_ = current;
          else threads[current_thread_index] = current;
          bool const returning = !sync_entry && !call_frames_.empty() && removing == call_frames_.back().entry;
          if (!returning) {
            if constexpr (observe)
              if (removing->sub->kind == CompiledScript::bk_microthread && removing->sub->fast) --elided;
            if (removing->has_result) {
              ::engine::diag::invariant(removing->variables.length > 0);
              current->stack.push_back(removing->variables.at[0]);
            } else if (removing->sub->kind == CompiledScript::bk_microthread && !removing->sub->fast) {
              // Keep saved positions attached to the same task across gap-buffer edits.
              for (auto& call: call_frames_) {
                if (call.caller == current_thread_index) call.caller = 0;
                else if (call.caller > current_thread_index) --call.caller;
              }
              threads.erase(current_thread_index);
              yield();
            }
          }
          ::engine::diag::invariant(removing->stack.length == 0);
          release_frame(removing);
          if (returning) finished = true;
        }
      } else {
        auto suspend_counter = [&](unsigned index) {
          current->ip = index;
          // Consume each adjacent ready continuation once, in scheduler
          // order. Stop at the main event, a different PC, an exhausted
          // counter or a type change. Never scan beyond a runnable task.
          while (current_thread_index > 1) {
            auto* next = threads[current_thread_index - 1];
            if (next->sub != current->sub || next->ip != index || next->awaiting_result || !next->stack.length) break;
            auto& n = next->stack.back();
            if (!n.numeric() || !(n.number() > 0.)) break;
            n.set(&real_descriptor, n.number() - 1.);
            --current_thread_index;
          }
          yield();
        };
        // Keep the PC local until a call, suspension or block boundary.
        auto ip = current->ip;
        do {
          auto const*           c = &body[ip];
          [[maybe_unused]] auto dispatch{[&] {
            if constexpr (op_detail) return Dispatch<true>{observer, static_cast<unsigned>(c->command)};
            else return false;
          }()};
          if (c->numeric & expression_head) {
            auto& locals = current->variables;
            // Only expression entries write the result registers.
            Batch packet;
            packet.locals       = locals.at;
            packet.globals      = globals.at;
            packet.local_count  = locals.length;
            packet.global_count = globals.length;
            unsigned const site = static_cast<unsigned>(c - engine->program.code.data());
            packet.active_pc    = site;
            callsite.guard.reset();
            packet.context        = &callsite;
            packet.local_capacity = locals.capacity;
            auto capture          = [&](unsigned level) {
              auto* frame = current->owner(level);
              if (!frame) return false;
              packet.outer_level = level;
              packet.outer       = frame->variables.at;
              packet.outer_count = frame->variables.length;
              return true;
            };
            auto invoke = [&]() -> Output {
              auto* pool = engine->constants.data();
              if (!native_view.site_index) {
                auto result = engine->native.evaluate(site, packet, pool, &engine->program);
                if (packet.missing_level && capture(packet.missing_level))
                  result = engine->native.evaluate(site, packet, pool, &engine->program);
                if (result.consumed || result.resume != ~0u) native_view = engine->native.snapshot();
                return result;
              }
              // Resolve only the recorded lexical owner; a missing frame falls through to bytecode.
              // DLW4 saves 321,291 retries. The d38801c bundle vs d04fb82 has no resolved P-core run gain.
              auto const* m = native_view.find(site);
              if (!m || (m->capture && !capture(m->capture)) || !m->accepts(packet)) return {};
              packet.constants = pool;
              auto entry       = std::bit_cast<NativeEntry>(m->entry);
              return m->finish(packet, entry(packet.locals, packet.globals, &packet, pool));
            };
            auto span = invoke();
            if constexpr (op_detail)
              if (profile->native_step && (span.resume != ~0u || span.consumed))
                profile->native_step(profile->context, dispatch.op);
            if (packet.local_count > locals.length) locals.length = packet.local_count;
            if (packet.failed) {
              auto const begin = static_cast<unsigned>(body.data() - engine->program.code.data());
              current->ip      = packet.active_pc - begin + static_cast<unsigned>(!stopped);
              goto switch_frame;
            }
            if (span.resume != ~0u) {
              ip = span.resume;
              if constexpr (traced)
                if (observer.native_hit) observer.native_hit(observer.context, 1);
              if constexpr (!op_detail) {
                if (ip < body.size() && body[ip].command == pc_yield) {
                  current->ip = body[ip].operand;
                  yield();
                  goto switch_frame;
                }
              }
              continue;
            }
            if (span.consumed) {
              ip += span.consumed;
              if constexpr (traced)
                if (observer.native_hit) observer.native_hit(observer.context, 1);
              if (
                ip < body.size()
                && body[ip].arg == span.produced
                && body[ip].numeric >= first_leaf
                && body[ip].numeric < logical_not
                && (body[ip].command == pc_call || body[ip].command == pc_call_and_push_result)
              ) {
                // A complete group of numeric arguments can stay unboxed up
                // to a non-reentrant binding, including cross-include calls.
                auto const& call = body[ip++];
                auto const  id   = static_cast<NumericBinding>(call.numeric - first_leaf);
                error_line       = call.line;
                auto const previous =
                  profile && profile->begin_binding ? profile->begin_binding(profile->context) : std::uint8_t{};
                auto const out = id <= NumericBinding::atan2
                                 ? evaluate_numeric(id, packet.results[0], span.produced == 2 ? packet.results[1] : 0.)
                                 : callsite.object_leaf(id, data, packet.results.data(), nullptr, 0);
                if (profile) {
                  if (profile->end_binding)
                    profile->end_binding(profile->context, engine->targets[call.operand]->binding_id, previous);
                }
                if (call.command == pc_call_and_push_result) {
                  if (id == NumericBinding::deleted) current->stack.push_back(ScriptValue(&bool_descriptor, out != 0.));
                  else if (
                    id <= NumericBinding::get_angle
                    || id == NumericBinding::render_z
                    || id == NumericBinding::shot_a1
                    || id == NumericBinding::player_x
                    || id == NumericBinding::player_y
                  )
                    current->stack.push_back(ScriptValue(&real_descriptor, out));
                  else current->stack.push_back(ScriptValue{});
                }
              } else {
                auto& stack = current->stack;
                while (stack.capacity - stack.length < span.produced) stack.expand();
                for (unsigned n = 0; n < span.produced; ++n)
                  stack.at[stack.length++].set(&real_descriptor, packet.results[n]);
              }
              continue;
            }
          }
          ++(ip);

          // Transfer a run of plain arguments in source order. Stop at any
          // writable operand, unresolved name or specialization boundary.
          // The slow path still owns error reporting at the original PC.
          while (c->command == CompiledScript::pc_push_variable || c->command == CompiledScript::pc_push_value) {
            auto load = [&](auto const& op) -> ScriptValue* {
              if (op.command == CompiledScript::pc_push_value) return &engine->constants[op.operand];
              auto* owner = op.operand ? current->owner(op.operand) : first_using_environment;
              if (!owner || op.arg >= owner->variables.length) return nullptr;
              auto* slot = &owner->variables.at[op.arg];
              return slot->has_data() ? slot : nullptr;
            };
            auto* lhs = load(*c);
            if (!lhs) break;
            if ((c->numeric & 1u) && lhs->numeric()) {
              auto* rhs = load(c[1]);
              if (rhs && rhs->numeric()) {
                auto const x = lhs->number(), y = rhs->number();
                if (c[2].primitive == Primitive::compare) {
                  if (ip + 2 >= body.size()) break;
                  bool test;
                  switch (c[3].command) {
                  case CompiledScript::pc_compare_e : test = x == y; break;
                  case CompiledScript::pc_compare_ne: test = x != y; break;
                  case CompiledScript::pc_compare_g : test = !(x <= y); break;
                  case CompiledScript::pc_compare_ge: test = !(x < y); break;
                  case CompiledScript::pc_compare_l : test = x < y; break;
                  case CompiledScript::pc_compare_le: test = x <= y; break;
                  default                           : goto slow_operand;
                  }
                  if (
                    ip + 3 < body.size()
                    && (c[4].command == CompiledScript::pc_case_if_not || c[4].command == CompiledScript::pc_case_if)
                  ) {
                    ip = test == (c[4].command == CompiledScript::pc_case_if) ? c[4].operand : ip + 4;
                  } else {
                    current->stack.push_back(ScriptValue(&bool_descriptor, test));
                    ip += 3;
                  }
                } else {
                  auto const result = numeric_binary(c[2].primitive, x, y);
                  if (
                    ip + 2 < body.size()
                    && c[3].command == CompiledScript::pc_assign
                    && c->command == CompiledScript::pc_push_variable
                    && c->operand == c[3].operand
                    && c->arg == c[3].arg
                  ) {
                    lhs->set(&real_descriptor, result);
                    ip += 3;
                  } else {
                    current->stack.push_back(ScriptValue(&real_descriptor, result));
                    ip += 2;
                  }
                }
                goto next_instruction;
              }
            }
            // One-input native leaves consume the variable without a VM
            // push/pop pair. Lookup and fault reporting still use the call PC.
            if (
              ip < body.size()
              && body[ip].numeric >= first_leaf
              && body[ip].numeric < logical_not
              && body[ip].arg == 1
              && lhs->numeric()
              && body[ip].command == pc_call_and_push_result
            ) {
              auto const   id    = static_cast<NumericBinding>(body[ip].numeric - first_leaf);
              double const input = lhs->number();
              error_line         = body[ip].line;
              auto const previous =
                profile && profile->begin_binding ? profile->begin_binding(profile->context) : std::uint8_t{};
              auto const out = id <= NumericBinding::atan2 ? evaluate_numeric(id, input, 0.)
                                                           : callsite.object_leaf(id, data, &input, nullptr, 0);
              if (profile) {
                if (profile->end_binding)
                  profile->end_binding(profile->context, engine->targets[body[ip].operand]->binding_id, previous);
              }
              ++ip;
              if (id == NumericBinding::deleted) {
                bool test = out != 0.;
                if (ip < body.size() && body[ip].numeric == logical_not) {
                  ++ip;
                  test = !test;
                }
                if (
                  ip < body.size()
                  && (body[ip].command == pc_loop_if || body[ip].command == pc_case_if_not || body[ip].command == pc_case_if)
                )
                  ip = test == (body[ip].command == pc_case_if) ? body[ip].operand : ip + 1;
                else current->stack.push_back(ScriptValue(&bool_descriptor, test));
              } else current->stack.push_back(ScriptValue(&real_descriptor, out));
              goto next_instruction;
            }
            // Compact character arrays have the same unsigned code point
            // order as Woo's recursive compare. A mismatch in the type or
            // representation still takes the checked interpreter path.
            if (
              (c->numeric & 1u)
              && c[2].primitive == Primitive::compare
              && ip + 3 < body.size()
              && (c[3].command == pc_compare_e || c[3].command == pc_compare_ne)
              && (c[4].command == pc_case_if_not || c[4].command == pc_case_if)
            ) {
              auto const* rhs = load(c[1]);
              if (rhs && !lhs->points().empty() && !rhs->points().empty() && lhs->get_type() == rhs->get_type()) {
                bool const equal = lhs->points() == rhs->points();
                bool const test  = equal == (c[3].command == pc_compare_e);
                ip               = test == (c[4].command == pc_case_if) ? c[4].operand : ip + 4;
                goto next_instruction;
              }
            }
            if (c->primitive != Primitive::none) break;
            current->stack.push_back(*lhs);
            if (ip == body.size()) goto next_instruction;
            if (body[ip].numeric & expression_head) goto next_instruction;
            c = &body[ip++];
          }
slow_operand:
          switch (c->command) {
          case CompiledScript::pc_assign: {
            stack_t* stack = &current->stack;
            ::engine::diag::invariant(stack->length > 0);
            environment* owner = c->operand == current->sub->level ? current
                               : c->operand == 0                   ? first_using_environment
                                                                   : current->owner(c->operand);
            variables_t* vars  = owner ? &owner->variables : nullptr;
            if (!vars) {
              error_line = c->line;
              raise_error(L"Missing variable scope");
              break;
            }
            if (vars->length <= c->arg) {
              while (vars->capacity <= c->arg) vars->expand();
              vars->length = c->arg + 1;
            }
            ScriptValue* dest = &vars->at[c->arg];
            ScriptValue* src  = &stack->at[stack->length - 1];
            if (src->numeric() && dest->numeric()) {
              dest->set(&real_descriptor, src->number());
              --stack->length;
              break;
            }
            if (
              engine->dialect_.semantics.typed_int64
                ? !prepare_assignment(*this, *dest, *src)
                : dest->has_data()
                    && dest->get_type() != src->get_type()
                    && !(
                      dest->owns_array()
                      && src->owns_array()
                      && (dest->length_as_array() > 0 || src->length_as_array() > 0)
                    )
            ) {
              std::wstring diagnostic;
              diagnostic += L"A variable was changing it's value type.\r\n";
              diagnostic += L"(代入によって型が変えられようとしました)";
              error_line  = c->line;
              raise_error(diagnostic);
              break;
            }
            for (auto& write: writes_)
              if (write.owner == owner && write.slot == c->arg) write.rebound = true;
            *dest = std::move(*src);
            stack->pop_back();
          } break;

          case CompiledScript::pc_check_index: {
            error_line  = c->line;
            auto& stack = current->stack;
            // Keep the checked base and subscript alive across calls or a yielding RHS.
            if (auto pos = builtin::subscript(this, {.base = stack.at[stack.length - 2], .key = stack.back()})) {
              if (engine->dialect_.semantics.typed_int64) stack.back() = ScriptValue::integer(*pos);
            }
            break;
          }
          case CompiledScript::pc_assign_writable: {
            error_line  = c->line;
            auto& stack = current->stack;
            auto  next  = std::move(stack.back());
            stack.pop_back();
            auto const index   = static_cast<unsigned>(stack.back().as_real());
            auto       pending = std::ranges::find(writes_, current, &PendingWrite::frame);
            if (pending == writes_.end()) {
              raise_error(L"Missing array destination");
              break;
            }
            bool const rebound = pending->rebound;
            writes_.erase(pending);
            stack.pop_back();
            auto       checked = std::move(stack.back());
            auto const old     = checked.index_as_array(index);
            stack.pop_back();
            if (
              engine->dialect_.semantics.typed_int64
                ? !builtin::coerce_assignment(old, next)
                : old.get_type() != next.get_type()
                    && !(old.owns_array() && next.owns_array() && (old.length_as_array() || next.length_as_array()))
            ) {
              raise_error(L"A variable was changing it's value type.\r\n(代入によって型が変えられようとしました)");
              break;
            }
            for (auto* i = current; i; i = i->parent)
              if (i->sub->level == c->operand) {
                auto& dest = i->variables.at[c->arg];
                if (rebound && !dest.shares(checked)) break;
                checked = ScriptValue{};
                if (index >= dest.length_as_array()) raise_error(L"Array index out of bounds.");
                else dest.write_index(index, next);
                break;
              }
            break;
          }

          case CompiledScript::pc_continue  :
          case CompiledScript::pc_break_loop:
          case CompiledScript::pc_break_routine:
            ip = static_cast<unsigned>(body.size());
            for (environment* i = current; i != nullptr; i = i->parent) {
              i->ip = static_cast<unsigned>(i->sub->body.size());

              // A task can retain a lexical parent whose loop has already finished.
              // Only inline scopes belong to this invocation's control flow.
              auto const kind = i->sub->kind;
              if (
                kind == CompiledScript::bk_sub
                || kind == CompiledScript::bk_function
                || kind == CompiledScript::bk_microthread
              )
                break;
              if (kind != CompiledScript::bk_loop) continue;
              if (c->command == CompiledScript::pc_break_routine) {
                i->parent->stack.clear();
                continue;
              }
              if (c->command == CompiledScript::pc_continue) break;
              environment* e = i->parent;
              if (!e || e->ip >= e->sub->body.size()) {
                raise_error(L"Invalid loop scope");
                break;
              }
              auto       rest = e->sub->body.subspan(e->ip);
              auto const end  = std::ranges::find(rest, CompiledScript::pc_loop_back, &Instruction::command);
              if (end == rest.end()) raise_error(L"Missing loop terminator");
              else e->ip += static_cast<unsigned>(end - rest.begin()) + 1;
              break;
            }
            break;

          case CompiledScript::pc_call                :
          case CompiledScript::pc_call_and_push_result: {
            error_line             = c->line;
            stack_t* current_stack = &current->stack;
            ::engine::diag::invariant(current_stack->length >= c->arg);
            using enum Primitive;

            auto const numeric = c->numeric & (expression_head - 1);
            if (numeric == logical_not) {
              auto& top = current_stack->back();
              top.set(&bool_descriptor, !top.as_boolean());
              break;
            }
            if (numeric >= first_leaf && numeric < logical_not) {
              auto const id = static_cast<NumericBinding>(numeric - first_leaf);
              if (!c->arg && current_stack->length == current_stack->capacity) current_stack->expand();
              auto*                 args = current_stack->at + current_stack->length - c->arg;
              std::array<double, 6> cells{};
              unsigned              n = 0;
              while (n < c->arg && args[n].numeric()) {
                cells[n] = args[n].number();
                ++n;
              }
              if (n == c->arg) {
                auto const previous =
                  profile && profile->begin_binding ? profile->begin_binding(profile->context) : std::uint8_t{};
                auto const out = id <= NumericBinding::atan2
                                 ? evaluate_numeric(id, n ? cells[0] : 0., n == 2 ? cells[1] : 0.)
                                 : callsite.object_leaf(id, data, cells.data(), nullptr, 0);
                if (profile) {
                  if (profile->end_binding)
                    profile->end_binding(profile->context, engine->targets[c->operand]->binding_id, previous);
                }
                current_stack->length -= n;
                if (c->command == pc_call_and_push_result) {
                  if (id == NumericBinding::deleted) args->set(&bool_descriptor, out != 0.);
                  else if (
                    id <= NumericBinding::get_angle
                    || id == NumericBinding::render_z
                    || id == NumericBinding::shot_a1
                    || id == NumericBinding::player_x
                    || id == NumericBinding::player_y
                  )
                    args->set(&real_descriptor, out);
                  else *args = ScriptValue{};
                  ++current_stack->length;
                }
                break;
              }
            }
            if (numeric == inline_wait && current_stack->back().numeric()) {
              auto&      counter = current_stack->back();
              auto const n       = counter.number();
              if (n > 0.) {
                counter.set(&real_descriptor, n - 1.);
                error_line = engine->targets[c->operand]->body[3].line;
                suspend_counter(ip - 1);
                goto switch_frame;
              }
              current_stack->pop_back();
              break;
            }
            if (c->primitive != none && c->command == CompiledScript::pc_call_and_push_result) {
              auto* a = current_stack->at + current_stack->length - c->arg;
              if (c->primitive == length) {
                *a = builtin::length(this, 1, a);
                break;
              }
              if (
                c->primitive == index
                && a->has_data()
                && a->get_type()->get_kind() == TypeData::tk_array
                && a[1].numeric()
              ) {
                double const n = a[1].number();
                if (n >= 0 && n < a->length_as_array() && static_cast<unsigned>(n) == n) {
                  auto item = a->index_as_array(static_cast<unsigned>(n));
                  --current_stack->length;
                  *a = std::move(item);
                  break;
                }
              }
              // Booleans and characters are ordered by the same integer
              // payload as the generic compare, without its recursive bridge.
              if (
                c->primitive == compare
                && !a->numeric()
                && a->has_data()
                && a[1].has_data()
                && !a->is_integer()
                && !a->owns_array()
                && a->get_type() == a[1].get_type()
              ) {
                auto const left = a->as_real(), right = a[1].as_real();
                auto const order = left == right ? 0 : left < right ? -1 : 1;
                if (engine->dialect_.semantics.typed_int64) *a = ScriptValue::integer(order);
                else a->set(&real_descriptor, static_cast<double>(order));
                --current_stack->length;
                break;
              }
              if (
                c->primitive == array_append
                && c->arg == 2
                && a->owns_array()
                && a[1].has_data()
                && (!a->length_as_array() || a->get_type()->get_element() == a[1].get_type())
              ) {
                a->append(engine->get_array_type(a[1].get_type()), a[1]);
                current_stack->pop_back();
                break;
              }
              if (a->numeric() && (c->arg == 1 || a[1].numeric())) {
                auto const x = a[0].number(), y = c->arg == 2 ? a[1].number() : 0.;
                double     out;
                switch (c->primitive) {
                case add    : out = x + y; break;
                case sub    : out = x - y; break;
                case mul    : out = x * y; break;
                case div    : out = x / y; break;
                case compare: {
                  out = (x == y) ? 0. : (x < y) ? -1. : 1.;
                  if (ip == body.size()) break;
                  bool test;
                  switch (c[1].command) {
                  case CompiledScript::pc_compare_e : test = out == 0.; break;
                  case CompiledScript::pc_compare_g : test = out > 0.; break;
                  case CompiledScript::pc_compare_ge: test = out >= 0.; break;
                  case CompiledScript::pc_compare_l : test = out < 0.; break;
                  case CompiledScript::pc_compare_le: test = out <= 0.; break;
                  case CompiledScript::pc_compare_ne: test = out != 0.; break;
                  default                           : goto plain_result;
                  }
                  ++ip;
                  --current_stack->length;
                  if (
                    ip < body.size()
                    && (c[2].command == CompiledScript::pc_case_if || c[2].command == CompiledScript::pc_case_if_not)
                  ) {
                    --current_stack->length;
                    ip = test == (c[2].command == CompiledScript::pc_case_if) ? c[2].operand : ip + 1;
                  } else a->set(engine->get_boolean_type(), test);
                  continue;
                }
                case negate     : out = -x; break;
                case predecessor: out = x - 1.; break;
                case successor  : out = x + 1.; break;
                default         : goto slow;
                }
plain_result:
                if (c->arg == 2) --current_stack->length;
                if (c->primitive == compare && engine->dialect_.semantics.typed_int64)
                  *a = ScriptValue::integer(static_cast<std::int64_t>(out));
                else a->set(&real_descriptor, out);
                break;
              }
            }
slow:
            current->ip               = ip;
            auto*       target        = engine->targets[c->operand];
            // Resolve a block index only in this program. Never interpret a script integer as a pointer.
            auto        call_args     = c->arg;
            auto const  indirect_call = target->func == indirect;
            ScriptValue handle_value;
            if (target->func == indirect) {
              auto*      first      = current_stack->at + current_stack->length - call_args;
              auto       handle     = call_args ? static_cast<std::uint64_t>(first->as_int()) : 0;
              auto       index      = static_cast<std::uint32_t>(handle);
              auto const arity      = (handle >> 32u) & 65535u;
              auto const accessible = [&](CompiledScript::Block const& callee) {
                if (callee.func || callee.level <= 1) return true;
                auto const level = callee.level - 1;
                if (level > current->sub->level) return false;
                auto const* outer = current->owner(level);
                return outer && outer->sub == callee.lexical_parent;
              };
              target = index && index < engine->targets.size() ? engine->targets[index] : nullptr;
              if ((handle >> 48u) != 0x6a53u || !target ||
                  call_args != arity + 1 || (target->kind != CompiledScript::bk_function &&
                    (c->command != pc_call || (target->kind != CompiledScript::bk_sub && target->kind != CompiledScript::bk_microthread))) ||
                  target->func == indirect || std::cmp_not_equal(target->arguments, arity) ||
                  !accessible(*target)) {
                raise_error(L"Invalid function pointer or argument count");
                break;
              }
              if (target->func) handle_value = std::move(first[0]);
              for (unsigned i = 1; i < call_args; ++i) first[i - 1] = std::move(first[i]);
              first[--call_args] = ScriptValue{};
              --current_stack->length;
            }
            if (target->func != nullptr) {
              ScriptValue* argv    = call_args ? current_stack->at + current_stack->length - call_args : nullptr;
              bool const   timed   = profile && target->external_binding;
              auto const   guarded = indirect_call
                                  || target->woo_broadcast
                                  || target->event_op == EventOp::notify
                                  || target->effects.reenters
                                  || target->effects.suspends;
              auto const   previous =
                timed && profile->begin_binding ? profile->begin_binding(profile->context) : std::uint8_t{};
              // Only explicitly registered leaf bindings may bypass the VM ABI.
              // These cannot yield, resize the operand stack or reenter a script.
              auto const  id     = target->numeric;
              bool        direct = false;
              ScriptValue ret;
              double      result{};
              if (events_ && target->event_op != EventOp::none && target->event_op != EventOp::notify) {
                direct = true;
                ret    = event_value(target->event_op, argv);
              } else if (
                !guarded
                && id != NumericBinding::none
                && id <= NumericBinding::atan2
                && (call_args == 1 || call_args == 2)
                && argv[0].numeric()
                && (call_args == 1 || argv[1].numeric())
              ) {
                direct = true;
                ret.set(
                  &real_descriptor, evaluate_numeric(id, argv[0].number(), call_args == 2 ? argv[1].number() : 0.)
                );
              } else if (!guarded && call_args == static_cast<unsigned>(target->arguments)) {
                auto* context = target->direct_vm ? this : data;
                if (target->direct_values) direct = target->direct_values(context, argv, result);
                else if (target->direct && call_args <= max_direct_args)
                  direct = NativeCalls::unbox(target->direct, context, argv, call_args, result);
                if (direct && c->command == CompiledScript::pc_call_and_push_result && !error) {
                  using K = Kind;
                  if (target->return_kind == K::integer) ret = ScriptValue::integer(static_cast<std::int64_t>(result));
                  if (target->return_kind == K::real || target->scalar_overload) ret.set(&real_descriptor, result);
                  if (target->return_kind == K::boolean) ret.set(&bool_descriptor, result != 0.);
                }
              }
              auto const previous_slot = current_thread_index;
              if (!direct) {
                if (target->literal)
                  ret = engine->dialect_.semantics.typed_int64
                        ? ScriptValue::integer(target->number)
                        : ScriptValue(&real_descriptor, static_cast<double>(target->number));
                else if (guarded) {
                  // A callback can run the sender to completion and recycle its slot.
                  // Retain the environment until the queue and the continuation agree.
                  auto invoke = [&] [[gnu::noinline]] {
                    std::array<ScriptValue, 4> local{};
                    std::vector<ScriptValue>   overflow;
                    if (call_args > local.size()) overflow.resize(call_args);
                    auto* args = overflow.empty() ? local.data() : overflow.data();
                    for (unsigned i{}; i < call_args; ++i) args[i] = std::move(argv[i]);
                    current_stack->length -= call_args;
                    ++current->ref_count;
                    auto const push          = c->command == pc_call_and_push_result;
                    current->awaiting_result = push;
                    ret = target->func(this, static_cast<int>(call_args), call_args ? args : nullptr);
                    current->awaiting_result = false;
                    auto const same =
                      (sync_entry ? synchronous_ == current
                                  : current_thread_index < threads.size() && threads[current_thread_index] == current)
                      && current->ip == ip;
                    if (same && !error && !termination_requested) {
                      if (stopped) {
                        if (indirect_call) current_stack->push_back(std::move(handle_value));
                        for (unsigned i{}; i < call_args; ++i) current_stack->push_back(std::move(args[i]));
                        --current->ip;
                      } else if (push) current_stack->push_back(std::move(ret));
                    }
                    release_frame(current);
                    return same;
                  };
                  auto const same = invoke();
                  if (timed && profile->end_binding)
                    profile->end_binding(profile->context, target->binding_id, previous);
                  if (!same || stopped || error || termination_requested) goto switch_frame;
                  resuming = false;
                  if (
                    previous_slot < current_thread_index
                    && c->command == pc_call
                    && target->woo_broadcast
                    && engine->dialect_profile().active == Dialect::ph3_woo
                  ) {
                    current_thread_index = previous_slot;
                    goto switch_frame;
                  }
                  break;
                } else ret = target->func(this, static_cast<int>(call_args), argv);
              }
              if (timed) [[unlikely]] {
                if (profile->end_binding) profile->end_binding(profile->context, target->binding_id, previous);
              }
              if (error || termination_requested) goto switch_frame;
              if (
                target->external_binding
                && !direct
                && !stopped
                && (sync_entry ? synchronous_ != current : current_thread_index >= threads.size() || threads[current_thread_index] != current)
              )
                goto switch_frame;
              if (stopped) {
                ip = --current->ip;
              } else {
                resuming        = false;
                // Drop only owning arguments. The first argument becomes the result
                // slot in place, including when a callback has relocated the stack.
                bool const push = c->command == CompiledScript::pc_call_and_push_result;
                if (call_args) {
                  auto* dst = current_stack->at + current_stack->length - call_args;
                  for (unsigned n = call_args; n > static_cast<unsigned>(push); --n)
                    if (dst[n - 1].is_heap()) dst[n - 1] = ScriptValue{};
                  if (push) *dst = std::move(ret);
                  current_stack->length -= call_args - static_cast<unsigned>(push);
                } else if (push) current_stack->push_back(std::move(ret));
              }
              if (stopped || (target->external_binding && !direct && current->ip != ip)) goto switch_frame;

            } else {
              if constexpr (!observe) {
                if (target->scalar_task && c->command == pc_call && call_args == 1) {
                  auto const& op    = target->body[1];
                  auto*       outer = op.operand ? current->owner(op.operand) : first_using_environment;
                  if (outer && op.arg < outer->variables.length && current_stack->back().numeric()) {
                    auto& dst = outer->variables.at[op.arg];
                    if (dst.numeric()) {
                      dst.set(
                        &real_descriptor, numeric_binary(op.primitive, dst.number(), current_stack->back().number())
                      );
                      --current_stack->length;
                      break;
                    }
                  }
                }
              }
              if (!target->borrowed) ++current->ref_count;
              auto* e = new_environment(current, target);
              if constexpr (!observe) e->reserve_locals(target->local_slots);
              if (target->kind == CompiledScript::bk_microthread && !target->fast) {
                threads.insert(++current_thread_index, e);
                for (auto& call: call_frames_)
                  if (call.caller >= current_thread_index) ++call.caller;
              } else {
                if constexpr (observe)
                  if (target->kind == CompiledScript::bk_microthread) ++elided;
                e->has_result = c->command == pc_call_and_push_result;
                if (sync_entry) synchronous_ = e;
                else threads[current_thread_index] = e;
              }
              auto const is_function = target->kind == CompiledScript::bk_function;
              if (observe && is_function && call_args && call_args == target->body.size()) {
                // An empty function still executes its parameter assignments before
                // returning. Folding the whole prologue loses that scheduler turn.
                e->variables.push_back(ScriptValue{});
                for (unsigned n{}; n < call_args; ++n) {
                  e->stack.push_back(std::move(current_stack->back()));
                  --current_stack->length;
                }
              } else e->take(*current_stack, call_args, pc_assign, is_function);
              if constexpr (observe) entering_function = target->kind == CompiledScript::bk_function;
              goto switch_frame;
            }
          } break;

          case CompiledScript::pc_skip      :
          case CompiledScript::pc_case_begin:
          case CompiledScript::pc_case_end  : break;

          case CompiledScript::pc_case_if    :
          case CompiledScript::pc_case_if_not:
          case CompiledScript::pc_case_next  : {
            bool exit = true;
            if (c->command != CompiledScript::pc_case_next) {
              stack_t* current_stack = &current->stack;
              exit                   = current_stack->at[current_stack->length - 1].as_boolean();
              if (c->command == CompiledScript::pc_case_if_not) exit = !exit;
              current_stack->pop_back();
            }
            if (exit) ip = c->operand;
          } break;
          case CompiledScript::pc_compare_e :
          case CompiledScript::pc_compare_g :
          case CompiledScript::pc_compare_ge:
          case CompiledScript::pc_compare_l :
          case CompiledScript::pc_compare_le:
          case CompiledScript::pc_compare_ne: {
            stack_t*     stack = &current->stack;
            ScriptValue& t     = stack->at[stack->length - 1];
            double       r     = t.as_real();
            bool         b;
            switch (c->command) {
            case CompiledScript::pc_compare_e : b = r == 0; break;
            case CompiledScript::pc_compare_g : b = r > 0; break;
            case CompiledScript::pc_compare_ge: b = r >= 0; break;
            case CompiledScript::pc_compare_l : b = r < 0; break;
            case CompiledScript::pc_compare_le: b = r <= 0; break;
            case CompiledScript::pc_compare_ne: b = r != 0; break;
            default                           : std::unreachable();
            }
            t.set(engine->get_boolean_type(), b);
          } break;

          case CompiledScript::pc_dup: {
            stack_t* stack = &current->stack;
            if (c->arg && stack->back().numeric()) {
              auto const  sel = stack->back().number();
              auto const& sw  = engine->program.switches[c->arg - 1];
              ip              = sw.default_pc;
              if (std::isnan(sel)) break;
              if (sw.dense_count) {
                if (
                  sel >= sw.dense_base
                  && sel < static_cast<double>(sw.dense_base) + sw.dense_count
                  && sel == std::trunc(sel)
                ) {
                  auto const idx    = static_cast<unsigned>(sel - sw.dense_base);
                  auto const target = engine->program.switch_dense[sw.dense_begin + idx];
                  if (target != ~0u) ip = target;
                }
              } else {
                auto const first = engine->program.switch_arms.begin() + static_cast<std::ptrdiff_t>(sw.arms_begin);
                auto const end   = first + static_cast<std::ptrdiff_t>(sw.arms_count);
                auto       it    = std::ranges::lower_bound(first, end, sel, {}, &SwitchArm::key);
                if (it != end && it->key == sel) ip = it->target;
              }
              break;
            }
            // && and || keep the original value on the taken edge and
            // discard it on the other. No duplicate or CoW traffic needed.
            if (
              ip + 1 < body.size()
              && (c[1].command == pc_case_if_not || c[1].command == pc_case_if)
              && c[2].command == pc_pop
            ) {
              if (stack->back().as_boolean() == (c[1].command == pc_case_if)) ip = c[1].operand;
              else {
                stack->pop_back();
                ip += 2;
              }
              break;
            }
            // Literal case labels cannot change the selector or yield.
            if (
              ip + 7 < body.size()
              && c[1].command == pc_push_value
              && c[2].primitive == Primitive::compare
              && c[2].command == pc_call_and_push_result
              && c[3].command == pc_compare_e
              && c[4].command == pc_dup
              && c[5].command == pc_case_if
              && c[6].command == pc_pop
              && c[7].command == pc_push_value
              && c[8].command == pc_case_if_not
              && c[5].operand == ip + 7
              && engine->constants[c[7].operand].get_type() == &bool_descriptor
              && !engine->constants[c[7].operand].as_boolean()
              && stack->back().numeric()
              && engine->constants[c[1].operand].numeric()
            ) {
              ip = stack->back().number() == engine->constants[c[1].operand].number() ? ip + 8 : c[8].operand;
              break;
            }
            ::engine::diag::invariant(stack->length > 0);
            stack->push_back(stack->at[stack->length - 1]);
          } break;

          case CompiledScript::pc_dup2: {
            stack_t* stack = &current->stack;
            if (
              ip + 1 < body.size()
              && c[1].command == pc_call_and_push_result
              && c[1].primitive == Primitive::compare
              && (c[2].command == pc_loop_ascent || c[2].command == pc_loop_descent)
              && stack->at[stack->length - 2].numeric()
              && stack->back().numeric()
            ) {
              double const a = stack->at[stack->length - 2].number(), b = stack->back().number();
              // Woo orders unordered operands after equal/less.
              bool const   exit = c[2].command == pc_loop_ascent ? a <= b : !(a < b);
              ip                = exit ? c[2].operand : ip + 2;
              // An ascending loop passes a copy of its counter to slot zero.
              // Keep the physical frame (it may escape), but skip dup, the
              // caller stack round trip and dispatch of the loop prologue. Traces retain both PCs.
              // One fewer dup/call pair per hit. DLW4 P-core run CI includes zero for d38801c vs d04fb82.
              if constexpr (!observe) {
                if (
                  !exit
                  && ip + 1 < body.size()
                  && body[ip].command == pc_dup
                  && !body[ip].arg
                  && body[ip + 1].command == pc_call
                  && body[ip + 1].arg == 1
                ) {
                  auto const& enter = body[ip + 1];
                  auto*       loop  = engine->targets[enter.operand];
                  if (loop->kind == CompiledScript::bk_loop && !loop->body.empty()) {
                    auto const& param = loop->body.front();
                    if (param.command == pc_assign && param.operand == loop->level && param.arg == 0) {
                      error_line  = enter.line;
                      current->ip = ip + 2;
                      if (!loop->borrowed) ++current->ref_count;
                      auto* child = new_environment(current, loop);
                      child->reserve_locals(loop->local_slots);
                      child->variables.push_back(ScriptValue(&real_descriptor, b));
                      child->ip = 1;
                      if (sync_entry) synchronous_ = child;
                      else threads[current_thread_index] = child;
                      goto switch_frame;
                    }
                  }
                }
              }
              break;
            }
            auto const len = stack->length;
            ::engine::diag::invariant(len >= 2);
            stack->push_back(stack->at[len - 2]);
            stack->push_back(stack->at[len - 1]);
          } break;

          case CompiledScript::pc_loop_back: ip = c->operand; break;

          case CompiledScript::pc_loop_ascent: {
            error_line         = c->line;
            stack_t*     stack = &current->stack;
            ScriptValue* i     = &stack->at[stack->length - 1];
            if (i->as_real() <= 0) { ip = c->operand; }
            current->stack.pop_back();
          } break;

          case CompiledScript::pc_loop_descent: {
            error_line         = c->line;
            stack_t*     stack = &current->stack;
            ScriptValue* i     = &stack->at[stack->length - 1];
            if (i->as_real() >= 0) { ip = c->operand; }
            current->stack.pop_back();
          } break;

          case CompiledScript::pc_loop_count: {
            error_line         = c->line;
            stack_t*     stack = &current->stack;
            ScriptValue* i     = &stack->at[stack->length - 1];
            if (engine->dialect_.semantics.typed_int64 || i->is_integer()) {
              auto const count = i->as_int();
              if (count <= 0) ip = c->operand;
              else *i = ScriptValue::integer(count - 1);
              break;
            }
            double r = i->as_real();
            if (
              !c->arg
              && r > 0.
              && r <= static_cast<double>(std::numeric_limits<unsigned>::max())
              && engine->jit != Jit::off
            ) {
              unsigned const index = ip - 1;
              auto const     trips = static_cast<unsigned>(std::ceil(r));
              auto const     pc    = engine->program.blocks[current->sub->id].begin + index;
              if (auto const* trace = engine->native.lookup({pc, trips}, &engine->program)) {
                std::array<ScriptValue*, Trace::registers> sources;
                std::array<double, Trace::registers>       cells;
                unsigned                                   k = 0;
                for (; k < trace->size; ++k) {
                  auto const& input = trace->inputs[k];
                  auto*       owner = current->owner(input.level);
                  if (!owner || input.slot >= owner->variables.length) break;
                  auto* v    = &owner->variables.at[input.slot];
                  sources[k] = v;
                  if (input.index == Operand::scalar) {
                    if (!v->numeric()) break;
                    cells[k] = v->number();
                  } else {
                    if (!v->numbers() || input.index >= v->length_as_array()) break;
                    cells[k] = v->index_as_array(input.index).number();
                  }
                }
                if (k == trace->size) {
                  // No side effects before all guards pass. Only identical
                  // ready continuations operating entirely on globals may
                  // share a register file, in descending scheduler order.
                  unsigned run = trips;
                  if (trace->suspend) {
                    i->set(&real_descriptor, r - 1.);
                    current->ip = index;
                    run         = 1;
                    if (trace->shared) {
                      while (run < current_thread_index) {
                        auto* next = threads[current_thread_index - run];
                        if (
                          next->sub != current->sub || next->ip != index || next->awaiting_result || !next->stack.length
                        )
                          break;
                        auto& count = next->stack.back();
                        if (!count.numeric() || !(count.number() > 0.)) break;
                        count.set(&real_descriptor, count.number() - 1.);
                        ++run;
                      }
                    }
                  }
                  engine->native.execute(*trace, cells, run);
                  for (unsigned j = 0; j < trace->size; ++j) {
                    auto const& dest = trace->inputs[j];
                    if (!dest.written) continue;
                    if (dest.index == Operand::scalar) sources[j]->set(&real_descriptor, cells[j]);
                    else sources[j]->write_index(dest.index, ScriptValue(&real_descriptor, cells[j]));
                  }
                  if constexpr (traced)
                    if (observer.native_hit) observer.native_hit(observer.context, static_cast<unsigned>(run));
                  if (trace->suspend) {
                    error_line            = body[c->operand - 2].line;
                    current_thread_index -= run - 1;
                    yield();
                    goto switch_frame;
                  }
                  ip = c->operand;
                  break;
                }
              }
            }
            if (r > 0) {
              i->set(engine->get_real_type(), r - 1);
              // The double counter preserves fractional counts and values
              // above 2^53. Consume exactly one scheduler turn per yield.
              if (c->arg) {
                error_line = c[1].line;
                if (c[1].operand == ip - 1) suspend_counter(ip - 1);
                else {
                  current->ip = c[1].operand;
                  yield();
                }
                goto switch_frame;
              }
            } else ip = c->operand;
          } break;

          case CompiledScript::pc_loop_if: {
            error_line           = c->line;
            stack_t*   stack     = &current->stack;
            bool const condition = stack->at[stack->length - 1].as_boolean();
            current->stack.pop_back();
            if (!condition) { ip = c->operand; }
          } break;

          case CompiledScript::pc_pop:
            ::engine::diag::invariant(current->stack.length > 0);
            current->stack.pop_back();
            break;

          case CompiledScript::pc_push_value:
            if (c->primitive != Primitive::none && current->stack.length && current->stack.back().numeric()) {
              auto& top = current->stack.back();
              top.set(
                &real_descriptor, numeric_binary(c->primitive, top.number(), engine->constants[c->operand].number())
              );
              ++ip;
            } else current->stack.push_back(engine->constants[c->operand]);
            break;

          case CompiledScript::pc_push_variable         :
          case CompiledScript::pc_push_variable_writable: {
            environment* owner = c->operand == current->sub->level ? current
                               : c->operand == 0                   ? first_using_environment
                                                                   : current->owner(c->operand);
            variables_t* vars  = owner ? &owner->variables : nullptr;
            if (!vars) {
              error_line = c->line;
              raise_error(L"Missing variable scope");
            } else {
              if (vars->length <= c->arg || !((*vars).at[c->arg].has_data())) {
                std::wstring diagnostic;
                diagnostic += L"you are using a variable that has not been set yet.\r\n";
                diagnostic += L"(一回も代入していない変数を使おうとしました)";
                error_line  = c->line;
                raise_error(diagnostic);
              } else {
                ScriptValue* var = &(*vars).at[c->arg];

                if (c->primitive != Primitive::none) {
                  using enum Primitive;
                  if (c->command == CompiledScript::pc_push_variable && var->numeric()) {
                    if (c->primitive == successor || c->primitive == predecessor) {
                      var->set(&real_descriptor, c->primitive == successor ? var->number() + 1. : var->number() - 1.);
                      ip += 2;
                      break;
                    }
                    auto const&        op    = c[1];
                    ScriptValue const* right = nullptr;
                    if (op.command == CompiledScript::pc_push_value) right = &engine->constants[op.operand];
                    else if (op.operand == c->operand && op.arg < vars->length) right = &vars->at[op.arg];
                    if (right && right->numeric()) {
                      var->set(&real_descriptor, numeric_binary(c->primitive, var->number(), right->number()));
                      ip += 3;
                      break;
                    }
                  } else if (
                    c->command == CompiledScript::pc_push_variable_writable
                    && NativeCalls::update(*var, c, engine->constants)
                  ) {
                    ip += 8;
                    break;
                  }
                }
                if (c->command == CompiledScript::pc_push_variable_writable)
                  writes_.push_back({.frame = current, .owner = owner, .slot = c->arg});
                current->stack.push_back(*var);
              }
            }
          } break;

          case CompiledScript::pc_swap: {
            auto const len = current->stack.length;
            ::engine::diag::invariant(len >= 2);
            std::swap(current->stack[len - 1], current->stack[len - 2]);
          } break;

          case CompiledScript::pc_yield:
            current->ip = c->operand;
            yield();
            goto switch_frame;

          default: std::unreachable();
          }
next_instruction:;
        } while (!finished && ip < body.size());
        current->ip = ip;
      }
switch_frame:;
    } while (!finished && !termination_requested);
  };
  auto run{[&]<bool ordered>() {
    if (!profiling) step.operator()<ordered, false>();
    else if (observer.op_enabled ? observer.op_enabled(observer.context) : observer.end_dispatch != nullptr)
      step.operator()<ordered, true, true>();
    else step.operator()<ordered, true>();
  }};
  if (observer.ordered()) [[unlikely]]
    run.operator()<true>();
  else run.operator()<false>();
}
}  // namespace engine::script
