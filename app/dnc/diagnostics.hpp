#pragma once
#include <windows.h>
import std;
import dnc.engine.core.types;
import dnc.engine.script.vm;
import dnc.engine.stg.game;

namespace telemetry {
inline std::wstring environment(wchar_t const* key) {
  auto n = GetEnvironmentVariableW(key, nullptr, 0);
  if (!n) return {};
  std::wstring value(n, L'\0');
  auto         size = GetEnvironmentVariableW(key, value.data(), n);
  if (!size || size >= n) return {};
  value.resize(size);
  return value;
}

inline bool enabled(wchar_t const* key) { return !environment(key).empty(); }

struct Order {
  static_assert(
    sizeof(double) == 8 && std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits == 53
  );

  enum Kind {
    boot,
    frame,
    scene,
    stage,
    pause,
    input,
    replay,
    random,
    task,
    event,
    work,
    position,
    erase,
    hit,
    draw,
    submit,
    sound,
    tick,
    quit,
    count
  };

  static inline thread_local Order*   current{};
  // Avoid the MinGW TLS helper on every disabled mark, also on loader threads.
  static inline std::atomic<unsigned> observers{};

  static Order* active() noexcept {
    if (observers.load(std::memory_order_relaxed)) [[unlikely]]
      return current;
    return nullptr;
  }

  std::wstring            path, ids;
  std::string             rows, detail;
  std::optional<unsigned> seed;
  bool                    scalar{};
  std::uint64_t           identity{14695981039346656037ULL};

  void observe(std::uint64_t tag, std::uint64_t a, std::uint64_t b) {
    for (auto v: {tag, a, b}) identity = (identity ^ v) * 1099511628211ULL;
  }

  void body(unsigned id, unsigned generation, double x, double y) {
    observe(work, id, generation);
    observe(position, std::bit_cast<std::uint64_t>(x), std::bit_cast<std::uint64_t>(y));
  }

  std::array<std::uint64_t, count> counts{};
  std::uint64_t                    sequence{}, hash{};

  static void mark(Kind kind, std::uint64_t a = 0, std::uint64_t b = 0) noexcept {
    if (observers.load(std::memory_order_relaxed)) [[unlikely]]
      record(kind, a, b);
  }

  [[gnu::cold, gnu::noinline]] static void record(Kind kind, std::uint64_t a, std::uint64_t b) noexcept {
    if (auto* self = current) {
      ++self->counts[kind];
      for (auto value: {static_cast<std::uint64_t>(kind), a, b}) self->hash = (self->hash ^ value) * 1099511628211ULL;
    }
  }

  static void xy(double x, double y) noexcept {
    mark(position, std::bit_cast<std::uint64_t>(x), std::bit_cast<std::uint64_t>(y));
  }

  void flush() {
    if (path.empty()) return;
    if (!ids.empty()) {
      std::format_to(std::back_inserter(detail), "{} {:016x}\n", sequence, identity);
      identity = 14695981039346656037ULL;
    }
    std::format_to(std::back_inserter(rows), "{} {:016x}", sequence++, hash);
    for (auto& n: counts) {
      std::format_to(std::back_inserter(rows), " {}", n);
      n = 0;
    }
    rows += '\n';
    hash  = 14695981039346656037ULL;
  }

  static unsigned clock_seed(unsigned clock) noexcept {
    if (auto* o = active()) return o->seed.value_or(clock);
    return clock;
  }

  Order() {
    path = environment(L"DNH_ORDER_TRACE");
    if (path.empty()) return;
    ids        = environment(L"DNH_ORDER_IDENTITIES");
    auto value = environment(L"DNH_ORDER_SEED");
    if (!value.empty()) {
      std::string digits(value.size(), '0');
      std::ranges::transform(value, digits.begin(), [](wchar_t c) {
        return c >= L'0' && c <= L'9' ? static_cast<char>(c) : '0';
      });
      unsigned n{};
      if (std::from_chars(digits.data(), digits.data() + digits.size(), n).ec == std::errc{}) seed = n;
    }
    scalar  = enabled(L"DNH_ORDER_FALLBACK");
    rows    = "row order boot frame scene stage pause input replay rng task event work xy erase hit draw submit sound "
              "tick quit\n";
    current = this;
    observers.fetch_add(1, std::memory_order_relaxed);
    mark(boot);
  }

  Order(Order const&)            = delete;
  Order(Order&&)                 = delete;
  Order& operator=(Order const&) = delete;
  Order& operator=(Order&&)      = delete;

  ~Order() {
    if (path.empty()) return;
    mark(quit);
    flush();
    observers.fetch_sub(1, std::memory_order_relaxed);
    current = nullptr;
    if (
      !engine::io::atomic_write(path, std::as_bytes(std::span(rows)))
      || (!ids.empty() && !engine::io::atomic_write(ids, std::as_bytes(std::span(detail))))
    )
      engine::io::diagnostic("Cannot save order trace\n");
  }
};

// Main-thread inclusive scopes with nested time charged only to the innermost phase.
struct Profile {
  enum Phase {
    other,
    vm_bytecode,
    binding_startup,
    binding_frame,
    preprocess,
    compile,
    cache,
    objects,
    collisions,
    rendering,
    count
  };

  using Clock                            = std::chrono::steady_clock;
  // Raw QPC ticks avoid re-querying the frequency and converting to ns on
  // every binding transition. A comparison run can use the old clock.
  bool                            legacy = enabled(L"DNH_PROFILE_STEADY");
  std::int64_t                    last{};
  std::array<std::int64_t, count> ticks{};
  double                          tick_ms{};
  std::int64_t                    slot_ticks{}, wait_ticks{}, drain_ticks{};
  Phase                           active = other;

  std::int64_t sample() const {
    if (legacy) return Clock::now().time_since_epoch().count();
    LARGE_INTEGER q{};
    QueryPerformanceCounter(&q);
    return q.QuadPart;
  }

  std::array<std::uint64_t, 256> slowTypes{};
  std::uint64_t moved{}, deferred{}, passive{}, motionFallback{}, parallel{}, candidates{}, batches{}, sorted{};
  static inline thread_local Profile* current{};
  static inline std::atomic<unsigned> observers{};

  static Profile* get() noexcept {
    if (observers.load(std::memory_order_relaxed)) [[unlikely]]
      return current;
    return nullptr;
  }

  unsigned              startup_depth{}, native_hits{}, native_turns{}, native_loaded{}, native_traces{};
  std::atomic<unsigned> native_compiled{};
  std::uint64_t         typed{}, expressions{}, folded{}, cache_hits{}, programs{};
  bool                  detail = enabled(L"DNH_PROFILE_BINDINGS");

  struct Stat {
    double             ms{};
    unsigned long long calls{};
  };

  std::map<std::string, Stat>     bindings[2];
  static inline std::atomic<bool> detail_enabled{};
  std::array<double, 16>          cache_times{}, workers{};

  enum Component { device, shader, audio, submit, readback, write_bmp, component_count };

  double       parts[component_count]{};
  Component    part = component_count;
  std::int64_t part_started{};

  struct BindingSample {
    Phase        phase;
    std::int64_t elapsed{};
  };

  std::vector<BindingSample> nesting;

  void charge(std::string const& name) {
    enter(active);
    auto const row = nesting.back();
    nesting.pop_back();
    auto& item = bindings[row.phase == binding_frame][name];
    item.ms   += static_cast<double>(row.elapsed) * tick_ms;
    ++item.calls;
  }

  void begin_binding() {
    auto phase = startup_depth ? binding_startup : binding_frame;
    enter(phase);
    if (detail) nesting.push_back({phase, 0});
  }

  void switch_part(Component next) {
    auto now = sample();
    if (part != component_count) parts[part] += static_cast<double>(now - part_started) * tick_ms;
    part_started = now;
    part         = next;
  }

  void report_detail() const {
    for (int group: {0, 1}) {
      auto const&                         rows = bindings[group];
      unsigned long long                  n    = 0;
      double                              all  = 0;
      std::vector<decltype(rows.begin())> order;
      for (auto it = rows.begin(); it != rows.end(); ++it) {
        n   += it->second.calls;
        all += it->second.ms;
        order.push_back(it);
      }
      std::ranges::sort(order, [](auto a, auto b) { return a->second.ms > b->second.ms; });
      unsigned rank = 0;
      for (auto it: order) {
        auto const& [name, x] = *it;
        engine::io::diagnostic(
          std::format(
            "binding_{} rank={} ms={:.5f} calls={} time_pct={:.3f} calls_pct={:.3f} {}\n",
            group ? "runtime" : "startup",
            ++rank,
            x.ms,
            x.calls,
            all ? 100 * x.ms / all : 0.,
            n ? 100. * static_cast<double>(x.calls) / static_cast<double>(n) : 0.,
            name.c_str()
          )
        );
      }
    }
    engine::io::diagnostic(
      std::format(
        "cache_workers hits={:.0f} file={:.4f} hash={:.4f} auth={:.4f} decode={:.4f} native={:.4f} install={:.4f} "
        "unwind={:.4f} sites={:.4f}\n",
        workers[15],
        workers[0],
        workers[1],
        workers[2],
        workers[3],
        workers[4],
        workers[5] - workers[6],
        workers[6],
        workers[11]
      )
    );
    auto const& t        = cache_times;
    double      total    = static_cast<double>(ticks[cache]) * tick_ms;
    double      consumed = 0;
    for (auto n: t) consumed += n;
    // install encloses RtlAddFunctionTable. The outer QPC charge covers
    // open misses, dispatch and temporary storage destruction as well.
    engine::io::diagnostic(
      std::format(
        "cache_detail file={:.4f} hash={:.4f} auth={:.4f} decode={:.4f} native={:.4f} install={:.4f} unwind={:.4f} "
        "includes={:.4f} link={:.4f} annotate={:.4f} lower={:.4f} sites={:.4f} registry={:.4f} lines={:.4f} "
        "store={:.4f} lookup={:.4f} scope={:.4f}\n",
        t[0],
        t[1],
        t[2],
        t[3],
        t[4],
        t[5] - t[6],
        t[6],
        t[7],
        t[8],
        t[9],
        t[10],
        t[11],
        t[12],
        t[13],
        t[14],
        t[15],
        total - consumed + t[6]
      )
    );
    engine::io::diagnostic(
      std::format(
        "component device={:.4f} shader={:.4f} audio={:.4f} submit={:.4f} readback={:.4f} bmp={:.4f}\n",
        parts[device],
        parts[shader],
        parts[audio],
        parts[submit],
        parts[readback],
        parts[write_bmp]
      )
    );
  }

  void enter(Phase phase) {
    auto now       = sample();
    ticks[active] += now - last;
    if (detail && !nesting.empty() && nesting.back().phase == active) nesting.back().elapsed += now - last;
    last   = now;
    active = phase;
  }

  void start() {
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    tick_ms = legacy || frequency.QuadPart <= 0 ? 1000. * Clock::period::num / Clock::period::den
                                                : 1000. / static_cast<double>(frequency.QuadPart);
    last    = sample();
    if (!current) observers.fetch_add(1, std::memory_order_relaxed);
    detail_enabled.store(detail, std::memory_order_relaxed);
    current = this;
  }

  bool const                pulse_only = enabled(L"DNH_PULSE_DRILL");
  bool                      op_detail  = enabled(L"DNH_PROFILE_OPS");
  static constexpr unsigned kinds      = 32;
  std::uint64_t             visits[kinds]{}, native_steps[kinds]{};
  std::int64_t              elapsed[kinds]{}, accounted{};

  // Only the diagnostic run pays for per-dispatch timestamps. Nested VM
  // calls already charged to their own opcode must not be charged twice.
  auto vm_clock() const -> std::int64_t {
    return ticks[vm_bytecode] + (active == vm_bytecode ? sample() - last : 0) - accounted;
  }

  void report_pulse() {
    engine::io::diagnostic(std::format("pulse detail\n"));
    for (unsigned i = 0; i < kinds; ++i)
      if (visits[i])
        engine::io::diagnostic(
          std::format(
            "op {} count={} native={} vm_ms={:.4f}\n",
            i,
            visits[i],
            native_steps[i],
            static_cast<double>(elapsed[i]) * tick_ms
          )
        );
    report_detail();
    op_detail = detail = false;
  }

  void report() {
    if (current != this) return;
    enter(other);
    detail_enabled.store(false, std::memory_order_relaxed);
    current = nullptr;
    observers.fetch_sub(1, std::memory_order_relaxed);
    double ms[count]{};
    for (unsigned i = 0; i < count; ++i) ms[i] = static_cast<double>(ticks[i]) * tick_ms;
    engine::io::diagnostic(
      std::format(
        "script typed={} expressions={} folded={} cache_hits={} programs={}\n",
        typed,
        expressions,
        folded,
        cache_hits,
        programs
      )
    );
    engine::io::diagnostic(
      std::format(
        "native entries={} turns={} loaded={} compiled={} traces={}\n",
        native_hits,
        native_turns,
        native_loaded,
        native_compiled.load(),
        native_traces
      )
    );
    if (op_detail)
      for (unsigned i = 0; i < kinds; ++i)
        if (visits[i])
          engine::io::diagnostic(
            std::format(
              "op {} count={} native={} vm_ms={:.4f}\n",
              i,
              visits[i],
              native_steps[i],
              static_cast<double>(elapsed[i]) * tick_ms
            )
          );
    if (detail) report_detail();
    for (unsigned i = 0; i < slowTypes.size(); ++i)
      if (slowTypes[i]) engine::io::diagnostic(std::format("deferred type={} count={}\n", i, slowTypes[i]));
    engine::io::diagnostic(
      std::format(
        "profile vm_bytecode={:.6f} vm_binding={:.6f} vm_startup_binding={:.6f} vm_runtime_binding={:.6f} "
        "script_preprocess={:.6f} script_compile={:.6f} script_cache={:.6f} objects={:.6f} collision={:.6f} "
        "render={:.6f} other={:.6f} "
        "moved={} deferred={} passive={} fallback={} parallel={} "
        "candidates={} batches={} sorted={}\n",
        ms[vm_bytecode],
        ms[binding_startup] + ms[binding_frame],
        ms[binding_startup],
        ms[binding_frame],
        ms[preprocess],
        ms[compile],
        ms[cache],
        ms[objects],
        ms[collisions],
        ms[rendering],
        ms[other],
        moved,
        deferred,
        passive,
        motionFallback,
        parallel,
        candidates,
        batches,
        sorted
      )
    );
  }
};

// The main program and Loading/Initialize callbacks own all nested binding calls.
// A task that resumes in the main loop is charged to that frame.
struct StartupScope {
  Profile* p;

  explicit StartupScope(bool enable = true): p(enable ? Profile::get() : nullptr) {
    if (p) ++p->startup_depth;
  }

  StartupScope(StartupScope const&)            = delete;
  StartupScope(StartupScope&&)                 = delete;
  StartupScope& operator=(StartupScope const&) = delete;
  StartupScope& operator=(StartupScope&&)      = delete;

  ~StartupScope() {
    if (p) --p->startup_depth;
  }
};

struct Part {
  Profile*           p = Profile::get();
  Profile::Component prev{};

  explicit Part(Profile::Component component) {
    if (p && p->detail) {
      prev = p->part;
      p->switch_part(component);
    } else p = nullptr;
  }

  Part(Part const&)            = delete;
  Part(Part&&)                 = delete;
  Part& operator=(Part const&) = delete;
  Part& operator=(Part&&)      = delete;

  ~Part() {
    if (p) p->switch_part(prev);
  }
};

struct Measure {
  Profile*       p    = Profile::get();
  Profile::Phase prev = Profile::other;

  explicit Measure(Profile::Phase phase) {
    if (p) {
      prev = p->active;
      p->enter(phase);
    }
  }

  Measure(Measure const&)            = delete;
  Measure(Measure&&)                 = delete;
  Measure& operator=(Measure const&) = delete;
  Measure& operator=(Measure&&)      = delete;

  ~Measure() {
    if (p) p->enter(prev);
  }
};

inline auto script_hooks() noexcept -> ::engine::script::VmRuntimeHooks {
  using namespace ::engine::script;

  return {
    .object_leaf = engine::stg::game::object_leaf,
    .observer    = {
                    .order_active = []() noexcept { return telemetry::Order::active() != nullptr; },
                    .order_mark_task =
        [](std::size_t thread, std::size_t pc) noexcept { telemetry::Order::mark(telemetry::Order::task, thread, pc); },
                    .profiling_active = []() noexcept { return Profile::get() != nullptr; },
                    .detail_enabled   = []() noexcept { return Profile::detail_enabled.load(std::memory_order_relaxed); },
                    .enter_phase =
        [](VmPhase phase) noexcept {
    auto* p        = Profile::get();
    auto  previous = static_cast<std::uint8_t>(p->active);
    p->enter(phase == VmPhase::cache ? Profile::cache : Profile::vm_bytecode);
    return previous;
  }, .leave_phase =
        [](std::uint8_t previous) noexcept { Profile::get()->enter(static_cast<Profile::Phase>(previous)); },
                    .startup =
        [](bool enter) noexcept {
    auto* p = Profile::get();
    if (enter) ++p->startup_depth;
    else --p->startup_depth;
  }, .cache_times = [](bool workers) noexcept -> std::array<double, 16>* {
    auto* p = Profile::get();
    return p && p->detail ? (workers ? &p->workers : &p->cache_times) : nullptr;
  }, .record_compile_stats =
        [](Program const& program, bool cached) noexcept {
    auto* p         = Profile::get();
    p->typed       += program.inferred;
    p->expressions += program.expressions;
    p->folded      += program.folded;
    p->cache_hits  += cached;
    ++p->programs;
  }, .record_native =
        [](Counters info) noexcept {
    auto* p           = Profile::get();
    p->native_traces += info.traces;
    p->native_loaded += info.loaded;
  }, .begin_binding =
        []() noexcept {
    auto* p        = Profile::get();
    auto  previous = static_cast<std::uint8_t>(p->active);
    p->begin_binding();
    return previous;
  }, .end_binding =
        [](std::string const* name, std::uint8_t previous) noexcept {
    auto* p = Profile::get();
    if (p->detail) {
      if (name) p->charge(*name);
      else p->nesting.pop_back();
    }
    p->enter(static_cast<Profile::Phase>(previous));
  }, .begin_dispatch = []() noexcept -> std::int64_t {
    auto* p = Profile::get();
    return p->op_detail ? p->vm_clock() : 0;
  }, .end_dispatch =
        [](unsigned op, std::int64_t start) noexcept {
    auto* p = Profile::get();
    if (!p->op_detail) return;
    auto elapsed = p->vm_clock() - start;
    ++p->visits[op];
    p->elapsed[op] += elapsed;
    p->accounted   += elapsed;
  }, .native_step =
        [](unsigned op) noexcept {
    if (auto* p = Profile::get(); p->op_detail) ++p->native_steps[op];
  }, .native_hit = [](unsigned count) noexcept {
    auto* p = Profile::get();
    ++p->native_hits;
    p->native_turns += count;
  }, }
  };
}
}  // namespace telemetry
