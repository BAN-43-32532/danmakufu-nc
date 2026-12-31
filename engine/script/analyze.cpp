module dnc.engine.script;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.math;
import dnc.engine.asset.unicode;

namespace ranges = std::ranges;
namespace views = std::views;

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

auto binding_result(Region const& r) -> Kind { return r.return_kind; }

auto primitive(std::string_view name) noexcept -> Primitive {
  if (name == "add") return add;
  if (name == "subtract") return sub;
  if (name == "multiply") return mul;
  if (name == "divide") return div;
  if (name == "negative") return negate;
  if (name == "compare") return compare;
  if (name == "length") return length;
  if (name == "append") return array_append;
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
auto inline_scopes(Program& p) -> bool {
  std::vector<Instruction> result;
  result.reserve(p.code.size());
  auto const                 original = p.blocks;
  std::vector<unsigned char> leaf(original.size());
  for (std::size_t id = 0; id < original.size(); ++id) {
    auto const& b = original[id];
    if (!b.level || b.arguments || (b.kind != Routine::loop && b.kind != Routine::normal)) continue;
    leaf[id] = ranges::all_of(std::span(p.code).subspan(b.begin, b.length), [&](Instruction const& c) {
      switch (c.command) {
      case pc_push_variable         :
      case pc_push_variable_writable:
      case pc_assign                :
      case pc_assign_writable       : return c.operand < b.level;
      case pc_call                  :
      case pc_call_and_push_result:
        return c.operand < original.size()
            && (original[c.operand].kind == Routine::builtin || original[c.operand].kind == Routine::binding);
      case pc_continue     :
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
  bool changed = false;
  for (std::size_t i = 0; i < leaf.size(); ++i)
    if (leaf[i] && expanded[i]) {
      changed = true;
      break;
    }
  if (!changed) return false;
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
  return true;
}

// Branch offsets are local to each block. Count incoming jumps independently
// of the ordinary fallthrough edge so no fold can hide a second entry point.
auto incoming_jumps(std::span<Instruction const> body) -> std::vector<unsigned> {
  std::vector<unsigned> counts(body.size() + 1);
  for (auto const& op: body) {
    switch (op.command) {
    case pc_loop_count  :
    case pc_loop_if     :
    case pc_loop_ascent :
    case pc_loop_descent:
    case pc_loop_back   :
    case pc_case_next   :
    case pc_case_if     :
    case pc_case_if_not : ++counts[op.operand]; break;
    default             : break;
    }
  }
  return counts;
}

auto fold_constant_arrays(Program& p) -> void {
  using Form = Literal::Form;
  for (auto const& r: p.blocks) {
    auto body = std::span(p.code).subspan(r.begin, r.length);
    if (body.size() < 3) continue;
    auto const jumps = incoming_jumps(body);
    for (unsigned i = 0; i + 2 < body.size(); ++i) {
      if (body[i].command != pc_push_value) continue;
      auto const& seed = p.literals[body[i].operand];
      if (seed.kind != Kind::array || seed.form != Form::string || !seed.text.empty()) continue;
      std::vector<double>       elements;
      std::vector<std::int64_t> integers;
      Kind                      kind = Kind::empty;
      auto                      end  = i + 1;
      while (end + 1 < body.size() && !jumps[end] && !jumps[end + 1]) {
        auto const& push = body[end];
        auto const& call = body[end + 1];
        if (
          push.command != pc_push_value
          || call.command != pc_call_and_push_result
          || call.arg != 2
          || call.operand >= p.blocks.size()
          || p.blocks[call.operand].primitive != array_append
          || p.blocks[call.operand].arguments != 2
        )
          break;
        auto const& item = p.literals[push.operand];
        if (item.form != Form::scalar || item.kind == Kind::array || item.kind == Kind::empty) break;
        if (kind == Kind::empty) kind = item.kind;
        if (item.kind != kind) break;
        if (kind == Kind::integer) integers.push_back(item.integer);
        else elements.push_back(item.number);
        end += 2;
      }
      if (kind == Kind::empty) continue;
      auto const form = kind == Kind::integer ? Form::integer_array
                      : kind == Kind::real    ? Form::real_array
                      : kind == Kind::boolean ? Form::bool_array
                                              : Form::char_array;
      body[i].operand = static_cast<unsigned>(p.literals.size());
      p.literals.emplace_back(Kind::array, form, 0., std::wstring{}, std::move(elements)).integers =
        std::move(integers);
      for (auto j = i + 1; j < end; ++j) body[j].command = pc_skip;
      ++p.folded;
      i = end - 1;
    }
  }
}

// Resolve globals only while initialization is guaranteed to precede every script entry.
// Preserve the original stores and instruction offsets, including chained arithmetic.
auto propagate_globals(Program& p) -> void {
  if (p.blocks.empty()) return;
  auto const& root = p.blocks.front();
  if (root.level || !root.local_slots || !root.length) return;
  constexpr unsigned unknown_literal = ~0u;

  struct Slot {
    unsigned writes{}, literal{unknown_literal};
    bool     writable{};
  };

  std::vector<Slot> slots(root.local_slots);
  for (auto const& op: p.code) {
    if (op.operand || op.arg >= slots.size()) continue;
    auto& slot = slots[op.arg];
    if (op.command == pc_assign) ++slot.writes;
    if (op.command == pc_assign_writable || op.command == pc_push_variable_writable) slot.writable = true;
  }
  auto replace = [&](Instruction& op) {
    if (op.command != pc_push_variable || op.operand || op.arg >= slots.size()) return;
    auto const literal = slots[op.arg].literal;
    if (literal == unknown_literal) return;
    op = {.command = pc_push_value, .inferred = Kind::real, .line = op.line, .operand = literal};
    ++p.folded;
  };
  auto                  body  = std::span(p.code).subspan(root.begin, root.length);
  auto const            jumps = incoming_jumps(body);
  std::vector<unsigned> stack;
  for (unsigned pc = 0; pc < body.size() && !jumps[pc]; ++pc) {
    auto& op = body[pc];
    replace(op);
    if (op.command == pc_push_value) {
      auto const& l = p.literals[op.operand];
      stack.push_back(l.kind == Kind::real && std::isfinite(l.number) ? op.operand : unknown_literal);
    } else if (op.command == pc_push_variable || op.command == pc_push_variable_writable) {
      stack.push_back(unknown_literal);
    } else if (op.command == pc_assign || op.command == pc_pop) {
      if (stack.empty()) break;
      if (op.command == pc_assign && !op.operand && op.arg < slots.size()) {
        auto& slot = slots[op.arg];
        if (slot.writes == 1 && !slot.writable) slot.literal = stack.back();
      }
      stack.pop_back();
    } else if (op.command == pc_call || op.command == pc_call_and_push_result) {
      auto const& target = p.blocks[op.operand];
      if (
        target.kind != Routine::builtin
        && !(target.kind == Routine::binding && target.leaf && !target.effects.barrier())
      )
        break;
      if (stack.size() < op.arg) break;
      auto const base   = stack.size() - op.arg;
      auto       result = unknown_literal;
      if (
        target.kind == Routine::builtin
        && op.command == pc_call_and_push_result
        && ((op.primitive == negate && op.arg == 1) || (op.primitive >= add && op.primitive <= Primitive::div && op.arg == 2))
        && stack[base] != unknown_literal
        && stack.back() != unknown_literal
      ) {
        double const x = fold(op.primitive, p.literals[stack[base]].number, p.literals[stack.back()].number);
        if (std::isfinite(x)) {
          result = static_cast<unsigned>(p.literals.size());
          p.literals.push_back({Kind::real, x, {}});
        }
      }
      stack.resize(base);
      if (op.command == pc_call_and_push_result) stack.push_back(result);
    } else break;
  }
  for (auto const& r: std::span(p.blocks).subspan(1))
    for (auto& op: std::span(p.code).subspan(r.begin, r.length)) replace(op);
}

// Each label jumps over the remaining labels and the final false literal.
// Both outcomes leave the selector on the stack for the original pc_pop.
auto build_switches(Program& p) -> void {
  for (auto const& r: p.blocks) {
    auto       body     = std::span(p.code).subspan(r.begin, r.length);
    // Small event switches also serve as the link-time subscription table.
    bool const listener = r.event
                       && r.name == "Event"
                       && !body.empty()
                       && body.front().command == pc_call_and_push_result
                       && p.blocks[body.front().operand].name == "GetEventType";
    if (body.size() < (listener ? 7uz : 4uz * 7)) continue;
    auto const        jumps = incoming_jumps(body);
    std::vector<bool> visited(body.size());
    for (unsigned head = 0; head < body.size(); ++head) {
      if (body[head].command != pc_dup || visited[head]) continue;
      bool const                 event = listener && head == 1;
      std::map<double, unsigned> arms;
      unsigned                   labels{}, pc = head;
      while (pc < body.size() && body[pc].command == pc_dup && (pc == head || jumps[pc] == 1)) {
        auto                cursor = pc;
        unsigned            test{};
        std::vector<double> keys;
        while (
          cursor + 7 < body.size() && body[cursor].command == pc_dup && body[cursor + 1].command == pc_push_value) {
          visited[cursor] = true;
          auto label      = [&](unsigned index) -> std::optional<double> {
            auto const& literal = p.literals[body[index].operand];
            if (literal.kind == Kind::real && std::isfinite(literal.number)) return literal.number;
            if (event && literal.kind == Kind::integer && std::in_range<int>(literal.integer))
              return static_cast<double>(literal.integer);
            return {};
          };
          auto first = label(cursor + 1);
          if (!first) break;
          auto key = *first;
          auto cmp = cursor + 2;
          // A user event is often declared as EV_USER + an integer offset.
          if (event && body[cmp].command == pc_push_value && body[cmp + 1].command == pc_call_and_push_result) {
            auto        second = label(cmp);
            auto const& op     = body[cmp + 1];
            auto const& callee = p.blocks[op.operand];
            if (!second || op.arg != 2 || callee.kind != Routine::builtin) break;
            if (op.primitive == add || callee.name == "$add") key += *second;
            else if (op.primitive == sub || callee.name == "$subtract") key -= *second;
            else break;
            if (!std::isfinite(key)) break;
            cmp += 2;
          }
          if (
            body[cmp].command == pc_call_and_push_result
            && body[cmp].arg == 1
            && (body[cmp].primitive == negate || (event && p.blocks[body[cmp].operand].name == "$negative"))
          ) {
            key = -key;
            ++cmp;
          }
          if (
            cmp + 4 >= body.size()
            || body[cmp].command != pc_call_and_push_result
            || body[cmp].primitive != compare
            || body[cmp].arg != 2
            || body[cmp + 1].command != pc_compare_e
            || body[cmp + 2].command != pc_dup
            || body[cmp + 3].command != pc_case_if
            || body[cmp + 4].command != pc_pop
          )
            break;
          if (keys.empty()) test = body[cmp + 3].operand;
          if (body[cmp + 3].operand != test) break;
          keys.push_back(key);
          cursor = cmp + 5;
        }
        if (
          keys.empty()
          || cursor + 2 >= body.size()
          || test != cursor + 1
          || jumps[test] != keys.size()
          || body[cursor].command != pc_push_value
          || body[test].command != pc_case_if_not
          || body[test + 1].command != pc_pop
        )
          break;
        auto const& fallback = p.literals[body[cursor].operand];
        if (fallback.kind != Kind::boolean || fallback.number != 0. || body[test].operand <= test + 1) break;
        if (ranges::any_of(std::span{jumps}.subspan(pc + 1, test - pc - 1), [](auto count) { return count != 0; }))
          break;
        for (auto key: keys) arms.try_emplace(key, test + 1);
        labels += static_cast<unsigned>(keys.size());
        pc      = body[test].operand;
      }
      if (labels < (event ? 1u : 4u)) continue;
      SwitchTable sw{r.begin + head, pc};
      sw.arms_begin = static_cast<unsigned>(p.switch_arms.size());
      sw.arms_count = static_cast<unsigned>(arms.size());
      bool integers = true;
      for (auto [key, target]: arms) {
        p.switch_arms.push_back({key, target});
        using Limits = std::numeric_limits<std::int32_t>;
        integers    &= key >= Limits::min() && key <= Limits::max() && std::trunc(key) == key;
      }
      if (integers) {
        auto const low   = static_cast<std::int32_t>(arms.begin()->first);
        auto const width = static_cast<std::int64_t>(arms.rbegin()->first) - low + 1;
        if (width <= ranges::min(std::int64_t{256}, static_cast<std::int64_t>(std::ssize(arms) * 2))) {
          sw.dense_base  = low;
          sw.dense_begin = static_cast<unsigned>(p.switch_dense.size());
          sw.dense_count = static_cast<unsigned>(width);
          p.switch_dense.resize(p.switch_dense.size() + sw.dense_count, ~0u);
          for (auto [key, target]: arms) p.switch_dense[sw.dense_begin + static_cast<unsigned>(key - low)] = target;
        }
      }
      p.switches.push_back(sw);
      body[head].arg = static_cast<unsigned>(p.switches.size());
    }
  }
}

// Branches have been linked. Remove markers and folded operations once,
// mapping both branch destinations and the one-past-end position.
auto compact(Program& p) -> void {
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
auto hoist(Program& p, Region const& r, std::span<Instruction> code) -> void {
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
  if (ranges::none_of(code, [](Instruction const& op) {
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
  // Conditional successors intersect the set of definitely typed slots.
  // No constants cross joins. A back edge cannot change the kind of a
  // previously initialized local (checked assignment in the VM).
  std::map<std::size_t, std::vector<Fact>> incoming;
  auto                                     meet = [](auto& lhs, auto const& rhs) {
    if (lhs.size() > rhs.size()) lhs.resize(rhs.size());
    for (std::size_t j = 0; j < lhs.size(); ++j) {
      if (lhs[j].kind != rhs[j].kind) lhs[j] = {};
      lhs[j].constant = false;
    }
  };
  bool reachable = true;
  for (std::size_t i = 0; i < code.size(); ++i) {
    auto& c = code[i];
    if (auto it = incoming.find(i); it != incoming.end()) {
      if (reachable) meet(locals, it->second);
      else locals = std::move(it->second);
      incoming.erase(it);
      reachable = true;
      stack.clear();
    }
    Fact result;
    switch (c.command) {
    case pc_push_value   : result = {p.literals[c.operand].kind, c.operand, true}; break;
    case pc_push_variable:
    case pc_push_variable_writable:
      if (c.operand == r.level && c.arg < locals.size()) result.kind = locals[c.arg].kind;
      break;
    case pc_assign: {
      auto const rhs = pop();
      if (c.operand != r.level) {
        r.effect = true;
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
      if (
        subroutine.kind != Routine::loop
        && subroutine.kind != Routine::normal
        && (subroutine.variadic ? c.arg < subroutine.arguments : c.arg != subroutine.arguments)
      )
        return std::unexpected(Diagnostic{c.line, "Argument count mismatch"});
      auto const b = c.arg ? pop() : Fact{};
      auto const a = c.arg >= 2 ? pop() : Fact{};
      for (std::uint32_t j = 2; j < c.arg; ++j) pop();
      if (subroutine.kind != Routine::builtin) {
        // Reentry can replace captured variables. Values already on the
        // operand stack remain snapshots, but locals must be read afresh.
        invalidate();
      }
      if (c.command == pc_call) continue;
      c.primitive = subroutine.primitive;
      if (subroutine.kind == Routine::binding) result.kind = binding_result(subroutine);
      if (c.primitive == successor || c.primitive == predecessor) result.kind = b.kind;
      auto const arithmetic = c.primitive >= add && c.primitive <= negate;
      c.numeric             = arithmetic && b.kind == Kind::real && (c.primitive == negate || a.kind == Kind::real);
      if (subroutine.name == "$length") result.kind = Kind::integer;
      if (c.numeric || c.primitive == length || c.primitive == compare) result.kind = Kind::real;
      if (c.primitive == compare && subroutine.return_kind == Kind::integer) {
        // The floating-point folder would discard the typed comparison's integer tag.
        c.numeric   = false;
        result.kind = Kind::integer;
      }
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
      r.may_yield        = true;
      r.effects.suspends = true;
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
    case pc_skip        :
    case pc_case_begin  :
    case pc_case_end    : continue;
    case pc_case_if     :
    case pc_case_if_not :
    case pc_loop_if     :
    case pc_case_next   :
    case pc_loop_count  :
    case pc_loop_ascent :
    case pc_loop_descent:
    case pc_loop_back:
      if (reachable && c.operand > i) {
        auto [it, added] = incoming.try_emplace(c.operand, locals);
        if (!added) meet(it->second, locals);
      }
      if (c.command == pc_case_next || c.command == pc_loop_back) reachable = false;
      stack.clear();
      continue;
    default:
      stack.clear();
      invalidate();
      continue;
    }
    c.inferred = result.kind;
    ++p.expressions;
    if (result.kind != Kind::empty) ++p.inferred;
    stack.push_back(result);
  }
  return {};
}

// A bit for each possible runtime kind. Zero is the bottom element (no
// predecessor yet). An unknown input admits every kind. This lets an
// initialized loop counter survive a back edge, including descent over char.
using Types = unsigned;
constexpr Types unknown =
  ((1u << static_cast<unsigned>(Kind::empty)) - 1) | (1u << static_cast<unsigned>(Kind::integer));

auto domain(Kind k) -> Types { return k == Kind::empty ? unknown : 1u << static_cast<unsigned>(k); }

auto kind_of(Types s) -> Kind { return std::has_single_bit(s) ? static_cast<Kind>(std::countr_zero(s)) : Kind::empty; }

struct FlowState {
  std::vector<Types> locals, stack;

  auto merge(FlowState const& src) -> bool {
    bool changed = false;
    auto join    = [&](auto& dst, auto const& input) {
      if (dst.size() < input.size()) dst.resize(input.size(), unknown);
      for (std::size_t i = 0; i < dst.size(); ++i) {
        auto old = dst[i];
        dst[i]  |= i < input.size() ? input[i] : unknown;
        changed |= old != dst[i];
      }
    };
    join(locals, src.locals);
    join(stack, src.stack);
    return changed;
  }
};

struct Summary {
  unsigned           parent{~0u};
  std::vector<Types> args, stores;
  Types              result{};
  bool               called{};
};

auto contract(Region const& b) -> Types {
  auto const& n = b.name;
  if (b.kind == Routine::binding) return domain(binding_result(b));
  if (n == "as_int" || n == "typeof" || n == "ftypeof") return domain(Kind::integer);
  if (n == "as_float") return domain(Kind::real);
  if (n == "$length" || (b.primitive == compare && b.return_kind == Kind::integer)) return domain(Kind::integer);
  if (n == "append" || n == "concatenate" || n == "slice" || n == "erase") return domain(Kind::array);
  if (n == "not") return domain(Kind::boolean);
  if (n == "index_" || n == "index!" || n == "assert") return unknown;
  if (
    b.primitive == mul
    || b.primitive == Primitive::div
    || b.primitive == negate
    || b.primitive == length
    || b.primitive == compare
    || n == "round"
    || n == "trunc"
    || n == "truncate"
    || n == "ceil"
    || n == "floor"
    || n == "absolute"
    || n == "power"
    || n == "remainder"
    || n == "modc"
    || n == "pi"
  )
    return domain(Kind::real);
  return unknown;
}

// A block worklist converges on branch and loop joins. Across routines
// summaries only gain bits. Escaping stores kill local proofs on reentry.
// Keep runtime guards on speculative sites, including uninitialized captures.
auto refine(Program& p, Captures const& writes, bool early_int_division = false) -> void {
  std::vector<Summary> summary(p.blocks.size());
  for (unsigned id = 0; id < p.blocks.size(); ++id) {
    auto const& b    = p.blocks[id];
    auto&       info = summary[id];
    if (b.kind == Routine::builtin || b.kind == Routine::binding) {
      info.result = contract(b);
      continue;
    }
    info.args.resize(b.arguments);
    if (b.level == 1) info.parent = 0;
    for (auto const& c: std::span(p.code).subspan(b.begin, b.length)) {
      if (c.command != pc_call && c.command != pc_call_and_push_result) continue;
      auto& to  = summary[c.operand];
      to.called = true;
      if (p.blocks[c.operand].level == b.level + 1) {
        if (to.parent == ~0u) to.parent = id;
        else if (to.parent != id) to.parent = ~1u;
      }
    }
  }
  auto written = [&](unsigned level, unsigned slot) {
    return level < writes.size() && slot < writes[level].size() && writes[level][slot];
  };
  std::vector<Types> inferred(p.code.size());
  bool               changed   = true;
  auto               add_types = [&](Types& dst, Types bits) {
    if (bits & ~dst) {
      dst    |= bits;
      changed = true;
    }
  };
  while (changed) {
    changed = false;
    for (unsigned id = 0; id < p.blocks.size(); ++id) {
      auto const& b = p.blocks[id];
      if (!b.length) continue;
      auto& info = summary[id];
      auto  code = std::span(p.code).subspan(b.begin, b.length);
      auto  edge = [](Op op) {
        return (op >= pc_case_if && op <= pc_case_next) || (op >= pc_loop_ascent && op <= pc_loop_if);
      };
      std::vector<unsigned> ids(b.length + 1, ~0u), todo;
      ids[0] = 0;
      for (auto const& c: code)
        if (edge(c.command)) ids[c.operand] = 0;
      unsigned n = 0;
      for (auto& x: ids)
        if (!x) x = n++;
      std::vector<FlowState>     inputs(n);
      std::vector<unsigned char> seen(n), pending(n);
      auto                       send = [&](unsigned pc, FlowState const& input) {
        if (pc == b.length) return;
        auto k = ids[pc];
        if (!seen[k]) {
          inputs[k] = input;
          seen[k]   = 1;
        } else if (!inputs[k].merge(input)) return;
        if (!pending[k]) {
          pending[k] = 1;
          todo.push_back(pc);
        }
      };
      FlowState entry;
      for (auto it = info.args.rbegin(); it != info.args.rend(); ++it)
        entry.stack.push_back(info.called && !b.event ? *it : unknown);
      send(0, entry);
      while (!todo.empty()) {
        auto first = todo.back();
        todo.pop_back();
        pending[ids[first]] = 0;
        auto  state         = inputs[ids[first]];
        auto& stack         = state.stack;
        auto& locals        = state.locals;
        auto  pop           = [&]() {
          if (stack.empty()) return unknown;
          auto r = stack.back();
          stack.pop_back();
          return r;
        };
        auto invalidate = [&]() {
          for (unsigned j = 0; j < locals.size(); ++j)
            if (written(b.level, j)) locals[j] = unknown;
        };
        for (unsigned i = first; i < b.length; ++i) {
          if (i != first && ids[i] != ~0u) {
            send(i, state);
            break;
          }
          auto const& c      = code[i];
          Types       result = unknown;
          if (edge(c.command)) {
            if (c.command != pc_loop_back && c.command != pc_case_next && c.command != pc_loop_count) pop();
            send(c.operand, state);
            if (c.command == pc_loop_back || c.command == pc_case_next) break;
            continue;
          }
          switch (c.command) {
          case pc_assign: {
            auto v = pop();
            if (c.operand == b.level) {
              if (locals.size() <= c.arg) locals.resize(c.arg + 1, unknown);
              locals[c.arg] = v;
              if (info.stores.size() <= c.arg) info.stores.resize(c.arg + 1);
              add_types(info.stores[c.arg], v);
              if (!c.arg && b.kind == Routine::function) add_types(info.result, v);
            }
            continue;
          }
          case pc_assign_writable:
            pop();
            pop();
            pop();
            continue;
          case pc_push_variable         :
          case pc_push_variable_writable: {
            if (c.operand == b.level) {
              if (c.arg < locals.size()) result = locals[c.arg];
            } else if (!written(c.operand, c.arg)) {
              auto owner = c.operand ? id : 0u;
              while (owner < summary.size() && p.blocks[owner].level > c.operand) owner = summary[owner].parent;
              if (owner < summary.size() && p.blocks[owner].level == c.operand && c.arg < summary[owner].stores.size())
                result = summary[owner].stores[c.arg];
            }
            break;
          }
          case pc_push_value          : result = domain(p.literals[c.operand].kind); break;
          case pc_call                :
          case pc_call_and_push_result: {
            auto&       target = summary[c.operand];
            auto const& callee = p.blocks[c.operand];
            result             = target.result;
            if (callee.kind != Routine::builtin) invalidate();
            Types operands{};
            for (unsigned j = c.arg; j > 0; --j) {
              auto v    = pop();
              operands |= v;
              if (j <= target.args.size()) add_types(target.args[j - 1], v);
              if (j == 1 && callee.kind == Routine::builtin) {
                if (c.primitive == successor || c.primitive == predecessor) result = v;
                if (c.primitive == add || c.primitive == sub)
                  result = !v ? 0 : (v & domain(Kind::array)) ? unknown : domain(Kind::real);
              }
            }
            // Keep array arithmetic polymorphic. For integer-only operands
            // the typed arithmetic operators retain the tag except division.
            if (callee.kind == Routine::builtin && operands == domain(Kind::integer)) {
              auto const& name = callee.name;
              if (name == "$divide" || name == "divide")
                result = early_int_division ? domain(Kind::integer) : domain(Kind::real);
              else if (
                name == "$add"
                || name == "$subtract"
                || name == "$multiply"
                || name == "$negative"
                || name == "$quotient"
                || name == "$remainder"
                || name == "$power"
                || name == "$left"
                || name == "$right"
                || name == "$and"
                || name == "$or"
                || name == "$xor"
                || name == "$invert"
                || name.starts_with("bit_")
              )
                result = domain(Kind::integer);
            }
            if (c.command == pc_call) continue;
            break;
          }
          case pc_compare_e :
          case pc_compare_ne:
          case pc_compare_l :
          case pc_compare_le:
          case pc_compare_g :
          case pc_compare_ge:
            pop();
            result = domain(Kind::boolean);
            break;
          case pc_dup:
            if (!stack.empty()) stack.push_back(stack.back());
            continue;
          case pc_dup2:
            if (stack.size() >= 2) {
              auto x = stack.size() - 2;
              stack.push_back(stack[x]);
              stack.push_back(stack[x + 1]);
            }
            continue;
          case pc_swap:
            if (stack.size() >= 2) std::swap(stack.back(), stack[stack.size() - 2]);
            continue;
          case pc_pop          : pop(); continue;
          case pc_yield        : invalidate(); continue;
          case pc_continue     :
          case pc_break_loop   :
          case pc_break_routine: i = b.length; continue;
          default              : continue;
          }
          inferred[b.begin + i] |= result;
          stack.push_back(result);
        }
      }
    }
  }
  for (unsigned i = 0; i < p.code.size(); ++i) {
    auto& c = p.code[i];
    auto  k = kind_of(inferred[i]);
    if (c.inferred == Kind::empty && k != Kind::empty) {
      c.inferred = k;
      ++p.inferred;
    }
  }
}
}  // namespace

auto analyze_assets(Program const& program, engine::FunctionRef<std::string(int)> directory) -> AssetIndex {
  using Word = std::optional<std::string_view>;
  std::deque<std::string> strings;
  auto const              intern = [&](std::string text) -> Word { return strings.emplace_back(std::move(text)); };
  AssetIndex              result;
  if (program.blocks.empty()) return result;
  std::set<std::pair<std::string, AssetRole>> paths;
  std::set<std::string>                       writes;
  auto const                                  menu = ranges::any_of(program.code, [&](auto const& op) {
    return (op.command == pc_call || op.command == pc_call_and_push_result)
        && program.blocks[op.operand].name == "SetStagePlayerScript";
  });
  std::vector<unsigned>                       assignments(program.blocks.front().local_slots);
  for (auto const& op: program.code) {
    if (op.operand || op.arg >= assignments.size()) continue;
    if (op.command == pc_assign) ++assignments[op.arg];
    if (op.command == pc_assign_writable || op.command == pc_push_variable_writable) assignments[op.arg] = 2;
  }
  // Only initialization and routines it can call can create an immediate read dependency.
  // Brace blocks do not carry a lexical parent in classic IR. Recover that edge from their call.
  std::vector<unsigned> parents(program.blocks.size());
  std::vector<Word>     parameter(program.blocks.size());
  std::vector<bool>     ambiguous(program.blocks.size());
  for (unsigned i{}; i < program.blocks.size(); ++i) {
    auto const& owner = program.blocks[i];
    auto const  body  = std::span{program.code}.subspan(owner.begin, owner.length);
    for (std::size_t j{}; j < body.size(); ++j) {
      auto const& op = body[j];
      if (op.command != pc_call && op.command != pc_call_and_push_result) continue;
      auto const& child = program.blocks[op.operand];
      if ((child.kind == Routine::normal || child.kind == Routine::loop) && child.level == owner.level + 1)
        parents[op.operand] = i;
      if (child.arguments != 1 || !child.length || op.arg != 1) continue;
      auto& value = parameter[op.operand];
      if (j && body[j - 1].command == pc_push_value) {
        auto const& literal = program.literals[body[j - 1].operand];
        if (literal.form == Literal::Form::string && literal.text.size() <= 4096) {
          auto arg = intern(text::to_utf8(literal.text).value_or(""));
          if (!value || arg == value) {
            value = arg;
            continue;
          }
        }
      }
      ambiguous[op.operand] = true;
    }
  }
  std::vector<bool>     reachable(program.blocks.size());
  std::vector<unsigned> pending{0};
  for (unsigned i{}; i < program.blocks.size(); ++i)
    if (program.blocks[i].name == "Initialize" || program.blocks[i].name == "Loading") pending.push_back(i);
  while (!pending.empty()) {
    auto const index = pending.back();
    pending.pop_back();
    if (reachable[index]) continue;
    reachable[index]   = true;
    auto const& region = program.blocks[index];
    for (auto const& op: std::span{program.code}.subspan(region.begin, region.length)) {
      if (op.command == pc_yield) break;
      if ((op.command == pc_call || op.command == pc_call_and_push_result) && !reachable[op.operand])
        pending.push_back(op.operand);
    }
  }
  std::vector<Word>              globals(assignments.size()), stack;
  std::vector<std::vector<Word>> frames(program.blocks.size()), arguments(program.blocks.size());
  // Revisit a forwarding routine once, after seeing all of its initialization callers.
  // Retain a formal only when every call supplies the same constant for that position.
  std::vector<std::size_t>       deferred;
  constexpr auto                 max_length = 4096uz;
  for (std::size_t index{}; index < program.blocks.size() + deferred.size(); ++index) {
    auto const  revisit = index >= program.blocks.size();
    auto const  i       = revisit ? deferred[index - program.blocks.size()] : index;
    auto const& region  = program.blocks[i];
    if (!region.length) continue;
    stack.clear();
    if (revisit) {
      frames[i].clear();
      stack.assign_range(arguments[i] | views::reverse);
    } else if (!ambiguous[i] && parameter[i]) stack.push_back(parameter[i]);
    auto& locals = frames[i];
    locals.resize(region.local_slots);
    bool immediate = reachable[i];
    for (auto const& op: std::span{program.code}.subspan(region.begin, region.length)) {
      if (op.command == pc_push_value) {
        auto const& value = program.literals[op.operand];
        stack.push_back(
          value.form == Literal::Form::string && value.text.size() <= max_length
            ? intern(text::to_utf8(value.text).value_or(""))
            : Word{}
        );
      } else if (op.command == pc_push_variable) {
        if (!op.operand && op.arg < globals.size()) stack.push_back(globals[op.arg]);
        else {
          auto scope = i;
          while (scope && program.blocks[scope].level > op.operand) {
            auto const parent =
              program.blocks[scope].lexical_parent ? program.blocks[scope].lexical_parent : parents[scope];
            if (parent >= program.blocks.size() || program.blocks[parent].level >= program.blocks[scope].level) break;
            scope = parent;
          }
          stack.push_back(
            program.blocks[scope].level == op.operand && op.arg < frames[scope].size() ? frames[scope][op.arg] : Word{}
          );
        }
      } else if (op.command == pc_assign || op.command == pc_pop) {
        if (stack.empty()) continue;
        if (op.command == pc_assign) {
          if (!op.operand && op.arg < globals.size() && assignments[op.arg] == 1) globals[op.arg] = stack.back();
          else if (op.operand == region.level && op.arg < locals.size()) locals[op.arg] = stack.back();
        }
        stack.pop_back();
      } else if (op.command == pc_call || op.command == pc_call_and_push_result) {
        auto const& name     = program.blocks[op.operand].name;
        auto const  base     = stack.size() - ranges::min(stack.size(), static_cast<std::size_t>(op.arg));
        auto const  argument = [&](unsigned slot) -> Word {
          if (slot >= op.arg || stack.size() < op.arg) return {};
          return stack[base + slot];
        };
        auto const& called = program.blocks[op.operand];
        if (!revisit && immediate && called.length && called.arguments && called.arguments <= 32 && !called.variadic) {
          auto&      values = arguments[op.operand];
          bool const first  = values.empty();
          if (first) values.resize(called.arguments);
          for (unsigned slot{}; slot < values.size(); ++slot) {
            if (first) values[slot] = argument(slot);
            else if (values[slot] != argument(slot)) values[slot].reset();
          }
        }
        Word folded;
        if (name == "GetCurrentScriptDirectory" || name == "GetMainScriptDirectory")
          folded = intern(directory(name == "GetMainScriptDirectory" ? 0 : op.line));
        else if (
          name == "concatenate"
          && op.arg == 2
          && stack.size() >= 2
          && stack[base]
          && stack.back()
          && stack[base]->size() + stack.back()->size() <= max_length
        )
          folded = intern(std::string{*stack[base]}.append(*stack.back()));
        else if (name == "SetCommonData" || name == "SetAreaCommonData" || name == "SetCommonDataPtr") {
          if (immediate) {
            auto const key  = argument(name == "SetAreaCommonData" ? 1u : 0u);
            auto const area = name == "SetAreaCommonData" ? argument(0) : Word{};
            if (key && name != "SetCommonDataPtr") writes.emplace(*key);
            else if (area) result.dynamic_areas.emplace_back(*area);
            else if (!revisit && region.arguments && !region.variadic && name != "SetCommonDataPtr") {
              if (deferred.empty() || deferred.back() != i) deferred.push_back(i);
            } else result.dynamic_write = true;
          }
        } else if (name == "SetDefaultCommonDataArea" || name == "ClearCommonData" || name == "DeleteCommonData") {
          if (immediate) result.dynamic_write = true;
        } else if (
          name == "ClearAreaCommonData"
          || name == "DeleteAreaCommonData"
          || name == "DeleteWholeAreaCommonData"
          || name == "LoadCommonDataAreaA1"
          || name == "LoadCommonDataAreaA2"
          || name == "CopyCommonDataArea"
        ) {
          if (immediate) {
            if (auto area = argument(0)) result.dynamic_areas.emplace_back(*area);
            else result.dynamic_write = true;
          }
        } else if (paths.size() < 512) {
          Word path;
          if (
            name == "LoadScript"
            || name == "LoadScriptInThread"
            || name == "StartShotScript"
            || name == "StartItemScript"
            || name == "SetStageMainScript"
            || name == "SetStagePlayerScript"
            || name == "AddArchiveFile"
            || name == "LoadEnemyShotData"
            || name == "LoadPlayerShotData"
            || name == "LoadItemData"
            || name == "LoadTexture"
            || name == "LoadMesh"
            || name == "LoadSound"
          )
            path = argument(0);
          else if (
            name == "ObjPrim_SetTexture"
            || name == "ObjMesh_Load"
            || name == "ObjShader_SetShaderF"
            || name == "ObjSound_Load"
          )
            path = argument(1);
          else if (name == "ObjShader_SetTexture") path = argument(2);
          if (path && !path->empty() && !path->contains('\0')) {
            auto role = AssetRole::file;
            if (name == "SetStageMainScript" || name == "SetStagePlayerScript") role = AssetRole::candidate;
            if (name == "LoadScript" || name == "LoadScriptInThread") role = AssetRole::script;
            if (name == "StartItemScript") role = AssetRole::item;
            if (name == "StartShotScript") role = AssetRole::shot;
            paths.emplace(*path, role);
          }
        }
        // Preserve finite script choices even when an array index is supplied at run time.
        if (folded && paths.size() < 512 && !folded->contains('\0')) {
          if (menu && !region.level && folded->ends_with(".dnh")) paths.emplace(*folded, AssetRole::candidate);
          else if (
            folded->ends_with(".wav")
            || folded->ends_with(".ogg")
            || folded->ends_with(".flac")
            || folded->ends_with(".opus")
            || folded->ends_with(".mqo")
            || folded->ends_with(".fx")
          )
            paths.emplace(*folded, AssetRole::file);
        }
        stack.resize(base);
        if (op.command == pc_call_and_push_result) stack.push_back(std::move(folded));
      } else if (op.command != pc_skip) {
        if (op.command == pc_yield) immediate = false;
        stack.clear();
      }
    }
  }
  for (auto const& [name, role]: paths) result.paths.push_back({.name = name, .role = role});
  result.writes.assign(writes.begin(), writes.end());
  return result;
}

auto analyze(Program& program, bool diagnostics, bool early_int_division) -> std::expected<void, Diagnostic> {
  for (auto& r: program.blocks) {
    if (r.kind == Routine::builtin) r.primitive = primitive(r.name);
    // A native callback may reenter the scheduler through an event or
    // suspend its caller. Unknown callbacks are never synchronous leaves.
    if (r.kind == Routine::builtin && r.name == "invoke") {
      r.effects     = Effects::unknown();
      r.may_reenter = r.may_yield = r.effect = r.escapes = true;
    }
    if (r.kind == Routine::binding) {
      r.may_reenter = !r.leaf || r.effects.reenters;
      if (!r.leaf) r.effects = Effects::unknown();
      r.may_yield = r.effects.suspends;
      r.effect    = r.effects.observable();
      r.escapes   = false;
    }
  }
  // The frontend emits pop / scope call / case end for an explicit
  // "others". Preserve its presence on the pop even if inlining erases
  // an empty scope. Without "others" there is only pop / case end.
  for (auto const& r: program.blocks) {
    if (!r.event || r.name != "Event" || r.length < 3) continue;
    auto tail = std::span(program.code).subspan(r.begin, r.length).last<3>();
    if (tail[0].command == pc_pop && tail[1].command == pc_call && tail[2].command == pc_case_end) tail[0].arg = 1;
  }
  auto const writes = captures(program);
  // Each pass removes at least one anonymous scope call. A newly
  // exposed leaf must independently pass the same escape/slot checks.
  while (inline_scopes(program)) {}
  for (auto& r: program.blocks) {
    auto body = std::span(program.code).subspan(r.begin, r.length);
    if (auto result = link(body); !result) return result;
    r.local_slots = r.kind == Routine::function ? 1 : 0;
    for (auto const& op: body) {
      if (
        op.operand == r.level
        && (op.command == pc_assign || op.command == pc_push_variable || op.command == pc_push_variable_writable)
      )
        r.local_slots = static_cast<std::uint16_t>(
          ranges::max(static_cast<unsigned>(r.local_slots), ranges::min(op.arg, 65534u) + 1)
        );
    }
  }
  fold_constant_arrays(program);
  for (auto& r: program.blocks)
    if (auto result = infer(program, r, writes); !result) return result;
  compact(program);
  propagate_globals(program);
  if (diagnostics) refine(program, writes, early_int_division);
  std::unordered_map<std::uint64_t, unsigned> numbers;
  std::unordered_map<std::int64_t, unsigned>  integers;
  std::unordered_map<std::wstring, unsigned>  strings;
  // Include all 64 bits of each integer or floating point element, including signed zero.
  auto                                        hash = [](Literal const* l) {
    if (l->form == Literal::Form::integer_array)
      return fingerprint(std::as_bytes(std::span{l->integers}), static_cast<unsigned>(l->form));
    return fingerprint(std::as_bytes(std::span(l->numbers)), static_cast<unsigned>(l->form));
  };
  auto equal = [](Literal const* a, Literal const* b) {
    return a->form == b->form
        && a->integers == b->integers
        && ranges::equal(std::as_bytes(std::span(a->numbers)), std::as_bytes(std::span(b->numbers)));
  };
  std::unordered_map<Literal const*, unsigned, decltype(hash), decltype(equal)> arrays;
  std::vector<Literal>                                                          unique;
  for (auto& op: program.code) {
    if (op.command != pc_push_value) continue;
    auto const& lit  = program.literals[op.operand];
    auto const  next = static_cast<unsigned>(unique.size());
    if (lit.kind == Kind::real)
      op.operand = numbers.try_emplace(std::bit_cast<std::uint64_t>(lit.number), next).first->second;
    else if (lit.kind == Kind::integer) op.operand = integers.try_emplace(lit.integer, next).first->second;
    else if (lit.form == Literal::Form::string) op.operand = strings.try_emplace(lit.text, next).first->second;
    else if (lit.kind == Kind::array) op.operand = arrays.try_emplace(&lit, next).first->second;
    else op.operand = next;
    if (op.operand == next) unique.push_back(lit);
  }
  program.literals = std::move(unique);
  build_switches(program);
  bool changed = true;
  while (changed) {
    changed = false;
    for (auto& r: program.blocks) {
      for (auto const& c: std::span(program.code).subspan(r.begin, r.length)) {
        if (c.command != Op::pc_call && c.command != Op::pc_call_and_push_result) continue;
        auto const& target    = program.blocks[c.operand];
        auto        inherited = target.effects;
        if (target.kind == Routine::task) inherited.suspends = false;
        if (r.effects.merge(inherited)) changed = true;
        if (target.may_reenter && !r.may_reenter) {
          r.may_reenter = true;
          changed       = true;
        }
        // A spawned task yields to its caller and keeps its own continuation.
        // Its first turn can still reenter the caller through a binding.
        if (target.kind != Routine::task && target.may_yield && !r.may_yield) {
          r.may_yield        = true;
          r.effects.suspends = true;
          changed            = true;
        }
        if ((target.escapes || (target.kind == Routine::task && !target.synchronous())) && !r.escapes) {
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

// The interpreter and both native execution paths materialize the same suspended loop frame.
// Decode its actual continuation. A reset after the last yield is never part of this interval.
auto PreviewProgram::induction(
  Program const&               program,
  unsigned                     block,
  unsigned                     resume,
  std::span<Instruction const> caller,
  unsigned                     return_pc,
  double                       i,
  double                       bound
) noexcept -> std::optional<PreviewProgram> {
  using enum Op;
  if (
    block >= program.blocks.size()
    || return_pc >= caller.size()
    || return_pc < 5
    || !std::isfinite(i)
    || !std::isfinite(bound)
  )
    return {};
  auto const& loop = program.blocks[block];
  if (
    loop.kind != Routine::loop
    || loop.length > instruction_limit
    || loop.length < 6
    || resume != loop.length
    || loop.begin > program.code.size()
    || loop.length > program.code.size() - loop.begin
  )
    return {};
  auto const code = std::span{program.code}.subspan(loop.begin, loop.length);
  if (
    code.front().command != pc_assign
    || code.front().operand != loop.level
    || code.front().arg
    || code.back().command != pc_yield
    || code.back().operand != resume
  )
    return {};
  auto const& enter = caller[return_pc - 1];
  if (enter.command != pc_call || enter.operand != block || enter.arg != 1 || caller[return_pc - 2].command != pc_dup)
    return {};
  auto const up = caller[return_pc - 3].command == pc_loop_ascent;
  if (!up && (return_pc < 6 || caller[return_pc - 4].command != pc_loop_descent)) return {};
  auto const head = return_pc - (up ? 5u : 6u);
  auto const back = return_pc + static_cast<unsigned>(up);
  if (
    back >= caller.size()
    || caller[back].command != pc_loop_back
    || caller[back].operand != head
    || caller[head].command != pc_dup2
    || caller[head + 1].primitive != Primitive::compare
  )
    return {};
  auto const& increment = caller[up ? return_pc : return_pc - 3];
  if (
    increment.command != pc_call_and_push_result
    || increment.arg != 1
    || increment.primitive != (up ? Primitive::successor : Primitive::predecessor)
  )
    return {};
  auto const step = up ? 1. : -1.;
  // Descent decrements before entering the loop. The lower bound is inclusive.
  if (i + step == i || (up ? !(i + step < bound) : !(i > bound))) return {};
  auto const& write = code[code.size() - 2];
  if (write.command != pc_call || write.arg != 3 || write.operand >= program.blocks.size()) return {};
  auto const& binding = program.blocks[write.operand];
  if (binding.kind != Routine::binding || binding.name != "ObjMove_SetPosition") return {};
  return PreviewProgram{&program, code.subspan(1, code.size() - 3), loop.level, i, step};
}

auto PreviewProgram::evaluate(double u) const noexcept -> std::optional<Write> {
  using enum Op;
  if (!ir || body.size() > instruction_limit || !(u >= 0 && u <= 1)) return {};
  std::array<double, slot_limit> stack{}, locals{};
  std::bitset<slot_limit>        initialized{};
  locals[0] = current + step * u;
  initialized.set(0);
  auto top = 0uz;
  for (auto const& op: body) {
    switch (op.command) {
    case pc_push_value: {
      if (top == stack.size() || op.operand >= ir->literals.size()) return {};
      auto const& literal = ir->literals[op.operand];
      if (literal.kind != Kind::real || literal.form != Literal::Form::scalar) return {};
      stack[top++] = literal.number;
      break;
    }
    case pc_push_variable:
      if (top == stack.size()) return {};
      if (op.operand == level) {
        if (op.arg >= locals.size() || !initialized[op.arg]) return {};
        stack[top++] = locals[op.arg];
      } else {
        auto const values = std::span{constants}.first(constant_count);
        auto const it =
          ranges::find_if(values, [&](auto const& c) { return c.scope == op.operand && c.slot == op.arg; });
        if (it == values.end()) return {};
        stack[top++] = it->value;
      }
      break;
    case pc_assign:
      if (!top || op.operand != level || !op.arg || op.arg >= locals.size()) return {};
      locals[op.arg] = stack[--top];
      initialized.set(op.arg);
      break;
    case pc_call_and_push_result: {
      if (op.operand >= ir->blocks.size() || top < op.arg) return {};
      auto const& callee = ir->blocks[op.operand];
      if (callee.kind == Routine::binding && op.arg == 1) {
        auto& input = stack[top - 1];
        if (callee.name == "sin" || callee.name == "cos") {
          // Match the degree conversion order used by evaluate_numeric.
          constexpr auto half_turn = 180.;
          auto const     radians   = input * std::numbers::pi / half_turn;
          input                    = callee.name == "sin" ? ::engine::math::sin(radians) : ::engine::math::cos(radians);
        } else if (source && input == source->id && (callee.name == "ObjMove_GetX" || callee.name == "ObjMove_GetY"))
          input = callee.name == "ObjMove_GetX" ? source->x : source->y;
        else return {};
        break;
      }
      if (callee.kind != Routine::builtin || callee.return_kind == Kind::integer || callee.primitive != op.primitive)
        return {};
      if (op.primitive == Primitive::negate && op.arg == 1) stack[top - 1] = -stack[top - 1];
      else {
        if (op.arg != 2 || op.primitive < Primitive::add || op.primitive > Primitive::div) return {};
        auto const rhs = stack[--top];
        if (op.primitive == Primitive::div && rhs == 0.) return {};
        stack[top - 1] = fold(op.primitive, stack[top - 1], rhs);
      }
      break;
    }
    default: return {};
    }
    if (top && !std::isfinite(stack[top - 1])) return {};
  }
  if (top != 3 || stack[0] < 0. || stack[0] > std::numeric_limits<int>::max() || stack[0] != std::trunc(stack[0]))
    return {};
  return Write{static_cast<unsigned>(stack[0]), stack[1], stack[2]};
}
}  // namespace engine::script
