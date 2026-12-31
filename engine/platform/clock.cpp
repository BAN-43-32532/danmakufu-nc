module dnc.engine.platform;
import std;
import dnc.vendor.sdl;

namespace engine::platform {
namespace {
constexpr auto vblank_clamp = chrono::microseconds{250};
constexpr auto min_refresh  = chrono::microseconds{500};
constexpr auto max_refresh  = chrono::milliseconds{100};

// Match fractional video standards (e.g. 59.94/60) without locking a requested
// 61 or 121 Hz logic clock to a 60 Hz display.
constexpr std::int64_t cadence_precision = 500;
constexpr auto         ns_per_second     = chrono::duration<double>{chrono::seconds{1}}.count() * 1e9;

[[nodiscard]] auto hz_period(double hz) noexcept -> chrono::nanoseconds {
  return chrono::round<chrono::nanoseconds>(chrono::duration<double>{1. / hz});
}
}  // namespace

auto FramePacer::configure(Pacing config) -> status {
  auto const hz = config.fast_mode ? config.fast_hz : config.tick_hz * config.pseudo_slow;
  if (
    !std::isfinite(config.tick_hz)
    || !std::isfinite(config.pseudo_slow)
    || !std::isfinite(config.fast_hz)
    || !std::isfinite(config.policy.delay_cap_ratio)
    || !std::isfinite(config.policy.rise_ratio)
    || !std::isfinite(config.policy.fall_ratio)
    || !(config.tick_hz > 0 && config.pseudo_slow > 0 && config.fast_hz > 0 && hz >= 0.001 && hz <= ns_per_second)
    || config.safety_margin < chrono::nanoseconds::zero()
    || config.policy.delay_cap_ratio < 0.0
    || config.policy.delay_cap_ratio > 1.0
    || config.policy.rise_ratio <= 0.0
    || config.policy.rise_ratio > 1.0
    || config.policy.fall_ratio < config.policy.rise_ratio
    || config.policy.fall_ratio > 1.0
  )
    return std::unexpected(error::invalid_argument);
  if (!std::isfinite(config.display_hz) || config.display_hz < 0 || config.display_hz > ns_per_second)
    return std::unexpected(error::invalid_argument);
  bool const split            = !config.external_clock
                             && config.high_refresh
                             && !config.fast_mode
                             && !config.uncapped
                             && config.display_hz > hz + 1.;
  auto const period           = hz_period(split ? config.display_hz : hz);
  bool const only_fast_toggle = config.fast_mode != config_.fast_mode
                             && config.high_refresh == config_.high_refresh
                             && config.display_hz == config_.display_hz
                             && config.tick_hz == config_.tick_hz
                             && config.uncapped == config_.uncapped
                             && config.frame_delay == config_.frame_delay;
  bool const clear_history    = config.external_clock != config_.external_clock
                             || (!only_fast_toggle && (split != split_ || (split && period != period_)))
                             || config.tick_hz != config_.tick_hz
                             || config.uncapped != config_.uncapped
                             || config.frame_delay != config_.frame_delay;
  if (clear_history) reset_deadline();
  else if (
    !config.external_clock
    && (period != period_ || config.fast_mode != config_.fast_mode || config.pseudo_slow != config_.pseudo_slow)
  )
    reset_phase();  // Preserve normal-speed measurements across short speed changes.
  split_  = split;
  period_ = period;
  config_ = config;
  if (!clear_history && count_ && !config_.fast_mode && config_.pseudo_slow == 1) {
    delay_ = ranges::min(delay_, target_delay());
  }
  return {};
}

auto FramePacer::recover_heavy_step(chrono::nanoseconds elapsed) noexcept -> bool {
  if (
    config_.external_clock
    || config_.fast_mode
    || config_.uncapped
    || chrono::duration<double>{elapsed}.count() * config_.tick_hz * config_.pseudo_slow <= 2.
  )
    return false;
  reset_phase();
  return true;
}

auto FramePacer::schedule() noexcept -> FrameSchedule {
  if (!split_ && (!config_.external_clock || config_.uncapped)) return {};
  auto last = std::exchange(last_slot_, start_);
  if (!last || start_ < *last) {
    phase_ = 0;
    return {.logic_steps = 1, .alpha = 0};
  }
  auto const hz     = config_.fast_mode ? config_.fast_hz : config_.tick_hz * config_.pseudo_slow;
  phase_           += chrono::duration<double>{start_ - *last}.count() * hz;
  // A rounded nanosecond timestamp can land just below an exact tick boundary.
  auto const whole  = ranges::max(0., std::floor(phase_ + hz / ns_per_second));
  phase_           -= whole;
  // Fast forward can request 1200 Hz even on a 30 Hz browser. Drop excess debt.
  auto const budget = config_.fast_mode ? 64. : 8.;
  return {
    .logic_steps = static_cast<unsigned>(ranges::min(whole, budget)), .alpha = ranges::clamp(phase_, 0., 1.)
  };
}

auto FramePacer::target_delay() const -> chrono::nanoseconds {
  if (
    config_.uncapped
    || !config_.frame_delay
    || config_.fast_mode
    || config_.pseudo_slow != 1
    || !count_
    || p99_ >= period_
  )
    return {};
  auto const max_delay = chrono::round<chrono::nanoseconds>(
    chrono::duration<double, std::nano>{static_cast<double>(period_.count()) * config_.policy.delay_cap_ratio}
  );
  return ranges::clamp(period_ - p99_ - config_.safety_margin, chrono::nanoseconds::zero(), max_delay);
}

auto FramePacer::record_work(chrono::nanoseconds work_and_render) -> void {
  if (config_.fast_mode || config_.pseudo_slow != 1) return;
  auto const warming = warmup_ != 0;
  if (warming) {
    --warmup_;
    if (warmup_ >= warmup_frames - 2) return;  // Ignore both wake-up samples.
  }
  samples_[cursor_] = ranges::max(chrono::nanoseconds::zero(), work_and_render).count();
  cursor_           = (cursor_ + 1) % samples_.size();
  count_            = ranges::min(count_ + 1, samples_.size());
  p99_              = chrono::nanoseconds{pacing::p99(samples_, count_)};
  auto const target = target_delay();
  if (warming) return;
  auto const max_rise = ranges::max(
    chrono::nanoseconds{1},
    chrono::round<chrono::nanoseconds>(
      chrono::duration<double, std::nano>{static_cast<double>(period_.count()) * config_.policy.rise_ratio}
    )
  );
  auto const max_fall = ranges::max(
    max_rise,
    chrono::round<chrono::nanoseconds>(
      chrono::duration<double, std::nano>{static_cast<double>(period_.count()) * config_.policy.fall_ratio}
    )
  );
  delay_ = ranges::clamp(target, delay_ - max_fall, delay_ + max_rise);
}

auto FramePacer::dynamic_delay() const -> chrono::nanoseconds {
  if (config_.uncapped || !config_.frame_delay || config_.fast_mode || config_.pseudo_slow != 1 || !count_) return {};
  return delay_;
}

auto FramePacer::begin_frame() -> void { begin_at(now()); }

auto FramePacer::begin_at(chrono::nanoseconds now) -> void {
  // Beyond the maximum skip budget there is no useful debt to recover.
  auto const stall_period =
    config_.fast_mode && config_.display_hz >= 10 ? ranges::max(period_, hz_period(config_.display_hz)) : period_;
  auto const anchor = config_.external_clock ? last_slot_.value_or(now) : origin_;
  if ((config_.external_clock || anchor.count()) && now - anchor > 21 * stall_period) reset_deadline();
  start_ = now;
  if (!origin_.count()) origin_ = now - dynamic_delay();
}

auto FramePacer::correction(chrono::nanoseconds target, VBlankSample sample, chrono::nanoseconds now)
  -> chrono::nanoseconds {
  auto const refresh = sample.refresh;
  if (
    config_.uncapped
    || config_.fast_mode
    || config_.pseudo_slow != 1
    || sample.variable
    || refresh < min_refresh
    || refresh > max_refresh
    || sample.time <= chrono::nanoseconds::zero()
    || sample.time > now + refresh
    || now - sample.time > 3 * refresh
  )
    return {};
  auto const multiple = (period_ + refresh / 2) / refresh;
  auto const drift    = multiple * refresh - period_;
  auto const divisor  = (refresh + period_ / 2) / period_;
  auto const divided  = divisor >= 2 && chrono::abs(refresh - divisor * period_) <= divisor * period_ / cadence_precision;
  auto const on_grid  = divided || (multiple >= 1 && chrono::abs(drift) <= period_ / cadence_precision);
  auto const phase    = [&](chrono::nanoseconds delta) {
    auto const remainder = delta % refresh;
    return remainder > refresh / 2 ? remainder - refresh : remainder < -refresh / 2 ? remainder + refresh : remainder;
  };
  // A changing cadence cannot redefine the script clock. Align only once.
  auto const unstable = previous_.refresh.count()
                     && (chrono::abs(previous_.refresh - refresh) > refresh / 100
                         || chrono::abs(phase(sample.time - previous_.time)) > refresh / 50);
  previous_           = sample;
  if (!on_grid || unstable) return {};
  auto const initial = !anchored_;
  anchored_          = true;
  auto error         = phase(sample.time - target);
  if (divided) {
    // Subdivide the whole refresh, retaining the fractional ns at odd periods.
    auto const offset  = ((target - sample.time) % refresh + refresh) % refresh;
    auto const nearest = (offset * divisor + refresh / 2) / refresh;
    error              = nearest * refresh / divisor - offset;
  }
  auto const limit = ranges::min(chrono::nanoseconds{vblank_clamp}, period_ / 50);
  if (initial) return error;
  return ranges::clamp(error, -limit, limit);
}

auto FramePacer::present_throttled(PresentQuery query) const noexcept -> bool {
  auto const hz = query.fast_mode ? (query.tick_hz > 0 ? query.tick_hz : config_.fast_hz)
                                  : (query.tick_hz > 0 ? query.tick_hz : config_.tick_hz) * config_.pseudo_slow;
  return query.display_hz >= 10 && query.display_hz < hz - hz / cadence_precision;
}

auto FramePacer::present_due(double display_hz, bool rendered) noexcept -> bool {
  if (config_.external_clock && !config_.uncapped) return rendered;
  if (!present_throttled({display_hz, config_.fast_mode ? config_.fast_hz : config_.tick_hz, config_.fast_mode})) {
    credit_ = {};
    due_    = false;
    return rendered;
  }
  auto const refresh  = hz_period(display_hz);
  auto const divisor  = (refresh + period_ / 2) / period_;
  auto const divided  = divisor >= 2 && chrono::abs(refresh - divisor * period_) <= divisor * period_ / cadence_precision;
  auto const interval = divided ? divisor * period_ : refresh;
  // Keep at most one missed presentation when Woo skips drawing a tick.
  credit_            += period_;
  if (credit_ >= interval) {
    credit_ %= interval;
    due_     = true;
  }
  if (!rendered || !due_) return false;
  due_ = false;
  return true;
}

auto FramePacer::end_frame(chrono::nanoseconds present, bool sync, bool rendered) -> chrono::nanoseconds {
  auto const end   = now();
  auto const align = sync && !config_.uncapped && !config_.fast_mode && config_.pseudo_slow == 1;
  return finish_at(end, present, align ? clock_.vblank() : VBlankSample{}, rendered);
}

auto FramePacer::finish_at(chrono::nanoseconds end, chrono::nanoseconds present, VBlankSample sample, bool rendered)
  -> chrono::nanoseconds {
  auto const elapsed = ranges::max(chrono::nanoseconds::zero(), end - start_);
  auto const stall_period =
    config_.fast_mode && config_.display_hz >= 10 ? ranges::max(period_, hz_period(config_.display_hz)) : period_;
  if (elapsed > 21 * stall_period) {
    // The clock stopped between begin and present. Never turn this gap into work or skipped ticks.
    reset_deadline();
    origin_ = end + period_;
    return config_.uncapped || config_.external_clock ? end : origin_;
  }
  if (rendered || (!split_ && !config_.external_clock))
    work_ = elapsed - ranges::clamp(present, chrono::nanoseconds::zero(), elapsed);
  if (rendered) record_work(work_);
  if (config_.uncapped || config_.external_clock) return end;
  // Apply the delay as a phase offset, never as an extra wait on every tick.
  origin_             += period_;
  bool const acquiring = !anchored_;
  origin_             += correction(origin_, sample, end);
  if (acquiring && anchored_) {
    // A blocking Present may have crossed several edges. Keep the first usable
    // deadline, including an edge exactly at completion, without adding a tick.
    auto const refresh  = sample.refresh;
    auto const divisor  = (refresh + period_ / 2) / period_;
    auto const divided  = divisor >= 2 && chrono::abs(refresh - divisor * period_) <= divisor * period_ / cadence_precision;
    auto const multiple = ranges::max(std::int64_t{1}, (period_ + refresh / 2) / refresh);
    auto const step     = divided ? refresh / divisor : multiple * refresh;
    auto const delay    = dynamic_delay();
    auto const phase    = (origin_ + delay - end) % step;
    origin_             = end + (phase.count() < 0 ? phase + step : phase) - delay;
  }
  origin_ = ranges::max(origin_, end - 2 * period_);
  return origin_ + dynamic_delay();
}

auto display_rate(DisplayQuery query) -> DisplayRate {
  auto const [tick_hz, display_id] = query;
  double hz                        = 60;
  if (SDL_WasInit(sdl::init_video)) {
    auto const id = display_id ? display_id : SDL_GetPrimaryDisplay();
    if (auto const* mode = id ? SDL_GetCurrentDisplayMode(id) : nullptr; mode && mode->refresh_rate > 0)
      hz = mode->refresh_rate;
  }
  return {hz, hz / (tick_hz > 0 ? tick_hz : 60)};
}
}  // namespace engine::platform
