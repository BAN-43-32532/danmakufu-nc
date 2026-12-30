module;
#include <version>
#include <windows.h>
// CNG declarations require the Windows base types.
#include <bcrypt.h>
#include <dpapi.h>

module dnc.engine.script.native;
import std;
import dnc.engine.core.type;
import dnc.engine.core.job;
import dnc.engine.script;

namespace engine::script {
SigningKey::~SigningKey() { SecureZeroMemory(bytes.data(), bytes.size()); }

namespace {
using enum Op;
using enum Primitive;
// A direct store must also guard an owning wide integer destination.
constexpr auto numeric_limit_high = static_cast<std::uint8_t>(Value::integer_tag >> 56U);
constexpr auto numeric_limit      = static_cast<std::uint8_t>(Value::integer_tag >> 48U);

constexpr auto native_build = DNC_NATIVE_BUILD;
constexpr auto literal      = Trace::registers;

struct Node {
  unsigned  dst{}, left{}, right{literal};
  Primitive op{};
  double    value{};
};

struct Loop {
  unsigned          pc{};
  Trace             trace;
  std::vector<Node> ops;

  auto reg(Instruction const& i, unsigned element = Operand::scalar) -> unsigned {
    if (i.operand) trace.shared = false;
    for (unsigned j = 0; j < trace.size; ++j) {
      auto const& v = trace.inputs[j];
      if (v.level == i.operand && v.slot == i.arg && v.index == element) return j;
    }
    if (trace.size == literal) return literal;
    trace.inputs[trace.size] = {i.operand, i.arg, element};
    return trace.size++;
  }
};

// Only closed, effect-free natural loops may carry values across back edges.
// The caller guards the inferred numeric types and every constant subscript
// before the first write. A failed guard resumes at the original loop header.
auto lower(Program const& p, std::span<Instruction const> body, Loop& loop) -> bool {
  auto number = [&](Instruction const& i, double& out) {
    if (i.command != pc_push_value || i.operand >= p.literals.size()) return false;
    auto const& v = p.literals[i.operand];
    if (v.kind != Kind::real || !std::isfinite(v.number)) return false;
    out = v.number;
    return true;
  };
  auto element = [&](Instruction const& i, Instruction const& sub) {
    double n{};
    if (!number(sub, n) || n < 0 || n >= Operand::scalar || std::trunc(n) != n) return literal;
    return loop.reg(i, static_cast<unsigned>(n));
  };
  if (!body.empty() && body.back().command == pc_yield) {
    loop.trace.suspend = true;
    body               = body.first(body.size() - 1);
  }
  while (!body.empty()) {
    Node        x;
    auto const* b = body.data();
    auto const  n = body.size();
    if (
      n >= 9
      && b[0].command == pc_push_variable_writable
      && b[2].command == pc_check_index
      && b[3].command == pc_push_variable
      && b[5].command == pc_call_and_push_result
      && b[5].primitive == Primitive::index
      && b[5].arg == 2
      && b[7].command == pc_call_and_push_result
      && b[7].arg == 2
      && b[8].command == pc_assign_writable
      && b[0].operand == b[8].operand
      && b[0].arg == b[8].arg
    ) {
      if (!number(b[6], x.value)) return false;
      x.left = element(b[3], b[4]);
      x.dst  = element(b[0], b[1]);
      x.op   = b[7].primitive;
      body   = body.subspan(9);
    } else if (
      n >= 3
      && b[0].command == pc_push_variable
      && b[1].command == pc_call_and_push_result
      && (b[1].primitive == successor || b[1].primitive == predecessor)
      && b[1].arg == 1
      && b[2].command == pc_assign
    ) {
      x.left  = loop.reg(b[0]);
      x.dst   = loop.reg(b[2]);
      x.value = 1.;
      x.op    = b[1].primitive == successor ? add : sub;
      body    = body.subspan(3);
    } else if (
      n >= 4
      && b[0].command == pc_push_variable
      && b[2].command == pc_call_and_push_result
      && b[2].arg == 2
      && b[3].command == pc_assign
    ) {
      x.left = loop.reg(b[0]);
      if (b[1].command == pc_push_variable) {
        x.right = loop.reg(b[1]);
        if (x.right == literal) return false;
      } else if (!number(b[1], x.value)) return false;
      x.dst = loop.reg(b[3]);
      x.op  = b[2].primitive;
      body  = body.subspan(4);
    } else return false;
    if (x.left == literal || x.dst == literal || x.op < add || x.op > Primitive::div) return false;
    loop.trace.inputs[x.dst].written = true;
    loop.ops.push_back(x);
  }
  return !loop.ops.empty();
}

auto collect(Program const& p) -> std::vector<Loop> {
  std::vector<Loop> loops;
  for (auto const& b: p.blocks) {
    auto const body = std::span(p.code).subspan(b.begin, b.length);
    for (unsigned i = 0; i < body.size(); ++i) {
      auto const end = body[i].operand;
      if (
        body[i].command != pc_loop_count
        || end <= i + 1
        || end >= body.size()
        || body[end - 1].command != pc_loop_back
        || body[end - 1].operand != i
        || body[end].command != pc_pop
      )
        continue;
      Loop loop;
      loop.pc = b.begin + i;
      if (lower(p, body.subspan(i + 1, end - i - 2), loop)) loops.push_back(std::move(loop));
    }
  }
  return loops;
}

// Each closed RPN expression starts above the caller's operand stack.
// Symbolic registers are the six volatile Win64 XMMs, allocated by last
// use. Reject a seventh live value rather than spill through a VM upvalue.
struct Step {
  Op        command;
  Primitive primitive;
  unsigned  reg, slot;
  bool      global;
  bool      captured{};
};

// An exit map is a statement boundary with the operand stack at its entry
// depth. All live VM slots reside at their original addresses. Guards are
// checked before any side effect in that statement. Earlier commits stay live.
// Slots refer to their producer until consumed. Numeric uses strengthen a
// variable's entry guard or the scalar check on a successful index read.
enum class SlotRepr : std::uint8_t { f64, raw64, bool_flag };

enum class Scalar : unsigned char { none, remainder, modc, truncate, round, floor, ceil, absolute };

struct FlowOp: Instruction {
  Scalar   scalar{};
  SlotRepr repr{SlotRepr::f64};
  bool     owned{}, generic{}, direct{}, box{}, guard_slot{};
  bool     arithmetic{}, lift{}, promoted{};
  double   immediate{};

  FlowOp(Instruction op): Instruction(op) { numeric &= expression_head - 1; }
};

struct Statement {
  unsigned            pc{}, next{};
  std::vector<FlowOp> code;
  Effects             effects{};
};

struct Flow {
  unsigned               level{}, depth{}, start{~0u}, begin{};
  std::vector<Statement> lines;

  auto frame() const noexcept -> unsigned { return 40u + ((depth + 1u) & ~1u) * 8u; }
};

struct Expression {
  Flow              flow;
  unsigned          pc{}, locals{}, globals{}, capture{}, extent{};
  Output            result{};
  std::vector<Step> steps;
};

// A function may be inlined across file boundaries if it consumes all its
// parameters exactly once, in their original order, then immediately returns
// a scalar expression. Never substitute captured writes or suspension.
auto pure_body(Program const& p, Instruction const& call) -> std::span<Instruction const> {
  if (call.command != pc_call_and_push_result || call.operand >= p.blocks.size()) return {};
  auto const& b = p.blocks[call.operand];
  if (
    b.kind != Routine::function
    || b.escapes
    || b.effect
    || b.may_yield
    || b.arguments != call.arg
    || b.length < call.arg + 3
  )
    return {};
  auto const body = std::span(p.code).subspan(b.begin, b.length);
  if (
    body.back().command != pc_break_routine
    || body[b.length - 2].command != pc_assign
    || body[b.length - 2].operand != b.level
    || body[b.length - 2].arg != 0
  )
    return {};
  for (unsigned j = 0; j < b.arguments; ++j) {
    if (body[j].command != pc_assign || body[j].operand != b.level || body[j].arg != j + 1) return {};
  }
  auto const inner = body.subspan(b.arguments, b.length - b.arguments - 2);
  if (inner.size() < b.arguments) return {};
  for (unsigned j = 0; j < b.arguments; ++j) {
    if (inner[j].command != pc_push_variable || inner[j].operand != b.level || inner[j].arg != j + 1) return {};
  }
  auto const rest  = inner.subspan(b.arguments);
  unsigned   depth = b.arguments;
  for (auto const& i: rest) {
    if (i.command == pc_push_value) ++depth;
    else if (
      i.command == pc_call_and_push_result
      && i.primitive >= add
      && i.primitive <= Primitive::div
      && i.arg == 2
      && depth >= 2
    )
      --depth;
    else return {};
  }
  return depth == 1 ? rest : std::span<Instruction const>{};
}

auto expressions(Program const& p) -> std::vector<Expression> {
  std::vector<Expression> result;
  Expression              x;
  for (auto const& b: p.blocks) {
    auto const body  = std::span(p.code).subspan(b.begin, b.length);
    unsigned   depth = 0, arithmetic = 0;
    auto       reset = [&] {
      x.steps.clear();
      depth = arithmetic = x.locals = x.globals = x.capture = x.extent = 0;
    };
    reset();
    auto push = [&](Instruction const& op) {
      if (op.command == pc_push_value || op.command == pc_push_variable) {
        if (depth >= 6) return false;
        bool const constant = op.command == pc_push_value;
        if (constant && p.literals[op.operand].kind != Kind::real) return false;
        bool const captured = !constant && op.operand && op.operand != b.level;
        if (captured && x.capture && x.capture != op.operand) return false;
        if (captured) x.capture = op.operand;
        auto const slot = constant ? op.operand : op.arg;
        if (slot > static_cast<unsigned>(std::numeric_limits<std::int32_t>::max()) / 8 - 1) return false;
        if (!constant) {
          auto& count = captured ? x.extent : op.operand ? x.locals : x.globals;
          count       = std::ranges::max(count, slot + 1);
        }
        x.steps.push_back({op.command, none, depth++, slot, !op.operand, captured});
        return true;
      }
      if (
        op.command != pc_call_and_push_result
        || op.arg != 2
        || depth < 2
        || op.primitive < add
        || op.primitive > Primitive::div
      )
        return false;
      --depth;
      ++arithmetic;
      x.steps.push_back({op.command, op.primitive, depth - 1, 0, false});
      return true;
    };
    for (unsigned i = 0; i < body.size(); ++i) {
      auto const& op = body[i];
      if (!depth) x.pc = b.begin + i;
      if (push(op)) continue;
      auto const inner = pure_body(p, op);
      if (!inner.empty() && depth >= op.arg) {
        if (std::ranges::all_of(inner, push)) continue;
        reset();
        continue;
      }
      // Avoid paying the call/guard cost for an isolated binary op or
      // a plain sequence of loads already merged by the interpreter.
      if (arithmetic >= 2 && depth) {
        x.result = {b.begin + i - x.pc, depth};
        result.push_back(std::move(x));
        x = {};
      }
      reset();
    }
  }
  return result;
}

constexpr auto     bridge_symbol = std::numeric_limits<unsigned>::max();
constexpr unsigned scalar_base   = NativeRuntimeSymbols::update_id;
constexpr auto     first_symbol  = bridge_symbol - scalar_base - static_cast<unsigned>(Scalar::absolute);

// Only builtin calls on guarded numbers use the scalar ABI. A failed guard restarts the
// statement before effects. Borrowed length keeps the VM's checked call and source line.
// Round 3 P-core screening vs d38801c: DLW4 -861,239 dispatches, -3.01% paired elapsed.
constexpr auto scalar_op(std::string_view name, unsigned arity) noexcept -> Scalar {
  if (arity == 2) {
    if (name == "remainder") return Scalar::remainder;
    if (name == "modc") return Scalar::modc;
  } else if (arity == 1) {
    if (name == "trunc" || name == "truncate") return Scalar::truncate;
    if (name == "round") return Scalar::round;
    if (name == "floor") return Scalar::floor;
    if (name == "ceil") return Scalar::ceil;
    if (name == "absolute") return Scalar::absolute;
  }
  return Scalar::none;
}

auto scalar_address(unsigned ordinal) noexcept -> std::uintptr_t {
  auto address = [](auto fn) { return std::bit_cast<std::uintptr_t>(fn); };
  switch (static_cast<Scalar>(ordinal - scalar_base)) {
  case Scalar::remainder: return address(&scalar::remainder);
  case Scalar::modc     : return address(&scalar::modc);
  case Scalar::truncate : return address(&scalar::truncate);
  case Scalar::round    : return address(&scalar::round);
  case Scalar::floor    : return address(&scalar::floor);
  case Scalar::ceil     : return address(&scalar::ceil);
  case Scalar::absolute : return address(&scalar::absolute);
  default               : return 0;
  }
}

static_assert(max_direct_args <= LeafMeta::argc_mask);
static_assert(max_generic_args <= LeafMeta::argc_mask);
static_assert(max_arithmetic_args <= LeafMeta::argc_mask);

// Only the typed dialects install the $ operators. Keep the portable IR and
// its primitive ordinals unchanged, including when lowering a cached program.
constexpr auto typed_arithmetic(std::string_view name) -> bool {
  constexpr auto names = std::to_array<std::string_view>(
    {"$add",     "$subtract", "$multiply", "$divide", "$quotient", "$remainder", "$power",   "$negative", "$left",
     "$right",   "$and",      "$or",       "$xor",    "$invert",   "add",        "subtract", "multiply",  "divide",
     "negative", "remainder", "power",     "modc",    "compare",   "as_int",     "as_float", "successor", "predecessor",
     "bit_and",  "bit_or",    "bit_xor",   "bit_not", "bit_left",  "bit_right"}
  );
  return std::ranges::contains(names, name);
}

auto regions(Program const& p, std::vector<Expression>& result, NativeRuntimeSymbols const& runtime) -> void {
  auto const expressions_end = result.size();
  bool const typed =
    std::ranges::any_of(p.blocks, [](auto const& r) { return r.kind == Routine::builtin && r.name == "$add"; });
  constexpr auto max_depth = (4096u - 64u) / 8u;
  using enum SlotRepr;
  std::vector<unsigned> stack;
  for (auto const& b: p.blocks) {
    auto       body = std::span(p.code).subspan(b.begin, b.length);
    Expression block;
    auto       flush = [&] {
      auto const& lines = block.flow.lines;
      if (!lines.empty() && (lines.size() > 1 || lines.front().code.size() > Trace::registers
                             || (typed && std::ranges::any_of(lines.front().code, [](auto const& op) {
                                   return op.arithmetic || op.direct || op.generic;
                                 }))))
        result.push_back(std::move(block));
      block = {};
    };
    unsigned pc = 0;
    while (pc < body.size()) {
      auto const first = body[pc].command;
      if (
        !block.flow.lines.empty()
        && (first == pc_case_next || first == pc_loop_back || first == pc_case_begin || first == pc_case_end || first == pc_skip)
      ) {
        block.flow.lines.push_back({pc, pc + 1, {body[pc]}});
        ++pc;
        continue;
      }
      if (
        first != pc_push_value
        && first != pc_push_variable
        && first != pc_push_variable_writable
        && !((first == pc_call || first == pc_call_and_push_result) && !body[pc].arg)
      ) {
        flush();
        ++pc;
        continue;
      }
      Statement line{pc, pc, {}};
      auto&     ops    = line.code;
      auto      locals = block.locals, globals = block.globals, extent = block.extent, capture = block.capture;
      unsigned  high{};
      bool      complete{}, effect{};
      stack.clear();
      auto number = [&](unsigned producer) {
        auto& src = ops[producer];
        if (src.repr == f64) return true;
        if (src.command == pc_push_value) {
          auto const&    lit   = p.literals[src.operand];
          constexpr auto exact = std::int64_t{1} << 53;
          if (lit.kind != Kind::integer || lit.integer < -exact || lit.integer > exact) return false;
          src.promoted  = true;
          src.immediate = static_cast<double>(lit.integer);
        } else if (src.command == pc_push_variable || src.primitive == Primitive::index || src.arithmetic) {
          // After a write only preflight guards may fail. Never replay the write.
          if (effect && src.arithmetic) return false;
          src.lift = typed && !effect;
        } else return false;
        src.repr = f64;
        return true;
      };
      auto consume = [&](FlowOp& op) {
        auto& src = ops[stack.back()];
        op.repr   = src.repr;
        op.owned  = src.owned;
        src.box   = true;
        stack.pop_back();
      };
      for (; pc < body.size() && !complete; ++pc) {
        auto const pos         = static_cast<unsigned>(ops.size());
        auto&      i           = ops.emplace_back(body[pc]);
        auto const op          = i.command;
        auto const depth       = static_cast<unsigned>(stack.size());
        bool const branch      = op == pc_case_if || op == pc_case_if_not || op == pc_loop_if;
        bool const negate_bool = op == pc_call_and_push_result && i.numeric == not_code && i.arg == 1;
        if (depth && ops[stack.back()].owned && op != pc_assign && !branch && !negate_bool && op != pc_pop) break;
        if (
          depth
          && ops[stack.back()].repr == bool_flag
          && !branch
          && !negate_bool
          && op != pc_assign
          && op != pc_pop
          && op != pc_dup
        )
          break;
        if (branch || negate_bool || op == pc_pop) {
          if (depth != 1) break;
          consume(i);
          if (i.repr != bool_flag && !runtime.value_to_bool) break;
          if (negate_bool) {
            i.owned = false;
            i.repr  = bool_flag;
            stack.push_back(pos);
          } else complete = true;
        } else if (
          op == pc_dup
          && depth == 1
          && ops[stack.back()].repr == bool_flag
          && pc + 2 < body.size()
          && body[pc + 2].command == pc_pop
        ) {
          auto const& test = body[pc + 1];
          if ((test.command != pc_case_if && test.command != pc_case_if_not) || test.operand >= body.size()) break;
          auto const& sink = body[test.operand];
          if (sink.command != pc_case_if && sink.command != pc_case_if_not && sink.command != pc_loop_if) break;
          i         = FlowOp(test);
          i.repr    = bool_flag;
          i.operand = ((sink.command == pc_case_if) == (test.command == pc_case_if)) ? sink.operand : test.operand + 1;
          pc       += 2;
          complete  = true;
        } else if (op == pc_push_variable_writable) {
          // The bytecode specializer has checked the complete nine-op shape.
          // The helper validates both subscripts and ownership before storing.
          if (
            depth
            || i.primitive == Primitive::none
            || !runtime.array_update
            || body.size() - pc < 9
            || (i.operand && i.operand != b.level)
            || i.arg > std::numeric_limits<std::int32_t>::max() / 8
          )
            break;
          auto& count = i.operand ? locals : globals;
          count       = std::ranges::max(count, i.arg + 1);
          pc         += 8;
          complete    = true;
        } else if (op == pc_push_variable || op == pc_push_value || op == pc_assign) {
          if (op == pc_push_value) {
            if (i.operand > std::numeric_limits<std::int32_t>::max() / 8) break;
            if (p.literals[i.operand].kind != Kind::real) i.repr = raw64;
          } else {
            if (i.arg > std::numeric_limits<std::int32_t>::max() / 8) break;
            bool const parent = i.operand && i.operand != b.level;
            if (parent && capture && capture != i.operand) break;
            if (parent) capture = i.operand;
            auto& count = parent ? extent : i.operand ? locals : globals;
            count       = std::ranges::max(count, i.arg + 1);
            if (op == pc_push_variable && (runtime.value_assign || runtime.generic_leaf || runtime.array_index))
              i.repr = raw64;
          }
          if (op == pc_assign) {
            if (depth != 1 || b.begin + pc > std::numeric_limits<std::int32_t>::max()) break;
            consume(i);
            if (i.repr != f64 && !runtime.value_assign) break;
            complete = true;
          } else stack.push_back(pos);
        } else if (op == pc_call_and_push_result || op == pc_call) {
          if (depth < i.arg) break;
          if (i.operand >= p.blocks.size()) break;
          auto const& callee = p.blocks[i.operand];
          if (callee.may_reenter || callee.effects.reenters || callee.may_yield || callee.effects.suspends) break;
          line.effects.merge(callee.effects);
          unsigned const start   = depth - i.arg;
          bool const     numeric = i.numeric >= leaf_first && i.numeric < not_code;
          if (op == pc_call_and_push_result && callee.kind == Routine::builtin)
            i.scalar = scalar_op(callee.name, i.arg);
          if (typed && callee.kind == Routine::builtin && typed_arithmetic(callee.name)) {
            if (
              effect
              || !runtime.generic_leaf
              || i.operand > LeafMeta::target_mask
              || !i.arg
              || i.arg > max_arithmetic_args
            )
              break;
            // Pass tagged operands to the same integer operations as the VM.
            // The bridge accepts only doubles and inline integers and returns
            // an empty sentinel before any owning temporary can escape.
            for (unsigned k = start; k < depth; ++k) ops[stack[k]].box = true;
            i.scalar  = Scalar::none;
            i.generic = i.arithmetic = true;
            i.repr                   = raw64;
          } else if (i.scalar != Scalar::none) {
            if (!std::ranges::all_of(std::span(stack).subspan(start), number)) break;
          } else if (
            op == pc_call_and_push_result
            && callee.kind == Routine::builtin
            && i.primitive == Primitive::length
            && i.arg == 1
            && runtime.generic_leaf
            && i.operand <= LeafMeta::target_mask
            && !effect
            && ops[stack[start]].repr == raw64
          ) {
            i.generic = true;
          } else if (numeric) {
            if (i.arg > 6 || !runtime.numeric_bridge || !std::ranges::all_of(std::span(stack).subspan(start), number))
              break;
            if (op != pc_call && i.inferred != Kind::real && i.inferred != Kind::boolean) break;
            if (i.inferred == Kind::boolean) i.repr = bool_flag;
            i.guard_slot = !effect && callee.effects.objects() && !callee.effects.barrier();
            effect       = true;
          } else if (i.primitive == Primitive::index && i.arg == 2 && op != pc_call) {
            // A failing index must never replay a preceding effectful call.
            if (effect || !runtime.array_index || ops[stack[start]].repr != raw64 || !number(stack.back())) break;
            i.repr = raw64;
          } else if (
            runtime.direct_leaf
            && i.operand <= LeafMeta::target_mask
            && i.operand < p.blocks.size()
            && p.blocks[i.operand].kind == Routine::binding
            && callee.direct_numeric
            && callee.return_kind != Kind::integer
            && i.arg <= max_direct_args
            && i.arg == p.blocks[i.operand].arguments
            && (op == pc_call || callee.scalar_overload || i.inferred == Kind::real || i.inferred == Kind::boolean)
          ) {
            if (!std::ranges::all_of(std::span(stack).subspan(start), number)) break;
            i.direct = true;
            // The guarded scalar overload never allocates its array counterpart.
            if (!callee.scalar_overload && callee.effects.observable()) effect = true;
            if (i.inferred == Kind::boolean) i.repr = bool_flag;
          } else if (
            i.operand < p.blocks.size()
            && p.blocks[i.operand].kind == Routine::binding
            && p.blocks[i.operand].leaf
            && runtime.generic_leaf
          ) {
            if (i.arg > max_generic_args || i.operand > LeafMeta::target_mask || i.arg != p.blocks[i.operand].arguments)
              break;
            for (unsigned k = start; k < depth; ++k) ops[stack[k]].box = true;
            i.generic = effect = true;
            if (op != pc_call) {
              if (i.inferred == Kind::boolean) i.repr = bool_flag;
              else if (i.inferred != Kind::real) {
                if (start) break;
                i.repr  = raw64;
                i.owned = true;
              }
            }
          } else {
            if (op == pc_call) break;
            if (
              i.primitive == compare
              && depth == 2
              && i.arg == 2
              && pc + 1 < body.size()
              && body[pc + 1].command >= pc_compare_e
              && body[pc + 1].command <= pc_compare_ne
            ) {
              if (!number(stack[0]) || !number(stack[1])) break;
              ops.emplace_back(body[++pc]).repr = bool_flag;
              stack.assign(1, pos + 1);
              continue;
            }
            if (!((i.primitive >= add && i.primitive <= Primitive::div && i.arg == 2)
                  || ((i.primitive == negate || i.primitive == successor || i.primitive == predecessor) && i.arg == 1)))
              break;
            if (!std::ranges::all_of(std::span(stack).subspan(start), number)) break;
          }
          stack.resize(start);
          if (op == pc_call) {
            if (start) break;
            complete = true;
          } else stack.push_back(pos);
        } else break;
        if (stack.size() > max_depth) break;
        high = std::ranges::max(high, static_cast<unsigned>(stack.size()));
      }
      if (!complete) {
        flush();
        pc = std::ranges::max(pc, line.pc + 1);
        continue;
      }
      if (block.flow.lines.empty()) {
        block.pc         = b.begin + line.pc;
        block.flow.level = b.level;
        block.flow.begin = b.begin;
        block.flow.start = line.pc;
      }
      block.locals     = locals;
      block.globals    = globals;
      block.extent     = extent;
      block.capture    = capture;
      block.flow.depth = std::ranges::max(block.flow.depth, high);
      line.next        = pc;
      block.flow.lines.push_back(std::move(line));
    }
    flush();
  }
  // Region entries win at identical PCs. Remove shadowed expressions
  // before code generation, serialization and index construction.
  std::vector<bool> occupied(p.code.size());
  for (auto i = expressions_end; i < result.size(); ++i) occupied[result[i].pc] = true;
  auto end                 = result.begin() + static_cast<std::ptrdiff_t>(expressions_end);
  auto [rm_first, rm_last] = std::ranges::remove_if(result.begin(), end, [&](auto const& e) { return occupied[e.pc]; });
  result.erase(rm_first, rm_last);
}

using Bytes = std::vector<std::byte>;

struct Fixup {
  unsigned field, pool;
};

// Full-loop invariants are safe here: the preheader is entered only
// after validating a positive count and every source. Preserve operation
// order within each partition and never treat x*0 or x+0 as an identity.
auto invariant(Loop const& loop, Node const& x) noexcept -> bool {
  if (loop.trace.inputs[x.left].written || (x.right != literal && loop.trace.inputs[x.right].written)) return false;
  for (auto const& y: loop.ops) {
    if ((&y != &x && y.dst == x.dst) || y.left == x.dst || y.right == x.dst) return false;
  }
  return true;
}

struct Image {
  Bytes                      text;
  std::vector<Fixup>         fixups;
  std::vector<std::uint64_t> pool;
  std::vector<Trace>         entries;
  bool                       wide{}, baseline{};

  [[nodiscard]] auto flags() const noexcept -> std::uint64_t {
    return static_cast<unsigned>(wide) | (static_cast<unsigned>(baseline) << 1u);
  }

  std::span<std::byte const>     existing;
  static constexpr std::uint64_t abi = 0x444e48000000000dULL;
  // Data on disk is entirely fixed-width. Never persist a C++ pointer, bool,
  // padding byte, callable or the compiler's temporary instruction vectors.
  using LoopRecord                   = std::array<unsigned, 3 + 4 * Trace::registers>;
  using SiteRecord                   = std::array<unsigned, 9>;
  using Header                       = std::array<std::uint64_t, 9>;
  using Digest                       = std::array<unsigned char, 32>;

  struct ProtectedBlob {
    DATA_BLOB value{};

    ~ProtectedBlob() {
      if (value.pbData) {
        SecureZeroMemory(value.pbData, value.cbData);
        LocalFree(value.pbData);
      }
    }
  };

  // Keep the user-scoped protection inside the machine envelope, including for roaming profiles.
  static auto local_key(std::wstring const& directory, Digest& key, bool reading) -> bool {
    if (directory.empty() || (!reading && !io::directories(directory))) return false;
    auto const path     = (std::filesystem::path(directory) / io::native_key).native();
    auto const physical = io::extended_path(path);

    // Serialize cold starts and replacement of foreign blobs. Re-read after acquiring the lock.
    std::unique_ptr<void, decltype(&CloseHandle)> mutex(
      CreateMutexW(nullptr, FALSE, L"Local\\dnc-native-key-v1"), CloseHandle
    );
    if (!mutex) return false;
    auto const wait = WaitForSingleObject(mutex.get(), 5000);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) return false;
    std::unique_ptr<void, decltype(&ReleaseMutex)> release(mutex.get(), ReleaseMutex);
    auto const                                     parent = std::filesystem::path(directory).parent_path();
    if (
      !parent.empty() && (GetFileAttributesW(io::extended_path(parent.native()).c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
    )
      return false;
    if (GetFileAttributesW(io::extended_path(directory).c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) return false;

    auto            context = std::to_array("Danmakufu: New Classic/AOT/native.key/v1");
    DATA_BLOB       entropy{static_cast<DWORD>(context.size() - 1), reinterpret_cast<BYTE*>(context.data())};
    constexpr DWORD silent = CRYPTPROTECT_UI_FORBIDDEN;
    std::unique_ptr<void, decltype(&CloseHandle)> file(
      CreateFileW(
        physical.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr
      ),
      CloseHandle
    );
    if (file.get() == INVALID_HANDLE_VALUE) {
      auto const error_code = GetLastError();
      file.release();
      if (error_code != ERROR_FILE_NOT_FOUND) return false;
    } else {
      BY_HANDLE_FILE_INFORMATION info{};
      if (
        !GetFileInformationByHandle(file.get(), &info)
        || (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))
        || info.nNumberOfLinks != 1
      )
        return false;
      if (!info.nFileSizeHigh && info.nFileSizeLow && info.nFileSizeLow <= 65536) {
        std::vector<unsigned char> bytes(info.nFileSizeLow);
        DWORD                      count{};
        if (!ReadFile(file.get(), bytes.data(), info.nFileSizeLow, &count, nullptr) || count != bytes.size())
          return false;
        DATA_BLOB     blob{count, bytes.data()};
        ProtectedBlob user, plain;
        if (
          CryptUnprotectData(&blob, nullptr, &entropy, nullptr, nullptr, silent, &user.value)
          && CryptUnprotectData(&user.value, nullptr, &entropy, nullptr, nullptr, silent, &plain.value)
          && plain.value.cbData == key.size()
        ) {
          std::ranges::copy(std::span(plain.value.pbData, plain.value.cbData), key.begin());
          return true;
        }
      }
      file.reset();
    }
    // An invalid or absent key is always a miss. Only a fresh compilation may publish a replacement.
    if (reading || BCryptGenRandom(nullptr, key.data(), sizeof key, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return false;
    DATA_BLOB     plain{sizeof key, key.data()};
    ProtectedBlob user, machine;
    if (
      !CryptProtectData(&plain, nullptr, &entropy, nullptr, nullptr, silent, &user.value)
      || !CryptProtectData(
        &user.value, nullptr, &entropy, nullptr, nullptr, silent | CRYPTPROTECT_LOCAL_MACHINE, &machine.value
      )
    )
      return false;
    return io::atomic_write(path, std::as_bytes(std::span(machine.value.pbData, machine.value.cbData)), true)
      .has_value();
  }

  std::wstring const* cache_directory{};
  SigningKey*         signing{};

  auto seal(std::span<std::byte> content, Bytes& token, bool reading) const -> bool {
    if (content.size() > std::numeric_limits<std::int32_t>::max() || (reading && token.size() != sizeof(Digest)))
      return false;
    Digest key{}, digest{};
    {
      if (!signing || !cache_directory) return false;
      std::lock_guard guard(signing->lock);
      if (!signing->ready || signing->directory != *cache_directory) {
        signing->ready = false;
        SecureZeroMemory(signing->bytes.data(), sizeof key);
        if (!local_key(*cache_directory, signing->bytes, reading)) {
          SecureZeroMemory(signing->bytes.data(), sizeof key);
          return false;
        }
        signing->directory = *cache_directory;
        signing->ready     = true;
      }
      key = signing->bytes;
    }
    auto*      first  = reinterpret_cast<PUCHAR>(content.data());
    auto const status = BCryptHash(
      BCRYPT_HMAC_SHA256_ALG_HANDLE,
      key.data(),
      sizeof key,
      first,
      static_cast<ULONG>(content.size()),
      digest.data(),
      sizeof digest
    );
    SecureZeroMemory(key.data(), sizeof key);
    if (status < 0) return false;
    auto bytes = std::as_bytes(std::span(digest));
    if (!reading) {
      token.assign(bytes.begin(), bytes.end());
      return true;
    }
    std::byte difference{};
    for (std::size_t i = 0; i < bytes.size(); ++i) difference |= token[i] ^ bytes[i];
    return difference == std::byte{};
  }

  std::array<double, 16>* times{};

  auto open(
    std::span<std::byte>     stream,
    std::uint64_t            key,
    Program const&           p,
    std::vector<Loop>&       loops,
    std::vector<Expression>& sites
  ) -> bool {
    if (stream.size() < sizeof(Header)) return false;
    Header h{};
    std::ranges::copy(stream.first(sizeof h), std::as_writable_bytes(std::span(h)).begin());
    baseline = (h[1] & 2u) != 0;
    if (
      h[0] != abi
      || h[1] != flags()
      || !h[2]
      || h[2] > std::numeric_limits<std::int32_t>::max()
      || h[3] > h[2] / 4
      || h[4] > (std::numeric_limits<std::int32_t>::max() - h[2]) / 8
      || h[5] > p.code.size()
      || h[6] > p.code.size() * 2
      || h[7] != key
      || h[8] != native_build
    )
      return false;
    auto const length = sizeof h
                      + h[3] * sizeof(Fixup)
                      + h[4] * 8
                      + (h[5] + h[6]) * 4
                      + h[2]
                      + h[5] * sizeof(LoopRecord)
                      + h[6] * sizeof(SiteRecord);
    if (length + sizeof(Digest) != stream.size()) return false;
    auto const sig = stream.subspan(length);
    Bytes      token(sig.begin(), sig.end());
    {
      CacheTimer auth(times, 2);
      if (!seal(stream.first(length), token, true)) return false;
    }
    CacheTimer decode(times, 4);
    auto       part = stream.first(length).subspan(sizeof h);
    auto       read = [&](auto& array, std::size_t count) {
      array.resize(count);
      auto bytes = std::as_writable_bytes(std::span(array));
      std::ranges::copy(part.first(bytes.size()), bytes.begin());
      part = part.subspan(bytes.size());
    };
    read(fixups, h[3]);
    read(pool, h[4]);
    std::vector<unsigned> starts;
    read(starts, h[5] + h[6]);
    auto metadata = part.subspan(h[2]);
    part          = part.first(h[2]);
    if (starts.empty() || starts.front() != 0 || starts.back() >= part.size()) return false;
    for (std::size_t i = 1; i < starts.size(); ++i)
      if (starts[i] <= starts[i - 1] || starts[i] % 16u) return false;
    std::size_t end = 0;
    for (auto const& fix: fixups) {
      if (
        (fix.pool < first_symbol && fix.pool >= pool.size())
        || fix.field < end
        || fix.field > part.size()
        || part.size() - fix.field < 4
      )
        return false;
      unsigned v;
      std::ranges::copy(part.subspan(fix.field, sizeof v), std::as_writable_bytes(std::span(&v, 1)).begin());
      if (v || fix.field < 2) return false;
      auto const next = std::ranges::upper_bound(starts, fix.field);
      if (next == starts.begin() || fix.field < *(next - 1) + 2 || (next != starts.end() && fix.field + 4 > *next))
        return false;
      auto const modrm = std::to_integer<unsigned>(part[fix.field - 1]);
      if (fix.pool >= first_symbol) {
        if (part[fix.field - 2] != std::byte{0xff} || modrm != 0x15) return false;
      } else if ((modrm & 0xc7u) != 5u) return false;
      end = fix.field + 4;
    }
    auto pop = [&](auto& record) {
      std::ranges::copy(metadata.first(sizeof record), std::as_writable_bytes(std::span(record)).begin());
      metadata = metadata.subspan(sizeof record);
    };
    std::vector<Loop> saved(h[5]);
    for (auto& item: saved) {
      LoopRecord r;
      pop(r);
      if (r[0] >= p.code.size() || p.code[r[0]].command != pc_loop_count || r[1] > Trace::registers || r[2] > 3)
        return false;
      item.pc   = r[0];
      auto& t   = item.trace;
      t.size    = r[1];
      t.suspend = (r[2] & 1u) != 0;
      t.shared  = (r[2] & 2u) != 0;
      for (unsigned i = 0; i < t.size; ++i) {
        auto j = 3 + i * 4;
        if (r[j + 3] > 1) return false;
        t.inputs[i] = {r[j], r[j + 1], r[j + 2], r[j + 3] != 0};
      }
    }
    std::vector<Expression> restored(h[6]);
    for (auto& e: restored) {
      SiteRecord r;
      pop(r);
      if (
        r[0] >= p.code.size()
        || r[5] > p.code.size() - r[0]
        || r[6] > 6
        || (r[7] != ~0u && (r[7] > r[0] || r[8] > (4096u - 64u) / 8u || r[5] || r[6]))
        || (r[7] == ~0u && (!r[5] || !r[6]))
      )
        return false;
      e.pc         = r[0];
      e.locals     = r[1];
      e.globals    = r[2];
      e.capture    = r[3];
      e.extent     = r[4];
      e.result     = {r[5], r[6]};
      e.flow.start = r[7];
      e.flow.depth = r[8];
    }
    loops = std::move(saved);
    sites = std::move(restored);
    for (auto const& loop: loops) {
      auto t   = loop.trace;
      t.offset = starts[entries.size()];
      entries.push_back(t);
    }
    offsets.assign(starts.begin() + static_cast<std::ptrdiff_t>(loops.size()), starts.end());
    existing = part;
    return true;
  }

  auto pos() const noexcept -> unsigned { return static_cast<unsigned>(text.size()); }

  auto append(std::byte b) -> void { text.push_back(b); }

  auto emit(std::initializer_list<unsigned> bytes) -> void {
    for (auto b: bytes) append(static_cast<std::byte>(b));
  }

  auto word(unsigned v) -> void {
    for (auto b: std::bit_cast<std::array<std::byte, sizeof(v)>>(v)) append(b);
  }

  auto constant(double v) -> void {
    auto const bits = std::bit_cast<std::uint64_t>(v);
    auto const slot = static_cast<unsigned>(std::ranges::find(pool, bits) - pool.begin());
    if (slot == pool.size()) pool.push_back(bits);
    fixups.push_back({pos(), slot});
    word(0);
  }

  // Win64 leaf ABI: RCX points at checked local doubles, EDX holds the
  // positive trip count. Never retain pointers to a moving VM stack.
  auto compile(Loop const& loop, bool optimize) -> void {
    auto t = loop.trace;
    while (pos() % 16u) emit({0x90});
    t.offset = pos();
    entries.push_back(t);
    auto const load = [&] {
      for (unsigned j = 0; j < t.size; ++j) emit({0xf2, 0x0f, 0x10, 0x41 + j * 8, j * 8});
    };
    auto const save = [&] {
      for (unsigned j = 0; j < t.size; ++j)
        if (t.inputs[j].written) emit({0xf2, 0x0f, 0x11, 0x41 + j * 8, j * 8});
    };
    // Value numbering within one iteration. Invalidate on every write
    // to a source or result, including writes which alias an input.
    auto arithmetic = [&](Node const& x) {
      unsigned const opcode = x.op == add ? 0x58u : x.op == sub ? 0x5cu : x.op == mul ? 0x59u : 0x5eu;
      auto           dst    = x.dst;
      if (wide) {
        // VEX.NDS scalar arithmetic. No contraction or reciprocal rewrites.
        emit({0xc5, 0xfb - (x.left << 3u), opcode});
      } else {
        if (dst != x.left) {
          if (dst == x.right) dst = literal;
          emit({0x66, 0x0f, 0x28, 0xc0 + dst * 8 + x.left});
        }
        emit({0xf2, 0x0f, opcode});
      }
      if (x.right == literal) {
        emit({dst * 8 + 5});
        constant(x.value);
      } else emit({0xc0 + dst * 8 + x.right});
      if (dst != x.dst) emit({0x66, 0x0f, 0x28, 0xc0 + x.dst * 8 + dst});
    };
    if (optimize) {
      load();
      for (auto const& x: loop.ops)
        if (invariant(loop, x)) arithmetic(x);
    }
    auto const head = pos();
    if (!optimize) load();
    std::array<Node const*, Trace::registers> definitions{};
    for (auto const& x: loop.ops) {
      if (optimize && invariant(loop, x)) continue;
      auto const common = std::ranges::find_if(definitions, [&](Node const* y) {
        return optimize
            && y
            && y->op == x.op
            && y->left == x.left
            && y->right == x.right
            && std::bit_cast<std::uint64_t>(y->value) == std::bit_cast<std::uint64_t>(x.value);
      });
      if (common != definitions.end()) {
        if (x.dst != (*common)->dst) emit({0x66, 0x0f, 0x28, 0xc0 + x.dst * 8 + (*common)->dst});
      } else arithmetic(x);
      for (auto& prior: definitions) {
        if (prior && (prior->left == x.dst || prior->right == x.dst || prior->dst == x.dst)) prior = nullptr;
      }
      if (x.dst != x.left && x.dst != x.right) definitions[x.dst] = &x;
    }
    if (!optimize) save();
    emit({0xff, 0xca});                    // dec edx
    if (t.suspend) emit({0x74, 5, 0xe9});  // tail jump into the next proven equivalent continuation
    else emit({0x0f, 0x85});
    word(head - (pos() + 4));
    if (optimize) save();
    if (wide) emit({0xc5, 0xf8, 0x77});
    emit({0xc3});
  }

  std::vector<unsigned> offsets;

  auto flow(Flow const& plan) -> void;

  auto expression(Expression const& e, bool optimize) -> void {
    while (pos() % 16u) emit({0x90});
    offsets.push_back(pos());
    if (!e.flow.lines.empty()) {
      flow(e.flow);
      return;
    }
    // RCX=locals, RDX=globals, R8=batch, R9=immutable constants.
    // A failing NaN-box guard returns false without changing VM state.
    // Batch is passed by address. Capture one lexical parent only after
    // checking its actual level and extent. Nested dynamic callers deopt.
    static_assert(
      std::meta::offset_of(^^Batch::results).bytes == 24 && std::meta::offset_of(^^Batch::outer).bytes == 72
    );
    if (e.capture) emit({0x49, 0x8b, 0x40, std::meta::offset_of(^^Batch::outer).bytes});  // mov rax,[r8+outer]
    std::array<Step const*, 6> live{};
    for (auto const& s: e.steps) {
      auto const r = s.reg;
      if (s.command == pc_call_and_push_result) {
        auto const opcode = s.primitive == add ? 0x58u
                          : s.primitive == sub ? 0x5cu
                          : s.primitive == mul ? 0x59u
                                               : 0x5eu;
        if (wide) emit({0xc5, 0xfb - r * 8, opcode, 0xc0 + r * 8 + r + 1});
        else emit({0xf2, 0x0f, opcode, 0xc0 + r * 8 + r + 1});
        live[r] = live[r + 1] = nullptr;
        continue;
      }
      unsigned j = 0;
      if (optimize)
        for (; j < r; ++j) {
          auto const* t = live[j];
          if (t && t->command == s.command && t->slot == s.slot && t->global == s.global && t->captured == s.captured)
            break;
        }
      if (optimize && j < r) {
        emit({0x66, 0x0f, 0x28, 0xc0 + r * 8 + j});
      } else if (s.command == pc_push_value) {
        emit({0xf2, 0x41, 0x0f, 0x10, 0x81 + r * 8});
        word(s.slot * 8);
      } else {
        auto const base = s.captured ? 0u : s.global ? 2u : 1u;
        emit({0x66, 0x81, 0xb8 + base});
        word(s.slot * 8 + 6);
        emit({numeric_limit, numeric_limit_high, 0x72, 3, 0x31, 0xc0, 0xc3});
        emit({0xf2, 0x0f, 0x10, 0x80 + base + r * 8});
        word(s.slot * 8);
      }
      live[r] = &s;
    }
    for (unsigned r = 0; r < e.result.produced; ++r)
      emit(
        {0xf2,
         0x41,
         0x0f,
         0x11,
         0x40 + r * 8,
         static_cast<unsigned>(std::meta::offset_of(^^Batch::results).bytes) + r * 8}
      );
    emit({0xb8, 1, 0, 0, 0, 0xc3});
  }

  auto serialize(std::uint64_t key, std::span<Loop const> loops, std::span<Expression const> plans) const -> Bytes {
    // All relocations are PC-relative references into this immutable pool.
    // No process address, helper address or external symbol is serialized.
    Bytes result;
    auto  append = [&](auto view) {
      auto const src = std::as_bytes(view);
      result.insert(result.end(), src.begin(), src.end());
    };
    Header const header{
      abi, flags(), text.size(), fixups.size(), pool.size(), entries.size(), offsets.size(), key, native_build
    };
    append(std::span(header));
    append(std::span(fixups));
    append(std::span(pool));
    for (auto const& entry: entries) append(std::span(&entry.offset, 1));
    append(std::span(offsets));
    append(std::span(text));
    for (auto const& item: loops) {
      auto const& t = item.trace;
      LoopRecord  r{item.pc, t.size, static_cast<unsigned>(t.suspend) + 2u * static_cast<unsigned>(t.shared)};
      for (unsigned i = 0; i < t.size; ++i) {
        auto const& a = t.inputs[i];
        auto        j = 3 + i * 4;
        r[j]          = a.level;
        r[j + 1]      = a.slot;
        r[j + 2]      = a.index;
        r[j + 3]      = static_cast<unsigned>(a.written);
      }
      append(std::span(r));
    }
    for (auto const& e: plans) {
      SiteRecord r{
        e.pc, e.locals, e.globals, e.capture, e.extent, e.result.consumed, e.result.produced, e.flow.start, e.flow.depth
      };
      append(std::span(r));
    }
    Bytes token;
    if (!seal(result, token, false)) return {};
    append(std::span(token));
    return result;
  }
};

// Win64 RCX and RDX carry standard leaf arguments, R8 is the batch.
// R10 holds the batch between calls. All exits share the same stack epilog.
auto Image::flow(Flow const& plan) -> void {
  struct Edge {
    unsigned at, pc;
  };

  std::vector<Edge>     edges, labels;
  std::vector<unsigned> exits;
  constexpr unsigned    shadow = 32;  // x64 home space
  unsigned const        frame  = plan.frame();
  emit({0x48, 0x81, 0xec});
  word(frame);
  emit({0x4d, 0x89, 0xc2});  // r10 = r8
  emit({0x4c, 0x89, 0x94, 0x24});
  word(frame - 8);
  // R9 holds the constant pool across arithmetic statements; R11 keeps
  // the mutable frame base. Both are volatile at calls and branch joins.
  bool     constants_loaded = false;
  unsigned loaded           = ~0u;
  auto     load_base        = [&](unsigned field) {
    if (loaded != field) {
      emit({0x4d, 0x8b, 0x5a, field});
      loaded = field;
    }
  };
  auto base = [&](Instruction const& i) {
    if (i.command == pc_push_value) return static_cast<unsigned>(std::meta::offset_of(^^Batch::constants).bytes);
    if (!i.operand) return static_cast<unsigned>(std::meta::offset_of(^^Batch::globals).bytes);
    return static_cast<unsigned>(
      i.operand == plan.level ? std::meta::offset_of(^^Batch::locals).bytes : std::meta::offset_of(^^Batch::outer).bytes
    );
  };

  struct Spill {
    unsigned reg, slot;
  };

  auto stack = [&](bool write, Spill position) {
    auto const [reg, slot] = position;
    emit({0xf2, 0x0f, write ? 0x11u : 0x10u, 0x84 + reg * 8, 0x24});
    word(shadow + slot * 8);
  };
  auto leave = [&](unsigned pc) {
    emit({0xb8});
    word(pc);
    emit({0xe9});
    exits.push_back(pos());
    word(0);
  };
  auto jump = [&](unsigned pc) {
    edges.push_back({pos(), pc});
    word(0);
  };
  auto patch = [&](unsigned at, unsigned to) {
    unsigned const d = to - at - 4;
    std::ranges::copy(std::as_bytes(std::span(&d, 1)), text.data() + at);
  };
  // Each branch target starts with a canonical VM frame. Between targets
  // retain proven slot guards and the most recently assigned double in XMM5.
  std::vector<unsigned> joins;
  for (auto const& line: plan.lines)
    for (auto const& i: line.code)
      if (
        i.command == pc_case_if
        || i.command == pc_case_if_not
        || i.command == pc_loop_if
        || i.command == pc_loop_back
        || i.command == pc_case_next
      )
        joins.push_back(i.operand);
  std::ranges::sort(joins);
  std::vector<std::uint64_t> guarded;
  auto const                 slot_key = [&](Instruction const& op) {
    return (static_cast<std::uint64_t>(base(op)) << 32U) | static_cast<std::uint32_t>(op.arg);
  };
  constexpr auto invalid   = ~std::uint64_t{};
  auto           forwarded = invalid;
  using enum SlotRepr;
  using Symbols = NativeRuntimeSymbols;
  auto call     = [&](unsigned id, bool check) {
    emit({0xff, 0x15});
    fixups.push_back({pos(), bridge_symbol - id});
    word(0);
    constants_loaded = false;
    loaded           = ~0u;
    forwarded        = invalid;
    emit({0x4c, 0x8b, 0x94, 0x24});
    word(frame - 8);
    if (check) {
      emit({0x41, 0x80, 0x7a, std::meta::offset_of(^^Batch::failed).bytes, 0, 0x0f, 0x85});
      exits.push_back(pos());
      word(0);
    }
  };
  auto normalize = [&] {
    // Preserve every binary64 bit except a collision with a boxed tag.
    emit({0x66, 0x48, 0x0f, 0x7e, 0xc2, 0x48, 0x89, 0xd0, 0x48, 0xc1, 0xe8, 48, 0x3d, numeric_limit, numeric_limit_high,
          0,    0,    0x72, 10,   0x48, 0xba});
    word(0);
    word(0x7ff80000);
    emit({0x66, 0x48, 0x0f, 0x6e, 0xc2});
  };
  for (auto const& line: plan.lines) {
    labels.push_back({pos(), line.pc});
    if (std::ranges::binary_search(joins, line.pc)) {
      constants_loaded = false;
      loaded           = ~0u;
      forwarded        = invalid;
      guarded.clear();
    }
    bool mapped = false;
    for (auto const& i: line.code) {
      if (i.command != pc_push_variable && i.command != pc_assign) continue;
      if (i.command == pc_assign && i.repr != f64) continue;
      if (std::ranges::find(guarded, slot_key(i)) != guarded.end()) continue;
      if (!mapped) {
        emit({0xb8});
        word(line.pc);
        mapped = true;
      }
      load_base(base(i));
      if (i.repr == raw64 || i.lift) {
        // Only the exact empty sentinel fails a borrowed read.
        emit({0x48, 0xba});
        word(0);
        word(static_cast<std::uint32_t>(Value::empty_tag >> 32U));
        emit({0x49, 0x39, 0x93});
        word(i.arg * 8);
        emit({0x0f, 0x84});
      } else {
        guarded.push_back(slot_key(i));
        emit({0x66, 0x41, 0x81, 0xbb});
        word(i.arg * 8 + 6);
        if (i.command == pc_assign) {
          // A first write may target the empty sentinel. All other tagged
          // destinations require the VM's type and ownership checks.
          emit({numeric_limit, numeric_limit_high, 0x72, 16});
          emit({0x66, 0x41, 0x81, 0xbb});
          word(i.arg * 8 + 6);
          emit(
            {static_cast<std::uint8_t>(Value::empty_tag >> 48U),
             static_cast<std::uint8_t>(Value::empty_tag >> 56U),
             0x0f,
             0x85}
          );
        } else emit({numeric_limit, numeric_limit_high, 0x0f, 0x83});
      }
      exits.push_back(pos());
      word(0);
    }
    unsigned           depth  = 0;
    bool               invert = false;
    // Use volatile xmm2..5 for the first four live prefixes. Only
    // deeper stacks and arguments crossing an ABI call require memory.
    constexpr unsigned kept   = 3;
    auto               prefix = [&](bool save, unsigned reg, unsigned slot) {
      if (slot >= kept) stack(save, {reg, slot});
      else {
        auto src = save ? reg : slot + 2;
        auto dst = save ? slot + 2 : reg;
        emit({0x66, 0x0f, 0x28, 0xc0u + dst * 8 + src});
      }
    };
    auto save_args = [&] {
      if (!depth) return;
      for (unsigned k = 0; k < std::ranges::min(depth - 1, kept); ++k) stack(true, {k + 2, k});
      stack(true, {0, depth - 1});
    };
    auto restore_prefix = [&] {
      for (unsigned k = 0; k < std::ranges::min(depth, kept); ++k) stack(false, {k + 2, k});
    };
    auto truth = [&](FlowOp const& src) {
      if (src.repr == bool_flag) return;
      emit({0x66, 0x48, 0x0f, 0x7e, 0xc1, 0xba});  // rcx = bits
      word(src.owned);
      call(Symbols::bool_id, false);
    };
    // XMM0 holds a borrowed value. Inline integers carry 48 signed bits,
    // so conversion to binary64 is exact. Other tags resume at this statement.
    auto lift_integer = [&] {
      emit({0x66, 0x48, 0x0f, 0x7e, 0xc2, 0x48, 0x89, 0xd0, 0x48, 0xc1, 0xe8, 48, 0x3d});
      word(static_cast<unsigned>(Value::integer_tag >> 48U));
      emit({0x0f, 0x82});
      auto const real = pos();
      word(0);
      emit({0xb8});
      word(line.pc);
      emit({0x0f, 0x85});
      exits.push_back(pos());
      word(0);
      emit({0x48, 0xc1, 0xe2, 16, 0x48, 0xc1, 0xfa, 16, 0xf2, 0x48, 0x0f, 0x2a, 0xc2});
      patch(real, pos());
    };
    for (auto const& i: line.code) {
      auto const op = i.command;
      auto const pc = plan.begin + line.pc + static_cast<unsigned>(&i - line.code.data());
      if (op == pc_push_variable_writable) {
        load_base(base(i));
        emit({0x4c, 0x89, 0xd1, 0x49, 0x8d, 0x93});
        word(i.arg * 8);
        emit({0x41, 0xb8});
        word(pc);
        call(Symbols::update_id, false);
        emit({0x84, 0xc0, 0xb8});
        word(line.pc);
        emit({0x0f, 0x84});
        exits.push_back(pos());
        word(0);
        std::erase(guarded, slot_key(i));
      } else if (op == pc_push_variable || op == pc_push_value) {
        if (depth) prefix(true, 0, depth - 1);
        if (i.promoted) {
          emit({0xf2, 0x0f, 0x10, 0x05});
          constant(i.immediate);
        } else if (op == pc_push_variable && forwarded == slot_key(i)) emit({0x66, 0x0f, 0x28, 0xc5});
        else {
          if (op == pc_push_value) {
            if (!constants_loaded) emit({0x4d, 0x8b, 0x4a, base(i)});
            constants_loaded = true;
          } else load_base(base(i));
          emit({0xf2, 0x41, 0x0f, 0x10, op == pc_push_value ? 0x81u : 0x83u});
          word((op == pc_push_value ? i.operand : i.arg) * 8);
        }
        if (i.lift) lift_integer();
        ++depth;
      } else if (op == pc_assign) {
        if (i.repr != f64) {
          if (i.repr == bool_flag) {
            if (invert) emit({0x34, 1});
            emit({0x44, 0x0f, 0xb6, 0xc0, 0x48, 0xba});
            word(0);
            word(static_cast<std::uint32_t>(Value::boolean_tag >> 32U));
            emit({0x49, 0x09, 0xd0});
          } else emit({0x66, 0x49, 0x0f, 0x7e, 0xc0});  // r8 = rhs
          load_base(base(i));
          unsigned done = 0;
          if (i.repr == raw64 && !i.owned) {
            // Route all tagged sources and destinations through ownership-aware helpers.
            // R8 retains the original bits for either the store or the helper.
            emit({0x4c, 0x89, 0xc0, 0x48, 0xc1, 0xe8, 48, 0x3d, numeric_limit, numeric_limit_high, 0, 0, 0x0f, 0x83});
            auto const boxed = pos();
            word(0);
            emit({0x66, 0x41, 0x81, 0xbb});
            word(i.arg * 8 + 6);
            emit({numeric_limit, numeric_limit_high, 0x0f, 0x83});
            auto const typed = pos();
            word(0);
            emit({0x4d, 0x89, 0x83});  // mov [r11 + slot], r8
            word(i.arg * 8);
            emit({0xe9});
            done = pos();
            word(0);
            patch(boxed, pos());
            patch(typed, pos());
          }
          emit({0x4c, 0x89, 0xd1, 0x49, 0x8d, 0x93});
          word(i.arg * 8);
          emit({0x41, 0xb9});
          word(pc | (static_cast<unsigned>(i.owned) << 31u));
          call(Symbols::assign_id, true);
          if (done) patch(done, pos());
          // The slow path may have committed a non-numeric value.
          std::erase(guarded, slot_key(i));
          continue;
        }
        load_base(base(i));
        emit({0xf2, 0x41, 0x0f, 0x11, 0x83});
        word(i.arg * 8);
        forwarded  = invalid;
        // Only materialize the forwarding register if the successor reads it.
        auto index = static_cast<std::size_t>(&line - plan.lines.data());
        if (index + 1 < plan.lines.size() && std::ranges::any_of(plan.lines[index + 1].code, [&](auto const& read) {
          return read.command == pc_push_variable && slot_key(read) == slot_key(i);
        })) {
          emit({0x66, 0x0f, 0x28, 0xe8});
          forwarded = slot_key(i);
        }
      } else if (op == pc_case_next || op == pc_loop_back) {
        emit({0xe9});
        jump(i.operand);
      } else if (op == pc_case_if || op == pc_case_if_not || op == pc_loop_if) {
        truth(i);
        emit({0x84, 0xc0, 0x0f, ((op == pc_case_if) != invert) ? 0x85u : 0x84u});
        jump(i.operand);
      } else if (op == pc_pop) {
        if (i.owned) truth(i);
      } else if (op >= pc_compare_e && op <= pc_compare_ne) {
        // Compare rhs with lhs. Unordered sorts after equal and less in Woo.
        if (op == pc_compare_e || op == pc_compare_ne) {
          emit({0x0f, 0x94, 0xc0, 0x0f, 0x9b, 0xc2, 0x20, 0xd0});
          invert = op == pc_compare_ne;
        } else {
          unsigned const cc = op == pc_compare_l  ? 0x97u
                            : op == pc_compare_le ? 0x93u
                            : op == pc_compare_g  ? 0x92u
                                                  : 0x96u;
          emit({0x0f, cc, 0xc0});
        }
      } else if (op == pc_call_and_push_result || op == pc_call) {
        if (i.numeric == not_code) {
          truth(*(&i - 1));
          invert = !invert;
          continue;
        }
        if (i.primitive == Primitive::index) {
          save_args();
          depth -= 2;
          emit({0x48, 0x8b, 0x8c, 0x24});
          word(shadow + depth * 8);
          emit({0x66, 0x0f, 0x28, 0xc8, 0x4c, 0x8d, 0x84, 0x24});  // xmm1 = index, r8 = out
          word(shadow + depth * 8);
          call(Symbols::index_id, false);
          emit({0x84, 0xc0, 0xb8});
          word(line.pc);
          emit({0x0f, 0x84});
          exits.push_back(pos());
          word(0);
          if (i.repr == f64 && !i.lift) {
            emit({0x66, 0x81, 0xbc, 0x24});
            word(shadow + depth * 8 + 6);
            emit({numeric_limit, numeric_limit_high, 0x0f, 0x83});
            exits.push_back(pos());
            word(0);
          }
          restore_prefix();
          stack(false, {0, depth});
          ++depth;
        } else if (i.scalar != Scalar::none) {
          depth -= i.arg;
          // Windows x64: only the live prefix needs spilling. Arguments stay in xmm0/1.
          for (unsigned k = 0; k < std::ranges::min(depth, kept); ++k) stack(true, {k + 2, k});
          if (i.arg == 2) {
            emit({0x66, 0x0f, 0x28, 0xc8});
            prefix(false, 0, depth);
          }
          call(scalar_base + static_cast<unsigned>(i.scalar), false);
          restore_prefix();
          ++depth;
        } else if (i.generic || i.direct || i.numeric >= leaf_first) {
          bool const by_target = i.generic || i.direct;
          save_args();
          depth -= i.arg;
          emit({0x4c, 0x89, 0xd1, 0xba});
          word(
            by_target ? LeafMeta::encode(i.operand, i.arg, i.arithmetic, op == pc_call)
                      : binding_tag(i.numeric - leaf_first, line.pc, i.guard_slot)
          );
          emit({0x4c, 0x8d, 0x84, 0x24});
          word(shadow + depth * 8);
          emit({0x41, 0xb9});
          word(by_target ? pc : static_cast<unsigned>(i.line));
          if (line.effects.barrier()) guarded.clear();
          call(i.direct ? Symbols::direct_id : i.generic ? Symbols::generic_id : i.numeric - leaf_first, true);
          if (i.arithmetic) {
            // Empty result denotes a failed input guard or a wide result.
            emit({0x48, 0xba});
            word(0);
            word(static_cast<unsigned>(Value::empty_tag >> 32U));
            emit({0x48, 0x39, 0xd0, 0x0f, 0x85});
            auto const valid = pos();
            word(0);
            leave(line.pc);
            patch(valid, pos());
          }
          if (op == pc_call) continue;
          restore_prefix();
          if (i.generic) {
            if (i.repr == bool_flag) emit({0x83, 0xe0, 1});
            else emit({0x66, 0x48, 0x0f, 0x6e, 0xc0});
          } else if (i.repr == bool_flag) emit({0xf2, 0x0f, 0x2c, 0xc0});
          ++depth;
        } else if (i.primitive == negate) {
          emit({0x66, 0x48, 0x0f, 0x7e, 0xc0, 0x48, 0x0f, 0xba, 0xf8, 63, 0x66, 0x48, 0x0f, 0x6e, 0xc0});
        } else if (i.primitive == successor || i.primitive == predecessor) {
          emit({0xf2, 0x0f, i.primitive == successor ? 0x58u : 0x5cu, 0x05});
          constant(1.);
        } else {
          --depth;
          if (i.primitive == compare) {
            prefix(false, 1, depth - 1);
            emit({0x66, 0x0f, 0x2e, 0xc1});
          } else {
            emit({0x66, 0x0f, 0x28, 0xc8});
            prefix(false, 0, depth - 1);
            auto const code = i.primitive == add ? 0x58u
                            : i.primitive == sub ? 0x5cu
                            : i.primitive == mul ? 0x59u
                                                 : 0x5eu;
            emit({0xf2, 0x0f, code, 0xc1});
          }
        }
        if (i.lift) lift_integer();
        if (i.box && i.repr == f64 && !i.generic && i.primitive != Primitive::index) normalize();
      }
    }
  }
  leave(plan.lines.back().next);
  for (auto edge: edges) {
    auto label = std::ranges::lower_bound(labels, edge.pc, {}, &Edge::pc);
    if (label != labels.end() && label->pc == edge.pc) patch(edge.at, label->at);
    else {
      patch(edge.at, pos());
      leave(edge.pc);
    }
  }
  for (auto at: exits) patch(at, pos());
  emit({0x48, 0x81, 0xc4});
  word(frame);
  emit({0xc3});
}

struct Page {
  std::byte*                    address{};
  std::vector<Trace>            entries;
  std::vector<unsigned>         offsets;
  std::vector<SiteMeta>         meta;
  std::vector<RUNTIME_FUNCTION> unwind;
  bool                          registered{};
  Page()                               = default;
  Page(Page const&)                    = delete;
  auto operator=(Page const&) -> Page& = delete;

  ~Page() {
    if (registered) RtlDeleteFunctionTable(unwind.data());
    if (address) VirtualFree(address, 0, MEM_RELEASE);
  }

  auto install(
    Image const&                image,
    std::span<std::byte const>  code,
    std::span<Expression const> plans,
    Options const&              options
  ) -> bool {
    if (address) return false;
    Page next;
    if (!next.prepare(image, code, plans, options)) return false;
    address = std::exchange(next.address, nullptr);
    entries.swap(next.entries);
    offsets.swap(next.offsets);
    meta.swap(next.meta);
    unwind.swap(next.unwind);
    registered = std::exchange(next.registered, false);
    return true;
  }

 private:
  auto prepare(
    Image const&                image,
    std::span<std::byte const>  code,
    std::span<Expression const> plans,
    Options const&              options
  ) -> bool {
    auto const data   = std::as_bytes(std::span(image.pool));
    auto const symbol = (code.size() + data.size() + 7u) & ~std::size_t{7};
    auto const info =
      symbol + sizeof(std::uintptr_t) * static_cast<std::size_t>(std::ranges::count_if(image.fixups, [](auto const& r) {
      return r.pool >= first_symbol;
    }));
    auto const size = info + plans.size() * 8;
    if (plans.size() != image.offsets.size()) return false;
    if (!size || size > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) return false;
    address = static_cast<std::byte*>(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!address) return false;
    std::ranges::copy(code, address);
    std::ranges::copy(data, address + code.size());
    auto linked = symbol;
    for (auto const r: image.fixups) {
      unsigned dest;
      if (r.pool >= first_symbol) {
        auto const ordinal = bridge_symbol - r.pool;
        auto const target  = ordinal > scalar_base ? scalar_address(ordinal) : options.symbol(ordinal);
        if (!target) return false;
        std::ranges::copy(std::as_bytes(std::span(&target, 1)), address + linked);
        dest    = static_cast<unsigned>(linked);
        linked += sizeof target;
      } else dest = static_cast<unsigned>(code.size()) + r.pool * 8;
      auto const displacement = dest - r.field - 4;
      std::ranges::copy(std::as_bytes(std::span(&displacement, 1)), address + r.field);
    }
    for (std::size_t i = 0; i < plans.size(); ++i) {
      auto const& flow = plans[i].flow;
      if (flow.start == ~0u) continue;
      // UNWIND_INFO v1, 7-byte sub rsp,imm32, UWOP_ALLOC_LARGE.
      auto const                         slots = flow.frame() / 8;
      std::array<unsigned char, 8> const rec{
        1, 7, 2, 0, 7, 1, static_cast<unsigned char>(slots), static_cast<unsigned char>(slots >> 8u)
      };
      auto const at = static_cast<DWORD>(info + unwind.size() * 8);
      std::ranges::copy(std::as_bytes(std::span(rec)), address + at);
      auto const       end = i + 1 < plans.size() ? image.offsets[i + 1] : static_cast<unsigned>(code.size());
      RUNTIME_FUNCTION item{};
      item.BeginAddress = image.offsets[i];
      item.EndAddress   = end;
      item.UnwindData   = at;
      unwind.push_back(item);
    }
    DWORD old{};
    if (
      !VirtualProtect(address, size, PAGE_EXECUTE_READ, &old)
      || !FlushInstructionCache(GetCurrentProcess(), address, size)
    )
      return false;
    if (!unwind.empty()) {
      CacheTimer registration(image.times, 6);
      registered =
        RtlAddFunctionTable(unwind.data(), static_cast<DWORD>(unwind.size()), reinterpret_cast<DWORD64>(address)) != 0;
      if (!registered) return false;
    }
    entries = image.entries;
    offsets = image.offsets;
    meta.reserve(plans.size());
    for (auto const& e: plans) {
      auto const entry = reinterpret_cast<std::uintptr_t>(address + offsets[meta.size()]);
      meta.push_back({entry, e.locals, e.globals, e.capture, e.extent, e.flow.start, e.result});
    }
    return true;
  }
};
}  // namespace

// A single immutable native image is published once per script.
struct Native::State {
  Cache                    cache;
  Options                  options;
  std::vector<Loop>        loops;
  std::vector<unsigned>    sites;
  std::vector<Expression>  expr;
  Page                     optimized;
  std::atomic<Page const*> active{};
  std::atomic<unsigned>    compiled{}, loaded{}, rejected{};
  std::atomic<bool>        requested{};
  std::atomic<bool>        seen{};

  std::atomic<bool> deferred{};
  std::mutex        lowering;

  auto lower(Program const& p) -> void {
    loops = collect(p);
    expr  = expressions(p);
    if (options.symbols.numeric_bridge || options.symbols.generic_leaf || options.symbols.direct_leaf)
      regions(p, expr, options.symbols);
  }

  auto index_sites(Program const& p) -> void {
    if (expr.empty()) return;
    sites.resize(p.code.size());
    unsigned i = 0;
    for (auto const& e: expr) sites[e.pc] = ++i;
  }

  // All VMs see the same premarked instructions. The first actual site
  // builds private metadata once and never writes to shared bytecode.
  auto activate(Program const* p, unsigned pc, bool loop) -> bool {
    if (!deferred.load(std::memory_order_acquire)) return true;
    if (!p || (loop && !std::ranges::binary_search(p->counters, pc))) return false;
    std::lock_guard guard(lowering);
    if (deferred.load(std::memory_order_relaxed)) {
      lower(*p);
      index_sites(*p);
      deferred.store(false, std::memory_order_release);
    }
    return true;
  }

  auto acquire(std::shared_ptr<State> const& lifetime, unsigned trips) -> Page const* {
    if (auto* page = active.load(std::memory_order_acquire)) return page;
    if (requested.load(std::memory_order_relaxed)) return nullptr;
    if (trips == 1 && !seen.exchange(true, std::memory_order_relaxed)) return nullptr;
    if (!requested.exchange(true)) {
      auto work = [hold = lifetime] { [[maybe_unused]] auto const ignored{hold->build()}; };
      if (options.mode != Jit::async || !options.jobs || !options.jobs->post_compute(work)) work();
    }
    return active.load(std::memory_order_acquire);
  }

  auto build(Program const* source = nullptr) -> bool {
    bool const read_only = source != nullptr;
    Image      image;
    image.cache_directory   = &cache.directory;
    image.signing           = options.signing.get();
    image.wide              = options.target == Isa::avx2;
    constexpr bool optimize = true;
    Bytes          disk;
    if (read_only) {
      image.times = cache.times;
      disk        = cache.read_native(image.wide);
      if (disk.empty()) return false;
      if (!image.open(disk, cache.key, *source, loops, expr)) {
        ++rejected;
        return false;
      }
      if (image.baseline) return false;
    }
    auto& dest = optimized;
    if (!read_only) {
      for (auto const& loop: loops) image.compile(loop, optimize);
      for (auto const& e: expr) image.expression(e, optimize);
    }
    auto code = read_only ? image.existing : std::span<std::byte const>(image.text);
    {
      CacheTimer install(image.times, 5);
      if (!dest.install(image, code, expr, options)) return false;
    }
    active.store(&dest, std::memory_order_release);
    if (read_only) ++loaded;
    else {
      ++compiled;
      if (options.builds) options.builds->fetch_add(1, std::memory_order_relaxed);
      if (!cache.directory.empty()) {
        auto encoded = image.serialize(cache.key, loops, expr);
        if (!encoded.empty()) cache.write_native(image.wide, encoded);
      }
    }
    return true;
  }
};

auto Native::prepare(Program const& p, Cache const& cache, Options const& options) -> void {
  state_.reset();
  if (options.mode == Jit::off) return;
  state_        = std::make_unique<State>();
  auto& state   = *state_;
  state.options = options;
  state.cache   = cache;
  bool loaded   = false;
  if (!cache.directory.empty()) {
    loaded = state.build(&p);
    if (!loaded && options.target == Isa::avx2 && options.mode != Jit::offline) {
      state.options.target = Isa::sse2;
      loaded               = state.build(&p);
      if (!loaded) state.options.target = options.target;
    }
  }
  state.cache.times = nullptr;
  bool const ready  = loaded;
  if (options.speculative && !ready) {
    state_.reset();
    return;
  }
  if (!ready && p.indexed && options.mode != Jit::offline && options.mode != Jit::eager) {
    state.deferred.store(true, std::memory_order_relaxed);
    return;
  }
  if (!ready) {
    CacheTimer lowering(cache.times, 10);
    state.lower(p);
  }
  if (state.expr.empty() && state.loops.empty()) {
    state_.reset();
    return;
  }
  if (!state.expr.empty()) {
    CacheTimer sites(cache.times, 11);
    state.index_sites(p);
  }
  state.requested = ready;
  if (!loaded && (options.mode == Jit::offline || options.mode == Jit::eager)) {
    state.requested = true;
    [[maybe_unused]] auto const ignored{state.build()};
  }
}

struct ReadAhead::Item {
  Program                program;
  Native                 native;
  std::array<double, 16> times{};
  std::atomic<bool>      ready{};
  bool                   valid{};
};

// Remember observed keys only after a real cache miss. No read-only startup
// rewrites. One system page of key hints, never names supplied by the game.
constexpr std::size_t hint_bytes = 4096;

ReadAhead::~ReadAhead() {
  if (!dirty_ || directory_.empty()) return;
  auto const                 limit = hint_bytes / sizeof(std::uint64_t);
  // Merge alternative branches by distance from startup. An earlier route
  // must not be starved just because the last run reached another scene.
  std::vector<std::uint64_t> merged;
  auto                       append = [&](auto const& route, std::size_t index) {
    if (index < route.size() && merged.size() < limit && !std::ranges::contains(merged, route[index]))
      merged.push_back(route[index]);
  };
  for (std::size_t i = 0; i < std::ranges::max(seen_.size(), forecast_.size()); ++i) {
    append(seen_, i);
    append(forecast_, i);
  }
  Cache{directory_, 0}.remember(merged);
}

auto ReadAhead::missed() -> void {
  std::lock_guard guard(mutex_);
  dirty_ = true;
}

auto ReadAhead::prime(Cache const& cache, Options const& mode) -> void {
  Program                     unused;
  Native                      none;
  [[maybe_unused]] auto const ignored{take(cache, mode, unused, none, nullptr)};
}

auto ReadAhead::take(Cache const& cache, Options const& mode, Program& p, Native& n, std::array<double, 16>* stats)
  -> bool {
  if (!mode.jobs || !mode.jobs->compute_workers()) return false;
  std::lock_guard guard(mutex_);
  if (directory_.empty()) {
    directory_ = cache.directory;
    Cache hints{directory_, 0};
    hints.max_bytes = hint_bytes;
    forecast_       = hints.forecast();
  }
  if (directory_ != cache.directory) return false;
  if (cache.key && seen_.size() < hint_bytes / sizeof(std::uint64_t) && !std::ranges::contains(seen_, cache.key))
    seen_.push_back(cache.key);
  auto node   = inflight_.extract(cache.key);
  // Two batches buffer the gap between loading and dispatch. Bound each
  // speculative read by a fair share of available physical memory.
  auto window = mode.jobs->compute_workers() * 2;
  if (cache.key && node.empty()) {
    auto where = std::ranges::find(forecast_, cache.key);
    if (where != forecast_.end() && static_cast<std::size_t>(where - forecast_.begin()) >= cursor_) {
      cursor_ = static_cast<std::size_t>(where - forecast_.begin()) + 1;
      inflight_.clear();
    }
  }
  if (!forecast_.empty() && cursor_ < forecast_.size()) {
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof memory;
    if (!budget_ && GlobalMemoryStatusEx(&memory)) budget_ = memory.ullAvailPhys / 64 / window;
    auto budget = budget_;
    while (budget && cursor_ < forecast_.size() && inflight_.size() < window) {
      auto key = forecast_[cursor_++];
      if (std::ranges::contains(seen_, key) || inflight_.contains(key)) continue;
      Cache source{directory_, key};
      source.max_bytes           = budget;
      std::shared_ptr<Item> item = std::make_unique<Item>();
      if (!mode.jobs->post_compute([source, item, options = mode]() mutable {
        source.times        = &item->times;
        options.queue       = nullptr;
        options.speculative = true;
        if (source.read(item->program)) {
          item->native.prepare(item->program, source, options);
          item->valid = true;
        }
        item->ready.store(true, std::memory_order_release);
      }))
        break;
      inflight_.emplace(key, std::move(item));
    }
  }
  // Never wait for the queue from a loader callback. Only consume a
  // completed job after normal VFS, source, registry and include validation.
  if (node.empty()) return false;
  auto& item = *node.mapped();
  if (!item.ready.load(std::memory_order_acquire) || !item.valid) return false;
  if (stats) {
    for (unsigned i = 0; i < item.times.size(); ++i) (*stats)[i] += item.times[i];
    ++(*stats)[15];
  }
  p = std::move(item.program);
  n = std::move(item.native);
  return true;
}

auto Native::stats() const noexcept -> Counters {
  if (!state_) return {};
  auto const& s = *state_;
  auto const  traces =
    s.deferred.load(std::memory_order_acquire) ? 0u : static_cast<unsigned>(s.loops.size() + s.expr.size());
  return {s.compiled.load(), s.loaded.load(), s.rejected.load(), traces};
}

auto Native::lookup(Site request, Program const* program) -> Trace const* {
  auto const [pc, trips] = request;
  if (!state_ || !trips || !state_->activate(program, pc, true)) return nullptr;
  auto&      s     = *state_;
  auto const where = std::ranges::lower_bound(s.loops, pc, {}, &Loop::pc);
  if (where == s.loops.end() || where->pc != pc) return nullptr;
  auto* page = s.acquire(state_, trips);
  if (!page) return nullptr;
  return &page->entries[static_cast<std::size_t>(where - s.loops.begin())];
}

auto Native::evaluate(unsigned pc, Batch& batch, void const* constants, Program const* program) -> Output {
  if (!state_ || !state_->activate(program, pc, false)) return {};
  auto& s = *state_;
  if (pc >= s.sites.size() || !s.sites[pc]) return {};
  auto const  id   = s.sites[pc] - 1;
  auto const* page = s.acquire(state_, 1);
  if (!page) return {};
  auto const& m = page->meta[id];
  if (!m.accepts(batch)) return {};
  batch.constants = constants;
  // The code cache stores a relocated entry address in the native image.
  // NOLINTNEXTLINE(performance-no-int-to-ptr)
  auto entry      = reinterpret_cast<NativeEntry>(m.entry);
  return m.finish(batch, entry(batch.locals, batch.globals, &batch, constants));
}

auto Native::snapshot() const noexcept -> NativeView {
  if (!state_) return {};
  auto const* page = state_->active.load(std::memory_order_acquire);
  if (!page) return {};
  return {state_->sites.data(), page->meta.data(), state_->sites.size()};
}

auto Native::index(Program& p) const -> void {
  p.indexed = true;
  if (!state_) return;
  // Revision 21 reserves heads for push instructions. Zero-argument
  // entries are represented by the existing call-site index instead.
  for (auto const& site: state_->expr) {
    auto const command = p.code[site.pc].command;
    if (command == pc_push_variable || command == pc_push_variable_writable || command == pc_push_value)
      p.heads.push_back(site.pc);
  }
  for (auto const& loop: state_->loops) p.counters.push_back(loop.pc);
}

auto Native::mark(Program& p) const noexcept -> void {
  if (!state_) return;
  if (state_->deferred.load(std::memory_order_relaxed)) {
    for (auto pc: p.heads) p.code[pc].numeric |= expression_head;
    for (auto pc: p.leaves) {
      auto& op = p.code[pc];
      if (!op.arg && p.blocks[op.operand].leaf) op.numeric |= expression_head;
    }
  } else {
    for (auto const& e: state_->expr) p.code[e.pc].numeric |= expression_head;
  }
}

auto Native::execute(Trace const& trace, std::span<double, Trace::registers> cells, unsigned trips) const noexcept
  -> void {
  if (!trips || !state_) return;
  auto const& s      = *state_;
  auto const* active = s.active.load(std::memory_order_acquire);
  if (!active) return;
  auto const belongs = [&](Page const& page) {
    auto const begin  = reinterpret_cast<std::uintptr_t>(page.entries.data());
    auto const offset = reinterpret_cast<std::uintptr_t>(&trace) - begin;
    return offset % sizeof(Trace) == 0 && offset / sizeof(Trace) < page.entries.size();
  };
  if (!belongs(*active)) return;
  using Leaf              = void (*)(double*, unsigned);
  auto const        entry = reinterpret_cast<Leaf>(active->address + trace.offset);
  entry(cells.data(), trips);
}

auto Native::executable() const noexcept -> bool {
  if (!state_) return false;
  auto const*              page = state_->active.load(std::memory_order_acquire);
  MEMORY_BASIC_INFORMATION info{};
  return page && VirtualQuery(page->address, &info, sizeof info) && info.Protect == PAGE_EXECUTE_READ;
}
}  // namespace engine::script
