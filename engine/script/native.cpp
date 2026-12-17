module;
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <windows.h>
// CNG declarations require the Windows base types.
#include <bcrypt.h>

module dnh.engine.native;
import std;
import dnh.engine.jobs;
import dnh.engine.script;

namespace engine::script {
SigningKey::~SigningKey() { SecureZeroMemory(bytes.data(), bytes.size()); }

namespace {
using enum Op;
using enum Primitive;
#include "native_build.inc"
constexpr auto literal = Trace::registers;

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
struct Statement {
  unsigned                 pc{}, next{};
  std::vector<Instruction> code;
};

struct Flow {
  unsigned               level{}, depth{}, start{~0u};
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
          count       = std::max(count, slot + 1);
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

constexpr auto bridge_symbol = std::numeric_limits<unsigned>::max();
constexpr auto first_symbol  = bridge_symbol - static_cast<unsigned>(NumericBinding::player_y);

auto regions(Program const& p, std::vector<Expression>& result) -> void {
  constexpr auto max_depth = (4096u - 64u) / 8u;  // stay inside the Win64 stack guard page
  using enum Op;
  for (auto const& b: p.blocks) {
    auto       body = std::span(p.code).subspan(b.begin, b.length);
    unsigned   pc   = 0;
    Expression block;
    auto       flush = [&] {
      if (!block.flow.lines.empty()) {
        auto const& first = block.flow.lines.front();
        // Single simple operations already have a fused interpreter path.
        // A call plus dependent arithmetic spans multiple dispatches.
        if (block.flow.lines.size() > 1 || first.code.size() > Trace::registers) result.push_back(std::move(block));
      }
      block = {};
    };
    while (pc < body.size()) {
      auto const start = pc;
      auto       first = body[pc].command;
      if (
        !block.flow.lines.empty()
        && (first == pc_case_next || first == pc_loop_back || first == pc_case_begin || first == pc_case_end || first == pc_skip)
      ) {
        block.flow.lines.push_back({pc, pc + 1, {body[pc]}});
        ++pc;
        continue;
      }
      if (first != pc_push_value && first != pc_push_variable) {
        flush();
        ++pc;
        continue;
      }
      auto     locals = block.locals, globals = block.globals, extent = block.extent, capture = block.capture;
      unsigned depth = 0, high = 0;
      bool     complete = false, condition = false;
      unsigned shortcut = ~0u;
      // A failed parse resumes after this operand. A later operand may
      // begin a self-contained statement above an existing VM stack prefix.
      for (; pc < body.size() && !complete; ++pc) {
        auto const& i  = body[pc];
        auto const  op = i.command;
        if (condition) {
          if (op == pc_call_and_push_result && i.numeric == not_code && i.arg == 1) continue;
          // Woo lowers short circuiting to dup/test/pop. Follow the
          // taken edge only when the final consumer also pops the boolean.
          if (op == pc_dup && pc + 2 < body.size() && body[pc + 2].command == pc_pop) {
            auto const& test = body[pc + 1];
            if ((test.command != pc_case_if && test.command != pc_case_if_not) || test.operand >= body.size()) break;
            auto const& sink = body[test.operand];
            if (sink.command != pc_case_if && sink.command != pc_case_if_not && sink.command != pc_loop_if) break;
            shortcut = ((sink.command == pc_case_if) == (test.command == pc_case_if)) ? sink.operand : test.operand + 1;
            pc      += 2;
            complete = true;
            continue;
          }
          if (op != pc_case_if && op != pc_case_if_not && op != pc_loop_if) break;
          complete = true;
        } else if (op == pc_push_variable || op == pc_push_value || op == pc_assign) {
          if (op == pc_push_value) {
            if (p.literals[i.operand].kind != Kind::real || i.operand > INT32_MAX / 8) break;
          } else {
            if (i.arg > INT32_MAX / 8) break;
            bool const parent = i.operand && i.operand != b.level;
            if (parent && capture && capture != i.operand) break;
            if (parent) capture = i.operand;
            auto& count = parent ? extent : i.operand ? locals : globals;
            count       = std::max(count, i.arg + 1);
          }
          if (op == pc_assign) {
            if (depth != 1) break;
            complete = true;
          } else if (++depth > max_depth) break;
        } else if (op == pc_call_and_push_result || op == pc_call) {
          if (depth < i.arg || (!i.arg && (i.numeric < leaf_first || depth >= max_depth))) break;
          if (i.numeric >= leaf_first && i.numeric < not_code) {
            if (i.arg > 6) break;
            if (op == pc_call) {
              if (depth != i.arg) break;
              complete = true;
            } else {
              if (i.inferred == Kind::boolean) {
                if (depth != i.arg) break;
                condition = true;
              } else if (i.inferred != Kind::real) break;
              depth = depth - i.arg + 1;
            }
          } else {
            if (op != pc_call_and_push_result) break;
            if (
              i.primitive == compare
              && i.arg == 2
              && depth == 2
              && pc + 1 < body.size()
              && body[pc + 1].command >= pc_compare_e
              && body[pc + 1].command <= pc_compare_ne
            ) {
              condition = true;
              ++pc;
            } else if (i.primitive >= add && i.primitive <= Primitive::div && i.arg == 2) --depth;
            else if (i.arg != 1 || (i.primitive != negate && i.primitive != successor && i.primitive != predecessor))
              break;
          }
        } else break;
        high = std::max(high, depth);
      }
      if (!complete) {
        flush();
        pc = std::max(pc, start + 1);
        continue;
      }
      if (block.flow.lines.empty()) {
        block.pc         = b.begin + start;
        block.flow.level = b.level;
        block.flow.start = start;
      }
      block.locals     = locals;
      block.globals    = globals;
      block.extent     = extent;
      block.capture    = capture;
      block.flow.depth = std::max(block.flow.depth, high);
      block.flow.lines.push_back({
        start, pc, {body.begin() + start, body.begin() + pc}
      });
      if (shortcut != ~0u) {
        auto& ops           = block.flow.lines.back().code;
        ops[ops.size() - 3] = ops[ops.size() - 2];
        ops.resize(ops.size() - 2);
        ops.back().operand = shortcut;
      }
    }
    flush();
  }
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
  static constexpr std::uint64_t abi = 0x444e480000000008ULL;
  // Data on disk is entirely fixed-width. Never persist a C++ pointer, bool,
  // padding byte, callable or the compiler's temporary instruction vectors.
  using LoopRecord                   = std::array<unsigned, 3 + 4 * Trace::registers>;
  using SiteRecord                   = std::array<unsigned, 9>;
  using Header                       = std::array<std::uint64_t, 9>;
  using Digest                       = std::array<unsigned char, 32>;

  // A checksum alone cannot authorize executable bytes from a game tree.
  // The per-user authentication key never travels with the images. Losing
  // access to it simply disables native persistence, not the interpreter.
  static auto local_key(Digest& key) -> bool {
    std::wstring path(32768, L'\0');
    auto const   n = GetEnvironmentVariableW(L"LOCALAPPDATA", path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size()) return false;
    path.resize(n);
    path += L"\\dnh-woo2";
    if (!CreateDirectoryW(path.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    if (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) return false;
    path           += L"\\native-v1.key";
    auto const file = CreateFileW(
      path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr
    );
    DWORD bytes{};
    if (file != INVALID_HANDLE_VALUE) {
      LARGE_INTEGER size{};
      bool const    ok = GetFileSizeEx(file, &size)
                      && size.QuadPart == sizeof key
                      && ReadFile(file, key.data(), sizeof key, &bytes, nullptr)
                      && bytes == sizeof key;
      CloseHandle(file);
      return ok;
    }
    if (
      GetLastError() != ERROR_FILE_NOT_FOUND
      || BCryptGenRandom(nullptr, key.data(), sizeof key, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0
    )
      return false;
    // Exclusive creation protects concurrent compilers. A race loser runs
    // without publishing this image and retries on the next script.
    auto const out = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) return false;
    bool const ok =
      WriteFile(out, key.data(), sizeof key, &bytes, nullptr) && bytes == sizeof key && FlushFileBuffers(out);
    CloseHandle(out);
    if (!ok) DeleteFileW(path.c_str());
    return ok;
  }

  SigningKey* signing{};

  auto seal(std::span<std::byte const> content, Bytes& token, bool reading) const -> bool {
    if (content.size() > INT32_MAX || (reading && token.size() != sizeof(Digest))) return false;
    Digest key{}, digest{};
    {
      if (!signing) return false;
      std::lock_guard guard(signing->lock);
      if (!signing->ready) {
        if (!local_key(signing->bytes)) {
          SecureZeroMemory(signing->bytes.data(), sizeof key);
          return false;
        }
        signing->ready = true;
      }
      key = signing->bytes;
    }
    auto*      first  = reinterpret_cast<PUCHAR>(const_cast<std::byte*>(content.data()));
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
    std::span<std::byte const> stream,
    std::uint64_t              key,
    Program const&             p,
    std::vector<Loop>&         loops,
    std::vector<Expression>&   sites
  ) -> bool {
    if (stream.size() < sizeof(Header)) return false;
    Header h{};
    std::memcpy(h.data(), stream.data(), sizeof h);
    baseline = (h[1] & 2u) != 0;
    if (
      h[0] != abi
      || h[1] != flags()
      || !h[2]
      || h[2] > INT32_MAX
      || h[3] > h[2] / 4
      || h[4] > (INT32_MAX - h[2]) / 8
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
      if (!bytes.empty()) std::memcpy(bytes.data(), part.data(), bytes.size());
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
      std::memcpy(&v, part.data() + fix.field, sizeof v);
      if (v || fix.field < 2) return false;
      auto const next = std::upper_bound(starts.begin(), starts.end(), fix.field);
      if (next == starts.begin() || fix.field < *(next - 1) + 2 || (next != starts.end() && fix.field + 4 > *next))
        return false;
      auto const modrm = std::to_integer<unsigned>(part[fix.field - 1]);
      if (fix.pool >= first_symbol) {
        if (part[fix.field - 2] != std::byte{0xff} || modrm != 0x15) return false;
      } else if ((modrm & 0xc7u) != 5u) return false;
      end = fix.field + 4;
    }
    auto pop = [&](auto& record) {
      std::memcpy(record.data(), metadata.data(), sizeof record);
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

  void append(std::byte b) { text.push_back(b); }

  void emit(std::initializer_list<unsigned> bytes) {
    for (auto b: bytes) append(static_cast<std::byte>(b));
  }

  void word(unsigned v) {
    for (auto b: std::as_bytes(std::span(&v, 1))) append(b);
  }

  void constant(double v) {
    auto const bits = std::bit_cast<std::uint64_t>(v);
    auto const slot = static_cast<unsigned>(std::ranges::find(pool, bits) - pool.begin());
    if (slot == pool.size()) pool.push_back(bits);
    fixups.push_back({pos(), slot});
    word(0);
  }

  // Win64 leaf ABI: RCX points at checked local doubles, EDX holds the
  // positive trip count. Never retain pointers to a moving VM stack.
  void compile(Loop const& loop, bool optimize) {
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

  void flow(Flow const& plan);

  void expression(Expression const& e, bool optimize) {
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
    static_assert(offsetof(Batch, results) == 24 && offsetof(Batch, outer) == 72);
    if (e.capture) emit({0x49, 0x8b, 0x40, offsetof(Batch, outer)});  // mov rax,[r8+outer]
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
        emit({0xfc, 0xff, 0x72, 3, 0x31, 0xc0, 0xc3});
        emit({0xf2, 0x0f, 0x10, 0x80 + base + r * 8});
        word(s.slot * 8);
      }
      live[r] = &s;
    }
    for (unsigned r = 0; r < e.result.produced; ++r)
      emit({0xf2, 0x41, 0x0f, 0x11, 0x40 + r * 8, static_cast<unsigned>(offsetof(Batch, results)) + r * 8});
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
      LoopRecord  r{item.pc, t.size, unsigned(t.suspend) + 2u * unsigned(t.shared)};
      for (unsigned i = 0; i < t.size; ++i) {
        auto const& a = t.inputs[i];
        auto        j = 3 + i * 4;
        r[j]          = a.level;
        r[j + 1]      = a.slot;
        r[j + 2]      = a.index;
        r[j + 3]      = unsigned(a.written);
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
void Image::flow(Flow const& plan) {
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
    if (i.command == pc_push_value) return unsigned(offsetof(Batch, constants));
    if (!i.operand) return unsigned(offsetof(Batch, globals));
    return unsigned(i.operand == plan.level ? offsetof(Batch, locals) : offsetof(Batch, outer));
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
    std::memcpy(text.data() + at, &d, 4);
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
    return (std::uint64_t(base(op)) << 32U) | static_cast<std::uint32_t>(op.arg);
  };
  constexpr auto invalid   = ~std::uint64_t{};
  auto           forwarded = invalid;
  for (auto const& line: plan.lines) {
    labels.push_back({pos(), line.pc});
    if (std::ranges::binary_search(joins, line.pc)) {
      constants_loaded = false;
      loaded           = ~0u;
      forwarded        = invalid;
      guarded.clear();
    }
    bool mapped  = false;
    bool can_nan = false;
    for (auto const& i: line.code) {
      if (i.command == pc_call_and_push_result) can_nan = true;
      if (i.command != pc_push_variable && i.command != pc_assign) continue;
      if (std::ranges::find(guarded, slot_key(i)) != guarded.end()) continue;
      guarded.push_back(slot_key(i));
      if (!mapped) {
        emit({0xb8});
        word(line.pc);
        mapped = true;
      }
      load_base(base(i));
      emit({0x66, 0x41, 0x81, 0xbb});
      word(i.arg * 8 + 6);
      emit({0xfc, 0xff, 0x0f, 0x83});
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
    for (auto const& i: line.code) {
      auto const op = i.command;
      if (op == pc_push_variable || op == pc_push_value) {
        if (depth) prefix(true, 0, depth - 1);
        if (op == pc_push_variable && forwarded == slot_key(i)) emit({0x66, 0x0f, 0x28, 0xc5});
        else {
          if (op == pc_push_value) {
            if (!constants_loaded) emit({0x4d, 0x8b, 0x4a, base(i)});
            constants_loaded = true;
          } else load_base(base(i));
          emit({0xf2, 0x41, 0x0f, 0x10, op == pc_push_value ? 0x81u : 0x83u});
          word((op == pc_push_value ? i.operand : i.arg) * 8);
        }
        ++depth;
      } else if (op == pc_assign) {
        if (can_nan) {
          // Every arithmetic result, including sqrt(-x), may collide
          // with a NaN-box tag. A guarded plain copy cannot do so.
          emit({0x66, 0x48, 0x0f, 0x7e, 0xc2, 0x48, 0x89, 0xd0, 0x48, 0xc1, 0xe8,
                48,   0x3d, 0xfc, 0xff, 0,    0,    0x72, 10,   0x48, 0xba});
          word(0);
          word(0x7ff80000);
          load_base(base(i));
          emit({0x49, 0x89, 0x93});
          word(i.arg * 8);
        } else {
          load_base(base(i));
          emit({0xf2, 0x41, 0x0f, 0x11, 0x83});
          word(i.arg * 8);
        }
        forwarded  = invalid;
        // Only materialize the forwarding register if the successor reads it.
        auto index = static_cast<std::size_t>(&line - plan.lines.data());
        if (index + 1 < plan.lines.size() && std::ranges::any_of(plan.lines[index + 1].code, [&](auto const& read) {
          return read.command == pc_push_variable && slot_key(read) == slot_key(i);
        })) {
          if (can_nan) emit({0x66, 0x48, 0x0f, 0x6e, 0xea});
          else emit({0x66, 0x0f, 0x28, 0xe8});
          forwarded = slot_key(i);
        }
      } else if (op == pc_case_next || op == pc_loop_back) {
        emit({0xe9});
        jump(i.operand);
      } else if (op == pc_case_if || op == pc_case_if_not || op == pc_loop_if) {
        emit({0x84, 0xc0, 0x0f, ((op == pc_case_if) != invert) ? 0x85u : 0x84u});
        jump(i.operand);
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
          invert = !invert;
          continue;
        }
        if (i.numeric >= leaf_first) {
          if (depth) {
            for (unsigned k = 0; k < std::min(depth - 1, kept); ++k) stack(true, {k + 2, k});
            stack(true, {0, depth - 1});
          }
          depth -= i.arg;
          emit({0x4c, 0x89, 0xd1, 0xba});
          word(i.numeric - leaf_first);
          emit({0x4c, 0x8d, 0x84, 0x24});
          word(shadow + depth * 8);
          emit({0x41, 0xb9});
          word(static_cast<unsigned>(i.line));
          emit({0xff, 0x15});
          constants_loaded = false;
          loaded           = ~0u;
          forwarded        = invalid;
          guarded.clear();
          fixups.push_back({pos(), bridge_symbol - (i.numeric - leaf_first)});
          word(0);
          emit({0x4c, 0x8b, 0x94, 0x24});
          word(frame - 8);
          emit({0x41, 0x80, 0x7a, offsetof(Batch, failed), 0, 0x0f, 0x85});
          exits.push_back(pos());
          word(0);
          for (unsigned k = 0; k < std::min(depth, kept); ++k) stack(false, {k + 2, k});
          if (i.inferred == Kind::boolean) {
            emit({0xf2, 0x0f, 0x2c, 0xc0});  // cvttsd2si eax,xmm0
          }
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
    auto const data   = std::as_bytes(std::span(image.pool));
    auto const symbol = (code.size() + data.size() + 7u) & ~std::size_t{7};
    auto const info =
      symbol + sizeof(std::uintptr_t) * static_cast<std::size_t>(std::ranges::count_if(image.fixups, [](auto const& r) {
      return r.pool >= first_symbol;
    }));
    auto const size = info + plans.size() * 8;
    if (plans.size() != image.offsets.size() || address) return false;
    if (!size || size > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) return false;
    address = static_cast<std::byte*>(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!address) return false;
    std::memcpy(address, code.data(), code.size());
    if (!data.empty()) std::memcpy(address + code.size(), data.data(), data.size());
    auto linked = symbol;
    for (auto const r: image.fixups) {
      unsigned dest;
      if (r.pool >= first_symbol) {
        auto const target = options.symbol(bridge_symbol - r.pool);
        if (!target) return false;
        std::memcpy(address + linked, &target, sizeof target);
        dest    = static_cast<unsigned>(linked);
        linked += sizeof target;
      } else dest = static_cast<unsigned>(code.size()) + r.pool * 8;
      auto const displacement = dest - r.field - 4;
      std::memcpy(address + r.field, &displacement, 4);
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
      std::memcpy(address + at, rec.data(), rec.size());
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
    return true;
  }
};
}  // namespace

// Publication is one-way. Both the baseline and optimized page remain alive
// across a handoff, even when a worker finishes between lookup and execution.
struct Native::State {
  Cache                    cache;
  Options                  options;
  std::vector<Loop>        loops;
  std::vector<unsigned>    sites;
  std::vector<Expression>  expr;
  Page                     base, optimized;
  std::atomic<Page const*> active{};
  std::atomic<unsigned>    compiled{}, loaded{}, rejected{};
  std::atomic<bool>        requested{};
  std::atomic<unsigned>    visits{};

  struct Cost {
    unsigned iterations, live;
  };

  auto acquire(std::shared_ptr<State> const& lifetime, Cost cost) -> Page const* {
    auto& s    = *this;
    auto* page = s.active.load(std::memory_order_acquire);
    if (page != &s.optimized && !s.requested.load(std::memory_order_relaxed)) {
      // Wait for a repeated back edge before spending a page. Tier two
      // amortizes the extra pass when the avoided cell traffic reaches a page.
      auto const seen = s.visits.fetch_add(std::min(cost.iterations, 4096u)) + std::min(cost.iterations, 4096u);
      if (seen < 2) return page;
      if (!s.requested.exchange(true)) {
        page = s.active.load(std::memory_order_acquire);
        if (page == &s.optimized) return page;
        auto const promote = seen >= 4096u / (2u * sizeof(double) * std::max(cost.live, 1u));
        auto       work    = [hold = lifetime, promote] {
          auto& owner = *hold;
          (void) owner.build(promote);
          if (!promote && owner.active.load()) owner.requested.store(false, std::memory_order_release);
        };
        if (!page || promote) {
          if (s.options.mode != Jit::async || !s.options.jobs || !s.options.jobs->post_compute(work)) work();
        } else s.requested.store(false, std::memory_order_release);
        page = s.active.load(std::memory_order_acquire);
      }
    }
    return page;
  }

  auto build(bool optimize, Program const* source = nullptr) -> bool {
    bool const read_only = source != nullptr;
    Image      image;
    image.signing  = options.signing.get();
    image.wide     = options.target == Isa::avx2;
    image.baseline = !optimize;
    Bytes disk;
    if (read_only) {
      image.times = cache.times;
      disk        = cache.read_native(image.wide);
      if (disk.empty()) return false;
      if (!image.open(disk, cache.key, *source, loops, expr)) {
        ++rejected;
        return false;
      }
      if (image.baseline && options.mode == Jit::offline) return false;
      optimize = !image.baseline;
    }
    auto& dest = optimize ? optimized : base;
    if (!read_only) {
      for (auto const& loop: loops) image.compile(loop, optimize);
      for (auto const& e: expr) image.expression(e, optimize);
    }
    auto code = read_only ? image.existing : std::span<std::byte const>(image.text);
    {
      CacheTimer install(image.times, 5);
      if (!dest.install(image, code, expr, options)) return false;
    }
    if (read_only) ++loaded;
    else {
      ++compiled;
      if (options.builds) options.builds->fetch_add(1, std::memory_order_relaxed);
      // Short-lived scripts can finish before promotion. Persist the
      // baseline too, so a restart at the same heat needs no compilation.
      // Promotion replaces it atomically. Offline always writes Tier 2.
      if (!cache.directory.empty()) {
        auto encoded = image.serialize(cache.key, loops, expr);
        if (!encoded.empty()) cache.write_native(image.wide, encoded);
      }
    }
    active.store(&dest, std::memory_order_release);
    return true;
  }
};

void Native::prepare(Program const& p, Cache const& cache, Options const& options) {
  deferred_ = false;
  state_.reset();
  if (options.mode == Jit::off) return;
  state_        = std::make_shared<State>();
  auto& state   = *state_;
  state.options = options;
  state.cache   = cache;
  bool loaded   = false;
  if (!cache.directory.empty()) {
    loaded = state.build(true, &p);
    if (!loaded && options.target == Isa::avx2 && options.mode != Jit::offline) {
      state.options.target = Isa::sse2;
      loaded               = state.build(true, &p);
      if (!loaded) state.options.target = options.target;
    }
  }
  state.cache.times = nullptr;
  // A baseline page can be promoted. Only that path and genuine misses
  // need symbolic lowering. Tier two restores the entry maps directly.
  bool const ready  = loaded && state.active.load() == &state.optimized;
  if (!loaded && p.indexed && options.mode != Jit::offline) {
    deferred_ = true;
    return;
  }
  if (options.speculative && !ready) {
    state_.reset();
    return;
  }
  if (!ready) {
    CacheTimer lowering(cache.times, 10);
    state.loops = collect(p);
    state.expr  = expressions(p);
    if (options.bridge) regions(p, state.expr);
  }
  if (state.expr.empty() && state.loops.empty()) {
    state_.reset();
    return;
  }
  if (!state.expr.empty()) {
    CacheTimer sites(cache.times, 11);
    state.sites.resize(p.code.size());
    unsigned i = 0;
    for (auto const& e: state.expr) state.sites[e.pc] = ++i;
  }
  state.requested = ready;
  if (!loaded && options.mode == Jit::offline) {
    state.requested = true;
    (void) state.build(true);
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
  for (std::size_t i = 0; i < std::max(seen_.size(), forecast_.size()); ++i) {
    append(seen_, i);
    append(forecast_, i);
  }
  Cache{directory_, 0}.remember(merged);
}

void ReadAhead::missed() {
  std::lock_guard guard(mutex_);
  dirty_ = true;
}

void ReadAhead::prime(Cache const& cache, Options const& mode) {
  Program unused;
  Native  none;
  (void) take(cache, mode, unused, none, nullptr);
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
      source.max_bytes = budget;
      auto item        = std::make_shared<Item>();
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
  return {s.compiled.load(), s.loaded.load(), s.rejected.load(), static_cast<unsigned>(s.loops.size() + s.expr.size())};
}

auto Native::lookup(Site request) -> Trace const* {
  auto const [pc, trips] = request;
  if (!state_ || !trips) return nullptr;
  auto&      s     = *state_;
  auto const where = std::ranges::lower_bound(s.loops, pc, {}, &Loop::pc);
  if (where == s.loops.end() || where->pc != pc) return nullptr;
  auto* page = s.acquire(state_, {trips, where->trace.size});
  if (!page) return nullptr;
  return &page->entries[static_cast<std::size_t>(where - s.loops.begin())];
}

auto Native::evaluate(unsigned pc, Batch& batch, void const* constants) -> Output {
  if (!state_) return {};
  auto& s = *state_;
  if (pc >= s.sites.size() || !s.sites[pc]) return {};
  auto const  id = s.sites[pc] - 1;
  auto const& e  = s.expr[id];
  if (batch.local_count < e.locals || batch.global_count < e.globals) return {};
  if (e.capture && e.capture != batch.outer_level) {
    batch.missing_level = e.capture;
    return {};
  }
  if (e.capture && (batch.outer_count < e.extent || !batch.outer)) return {};
  auto const* page = s.acquire(state_, {1, e.result.produced});
  if (!page) return {};
  using Code                  = unsigned (*)(void const*, void const*, Batch*, void const*);
  auto const            entry = reinterpret_cast<Code>(page->address + page->offsets[id]);
  batch.constants             = constants;
  auto const value            = entry(batch.locals, batch.globals, &batch, constants);
  if (e.flow.start != ~0u) {
    if (value == e.flow.start) return {};
    return {0, 0, value};
  }
  return value ? e.result : Output{};
}

void Native::index(Program& p) const {
  p.indexed = true;
  if (!state_) return;
  for (auto const& site: state_->expr) p.heads.push_back(site.pc);
  for (auto const& loop: state_->loops) p.counters.push_back(loop.pc);
}

void Native::activate(Program& p, unsigned pc, bool loop) {
  if (!state_ || !deferred_) return;
  if (loop && !std::ranges::binary_search(p.counters, pc)) return;
  auto& state = *state_;
  deferred_   = false;
  for (auto i: p.heads) p.code[i].numeric &= expression_head - 1;
  state.loops = collect(p);
  state.expr  = expressions(p);
  if (state.options.bridge) regions(p, state.expr);
  if (!state.expr.empty()) {
    state.sites.resize(p.code.size());
    unsigned id = 0;
    for (auto const& e: state.expr) state.sites[e.pc] = ++id;
  }
  mark(p.code);
}

auto Native::mark(std::span<Instruction> code) const noexcept -> void {
  if (state_)
    for (auto const& e: state_->expr) code[e.pc].numeric |= expression_head;
}

void Native::execute(Trace const& trace, std::span<double, Trace::registers> cells, unsigned trips) const noexcept {
  if (!trips || !state_) return;
  auto const& s      = *state_;
  auto const* active = s.active.load(std::memory_order_acquire);
  if (!active) return;
  auto const belongs = [&](Page const& page) {
    auto const begin  = reinterpret_cast<std::uintptr_t>(page.entries.data());
    auto const offset = reinterpret_cast<std::uintptr_t>(&trace) - begin;
    return offset % sizeof(Trace) == 0 && offset / sizeof(Trace) < page.entries.size();
  };
  if (!belongs(*active)) {
    if (active != &s.optimized || !belongs(s.base)) return;
    active = &s.base;
  }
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
