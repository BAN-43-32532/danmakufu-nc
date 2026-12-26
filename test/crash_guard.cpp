import dnc.engine.platform;

namespace {
struct CrashGuard {
  CrashGuard() { engine::platform::install_crash_guard(); }
};
CrashGuard const guard{};
}  // namespace
