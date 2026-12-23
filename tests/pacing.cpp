#include <cstdio>
import std;
import dnc.engine.core.pacing;

namespace {
void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::print(stderr, "pacing failure line {:d}\n", loc.line());
    std::abort();
  }
}
}  // namespace

int main() {
  using namespace engine::pacing;
  BacklogPacer pacer;
  check(
    !pacer.configure({.ema_alpha = 0})
    && !pacer.configure({.catchup_gain = 2})
    && !pacer.configure({.hard_backlog = 1})
    && !pacer.configure({.max_age_frames = 0})
  );
  check(
    bool(pacer.configure(
      {.ema_alpha = .25, .catchup_gain = .25, .soft_backlog = 8, .hard_backlog = 128, .max_age_frames = 30}
    ))
  );
  std::size_t pending{}, done{};
  auto        drive = [&](std::size_t produced, std::uint64_t slack) {
    pending += produced;
    pacer.on_frame_begin({.produced = produced, .ready_pending = pending, .waiting_fence = 77, .cooling = 9});
    auto before = pacer.telemetry();
    auto plan   = pacer.plan_budget(slack);
    check(pacer.telemetry().debt == before.debt && plan.min_steps <= plan.target_steps);
    auto budget = slack;
    while (pacer.plan_budget(budget).target_steps) {
      check(pending && (plan.hard_drain || budget >= 100));
      --pending;
      ++done;
      budget -= std::min<std::uint64_t>(100, budget);
      pacer.on_step_done(100);
    }
    auto after = pacer.telemetry();
    check(after.pending == pending && after.debt <= pending && after.waiting_fence == 77 && after.cooling == 9);
    return plan;
  };
  for (int i = 0; i < 500; ++i) drive(4, 800);
  check(done == 2000 && !pending && !pacer.telemetry().hard_drains);
  for (int i = 0; i < 5; ++i) drive(4, 99);
  check(pacer.telemetry().debt == 20);
  drive(0, 2000);
  check(!pacer.telemetry().debt && !pending);
  check(drive(80, 500).target_steps == 5 && pending == 75);
  unsigned recovery = 1;
  while (pending) {
    check(!drive(0, 500).hard_drain);
    ++recovery;
  }
  check(recovery == 16);
  std::print("steady=2000/2000 debt=20 burst=80 recovery_frames={:d}\n", recovery);
  check(drive(128, 0).hard_drain && pending < 128);
  while (pending) drive(0, 50000);
  check(!drive(1, 0).hard_drain);
  for (int i = 1; i < 30; ++i) check(!drive(0, 0).hard_drain);
  check(drive(0, 0).min_steps == 1 && !pending);
  for (int i = 0; i < 100; ++i) check(!drive(0, 0).hard_drain);
  // A nonempty FIFO that continuously replaces its head never grows old.
  check(!drive(3, 100).hard_drain && pending == 2);
  for (int i = 0; i < 300; ++i) check(!drive(1, 100).hard_drain && pending == 2);
  check(pacer.telemetry().oldest_age_frames == 1);
  drive(0, 500);
  check(!pending);
  check(pacer.telemetry().ewma_step_ns == 100);
}
