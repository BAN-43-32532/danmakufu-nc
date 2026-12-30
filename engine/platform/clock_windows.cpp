module;
#include <version>
#include <dwmapi.h>
#include <windows.h>

module dnc.engine.platform;
import std;
import dnc.vendor.sdl;

namespace engine::platform {
namespace {
constexpr std::int64_t                  high_res_spin_margin_ns = 700'000;
constexpr std::int64_t                  low_res_spin_margin_ns  = 2'000'000;
constexpr std::int64_t                  low_res_yield_margin_ns = 500'000;
[[maybe_unused]] constexpr std::int64_t timer_wait_slack_ms     = 20;

inline auto cpu_relax() noexcept -> void { __builtin_ia32_pause(); }
}  // namespace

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
}

auto FrameClock::sleep_until(std::int64_t deadline_ns) const -> void {
  if (deadline_ns <= 0) return;
  auto const spin_margin = high_resolution_ ? high_res_spin_margin_ns : low_res_spin_margin_ns;
  auto const remaining   = deadline_ns - now_ns();
  auto const bulk        = remaining - spin_margin;
  if (bulk >= 100) {
    LARGE_INTEGER due{};
    due.QuadPart = -(bulk / 100);
    if (timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, false)) {
      auto const timeout_ms = high_resolution_ ? INFINITE : static_cast<DWORD>(bulk / 1'000'000 + timer_wait_slack_ms);
      WaitForSingleObject(timer_, timeout_ms);
    } else if (bulk >= 1'000'000) {
      std::this_thread::sleep_for(std::chrono::nanoseconds(bulk));
    }
  }
  if (!high_resolution_) {
    while (deadline_ns - now_ns() > low_res_yield_margin_ns) std::this_thread::yield();
  }
  while (now_ns() < deadline_ns) cpu_relax();
}
}  // namespace engine::platform
