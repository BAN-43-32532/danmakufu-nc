module;
#include <version>
#include <dwmapi.h>
#include <windows.h>

module dnc.engine.platform;
import std;
import dnc.vendor.sdl;

namespace engine::platform {
namespace chrono = std::chrono;
namespace {
constexpr auto                  high_res_spin_margin = chrono::microseconds{700};
constexpr auto                  low_res_spin_margin  = chrono::milliseconds{2};
constexpr auto                  low_res_yield_margin = chrono::microseconds{500};
[[maybe_unused]] constexpr auto timer_wait_slack     = chrono::milliseconds{20};
constexpr auto                  waitable_timer_unit  = chrono::nanoseconds{100};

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

auto FrameClock::now() const -> chrono::nanoseconds {
  LARGE_INTEGER counter{};
  QueryPerformanceCounter(&counter);
  constexpr std::int64_t second = chrono::nanoseconds{chrono::seconds{1}}.count();
  return chrono::nanoseconds{
    counter.QuadPart / frequency_ * second + counter.QuadPart % frequency_ * second / frequency_
  };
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
    constexpr std::int64_t second = chrono::nanoseconds{chrono::seconds{1}}.count();
    return chrono::nanoseconds{ticks / frequency_ * second + ticks % frequency_ * second / frequency_};
  };
  return {
    convert(static_cast<std::int64_t>(info.qpcVBlank)), convert(static_cast<std::int64_t>(info.qpcRefreshPeriod))
  };
}

auto FrameClock::sleep_until(chrono::nanoseconds deadline) const -> void {
  if (deadline <= chrono::nanoseconds::zero()) return;
  auto const spin_margin = high_resolution_ ? high_res_spin_margin : low_res_spin_margin;
  auto const remaining   = deadline - now();
  auto const bulk        = remaining - spin_margin;
  if (bulk >= waitable_timer_unit) {
    LARGE_INTEGER due{};
    due.QuadPart = -(bulk / waitable_timer_unit);
    if (timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, false)) {
      auto const timeout_ms =
        high_resolution_
          ? INFINITE
          : static_cast<DWORD>((chrono::duration_cast<chrono::milliseconds>(bulk) + timer_wait_slack).count());
      WaitForSingleObject(timer_, timeout_ms);
    } else if (bulk >= chrono::milliseconds{1}) {
      std::this_thread::sleep_for(bulk);
    }
  }
  if (!high_resolution_) {
    while (deadline - now() > low_res_yield_margin) std::this_thread::yield();
  }
  while (now() < deadline) cpu_relax();
}
}  // namespace engine::platform
