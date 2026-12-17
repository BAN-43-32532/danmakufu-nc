#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <coroutine>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <source_location>
#include <span>
#include <thread>
#include <utility>
#include <vector>
import dnh.engine.jobs;
import dnh.engine.script;
import dnh.engine.native;
import dnh.engine.simd;

namespace {
using namespace engine::script;

void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::fprintf(stderr, "native test failed at line %u\n", loc.line());
    std::exit(1);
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
  n.mark(p.code);
  check((p.code.front().numeric & expression_head) != 0 && n.executable());
  Batch batch{nullptr, &real, 0, 1, {}};
  auto  result = n.evaluate(0, batch, &constant);
  check(result.consumed == 4 && result.produced == 1 && batch.results.front() == .375);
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

auto test_leaf(Batch* b, unsigned ordinal, double const* args, int line) -> double {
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
  n.prepare(p, {}, {Jit::offline, target, nullptr, nullptr, reinterpret_cast<std::uintptr_t>(&test_leaf)});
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

void tier(Isa target) {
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
  check(resumed.stats().compiled == 1);
  run(n, 4096);
  check(n.stats().compiled == 2);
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
  (void) async.lookup({0, 1024});
  jobs.stop();
  run(async, 1024);
  check(async.stats().compiled == 1);
  std::filesystem::remove(file);
  std::filesystem::remove(path);
}
}  // namespace

int main() {
  tier(Isa::sse2);
  if (engine::simd::capabilities().avx2) tier(Isa::avx2);
  std::puts("native tiers, binary64, RX, cache verification, async publication passed");
}
