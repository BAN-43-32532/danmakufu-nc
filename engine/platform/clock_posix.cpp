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

auto FrameClock::now() const -> chrono::nanoseconds { return chrono::nanoseconds{system_clock::now()}; }

auto FrameClock::vblank() -> VBlankSample { return {}; }

auto FrameClock::sleep_until(chrono::nanoseconds deadline) const -> void {
  if (deadline <= chrono::nanoseconds::zero()) return;
  auto const wake = deadline - spin_margin;
  if (wake > now()) system_clock::sleep_until(wake.count());
  while (now() < deadline) cpu_relax();
}
}  // namespace engine::platform
