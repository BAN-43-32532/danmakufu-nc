module;
#ifdef _WIN32
#  include <version>
#  include <dwmapi.h>
#  include <windows.h>
#endif

module dnc.engine.platform;
import std;
#ifndef _WIN32
import dnc.vendor.clock;
#endif
import dnc.vendor.sdl;

namespace engine::platform {
namespace {
constexpr std::int64_t                  high_res_spin_margin_ns = 700'000;
constexpr std::int64_t                  low_res_spin_margin_ns  = 2'000'000;
constexpr std::int64_t                  low_res_yield_margin_ns = 500'000;
[[maybe_unused]] constexpr std::int64_t timer_wait_slack_ms     = 20;
constexpr std::int64_t                  vblank_clamp_ns         = 250'000;
constexpr std::int64_t                  min_refresh_ns          = 500'000;
constexpr std::int64_t                  max_refresh_ns          = 100'000'000;

// Match fractional video standards (e.g. 59.94/60) without locking a requested
// 61 or 121 Hz logic clock to a 60 Hz display.
constexpr std::int64_t cadence_precision = 500;

inline auto cpu_relax() noexcept -> void {
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
  __builtin_ia32_pause();
#elif defined(__aarch64__) || defined(_M_ARM64)
  asm volatile("yield" ::: "memory");
#else
  std::this_thread::yield();
#endif
}
}  // namespace

FrameClock::FrameClock() {
#ifdef _WIN32
  LARGE_INTEGER frequency{};
  QueryPerformanceFrequency(&frequency);
  frequency_ = frequency.QuadPart;
  timer_ =
    CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE);
  high_resolution_ = timer_ != nullptr;
  if (!timer_) timer_ = CreateWaitableTimerW(nullptr, false, nullptr);
#else
  frequency_       = 1'000'000'000;
  high_resolution_ = true;
#endif
}

FrameClock::~FrameClock() {
#ifdef _WIN32
  if (timer_) CloseHandle(timer_);
  if (dwm_) FreeLibrary(static_cast<HMODULE>(dwm_));
#endif
}

auto FrameClock::now_ns() const -> std::int64_t {
#ifdef _WIN32
  LARGE_INTEGER counter{};
  QueryPerformanceCounter(&counter);
  constexpr std::int64_t second = 1'000'000'000;
  return counter.QuadPart / frequency_ * second + counter.QuadPart % frequency_ * second / frequency_;
#else
  return system_clock::now();
#endif
}

auto FrameClock::vblank() -> VBlankSample {
#ifdef _WIN32
  if (!queried_) {
    dwm_ = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (dwm_)
      dwm_query_ =
        reinterpret_cast<void (*)()>(GetProcAddress(static_cast<HMODULE>(dwm_), "DwmGetCompositionTimingInfo"));
    queried_ = true;
  }
  auto const query = reinterpret_cast<decltype(&DwmGetCompositionTimingInfo)>(dwm_query_);
  if (!query) return {};
  DWM_TIMING_INFO info{};
  info.cbSize = sizeof(info);
  if (FAILED(query(nullptr, &info))) return {};
  auto const convert = [&](std::int64_t ticks) {
    constexpr std::int64_t second = 1'000'000'000;
    return ticks / frequency_ * second + ticks % frequency_ * second / frequency_;
  };
  return {
    convert(static_cast<std::int64_t>(info.qpcVBlank)), convert(static_cast<std::int64_t>(info.qpcRefreshPeriod))
  };
#else
  return {};
#endif
}

auto FrameClock::sleep_until(std::int64_t deadline_ns) const -> void {
#ifdef __EMSCRIPTEN__
  // The browser schedules the next SDL callback. Never spin through a paint slot.
  return;
#endif
  if (deadline_ns <= 0) return;
  auto const spin_margin = high_resolution_ ? high_res_spin_margin_ns : low_res_spin_margin_ns;
  auto const remaining   = deadline_ns - now_ns();
  auto const bulk        = remaining - spin_margin;
  if (bulk >= 100) {
#ifdef _WIN32
    LARGE_INTEGER due{};
    due.QuadPart = -(bulk / 100);
    if (timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, false)) {
      auto const timeout_ms = high_resolution_ ? INFINITE : static_cast<DWORD>(bulk / 1'000'000 + timer_wait_slack_ms);
      WaitForSingleObject(timer_, timeout_ms);
    } else if (bulk >= 1'000'000) {
      std::this_thread::sleep_for(std::chrono::nanoseconds(bulk));
    }
#elif defined(__linux__)
    system_clock::sleep_until(deadline_ns - spin_margin);
#endif
  }
  if (!high_resolution_) {
    while (deadline_ns - now_ns() > low_res_yield_margin_ns) std::this_thread::yield();
  }
  while (now_ns() < deadline_ns) cpu_relax();
}

auto FramePacer::configure(Pacing config) -> status {
  auto const hz = config.fast_mode ? config.fast_hz : config.tick_hz * config.pseudo_slow;
  if (
    !std::isfinite(config.tick_hz)
    || !std::isfinite(config.pseudo_slow)
    || !std::isfinite(config.fast_hz)
    || !std::isfinite(config.policy.delay_cap_ratio)
    || !std::isfinite(config.policy.rise_ratio)
    || !std::isfinite(config.policy.fall_ratio)
    || !(config.tick_hz > 0 && config.pseudo_slow > 0 && config.fast_hz > 0 && hz >= 0.001 && hz <= 1e9)
    || config.safety_margin_ns < 0
    || config.policy.delay_cap_ratio < 0.0
    || config.policy.delay_cap_ratio > 1.0
    || config.policy.rise_ratio <= 0.0
    || config.policy.rise_ratio > 1.0
    || config.policy.fall_ratio < config.policy.rise_ratio
    || config.policy.fall_ratio > 1.0
  )
    return std::unexpected(error::invalid_argument);
  if (!std::isfinite(config.display_hz) || config.display_hz < 0 || config.display_hz > 1e9)
    return std::unexpected(error::invalid_argument);
  bool const split            = !config.external_clock
                             && config.high_refresh
                             && !config.fast_mode
                             && !config.uncapped
                             && config.display_hz > hz + 1.;
  auto const period           = std::llround(1e9 / (split ? config.display_hz : hz));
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
    delay_ = std::ranges::min(delay_, target_delay_ns());
  }
  return {};
}

auto FramePacer::recover_heavy_step(std::int64_t elapsed_ns) noexcept -> bool {
  if (
    config_.external_clock
    || config_.fast_mode
    || config_.uncapped
    || static_cast<double>(elapsed_ns) * config_.tick_hz * config_.pseudo_slow <= 2e9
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
  phase_           += static_cast<double>(start_ - *last) * (hz / 1e9);
  // A rounded nanosecond timestamp can land just below an exact tick boundary.
  auto const whole  = std::ranges::max(0., std::floor(phase_ + hz / 1e9));
  phase_           -= whole;
  // Fast forward can request 1200 Hz even on a 30 Hz browser. Drop excess debt.
  auto const budget = config_.fast_mode ? 64. : 8.;
  return {
    .logic_steps = static_cast<unsigned>(std::ranges::min(whole, budget)), .alpha = std::ranges::clamp(phase_, 0., 1.)
  };
}

auto FramePacer::target_delay_ns() const -> std::int64_t {
  if (
    config_.uncapped
    || !config_.frame_delay
    || config_.fast_mode
    || config_.pseudo_slow != 1
    || !count_
    || p99_ >= period_
  )
    return 0;
  auto const max_delay =
    static_cast<std::int64_t>(std::llround(static_cast<double>(period_) * config_.policy.delay_cap_ratio));
  return std::ranges::clamp(period_ - p99_ - config_.safety_margin_ns, std::int64_t{0}, max_delay);
}

auto FramePacer::record_work(std::int64_t work_and_render_ns) -> void {
  if (config_.fast_mode || config_.pseudo_slow != 1) return;
  auto const warming = warmup_ != 0;
  if (warming) {
    --warmup_;
    if (warmup_ >= warmup_frames - 2) return;  // Ignore both wake-up samples.
  }
  samples_[cursor_] = std::ranges::max(std::int64_t{0}, work_and_render_ns);
  cursor_           = (cursor_ + 1) % samples_.size();
  count_            = std::ranges::min(count_ + 1, samples_.size());
  p99_              = pacing::p99(samples_, count_);
  auto const target = target_delay_ns();
  if (warming) return;
  auto const max_rise = std::ranges::max(
    std::int64_t{1}, static_cast<std::int64_t>(std::llround(static_cast<double>(period_) * config_.policy.rise_ratio))
  );
  auto const max_fall = std::ranges::max(
    max_rise, static_cast<std::int64_t>(std::llround(static_cast<double>(period_) * config_.policy.fall_ratio))
  );
  delay_ = std::ranges::clamp(target, delay_ - max_fall, delay_ + max_rise);
}

auto FramePacer::dynamic_delay_ns() const -> std::int64_t {
  if (config_.uncapped || !config_.frame_delay || config_.fast_mode || config_.pseudo_slow != 1 || !count_) return 0;
  return delay_;
}

auto FramePacer::begin_frame() -> void { begin_at(now_ns()); }

auto FramePacer::begin_at(std::int64_t now) -> void {
  // Beyond the maximum skip budget there is no useful debt to recover.
  auto const stall_period =
    config_.fast_mode && config_.display_hz >= 10
      ? std::ranges::max(period_, static_cast<std::int64_t>(std::llround(1e9 / config_.display_hz)))
      : period_;
  auto const anchor = config_.external_clock ? last_slot_.value_or(now) : origin_;
  if ((config_.external_clock || anchor) && now - anchor > 21 * stall_period) reset_deadline();
  start_ = now;
  if (!origin_) origin_ = now - dynamic_delay_ns();
}

auto FramePacer::correction(std::int64_t target, VBlankSample sample, std::int64_t now) -> std::int64_t {
  auto const refresh = sample.refresh_ns;
  if (
    config_.uncapped
    || config_.fast_mode
    || config_.pseudo_slow != 1
    || sample.variable
    || refresh < min_refresh_ns
    || refresh > max_refresh_ns
    || sample.time_ns <= 0
    || sample.time_ns > now + refresh
    || now - sample.time_ns > 3 * refresh
  )
    return 0;
  auto const multiple = (period_ + refresh / 2) / refresh;
  auto const drift    = multiple * refresh - period_;
  auto const divisor  = (refresh + period_ / 2) / period_;
  auto const divided  = divisor >= 2 && std::abs(refresh - divisor * period_) <= divisor * period_ / cadence_precision;
  auto const on_grid  = divided || (multiple >= 1 && std::abs(drift) <= period_ / cadence_precision);
  auto const phase    = [&](std::int64_t delta) {
    auto const remainder = delta % refresh;
    return remainder > refresh / 2 ? remainder - refresh : remainder < -refresh / 2 ? remainder + refresh : remainder;
  };
  // A changing cadence cannot redefine the script clock. Align only once.
  auto const unstable = previous_.refresh_ns
                     && (std::abs(previous_.refresh_ns - refresh) > refresh / 100
                         || std::abs(phase(sample.time_ns - previous_.time_ns)) > refresh / 50);
  previous_           = sample;
  if (!on_grid || unstable) return 0;
  auto const initial = !anchored_;
  anchored_          = true;
  auto error_ns      = phase(sample.time_ns - target);
  if (divided) {
    // Subdivide the whole refresh, retaining the fractional ns at odd periods.
    auto const offset  = ((target - sample.time_ns) % refresh + refresh) % refresh;
    auto const nearest = (offset * divisor + refresh / 2) / refresh;
    error_ns           = nearest * refresh / divisor - offset;
  }
  auto const limit = std::ranges::min(vblank_clamp_ns, period_ / 50);
  if (initial) return error_ns;
  return std::ranges::clamp(error_ns, -limit, limit);
}

auto FramePacer::present_throttled(PresentQuery query) const noexcept -> bool {
  auto const hz = query.fast_mode ? (query.tick_hz > 0 ? query.tick_hz : config_.fast_hz)
                                  : (query.tick_hz > 0 ? query.tick_hz : config_.tick_hz) * config_.pseudo_slow;
  return query.display_hz >= 10 && query.display_hz < hz - hz / cadence_precision;
}

auto FramePacer::present_due(double display_hz, bool rendered) noexcept -> bool {
  if (config_.external_clock && !config_.uncapped) return rendered;
  if (!present_throttled({display_hz, config_.fast_mode ? config_.fast_hz : config_.tick_hz, config_.fast_mode})) {
    credit_ = 0;
    due_    = false;
    return rendered;
  }
  auto const refresh  = std::llround(1e9 / display_hz);
  auto const divisor  = (refresh + period_ / 2) / period_;
  auto const divided  = divisor >= 2 && std::abs(refresh - divisor * period_) <= divisor * period_ / cadence_precision;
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

auto FramePacer::end_frame(std::int64_t present_ns, bool sync, bool rendered) -> std::int64_t {
  auto const end   = now_ns();
  auto const align = sync && !config_.uncapped && !config_.fast_mode && config_.pseudo_slow == 1;
  return finish_at(end, present_ns, align ? clock_.vblank() : VBlankSample{}, rendered);
}

auto FramePacer::finish_at(std::int64_t end, std::int64_t present_ns, VBlankSample sample, bool rendered)
  -> std::int64_t {
  auto const elapsed = std::ranges::max(std::int64_t{0}, end - start_);
  auto const stall_period =
    config_.fast_mode && config_.display_hz >= 10
      ? std::ranges::max(period_, static_cast<std::int64_t>(std::llround(1e9 / config_.display_hz)))
      : period_;
  if (elapsed > 21 * stall_period) {
    // The clock stopped between begin and present. Never turn this gap into work or skipped ticks.
    reset_deadline();
    origin_ = end + period_;
    return config_.uncapped || config_.external_clock ? end : origin_;
  }
  if (rendered || (!split_ && !config_.external_clock))
    work_ = elapsed - std::ranges::clamp(present_ns, std::int64_t{0}, elapsed);
  if (rendered) record_work(work_);
  if (config_.uncapped || config_.external_clock) return end;
  // Apply the delay as a phase offset, never as an extra wait on every tick.
  origin_             += period_;
  bool const acquiring = !anchored_;
  origin_             += correction(origin_, sample, end);
  if (acquiring && anchored_) {
    // A blocking Present may have crossed several edges. Keep the first usable
    // deadline, including an edge exactly at completion, without adding a tick.
    auto const refresh = sample.refresh_ns;
    auto const divisor = (refresh + period_ / 2) / period_;
    auto const divided = divisor >= 2 && std::abs(refresh - divisor * period_) <= divisor * period_ / cadence_precision;
    auto const multiple = std::ranges::max(std::int64_t{1}, (period_ + refresh / 2) / refresh);
    auto const step     = divided ? refresh / divisor : multiple * refresh;
    auto const delay    = dynamic_delay_ns();
    auto const phase    = (origin_ + delay - end) % step;
    origin_             = end + (phase < 0 ? phase + step : phase) - delay;
  }
  origin_ = std::ranges::max(origin_, end - 2 * period_);
  return origin_ + dynamic_delay_ns();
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
