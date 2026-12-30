module dnc.engine.platform;
import std;
import dnc.vendor.clock;
import dnc.engine.platform.target;

namespace engine::platform {
namespace {
// Keep the measured high resolution guard interval. Sleep until the last
// 700 microseconds, then poll without yielding the time slice on x86.
namespace chrono           = std::chrono;
constexpr auto spin_margin = chrono::microseconds{700};

inline auto cpu_relax() noexcept -> void {
  if constexpr (target::x86) __asm__ volatile("pause");
  else std::this_thread::yield();
}
}  // namespace

FrameClock::FrameClock() {
  frequency_       = 1'000'000'000;
  high_resolution_ = true;
}

FrameClock::~FrameClock() = default;

auto FrameClock::now_ns() const -> std::int64_t { return system_clock::now(); }

auto FrameClock::vblank() -> VBlankSample { return {}; }

auto FrameClock::sleep_until(std::int64_t deadline_ns) const -> void {
  if (deadline_ns <= 0) return;
  auto const wake = deadline_ns - chrono::duration_cast<chrono::nanoseconds>(spin_margin).count();
  if (wake > now_ns()) system_clock::sleep_until(wake);
  while (now_ns() < deadline_ns) cpu_relax();
}
}  // namespace engine::platform
