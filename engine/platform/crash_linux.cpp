module dnc.engine.platform;
import dnc.vendor.clock;

namespace engine::platform {
auto install_crash_guard() noexcept -> void { system_clock::install_crash_guard(); }
}  // namespace engine::platform
