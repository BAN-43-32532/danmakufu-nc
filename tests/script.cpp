#include <source_location>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
// Import the module after the libstdc++ ownership definitions.
#include <gstd/Script.hpp>
#include <quadmath.h>
import dnh.engine.script;
import dnh.engine.math;

extern "C" double dnh_round_product_sum(double, double, double);

namespace {
using namespace engine::script;

void check(bool ok, std::source_location where = std::source_location::current()) {
  if (!ok) {
    std::fprintf(stderr, "script test line %u\n", where.line());
    std::exit(1);
  }
}

void pages() {
  TaskQueue<unsigned> queue;
  std::vector<unsigned*> ordered;
  std::array<unsigned,1024> tasks{};
  for (unsigned i=0; i<tasks.size(); ++i) {
    unsigned pos=(i*i+13)%(i+1);
    queue.insert(pos,&tasks[i]);
    ordered.insert(ordered.begin()+pos,&tasks[i]);
    for (unsigned j=0;j<=i;++j) check(queue[j]==ordered[j]);
  }
  while(!ordered.empty()){
    auto pos=ordered.size()/3;
    queue.erase(pos);
    ordered.erase(ordered.begin()+pos);
    check(queue.size()==ordered.size());
    for(unsigned j=0;j<ordered.size();++j)check(queue[j]==ordered[j]);
  }
  using Frame = FlatTask<Value, int>;
  FramePool<Frame>          pool;
  FramePool<Frame>::Retired retired;
  auto*                     root = pool.acquire();
  root->variables.push_back(Value(42.));
  for (unsigned i = 0; i < 1024; ++i) {
    auto* child   = pool.acquire();
    child->parent = root;
    for (unsigned n = 0; n < 24; ++n) child->stack.push_back(Value(true));
    check(child->parent->variables[0].real() == 42.);
  }
  pool.recycle(root);
  auto* next = pool.acquire();
  check(next == root && next->variables.length == 0);
  pool.retire(retired);
  check(retired.drain_one() && retired.drain_one());
  while (retired.drain_one()) {}
  check(!retired.drain_one());
}

void cells() {
  unsigned descriptor=0;
  auto empty=Value::sequence(&descriptor);
  auto alias=empty;
  alias.append(&descriptor,Value(1.));
  check(!empty.size()&&empty.descriptor()==&descriptor&&alias.at(0).real()==1.);
  std::array<double,3> data{-0.,1.,2.};
  Value scratch;
  auto escaped = scratch.pair(&descriptor, 1., 2.);
  auto nested = scratch.pair(&descriptor, 3., 4.);
  check(escaped.at(0).real()==1. && nested.at(1).real()==4.);
  nested.replace(0,Value(6.));
  check(scratch.at(0).real()==3. && nested.at(0).real()==6.);
  check(scratch.pair(&descriptor,-0.,7.).at(1).real()==7.);
  auto packed=Value::numbers(&descriptor,data);
  check(packed.size()==3&&std::signbit(packed.at(0).real()));
  auto v = Value::sequence(nullptr);
  check(v.element_kind() == Kind::empty);
  v.append(nullptr, Value(-0.));
  v.append(nullptr, Value(2.));
  check(v.element_kind() == Kind::real && std::signbit(v.at(0).real()));
  auto copy = v;
  copy.replace(1, Value(3.));
  check(v.at(1).real() == 2. && copy.at(1).real() == 3.);
  auto s = Value::sequence(nullptr);
  s.append(nullptr, Value(U'🌟'));
  check(s.size() == 1 && s.element_kind() == Kind::character && s.at(0).scalar() == 0x1f31f);
  s.concat(s);
  check(s.size() == 2 && s.at(1).scalar() == 0x1f31f);
  s.append(nullptr, v);
  check(s.element_kind() == Kind::array && s.at(2).size() == 2);
  check(Value(true).scalar() == 1 && Value{}.kind() == Kind::empty);
  for (auto bits: {0xfffe000000000000ULL, 0xfffc000000000000ULL, 0x7ff8000000000011ULL}) {
    auto x = Value(std::bit_cast<double>(bits));
    check(x.is_real() && std::isnan(x.real()));
  }
}

void analysis() {
  using enum Op;
  Program p;
  p.blocks = {
    {.length = 3,    .kind = Routine::loop, .name = "loop"},
    { .begin = 3, .kind = Routine::builtin,  .name = "add"}
  };
  p.blocks[1].arguments = 2;
  p.literals            = {
    {Kind::real, 1., {}},
    {Kind::real, 2., {}}
  };
  p.code = {
    {.command = pc_push_value},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_call_and_push_result, .operand = 1, .arg = 2}
  };
  check(analyze(p).has_value() && p.folded == 1 && p.invariants == 1 && p.literals.back().number == 3.);
  check(p.inferred == 3 && !p.blocks[0].effect);
  auto  path = std::filesystem::current_path() / "script-test-cache";
  Cache cache{path.wstring(), 42};
  Expansion source{{{L"nested.dnh", 2, 3, 4}}, {'a', 0, 'b', 0}, 19};
  cache.write(source);
  Expansion saved;
  check(cache.read(saved) && saved.digest == 19 && saved.source == source.source && saved.inputs.size() == 1);
  check(saved.inputs.front().line == 2 && saved.inputs.front().path == L"nested.dnh");
  auto expansion = path / "42.src";
  std::filesystem::resize_file(expansion, 2);
  check(!cache.read(saved));
  std::filesystem::remove(expansion);
  cache.write(p);
  Program out;
  check(
    cache.read(out)
    && out.code.size() == 1
    && out.code.front().command == pc_push_value
    && out.literals.back().number == 3.
  );
  check(!Cache{path.wstring(), 43}.read(out));
  auto file = path / "42.ir";
  std::filesystem::resize_file(file, 7);
  check(!cache.read(out));
  cache.write(p);
  check(cache.read(out));
  std::fstream stream(file, std::ios::binary | std::ios::in | std::ios::out);
  stream.seekp(-1, std::ios::end);
  stream.put('X');
  stream.close();
  check(!cache.read(out));
  std::filesystem::remove(file);
  std::filesystem::remove(path);
  Program counted;
  counted.blocks = {
    {.length = 9, .name = "counted"},
    {.begin = 9, .arguments = 2, .kind = Routine::builtin, .name = "multiply"}
  };
  counted.literals = {
    {Kind::real, 4., {}},
    {Kind::real, 8., {}}
  };
  counted.code = {
    {.command = pc_push_value},
    {.command = pc_assign},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_loop_count},
    {.command = pc_push_variable},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_call_and_push_result, .operand = 1, .arg = 2},
    {.command = pc_pop},
    {.command = pc_loop_back, .operand = 3}
  };
  check(analyze(counted).has_value() && counted.invariants == 1 && counted.literals.back().number == 32.);
  check(counted.code.back().operand == 3 && counted.code[3].operand == counted.code.size());
  for (auto barrier: {pc_call, pc_yield}) {
    Program suspended;
    suspended.blocks = {
      {.length = 6, .kind = Routine::task, .name = "reader"},
      {.begin = 6, .kind = Routine::binding, .name = "callback"},
      {.begin = 6, .arguments = 2, .kind = Routine::builtin, .name = "add"}
    };
    suspended.literals = {{Kind::real, 1., {}}};
    suspended.code = {
      {.command = pc_push_value},
      {.command = pc_assign},
      {.command = barrier, .operand = 1},
      {.command = pc_push_variable},
      {.command = pc_push_value},
      {.command = pc_call_and_push_result, .operand = 2, .arg = 2}
    };
    auto captured = suspended;
    check(analyze(suspended).has_value() && suspended.code.back().numeric);
    captured.blocks.push_back({.begin = 6, .length = 1, .level = 1, .kind = Routine::task, .name = "writer"});
    captured.code.push_back({.command = pc_assign});
    check(analyze(captured).has_value() && !captured.code[5].numeric);
  }
  Program graph;
  graph.blocks = {
    {.length = 1, .name = "outer"},
    {.begin = 1, .length = 2, .level = 1, .kind = Routine::task, .name = "inner"}
  };
  graph.code = {
    {.command = pc_call, .operand = 1},
    {.command = pc_yield},
    {.command = pc_assign}
  };
  check(analyze(graph).has_value() && graph.blocks[0].escapes && graph.blocks[0].may_yield && graph.blocks[0].effect);
  graph.code[0].arg = 1;
  check(!analyze(graph));
  graph.code[0] = {.command = pc_case_next};
  check(!analyze(graph));
}

void flow_graphs() {
  using enum Op;
  Program branches;
  branches.literals={{Kind::real,-0.,{}},{Kind::boolean,1.,{}},{Kind::real,0.,{}}};
  branches.blocks={{.length=10,.name="join"}};
  branches.code={{.command=pc_case_begin},{.command=pc_push_value,.operand=1},{.command=pc_case_if_not},
    {.command=pc_push_value},{.command=pc_assign},{.command=pc_case_next},{.command=pc_push_value,.operand=2},
    {.command=pc_assign},{.command=pc_case_end},{.command=pc_push_variable}};
  auto conflict=branches;
  conflict.code[6].operand=1;
  check(analyze(branches).has_value()&&branches.code.back().inferred==Kind::real);
  check(branches.literals.size()==3&&std::signbit(branches.literals[1].number)&&!std::signbit(branches.literals[2].number));
  check(analyze(conflict).has_value()&&conflict.code.back().inferred==Kind::empty);
  Program loop;
  loop.blocks={{.length=10,.name="main"},{.begin=10,.length=5,.level=1,.arguments=1,.kind=Routine::loop,.name="body"},
    {.begin=15,.arguments=2,.kind=Routine::builtin,.name="compare"}};
  loop.literals={{Kind::real,5.,{}},{Kind::real,0.,{}}};
  loop.code={{.command=pc_push_value},{.command=pc_assign},{.command=pc_push_value},{.command=pc_push_value,.operand=1},
    {.command=pc_dup2},{.command=pc_call_and_push_result,.operand=2,.arg=2},{.command=pc_loop_ascent},
    {.command=pc_dup},{.command=pc_call,.operand=1,.arg=1},{.command=pc_loop_back,.operand=4},
    {.command=pc_assign,.operand=1},{.command=pc_push_variable,.operand=1},{.command=pc_pop},
    {.command=pc_push_variable},{.command=pc_pop}};
  check(analyze(loop).has_value());
  check(loop.code[11].inferred==Kind::real&&loop.code[13].inferred==Kind::real);
}

void syntax() {
  gstd::script_type_manager types;
  auto compile = [&](std::string source) { return std::make_unique<gstd::script_engine>(&types, source, 0, nullptr); };
  auto script  = compile(
    "let x=0; task Step(){x=1; yield; x=2;} @Verify {assert(x==2,\"resumed\");} @Initialize { Step(); } @MainLoop "
    "{assert(x==1,\"task\");yield;}"
  );
  if (script->get_error()) std::fwprintf(stderr, L"%ls\n", script->get_error_message().c_str());
  check(!script->get_error());
  gstd::script_machine m(script.get());
  m.run();
  m.call("Initialize");
  m.call("MainLoop");
  m.call("Verify");
  check(!m.get_error());
  auto wait = compile(
    "let x=0;let y=0;task A(){times(0){yield;} x=1;loop(2.5){yield;} x=2;}"
    "task B(){y=1;yield;yield;yield;y=2;} @Initialize{A();B();}"
    "@MainLoop{assert(x==1 && y==1,\"wait too short\");yield;}"
    "@Verify{assert(x==2 && y==2,\"wait too long\");}"
  );
  check(!wait->get_error());
  gstd::script_machine waiting(wait.get());
  waiting.run();
  waiting.call("Initialize");
  for (int i = 0; i < 3; ++i) waiting.call("MainLoop");
  waiting.call("Verify");
  check(!waiting.get_error());
  check(compile("function F(){let x;return x;}")->get_error());
  check(compile("let y=length();")->get_error());
  check(compile("let y=\"ab\"[2];")->get_error());
  check(compile("let y=1;let y=2;")->get_error());
  check(!compile("let x = 1; // eof")->get_error());
  check(!compile("task T(){let a=\"}\";/* { */ loop(2){ // }\n yield; }} T();")->get_error());
  check(compile("/* unterminated")->get_error());
  check(!compile("")->get_error());
  auto loops = compile(
    "let a=[0,1];let b=a;loop(4){a[0]=a[0]+2;} if(a[0]==8){a[1]=a[0]+1;} "
    "assert(a[1]==9 && b[0]==0,\"alias\");"
  );
  check(!loops->get_error());
  gstd::script_machine loop(loops.get());
  loop.run();
  check(!loop.get_error());
}

void scheduler() {
  gstd::script_type_manager types;
  for(auto mode:{Jit::off,Jit::sync,Jit::async}){
    engine::script::Runtime runtime;
    runtime.options.mode=mode;
    gstd::script_engine::Installation installation(runtime);
    gstd::script_engine code(&types,
      "let log=0; let seen=0; function Pause(n){loop(n){yield;}} "
      "task A(){loop(2.5){log=log+1;yield;}seen=log;} "
      "task B(){Pause(1.5);log=log*10;yield;} "
      "@Initialize{A();B();A();} @MainLoop{yield;} "
      "@First{assert(log==2,\"first\");} @Second{assert(log==4,\"second\");} "
      "@Third{assert(log==51,\"third\");} @End{assert(seen==51,\"resume\");}",0,nullptr);
    check(!code.get_error());
    gstd::script_machine vm(&code);
    vm.run();vm.call("Initialize");vm.call("First");
    for(auto event:{"Second","Third","End"}){vm.call("MainLoop");vm.call(event);}
    check(!vm.get_error());

    gstd::script_engine waits(&types,
      "let value=0; function Pause(n){ loop(n){ yield; } } "
      "task Wait(n){Pause(n); value=value*10+n;} "
      "@Initialize{Wait(2); Wait(1); Wait(2);} @MainLoop{yield;} "
      "@One{assert(value==1, \"ready task skipped\");} "
      "@Two{assert(value==122, \"combined too many turns\");}",0,nullptr);
    check(!waits.get_error());
    gstd::script_machine ready(&waits);
    ready.run(); ready.call("Initialize");
    ready.call("MainLoop"); ready.call("One");
    ready.call("MainLoop"); ready.call("Two");
    check(!ready.get_error());
  }

}

void reentrant() {
  gstd::script_type_manager types;
  gstd::function            reenter{"Reenter", [](gstd::script_machine* vm, int, gstd::value const*) {
    vm->call("Inner");
    return gstd::value{};
  }, 0};
  gstd::script_engine       code(
    &types,
    "let log=0; task First(){Reenter(); log=log*10+1;yield;}"
    "task Second(){log=log*10+2;yield;log=log*10+3;yield;}"
    "@Inner {Second();} @Initialize {First();}"
    "@Verify {assert(log==23,\"resumed stale task\");}",
    1,
    &reenter
  );
  check(!code.get_error());
  gstd::script_machine vm(&code);
  vm.run();
  vm.call("Initialize");
  vm.call("Verify");
  check(!vm.get_error());
}

void math() {
  namespace m = engine::math;
  auto same   = [](double x, __float128 y) {
    check(std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(static_cast<double>(y)));
  };
  for (int k = 27; k <= 52; ++k) {
    auto d = std::ldexp(1., -k);
    same(dnh_round_product_sum(1. + d, 1. - d, -1.), -d * d);
    same(dnh_round_product_sum(-1. - d, 1. - d, 1.), d * d);
  }
  same(m::atan2(-0., -1.), atan2q(-0., -1.));
  same(m::asin(-0.), asinq(-0.));
  same(m::sin(-0.), sinq(-0.));
  same(m::tan(-0.), tanq(-0.));
  same(m::log(0.), logq(0.));
  same(m::pow(-2., 3.), -8.);
  check(std::isnan(m::log(-1.)) && std::isnan(m::acos(2.)));
  auto const tiny = std::numeric_limits<double>::denorm_min();
  same(dnh_round_product_sum(tiny, .5, tiny), 2 * tiny);
  same(dnh_round_product_sum(tiny, -.5, tiny), 0.);
  same(dnh_round_product_sum(-tiny, .5, -tiny), -2 * tiny);
  for (int i = -1022; i <= 1023; i += 17) {
    double const x = std::ldexp(1.125, i);
    same(m::log(x), logq(x));
    same(m::log10(x), log10q(x));
    same(m::atan(-x), atanq(-x));
    same(m::tan(x), tanq(x));
  }
  for (int i = 1; i <= 1024; ++i) {
    double const x = static_cast<double>(i) / 1024.;
    same(m::sin(x), sinq(x));
    same(m::cos(x), cosq(x));
    same(m::atan(x), atanq(x));
    same(m::tan(x), tanq(x));
    same(m::atan2(x, -.75), atan2q(x, -.75));
    same(m::asin(x), asinq(x));
    same(m::acos(x), acosq(x));
    same(m::log(x), logq(x));
    same(m::log10(x), log10q(x));
    same(m::pow(x, -.75), powq(x, -.75));
  }
}
}  // namespace

int main() {
  pages();
  cells();
  analysis();
  flow_graphs();
  math();
  syntax();
  reentrant();
  scheduler();
  std::puts("script passed");
}
