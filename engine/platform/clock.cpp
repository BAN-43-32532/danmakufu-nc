module;
#include <algorithm>
#include <cmath>
#include <cstdint>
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
}

auto FrameClock::now_ns() const -> std::int64_t {
  LARGE_INTEGER counter{};
  QueryPerformanceCounter(&counter);
  constexpr std::int64_t second = 1'000'000'000;
  return counter.QuadPart / frequency_ * second + counter.QuadPart % frequency_ * second / frequency_;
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
    origin_ = 0;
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

auto FramePacer::begin_frame() -> void {
  start_ = now_ns();
  // Discard time spent suspended, but keep bounded render debt for skip frames.
  if (!origin_ || start_ - origin_ > 21 * period_) origin_ = start_ - dynamic_delay_ns();
}

auto FramePacer::end_frame() -> std::int64_t {
  auto const end   = now_ns();
  work_            = end - start_;
  auto const first = count_ == 0;
  record_work(work_);
  if (config_.uncapped) return end;
  // Apply the delay as a phase offset, never as an extra wait on every tick.
  if (first) origin_ -= dynamic_delay_ns();
  origin_ += period_;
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
