module;
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>
module dnh.engine.script;
import dnh.engine.unicode;

namespace engine::script {
namespace {
using enum Op;
using enum Primitive;

struct Fact {
  Kind          kind{Kind::empty};
  std::uint32_t literal{};
  bool          constant{};
};

auto fold(Primitive op, double a, double b) noexcept -> double {
  switch (op) {
  case add    : return a + b;
  case sub    : return a - b;
  case mul    : return a * b;
  case div    : return a / b;
  case compare: return a == b ? 0. : a < b ? -1. : 1.;
  default     : return -a;
  }
}

auto primitive(std::string_view name) noexcept -> Primitive {
  if (name == "add") return add;
  if (name == "subtract") return sub;
  if (name == "multiply") return mul;
  if (name == "divide") return div;
  if (name == "negative") return negate;
  if (name == "compare") return compare;
  if (name == "length") return length;
  if (name == "index_") return index;
  if (name == "successor") return successor;
  if (name == "predecessor") return predecessor;
  return none;
}

auto link(std::span<Instruction> code) -> std::expected<void, Diagnostic> {
  std::vector<std::uint32_t> ends, next;
  auto const                 count = static_cast<std::uint32_t>(code.size());
  auto                       exit  = count;
  for (auto i = count; i > 0;) {
    auto& ins = code[--i];
    switch (ins.command) {
    case pc_case_end:
      ends.push_back(i);
      next.push_back(i);
      break;
    case pc_case_begin:
      if (ends.empty()) return std::unexpected(Diagnostic{ins.line, "Unbalanced alternative"});
      ends.pop_back();
      next.pop_back();
      break;
    case pc_case_if    :
    case pc_case_if_not:
    case pc_case_next:
      if (ends.empty()) return std::unexpected(Diagnostic{ins.line, "Missing case end"});
      if (ins.command == pc_case_next) {
        ins.operand = ends.back();
        next.back() = i + 1;
      } else ins.operand = next.back();
      break;
    case pc_loop_back:
      if (ins.operand > i) return std::unexpected(Diagnostic{ins.line, "Invalid back edge"});
      exit = i + 1;
      break;
    case pc_loop_if     :
    case pc_loop_descent:
    case pc_loop_ascent :
    case pc_loop_count  : ins.operand = exit; break;
    default             : break;
    }
  }
  if (!ends.empty()) return std::unexpected(Diagnostic{code.front().line, "Missing case start"});
  return {};
}

// A leaf brace scope with no private slots, break targets or nested script calls
// shares the caller's operand stack. Its lexical operands retain their levels.
auto inline_scopes(Program& p) -> void {
  std::vector<Instruction> result;
  result.reserve(p.code.size());
  auto const                 original = p.blocks;
  std::vector<unsigned char> leaf(original.size());
  for (std::size_t id = 0; id < original.size(); ++id) {
    auto const& b = original[id];
    if (!b.level || b.arguments || (b.kind != Routine::loop && b.kind != Routine::normal)) continue;
    leaf[id] = std::ranges::all_of(std::span(p.code).subspan(b.begin, b.length), [&](Instruction const& c) {
      switch (c.command) {
      case pc_push_variable         :
      case pc_push_variable_writable:
      case pc_assign                :
      case pc_assign_writable       : return c.operand < b.level;
      case pc_call                  :
      case pc_call_and_push_result:
        return c.operand < original.size()
            && (original[c.operand].kind == Routine::builtin || original[c.operand].kind == Routine::binding);
      case pc_break_loop   :
      case pc_break_routine:
      case pc_loop_back    : return false;
      default              : return true;
      }
    });
  }
  // Keep IDs stable, but omit the duplicate stream for a brace body
  // whose callers have all been expanded. The source span stays in p.code.
  std::vector<unsigned char> expanded(original.size());
  for (auto const& op: p.code) {
    if (op.command != pc_call && op.command != pc_call_and_push_result) continue;
    if (op.operand >= original.size()) continue;
    if (op.arg || op.command != pc_call) leaf[op.operand] = 0;
    else expanded[op.operand] = 1;
  }
  std::vector<std::uint32_t> offsets;
  std::size_t                block_id{};
  for (auto& r: p.blocks) {
    auto const id = block_id++;
    if (leaf[id] && expanded[id] && !r.event) {
      r.begin  = static_cast<std::uint32_t>(result.size());
      r.length = 0;
      continue;
    }
    auto const input = std::span(p.code).subspan(r.begin, r.length);
    r.begin          = static_cast<std::uint32_t>(result.size());
    offsets.clear();
    for (auto op: input) {
      offsets.push_back(static_cast<std::uint32_t>(result.size()) - r.begin);
      if (op.command == pc_call && !op.arg && op.operand < leaf.size() && leaf[op.operand]) {
        auto const& block = original[op.operand];
        auto        body  = std::span(p.code).subspan(block.begin, block.length);
        result.insert(result.end(), body.begin(), body.end());
      } else {
        if (op.command == pc_loop_back && op.operand < offsets.size()) op.operand = offsets[op.operand];
        result.push_back(op);
      }
    }
    r.length = static_cast<std::uint32_t>(result.size()) - r.begin;
  }
  p.code.swap(result);
}

// Branches have been linked. Remove markers and folded operations once,
// mapping both branch destinations and the one-past-end position.
void compact(Program& p) {
  std::vector<std::uint32_t> offsets;
  std::size_t                out{};
  for (auto& r: p.blocks) {
    auto const first = out;
    offsets.clear();
    for (auto const& c: std::span(p.code).subspan(r.begin, r.length)) {
      offsets.push_back(static_cast<std::uint32_t>(out - first));
      if (c.command != pc_skip && c.command != pc_case_begin && c.command != pc_case_end) p.code[out++] = c;
    }
    r.begin  = static_cast<std::uint32_t>(first);
    r.length = static_cast<std::uint32_t>(out - first);
    offsets.push_back(r.length);
    for (auto& c: std::span(p.code).subspan(first, r.length)) {
      switch (c.command) {
      case pc_loop_count  :
      case pc_loop_if     :
      case pc_loop_ascent :
      case pc_loop_descent:
      case pc_loop_back   :
      case pc_case_next   :
      case pc_case_if     :
      case pc_case_if_not : c.operand = offsets[c.operand]; break;
      default             : break;
      }
    }
  }
  p.code.resize(out);
}

// Only hoist a captured literal if every iteration is free of calls into
// other scripts/host code and no path writes its slot. This does not
// speculate a runtime operation across a possibly zero-trip loop.
void hoist(Program& p, Region const& r, std::span<Instruction> code) {
  std::vector<Fact> literals;
  for (std::size_t i = 0; i < code.size(); ++i) {
    auto const& c = code[i];
    if (c.command == pc_assign && c.operand == r.level) {
      if (literals.size() <= c.arg) literals.resize(c.arg + 1);
      auto& fact = literals[c.arg];
      fact       = {};
      if (i && code[i - 1].command == pc_push_value) {
        auto const k = code[i - 1].operand;
        if (p.literals[k].kind == Kind::real) fact = {Kind::real, k, true};
      }
    } else if (c.command == pc_loop_count && c.operand > i + 1 && !literals.empty()) {
      auto body = code.subspan(i + 1, c.operand - i - 1);
      for (auto const& op: body) {
        if(op.command==pc_yield || ((op.command==pc_call || op.command==pc_call_and_push_result)
       && (op.operand>=p.blocks.size() || p.blocks[op.operand].kind!=Routine::builtin))){
          literals.clear();
          break;
        }
        if (
          (op.command == pc_assign || op.command == pc_assign_writable)
          && op.operand == r.level
          && op.arg < literals.size()
        )
          literals[op.arg] = {};
      }
      for (auto& op: body) {
        if (
          op.command != pc_push_variable
          || op.operand != r.level
          || op.arg >= literals.size()
          || !literals[op.arg].constant
        )
          continue;
        op.command = pc_push_value;
        op.operand = literals[op.arg].literal;
        op.arg     = 0;
        ++p.invariants;
      }
      literals.clear();
    } else if (c.command != pc_push_value && c.command != pc_push_variable && c.command != pc_assign) literals.clear();
  }
}

// A lexical slot can be shared by unrelated functions at the same level.
// Taking the union of nonlocal stores is conservative even in that case.
using Captures = std::vector<std::vector<unsigned char>>;

auto captures(Program const& p) -> Captures {
  Captures writes;
  for (auto const& block: p.blocks) {
    for (auto const& op: std::span(p.code).subspan(block.begin, block.length)) {
      if (op.command != pc_assign && op.command != pc_assign_writable) continue;
      if (op.operand >= block.level) continue;
      if (writes.size() <= op.operand) writes.resize(op.operand + 1);
      auto& row = writes[op.operand];
      if (row.size() <= op.arg) row.resize(op.arg + 1);
      row[op.arg] = 1;
    }
  }
  return writes;
}

auto infer(Program& p, Region& r, Captures const& writes) -> std::expected<void, Diagnostic> {
  auto code = std::span(p.code).subspan(r.begin, r.length);
  if (auto result = link(code); !result) return result;
  if (std::ranges::none_of(code, [](Instruction const& op) {
    return op.command == pc_case_begin
        || op.command == pc_loop_ascent
        || op.command == pc_loop_descent
        || op.command == pc_loop_if;
  }))
    hoist(p, r, code);
  std::vector<Fact> stack, locals;
  auto              pop = [&] {
    if (stack.empty()) return Fact{};
    auto fact = stack.back();
    stack.pop_back();
    return fact;
  };
  auto invalidate = [&] {
    // The VM passes arguments by value. Neither native calls nor another
    // task can rebind a local that has no writer outside this frame.
    if (r.level >= writes.size()) return;
    auto const& row = writes[r.level];
    for (std::size_t i = 0; i < row.size() && i < locals.size(); ++i)
      if (row[i]) locals[i] = {};
  };
  auto straight = true;
  for (std::size_t i = 0; i < code.size(); ++i) {
    auto& c = code[i];
    Fact  result;
    switch (c.command) {
    case pc_push_value   : result = {p.literals[c.operand].kind, c.operand, true}; break;
    case pc_push_variable:
    case pc_push_variable_writable:
      if (c.operand != r.level) r.escapes = true;
      else if (c.arg < locals.size()) result.kind = locals[c.arg].kind;
      else if (straight && r.level > 0 && r.kind != Routine::loop)
        return std::unexpected(Diagnostic{c.line, "Variable has not been set yet"});
      break;
    case pc_assign: {
      auto const rhs = pop();
      if (c.operand != r.level) {
        r.escapes = true;
        r.effect  = true;
      } else {
        if (c.arg >= locals.size()) locals.resize(c.arg + 1);
        locals[c.arg] = rhs;
      }
      continue;
    }
    case pc_assign_writable:
      r.effect = true;
      pop();
      pop();
      pop();
      continue;
    case pc_check_index         : continue;
    case pc_call                :
    case pc_call_and_push_result: {
      if (c.operand >= p.blocks.size()) return std::unexpected(Diagnostic{c.line, "Invalid call"});
      auto const& subroutine = p.blocks[c.operand];
      if (subroutine.kind != Routine::loop && subroutine.kind != Routine::normal && subroutine.arguments != c.arg)
        return std::unexpected(Diagnostic{c.line, "Argument count mismatch"});
      auto const b = c.arg ? pop() : Fact{};
      auto const a = c.arg >= 2 ? pop() : Fact{};
      for (std::uint32_t j = 2; j < c.arg; ++j) pop();
      if (subroutine.kind != Routine::builtin) {
        // Reentry can replace captured variables. Values already on the
        // operand stack remain snapshots, but locals must be read afresh.
        straight = false;
        invalidate();
      }
      if (c.command == pc_call) continue;
      c.primitive = subroutine.primitive;
      if (c.primitive == index && a.constant && a.kind == Kind::array && b.constant && b.kind == Kind::real) {
        auto const n = p.literals[b.literal].number;
        if (n < 0 || n != std::trunc(n) || n >= static_cast<double>(text::code_point_count(p.literals[a.literal].text)))
          return std::unexpected(Diagnostic{c.line, "Array index out of bounds."});
      }
      auto const arithmetic = c.primitive >= add && c.primitive <= negate;
      c.numeric             = arithmetic && b.kind == Kind::real && (c.primitive == negate || a.kind == Kind::real);
      if (c.numeric || c.primitive == length || c.primitive == compare) result.kind = Kind::real;
      if (
        c.numeric
        && c.arg == 2
        && a.constant
        && b.constant
        && i >= 2
        && code[i - 1].command == pc_push_value
        && code[i - 2].command == pc_push_value
      ) {
        auto const v        = fold(c.primitive, p.literals[a.literal].number, p.literals[b.literal].number);
        code[i - 2].command = code[i - 1].command = pc_skip;
        c.command                                 = pc_push_value;
        c.operand                                 = static_cast<std::uint32_t>(p.literals.size());
        p.literals.push_back({Kind::real, v, {}});
        result = {Kind::real, c.operand, true};
        ++p.folded;
        if (r.kind == Routine::loop) ++p.invariants;
      }
      break;
    }
    case pc_yield:
      if (r.kind == Routine::binding || r.kind == Routine::builtin)
        return std::unexpected(Diagnostic{c.line, "Native routine cannot suspend as script bytecode"});
      r.may_yield = true;
      straight    = false;
      invalidate();
      continue;
    case pc_compare_e :
    case pc_compare_g :
    case pc_compare_ge:
    case pc_compare_l :
    case pc_compare_le:
    case pc_compare_ne:
      pop();
      result.kind = Kind::boolean;
      break;
    case pc_pop: pop(); continue;
    case pc_dup:
      if (!stack.empty()) stack.push_back(stack.back());
      continue;
    case pc_dup2:
      if (stack.size() >= 2) {
        auto const left  = stack[stack.size() - 2];
        auto const right = stack.back();
        stack.push_back(left);
        stack.push_back(right);
      }
      continue;
    case pc_swap:
      if (stack.size() >= 2) std::swap(stack.back(), stack[stack.size() - 2]);
      continue;
    default:
      // A join or back edge discards facts that may only hold on one path.
      straight = false;
      stack.clear();
      locals.clear();
      continue;
    }
    c.inferred = result.kind;
    ++p.expressions;
    if (result.kind != Kind::empty) ++p.inferred;
    stack.push_back(result);
  }
  return {};
}
}  // namespace

auto analyze(Program& program) -> std::expected<void, Diagnostic> {
  for (auto& r: program.blocks) {
    if (r.kind == Routine::builtin) r.primitive = primitive(r.name);
    if (r.kind == Routine::binding) {
      r.effect  = true;
      r.escapes = true;
    }
    if (r.kind == Routine::task) r.escapes = true;
  }
  auto const writes = captures(program);
  inline_scopes(program);
  for (auto& r: program.blocks)
    if (auto result = infer(program, r, writes); !result) return result;
  compact(program);
  bool changed = true;
  while (changed) {
    changed = false;
    for (auto& r: program.blocks) {
      for (auto const& c: std::span(program.code).subspan(r.begin, r.length)) {
        if (c.command != Op::pc_call && c.command != Op::pc_call_and_push_result) continue;
        auto const& target = program.blocks[c.operand];
        if (target.may_yield && !r.may_yield) {
          r.may_yield = true;
          changed     = true;
        }
        if (target.escapes && !r.escapes) {
          r.escapes = true;
          changed   = true;
        }
        if (target.effect && !r.effect) {
          r.effect = true;
          changed  = true;
        }
      }
    }
  }
  return {};
}
}  // namespace engine::script
