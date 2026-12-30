module;

module dnc.engine.platform;
import std;
import dnc.vendor.clock;
import dnc.vendor.sdl;

namespace engine::platform {
FrameClock::FrameClock() {
  frequency_       = 1'000'000'000;
  high_resolution_ = true;
}

FrameClock::~FrameClock() {}

auto FrameClock::now_ns() const -> std::int64_t { return system_clock::now(); }

auto FrameClock::vblank() -> VBlankSample { return {}; }

// SDL schedules the next browser callback.
auto FrameClock::sleep_until(std::int64_t) const -> void {}
}  // namespace engine::platform
