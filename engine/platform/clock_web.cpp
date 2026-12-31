module;

module dnc.engine.platform;
import std;
import dnc.vendor.clock;
import dnc.vendor.sdl;

namespace engine::platform {
namespace chrono = std::chrono;
FrameClock::FrameClock() {
  frequency_       = 1'000'000'000;
  high_resolution_ = true;
}

FrameClock::~FrameClock() {}

auto FrameClock::now() const -> chrono::nanoseconds { return chrono::nanoseconds{system_clock::now()}; }

auto FrameClock::vblank() -> VBlankSample { return {}; }

// SDL schedules the next browser callback.
auto FrameClock::sleep_until(chrono::nanoseconds) const -> void {}
}  // namespace engine::platform
