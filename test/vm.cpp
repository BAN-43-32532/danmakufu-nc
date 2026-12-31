import std;
import dnc.test.fixture;
import dnc.engine.core.job;
import dnc.engine.asset.unicode;
import dnc.engine.script.vm;
import dnc.engine.script.host;
import dnc.engine.sim.world;
import dnc.engine.core.math;
import dnc.engine.script.client;
import dnc.engine.script.bind;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
using namespace engine::script;
static_assert(std::constructible_from<ScriptValue, TypeData*, bool>);
static_assert(std::constructible_from<ScriptValue, TypeData*, std::string_view>);
static_assert(!std::constructible_from<ScriptValue, TypeData*, wchar_t const*>);
static_assert(!std::constructible_from<ScriptValue, TypeData*, void const*>);
static_assert(!std::constructible_from<ScriptValue, TypeData*, int*>);
namespace fs = std::filesystem;

void check(bool ok, std::source_location where = std::source_location::current()) {
  if (!ok) {
    std::println("VM test failed at line {}", where.line());
    std::terminate();
  }
}

static_assert(sizeof(ScriptValue) == sizeof(Value));

auto capture(VirtualMachine* vm, int, ScriptValue const* args) -> ScriptValue {
  *static_cast<ScriptValue*>(vm->data) = args[0];
  return {};
}

auto fail(VirtualMachine* vm, int, ScriptValue const* args) -> ScriptValue {
  if (args[0].as_real()) vm->terminate(L"terminate");
  else vm->raise_error(L"raise");
  return {};
}

auto sum_values(VirtualMachine* vm, int count, ScriptValue const* args) -> ScriptValue {
  double sum{};
  for (int i = 0; i < count; ++i) sum += args[i].as_real();
  return ScriptValue(vm->get_engine()->get_real_type(), sum);
}

struct DxProbe {
  unsigned boxed{};

  struct Args {
    int    whole;
    double fraction;
  };

  [[= ScriptFn{}]] auto Add(int n) -> double { return n; }

  [[= ScriptFn{}]] auto Add(Args args) -> double { return args.whole + args.fraction; }

  [[= ScriptFn{.name = "Many"}]] auto variadic(int base, std::span<ScriptValue const> rest) -> double {
    return base + ranges::fold_left(rest, 0., [](double total, ScriptValue const& value) {
      return total + value.as_real();
    });
  }

  auto scale(int whole, double fraction) -> double { return whole * fraction; }

  [[= ScriptFn{.name = "Join"}]] auto join(std::string_view left, std::string_view right) -> std::string {
    return std::string{left} + std::string{right};
  }

  auto exact(std::int64_t value) -> std::int64_t { return value; }

  auto measure(std::string_view value) -> double { return static_cast<double>(value.size()); }
};

constexpr auto sx_only = std::to_underlying(Dialect::ph3sx);

struct Extension {
  auto Func_Old(int id) -> int { return id; }

  [[= ScriptFn{.dialects = sx_only, .name = "New"}]] auto Func_New(std::string_view a, int n, std::string_view b)
    -> int {
    return static_cast<int>(a.size() + b.size()) + n;
  }

  [[= ScriptFn{.dialects = sx_only, .name = "Extra"}]] auto extra(int n) -> int { return n; }
};
enum class ExtensionConstant { original = 1, added[[= ScriptConst{.dialects = sx_only, .name = "ADDED"}]] = 42 };
constexpr auto make_extension = [](std::string_view name, auto n) { return dx_constant<n.value>(name); };
constexpr auto classic_mask   = Dialect::core | Dialect::ph3_woo;
constexpr auto sx_mask        = Dialect::core | Dialect::ph3sx;
constexpr auto additions      = collect_bindings<Extension, DxAdapter>(sx_mask);
static_assert(collect_bindings<Extension, DxAdapter>(classic_mask).size() == 0);
static_assert(additions.size() == 2 && additions[1].name == "New" && additions[1].arguments == 3);
constexpr auto mixed = collect_prefixed_bindings<Extension, DxAdapter, "Func_", std::array<BindingTrait, 0>{}>();
static_assert(mixed.size() == 3 && mixed[1].dialects == sx_only && mixed[2].name == "Old");
constexpr auto extension_constants = collect_constants<ExtensionConstant, NativeFunction, make_extension>(sx_mask);
static_assert(collect_constants<ExtensionConstant, NativeFunction, make_extension>(classic_mask).size() == 1);
static_assert(
  extension_constants.size() == 2
  && extension_constants[1].name == "ADDED"
  && extension_constants[1].number == 42
  && extension_constants[1].dialects == sx_only
);
static_assert(collect_enum_constants<ExtensionConstant, NativeFunction, make_extension>()[1].dialects == sx_only);

constexpr auto reflected = collect_bindings<DxProbe, DxAdapter>();
static_assert(reflected.size() == 4 && reflected[0].arguments == 1 && reflected[1].arguments == 2);
static_assert(reflected[3].variadic && reflected[3].arguments == 1);
constexpr auto first_constant  = dx_constant<41>("FirstConstant");
constexpr auto second_constant = dx_constant<-72>("SecondConstant");
static_assert(first_constant.func == second_constant.func && first_constant.literal && second_constant.literal);
constexpr auto dx_scale   = DxAdapter::bind<DxProbe, &DxProbe::scale>("Scale", &DxProbe::scale, true);
constexpr auto dx_measure = DxAdapter::bind<DxProbe, &DxProbe::measure>("Measure", &DxProbe::measure, true);

void dx_binding_thunks(TypeRegistry& types) {
  DxProbe        host;
  CompiledScript code;
  auto           scale = dx_scale;
  scale.direct         = [](void*, double const*) -> double { std::terminate(); };
  scale.func           = [](VirtualMachine* vm, int count, ScriptValue const* args) {
    ++static_cast<DxProbe*>(vm->data)->boxed;
    return dx_scale.func(vm, count, args);
  };
  // Only the explicitly pure probe may take the scalar fast path.
  // A scalar ABI alone says nothing about callbacks or suspension.
  auto guarded          = scale;
  guarded.name          = "GuardedScale";
  guarded.effects       = Effects::unknown();
  guarded.direct_values = [](void*, ScriptValue const*, double&) -> bool { std::terminate(); };
  scale.effects         = {};
  std::array bindings{
    reflected[0], reflected[1], reflected[2], reflected[3], first_constant, second_constant, scale, guarded
  };
  // A literal callback expects the literal value, not the argument count.
  // Poison it to detect accidental direct invocation by any VM dispatch path.
  for (auto& binding: bindings)
    if (binding.literal)
      binding.func = [](VirtualMachine*, int, ScriptValue const*) -> ScriptValue { std::terminate(); };
  check(code.compile(
    types,
    R"(
    @Verify {
      assert(Add(2)==2 && Add(4,1.5)==5.5 && Many(1)==1 && Many(2,3,4)==9,"reflection");
      assert(FirstConstant==41 && SecondConstant==-72,"constants");
      assert(Scale(3,2.5)==7.5 && Scale("not numeric",2.5)==0,"direct and boxed");
      Add(1,2);
      Many(2,3);
    }
    @Barrier { assert(GuardedScale(3,2.5)==7.5,"reentrant scalar"); }
  )",
    bindings
  ));
  CompiledScript invalid;
  check(!invalid.compile(types, "@Verify {Many();}", bindings));
  VirtualMachine machine(&code);
  machine.data = &host;
  machine.run();
  machine.call("Verify");
  check(!machine.get_error() && host.boxed == 1);
  machine.call("Barrier");
  check(!machine.get_error() && host.boxed == 2);
  std::array scalar_args{ScriptValue(nullptr, 3.), ScriptValue(nullptr, 2.5)};
  double     result{};
  check(dx_scale.direct_values(&host, scalar_args.data(), result) && result == 7.5);
  scalar_args[0] = ScriptValue(code.get_string_type(), std::wstring{L"not numeric"});
  check(!dx_scale.direct_values(&host, scalar_args.data(), result));
  check(dx_scale.func(&machine, 2, scalar_args.data()).as_real() == 0.);
  std::string const short_text = "ASCII 中文 日本語 😀";
  std::array        short_args{ScriptValue(code.get_string_type(), engine::text::from_utf8(short_text).value())};
  check(dx_measure.func(&machine, 1, short_args.data()).as_real() == static_cast<double>(short_text.size()));
  std::string const long_text(257, 'x');
  std::array        long_args{ScriptValue(code.get_string_type(), std::wstring(long_text.begin(), long_text.end()))};
  check(dx_measure.func(&machine, 1, long_args.data()).as_real() == static_cast<double>(long_text.size()));
  std::array pair{long_args[0], short_args[0]};
  check(reflected[2].func(&machine, 2, pair.data()).utf8() == long_text + short_text);
  pair[0] = ScriptValue(nullptr, 3.);
  check(reflected[2].func(&machine, 2, pair.data()).utf8() == "3.000000" + short_text);
}

constexpr auto functions = [] {
  std::array result{
    NativeFunction{"Capture",    capture, 1},
    NativeFunction{   "Fail",       fail, 1},
    NativeFunction{  "Arity", sum_values, 1},
    NativeFunction{  "Arity", sum_values, 2},
    NativeFunction{   "Many", sum_values, 1}
  };
  result[4].variadic = true;
  return result;
}();

void numeric() {
  using enum NumericBinding;
  constexpr double pi = std::numbers::pi;
  auto same = [](double a, double b) { check(std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b)); };
  for (double x: {-1., -0., 0., 1., 90., 180., 359.999}) {
    same(evaluate_numeric(min, x, 0.), x <= 0. ? x : 0.);
    same(evaluate_numeric(max, x, 0.), x >= 0. ? x : 0.);
    same(evaluate_numeric(power, x, 3.), engine::math::pow(x, 3.));
    same(evaluate_numeric(log, x), engine::math::log(x));
    same(evaluate_numeric(log10, x), engine::math::log10(x));
    same(evaluate_numeric(sin, x), engine::math::sin(x * pi / 180));
    same(evaluate_numeric(cos, x), engine::math::cos(x * pi / 180));
    same(evaluate_numeric(tan, x), engine::math::tan(x * pi / 180));
    same(evaluate_numeric(asin, x), engine::math::asin(x) * 180 / pi);
    same(evaluate_numeric(acos, x), engine::math::acos(x) * 180 / pi);
    same(evaluate_numeric(atan, x), engine::math::atan(x) * 180 / pi);
    same(evaluate_numeric(atan2, x, -1.), engine::math::atan2(x, -1.) * 180 / pi);
  }
}

void value_storage(TypeRegistry& types) {
  auto* real_type   = types.get_array_type(types.get_real_type());
  auto* bool_type   = types.get_array_type(types.get_boolean_type());
  auto* char_type   = types.get_array_type(types.get_char_type());
  auto* string_type = types.get_array_type(types.get_string_type());
  check(real_type == types.get_array_type(types.get_real_type()));
  check(bool_type == types.get_array_type(types.get_boolean_type()));
  check(char_type == types.get_string_type());
  check(string_type == types.get_array_type(types.get_string_type()));
  std::array<double, 5> values{1., 2., 3., 4., 5.};
  for (std::size_t size = 0; size <= 4; ++size) {
    auto value = Value::numbers(real_type, std::span(values).first(size));
    check(value.size() == size);
    for (std::size_t i = 0; i < size; ++i) check(value.at(i).real() == values[i]);
  }
  auto original = Value::numbers(real_type, values);
  auto detached = original;
  detached.replace(0, Value(9.));
  check(original.at(0).real() == 1. && detached.at(0).real() == 9.);
  original.publish();
  auto published_copy = original;
  published_copy.replace(1, Value(8.));
  check(original.published() && original.at(1).real() == 2. && published_copy.at(1).real() == 8.);
}

void execution(TypeRegistry& types, Cache cache) {
  constexpr std::string_view program = R"(
    // The child mutates copies before suspension.
    let original=[3,4];let text="ab";let stage=0;
    function Add(x){return x+1;}
    function Nested(x){return Add(Add(x));}
    task Child(a,s){
      a[0]=9;s[0]=s[1];
      stage=1;yield;
      assert(original[0]==3 && text=="ab" && a[0]==9 && s=="bb","COW");
      stage=Nested(a[0]);
    }
    function Dense(x){
      let y=0;
      alternative(x)
        case(-1,0){y=1;}
        case(1){y=2;}
        case(1,3){y=3;}
        case(4){y=4;}
        others{y=5;}
      return y;
    }
    function Sparse(x){
      let y=0;
      alternative(x)
        case(0.25){y=1;}
        case(30){y=2;}
        case(5000){y=3;}
        case(3000000000){y=4;}
        others{y=5;}
      return y;
    }
    @Initialize{Child(original,text);}
    @MainLoop{assert(stage==1,"yield");yield;}
    @Verify{
      let sum=0;loop(5){sum+=1;}
      assert(Dense(1)==2 && Dense(2)==5 && Sparse(5000)==3 && Sparse(0)==5,"switch");
      assert(Arity(2)==2 && Arity(2,3)==5 && Many(1,2,3,4)==10,"binding arities");
      Capture(stage+sum);
    }
  )";
  CompiledScript             code;
  auto                       ok = code.compile(types, cache.manifest ? std::string_view{} : program, functions, cache);
  if (!ok) std::println("compile line {} source required {}", code.error_line(), code.need_source());
  check(ok);
  auto const& tables = code.bytecode().switches;
  check(tables.size() == 2 && (tables[0].dense_count == 0) != (tables[1].dense_count == 0));
  VirtualMachine vm(&code);
  ScriptValue    result;
  vm.data = &result;
  check(vm.has_event("Verify") && !vm.has_event("Absent"));
  vm.run();
  vm.call("Initialize");
  vm.call("MainLoop");
  vm.call("Verify");
  if (vm.get_error()) std::println("execution line {}", vm.get_error_line());
  check(!vm.get_error() && result.has_data() && result.as_real() == 16.);
}

auto task_order(TypeRegistry& types) -> std::vector<double> {
  constexpr std::string_view source = R"(
    let trace=0;
    task Step(x,n){loop(n){trace=trace*10;trace+=x;x++;yield;}trace+=100;}
    task Fence(){yield;trace=trace+7;yield;trace=trace*2;}
    @Initialize{Step(1,2.5);Step(3,1);Step(2,3);Fence();Step(4,2);Step(5,3);}
    @MainLoop{yield;}
    @View{Capture(trace);}
  )";
  CompiledScript             code;
  check(code.compile(types, source, functions, {}));
  VirtualMachine vm(&code);
  ScriptValue    result;
  vm.data = &result;
  vm.run();
  vm.call("Initialize");
  std::vector<double> values;
  for (int frame = 0; frame < 5; ++frame) {
    vm.call("MainLoop");
    vm.call("View");
    check(!vm.get_error() && result.has_data());
    values.push_back(result.as_real());
  }
  check(values[0] != values[1] && values[3] == values[4]);
  return values;
}

unsigned             scheduled{};
constexpr VmObserver order_probe{.order_active = []() noexcept {
  return true;
}, .order_mark_task = [](std::size_t, std::size_t) noexcept { ++scheduled; }};

auto empty_function_turns(TypeRegistry& types) -> void {
  Runtime runtime;
  runtime.options.mode = Jit::off;
  CompiledScript::Installation install{runtime, VmRuntimeHooks::observing<order_probe>(nullptr)};
  CompiledScript               code;
  constexpr std::string_view   source = R"(
    function Empty(first,second) {}
    @Once  { Empty(1,2); }
    @Twice { Empty(1,2); Empty(3,4); }
  )";
  check(code.compile(types, source, {}, {}));
  VirtualMachine vm{&code};
  vm.run();
  scheduled = 0;
  vm.call("Once");
  auto const once = std::exchange(scheduled, 0u);
  vm.call("Twice");
  check(!vm.get_error() && scheduled == once + 3);
}

unsigned             native_steps{};
constexpr VmObserver scalar_probe{.profiling_active = []() noexcept { return true; }, .detail_enabled = []() noexcept {
  return true;
}, .op_enabled = [](void*) noexcept { return true; }, .native_step = [](void*, unsigned) noexcept { ++native_steps; }};

void scalar_regions(TypeRegistry& types, Jit mode) {
  Runtime runtime;
  runtime.options.mode = mode;
  CompiledScript::Installation install(runtime, VmRuntimeHooks::observing<scalar_probe>(nullptr));
  NativeFunction               reenter{"Reenter", [](VirtualMachine* machine, int, ScriptValue const*) -> ScriptValue {
    machine->call("Nested");
    return {};
  }, 0};
  constexpr std::string_view   source = R"(
    let x=-1.5;let y=2;let changed=0;
    let a=[1,2,3];let copy=a;
    let n=length(a);
    let z=x+(y+(x+(y+(x%y))));
    let t=truncate(x)+trunc(x)+round(x)+floor(x)+ceil(x)+absolute(x);
    let m=modc(x,y);
    let neg=(-4)%y;
    let negDiv=y%(-2);
    assert(z==1.5 && n==3 && t==-4.5 && m==-1.5 && neg==2 && negDiv==-2,"scalar ABI");
    @Calc {
      n=length(a);
      z=x+(y+(x+(y+(x%y))));
      t=truncate(x)+trunc(x)+round(x)+floor(x)+ceil(x)+absolute(x);
      m=modc(x,y);
      assert(z==1.5 && n==3 && t==-4.5 && m==-1.5,"native results");
    }
    @Reset { n=0; z=0; t=0; m=0; }
    @Nested { changed+=1;copy[0]=7; }
    task Child(k){
      let first=trunc(k);
      yield;
      let next=ceil(k);
      assert(first==-1 && next==-1 && a[0]==1 && copy[0]==7,"suspension");
      changed+=1;
    }
    @Initialize { Child(x); Reenter(); }
    @MainLoop { yield; }
    @Check { assert(changed==2,"reentry"); }
  )";
  CompiledScript               code;
  check(code.compile(types, source, std::span(&reenter, 1), {}));
  VirtualMachine vm(&code);
  vm.run();
  check(!vm.get_error());
  vm.call("Reset");
  check(!vm.get_error());
  native_steps = 0;
  vm.call("Calc");
  check(!vm.get_error());
  check((native_steps != 0) == (mode == Jit::sync));
  for (auto event: {"Initialize", "MainLoop", "Check"}) {
    vm.call(event);
    check(!vm.get_error());
  }
  // Check a failing length after a committed scalar write in the same region.
  constexpr std::string_view invalid = "let x=1.5; let n=2;\n@Try {\n x=ceil(x);\n n=length(x);\n Capture(n);}";
  CompiledScript             guarded;
  check(guarded.compile(types, invalid, functions, {}));
  VirtualMachine fault(&guarded);
  ScriptValue    captured;
  fault.data = &captured;
  fault.run();
  check(!fault.get_error());
  fault.call("Try");
  check(!fault.get_error() && captured.has_data() && captured.as_real() == 0.);

  for (auto bad: {"let a=[1];\nlet n=ceil(a[1]);\nCapture(n);", "let v=1;let n=trunc(v);\nn=\"bad\";\nCapture(n);"}) {
    CompiledScript reject;
    check(reject.compile(types, std::string_view(bad), functions, {}));
    ScriptValue    result;
    VirtualMachine machine(&reject);
    machine.data = &result;
    machine.run();
    check(machine.get_error() && machine.get_error_line() == 2 && !result.has_data());
  }
}

void checked_operands(TypeRegistry& types, Jit mode) {
  VmRuntimeHooks hooks;
  hooks.object_leaf = [](NumericBinding id, void* owner, double const* args, engine::world::SlotGuard*, unsigned) {
    check(id == NumericBinding::deleted);
    ++*static_cast<unsigned*>(owner);
    return args[0] == 0. ? 1. : 0.;
  };
  Runtime runtime;
  runtime.options.mode = mode;
  CompiledScript::Installation install(runtime, hooks);
  NativeFunction               deleted{"Deleted", [](VirtualMachine* vm, int, ScriptValue const* args) -> ScriptValue {
    ++*static_cast<unsigned*>(vm->data);
    return {vm->get_engine()->get_boolean_type(), args->as_real() == 0.};
  }, 1, NumericBinding::deleted};
  constexpr std::string_view   source = R"(
    let a=[[1],[2]]; let n=1; let copy=a[n]; copy[0]=8;
    assert(a[n][0]==2 && copy[0]==8,"nested ownership");
    let s="xyz"; assert(s[n]==s[1],"subscript");
    let live=1; let dead=0;
    assert(Deleted(dead) || Deleted(live),"skip or");
    assert(!Deleted(live) && Deleted(dead),"take and");
    assert(!(Deleted(live) && Deleted(dead)),"skip and");
  )";
  CompiledScript               code;
  check(code.compile(types, source, std::span(&deleted, 1), {}));
  unsigned       calls{};
  VirtualMachine vm(&code);
  vm.data = &calls;
  vm.run();
  check(!vm.get_error() && calls == 4);
  for (auto index: {"-1", "2"}) {
    CompiledScript bad;
    auto           program = std::format("let a=[1,2]; let i={};\nCapture(a[i]);", index);
    check(bad.compile(types, program, functions, {}));
    VirtualMachine invalid(&bad);
    ScriptValue    result;
    invalid.data = &result;
    invalid.run();
    check(invalid.get_error() && invalid.get_error_line() == 2 && !result.has_data());
  }
}

void vertex_writes(TypeRegistry& types, bool native) {
  struct State {
    std::vector<double> writes;

    void record(double const* args) { writes.push_back(args[0] * 10 + args[1]); }
  };

  VmRuntimeHooks hooks;
  hooks.object_leaf = [](NumericBinding id, void* owner, double const* args, engine::world::SlotGuard*, unsigned) {
    check(id == NumericBinding::vertex);
    static_cast<State*>(owner)->record(args);
    return 0.;
  };
  NativeFunction write{
    "ObjPrim_SetVertexPosition", [](VirtualMachine* vm, int, ScriptValue const* args) -> ScriptValue {
    static_cast<State*>(vm->data)->writes.push_back(10 * args[0].as_real() + args[1].as_real());
    return {};
  }, 5, NumericBinding::vertex
  };
  Runtime runtime;
  runtime.options.mode = native ? Jit::sync : Jit::off;
  CompiledScript::Installation install(runtime, hooks);
  for (bool same: {true, false}) {
    auto           source = std::string("let p=2;let q=3;ascent(i in 0..8){ObjPrim_SetVertexPosition(p,0,i,0,0);")
                          + "ObjPrim_SetVertexPosition("
                          + (same ? "p" : "q")
                          + ",1,i,0,0);}";
    CompiledScript code;
    check(code.compile(types, source, std::span(&write, 1), {}));
    State          state;
    VirtualMachine vm(&code);
    vm.data = &state;
    vm.run();
    check(!vm.get_error() && state.writes.size() == 16);
    for (unsigned i = 0; i < 16; i += 2) check(state.writes[i] == 20 && state.writes[i + 1] == (same ? 21 : 31));
  }
}

void ordered_writes(TypeRegistry& types) {
  struct Writer {
    VirtualMachine*     vm{};
    std::vector<double> writes;

    void write(double n) {
      writes.push_back(n);
      if (n < 0) vm->raise_error(L"write failed");
    }
  };

  NativeFunction write{"Write", [](VirtualMachine* vm, int, ScriptValue const* values) -> ScriptValue {
    static_cast<Writer*>(vm->data)->write(values[0].as_real());
    return {};
  }, 1, Leaf{}};
  write.effects = {Domain::geometry, Domain::geometry};
  write.direct  = [](void* data, double const* values) {
    static_cast<Writer*>(data)->write(values[0]);
    return 0.;
  };
  constexpr std::string_view src = R"(ascent(i in 0 .. 4){ Write(i); Write(i); }
Write(4);
Write(-1);
Write(6);)";
  CompiledScript             code;
  check(code.compile(types, src, std::span(&write, 1), {}));
  VirtualMachine vm(&code);
  Writer         state{&vm, {}};
  vm.data = &state;
  vm.run();
  check(vm.get_error() && vm.get_error_line() == 3);
  check(state.writes == std::vector<double>{0., 0., 1., 1., 2., 2., 3., 3., 4., -1.});
}

void conversions(TypeRegistry& types) {
  auto number = [&](std::wstring const& text) { return ScriptValue(types.get_string_type(), text).as_real(); };
  check(number(L" \t\n\r\f\v-12.75units") == -12.75);
  check(number(L"+.5e+2!") == 50 && number(L"3.25e-") == 3.25);
  check(number(L"+0x1.8p1") == 3 && number(L"1,5") == 1);
  check(number(L"") == 0 && number(L"  ") == 0 && number(L"+-4") == 0 && number(L"x12") == 0);
  check(number(L"1e9999") == 0 && number(L"inf") == 0 && number(L"NaN") == 0);
}

void lexical(TypeRegistry& types) {
  auto identifier = [&](std::string_view source) {
    CompiledScript code;
    check(code.compile(types, source, functions, {}, {}));
    ScriptValue    value;
    VirtualMachine vm(&code);
    vm.data = &value;
    vm.run();
    check(!vm.get_error() && value.has_data() && value.as_real() == 12.5);
  };
  constexpr std::u16string_view wide = u"\ufefflet 変数_1 = 12.5; Capture(変数_1);";
  identifier({reinterpret_cast<char const*>(wide.data()), wide.size() * sizeof(char16_t)});
  identifier("let \x83\x41_1 = 12.5; Capture(\x83\x41_1);");
  // CP932 double-byte characters whose trail looks like an escape before a closing quote.
  for (auto const& [source, expected]: std::array{
         std::pair{   R"(Capture("a\"b");)",   L"a\"b"},
         std::pair{"Capture(\"\x83\x5c\");", L"\u30bd"},
         std::pair{"Capture(\"\x95\x5c\");", L"\u8868"}
  }) {
    CompiledScript code;
    check(code.compile(types, std::string_view(source), functions));
    ScriptValue    result;
    VirtualMachine vm(&code);
    vm.data = &result;
    vm.run();
    check(!vm.get_error() && result.has_data() && result.as_string() == expected);
  }
  auto reject = [&](std::string_view source, DialectProfile profile, std::wstring_view msg) {
    CompiledScript code;
    check(!code.compile(types, source, functions, {}, profile));
    check(code.error() && code.error_message().contains(msg));
  };
  DialectProfile profile;
  profile.syntax.slash_comments = false;
  reject("// comment\nlet x=1;", profile, L"disabled");
  reject("/* comment */", profile, L"disabled");
  profile.syntax.include_directive = false;
  reject("#include \"a\"", profile, L"disabled");
  // The include scanner consumes pairs even when the legacy lexer rejects this literal.
  constexpr std::string_view trailing = R"(let x="foo\\";)";
  reject(trailing, {}, L"Unterminated string literal");
  LineMap lines;
  auto    read = [](std::wstring const&, std::optional<unsigned>) -> std::expected<IncludeInput, ReadError> {
    return std::unexpected(ReadError::missing);
  };
  auto identity = [](std::wstring path) { return path; };
  static_assert(std::is_empty_v<IncludeExpander>);
  auto expanded = IncludeExpander::expand({read, identity, identity, L"/"}, L"/main", trailing, lines, {}, {});
  check(expanded && expanded->dependencies.inputs.empty());
  constexpr std::string_view quoted = R"(let a='\"'; let b='\''; let c='"'; let path="Screenshots/" ~ "x";)";
  auto literals = IncludeExpander::expand({read, identity, identity, L"/"}, L"/main", quoted, lines, {}, {});
  check(literals && literals->dependencies.inputs.empty());
  CompiledScript verified;
  check(verified.compile(types, quoted, functions));
  constexpr std::string_view missing = "let c='\\\"';\n#include \"./missing\"\n";
  auto failure = IncludeExpander::expand({read, identity, identity, L"/"}, L"/main", missing, lines, {}, {});
  check(!failure && failure.error().line == 2 && failure.error().message.contains(L"missing"));
  constexpr std::string_view legacy    = "#include \"../../system/file\"\n#include \"./../system/file\"\n";
  constexpr std::string_view child     = "let child = 1;\n";
  auto const                 primary   = L"/game/menu/../../system/file";
  auto const                 secondary = L"/game/menu/../system/file";
  int                        attempts{};
  auto load = [&](std::wstring const& name, std::optional<unsigned>) -> std::expected<IncludeInput, ReadError> {
    ++attempts;
    if (name != secondary) return std::unexpected(ReadError::missing);
    return IncludeInput{IncludeExpander::normalize(child), 1, static_cast<unsigned>(child.size())};
  };
  auto result = IncludeExpander::expand({load, identity, identity, L"/"}, L"/game/menu/main", legacy, lines, {}, {});
  check(result && attempts == 2 && result->dependencies.inputs.size() == 1);
  check(result->dependencies.inputs.front().path == secondary);
  auto present = [&](std::wstring const& name, std::optional<unsigned>) -> std::expected<IncludeInput, ReadError> {
    if (name == primary) return std::unexpected(ReadError::encoding);
    return load(name, {});
  };
  check(!IncludeExpander::expand({present, identity, identity, L"/"}, L"/game/menu/main", legacy, lines, {}, {}));
  check(attempts == 2);
  // A non-leading "./" must not strip the first two characters, external owners
  // keep their own root for relative includes, and non-relative paths remain
  // anchored to module_directory rather than allowing absolute paths.
  constexpr std::string_view edge_includes = "#include \"目录./file.dnh\"\n#include \"./local.dnh\"\n";
  std::vector<std::wstring>  seen_paths;
  auto record_load = [&](std::wstring const& name, std::optional<unsigned>) -> std::expected<IncludeInput, ReadError> {
    seen_paths.push_back(name);
    return IncludeInput{IncludeExpander::normalize(child), 1, static_cast<unsigned>(child.size())};
  };
  auto edge_ok = IncludeExpander::expand(
    {record_load, identity, identity, L"C:/mod/"}, L"D:/外部/main.dnh", edge_includes, lines, {}, {}
  );
  check(edge_ok && seen_paths.size() == 2);
  check(seen_paths[0] == L"C:/mod/目录./file.dnh");
  check(seen_paths[1] == L"D:/外部/local.dnh");
  seen_paths.clear();
  auto abs_blocked = IncludeExpander::expand(
    {record_load, identity, identity, L"C:/mod/"}, L"C:/mod/main.dnh", "#include \"D:/绝/a.dnh\"\n", lines, {}, {}
  );
  check(abs_blocked && seen_paths.size() == 1 && seen_paths[0] == L"C:/mod/D:/绝/a.dnh");
}

void errors(TypeRegistry& types) {
  for (bool stop: {false, true}) {
    CompiledScript   code;
    std::string_view source = stop ? "Fail(1);Capture(1);" : "Fail(0);Capture(1);";
    check(code.compile(types, source, functions));
    ScriptValue    result;
    VirtualMachine vm(&code);
    vm.data = &result;
    vm.run();
    check(vm.get_error() && vm.get_error_message() == (stop ? L"terminate" : L"raise") && !result.has_data());
  }
}

struct EventTest {
  engine::world::Events<ScriptValue> events;
  ScriptValue                        result;

  auto send(VirtualMachine& vm, int type, std::span<ScriptValue const> args = {}) -> ScriptValue {
    return events.send(type, args, result, [&] { check(vm.notify_event(type, result)); }, true);
  }

  static auto notify(VirtualMachine* vm, int, ScriptValue const* args) -> ScriptValue {
    auto&      test   = *static_cast<EventTest*>(vm->data);
    bool const sync   = vm->synchronous_event();
    auto       result = test.send(*vm, static_cast<int>(args->as_int()), {args + 1, 1});
    check(sync == vm->synchronous_event());
    return result;
  }

  static auto unexpected(VirtualMachine*, int, ScriptValue const*) -> ScriptValue {
    check(false);
    return {};
  }

  static auto probe(VirtualMachine* vm, int, ScriptValue const*) -> ScriptValue {
    return ScriptValue(vm->get_engine()->get_boolean_type(), vm->synchronous_event());
  }
};

void event_storage() {
  engine::world::Events<int> events;
  int                        result = 99;
  std::array                 values{1, 2, 3, 4, 5, 6};
  check(
    events.send(
      1,
      values,
      result,
      [&] {
    check(events.args.data() == values.data());
    result = 77;
    check(
      events.send(
        2,
        events.args.subspan(1),
        result,
        [&] {
      check(events.args.data() == values.data() + 1);
      result = 55;
    },
        true
      )
      == 55
    );
    check(events.type == 1 && events.args.data() == values.data() && result == 77);
  },
      true
    )
    == 77
  );
  check(events.args.empty() && result == 99);
  events.send(3, values, result, [&] {
    events.send(4, events.args.subspan(1), result, [] {});
    check(events.args.size() == 5 && events.args.front() == 2);
    events.send(5, events.args.last(4), result, [] {});
    check(events.args.front() == 3 && events.args.back() == 6);
    events.send(6, events.args.last(2), result, [] {});
  });
  check(events.type == 0 && events.args.size() == 2 && events.args.front() == 5 && result == 99);
  auto profile                         = DialectProfile::ph3sx_default();
  auto key                             = profile.fingerprint();
  profile.semantics.restore_event_args = false;
  check(key != profile.fingerprint());
  check(!DialectProfile::dnh_012m_default().semantics.restore_event_args);
}

void event_routes(TypeRegistry& types, fs::path const& directory) {
  std::array api{
    NativeFunction{"GetEventType", EventTest::unexpected, 0},
    NativeFunction{"GetEventArgument", EventTest::unexpected, 1},
    NativeFunction{"GetEventArgumentCount", EventTest::unexpected, 0},
    NativeFunction{"SetScriptResult", EventTest::unexpected, 1},
    NativeFunction{"NotifyEventOwn", EventTest::notify, 2},
    NativeFunction{"Sync", EventTest::probe, 0, Leaf{}},
    NativeFunction{"Fail", fail, 1, Leaf{}},
    dx_constant<2048>("EV_USER")
  };
  api[5].effects                     = {};
  api[6].effects                     = {};
  constexpr std::string_view source  = R"(
    let resumed = 0;
    task Spawn() { yield; resumed = 42; }
    function Helper() { Spawn(); }
    @MainLoop { yield; }
    @Event {
      alternative(GetEventType())
      case(1) { SetScriptResult(9007199254740993i); }
      case(2) { SetScriptResult("literal"); }
      case(3) { SetScriptResult(Sync()); }
      case(4) { yield; SetScriptResult(Sync()); }
      case(5) { Helper(); SetScriptResult(Sync()); }
      case(6) { SetScriptResult(resumed); }
      case(7) { SetScriptResult(NotifyEventOwn(8, "outer")); }
      case(8) { SetScriptResult(NotifyEventOwn(9, "inner")); }
      case(9) { SetScriptResult([[GetEventArgument(0)],["ok"]]); }
      case(10) { SetScriptResult(NotifyEventOwn(4, 0)); }
      case(11) { yield; SetScriptResult(NotifyEventOwn(3, 0)); }
      case(12) { SetScriptResult(GetEventArgumentCount()); }
      case(13) { SetScriptResult(GetEventArgument(2)); }
      case(14) { SetScriptResult(NotifyEventOwn(15, GetEventArgument(0))); }
      case(15) { Fail(GetEventArgument(0)); }
      case(EV_USER+21) { SetScriptResult(GetEventArgument(0.9999999)); }
    }
  )";
  auto const                 profile = DialectProfile::zlabel_default();
  for (int pass{}; pass < 4; ++pass) {
    engine::jobs::JobSystem jobs;
    Runtime                 runtime;
    runtime.options.mode = pass == 0 ? Jit::off : pass == 2 ? Jit::async : Jit::sync;
    if (pass == 2) {
      check(jobs.start().has_value());
      runtime.options.jobs = &jobs;
    }
    CompiledScript::Installation install(runtime);
    CompiledScript               code;
    Cache                        cache{directory.wstring(), 4169};
    cache.manifest = pass == 3;
    check(code.compile(types, pass == 3 ? std::string_view{} : source, api, cache, profile));
    auto const& router = code.subscribed_events();
    check(router.enabled && !router.dynamic_fallback && router.arms.size() == 16);
    check(!code.accepts_wildcard_events() && !code.handles_event(-1) && code.handles_event(9));
    check(router.find(1)->const_literal != ~0u && router.find(2)->const_literal != ~0u);
    check(!router.find(3)->may_yield && router.find(4)->may_yield && router.find(5)->spawns_task);
    check(router.find(10)->may_yield && !router.find(10)->spawns_task);
    EventTest      state;
    VirtualMachine vm(&code);
    vm.data = &state;
    vm.bind_events(state.events, state.result);
    vm.run();
    check(!vm.notify_event(999, state.result));
    std::array args{ScriptValue::integer(71), ScriptValue::integer(36)};
    check(code.handles_event(2069) && state.send(vm, 2069, args).as_int() == 36);
    for (int n{}; n < 16; ++n) {
      check(state.send(vm, 1).as_int() == 9007199254740993LL);
      check(state.send(vm, 2).as_string() == L"literal");
      check(state.send(vm, 3).as_boolean());
      check(!state.send(vm, 4).as_boolean());
      check(!state.send(vm, 10).as_boolean() && state.send(vm, 11).as_boolean());
      auto nested = state.send(vm, 7);
      check(nested.index_as_array(0).index_as_array(0).as_string() == L"inner");
      check(nested.index_as_array(1).index_as_array(0).as_string() == L"ok");
      if (pass == 2 && n == 8) jobs.stop();
    }
    check(!state.send(vm, 5).as_boolean() && vm.get_thread_count() == 2);
    vm.call("MainLoop");
    check(state.send(vm, 6).as_int() == 42 && vm.get_thread_count() == 1);
    check(state.send(vm, 12).is_integer() && !vm.get_error());
    state.send(vm, 13);
    check(vm.get_error() && vm.get_error_message() == L"Invalid script argument index");
    for (int stop: {0, 1}) {
      VirtualMachine failed(&code);
      failed.data = &state;
      failed.bind_events(state.events, state.result);
      failed.run();
      auto arg = ScriptValue::integer(stop);
      state.send(failed, 14, {&arg, 1});
      check(failed.get_error() && failed.get_error_message() == (stop ? L"terminate" : L"raise"));
      check(!failed.synchronous_event() && state.events.args.empty() && failed.get_thread_count() == 1);
    }
  }
  CompiledScript empty_default;
  check(empty_default.compile(types, "@Event{alternative(GetEventType()) case(1){} others{}}", api, {}, profile));
  check(empty_default.subscribed_events().enabled && empty_default.accepts_wildcard_events());
  for (std::string_view src:
       {"@Event{alternative(GetEventType()) case(1.25){SetScriptResult(1);}}",
        "@Event{alternative(GetEventType()) case(1){SetScriptResult(1);} SetScriptResult(2);}",
        "@Event{alternative(GetEventType()) case(1){SetScriptResult(1);} case(Sync()){SetScriptResult(2);}}",
        "@Event{alternative(GetEventArgument(0)) case(1){SetScriptResult(1);}}"}) {
    CompiledScript dynamic;
    check(dynamic.compile(types, src, api, {}, profile));
    check(dynamic.subscribed_events().dynamic_fallback && dynamic.accepts_wildcard_events());
  }
}

void nested_events(TypeRegistry& types, Jit mode) {
  Runtime runtime;
  runtime.options.mode = mode;
  CompiledScript::Installation install(runtime);
  auto                         enter = [](VirtualMachine* vm, int, ScriptValue const*) -> ScriptValue {
    vm->notify();
    return ScriptValue(vm->get_engine()->get_real_type(), 7.);
  };
  std::array bindings{
    NativeFunction{   "Fail",    fail, 1},
    NativeFunction{"Capture", capture, 1},
    NativeFunction{  "Enter",   enter, 0}
  };
  // A notification can interrupt run() before the first external call().
  // The nested yield must still visit the waiting task in normal order.
  CompiledScript startup;
  check(startup.compile(
    types,
    R"(
    let log = 0;
    task Child() { yield; log = log * 10 + 2; }
    function Start() { Child(); let n = Enter(); Capture(log * 10 + n); }
    @Event { log = 1; yield; log = log * 10 + 3; }
    Start();
  )",
    bindings
  ));
  {
    ScriptValue    result;
    VirtualMachine vm(&startup);
    vm.data = &result;
    vm.run();
    check(!vm.get_error() && result.as_int() == 1237 && vm.get_thread_count() == 1);
  }

  // A void Woo broadcast retains its queue position after committing the
  // sender's arguments. A result-bearing notification must resume the sender.
  std::array notify{
    NativeFunction{"NotifyEventAll",   enter, 0},
    NativeFunction{       "Capture", capture, 1}
  };
  for (auto profile: {DialectProfile::ph3_woo_default(), DialectProfile::zlabel_default()}) {
    CompiledScript queue;
    check(queue.compile(
      types,
      R"(
      let log = 0;
      task First() { NotifyEventAll(); log = log * 10 + 1; yield; }
      task Second() { log = 2; yield; log = log * 10 + 3; yield; }
      @Event { Second(); }
      @Start { First(); Capture(log); }
      @Verify { Capture(log); }
    )",
      notify,
      {},
      profile
    ));
    ScriptValue    result;
    VirtualMachine vm(&queue);
    vm.data = &result;
    vm.run();
    vm.call("Start");
    // Woo resumes Start during delivery. Its old queue slot runs Second again
    // after Start's final statement, before the next external call.
    check(!vm.get_error() && result.as_int() == (profile.active == Dialect::ph3_woo ? 2 : 213));
    vm.call("Verify");
    check(!vm.get_error() && result.as_int() == (profile.active == Dialect::ph3_woo ? 23 : 213));
  }

  // Road04 is entered by a task created inside MainLoop. The task
  // immediately runs to its first yield. MainLoop's own yield revisits
  // it in the same tick, both with and without the Woo broadcast.
  for (auto announce: {false, true}) {
    std::array road_api{
      NativeFunction{"NotifyEventAll",   enter, 2},
      NativeFunction{       "Capture", capture, 1}
    };
    auto source = std::string{R"(
      let frame = 0;
      let step = 0;
      function FrameWait(n) { loop(n) { yield; } }
      function Road04() {
    )"};
    if (announce) source += "NotifyEventAll(1000002, [1,0]);";
    source += R"(
        FrameWait(90);
        step = 1;
        FrameWait(80);
        step = 2;
      }
      task Practice() { Road04(); }
      task StageMain() { if (frame == 60) { Practice(); } }
      @Event { }
      @MainLoop { StageMain(); frame++; yield; Capture(step); }
    )";
    CompiledScript road;
    check(road.compile(types, source, road_api, {}, DialectProfile::ph3_woo_default()));
    ScriptValue    result;
    VirtualMachine machine{&road};
    machine.data = &result;
    machine.run();
    // Independent countdown of scheduler visits. The last visit exits
    // the first loop and reaches the next wait in the same dispatch.
    auto remaining = 90;
    auto expected  = 0;
    for (auto tick = 0; tick <= 230; ++tick) {
      auto visits = tick < 60 ? 0 : tick == 60 ? 2 : 1;
      while (visits-- > 0 && expected < 2) {
        if (!remaining) {
          ++expected;
          remaining = 80;
        }
        --remaining;
      }
      machine.call("MainLoop");
      check(!machine.get_error() && result.as_int() == expected);
    }
    check(expected == 2 && machine.get_thread_count() == 1);
  }

  CompiledScript code;
  check(code.compile(
    types,
    R"(
    let depth = 0; let stop = 0;
    function Nested() { let saved = [[1,2],[3,4]]; Enter(); Capture(saved); }
    @Raise { Nested(); Capture(2); }
    @Terminate { stop = 1; Nested(); Capture(3); }
    @Event { depth += 1; if(depth < 3) { Nested(); } else { Fail(stop); } Capture(4); }
  )",
    bindings
  ));
  for (auto stop: {false, true}) {
    ScriptValue    result;
    VirtualMachine vm(&code);
    vm.data = &result;
    vm.run();
    vm.call(stop ? "Terminate" : "Raise");
    check(vm.get_error() && vm.get_error_message() == (stop ? L"terminate" : L"raise"));
    check(!result.has_data() && vm.get_thread_count() == 1);
  }
}

auto conditional_includes(TypeRegistry& types) -> void {
  constexpr std::string_view root  = "#define ROOT 1\r\n"
                                     "#ifdef _DNH_PH3SX_\r\n"
                                     "\r\n"
                                     "  #ifndef OMIT\r\n"
                                     "  #include \"./child\"\r\n"
                                     "  #else\r\n"
                                     "    #define LEAK\r\n"
                                     "    #ifndef MISSING\r\n"
                                     "    #include \"missing\"\r\n"
                                     "    #endif\r\n"
                                     "  #endif\r\n"
                                     "#else\r\n"
                                     "  #include \"missing\"\r\n"
                                     "#endif\r\n"
                                     "#ifdef CHILD\r\n"
                                     "Capture(value);\r\n"
                                     "#endif\r\n"
                                     "#ifdef LEAK\r\n"
                                     "#include \"missing\"\r\n"
                                     "#endif";
  std::string_view           child = "#ifndef ROOT\n"
                                     "#include \"missing\"\n"
                                     "#else\n"
                                     "#define CHILD\n"
                                     "#ifdef _DNH_PH3SX_ZLABEL_\n"
                                     "#ifdef _DNH_ZLABEL_\n"
                                     "let value = 42;\n"
                                     "#endif\n"
                                     "#else\n"
                                     "#ifndef _DNH_ZLABEL_\n"
                                     "let value = 17;\n"
                                     "#endif\n"
                                     "#endif\n"
                                     "#endif";
  LineMap                    lines{};
  int                        reads{};
  auto read = [&](std::wstring const& path, std::optional<unsigned>) -> std::expected<IncludeInput, ReadError> {
    ++reads;
    if (path != L"/child") return std::unexpected(ReadError::missing);
    return IncludeInput{
      .normalized = IncludeExpander::normalize(child), .digest = 1, .size = static_cast<unsigned>(child.size())
    };
  };
  auto identity = [](std::wstring path) { return path; };
  auto expand   = [&](std::string_view source, DialectProfile profile, IncludeScope scope = IncludeScope::global) {
    reads = 0;
    return IncludeExpander::expand(
      {read, identity, identity, L"/"}, L"/main", source, lines, {}, profile, false, false, scope
    );
  };
  for (auto profile: {DialectProfile::ph3sx_default(), DialectProfile::zlabel_default()}) {
    constexpr std::string_view scoped =
      "#ifdef SCRIPT_PACKAGE\nlet p = 1;\n#endif\n#ifdef SCRIPT_STAGE\nlet s = 2;\n#endif";
    auto const package = expand(scoped, profile, IncludeScope::package);
    auto const stage   = expand(scoped, profile, IncludeScope::stage);
    auto const global  = expand(scoped, profile);
    check(package && stage && global && package->seed != stage->seed && stage->seed != global->seed);
    check(
      error_source(package->source, 2) == L"let p = 1;"
      && error_source(package->source, 5).find_first_not_of(L' ') == std::wstring::npos
    );
    check(
      error_source(stage->source, 5) == L"let s = 2;"
      && error_source(stage->source, 2).find_first_not_of(L' ') == std::wstring::npos
    );
    auto const expanded = expand(root, profile);
    check(expanded && reads == 1 && expanded->root_lines == 20 && expanded->dependencies.inputs.size() == 1);
    auto const& source   = expanded->source;
    auto const  label    = profile.active == Dialect::zlabel;
    auto const  selected = label ? 11 : 15;
    check(error_source(source, 3).empty());
    check(error_source(source, selected) == (label ? L"let value = 42;" : L"let value = 17;"));
    check(error_source(source, label ? 15 : 11).find_first_not_of(L' ') == std::wstring::npos);
    check(error_source(source, 29) == L"Capture(value);");
    auto const included = lines.lookup(selected);
    check(included.path == L"/child" && included.line_start_original + selected - included.line_start == selected - 4);
    auto const tail = lines.lookup(29);
    check(tail.path == L"/main" && tail.line_start_original + 29 - tail.line_start == 16);
    CompiledScript code{};
    check(code.compile(types, source, functions, {}, profile));
    ScriptValue    result{};
    VirtualMachine vm{&code};
    vm.data = &result;
    vm.run();
    check(!vm.get_error() && result.as_int() == (label ? 42 : 17));

    auto const clean =
      expand("/*\n#ifdef BAD\n*/\nlet s = \"#else\";\n#ifdef CHILD\n#include \"missing\"\n#endif", profile);
    check(clean && reads == 0);
    auto const skipped = expand("#ifdef NEVER /* disabled */\n\"invalid\n#include invalid\n#endif", profile);
    check(skipped && reads == 0);
    for (auto bad: {"#else", "#endif", "#ifdef", "#ifndef X\n#else\n#else\n#endif", "#ifdef X\n"}) {
      auto const failure = expand(bad, profile);
      check(!failure && failure.error().line > 0);
    }
  }
  auto const classic = expand("#ifdef _DNH_PH3SX_\n#include \"missing\"\n#endif", {});
  check(!classic && reads == 1 && classic.error().line == 2);
  child          = "#ifndef UNDEFINED\nlet x = 1;";
  auto const bad = expand("\n#include \"./child\"\n", DialectProfile::ph3sx_default());
  check(!bad && bad.error().line == 2 && lines.path_at(2) == L"/child");
}

auto frontend_scopes(TypeRegistry& types) -> void {
  for (auto profile:
       {DialectProfile::ph3_woo_default(),
        DialectProfile::dnh_012m_default(),
        DialectProfile::ph3sx_default(),
        DialectProfile::zlabel_default()}) {
    auto run = [&](std::string_view source, int expected) {
      CompiledScript code{};
      check(code.compile(types, source, functions, {}, profile));
      ScriptValue    result{};
      VirtualMachine vm{&code};
      vm.data = &result;
      vm.run();
      check(!vm.get_error() && result.as_int() == expected);
    };
    run(
      "let length = 17; let Arity = 25; let add = 0; function Total(){return length + Arity + add;} Capture(Total());",
      42
    );
    run(
      R"(
      function Outer(){
        function Arity(){return 19;}
        function add(a,b){return 22;}
        return Arity() + add(0,0) + 1;
      }
      Capture(Outer());
    )",
      42
    );
    if (profile.semantics.typed_int64)
      run(
        R"(
        int n=0;
        loop(3){for(int j=0; j<5; j++){if(j==1){continue;} if(j==3){break;} n++;}}
        Capture(n);
      )",
        6
      );
    if (profile.semantics.typed_int64) {
      run(
        R"(
        function<int> Local() { let result = 10; return result + 1.5; }
        function<int> Param(int result) { return result + 3; }
        function Nested() { if (true) { int result = 20; return result + 1; } return 0; }
        Capture(Local() + Param(7) + Nested());
      )",
        42
      );
    } else {
      run("function Legacy(x){result = x + 1;} Capture(Legacy(41));", 42);
      run(R"(let n=0; loop("2"){n++;} loop(1.5){n++;} Capture(n);)", 4);
      run("function Outer(x){function Inner(){return x+1;} return Inner();} Capture(Outer(41));", 42);
    }
    for (auto source:
         {"function length(a,b){return a;}",
          "function Arity(){return 1;}",
          "let clash = 1; function clash(){return 2;}",
          "function clash(){return 2;} let clash = 1;",
          "function Outer(){let clash = 1; task clash(){} return clash;}"}) {
      CompiledScript code{};
      check(!code.compile(types, std::string_view{source}, functions, {}, profile));
      auto const& diagnostic = code.error_message();
      check(diagnostic.contains(L"Duplicate") || diagnostic.contains(L"same name") || diagnostic.contains(L"overload"));
    }
  }
}

void utf16_include_owner() {
  auto const woo                                   = DialectProfile::ph3_woo_default();
  auto       strict                                = woo;
  strict.semantics.legacy_utf16_include_line_count = false;
  check(woo.fingerprint() != strict.fingerprint());
  check(!DialectProfile::dnh_012m_default().semantics.legacy_utf16_include_line_count);
  check(!DialectProfile::ph3sx_default().semantics.legacy_utf16_include_line_count);
  std::string const root{"#include \"./enm/lib_Control.dnh\"\n"};
  auto const        wide = IncludeExpander::normalize(root);
  std::string const control =
    std::string(19, '\n')
    + "#include \"./../img/stg/01_enmback.dnh\"\n#include \"./../img/stg/02_enmback.dnh\"\n"
      "#include \"./../stg/03_enmback.dnh\"\n#include \"./../img/stg/04_enmback.dnh\"\nlet tail = 1;";
  auto const                          second = engine::text::to_codepage(*engine::text::from_utf8("//　木霊背景"), 932);
  std::map<std::wstring, std::string> files{
    {   L"/enm/lib_Control.dnh",     control},
    {L"/img/stg/01_enmback.dnh",  "// first"},
    {L"/img/stg/02_enmback.dnh",      second},
    {L"/img/stg/03_enmback.dnh",  "// third"},
    {L"/img/stg/04_enmback.dnh", "// fourth"}
  };
  bool                      child_utf16{}, broken{};
  std::vector<std::wstring> reads;
  auto load = [&](std::wstring const& path, std::optional<unsigned>) -> std::expected<IncludeInput, ReadError> {
    reads.push_back(path);
    if (broken && path == L"/stg/03_enmback.dnh") return std::unexpected(ReadError::encoding);
    auto it = files.find(path);
    if (it == files.end()) return std::unexpected(ReadError::missing);
    return IncludeInput{
      .normalized   = IncludeExpander::normalize(it->second),
      .digest       = 1,
      .size         = static_cast<unsigned>(it->second.size()),
      .utf16_source = child_utf16 && it->second == control
    };
  };
  auto    canonical = [](std::wstring path) { return fs::path(path).lexically_normal().generic_wstring(); };
  LineMap lines;
  auto    expand = [&](std::span<char const> source, DialectProfile profile, Cache cache = {}) {
    reads.clear();
    return IncludeExpander::expand({load, canonical, canonical, L"/"}, L"/root", source, lines, cache, profile);
  };
  auto dir = fs::temp_directory_path() / std::format("dnc-include-{}", std::random_device{}());
  check(fs::create_directory(dir));
  Cache cache{.directory = dir.wstring() + L"/"};
  auto  result = expand(wide, woo, cache);
  check(result && result->used_fallback && !result->manifest_hit && fs::is_empty(dir));
  check(fs::remove(dir));
  check(ranges::contains(reads, std::wstring{L"/img/stg/03_enmback.dnh"}));
  check(ranges::contains(reads, std::wstring{L"/img/stg/04_enmback.dnh"}));
  auto const tail = lines.lookup(24);
  check(tail.path == L"/enm/lib_Control.dnh" && tail.line_start_original + 24 - tail.line_start == 24);
  check(!expand(root, woo) && !expand(wide, strict));
  child_utf16 = true;
  check(expand(root, woo).has_value());
  child_utf16 = false;
  broken      = true;
  check(!expand(wide, woo) && reads.back() == L"/stg/03_enmback.dnh");
  broken                        = false;
  files[L"/stg/03_enmback.dnh"] = "// preferred";
  auto preferred                = expand(wide, woo);
  check(
    preferred && !preferred->used_fallback && !ranges::contains(reads, std::wstring{L"/img/stg/03_enmback.dnh"})
  );
  files.erase(L"/stg/03_enmback.dnh");
  files.erase(L"/img/stg/03_enmback.dnh");
  auto missing = expand(wide, woo);
  check(!missing && missing.error().line == 22 && missing.error().message.contains(L"[/stg/03_enmback.dnh]"));
  check(reads.back() == L"/img/stg/03_enmback.dnh");
  auto& body = files.at(L"/enm/lib_Control.dnh");
  body.replace(body.find("03_enmback"), 2, "01");
  auto duplicate = expand(wide, woo);
  check(duplicate && duplicate->dependencies.inputs.size() == 4);
  std::println("UTF-16 include fallback, ownership, precedence, isolation and errors passed");
}
}  // namespace

namespace {
void zlabel_literal_execution(TypeRegistry& types) {
  constexpr std::string_view source = R"(
    function MinPair(a, b) { return a < b ? a : b; }
    @Verify {
      assert(typeof(0) == 2 && typeof(1) == 2 && typeof(0i) == 1 && typeof(0x10) == 1 && typeof(0b101) == 1, "types");
      assert(12.75i == 12i && 2e3i == 2i && 9223372036854775807i == 0x7fff_ffff_ffff_ffff, "i suffix");
      let alpha = 0;
      let inc = 1 / 60;
      alpha = MinPair(alpha + inc, 1);
      assert(alpha > 0.016 && alpha < 0.017 && typeof(alpha) == 2, "let alpha float");
      let scroll = 0;
      scroll += 0.4;
      assert(scroll == 0.4 && typeof(scroll) == 2, "let scroll float");
      let floor_alpha = -60;
      floor_alpha = MinPair(floor_alpha + 1.5, 120);
      assert(floor_alpha == -58.5, "let negative floor alpha");
      int strict_i = 0;
      strict_i = 3.75;
      assert(strict_i == 3i && typeof(strict_i) == 1, "explicit int still truncates");
      // TCL's power drain reaches level zero before its option task exits.
      let level = trunc(93 / 100);
      let offsets = [[11], [22], [33], [44]];
      ascent (i in 0 .. 4) {
        assert(offsets[level - 1][i % level] == 44, "zero power option");
      }
      let wide = 0x4000_0000_0000_0000;
      assert(wide + 3i - wide == 3i && typeof(wide + 3i) == 1, "64-bit base literal");
      assert(offsets[wide + 1i][0] == 22 && offsets[wide - 1i][0] == 44, "signed index width");
      let flags = 0b101f + 0o10f;
      assert(flags == 13.0 && typeof(flags) == 2, "base float suffix");
    }
  )";
  CompiledScript             code;
  if (!code.compile(types, source, functions, {}, DialectProfile::zlabel_default())) {
    std::println("zlabel compile {} {}", code.error_line(), engine::text::to_utf8(code.error_message()).value_or(""));
    check(false);
  }
  VirtualMachine vm{&code};
  vm.run();
  vm.call("Verify");
  if (vm.get_error())
    std::println(
      "zlabel runtime {} {}", vm.get_error_line(), engine::text::to_utf8(vm.get_error_message()).value_or("")
    );
  check(!vm.get_error());
}

void typed_execution(TypeRegistry& types, DialectProfile profile, Cache cache = {}) {
  constexpr std::string_view source = R"(
    const int hi = 0x7fff_ffff_ffff_ffff, lo = 0x8000_0000_0000_0000;
    int wide = (1 << 60) + 3, total = 0;
    function<int> Plus(int a, int b) { return a + b; }
    function Plus(int a) { return a + 1; }
    function Trap() { Fail(0); return true; }
    @Verify {
      real[] legacy = [1, 2]; real half = legacy[0] / 2;
      assert(half == 0.5 && typeof(legacy[1]) == 2, "early sx declarations");
      let real = 0b101f + 0o10f;
      assert(real == 13.0 && typeof(real) == 2 && 0xff == 255 && 0x10f == 271 && typeof(0x10f) == 1 && 0x7f == 127 && 0x0f == 15, "base suffix");
      assert(12.75i == 12 && 2e3i == 2 && 9223372036854775808 == hi, "integer literal");
      assert(typeof([]) == 16 && typeof("") == 64, "null array");
      let exact = [9007199254740993, 9007199254740995];
      assert(exact[1] == 9007199254740995 && typeof(exact[0]) == 1, "folded int array");
      if (true) let branchValue = 1; else let branchValue = 2;
      loop(1) let branchValue = 3;
      while(false) let branchValue = 4;
      times(1) let branchValue = 5;
      for(int iter = 0; iter < 1; iter++) let branchValue = 6;
      ascent(j in 0..1) let branchValue = 7;
      descent(j in 0..1) let branchValue = 8;
      int trips = 0;
      loop(2.8) trips++;
      loop("2") trips++;
      assert(trips == 4, "loop count");
      let scalar = 1; scalar = 3.75;
      let converted = [1]; converted = [3.75];
      assert(scalar == 3 && typeof(scalar) == 1 && converted == [3], "implicit assignment");
      let steps = [[1, 2]]; steps++;
      assert(steps == [[2, 3]], "array successor");
      steps--;
      assert(steps == [[1, 2]], "array predecessor");
      assert(compare(true,'1') == 0, "char bool promotion");
      assert(typeof(compare(1.2,2.3)) == 1, "compare result");
      assert(typeof(bit_and(3,[1,2])) == 2 && bit_and(3,[1,2]) == 2, "array promotion");
      assert(as_float([1,2,3]) == 3 && as_float("0x1.8p2") == 6, "typed number");
      assert(hi + 1 == lo && lo - 1 == hi && -lo == lo, "wrap");
      assert(hi > hi - 1 && wide > wide - 1 && wide - (1 << 60) == 3, "precision");
      assert(Plus(wide, 4) == wide + 4 && Plus(4) == 5, "overload");
      assert((1 << 30) * (1 << 30) == wide - 3, "multiply");
      assert(-7 % 3 == 2 && 7 % -3 == -2 && -7 ~/ 3 == -2 && 7 / 2 == 3.5, "division");
      assert(lo % -1 == 0 && lo ~/ -1 == lo && 2 ^ 10 == 1024 && (-2) ^ 3 == -7, "edges");
      assert((~0) == -1 && (0b10_11 ^^ 0o7) == 12 && (lo >> 63) == -1, "bits");
      assert(length([1][2..3]) == 0 && [1,2,3][5..1] == [3,2], "slice clamp");
      let rings = [];
      ascent(i in 0 .. 4) {
        rings = rings ~ [[]];
        ascent(j in 0 .. 3) { rings[i] = rings[i] ~ [wide + j]; }
      }
      assert(rings[3][2] == wide + 2 && rings[0][0] == wide, "empty child concat");
      let matrixRing = [[[]]];
      matrixRing[0][0] = matrixRing[0][0] ~ [wide];
      assert(matrixRing[0][0][0] == wide, "matrixRing replacement");
      matrixRing[0][0] = [];
      assert(length(matrixRing[0][0]) == 0, "clear child");
      let nums = [45,35];
      assert(nums[-1] == 35 && [45,35][-1] == 35 && nums[0.25] == 45, "index");
      nums[-1] = 3.7;
      let floats = [1.0, 2.0]; floats[-2] = 42;
      assert(nums[1] == 3 && floats[0] == 42 && length(1) == 0, "coerce");
      int mask = 3; mask <<= 4; mask |= 2; mask &= 0x32; mask >>= 1; mask ^= 2;
      assert(mask == 625 && 1 + 2.5 == 3.5, "compound");
      float f = 4; bool b = as_bool(-1); char c = as_char(65); string text = "ab";
      text ~= "cd";
      assert('\x22' == as_char(34) && length("x\ny\\") == 4, "escapes");
      assert(text[1..3] == "bc" && text[4..1] == "dcb" && as_int(c) == 65, "slice");
      assert(as_int("9223372036854775807") == hi && as_string(lo) == "-9223372036854775808", "cast");
      assert(as_real(true) == 1.0 && as_real(8) == 8.0 && as_real(false) == 0.0, "early sx real cast");
      assert(as_float("1.25") == 1.25 && as_int(0.9999999) == 1 && as_int(b) == 1, "conversion");
      int[] data = [lo, wide, hi]; var copy = data; copy[1] += 1;
      assert(data[1] == wide && copy[1] == wide + 1 && length(data) == 3, "array");
      assert((true ? wide : Trap()) == wide && (false ? Trap() : 2) == 2, "conditional");
      assert(!(false && Trap()) && (true || Trap()), "short circuit");
      for(int i = 0; i < 5; i++) { if (i == 2) { continue; } total += i; }
      ascent(int j in 0..3) { total += j; }
      descent(int k in 0..3) { total += k; }
      alternative(total) case(13,14) { total += 3; } case(17) { total = 0; } others { total = -1; }
      assert(total == 17, "loops");
      assert(data + [1] == [lo + 1, wide, hi] && [wide] * [2,3] == [wide * 2], "array arithmetic");
      int[][] nested = [data, data];
      nested[1][0] += 3;
      assert(nested[1][0] == lo + 3 && nested[0][0] == lo, "nested cow");
      int sum = 0;
      for each ((int i, int v) in ref data) { if (i == 1) { sum += v; } }
      for each (v : [2,3]) { sum += v; }
      for each (v in [1]) sum += v;
      ascent (int j : 0..2) sum += j;
      assert(sum == wide + 7, "foreach");
      assert(as_int("+-1")==0 && as_int("+1")==1, "single sign");
      let flags=[false]; flags[0]=1;
      let chars="AB"; chars[1]=67;
      assert(flags[0] && chars=="AC", "scalar conversion on subscript assignment");
      assert(as_bool("x") && !as_bool("") && as_char(true) == '1' && as_int([1,2]) == 2, "casts");
      assert(text[1..99] == "bcd" && text[1..1] == "", "clamp");
      assert(bit_right(bit_left(3, 60), 60) == 3 && bit_not(0) == -1, "shift");
      assert(bit_and(7, 3) == 3 && bit_xor(7, 4) == 3 && bit_or(1, 2) == 3, "bits");
      assert(typeof(wide) == 1 && typeof(1.5) == 2 && typeof("ab") == 64 && ftypeof("ab") == 4, "types");
      assert(as_x(7.9, 1) == 7 && as_x_array([1,0], 8) == [true,false], "dynamic casts");
      assert(as_int_array([1.2,2.8]) == [1,2] && as_bool_array([0,1]) == [false,true], "casts");
      assert(as_float_array([2])[0] == 2.0 && as_char_array([65,66]) == "AB", "casts");
      assert(modc(-7,3) == -1 && modc(-7.0,3) == -1.0 && compare(wide,wide-1) == 1, "compare");
      assert(as_int_array([[2.5],[3.2]]) == [[2],[3]] && compare([6],[1,2]) == -1, "recursive");
      assert(erase([1,2],-1) == [1] && append([1],2.5) == [1,2] && concatenate([1],[2.5]) == [1,2], "convert");
      assert(insert([1,3],-1,2) == [1,2,3] && resize([3],3,4) == [3,4,4], "edit");
      assert(resize([3],2) == [3,0] && contains([wide,2],wide), "search");
      assert(replace([1,2,1],1,3) == [3,2,3] && remove([1,2,3,2],1,2) == [3], "copy");
      assert(invoke(__funcptr(Plus,2),wide,4) == wide + 4, "invoke");
      __DEBUG_BREAK();
      Capture(wide);
    }
  )";
  CompiledScript             code;
  if (!code.compile(types, cache.manifest ? std::string_view{} : source, functions, cache, profile)) {
    std::println("typed compile {} {}", code.error_line(), engine::text::to_utf8(code.error_message()).value_or(""));
    check(false);
  }
  ScriptValue    result;
  VirtualMachine vm(&code);
  vm.data = &result;
  vm.run();
  vm.call("Verify");
  if (vm.get_error())
    std::println(
      "typed runtime {} {}", vm.get_error_line(), engine::text::to_utf8(vm.get_error_message()).value_or("")
    );
  check(!vm.get_error() && result.is_integer() && result.as_int() == (1LL << 60) + 3);
}

auto typed_result_bytes(TypeRegistry& types, DialectProfile profile, Runtime& runtime) {
  CompiledScript::Installation install{runtime, VmRuntimeHooks::observing<scalar_probe>(nullptr)};
  CompiledScript               code;
  check(code.compile(
    types,
    R"(
    let n = 9007199254740995;
    function Check(x) { return modc(x, 7); }
    let i = 0;
    loop(3.5) { i += 1; }
    let small = 4294967301;
    let divisor = 7;
    let m = 0;
    let order = 0;
    let converted = 1;
    let source = 3.5;
    @Calc {
      m = modc(small, divisor);
      order = compare(small, divisor);
      converted = source;
      Capture([Check(n), Check(-n), compare(n,n-1), i, m, order, converted]);
    }
  )",
    functions,
    {},
    profile
  ));
  ScriptValue    result;
  VirtualMachine vm{&code};
  vm.data = &result;
  vm.run();
  native_steps = 0;
  vm.call("Calc");
  check(!vm.get_error() && result.cell().element_kind() == Kind::integer);
  if (runtime.options.mode == Jit::sync) check(native_steps != 0);
  check(result.index_as_array(4).as_int() == 4294967301LL % 7);
  check(result.index_as_array(5).as_int() == 1 && result.index_as_array(6).as_int() == 3);
  check(result.index_as_array(0).as_int() == 9007199254740995LL % 7);
  check(result.index_as_array(1).as_int() == -9007199254740995LL % 7);
  check(result.index_as_array(3).as_int() == 3);
  return encode_record(result.cell(), true);
}

void typed_cases(TypeRegistry& types, Runtime& runtime, fs::path const& path) {
  constexpr auto          sx     = DialectProfile::ph3sx_default();
  constexpr auto          zlabel = DialectProfile::zlabel_default();
  auto                    saved  = runtime.options;
  engine::jobs::JobSystem jobs;
  check(jobs.start().has_value());
  runtime.options.mode = Jit::off;
  auto const expected  = typed_result_bytes(types, sx, runtime);
  check(!expected.empty());
  for (auto mode: {Jit::off, Jit::sync, Jit::async, Jit::eager}) {
    runtime.options.mode = mode;
    runtime.options.jobs = mode == Jit::async ? &jobs : nullptr;
    typed_execution(types, sx);
    check(typed_result_bytes(types, sx, runtime) == expected);
    zlabel_literal_execution(types);
  }
  jobs.stop();
  runtime.options      = saved;
  runtime.options.mode = Jit::off;
  Cache cache{path.wstring(), 456};
  typed_execution(types, sx, cache);
  auto const file = ranges::find_if(fs::directory_iterator(path), [](auto const& entry) {
    return entry.path().extension() == ".ir";
  });
  check(file != fs::directory_iterator{});
  {
    std::uint64_t generation{};
    check(test_files::read_at(file->path(), sizeof(generation), std::as_writable_bytes(std::span{&generation, 1})));
    check(generation == 26);
  }
  cache.manifest = true;
  typed_execution(types, sx, cache);
  constexpr auto exact = DxAdapter::bind<DxProbe, &DxProbe::exact>("Exact", &DxProbe::exact, true);
  std::array     entries{exact, first_constant};
  for (auto mode: {Jit::off, Jit::sync}) {
    runtime.options.mode = mode;
    CompiledScript bindings;
    check(bindings.compile(
      types,
      R"(
      assert(Exact((1 << 60) + 3) - (1 << 60) == 3 && Exact(FirstConstant) == 41, "integer ABI");
    )",
      entries,
      {},
      sx
    ));
    DxProbe        host;
    VirtualMachine bound(&bindings);
    bound.data = &host;
    bound.run();
    check(!bound.get_error());
  }
  runtime.options.mode = Jit::off;
  for (std::string_view invalid:
       {"var x=1 % 0;",
        "var x=1 ~/ 0;",
        "var x=[1][-1..1];",
        "let x=1; x=[1];",
        "let x=[1]; x=[true];",
        "let x=contains([1],[1]);",
        "let x=remove([1],[1]);",
        "let x=replace([1],[1],2);"}) {
    CompiledScript code;
    check(code.compile(types, invalid, functions, {}, sx));
    VirtualMachine vm(&code);
    vm.run();
    check(vm.get_error());
  }
  for (std::string_view bad:
       {"sin = 0;",
        "function F(){} F++;",
        "const int a = 1; a = 2;",
        "int a = 0b102;",
        "int x = 0x;",
        "continue;",
        "int x = true ? 3;",
        "let a = __funcptr(B);",
        "function F(){ @Nested{} }",
        "sub<int> F(){}",
        "sub F(int x){}",
        "@Event(int x){}",
        "ascent(const int i in 0..2){}",
        "descent(const int i in 0..2){}",
        "if(true) let x=1; Capture(x);"}) {
    CompiledScript code;
    check(!code.compile(types, bad, functions, {}, sx));
  }
  for (std::string_view expression: {"empty() == empty()", "erase(empty(),0)", "[1] ~ empty()"}) {
    auto const     source = std::string{"function empty(){} let invalid = "} + std::string{expression} + ";";
    CompiledScript code;
    check(code.compile(types, source, functions));
    VirtualMachine vm(&code);
    vm.run();
    check(vm.get_error());
  }
  for (auto const& expression: {std::string(512, '!') + "true", std::string(512, '(') + "1" + std::string(512, ')')}) {
    CompiledScript code;
    check(!code.compile(types, "let v = " + expression + ";", functions));
  }
  {
    CompiledScript nested;
    check(nested.compile(
      types,
      R"(
      let n=0;
      task Outer() {
        ascent(i in 0..3) {
          task Child() { if (true) { break; } n=100; }
          Child();
          n++;
        }
      }
      Outer();
      loop(2) { loop(4) { n++; break; } n++; }
      Capture(n);
    )",
      functions
    ));
    ScriptValue    result{};
    VirtualMachine vm{&nested};
    vm.data = &result;
    vm.run();
    check(!vm.get_error() && result.as_int() == 7);
  }
  for (std::string_view jump: {"break;", "loop(2){task jump(){break;}}", "sub finish(){break;} loop(2){finish;}"}) {
    CompiledScript classic;
    check(classic.compile(types, jump, functions));
    VirtualMachine vm{&classic};
    vm.run();
    check(!vm.get_error());
    for (auto profile: {sx, zlabel}) {
      CompiledScript typed;
      check(!typed.compile(types, jump, functions, {}, profile));
    }
  }
  for (std::string_view bad:
       {"sin = 0;",
        "function F(){} F++;",
        "int a=1;",
        "let x=0x12;",
        "let x=true?1:2;",
        "let x=1<<3;",
        "for(;;){}",
        "wait(1);",
        "func A(){}",
        "let x=as_int(1);",
        "function F(){ @Nested{} }"}) {
    CompiledScript code;
    check(!code.compile(types, bad, functions));
  }
  for (std::string_view bad: {"let a = 1 % 0;", "let a = 1 ~/ 0;", "let a = [1][-1..1];"}) {
    CompiledScript code;
    check(code.compile(types, bad, functions, {}, sx));
    VirtualMachine vm(&code);
    vm.run();
    check(vm.get_error());
  }
  for (auto profile: {sx, zlabel}) {
    CompiledScript code;
    check(code.compile(
      types, "func F(int n){return n;} assert(invoke(__funcptr(F),42)==42, \"ptr\");", functions, {}, profile
    ));
    VirtualMachine vm(&code);
    vm.run();
    check(!vm.get_error());
  }
  for (auto profile: {sx, zlabel}) {
    for (bool cross_scope: {false, true}) {
      auto const source = cross_scope ? std::string_view{R"(
        func foo() { int secret = 42; func inner() { return secret; } return __funcptr(inner); }
        func bar(int handle) { int unrelated = 3; return invoke(handle); }
        bar(foo());
      )"}
                                      : std::string_view{R"(
        func foo() {
          int secret = 42;
          func inner() { return secret; }
          func peer() { return invoke(__funcptr(inner)); }
          return invoke(__funcptr(inner)) + peer();
        }
        assert(invoke(__funcptr(foo)) == 84, "lexical parent");
      )"};
      Cache      nested{path.wstring(), cross_scope ? 1001u : 1002u};
      for (bool warm: {false, true}) {
        nested.manifest = warm;
        CompiledScript code;
        check(code.compile(types, warm ? std::string_view{} : source, functions, nested, profile));
        VirtualMachine vm(&code);
        vm.run();
        check(vm.get_error() == cross_scope);
        if (cross_scope) check(vm.get_error_message() == L"Invalid function pointer or argument count");
      }
    }
  }
  for (std::string_view source: {"invoke(1);", "range(0,1,0);", "range(0,1,-1);", "as_x(1,99);"}) {
    CompiledScript code;
    check(code.compile(types, source, functions, {}, zlabel));
    VirtualMachine vm(&code);
    vm.run();
    check(vm.get_error());
  }
  CompiledScript extra;
  check(extra.compile(
    types,
    R"(
    assert(range(3) == [0,1,2] && range(3,0) == [3,2,1] && range(0,6,2) == [0,2,4], "range");
    assert(generate(3,4) == [4,4,4] && reverse([1,2]) == [2,1], "build");
    assert(sort([4,1,3]) == [1,3,4] && sort([4,1,3],true) == [4,3,1], "sort");
    assert(all([true,true]) && any([false,true]) && !all([true,false]), "reduce");
    assert(matches([1,2,1],1) == 2 && indexof([1,2,1],1,-1) == 2 && indexof([1],2) == -1, "find");
    assert(apo(2) == 0 && round_base(5,2) == 6 && ceil_base(3,2) == 4 && floor_base(3,2) == 2, "base");
  )",
    functions,
    {},
    zlabel
  ));
  VirtualMachine zvm(&extra);
  zvm.run();
  if (zvm.get_error()) std::println("zlabel line {}", zvm.get_error_line());
  check(!zvm.get_error());
  CompiledScript ptr;
  check(
    ptr.compile(types, std::string_view{"func F(int n){return n;} Capture(__funcptr(F,1));"}, functions, {}, zlabel)
  );
  ScriptValue    output;
  VirtualMachine vm(&ptr);
  vm.data = &output;
  vm.run();
  check(!vm.get_error() && (output.as_int() >> 32) == 0x6a530001);
  CompiledScript wait;
  check(wait.compile(
    types,
    std::string_view{"task Delay(){wait(2);Capture(42);} @Initialize{Delay();} @MainLoop{yield;}"},
    functions,
    {},
    sx
  ));
  VirtualMachine delayed(&wait);
  output.clear();
  delayed.data = &output;
  delayed.run();
  delayed.call("Initialize");
  for (int i = 0; i < 2; ++i) {
    check(!output.has_data());
    delayed.call("MainLoop");
  }
  check(!delayed.get_error() && output.as_int() == 42);
  // U+4e00 and U+5000 have the same low byte.
  auto const wide_space = IncludeExpander::normalize(
    "function abs(x){return x+1;} int \xe4\xb8\x80 = 1;\xe3\x80\x80"
    "int \xe5\x80\x80 = 2; Capture(abs(\xe5\x80\x80 - \xe4\xb8\x80 - 1));"
  );
  check(audit_source(wide_space, sx).error.empty());
  CompiledScript wide_code;
  check(wide_code.compile(types, wide_space, functions, {}, sx));
  VirtualMachine wide_vm(&wide_code);
  output.clear();
  wide_vm.data = &output;
  wide_vm.run();
  check(!wide_vm.get_error() && output.as_int() == 1);
  runtime.options = saved;
}

int audit(std::string_view dialect, fs::path const& root) {
  if (dialect != "zlabel" && dialect != "ph3sx") return 2;
  unsigned units{};
  auto     profile = dialect == "zlabel" ? DialectProfile::zlabel_default() : DialectProfile::ph3sx_default();
  unsigned failures{};
  for (auto const& file: fs::recursive_directory_iterator(root)) {
    if (!file.is_regular_file() || file.path().extension() != ".unit") continue;
    auto const source = test_files::read(file.path());
    check(!source.empty());
    ++units;
    auto result = audit_source(source, profile);
    auto id     = file.path().stem().string();
    if (!result.error.empty()) {
      ++failures;
      auto message = engine::text::to_utf8(result.error).value_or("invalid diagnostic");
      std::println(
        "{}\t{}\t{}\t{}",
        id,
        result.lexical ? "lex" : "syntax",
        result.line,
        message.substr(0, message.find_first_of("\r\n"))
      );
    } else std::println("{}\tok", id);
    for (auto const& name: result.declarations) std::println("{}\tdecl\t{}", id, name);
    for (auto const& name: result.calls) std::println("{}\tcall\t{}", id, name);
    for (auto const& name: result.reads) std::println("{}\tread\t{}", id, name);
    for (auto const& name: result.writes) std::println("{}\twrite\t{}", id, name);
  }
  return !units ? 2 : failures ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc == 4 && std::string_view(argv[1]) == "--audit") return audit(argv[2], argv[3]);
  utf16_include_owner();
  Value cell(12.);
  check(!cell.descriptor() && cell.size() == 0 && cell.at(0).kind() == Kind::empty);
  cell.replace(0, cell);
  check(cell.real() == 12.);
  cell = Value::sequence(nullptr);
  cell.append(nullptr, Value(4.));
  cell.append(nullptr, cell);
  check(cell.size() == 2 && cell.at(1).size() == 1 && cell.at(1).at(0).real() == 4.);
  cell.replace(0, cell);
  cell.publish();
  check(cell.at(0).size() == 2 && cell.at(0).at(0).real() == 4.);
  cell.replace(std::numeric_limits<std::size_t>::max(), cell);
  check(cell.published() && cell.at(2).kind() == Kind::empty);

  numeric();
  Runtime                      runtime;
  CompiledScript::Installation install(runtime);
  TypeRegistry                 types;
  value_storage(types);
  dx_binding_thunks(types);
  ordered_writes(types);
  empty_function_turns(types);
  scalar_regions(types, Jit::off);
  scalar_regions(types, Jit::sync);
  checked_operands(types, Jit::off);
  checked_operands(types, Jit::sync);
  vertex_writes(types, false);
  auto const expected_tasks = task_order(types);
  conversions(types);
  lexical(types);
  conditional_includes(types);
  frontend_scopes(types);
  errors(types);
  nested_events(types, Jit::off);
  nested_events(types, Jit::sync);
  auto const path =
    fs::current_path() / std::format("vm-cache-{}", chrono::steady_clock::now().time_since_epoch().count());
  check(fs::create_directory(path));
  typed_cases(types, runtime, path);
  event_storage();
  event_routes(types, path);
  Cache cache{path.wstring(), 123};
  execution(types, cache);
  check(ranges::any_of(fs::directory_iterator(path), [](auto const& entry) {
    return entry.path().extension() == ".ir";
  }));
  cache.manifest = true;
  execution(types, cache);
  runtime.options.mode = Jit::sync;
  ordered_writes(types);
  vertex_writes(types, true);
  check(task_order(types) == expected_tasks);
  execution(types, {});
  DialectProfile changed;
  changed.syntax.slash_comments = false;
  CompiledScript miss;
  check(!miss.compile(types, {}, functions, cache, changed) && miss.need_source());
  for (auto const& file: fs::directory_iterator(path)) check(fs::remove(file.path()));
  check(fs::remove(path));
  std::println("Standalone VM passed: arithmetic, CP932, dialect, errors, tasks, COW, switches, cold/warm cache");
}
