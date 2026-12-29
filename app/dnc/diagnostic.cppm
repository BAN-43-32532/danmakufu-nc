export module dnc.app.diagnostic;
import dnc.engine.platform.desktop;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.script.vm;
import dnc.engine.stg.game;

export namespace telemetry {
using engine::platform::desktop::environment;

inline auto enabled(std::string_view key) -> bool { return !environment(key).empty(); }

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

  static auto active() noexcept -> Order* {
    if (observers.load(std::memory_order_relaxed)) [[unlikely]]
      return current;
    return nullptr;
  }

  std::string             path, ids;
  std::string             rows, detail;
  std::optional<unsigned> seed;
  bool                    scalar{};
  std::uint64_t           identity{14695981039346656037ULL};

  auto observe(std::uint64_t tag, std::uint64_t a, std::uint64_t b) -> void {
    for (auto v: {tag, a, b}) identity = (identity ^ v) * 1099511628211ULL;
  }

  auto body(unsigned id, unsigned generation, double x, double y) -> void {
    observe(work, id, generation);
    observe(position, std::bit_cast<std::uint64_t>(x), std::bit_cast<std::uint64_t>(y));
  }

  std::array<std::uint64_t, count> counts{};
  std::uint64_t                    sequence{}, hash{};

  static auto mark(Kind kind, std::uint64_t a = 0, std::uint64_t b = 0) noexcept -> void {
    if (observers.load(std::memory_order_relaxed)) [[unlikely]]
      record(kind, a, b);
  }

  [[gnu::cold, gnu::noinline]] static auto record(Kind kind, std::uint64_t a, std::uint64_t b) noexcept -> void {
    if (auto* self = current) {
      ++self->counts[kind];
      for (auto value: {static_cast<std::uint64_t>(kind), a, b}) self->hash = (self->hash ^ value) * 1099511628211ULL;
    }
  }

  static auto xy(double x, double y) noexcept -> void {
    mark(position, std::bit_cast<std::uint64_t>(x), std::bit_cast<std::uint64_t>(y));
  }

  auto flush() -> void {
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

  static auto clock_seed(unsigned clock) noexcept -> unsigned {
    if (auto* o = active()) return o->seed.value_or(clock);
    return clock;
  }

  Order() {
    path = environment("DNC_ORDER_TRACE");
    if (path.empty()) return;
    ids        = environment("DNC_ORDER_IDENTITIES");
    auto value = environment("DNC_ORDER_SEED");
    if (!value.empty()) {
      std::string digits(value.size(), '0');
      std::ranges::transform(value, digits.begin(), [](char c) {
        return c >= '0' && c <= '9' ? static_cast<char>(c) : '0';
      });
      unsigned n{};
      if (std::from_chars(digits.data(), digits.data() + digits.size(), n).ec == std::errc{}) seed = n;
    }
    scalar  = enabled("DNC_ORDER_FALLBACK");
    rows    = "row order boot frame scene stage pause input replay rng task event work xy erase hit draw submit sound "
              "tick quit\n";
    current = this;
    observers.fetch_add(1, std::memory_order_relaxed);
    mark(boot);
  }

  Order(Order const&)                    = delete;
  Order(Order&&)                         = delete;
  auto operator=(Order const&) -> Order& = delete;
  auto operator=(Order&&) -> Order&      = delete;

  ~Order() {
    if (path.empty()) return;
    mark(quit);
    flush();
    observers.fetch_sub(1, std::memory_order_relaxed);
    current = nullptr;
    if (
      !engine::io::atomic_write(engine::io::native_path(path), std::as_bytes(std::span(rows)))
      || (!ids.empty() && !engine::io::atomic_write(engine::io::native_path(ids), std::as_bytes(std::span(detail))))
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
  bool                            legacy{enabled("DNC_PROFILE_STEADY")};
  bool                            tsc{};
  std::int64_t                    last{};
  std::array<std::int64_t, count> ticks{};
  double                          tick_ms{};
  std::int64_t                    slot_ticks{}, wait_ticks{}, drain_ticks{};
  Phase                           active = other;

  auto sample() const -> std::int64_t {
    if (tsc) return engine::platform::desktop::cycles();
    if (legacy) return Clock::now().time_since_epoch().count();
    return engine::platform::desktop::counter();
  }

  std::array<std::uint64_t, 256> slow_types{};
  std::uint64_t moved{}, deferred{}, passive{}, motion_fallback{}, parallel{}, candidates{}, batches{}, sorted{};
  static inline thread_local Profile* current{};
  static inline std::atomic<unsigned> observers{};

  static auto get() noexcept -> Profile* {
    if (observers.load(std::memory_order_relaxed)) [[unlikely]]
      return current;
    return nullptr;
  }

  unsigned              startup_depth{}, native_hits{}, native_turns{}, native_loaded{}, native_traces{};
  std::atomic<unsigned> native_compiled{};
  std::uint64_t         typed{}, expressions{}, folded{}, cache_hits{}, programs{};
  bool                  detail = enabled("DNC_PROFILE_BINDINGS");

  struct Stat {
    std::int64_t  ticks{};
    std::uint64_t calls{};
  };

  std::array<std::vector<Stat>, 2>          bindings;
  std::unordered_map<std::string, unsigned> binding_ids;
  std::vector<std::string>                  names;

  auto register_binding(std::string const& name) -> unsigned {
    auto const [it, inserted]{binding_ids.try_emplace(name, static_cast<unsigned>(names.size()) + 1)};
    if (inserted) {
      names.push_back(name);
      for (auto& group: bindings) group.emplace_back();
    }
    return it->second;
  }

  static inline std::atomic<bool>            detail_enabled{};
  std::array<double, 16>                     cache_times{}, workers{};

  enum Component { device, shader, audio, submit, readback, write_bmp, component_count };

  std::array<double, component_count> parts{};
  Component                           part = component_count;
  std::int64_t                        part_started{};

  struct BindingSample {
    Phase        phase;
    std::int64_t elapsed{};
  };

  std::vector<BindingSample> nesting;

  auto end_binding(unsigned id, Phase previous) -> void {
    enter(previous);
    if (!detail) return;
    auto const row{nesting.back()};
    nesting.pop_back();
    if (!id || id > names.size()) return;
    auto& item{bindings[row.phase == binding_frame][id - 1]};
    item.ticks += row.elapsed;
    ++item.calls;
  }

  auto begin_binding() -> void {
    auto phase = startup_depth ? binding_startup : binding_frame;
    enter(phase);
    if (detail) nesting.push_back({phase, 0});
  }

  auto switch_part(Component next) -> void {
    auto now = sample();
    if (part != component_count) parts[part] += static_cast<double>(now - part_started) * tick_ms;
    part_started = now;
    part         = next;
  }

  auto report_detail() const -> void {
    for (int group: {0, 1}) {
      auto const&                         rows = bindings[group];
      unsigned long long                  n    = 0;
      double                              all  = 0;
      std::vector<std::size_t>            order;
      for (auto i{0uz}; i < rows.size(); ++i) {
        if (!rows[i].calls) continue;
        n   += rows[i].calls;
        all += static_cast<double>(rows[i].ticks) * tick_ms;
        order.push_back(i);
      }
      std::ranges::sort(order, {}, [&](auto i) { return -rows[i].ticks; });
      unsigned rank{};
      for (auto i: order) {
        auto const& name{names[i]};
        auto const& x{rows[i]};
        auto const  ms{static_cast<double>(x.ticks) * tick_ms};
        engine::io::diagnostic(
          std::format(
            "binding_{} rank={} ms={:.5f} calls={} time_pct={:.3f} calls_pct={:.3f} {}\n",
            group ? "runtime" : "startup",
            ++rank,
            ms,
            x.calls,
            all ? 100 * ms / all : 0.,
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

  auto enter(Phase phase) -> void {
    auto now       = sample();
    ticks[active] += now - last;
    if (detail && !nesting.empty() && nesting.back().phase == active) nesting.back().elapsed += now - last;
    last   = now;
    active = phase;
  }

  auto start() -> void {
    auto const frequency = engine::platform::desktop::frequency();
    tick_ms              = legacy || frequency <= 0 ? 1000. * Clock::period::num / Clock::period::den
                                                    : 1000. / static_cast<double>(frequency);
    if (!legacy) {
      auto const scale{engine::platform::desktop::cycle_ms()};
      tsc = scale > 0.;
      if (tsc) tick_ms = scale;
    }
    last = sample();
    if (!current) observers.fetch_add(1, std::memory_order_relaxed);
    detail_enabled.store(detail || pulse_only, std::memory_order_relaxed);
    current = this;
  }

  bool const                       pulse_only = enabled("DNC_PULSE_DRILL");
  bool                             op_detail  = enabled("DNC_PROFILE_OPS");
  static constexpr unsigned        kinds      = std::to_underlying(engine::script::Op::pc_continue) + 1u;
  std::array<std::uint64_t, kinds> visits{}, native_steps{};
  std::array<std::int64_t, kinds>  elapsed{};
  std::int64_t                     accounted{};

  // Only the diagnostic run pays for per-dispatch timestamps. Nested VM
  // calls already charged to their own opcode must not be charged twice.
  auto vm_clock() const -> std::int64_t {
    return ticks[vm_bytecode] + (active == vm_bytecode ? sample() - last : 0) - accounted;
  }

  auto report_pulse() -> void {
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

  auto report() -> void {
    if (current != this) return;
    enter(other);
    detail_enabled.store(false, std::memory_order_relaxed);
    current = nullptr;
    observers.fetch_sub(1, std::memory_order_relaxed);
    std::array<double, count> ms{};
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
    for (unsigned i = 0; i < slow_types.size(); ++i)
      if (slow_types[i]) engine::io::diagnostic(std::format("deferred type={} count={}\n", i, slow_types[i]));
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
        motion_fallback,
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

  StartupScope(StartupScope const&)                    = delete;
  StartupScope(StartupScope&&)                         = delete;
  auto operator=(StartupScope const&) -> StartupScope& = delete;
  auto operator=(StartupScope&&) -> StartupScope&      = delete;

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

  Part(Part const&)                    = delete;
  Part(Part&&)                         = delete;
  auto operator=(Part const&) -> Part& = delete;
  auto operator=(Part&&) -> Part&      = delete;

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

  Measure(Measure const&)                    = delete;
  Measure(Measure&&)                         = delete;
  auto operator=(Measure const&) -> Measure& = delete;
  auto operator=(Measure&&) -> Measure&      = delete;

  ~Measure() {
    if (p) p->enter(prev);
  }
};

inline auto script_hooks() noexcept -> ::engine::script::VmRuntimeHooks {
  using namespace ::engine::script;

  static constexpr VmObserver events = [] {
    VmObserver hooks{};
    hooks.order_active    = []() noexcept { return telemetry::Order::active() != nullptr; };
    hooks.order_mark_task = [](std::size_t thread, std::size_t pc) noexcept {
      telemetry::Order::mark(telemetry::Order::task, thread, pc);
    };
    hooks.profiling_active = []() noexcept { return Profile::get() != nullptr; };
    hooks.detail_enabled   = []() noexcept { return Profile::detail_enabled.load(std::memory_order_relaxed); };
    hooks.enter_phase      = [](VmPhase phase) noexcept {
      auto* p        = Profile::get();
      auto  previous = static_cast<std::uint8_t>(p->active);
      p->enter(phase == VmPhase::cache ? Profile::cache : Profile::vm_bytecode);
      return previous;
    };
    hooks.leave_phase = [](std::uint8_t previous) noexcept {
      Profile::get()->enter(static_cast<Profile::Phase>(previous));
    };
    hooks.startup = [](bool enter) noexcept {
      auto* p = Profile::get();
      if (enter) ++p->startup_depth;
      else --p->startup_depth;
    };
    hooks.cache_times = [](bool workers) noexcept -> std::array<double, 16>* {
      auto* p = Profile::get();
      return p && p->detail ? (workers ? &p->workers : &p->cache_times) : nullptr;
    };
    hooks.record_compile_stats = [](Program const& program, bool cached) noexcept {
      auto* p         = Profile::get();
      p->typed       += program.inferred;
      p->expressions += program.expressions;
      p->folded      += program.folded;
      p->cache_hits  += cached;
      ++p->programs;
    };
    hooks.record_native = [](Counters info) noexcept {
      auto* p           = Profile::get();
      p->native_traces += info.traces;
      p->native_loaded += info.loaded;
    };
    hooks.current_context = []() noexcept -> void* { return Profile::get(); };
    hooks.op_enabled      = [](void* ptr) noexcept { return static_cast<Profile*>(ptr)->op_detail; };
    hooks.binding_id      = [](std::string const& name) { return Profile::get()->register_binding(name); };
    hooks.begin_binding   = [](void* ptr) noexcept {
      auto*      p{static_cast<Profile*>(ptr)};
      auto const previous{static_cast<std::uint8_t>(p->active)};
      p->begin_binding();
      return previous;
    };
    hooks.end_binding = [](void* ptr, unsigned id, std::uint8_t previous) noexcept {
      static_cast<Profile*>(ptr)->end_binding(id, static_cast<Profile::Phase>(previous));
    };
    hooks.begin_dispatch = [](void* ptr) noexcept { return static_cast<Profile*>(ptr)->vm_clock(); };
    hooks.end_dispatch   = [](void* ptr, unsigned op, std::int64_t start) noexcept {
      auto*      p{static_cast<Profile*>(ptr)};
      auto const elapsed{p->vm_clock() - start};
      ++p->visits[op];
      p->elapsed[op] += elapsed;
      p->accounted   += elapsed;
    };
    hooks.native_step = [](void* ptr, unsigned op) noexcept { ++static_cast<Profile*>(ptr)->native_steps[op]; };
    hooks.native_hit  = [](void* ptr, unsigned count) noexcept {
      auto* p{static_cast<Profile*>(ptr)};
      ++p->native_hits;
      p->native_turns += count;
    };
    return hooks;
  }();
  return VmRuntimeHooks::observing<events>(engine::stg::game::object_leaf);
}
}  // namespace telemetry
