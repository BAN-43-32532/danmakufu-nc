#include <cstdio>
#include <cstdlib>
import std;
import dnc.engine.core.job;
import dnc.engine.core.type;
import dnc.engine.sim.world;
import dnc.engine.script;
import dnc.engine.script.native;
import dnc.engine.script.client;
import dnc.engine.script.vm;
import dnc.engine.script.dialect;
import dnc.engine.simd;

namespace {
using namespace engine::script;

void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::print(stderr, "native test failed at line {:d}\n", loc.line());
    std::terminate();
  }
}

auto arithmetic() -> Program {
  using enum Op;
  Program p;
  p.code = {
    {.command = pc_loop_count, .operand = 10},
    {.command = pc_push_variable},
    {.command = pc_push_value},
    {.command = pc_call_and_push_result, .primitive = Primitive::mul, .arg = 2},
    {.command = pc_assign},
    {.command = pc_push_variable},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_call_and_push_result, .primitive = Primitive::sub, .arg = 2},
    {.command = pc_assign},
    {.command = pc_loop_back},
    {.command = pc_pop}
  };
  p.blocks.push_back({.length = 11, .name = "numeric"});
  p.literals = {
    {Kind::real, 1.0000000000000002, {}},
    {Kind::real,                 1., {}}
  };
  return p;
}

void expression(Isa target) {
  using enum Op;
  // A pure function defined in another source unit. Its argument is read
  // once, in the same order in which it was evaluated by the caller.
  Program p;
  p.literals = {
    {Kind::real, 0.5, {}}
  };
  p.code = {
    {.command = pc_push_variable},
    {.command = pc_push_value},
    {.command = pc_call_and_push_result, .primitive = Primitive::add, .arg = 2},
    {.command = pc_call_and_push_result, .operand = 1, .arg = 1},
    {.command = pc_assign},
    {.command = pc_assign, .operand = 1, .arg = 1},
    {.command = pc_push_variable, .operand = 1, .arg = 1},
    {.command = pc_push_value},
    {.command = pc_call_and_push_result, .primitive = Primitive::mul, .arg = 2},
    {.command = pc_assign, .operand = 1},
    {.command = pc_break_routine}
  };
  p.blocks = {
    {.length = 5, .name = "caller"},
    {.begin = 5, .length = 6, .level = 1, .arguments = 1, .kind = Routine::function, .name = "scale"}
  };
  Value  real(.25), constant(.5);
  Native n;
  n.prepare(p, {}, {Jit::offline, target});
  n.mark(p);
  check((p.code.front().numeric & expression_head) != 0 && n.executable());
  Batch batch{nullptr, &real, 0, 1, {}};
  auto  result = n.evaluate(0, batch, &constant);
  check(result.consumed == 4 && result.produced == 1 && batch.results.front() == .375);
  for (auto integer: std::to_array<std::int64_t>({42, -(1LL << 47), (1LL << 60) + 3,
         std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max()})) {
    real = Value{integer};
    check(!n.evaluate(0, batch, &constant).consumed && real.integer() == integer);
  }
  real = Value(false);
  check(n.evaluate(0, batch, &constant).consumed == 0);
  batch.global_count = 0;
  batch.globals      = nullptr;
  check(!n.evaluate(0, batch, &constant).consumed);
  p.blocks[0].level = 2;
  p.code[0].operand = 1;
  real              = Value(.25);
  n.prepare(p, {}, {Jit::offline, target});
  check(!n.evaluate(0, batch, &constant).consumed);
  batch.outer       = &real;
  batch.outer_count = 1;
  batch.outer_level = 1;
  check(n.evaluate(0, batch, &constant).consumed == 4 && batch.results.front() == .375);
  batch.outer_level = 2;
  check(!n.evaluate(0, batch, &constant).consumed);
  p.blocks[1].may_yield = true;
  n.prepare(p, {}, {Jit::sync, target});
  check(!n.stats().traces);
}

auto test_leaf(Batch* b, unsigned ordinal, double const* args, int line) noexcept -> double {
  check(ordinal == 1 && line == 31);
  ++*static_cast<unsigned*>(b->context);
  return args[0] + args[1];
}

void flow(Isa target) {
  using enum Op;
  Program p;
  p.literals = {
    {Kind::real, 1., {}},
    {Kind::real, 3., {}}
  };
  // while (local < 3) { local = leaf(local,1); global = capture; }
  p.code = {
    {.command = pc_push_variable, .operand = 2},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_call_and_push_result, .primitive = Primitive::compare, .arg = 2},
    {.command = pc_compare_l},
    {.command = pc_loop_if, .operand = 12},
    {.command = pc_push_variable, .operand = 2},
    {.command = pc_push_value},
    {.command = pc_call_and_push_result, .inferred = Kind::real, .numeric = leaf_first + 1, .line = 31, .arg = 2},
    {.command = pc_assign, .operand = 2},
    {.command = pc_push_variable, .operand = 1},
    {.command = pc_assign},
    {.command = pc_loop_back},
  };
  // More simultaneously live operands than Win64 volatile XMM registers.
  for (int i = 0; i < 10; ++i) p.code.push_back({.command = pc_push_value});
  for (int i = 1; i < 10; ++i)
    p.code.push_back({.command = pc_call_and_push_result, .primitive = Primitive::add, .arg = 2});
  p.code.push_back({.command = pc_assign, .operand = 2});
  p.blocks = {
    {.length = 32, .level = 2, .name = "branch"}
  };
  Native n;
  n.prepare(p, {}, {Jit::offline, target, nullptr, nullptr, {.numeric_bridge = test_leaf}});
  unsigned   calls{};
  Value      local(0.), global(0.), outer(false);
  std::array pool{Value(1.), Value(3.)};
  Batch      b{&local, &global, 1, 1, {}, &outer, 1, 1, nullptr, &calls};
  check(n.executable());
  check(n.evaluate(0, b, pool.data()).resume == 9);
  check(local.real() == 1. && calls == 1 && global.real() == 0.);
  outer = Value(-5.);
  check(n.evaluate(0, b, pool.data()).resume == 32);
  check(local.real() == 10. && calls == 3 && global.real() == -5.);
}

void mixed_flow(Isa target) {
  using namespace std::string_literals;
  using enum Op;
  Program p;
  p.literals = {
    {  Kind::array, 0., L"abc"s},
    {Kind::boolean, 1.,      {}},
    {   Kind::real, 3.,      {}}
  };
  p.code = {
    {.command = pc_push_value},
    {.command = pc_push_variable, .operand = 1},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_push_value, .operand = 2},
    {.command = pc_push_value, .operand = 2},
    {.command = pc_call_and_push_result, .primitive = Primitive::mul, .arg = 2},
    {.command = pc_call, .operand = 1, .arg = 4},
    {.command = pc_push_variable, .operand = 1},
    {.command = pc_push_value, .operand = 2},
    {.command = pc_call_and_push_result, .primitive = Primitive::index, .arg = 2},
    {.command = pc_push_value, .operand = 2},
    {.command = pc_call_and_push_result, .primitive = Primitive::add, .arg = 2},
    {.command = pc_assign, .operand = 1, .arg = 1}
  };
  p.blocks = {
    {.length = 13, .level = 1, .name = "body"},
    {.arguments = 4, .kind = Routine::binding, .leaf = true, .name = "Mixed"}
  };
  Options mode{Jit::offline, target};
  mode.symbols.generic_leaf = [](Batch* b, unsigned meta, void const* args, unsigned pc) noexcept -> std::uint64_t {
    check(pc == 6 && meta == 0x84000001u);
    auto const* bits  = static_cast<std::uint64_t const*>(args);
    auto        name  = Value::from_raw(bits[0]);
    auto        array = Value::from_raw(bits[1]);
    check(name.points() == U"abc" && array.size() >= 1);
    name.into_raw();
    array.into_raw();
    check(Value::from_raw(bits[2]).kind() == Kind::boolean && Value::from_raw(bits[3]).real() == 9.);
    ++*static_cast<unsigned*>(b->context);
    return 0;
  };
  mode.symbols.value_assign = [](Batch*, void*, std::uint64_t, unsigned) noexcept { return false; };
  mode.symbols.array_index  = [](std::uint64_t bits, double n, std::uint64_t* out) noexcept {
    auto a = Value::from_raw(bits);
    check(n == 3.);
    bool ok = a.size() > 3;
    if (ok) *out = a.at(3).into_raw();
    a.into_raw();
    return ok;
  };
  auto const path = std::filesystem::current_path() / "jit_mixed_test";
  Cache      cache{path.wstring(), 812};
  bool       wide = target == Isa::avx2;
  auto       file = path / (wide ? "812.avx2" : "812.sse2");
  std::filesystem::remove(file);
  std::array pool{Value::string(nullptr, L"abc"), Value(true), Value(3.)};
  for (bool warm: {false, true}) {
    Native n;
    check(!n.snapshot().find(0));
    n.prepare(p, cache, mode);
    check(warm ? n.stats().loaded == 1 : n.stats().compiled == 1);
    auto disk = cache.read_native(wide);
    check(disk.size() > 8);
    std::array<std::byte, 8> header{};
    std::ranges::copy_n(disk.begin(), 8, header.begin());
    check(std::bit_cast<std::uint64_t>(header) == 0x444e48000000000dULL);
    auto        view = n.snapshot();
    auto const* m    = view.find(0);
    check(m && m->flow_start == 0 && m->locals == 2 && !view.find(13));
    std::array locals{Value::numbers(nullptr, std::array{1., 2., 3., 4.}), Value{}};
    unsigned   calls{};
    Batch      b{locals.data(), nullptr, 1, 0, {}};
    b.local_capacity = 2;
    b.context        = &calls;
    b.constants      = pool.data();
    check(m->accepts(b));
    auto entry = reinterpret_cast<NativeEntry>(m->entry);
    check(m->finish(b, entry(b.locals, nullptr, &b, b.constants)).resume == 13);
    check(calls == 1 && b.local_count == 2 && locals[1].real() == 7.);
    locals[0] = Value::numbers(nullptr, std::array{1.});
    check(n.evaluate(0, b, pool.data()).resume == 7 && calls == 2 && locals[1].real() == 7.);
  }
  auto disk    = cache.read_native(wide);
  disk.back() ^= std::byte{1};
  cache.write_native(wide, disk);
  Native rejected;
  rejected.prepare(p, cache, mode);
  check(rejected.stats().rejected == 1 && rejected.stats().compiled == 1);
  std::filesystem::remove(file);
  check(std::filesystem::remove(path / engine::io::native_key));
  check(std::filesystem::remove(path));
}

void direct_flow(Isa target) {
  using enum Op;
  Program p;
  p.literals = {
    {Kind::real, 2., {}},
    {Kind::real, 4., {}}
  };
  p.blocks = {
    {.length = 6, .level = 1, .name = "body"},
    {.arguments      = 2,
     .kind           = Routine::binding,
     .leaf           = true,
     .name           = "Sum",
     .return_kind    = Kind::real,
     .direct_numeric = true},
    {.arguments = 1, .kind = Routine::binding, .leaf = true, .name = "Consume", .direct_numeric = true}
  };
  p.code = {
    {.command = pc_push_value},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_call_and_push_result, .inferred = Kind::real, .operand = 1, .arg = 2},
    {.command = pc_assign, .operand = 1},
    {.command = pc_push_variable, .operand = 1},
    {.command = pc_call, .operand = 2, .arg = 1}
  };
  Options options{Jit::offline, target};
  options.symbols.direct_leaf = [](Batch* batch, unsigned meta, double const* args, unsigned pc) noexcept {
    auto& calls = *static_cast<unsigned*>(batch->context);
    if (++calls == 1) {
      check(pc == 2 && meta == 0x02000001u && args[0] == 2. && args[1] == 4.);
      return args[0] + args[1];
    }
    check(pc == 5 && meta == 0x81000002u && args[0] == 6.);
    return 0.;
  };
  Native n;
  n.prepare(p, {}, options);
  std::array pool{Value(2.), Value(4.)};
  Value      local;
  unsigned   calls{};
  Batch      b{&local, nullptr, 1, 0, {}};
  b.context = &calls;
  check(n.evaluate(0, b, pool.data()).resume == 6 && calls == 2 && local.real() == 6.);

  // A shared array must leave the preceding external write committed.
  options.symbols.direct_leaf = [](Batch* batch, unsigned, double const*, unsigned pc) noexcept {
    check(pc == 2);
    ++*static_cast<unsigned*>(batch->context);
    return 7.;
  };
  p.code.resize(4);
  p.code.insert(
    p.code.end(),
    {
      {.command = pc_push_variable_writable, .primitive = Primitive::add, .operand = 1, .arg = 1},
      {.command = pc_push_value},
      {.command = pc_check_index},
      {.command = pc_push_variable, .operand = 1, .arg = 1},
      {.command = pc_push_value},
      {.command = pc_call_and_push_result, .primitive = Primitive::index, .arg = 2},
      {.command = pc_push_value},
      {.command = pc_call_and_push_result, .primitive = Primitive::add, .arg = 2},
      {.command = pc_assign_writable, .operand = 1, .arg = 1}
  }
  );
  p.blocks[0].length           = static_cast<unsigned>(p.code.size());
  options.symbols.array_update = [](Batch*, void* slot, unsigned pc) noexcept {
    auto& array = *static_cast<Value*>(slot);
    check(pc == 4);
    if (!array.writable()) return false;
    array.replace(2, Value(5.));
    return true;
  };
  Native cow;
  cow.prepare(p, {}, options);
  unsigned   descriptor{};
  std::array data{1., 2., 3.};
  std::array locals{Value(), Value::numbers(&descriptor, data)};
  b.locals      = locals.data();
  b.local_count = 2;
  calls         = 0;
  {
    auto shared = locals[1];
    check(cow.evaluate(0, b, pool.data()).resume == 4 && calls == 1);
    check(locals[0].real() == 7. && shared.at(2).real() == 3.);
  }
  check(cow.evaluate(0, b, pool.data()).resume == 13 && calls == 2 && locals[1].at(2).real() == 5.);
}

// Simulate a stale generation between two statements in a real native region.
void slot_side_exit(Isa target) {
  using enum Op;

  struct Context {
    engine::world::SlotTable table;
    engine::world::SlotGuard guard;
    unsigned                 writes{};
  } site;

  site.table.grow(1);
  auto const id = site.table.insert(engine::world::Kind::sprite, 7);
  site.table.activate(id, true);
  auto const bridge = +[](Batch* b, unsigned tag, double const* args, int) noexcept -> double {
    auto&      state = *static_cast<Context*>(b->context);
    auto const key   = static_cast<engine::world::Id>(args[0]);
    auto const slot  = state.table.resolve(key);
    if (!state.guard.accept(key, slot, (tag >> 8) != 0)) {
      b->reject_slot(tag);
      return 0.;
    }
    ++state.writes;
    state.table.erase(key);
    return static_cast<double>(slot.row);
  };
  Program p;
  p.literals = {
    {Kind::real, static_cast<double>(id), {}}
  };
  for (unsigned i = 0; i < 4; ++i) {
    p.code.push_back({.command = pc_push_value});
    p.code.push_back(
      {.command  = pc_call_and_push_result,
       .inferred = Kind::real,
       .numeric  = leaf_first + static_cast<unsigned>(NumericBinding::get_x),
       .operand  = 1,
       .arg      = 1}
    );
    p.code.push_back({.command = pc_assign, .operand = 1});
  }
  p.blocks = {
    {.length = 12, .level = 1, .name = "caller"},
    {.begin = 12, .arguments = 1, .kind = Routine::binding, .leaf = true, .name = "get", .effects = {Domain::identity}}
  };
  Native n;
  n.prepare(p, {}, {Jit::offline, target, nullptr, nullptr, {.numeric_bridge = bridge}});
  Value local(0.), key{static_cast<double>(id)};
  Batch batch{&local, nullptr, 1, 0, {}, nullptr, 0, 0, nullptr, &site};
  check(n.evaluate(0, batch, &key).resume == 3);
  check(!batch.failed && !batch.restart && site.writes == 1 && local.real() == 7.);
  check(site.guard.rejected() && site.table.resolve(id).kind() == engine::world::Kind::vacant);
}

void ordered_leaves(Isa target) {
  using enum Op;
  Program p;
  p.blocks = {
    {.length = 12, .level = 1, .name = "body"},
    {.arguments      = 2,
     .kind           = Routine::binding,
     .leaf           = true,
     .name           = "Write",
     .direct_numeric = true,
     .effects        = {Domain::geometry, Domain::geometry}}
  };
  p.literals = {
    {Kind::real, 3., {}}
  };
  for (unsigned k = 0; k < 4; ++k) {
    p.code.push_back({.command = pc_push_value});
    p.code.push_back({.command = pc_push_variable, .operand = 1, .arg = k});
    p.code.push_back({.command = pc_call, .operand = 1, .arg = 2});
  }

  struct State {
    unsigned writes{};
    bool     reject{};
  } state;
  static_assert(binding_tag(7, 0xfffffeu, true) == 0xffffff07u);
  static_assert(binding_tag(7, 0xffffffu, true) == 7);
  Options options{Jit::offline, target};
  options.symbols.direct_leaf = [](Batch* b, unsigned, double const* data, unsigned pc) noexcept {
    auto& s = *static_cast<State*>(b->context);
    check(pc == 3 * s.writes + 2 && data[0] == 3. && data[1] == s.writes + 1.);
    if (s.reject && pc == 8) b->reject_slot(binding_tag(1, 6, true));
    else ++s.writes;
    return 0.;
  };
  Native code;
  code.prepare(p, {}, options);
  std::array locals{Value(1.), Value(2.), Value(3.), Value(4.)};
  Value      pool(3.);
  Batch      packet{locals.data(), nullptr, 4, 0, {}};
  packet.context = &state;
  check(code.evaluate(0, packet, &pool).resume == 12 && state.writes == 4);
  state = {.reject = true};
  check(code.evaluate(0, packet, &pool).resume == 6 && state.writes == 2 && !packet.failed);
  // A later boolean argument must not deopt the numeric prefix (DLW4 loose laser).
  for (auto const& last: {Value(false), Value{}, Value{std::int64_t{17}},
                           Value{(std::int64_t{1} << 60) + 7}, Value{std::numeric_limits<std::int64_t>::min()}}) {
    state         = {};
    locals.back() = last;
    check(code.evaluate(0, packet, &pool).resume == 9 && state.writes == 3);
  }
  state                          = {};
  locals.back()                  = Value(4.);
  p.blocks[1].effects.structural = true;
  Native barrier;
  barrier.prepare(p, {}, options);
  check(barrier.evaluate(0, packet, &pool).resume == 12 && state.writes == 4);
  p.blocks[1].effects.structural = false;
  p.blocks[1].may_reenter = true;
  Native callback;
  callback.prepare(p, {}, options);
  check(callback.evaluate(0, packet, &pool).resume == ~0u && state.writes == 4);
}

constexpr auto full_meta = LeafMeta::encode(LeafMeta::target_mask, LeafMeta::argc_mask, true, true);
static_assert(full_meta == 0xffffffffu && LeafMeta::arguments(full_meta) == 63);
static_assert(LeafMeta::encode(0, 0, true, false) == (1u << 30));
static_assert(LeafMeta::encode(0, 0, false, true) == (1u << 31));
static_assert(LeafMeta::arguments(LeafMeta::encode(17, max_direct_args, false, true)) == 9);
static_assert(LeafMeta::arguments(LeafMeta::encode(17, max_generic_args, false, false)) == 8);
static_assert(LeafMeta::arguments(LeafMeta::encode(17, max_arithmetic_args, true, false)) == 2);

unsigned native_hits{}, bytecode_calls{};
constexpr VmObserver counters{.profiling_active = []() noexcept {
  return true;
}, .end_dispatch = [](void*, unsigned op, std::int64_t) noexcept {
  if (op == std::to_underlying(Op::pc_call_and_push_result)) ++bytecode_calls;
}, .native_hit = [](void*, unsigned n) noexcept { native_hits += n; }};

using Snapshot = std::vector<std::uint64_t>;
Snapshot result_bits;

auto record_values(VirtualMachine*, int n, ScriptValue const* values) -> ScriptValue {
  for (auto const& v: std::span(values, static_cast<unsigned>(n))) {
    check(v.numeric() || v.is_integer());
    result_bits.push_back(std::to_underlying(v.cell().kind()));
    result_bits.push_back(v.is_integer() ? std::bit_cast<std::uint64_t>(v.as_int())
                                         : std::bit_cast<std::uint64_t>(v.number()));
  }
  return {};
}

void typed_flow(Isa target, DialectProfile dialect) {
  // Keep the measured event free of unrelated calls. Counting just compiled
  // images would miss a guard that always exits before the integer operators.
  constexpr std::string_view source = R"dnc(
    int i=0; int mask=7; int q=0; int powered=0; int quotient=0; int rem=0;
    let x=0.0; let y=0.0; let z=0.0; let a=[3.0,4.0];
    let wide=0i; let classified=0i;
    @Tick {
      i = i + 1i;
      mask = ((mask << 2i) | i) & 0xff;
      mask = (mask ^^ (~i & 31i)) >> 1i;
      q = -(i * 7i - 5i);
      quotient = q ~/ 3i;
      rem = q % 3i;
      powered = (-2i) ^ 3i;
      x = clamp(i, 0, 100);
      x = Interpolate_Linear(x, 101, 0.25);
      y = hypot(x, 4) + rsin(x);
      z = NormalizeAngle(y) + a[1];
      classified = Float_Classify(x);
    }
    @Wide {
      let pair = Interpolate_Linear([1.0,3.0], [3.0,5.0], 0.5);
      assert(pair == [2.0,4.0], "array fallback");
      assert((1i << 64i) == 1i && (-8i >> 65i) == -4i, "masked shift");
      assert((1i << 62i) * 4i == 0i && (1i << 53i) + 1i == 9007199254740993i, "overflow");
      assert(1.0 + 2i == 3.0 && 5i / 2i == 2.5, "mixed arithmetic");
      wide = atoi("9007199254740993");
      wide = wide + 2i;
      wide = wide ^^ 3i;
      assert(wide == 9007199254740992i, "wide side exit");
      reset_count_prand();
      x = prand(2, 2) + a[0];
      assert(count_prand() == 1 && x == 5, "no draw replay");
    }
    @Read { Record(i, mask, q, quotient, rem, powered, x, y, z, classified); }
    @Zero { q = i ~/ 0i; }
  )dnc";
  auto path = std::filesystem::current_path() /
              std::format("typed-flow-{}", std::chrono::steady_clock::now().time_since_epoch().count());
  check(std::filesystem::create_directory(path));
  Snapshot reference;
  unsigned pass{};
  for (auto mode: {Jit::off, Jit::sync, Jit::async, Jit::sync}) {
    engine::jobs::JobSystem jobs;
    Runtime runtime;
    runtime.options.mode = mode;
    runtime.options.target = target;
    if (mode == Jit::async) {
      check(jobs.start().has_value());
      runtime.options.jobs = &jobs;
    }
    CompiledScript::Installation install(runtime, VmRuntimeHooks::observing<counters>(nullptr));
    engine::runtime::ScriptClientBase client({}, dialect);
    auto const entries = client.registered_functions();
    std::vector<NativeFunction> functions(entries.begin(), entries.end());
    functions.emplace_back("Record", record_values, 10);
    TypeRegistry types;
    CompiledScript code;
    Cache cache{};
    if (pass >= 2) cache = Cache{path.wstring(), 2371};
    cache.manifest = pass == 3;
    if (!code.compile(types, cache.manifest ? std::string_view{} : source, functions, cache, dialect)) {
      std::println(stderr, "compile: {}", engine::script::from_script_text(code.error_message()));
      check(false);
    }
    VirtualMachine vm(&code);
    vm.data = &client;
    vm.run();
    check(!vm.get_error());
    result_bits.clear();
    for (unsigned n{}; n < 128; ++n) {
      if (n == 8 && mode == Jit::async) jobs.stop();
      if (n == 8) native_hits = bytecode_calls = 0;
      vm.call("Tick");
      check(!vm.get_error());
      auto calls = bytecode_calls;
      auto hits = native_hits;
      vm.call("Read");
      check(!vm.get_error());
      native_hits = hits;
      bytecode_calls = calls;
    }
    check(result_bits.size() == 128 * 20);
    if (!pass) reference = result_bits;
    else check(result_bits == reference);
    auto const stats = code.native_stats();
    std::println(
      "typed ISA={} dialect={} pass={} compiled={} loaded={} hits={} interpreted_calls={}",
      static_cast<int>(target),
      static_cast<int>(dialect.active),
      pass,
      stats.compiled,
      stats.loaded,
      native_hits,
      bytecode_calls
    );
    check(
      stats.compiled == static_cast<unsigned>(pass == 1 || pass == 2)
      && stats.loaded == static_cast<unsigned>(pass == 3)
    );
    if (mode == Jit::off) check(!native_hits && bytecode_calls > 0);
    else check(native_hits >= 120 && !bytecode_calls);
    vm.call("Wide");
    check(!vm.get_error());
    vm.call("Zero");
    check(vm.get_error() && vm.get_error_message() == L"Integer division by zero");
    ++pass;
  }
  std::filesystem::remove_all(path);
}

void tier(Isa target) {
  typed_flow(target, DialectProfile::ph3sx_default());
  typed_flow(target, DialectProfile::zlabel_default());
  ordered_leaves(target);
  slot_side_exit(target);
  direct_flow(target);
  mixed_flow(target);
  flow(target);
  expression(target);
  auto const  p    = arithmetic();
  auto const  path = std::filesystem::current_path() / "native-test";
  Cache const cache{path.wstring(), 4711};
  bool const  wide = target == Isa::avx2;
  auto const  file = path / (wide ? "4711.avx2" : "4711.sse2");
  std::filesystem::remove(file);
  auto const run = [](Native& vm, unsigned count) {
    auto* trace = vm.lookup({0, count});
    check(trace && vm.executable() && trace->size == 1);
    std::array<double, Trace::registers> v{.9999999999999998};
    auto                                 ref = v[0];
    for (unsigned i = 0; i < count; ++i) ref = ref * 1.0000000000000002 - 1.;
    vm.execute(*trace, v, count);
    check(std::bit_cast<std::uint64_t>(v[0]) == std::bit_cast<std::uint64_t>(ref));
  };
  Native n;
  n.prepare(p, cache, {Jit::off, target});
  check(!n.lookup({0, 4096}) && !n.executable());
  n.prepare(p, cache, {Jit::sync, target});
  check(!n.lookup({0, 1}));
  run(n, 1);
  check(n.stats().compiled == 1);
  Native resumed;
  resumed.prepare(p, cache, {Jit::sync, target});
  run(resumed, 1);
  check(resumed.stats().loaded == 1 && resumed.stats().compiled == 0);
  run(resumed, 4096);
  // Repeated hot execution must reuse the published image without a second build.
  check(resumed.stats().compiled == 0 && resumed.stats().loaded == 1);
  auto indexed = p;
  n.index(indexed);
  Native shared;
  shared.prepare(indexed, {}, {Jit::sync, target});
  shared.mark(indexed);
  check(shared.stats().traces == 0 && !indexed.counters.empty());
  auto enter = [&] {
    for (int i = 0; i < 32; ++i) [[maybe_unused]]
      auto const trace = shared.lookup({indexed.counters[0], 4096}, &indexed);
  };
  std::thread child(enter);
  enter();
  child.join();
  check(shared.stats().compiled == 1 && shared.stats().traces == n.stats().traces);
  run(n, 4096);
  check(n.stats().compiled == 1 && n.stats().loaded == 0);
  Native warm;
  warm.prepare(p, cache, {Jit::sync, target});
  run(warm, 1);
  check(warm.stats().compiled == 0 && warm.stats().loaded == 1);
  auto disk = cache.read_native(wide);
  check(!disk.empty());
  disk.back() ^= std::byte{1};
  // Correct external checksum with a corrupted instruction must also fail.
  cache.write_native(wide, disk);
  Native broken;
  broken.prepare(p, cache, {Jit::offline, target});
  check(broken.stats().rejected == 1 && broken.stats().compiled == 1);
  run(broken, 27);
  std::filesystem::resize_file(file, 1);
  engine::jobs::JobSystem jobs;
  check(jobs.start().has_value());
  Native async;
  async.prepare(p, cache, {Jit::async, target, &jobs});
  [[maybe_unused]] auto const queued = async.lookup({0, 1024});
  jobs.stop();
  run(async, 1024);
  check(async.stats().compiled == 1);
  std::filesystem::remove(file);
  check(std::filesystem::remove(path / engine::io::native_key));
  check(std::filesystem::remove(path));
}
}  // namespace

int main() {
  tier(Isa::sse2);
  if (engine::simd::capabilities().avx2) tier(Isa::avx2);
  std::println("native single tier, binary64, RX, cache verification, async publication passed");
}
