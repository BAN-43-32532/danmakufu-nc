#pragma once
#include <chrono>
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <string>
#include <map>
#include <cstdlib>

namespace woo {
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

  using Clock         = std::chrono::steady_clock;
  // Raw QPC ticks avoid re-querying the frequency and converting to ns on
  // every binding transition. A comparison run can use the old clock.
  bool         legacy = std::getenv("DNH_PROFILE_STEADY") != nullptr;
  std::int64_t last{}, ticks[count]{};
  double       tick_ms{};
  Phase        active = other;

  std::int64_t sample() const {
    if (legacy) return Clock::now().time_since_epoch().count();
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return q.QuadPart;
  }

  std::uint64_t                       moved{}, deferred{}, parallel{}, candidates{}, batches{}, sorted{};
  static inline thread_local Profile* current{};

  unsigned                      startup_depth{};
  std::uint64_t                 typed{}, expressions{}, folded{}, cache_hits{}, programs{};
  bool                          detail = std::getenv("DNH_PROFILE_BINDINGS") != nullptr;
  std::map<std::string, double> bindings;

  void charge(std::string const& name) { bindings[name] += static_cast<double>(sample() - last) * tick_ms; }

  void enter(Phase phase) {
    auto now       = sample();
    ticks[active] += now - last;
    last           = now;
    active         = phase;
  }

  void start() {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    tick_ms =
      legacy ? 1000. * Clock::period::num / Clock::period::den : 1000. / static_cast<double>(frequency.QuadPart);
    last    = sample();
    current = this;
  }

  void report() {
    if (current != this) return;
    enter(other);
    current = nullptr;
    double ms[count]{};
    for (unsigned i = 0; i < count; ++i) ms[i] = static_cast<double>(ticks[i]) * tick_ms;
    std::fprintf(
      stderr,
      "script typed=%llu expressions=%llu folded=%llu cache_hits=%llu programs=%llu\n",
      typed,
      expressions,
      folded,
      cache_hits,
      programs
    );
    for (auto const& [name, time]: bindings) std::fprintf(stderr, "binding %f %s\n", time, name.c_str());
    std::fprintf(
      stderr,
      "profile vm_bytecode=%.6f vm_binding=%.6f vm_startup_binding=%.6f vm_runtime_binding=%.6f "
      "script_preprocess=%.6f script_compile=%.6f script_cache=%.6f objects=%.6f collision=%.6f render=%.6f other=%.6f "
      "moved=%llu deferred=%llu parallel=%llu "
      "candidates=%llu batches=%llu sorted=%llu\n",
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
      parallel,
      candidates,
      batches,
      sorted
    );
  }
};

// The main program and Loading/Initialize callbacks own all nested binding calls.
// A task that resumes in the main loop is charged to that frame.
struct StartupScope {
  Profile* p;

  explicit StartupScope(bool enable = true): p(enable ? Profile::current : nullptr) {
    if (p) ++p->startup_depth;
  }

  ~StartupScope() {
    if (p) --p->startup_depth;
  }
};

struct Measure {
  Profile*       p    = Profile::current;
  Profile::Phase prev = Profile::other;

  explicit Measure(Profile::Phase phase) {
    if (p) {
      prev = p->active;
      p->enter(phase);
    }
  }

  ~Measure() {
    if (p) p->enter(prev);
  }
};
}  // namespace woo
