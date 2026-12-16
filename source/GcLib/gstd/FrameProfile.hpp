#pragma once
#include <chrono>
#include <cstdint>
#include <cstdio>

namespace woo {
// Main-thread inclusive scopes with nested time charged only to the innermost phase.
struct Profile {
  enum Phase { other, vm_bytecode, vm_binding, objects, collisions, rendering, count };

  using Clock = std::chrono::steady_clock;
  Clock::time_point                   last;
  Phase                               active = other;
  double                              ms[count]{};
  std::uint64_t                       moved{}, deferred{}, parallel{}, candidates{}, batches{}, sorted{};
  static inline thread_local Profile* current{};

  void enter(Phase phase) {
    auto now    = Clock::now();
    ms[active] += std::chrono::duration<double, std::milli>(now - last).count();
    last        = now;
    active      = phase;
  }

  void start() {
    last    = Clock::now();
    current = this;
  }

  void report() {
    if (current != this) return;
    enter(other);
    current = nullptr;
    std::fprintf(
      stderr,
      "profile vm_bytecode=%.6f vm_binding=%.6f objects=%.6f collision=%.6f render=%.6f other=%.6f moved=%llu deferred=%llu parallel=%llu "
      "candidates=%llu batches=%llu sorted=%llu\n",
      ms[vm_bytecode],
      ms[vm_binding],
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
