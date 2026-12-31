import std;
import dnc.engine.core.pacing;
import dnc.engine.platform;
import dnc.engine.core.runtime;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::println(std::cerr, "pacing failure line {:d}", loc.line());
    std::terminate();
  }
}

auto locked_cadence() -> void {
  struct Mode {
    int      millihertz;
    unsigned p, q;
  };

  // Decimal broadcast rates plus the two repeating-nanosecond desktop periods.
  constexpr auto modes = std::to_array<Mode>({
    {119880,  2, 1},
    {143856, 12, 5},
    { 74925,  5, 4},
    {164835, 11, 4},
    {239760,  4, 1},
    { 75000,  5, 4},
    {144000, 12, 5},
    {165000, 11, 4}
  });
  constexpr auto start = chrono::nanoseconds{chrono::seconds{1}}.count();
  constexpr auto slots = 12000u;  // A multiple of all tested repeat lengths except 11.
  for (auto const [rate, p, q]: modes) {
    engine::platform::FramePacer clock;
    check(clock.configure({.frame_delay = false, .display_hz = rate / 1000.}).has_value());
    auto now  = start;
    auto past = 0.;
    for (auto i = 0u; i <= slots; ++i) {
      auto const elapsed = start * std::milli::den * i;
      check(now == start + (elapsed + rate / 2) / rate);
      clock.begin_at(chrono::nanoseconds{now});
      auto const slot = clock.schedule();
      check(slot.tier == engine::platform::PhaseTier::fixed);
      check(slot.tick == 1 + i * q / p);
      check(slot.alpha == slot.residual && slot.residual == static_cast<double>(i * q % p) / p);
      if (!(i % p)) check(slot.residual == 0.);
      auto const current = static_cast<double>(slot.tick - 1) + slot.alpha;
      // One subtraction of two absolute timestamps costs at most two ulps.
      if (i)
        check(
          std::abs(current - past - static_cast<double>(q) / p) <= 2 * std::numeric_limits<double>::epsilon() * current
        );
      past = current;
      now  = clock.finish_at(chrono::nanoseconds{now}, {}, {}, false).count();
    }
  }
  engine::platform::FramePacer clock;
  check(clock.configure({.display_hz = 240.}).has_value());
  // The 2% display-slot ramp needs up to four slots per tick at 240 Hz.
  constexpr auto warm_ticks = 4 * 50 + 8;
  for (auto i = 0; i < warm_ticks; ++i) clock.record_work(chrono::milliseconds{5});
  check(clock.dynamic_delay() == chrono::round<chrono::nanoseconds>(chrono::duration<double>{1. / 60}) - chrono::microseconds{5500});
}

auto external_clock() -> void {
  using engine::platform::FramePacer;
  using engine::platform::Pacing;
  auto const cadence = [](Pacing config, std::int64_t interval, int callbacks) {
    FramePacer clock;
    check(clock.configure(config).has_value());
    auto total = 0u;
    auto group = 0u;
    for (int i{}; i < callbacks; ++i) {
      auto const now = chrono::nanoseconds{interval == 33'333'333 ? (i * 1'000'000'000LL + 15) / 30 : i * interval};
      clock.begin_at(now);
      auto const step = clock.schedule();
      check(step.alpha >= 0 && step.alpha < 1);
      if (!i) check(step.logic_steps == 1 && step.alpha == 0);
      if (interval == 13'333'333) {
        check(step.logic_steps <= 1);
        group += step.logic_steps;
        if (i % 5 == 4) check(std::exchange(group, 0u) == 4);
      }
      if (interval == 33'333'333 && i) check(step.logic_steps == 2);
      check(clock.finish_at(now, {}, {}) == now);
      total += step.logic_steps;
    }
    return total;
  };
  Pacing config{.high_refresh = false, .display_hz = 60, .external_clock = true};
  check(cadence(config, 13'333'333, 300) == 240);
  check(cadence(config, 6'944'444, 144) == 60);
  check(cadence(config, 33'333'333, 31) == 61);
  config.pseudo_slow = .5;
  check(cadence(config, 10'000'000, 100) == 30);
  FramePacer clock;
  check(clock.configure(config).has_value());
  auto const at = [&](std::int64_t t) {
    clock.begin_at(chrono::nanoseconds{t});
    return clock.schedule().logic_steps;
  };
  check(at(0) == 1 && at(20'000'000) == 0);
  config.pseudo_slow = 1;
  check(clock.configure(config).has_value());
  check(at(30'000'000) == 1);
  config.fast_mode = true;
  check(clock.configure(config).has_value());
  check(at(50'000'000) == 24 && clock.present_due(60, true));
  config.fast_mode = false;
  check(clock.configure(config).has_value());
  check(at(60'000'000) == 0);
  check(at(2'060'000'000) == 1 && at(2'060'000'001) == 0);
  check(at(0) == 1 && at(200'000'000) == 8);
  check(!clock.recover_heavy_step(chrono::milliseconds{50}));
  // A tick rounded up at high speed may leave a sub-nanosecond negative residual.
  config.fast_mode = true;
  check(clock.configure(config).has_value());
  check(at(0) == 1 && at(833'333) == 1);
  config.fast_mode = false;
  check(clock.configure(config).has_value());
  check(at(833'333) == 0);
  config.uncapped = true;
  check(clock.configure(config).has_value());
  check(at(0) == 1 && at(1) == 1);
}
}  // namespace

auto main() -> int {
  using Stats = engine::runtime::FrameStats;
  for (auto hz: {60, 75, 144})
    for (bool skip: {false, true}) {
      Stats      stats;
      auto const interval = chrono::seconds{1};
      auto const slot     = chrono::duration_cast<chrono::nanoseconds>(interval) / hz;
      for (int i = 0; i <= hz * 4; ++i) {
        auto const frames = i * 60 / hz;
        auto const steps  = i == 0 ? 1 : frames - (i - 1) * 60 / hz;
        bool const draw   = steps && (!skip || frames % 2 == 0);
        stats.sample(Stats::Time{i * slot}, draw, !steps || draw, static_cast<unsigned>(steps));
        if (i && i % hz == 0) {
          check(std::abs(stats.work_fps - 60.f) < .001f);
          check(std::abs(stats.render_fps - (skip ? 30.f : 60.f)) < .001f);
          check(std::abs(stats.present_fps - static_cast<float>(hz - (skip ? 30 : 0))) < .001f);
        }
      }
    }
  Stats heavy;
  heavy.sample({}, true, true, 1);
  heavy.sample(Stats::Time{chrono::milliseconds{500}}, false, false, 2);
  heavy.sample(Stats::Time{chrono::seconds{1}}, true, true, 1);
  check(heavy.work_fps == 3 && heavy.render_fps == 1 && heavy.present_fps == 1);
  external_clock();
  locked_cadence();
  for (auto hz: {60, 120, 144, 240}) {
    engine::platform::FramePacer pacer;
    check(pacer.configure({.display_hz = static_cast<double>(hz)}).has_value());
    auto previous = 0.;
    auto sum      = 0.;
    for (auto i = 0; i <= hz; ++i) {
      pacer.begin_at(chrono::nanoseconds{1'000'000'000 + std::llround(i * 1e9 / hz)});
      auto const slot = pacer.schedule();
      check(slot.tick == static_cast<unsigned>(1 + i * 60 / hz));
      check((slot.kind == engine::platform::SlotKind::extra) == !slot.logic_steps);
      if (hz == 60) check(slot.tier == engine::platform::PhaseTier::direct && slot.logic_steps == 1);
      else {
        check(slot.tier == engine::platform::PhaseTier::fixed);
        check(slot.alpha == slot.residual);
        if (hz % 60 == 0) check(slot.alpha == static_cast<double>(i % (hz / 60)) / (hz / 60));
      }
      auto const x = 6. * (static_cast<double>(slot.tick - 1) + (hz == 60 ? 0. : slot.alpha));
      auto const e = x - previous - 360. / hz;
      if (i) sum += e * e;
      previous = x;
      pacer.finish_at(slot.time, {}, {}, false);
    }
    auto const rms = std::sqrt(sum / hz);
    std::println("display={} rms={:.3f}", hz, rms);
    check(rms < 1e-10);
  }
  {
    engine::platform::FramePacer clock;
    check(clock.configure({.display_hz = 144}).has_value());
    auto now = chrono::nanoseconds{1'000'000'000};
    clock.begin_at(now);
    auto       anchor = clock.schedule();
    auto const epoch  = anchor.epoch;
    auto       last   = 0.;
    for (int pass = 0; pass < 30; ++pass)
      for (auto ms: {6, 9, 5, 8, 7, 6, 9}) {
        now += chrono::milliseconds{ms};
        clock.begin_at(now);
        auto const slot = clock.schedule();
        check(slot.tier == engine::platform::PhaseTier::continuous);
        clock.finish_at(now, {}, {}, false);
        if (slot.logic_steps) {
          anchor = slot;
          last   = 0.;
          continue;
        }
        auto const elapsed = chrono::duration<double>{slot.time - anchor.time}.count();
        check(slot.alpha >= last && slot.alpha < 1 && std::abs(slot.alpha - elapsed * 60 - anchor.residual) < 1e-10);
        last = slot.alpha;
      }
    clock.reset_deadline();
    check(clock.epoch() != epoch);
    clock.record_base_gpu(chrono::milliseconds{2});
    check(clock.gpu_p99() == chrono::milliseconds{2} && clock.work_p99() == chrono::nanoseconds::zero());
  }
  engine::pacing::FrameIntervals samples{};
  check(engine::pacing::p99(samples, 0) == 0);
  for (auto const factor: {0, 1, 7, 37, 113}) {
    for (std::size_t n{1}; n <= 3 * samples.size(); ++n) {
      samples[(n - 1) % samples.size()] = (static_cast<std::int64_t>(n) * factor) % 113 - 20;
      auto       reference              = samples;
      auto const size                   = ranges::min(n, samples.size());
      ranges::sort(std::span{reference}.first(size));
      check(engine::pacing::p99(samples, n) == reference[(99 * size - 1) / 100]);
    }
  }
  // Synthetic nanoseconds keep the debt check independent of scheduler and vblank jitter.
  engine::platform::FramePacer frame;
  check(frame.configure({.frame_delay = false}).has_value());
  auto const period = frame.period();
  auto const start  = 100 * period;
  frame.begin_at(start);
  check(frame.finish_at(start + period / 2, {}, {}) == start + period);
  frame.begin_at(start + period);
  auto const end      = start + 14 * period;
  auto       deadline = frame.finish_at(end, {}, {});
  check(deadline == end - 2 * period);
  for (int i = 1; i <= 6; ++i) {
    auto const now = ranges::max(end, deadline);
    frame.begin_at(now);
    deadline = frame.finish_at(now, {}, {});
    check(deadline == end + (i - 2) * period);
    if (i > 2) check(deadline > now);
  }
  frame.begin_at(end + 40 * period);
  check(frame.finish_at(end + 40 * period, {}, {}) == end + 41 * period);

  for (auto seconds: {60, 600}) {
    auto const gap = chrono::seconds{seconds};
    for (int scenario: {0, 1, 2}) {
      engine::platform::FramePacer resumed;
      check(static_cast<bool>(resumed.configure({})));
      for (int i = 0; i < 4; ++i) resumed.record_work(chrono::milliseconds{12});
      resumed.begin_at(start);
      resumed.finish_at(start + chrono::milliseconds{12}, {}, {});
      check(resumed.work_p99() == chrono::milliseconds{12} && !resumed.present_due(30, true));
      auto now = start + gap;
      if (scenario == 0) resumed.reset_deadline();
      if (scenario == 1) {
        resumed.begin_at(start + period);
        check(resumed.finish_at(now, {}, {}) == now + period);
        now += period;
      }
      auto const          epoch = now;
      chrono::nanoseconds peak{};
      for (int i = 0; i < 120; ++i) {
        resumed.begin_at(now);
        if (i == 0) {
          check(!resumed.work_p99().count() && !resumed.dynamic_delay().count() && !resumed.last_work().count());
          check(!resumed.present_due(30, true));
        }
        auto const blank = epoch + (now + chrono::milliseconds{3} - epoch) / period * period;
        auto       next  = resumed.finish_at(now + chrono::milliseconds{3}, chrono::milliseconds{1}, {blank, period});
        auto const error = chrono::abs(next - epoch - (i + 1) * period - resumed.dynamic_delay());
        peak             = ranges::max(peak, error);
        check(error <= chrono::microseconds{250} && resumed.last_work() == chrono::milliseconds{2});
        check(error == chrono::nanoseconds::zero() && resumed.work_p99() == (i < 2 ? chrono::milliseconds{0} : chrono::milliseconds{2}));
        if (i >= 50) check(resumed.dynamic_delay() == period - chrono::microseconds{2500});
        now = next;
      }
      std::println(
        "pause={}s scenario={} ticks=120 period={} peak_error={} p99={} delay={}",
        seconds,
        scenario,
        period.count(),
        peak.count(),
        resumed.work_p99().count(),
        resumed.dynamic_delay().count()
      );
    }
  }

  for (double hz: {120., 144., 240.}) {
    engine::platform::FramePacer clock;
    check(clock.configure({.high_refresh = false, .display_hz = hz}).has_value());
    auto const refresh = chrono::round<chrono::nanoseconds>(chrono::duration<double>{1. / hz});
    for (auto epoch: {start, start * 2}) {
      clock.reset_deadline();
      clock.begin_at(epoch);
      auto const next = clock.finish_at(epoch + chrono::microseconds{500}, {}, {epoch, refresh}, true);
      check(chrono::abs(next - epoch - period) <= chrono::nanoseconds{2});
    }
  }
  for (int rate: {1, 2, 7}) {
    engine::runtime::FrameControl fixed;
    fixed.critical  = false;
    fixed.fast      = rate == 7;
    fixed.sx_skip   = true;
    fixed.skip_rate = fixed.rate = rate;
    for (int tick = 0; tick < 32; ++tick) {
      check(fixed.skip() == (tick % (rate + 1) != 0));
      fixed.advance_fixed();
    }
  }
  std::mt19937 random{0xdac};
  for (double hz: {60., 144.}) {
    for (auto spike: {500'000, 25'000'000}) {
      for (int trial = 0; trial < 64; ++trial) {
        engine::platform::FramePacer clock;
        check(static_cast<bool>(clock.configure({.high_refresh = true, .display_hz = hz})));
        clock.reset_deadline();
        auto const refresh = clock.period();
        auto       now     = start + chrono::nanoseconds{std::uniform_int_distribution<int>{1'000'000, 8'000'000}(random)};
        unsigned   rendered{};
        // Three seconds cover the ramp to a full logical delay even at 144 Hz.
        auto const slots = static_cast<int>(hz) * 3;
        for (int i = 0; i < slots; ++i) {
          clock.begin_at(now);
          bool const draw          = clock.schedule().logic_steps != 0;
          auto const done          = now + chrono::nanoseconds{i == 0 ? spike : draw ? 3'000'000 : 100'000};
          auto const blank         = start + (done - start) / refresh * refresh;
          auto const before        = clock.dynamic_delay();
          auto const previous_work = clock.last_work();
          auto const next          = clock.finish_at(done, {}, {blank, refresh}, draw);
          if (!i) check(next >= done && next < done + refresh);
          auto const delay = clock.dynamic_delay();
          check((next - delay - start) % refresh == chrono::nanoseconds::zero());
          if (i) check(next - now == refresh + delay - before);
          if (draw) ++rendered;
          else check(delay == before && clock.last_work() == previous_work);
          check(clock.work_p99() == (rendered <= 2 ? chrono::milliseconds{0} : chrono::milliseconds{3}));
          check(delay >= before && delay - before <= chrono::round<chrono::nanoseconds>(refresh * .02));
          if (rendered <= 4) check(!delay.count());
          now = next;
        }
        check(clock.dynamic_delay() == chrono::nanoseconds{period} - chrono::microseconds{3500});
      }
    }
  }
  engine::runtime::FrameControl control;
  control.automatic = 9;
  control.resume();
  for (unsigned i = 0; i < 4; ++i) {
    check(control.begin({.limit = 60}));
    control.end({}, false, true, true, [&] {
      control.advance_auto(chrono::nanoseconds{80'000'000}, chrono::nanoseconds{period});
    });
    check(!control.automatic && control.resume_guard == 3 - i);
    bool drained{};
    control.wait([&](std::uint64_t) {
      drained = true;
      return false;
    });
    check(drained);
    check(control.begin({.limit = 60, .display_hz = 144}));
    control.end({}, false, true, false, [] { check(false); }, 0);
    check(control.resume_guard == 3 - i);
  }
  control.advance_auto(chrono::nanoseconds{80'000'000}, chrono::nanoseconds{period});
  check(control.automatic == 4);

  for (int display: {120, 144, 165, 240, 360}) {
    engine::platform::FramePacer timer;
    check(static_cast<bool>(timer.configure({.display_hz = static_cast<double>(display)})));
    unsigned logic{}, repeats{};
    double   peak_phase{};
    for (int i = 0; i < display * 10; ++i) {
      auto const now = start + chrono::nanoseconds{std::llround(i * 1e9 / display)};
      timer.begin_at(now);
      auto const slot = timer.schedule();
      check(slot.logic_steps <= 1 && slot.alpha >= 0 && slot.alpha <= 1);
      logic     += slot.logic_steps;
      repeats   += slot.logic_steps == 0;
      peak_phase = ranges::max(peak_phase, slot.alpha);
      check(logic == 1u + static_cast<unsigned>(i * 60 / display));
      check(std::abs(slot.residual - static_cast<double>((i * 60) % display) / display) < 1e-6);
      timer.finish_at(now + chrono::microseconds{500}, {}, {});
    }
    check(logic == 600 && repeats == static_cast<unsigned>(display * 10) - logic);
    std::println("60 -> {} Hz steps={} repeats={} alpha_max={:.6f}", display, logic, repeats, peak_phase);
    timer.begin_at(start + chrono::seconds{600});
    check(timer.schedule().logic_steps == 1);
  }
  for (auto policy: {
         engine::platform::Pacing{.high_refresh = false, .display_hz = 144},
         engine::platform::Pacing{.fast_mode = true, .display_hz = 240},
         engine::platform::Pacing{.uncapped = true, .display_hz = 120},
         engine::platform::Pacing{.display_hz = 61}
  }) {
    engine::platform::FramePacer timer;
    check(static_cast<bool>(timer.configure(policy)));
    for (int i = 0; i < 4; ++i) {
      timer.begin_at(start + chrono::nanoseconds{i});
      auto const slot = timer.schedule();
      check(slot.logic_steps == 1 && slot.alpha == 1);
    }
  }
  engine::platform::FramePacer variable;
  check(static_cast<bool>(variable.configure({.tick_hz = 120, .display_hz = 60})));
  int shown{};
  for (int i = 0; i < 120; ++i) {
    variable.begin_at(start + variable.period() * i);
    check(variable.schedule().logic_steps == 1);
    shown += variable.present_due(60, true);
    variable.finish_at(start + variable.period() * i + chrono::microseconds{500}, {}, {});
  }
  check(shown == 60);
  for (int ticks: {61, 121}) {
    check(static_cast<bool>(variable.configure({.tick_hz = static_cast<double>(ticks), .display_hz = 60})));
    shown = 0;
    for (int i = 0; i < ticks * 10; ++i) {
      variable.begin_at(start + variable.period() * i);
      auto const slot = variable.schedule();
      check(slot.logic_steps == 1 && slot.alpha == 1);
      shown += variable.present_due(60, true);
      variable.finish_at(start + variable.period() * i + chrono::microseconds{500}, {}, {});
    }
    check(std::abs(shown - 600) <= 1);
    std::println("{} -> 60 Hz steps={} presented={}", ticks, ticks * 10, shown);
  }
  check(static_cast<bool>(variable.configure({.tick_hz = 75, .display_hz = 120})));
  variable.begin_at(start);
  check(variable.schedule().logic_steps == 1);
  variable.begin_at(start + chrono::milliseconds{40});
  check(variable.schedule().logic_steps == 3);
  variable.begin_at(start + chrono::milliseconds{160});
  check(variable.schedule().logic_steps == 8);

  check(!variable.recover_heavy_step(chrono::nanoseconds{26'666'666}));
  check(variable.recover_heavy_step(chrono::nanoseconds{26'666'667}));
  variable.begin_at(start + chrono::milliseconds{300});
  check(variable.schedule().logic_steps == 1);
  using namespace engine::pacing;
  BacklogPacer pacer;
  check(
    !pacer.configure({.ema_alpha = 0})
    && !pacer.configure({.catchup_gain = 2})
    && !pacer.configure({.hard_backlog = 1})
    && !pacer.configure({.max_age_frames = 0})
  );
  check(
    static_cast<bool>(pacer.configure(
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
      budget -= ranges::min(std::uint64_t{100}, static_cast<std::uint64_t>(budget));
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

  // Fast-forward VSync throttling and Frame Delay history preservation.
  {
    engine::platform::FramePacer fast_clock;
    check(fast_clock.configure({.fast_hz = 1200, .fast_mode = true, .display_hz = 60}).has_value());
    check(fast_clock.present_throttled({60, 1200, true}));
    int fast_shown{};
    for (int i = 0; i < 1200; ++i) fast_shown += fast_clock.present_due(60, true);
    check(fast_shown == 60);

    engine::platform::FramePacer delay_clock;
    check(delay_clock.configure({.fast_hz = 2400, .high_refresh = true, .display_hz = 144}).has_value());
    for (int i = 0; i < 8; ++i) delay_clock.record_work(chrono::milliseconds{3});
    auto const warm_p99   = delay_clock.work_p99();
    auto const warm_delay = delay_clock.dynamic_delay();
    check(warm_p99 == chrono::milliseconds{3} && warm_delay > chrono::nanoseconds::zero());
    check(
      delay_clock.configure({.fast_hz = 2400, .fast_mode = true, .high_refresh = true, .display_hz = 144}).has_value()
    );
    check(delay_clock.work_p99() == warm_p99);
    delay_clock.begin_at(start);
    static_cast<void>(delay_clock.finish_at(start + chrono::microseconds{16670}, chrono::milliseconds{16}, {}, true));
    check(delay_clock.work_p99() == warm_p99);
    check(
      delay_clock.configure({.fast_hz = 2400, .fast_mode = false, .high_refresh = true, .display_hz = 144}).has_value()
    );
    check(delay_clock.work_p99() == warm_p99 && delay_clock.dynamic_delay() == warm_delay);

    engine::platform::FramePacer vsync_fast;
    check(vsync_fast.configure({.fast_hz = 2400, .high_refresh = true, .display_hz = 60}).has_value());
    for (int i = 0; i < 8; ++i) vsync_fast.record_work(chrono::milliseconds{3});
    check(vsync_fast.work_p99() == chrono::milliseconds{3});
    check(
      vsync_fast.configure({.fast_hz = 2400, .fast_mode = true, .high_refresh = true, .display_hz = 60}).has_value()
    );
    vsync_fast.begin_at(start);
    static_cast<void>(vsync_fast.finish_at(start + chrono::microseconds{16670}, chrono::milliseconds{16}, {}, true));
    check(vsync_fast.work_p99() == chrono::milliseconds{3});

    engine::runtime::FrameControl fast_ctrl;
    fast_ctrl.critical  = false;
    fast_ctrl.fast      = true;
    fast_ctrl.sx_skip   = true;
    fast_ctrl.rate      = 0;
    fast_ctrl.skip_rate = 10;
    int skipped_count{};
    for (int tick = 0; tick < 22; ++tick) {
      bool const should_skip = fast_ctrl.skip();
      check(should_skip == (tick % 11 != 0));
      skipped_count += should_skip;
      fast_ctrl.advance_fixed();
    }
    check(skipped_count == 20);
  }
}
