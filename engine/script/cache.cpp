module;
#include <cstddef>
#include <cstdint>
#include <cstdlib>
module dnc.engine.script;
import std;

namespace engine::script {
auto fingerprint(std::span<std::byte const> bytes, std::uint64_t seed) noexcept -> std::uint64_t {
  // MurmurHash64A (Austin Appleby, public domain). The Win64 cache
  // format is little endian. memcpy accepts unaligned packed fields.
  constexpr auto multiplier = 0xc6a4a7935bd1e995ULL;
  auto           h          = seed ^ (bytes.size() * multiplier);
  while (bytes.size() >= sizeof h) {
    std::uint64_t word;
    std::memcpy(&word, bytes.data(), sizeof word);
    word *= multiplier;
    word ^= word >> 47u;
    h     = (h ^ (word * multiplier)) * multiplier;
    bytes = bytes.subspan(sizeof word);
  }
  if (!bytes.empty()) {
    std::uint64_t tail{};
    std::memcpy(&tail, bytes.data(), bytes.size());
    h = (h ^ tail) * multiplier;
  }
  h = (h ^ (h >> 47u)) * multiplier;
  return h ^ (h >> 47u);
}

namespace {
constexpr std::uint64_t magic    = 0x3152495449524353ULL;
constexpr std::uint64_t revision = 23;

struct Header {
  std::uint64_t signature, version, key, length, checksum;
};

using Bytes = std::vector<std::byte>;

auto filename(Cache const& c, wchar_t const* suffix) -> std::wstring {
  return c.directory + L"/" + std::to_wstring(c.key) + suffix;
}

struct Writer {
  Bytes data;

  void scalar(auto const& value) {
    auto const bytes = std::as_bytes(std::span(&value, 1));
    data.insert(data.end(), bytes.begin(), bytes.end());
  }

  void sequence(auto const& seq) {
    scalar(static_cast<std::uint32_t>(seq.size()));
    auto const bytes = std::as_bytes(std::span(seq));
    data.insert(data.end(), bytes.begin(), bytes.end());
  }
};

struct Reader {
  std::span<std::byte const> rest;
  bool                       valid{true};

  void scalar(auto& x) {
    if (rest.size() < sizeof x) {
      valid = false;
      return;
    }
    std::memcpy(&x, rest.data(), sizeof x);
    rest = rest.subspan(sizeof x);
  }

  void sequence(auto& seq) {
    std::uint32_t n{};
    scalar(n);
    if (n > rest.size() / sizeof(seq[0])) {
      valid = false;
      return;
    }
    seq.resize(n);
    auto const bytes = n * sizeof(seq[0]);
    if (bytes) std::memcpy(seq.data(), rest.data(), bytes);
    rest = rest.subspan(bytes);
  }
};

auto decode(std::span<std::byte const> bytes, Program& p) -> bool {
  Reader d{bytes};
  d.scalar(p.inferred);
  d.scalar(p.expressions);
  d.scalar(p.folded);
  d.scalar(p.invariants);
  d.sequence(p.code);
  d.sequence(p.leaves);
  d.sequence(p.heads);
  d.sequence(p.counters);
  d.sequence(p.switches);
  d.sequence(p.switch_dense);
  std::uint32_t arm_count{};
  d.scalar(arm_count);
  if (!d.valid || arm_count > d.rest.size() / 12) return false;
  p.switch_arms.resize(arm_count);
  for (auto& arm: p.switch_arms) {
    d.scalar(arm.key);
    d.scalar(arm.target);
  }
  std::uint8_t indexed{};
  d.scalar(indexed);
  p.indexed    = indexed != 0;
  auto invalid = [&](unsigned pc) { return pc >= p.code.size(); };
  if (
    !d.valid
    || indexed > 1
    || std::ranges::any_of(p.heads, invalid)
    || std::ranges::any_of(p.counters, invalid)
    || std::ranges::any_of(p.leaves, invalid)
  )
    return false;
  for (auto pc: p.heads)
    if (
      p.code[pc].command != Op::pc_push_variable
      && p.code[pc].command != Op::pc_push_variable_writable
      && p.code[pc].command != Op::pc_push_value
    )
      return false;
  for (auto pc: p.leaves)
    if (p.code[pc].command != Op::pc_call && p.code[pc].command != Op::pc_call_and_push_result) return false;
  std::uint32_t count{};
  d.scalar(count);
  if (!d.valid || !count || count > d.rest.size() / 26) return false;
  p.blocks.resize(count);
  std::size_t pc{};
  for (auto& r: p.blocks) {
    d.scalar(r.begin);
    d.scalar(r.length);
    d.scalar(r.level);
    d.scalar(r.arguments);
    d.scalar(r.local_slots);
    d.scalar(r.kind);
    d.scalar(r.return_kind);
    d.scalar(r.primitive);
    std::uint8_t flags{};
    d.scalar(flags);
    std::uint32_t effects{};
    d.scalar(effects);
    if (effects >> 21) return false;
    r.effects     = Effects::decode(effects);
    r.escapes     = (static_cast<unsigned>(flags) & 1u) != 0;
    r.may_yield   = (static_cast<unsigned>(flags) & 2u) != 0;
    r.effect      = (static_cast<unsigned>(flags) & 4u) != 0;
    r.may_reenter = (static_cast<unsigned>(flags) & 16u) != 0;
    r.event       = (static_cast<unsigned>(flags) & 8u) != 0;
    d.sequence(r.name);
    if (
      !d.valid
      || r.begin != pc
      || r.length > p.code.size() - pc
      || r.kind > Routine::binding
      || r.return_kind > Kind::empty
      || r.primitive > Primitive::array_append
    )
      return false;
    pc += r.length;
  }
  if (pc != p.code.size()) return false;
  d.scalar(count);
  if (!d.valid || count > d.rest.size() / 18) return false;
  p.literals.resize(count);
  for (auto& x: p.literals) {
    using Form = Literal::Form;
    d.scalar(x.kind);
    d.scalar(x.form);
    d.scalar(x.number);
    d.sequence(x.text);
    d.sequence(x.numbers);
    if (
      !d.valid
      || x.kind >= Kind::empty
      || x.form > Form::char_array
      || (x.kind == Kind::array) != (x.form != Form::scalar)
      || (x.form != Form::string && !x.text.empty())
      || (x.form <= Form::string) != x.numbers.empty()
    )
      return false;
    auto valid_char = [](double n) { return n >= 0 && n <= 0x10ffff && n == std::trunc(n); };
    if (x.kind == Kind::character && !valid_char(x.number)) return false;
    if (x.form == Form::char_array && !std::ranges::all_of(x.numbers, valid_char)) return false;
    if (x.form == Form::bool_array && !std::ranges::all_of(x.numbers, [](double n) { return n == 0 || n == 1; }))
      return false;
  }
  std::size_t tables{}, arms{}, dense{};
  for (auto const& r: p.blocks) {
    unsigned locals = r.kind == Routine::function ? 1 : 0;
    for (auto const& op: std::span(p.code).subspan(r.begin, r.length)) {
      if (
        op.command > Op::pc_skip
        || op.primitive > Primitive::array_append
        || op.inferred > Kind::empty
        || op.numeric > 1
      )
        return false;
      switch (op.command) {
      case Op::pc_call:
      case Op::pc_call_and_push_result:
        if (op.operand >= p.blocks.size()) return false;
        break;
      case Op::pc_assign       :
      case Op::pc_push_variable:
      case Op::pc_push_variable_writable:
        if (op.operand == r.level) locals = std::max(locals, std::min(op.arg, 65534u) + 1);
        break;
      case Op::pc_dup: {
        if (!op.arg) break;
        ++tables;
        if (op.arg > p.switches.size() || op.arg != tables) return false;
        auto const& sw = p.switches[op.arg - 1];
        if (
          sw.site_pc != static_cast<std::size_t>(&op - p.code.data())
          || sw.default_pc >= r.length
          || !sw.arms_count
          || sw.arms_begin != arms
          || sw.arms_count > p.switch_arms.size() - arms
          || sw.dense_count > 256
          || sw.dense_count > p.switch_dense.size() - dense
          || sw.dense_begin != (sw.dense_count ? dense : 0)
        )
          return false;
        auto const slice    = std::span(p.switch_arms).subspan(arms, sw.arms_count);
        auto const slots    = std::span(p.switch_dense).subspan(dense, sw.dense_count);
        double     previous = -std::numeric_limits<double>::infinity();
        for (auto [key, target]: slice) {
          if (
            !std::isfinite(key)
            || key <= previous
            || target >= r.length
            || p.code[r.begin + target].command != Op::pc_pop
          )
            return false;
          previous = key;
          if (!slots.empty()) {
            auto const offset = key - sw.dense_base;
            if (
              key != std::trunc(key)
              || key > static_cast<double>(std::numeric_limits<std::int32_t>::max())
              || offset < 0
              || offset >= sw.dense_count
              || slots[static_cast<unsigned>(offset)] != target
            )
              return false;
          }
        }
        if (!slots.empty() && std::ranges::count(slots, ~0u) + slice.size() != slots.size()) return false;
        arms  += sw.arms_count;
        dense += sw.dense_count;
        break;
      }
      case Op::pc_push_value:
        if (op.operand >= p.literals.size()) return false;
        break;
      case Op::pc_case_if    :
      case Op::pc_case_if_not:
      case Op::pc_case_next  :
      case Op::pc_loop_back  :
      case Op::pc_loop_count :
      case Op::pc_loop_if    :
      case Op::pc_loop_ascent:
      case Op::pc_yield      :
      case Op::pc_loop_descent:
        if (op.operand > r.length) return false;
        break;
      default: break;
      }
    }
    if (locals != r.local_slots) return false;
  }
  return d.valid
      && d.rest.empty()
      && tables == p.switches.size()
      && arms == p.switch_arms.size()
      && dense == p.switch_dense.size();
}

struct Input {
  std::unique_ptr<std::byte[]> storage;
  std::span<std::byte const>   payload;
};

auto read_file(Cache const& cache, wchar_t const* suffix, Input& input) -> bool {
  if (cache.directory.empty()) return false;
  CacheTimer                  io(cache.times, 0);
  std::filesystem::path const path(filename(cache, suffix));
  std::error_code             ec;
  auto const                  size = std::filesystem::file_size(path, ec);
  if (ec || size < sizeof(Header)) return false;
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  Header         h{};
  // Bound the optional cache by the 32-bit source reader and actual file size.
  constexpr auto max_i32 = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
  bool           ok      = static_cast<bool>(file.read(reinterpret_cast<char*>(&h), sizeof h))
                        && h.signature == magic
                        && h.version == revision
                        && h.key == cache.key
                        && h.length <= std::min(max_i32, cache.max_bytes)
                        && h.length + sizeof h == size;
  if (ok) {
    input.storage = std::make_unique_for_overwrite<std::byte[]>(h.length);
    ok            = h.length == 0
                 || static_cast<bool>(
                      file.read(reinterpret_cast<char*>(input.storage.get()), static_cast<std::streamsize>(h.length))
      );
    if (ok) input.payload = {input.storage.get(), h.length};
  }
  file.close();
  if (!ok) return false;
  if (io.output) {
    *io.output += std::chrono::duration<double, std::milli>(CacheTimer::Clock::now() - io.start).count();
    io.output   = nullptr;
  }
  CacheTimer hashing(cache.times, 1);
  return fingerprint(input.payload) == h.checksum;
}

void write_file(Cache const& cache, wchar_t const* suffix, std::span<std::byte const> bytes) {
  constexpr auto max_i32 = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
  if (bytes.size() > max_i32) return;
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(cache.directory), ec);
  if (ec) return;
  std::filesystem::path const       path(filename(cache, suffix));
  static std::atomic<std::uint64_t> sequence{};
  auto const                        tid = std::hash<std::thread::id>{}(std::this_thread::get_id());
  auto const                        seq = sequence.fetch_add(1, std::memory_order_relaxed);
  std::filesystem::path const temp(path.native() + L"." + std::to_wstring(tid) + L"." + std::to_wstring(seq) + L".tmp");
  Header const                h{magic, revision, cache.key, bytes.size(), fingerprint(bytes)};
  bool                        ok{};
  {
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    ok = static_cast<bool>(file.write(reinterpret_cast<char const*>(&h), sizeof h))
      && (bytes.empty()
          || static_cast<bool>(
            file.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))
          ))
      && static_cast<bool>(file.flush());
  }
  if (!ok) {
    std::filesystem::remove(temp, ec);
    return;
  }
  std::filesystem::rename(temp, path, ec);
  if (ec) std::filesystem::remove(temp, ec);
}
}  // namespace

auto Cache::read(Expansion& expansion) const -> bool {
  Input bytes;
  if (!read_file(*this, L".src", bytes)) return false;
  CacheTimer decoding(times, 3);
  Reader     d{bytes.payload};
  Expansion  copy;
  d.scalar(copy.digest);
  std::uint32_t count{};
  d.scalar(count);
  // Each record holds three 32-bit fields and a length-prefixed path.
  if (!d.valid || count > d.rest.size() / 16) return false;
  copy.inputs.resize(count);
  for (auto& item: copy.inputs) {
    d.scalar(item.line);
    d.scalar(item.count);
    d.scalar(item.size);
    d.sequence(item.path);
    if (!d.valid || item.path.empty() || item.path.contains(L'\0') || !item.line || !item.count) return false;
  }
  d.sequence(copy.source);
  if (!d.valid || !d.rest.empty() || (!manifest && copy.source.size() < 2) || copy.source.size() % 2) return false;
  expansion = std::move(copy);
  return true;
}

void Cache::write(Expansion const& expansion) const {
  if (directory.empty()) return;
  Writer e;
  e.scalar(expansion.digest);
  e.scalar(static_cast<std::uint32_t>(expansion.inputs.size()));
  for (auto const& item: expansion.inputs) {
    e.scalar(item.line);
    e.scalar(item.count);
    e.scalar(item.size);
    e.sequence(item.path);
  }
  e.sequence(expansion.source);
  write_file(*this, L".src", e.data);
}

auto Cache::read(Program& program) const -> bool {
  Input bytes;
  if (!read_file(*this, L".ir", bytes)) return false;
  CacheTimer decoding(times, 3);
  Program    copy;
  if (!decode(bytes.payload, copy)) return false;
  program = std::move(copy);
  return true;
}

void Cache::write(Program const& p) const {
  if (directory.empty()) return;
  Writer e;
  e.scalar(p.inferred);
  e.scalar(p.expressions);
  e.scalar(p.folded);
  e.scalar(p.invariants);
  e.sequence(p.code);
  for (auto pc: p.leaves) {
    auto const offset = e.data.size() - (p.code.size() - pc) * sizeof(Instruction) + offsetof(Instruction, numeric);
    e.data[offset]    = std::byte{};
  }
  e.sequence(p.leaves);
  e.sequence(p.heads);
  e.sequence(p.counters);
  e.sequence(p.switches);
  e.sequence(p.switch_dense);
  e.scalar(static_cast<std::uint32_t>(p.switch_arms.size()));
  for (auto const& arm: p.switch_arms) {
    e.scalar(arm.key);
    e.scalar(arm.target);
  }
  e.scalar(static_cast<std::uint8_t>(p.indexed));
  e.scalar(static_cast<std::uint32_t>(p.blocks.size()));
  for (auto const& r: p.blocks) {
    e.scalar(r.begin);
    e.scalar(r.length);
    e.scalar(r.level);
    e.scalar(r.arguments);
    e.scalar(r.local_slots);
    e.scalar(r.kind);
    e.scalar(r.return_kind);
    e.scalar(r.primitive);
    e.scalar(static_cast<std::uint8_t>(r.escapes + 2 * r.may_yield + 4 * r.effect + 8 * r.event + 16 * r.may_reenter));
    e.scalar(r.effects.bits());
    e.sequence(r.name);
  }
  e.scalar(static_cast<std::uint32_t>(p.literals.size()));
  for (auto const& x: p.literals) {
    e.scalar(x.kind);
    e.scalar(x.form);
    e.scalar(x.number);
    e.sequence(x.text);
    e.sequence(x.numbers);
  }
  write_file(*this, L".ir", e.data);
}

auto Cache::forecast() const -> std::vector<std::uint64_t> {
  Input data;
  if (!read_file(*this, L".seq", data) || data.payload.size() % sizeof(std::uint64_t)) return {};
  std::vector<std::uint64_t> keys(data.payload.size() / sizeof(std::uint64_t));
  if (!keys.empty()) std::memcpy(keys.data(), data.payload.data(), data.payload.size());
  return keys;
}

void Cache::remember(std::span<std::uint64_t const> keys) const { write_file(*this, L".seq", std::as_bytes(keys)); }

auto Cache::read_native(bool wide) const -> std::vector<std::byte> {
  Input bytes;
  if (directory.empty() || !read_file(*this, wide ? L".avx2" : L".sse2", bytes)) return {};
  return {bytes.payload.begin(), bytes.payload.end()};
}

void Cache::write_native(bool wide, std::span<std::byte const> data) const {
  if (!directory.empty()) write_file(*this, wide ? L".avx2" : L".sse2", data);
}
}  // namespace engine::script
