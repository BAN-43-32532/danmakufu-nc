module;
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <dwmapi.h>
#include <expected>
#include <immintrin.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>
#include <windows.h>

module dnh.engine.platform;

namespace engine::platform {
FrameClock::FrameClock() {
  LARGE_INTEGER frequency{};
  QueryPerformanceFrequency(&frequency);
  frequency_ = frequency.QuadPart;
  timer_ =
    CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE);
  high_resolution_ = timer_ != nullptr;
  if (!timer_) timer_ = CreateWaitableTimerW(nullptr, false, nullptr);
}

FrameClock::~FrameClock() {
  if (timer_) CloseHandle(timer_);
  if (dwm_) FreeLibrary(static_cast<HMODULE>(dwm_));
}

auto FrameClock::now_ns() const -> std::int64_t {
  LARGE_INTEGER counter{};
  QueryPerformanceCounter(&counter);
  constexpr std::int64_t second = 1'000'000'000;
  return counter.QuadPart / frequency_ * second + counter.QuadPart % frequency_ * second / frequency_;
}

auto FrameClock::vblank() -> VBlankSample {
  if (!queried_) {
    dwm_     = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    queried_ = true;
  }
  if (!dwm_) return {};
  auto const      proc  = GetProcAddress(static_cast<HMODULE>(dwm_), "DwmGetCompositionTimingInfo");
  auto const      query = reinterpret_cast<decltype(&DwmGetCompositionTimingInfo)>(reinterpret_cast<void (*)()>(proc));
  DWM_TIMING_INFO info{};
  info.cbSize = sizeof(info);
  if (!query || FAILED(query(nullptr, &info))) return {};
  auto const convert = [&](std::int64_t ticks) {
    constexpr std::int64_t second = 1'000'000'000;
    return ticks / frequency_ * second + ticks % frequency_ * second / frequency_;
  };
  return {
    convert(static_cast<std::int64_t>(info.qpcVBlank)), convert(static_cast<std::int64_t>(info.qpcRefreshPeriod))
  };
}

auto FrameClock::sleep_until(std::int64_t deadline_ns) const -> void {
  if (deadline_ns <= 0) return;
  auto const remaining = deadline_ns - now_ns();
  auto const bulk      = remaining - (high_resolution_ ? 700'000 : 16'000'000);
  if (bulk >= 100) {
    LARGE_INTEGER due{};
    due.QuadPart = -(bulk / 100);
    if (timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, false)) {
      WaitForSingleObject(timer_, INFINITE);
    } else if (remaining > 16'000'000) {
      Sleep(static_cast<DWORD>((remaining - 16'000'000) / 1'000'000));
    }
  }
  while (now_ns() < deadline_ns) _mm_pause();
}

auto FramePacer::configure(Pacing config) -> status {
  auto const hz = config.fast_mode ? config.fast_hz : config.tick_hz * config.pseudo_slow;
  if (
    !(config.tick_hz > 0 && config.pseudo_slow > 0 && config.fast_hz > 0 && hz >= 0.001 && hz <= 1e9)
    || config.safety_margin_ns < 0
  )
    return std::unexpected(error::invalid_argument);
  auto const period = std::llround(1e9 / hz);
  if (
    period != period_
    || config.uncapped != config_.uncapped
    || config.frame_delay != config_.frame_delay
    || config.fast_mode != config_.fast_mode
  ) {
    reset_deadline();
    samples_.fill(0);
    count_ = cursor_ = 0;
    p99_             = 0;
  }
  period_ = period;
  config_ = config;
  return {};
}

auto FramePacer::record_work(std::int64_t work_and_render_ns) -> void {
  samples_[cursor_] = std::max<std::int64_t>(0, work_and_render_ns);
  cursor_           = (cursor_ + 1) % samples_.size();
  count_            = std::min(count_ + 1, samples_.size());
  auto       sorted = samples_;
  auto const rank   = static_cast<std::ptrdiff_t>((99 * count_ - 1) / 100);
  auto const nth    = sorted.begin() + rank;
  std::nth_element(sorted.begin(), nth, sorted.begin() + static_cast<std::ptrdiff_t>(count_));
  p99_ = *nth;
}

auto FramePacer::dynamic_delay_ns() const -> std::int64_t {
  if (config_.uncapped || !config_.frame_delay || !count_ || p99_ >= period_) return 0;
  return std::max<std::int64_t>(0, period_ - p99_ - config_.safety_margin_ns);
}

auto FramePacer::begin_frame() -> void { begin_at(now_ns()); }

auto FramePacer::begin_at(std::int64_t now) -> void {
  start_ = now;
  // Discard time spent suspended, but keep bounded render debt for skip frames.
  if (!origin_ || start_ - origin_ > 21 * period_) origin_ = start_ - dynamic_delay_ns();
}

auto FramePacer::correction(std::int64_t target, VBlankSample sample, std::int64_t now) -> std::int64_t {
  auto const refresh = sample.refresh_ns;
  if (
    config_.uncapped
    || config_.fast_mode
    || config_.pseudo_slow != 1
    || refresh < 500'000
    || refresh > 100'000'000
    || sample.time_ns <= 0
    || sample.time_ns > now + refresh
    || now - sample.time_ns > 3 * refresh
  )
    return 0;
  auto const multiple = (period_ + refresh / 2) / refresh;
  auto const drift    = multiple * refresh - period_;
  auto const divisor  = (refresh + period_ / 2) / period_;
  auto const divided  = divisor >= 2 && std::abs(refresh - divisor * period_) <= divisor * period_ / 100;
  auto const on_grid  = divided || (multiple >= 1 && std::abs(drift) <= period_ / 100);
  auto const phase    = [&](std::int64_t delta) {
    auto const remainder = delta % refresh;
    return remainder > refresh / 2 ? remainder - refresh : remainder < -refresh / 2 ? remainder + refresh : remainder;
  };
  // A changing cadence cannot redefine the script clock. Align only once.
  auto const unstable = previous_.refresh_ns
                     && (std::abs(previous_.refresh_ns - refresh) > refresh / 100
                         || std::abs(phase(sample.time_ns - previous_.time_ns)) > refresh / 50);
  previous_           = sample;
  if (anchored_ && (!on_grid || sample.variable || unstable)) return 0;
  anchored_           = true;
  auto const limit    = std::min<std::int64_t>(250'000, period_ / 50);
  auto       error_ns = phase(sample.time_ns - target);
  if (divided && !sample.variable) {
    // Subdivide the whole refresh, retaining the fractional ns at odd periods.
    auto const offset  = ((target - sample.time_ns) % refresh + refresh) % refresh;
    auto const nearest = (offset * divisor + refresh / 2) / refresh;
    error_ns           = nearest * refresh / divisor - offset;
  }
  return std::clamp(error_ns, -limit, limit);
}

auto FramePacer::present_due(double display_hz, bool rendered) noexcept -> bool {
  auto const hz = config_.tick_hz * config_.pseudo_slow;
  if (!(display_hz >= 10 && display_hz < hz * .98) || config_.fast_mode) {
    credit_ = 0;
    due_    = false;
    return rendered;
  }
  auto const refresh  = std::llround(1e9 / display_hz);
  auto const divisor  = (refresh + period_ / 2) / period_;
  auto const divided  = divisor >= 2 && std::abs(refresh - divisor * period_) <= divisor * period_ / 100;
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

auto FramePacer::end_frame(std::int64_t present_ns, bool sync) -> std::int64_t {
  auto const end   = now_ns();
  auto const align = sync && !config_.uncapped && !config_.fast_mode && config_.pseudo_slow == 1;
  return finish_at(end, present_ns, align ? clock_.vblank() : VBlankSample{});
}

auto FramePacer::finish_at(std::int64_t end, std::int64_t present_ns, VBlankSample sample) -> std::int64_t {
  auto const elapsed = std::max<std::int64_t>(0, end - start_);
  work_              = elapsed - std::clamp<std::int64_t>(present_ns, 0, elapsed);
  auto const first   = count_ == 0;
  record_work(work_);
  if (config_.uncapped) return end;
  // Apply the delay as a phase offset, never as an extra wait on every tick.
  if (first) origin_ -= dynamic_delay_ns();
  origin_ += period_;
  origin_ += correction(origin_ + period_, sample, end);
  origin_  = std::max(origin_, end - 20 * period_);
  return origin_ + dynamic_delay_ns();
}

auto display_rate(DisplayQuery query) -> DisplayRate {
  auto const [tick_hz, display_id] = query;
  double hz                        = 60;
  if (SDL_WasInit(SDL_INIT_VIDEO)) {
    auto const id = display_id ? display_id : SDL_GetPrimaryDisplay();
    if (auto const* mode = id ? SDL_GetCurrentDisplayMode(id) : nullptr; mode && mode->refresh_rate > 0)
      hz = mode->refresh_rate;
  }
  return {hz, hz / (tick_hz > 0 ? tick_hz : 60)};
}
}  // namespace engine::platform
