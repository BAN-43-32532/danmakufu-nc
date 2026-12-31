module dnc.engine.script;
import std;
import dnc.engine.script.cache_build;
import dnc.engine.core.directory;
import dnc.engine.core.type;

namespace engine::script {
auto fingerprint(std::span<std::byte const> bytes, std::uint64_t seed) noexcept -> std::uint64_t {
  // MurmurHash64A (Austin Appleby, public domain). The Win64 cache
  // format is little endian. Byte spans allow unaligned packed fields.
  constexpr auto multiplier = 0xc6a4a7935bd1e995ULL;
  auto           h          = seed ^ (bytes.size() * multiplier);
  while (bytes.size() >= sizeof h) {
    std::uint64_t word;
    std::ranges::copy(bytes.first(sizeof word), std::as_writable_bytes(std::span(&word, 1)).begin());
    word *= multiplier;
    word ^= word >> 47u;
    h     = (h ^ (word * multiplier)) * multiplier;
    bytes = bytes.subspan(sizeof word);
  }
  if (!bytes.empty()) {
    std::uint64_t tail{};
    std::ranges::copy(bytes, std::as_writable_bytes(std::span(&tail, 1)).begin());
    h = (h ^ tail) * multiplier;
  }
  h = (h ^ (h >> 47u)) * multiplier;
  return h ^ (h >> 47u);
}

namespace {
constexpr std::uint64_t magic            = 0x3152495449524353ULL;
// Classic IR retains its original enum ordinals and wire version. Only
// the two new IR encodings require a newer reader. Native images are
// independently invalidated by DNC_NATIVE_BUILD when tag guards change.
constexpr std::uint64_t classic_revision = 25;
constexpr std::uint64_t revision         = 26;
// Only IR containing nested function owners or multiline offsets needs the extension.
constexpr std::uint64_t scope_revision   = 27;

// Only classic portable IR retains the audited baseline identity. Native
// code and extended wire formats still require the current build.
constexpr auto cache_build(std::wstring_view suffix, std::uint64_t version) noexcept -> std::uint64_t {
  if (suffix == L".src" || suffix == L".seq") return 0;
  if (suffix == L".ir" && version == classic_revision) return classic_ir_build;
  return DNC_NATIVE_BUILD;
}

auto supported(std::wstring_view suffix, std::uint64_t version) -> bool {
  return version == classic_revision || (suffix == L".ir" && (version == revision || version == scope_revision));
}

auto ir_revision(Program const& program) -> std::uint64_t {
  if (!program.literal_newlines.empty() || std::ranges::any_of(program.blocks, &Region::lexical_parent))
    return scope_revision;
  for (auto const& x: program.literals)
    if (x.kind == Kind::integer) return revision;
  for (auto const& r: program.blocks)
    if (r.return_kind == Kind::integer) return revision;
  for (auto const& op: program.code)
    if (op.command == Op::pc_continue || op.inferred == Kind::integer) return revision;
  return classic_revision;
}

struct Header {
  std::uint64_t signature, version, build, key, length, checksum;
};

struct LegacyHeader {
  std::uint64_t signature, version, key, length, checksum;
};
}  // namespace

struct Cache::CleanupHistory {
  std::mutex             gate;
  std::set<std::wstring> visited;

  auto clean_stale(std::wstring const& directory) -> void;
};

Cache::CleanupHistory Cache::cleanup_{};

auto Cache::CleanupHistory::clean_stale(std::wstring const& folder) -> void {
  if (folder.empty()) return;
  std::error_code ec;
  auto const      path = std::filesystem::path(io::native_path(folder));
  if (!std::filesystem::is_directory(path, ec) || ec) return;
  {
    std::scoped_lock lock(gate);
    if (!visited.insert(folder).second) return;
  }
  for (std::filesystem::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
    auto const status = it->symlink_status(ec);
    if (ec) {
      ec.clear();
      continue;
    }
    if (!std::filesystem::is_regular_file(status)) continue;
    auto const name = io::wide_path(it->path().filename().native());
    auto const dot  = name.rfind(L'.');
    if (dot == name.npos) continue;
    auto const suffix = std::wstring_view(name).substr(dot);
    if (suffix != L".src" && suffix != L".ir" && suffix != L".sse2" && suffix != L".avx2") continue;
    auto const stem = std::wstring_view(name).substr(0, dot);
    if (stem.empty() || stem.find_first_not_of(L"0123456789") != stem.npos) continue;
    auto file = io::File::reader(it->path().native());
    if (!file) continue;
    LegacyHeader old{};
    auto const   legacy = file->read_exact(0, std::as_writable_bytes(std::span(&old, 1))).has_value();
    Header       current{};
    auto const   modern = file->read_exact(0, std::as_writable_bytes(std::span(&current, 1))).has_value();
    if (!file->close()) continue;
    if (legacy && old.signature == magic && !supported(suffix, old.version)) {
      std::filesystem::remove(it->path(), ec);
      ec.clear();
      continue;
    }
    if (!modern || current.signature != magic || !supported(suffix, current.version)) continue;
    bool const expired = suffix != L".src" && current.build != cache_build(suffix, current.version);
    if (expired) {
      std::filesystem::remove(it->path(), ec);
      ec.clear();
    }
  }
}

namespace {
using Bytes = std::vector<std::byte>;

auto filename(Cache const& c, wchar_t const* suffix) -> std::wstring {
  return c.directory + L"/" + std::to_wstring(c.key) + suffix;
}

struct Writer {
  Bytes data;

  auto scalar(auto const& value) -> void {
    auto const bytes = std::as_bytes(std::span(&value, 1));
    data.insert(data.end(), bytes.begin(), bytes.end());
  }

  auto sequence(auto const& seq) -> void {
    scalar(static_cast<std::uint32_t>(seq.size()));
    auto const bytes = std::as_bytes(std::span(seq));
    data.insert(data.end(), bytes.begin(), bytes.end());
  }
};

struct Reader {
  std::span<std::byte const> rest;
  bool                       valid{true};

  auto scalar(auto& x) -> void {
    if (rest.size() < sizeof x) {
      valid = false;
      return;
    }
    std::ranges::copy(rest.first(sizeof x), std::as_writable_bytes(std::span(&x, 1)).begin());
    rest = rest.subspan(sizeof x);
  }

  auto sequence(auto& seq) -> void {
    std::uint32_t n{};
    scalar(n);
    if (n > rest.size() / sizeof(seq[0])) {
      valid = false;
      return;
    }
    seq.resize(n);
    auto const bytes = n * sizeof(seq[0]);
    std::ranges::copy(rest.first(bytes), std::as_writable_bytes(std::span(seq)).begin());
    rest = rest.subspan(bytes);
  }
};

auto decode(std::span<std::byte const> bytes, Program& p, bool scoped) -> bool {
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
    || !std::ranges::is_sorted(p.counters)
    || std::ranges::any_of(p.heads, invalid)
    || std::ranges::any_of(p.counters, invalid)
    || std::ranges::any_of(p.leaves, invalid)
  )
    return false;
  // Native appends regions after individual expression sites. Heads are marked by
  // direct indexing in that order. Only the loop counters are binary-searched.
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
    if (effects >> 22u) return false;
    r.effects     = Effects::decode(effects);
    r.escapes     = (static_cast<unsigned>(flags) & 1u) != 0;
    r.may_yield   = (static_cast<unsigned>(flags) & 2u) != 0;
    r.effect      = (static_cast<unsigned>(flags) & 4u) != 0;
    r.may_reenter = (static_cast<unsigned>(flags) & 16u) != 0;
    r.event       = (static_cast<unsigned>(flags) & 8u) != 0;
    d.sequence(r.name);
    if (scoped) d.scalar(r.lexical_parent);
    if (r.lexical_parent && ((r.kind != Routine::function && r.kind != Routine::sub && r.kind != Routine::task) || r.lexical_parent >= static_cast<std::size_t>(&r - p.blocks.data())
                             || r.level <= 1 || p.blocks[r.lexical_parent].level != r.level - 1))
      return false;
    if (
      !d.valid
      || r.begin != pc
      || r.length > p.code.size() - pc
      || r.kind > Routine::binding
      || r.return_kind > Kind::integer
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
    if (x.kind == Kind::integer) d.scalar(x.integer);
    else d.scalar(x.number);
    d.sequence(x.text);
    if (x.form == Form::integer_array) d.sequence(x.integers);
    else d.sequence(x.numbers);
    if (
      !d.valid
      || x.kind == Kind::empty
      || x.kind > Kind::integer
      || x.form > Form::integer_array
      || (x.kind == Kind::array) != (x.form != Form::scalar)
      || (x.form != Form::string && !x.text.empty())
      || (x.form == Form::integer_array) != !x.integers.empty()
      || (x.form >= Form::real_array && x.form <= Form::char_array) != !x.numbers.empty()
    )
      return false;
    auto valid_char = [](double n) { return n >= 0 && n <= 0x10ffff && n == std::trunc(n); };
    if (x.kind == Kind::character && !valid_char(x.number)) return false;
    if (x.form == Form::char_array && !std::ranges::all_of(x.numbers, valid_char)) return false;
    if (x.form == Form::bool_array && !std::ranges::all_of(x.numbers, [](double n) { return n == 0 || n == 1; }))
      return false;
  }
  if (scoped) {
    d.sequence(p.literal_newlines);
    int previous = 1;
    for (auto line: p.literal_newlines) {
      if (line <= previous) return false;
      previous = line;
    }
  }
  std::size_t tables{}, arms{}, dense{};
  for (auto const& r: p.blocks) {
    unsigned locals = r.kind == Routine::function ? 1 : 0;
    for (auto const& op: std::span(p.code).subspan(r.begin, r.length)) {
      if (
        op.command > Op::pc_continue
        || op.primitive > Primitive::array_append
        || op.inferred > Kind::integer
        || op.numeric > 1
      )
        return false;
      switch (op.command) {
      case Op::pc_call:
      case Op::pc_call_and_push_result:
        if (op.operand >= p.blocks.size() || op.arg > p.code.size()) return false;
        if (
          auto const& target = p.blocks[op.operand];
          target.kind != Routine::binding
          && target.kind != Routine::builtin
          && (target.arguments != op.arg || (op.command == Op::pc_call_and_push_result && target.kind != Routine::function))
        )
          return false;
        break;
      case Op::pc_assign         :
      case Op::pc_push_variable  :
      case Op::pc_assign_writable:
      case Op::pc_push_variable_writable:
        if (op.operand > r.level || op.arg >= 65535u) return false;
        if (op.operand == r.level) locals = std::ranges::max(locals, std::ranges::min(op.arg, 65534u) + 1);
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
        if (!slots.empty() && static_cast<std::size_t>(std::ranges::count(slots, ~0u)) + slice.size() != slots.size())
          return false;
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
  std::uint64_t              version{};
  ByteStorage<std::byte>     storage;
  std::span<std::byte const> payload;
};

auto read_file(Cache const& cache, auto& cleanup, wchar_t const* suffix, Input& input) -> bool {
  if (cache.directory.empty()) return false;
  cleanup.clean_stale(cache.directory);
  CacheTimer io(cache.times, 0);
  auto const path = io::native_path(filename(cache, suffix));
  auto       file = io::File::reader(path);
  if (!file) return false;
  auto const size = file->size();
  if (!size || *size < sizeof(Header)) return false;
  Header         h{};
  // Bound the optional cache by the 32-bit source reader and actual file size.
  constexpr auto max_i32 = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
  auto           ok      = file->read_exact(0, std::as_writable_bytes(std::span(&h, 1)))
                        && h.signature == magic
                        && supported(suffix, h.version)
                        && h.build == cache_build(suffix, h.version)
                        && h.key == cache.key
                        && h.length <= std::ranges::min(max_i32, cache.max_bytes)
                        && h.length + sizeof h == *size;
  if (ok) {
    input.version = h.version;
    input.storage = ByteStorage<std::byte>{static_cast<std::size_t>(h.length)};
    ok            = file->read_exact(sizeof h, {input.storage.get(), static_cast<std::size_t>(h.length)}).has_value();
    if (ok) input.payload = {input.storage.get(), static_cast<std::size_t>(h.length)};
  }
  if (!file->close()) return false;
  if (!ok) return false;
  if (io.output) {
    *io.output += std::chrono::duration<double, std::milli>(CacheTimer::Clock::now() - io.start).count();
    io.output   = nullptr;
  }
  CacheTimer hashing(cache.times, 1);
  return fingerprint(input.payload) == h.checksum;
}

auto write_file(
  Cache const&               cache,
  wchar_t const*             suffix,
  std::span<std::byte const> bytes,
  std::uint64_t              version = classic_revision
) -> void {
  constexpr auto max_i32 = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
  if (bytes.size() > max_i32) return;
  if (!io::directories(io::native_path(cache.directory))) return;
  Header const h{magic, version, cache_build(suffix, version), cache.key, bytes.size(), fingerprint(bytes)};
  if (!io::atomic_write(io::native_path(filename(cache, suffix)), bytes, false, std::as_bytes(std::span(&h, 1))))
    return;
}
}  // namespace

auto Cache::read(Expansion& expansion) const -> bool {
  Input bytes;
  if (!read_file(*this, cleanup_, L".src", bytes)) return false;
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

auto Cache::write(Expansion const& expansion) const -> void {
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
  if (!read_file(*this, cleanup_, L".ir", bytes)) return false;
  CacheTimer decoding(times, 3);
  Program    copy;
  if (!decode(bytes.payload, copy, bytes.version == scope_revision) || bytes.version != ir_revision(copy)) return false;
  program = std::move(copy);
  return true;
}

auto Cache::write(Program const& p) const -> void {
  if (directory.empty()) return;
  Writer     e;
  auto const version = ir_revision(p);
  e.scalar(p.inferred);
  e.scalar(p.expressions);
  e.scalar(p.folded);
  e.scalar(p.invariants);
  e.sequence(p.code);
  for (auto pc: p.heads) {
    if (pc >= p.code.size()) return;
    auto const offset =
      e.data.size() - (p.code.size() - pc) * sizeof(Instruction) + std::meta::offset_of(^^Instruction::numeric).bytes;
    e.data[offset] &= static_cast<std::byte>(expression_head - 1);
  }
  for (auto pc: p.leaves) {
    if (pc >= p.code.size()) return;
    auto const offset =
      e.data.size() - (p.code.size() - pc) * sizeof(Instruction) + std::meta::offset_of(^^Instruction::numeric).bytes;
    e.data[offset] = std::byte{};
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
    if (version == scope_revision) e.scalar(r.lexical_parent);
  }
  e.scalar(static_cast<std::uint32_t>(p.literals.size()));
  for (auto const& x: p.literals) {
    e.scalar(x.kind);
    e.scalar(x.form);
    if (x.kind == Kind::integer) e.scalar(x.integer);
    else e.scalar(x.number);
    e.sequence(x.text);
    if (x.form == Literal::Form::integer_array) e.sequence(x.integers);
    else e.sequence(x.numbers);
  }
  if (version == scope_revision) e.sequence(p.literal_newlines);
  write_file(*this, L".ir", e.data, version);
}

auto Cache::forecast() const -> std::vector<std::uint64_t> {
  Input data;
  if (!read_file(*this, cleanup_, L".seq", data) || data.payload.size() % sizeof(std::uint64_t)) return {};
  std::vector<std::uint64_t> keys(data.payload.size() / sizeof(std::uint64_t));
  std::ranges::copy(data.payload, std::as_writable_bytes(std::span(keys)).begin());
  return keys;
}

auto Cache::remember(std::span<std::uint64_t const> keys) const -> void {
  write_file(*this, L".seq", std::as_bytes(keys));
}

auto Cache::read_native(bool wide) const -> std::vector<std::byte> {
  Input bytes;
  if (directory.empty() || !read_file(*this, cleanup_, wide ? L".avx2" : L".sse2", bytes)) return {};
  return {bytes.payload.begin(), bytes.payload.end()};
}

auto Cache::write_native(bool wide, std::span<std::byte const> data) const -> void {
  if (!directory.empty()) write_file(*this, wide ? L".avx2" : L".sse2", data);
}
}  // namespace engine::script
