module;
#if defined(__GNUC__) && !defined(__clang__)
#  include <array>
#  include <cstdint>
#  include <string_view>
#endif
#ifdef __EMSCRIPTEN__
#  include <emscripten/emscripten.h>
#else
#  include <cerrno>
#  include <pthread.h>
#  include <signal.h>
#  include <time.h>
#  include <unistd.h>
#endif

export module dnc.vendor.clock;
#if !defined(__GNUC__) || defined(__clang__)
import std;
#endif

export namespace system_clock {
#ifdef __EMSCRIPTEN__
// SDL's Unix timer probes CLOCK_MONOTONIC_RAW, which is not a WASI clock.
// Read the browser's monotonic milliseconds directly, including fractional ticks.
auto now() noexcept -> std::int64_t { return std::llround(emscripten_get_now() * 1e6); }
#else
auto now() noexcept -> std::int64_t {
  timespec ts{};
  ::clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1'000'000'000 + ts.tv_nsec;
}

auto sleep_until(std::int64_t deadline) noexcept -> void {
  timespec const ts{deadline / 1'000'000'000, deadline % 1'000'000'000};
  while (::clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr) == EINTR) {}
}

auto name_worker(bool loading) noexcept -> void {
  ::pthread_setname_np(::pthread_self(), loading ? "dnc-load" : "dnc-compute");
}

auto install_crash_guard() noexcept -> void {
  struct sigaction action{};
  action.sa_handler = [](int signal) {
    // Only async-signal-safe operations. Preserve the original signal for the debugger.
    constexpr auto            prefix = std::string_view{"dnc fatal signal "};
    std::array<char, 3> const code{static_cast<char>('0' + signal / 10), static_cast<char>('0' + signal % 10), '\n'};
    auto const                head = ::write(STDERR_FILENO, prefix.data(), prefix.size());
    auto const                tail = ::write(STDERR_FILENO, code.data(), code.size());
    static_cast<void>(head);
    static_cast<void>(tail);
    ::raise(signal);
  };
  action.sa_flags = static_cast<int>(SA_RESETHAND | SA_NODEFER);
  ::sigemptyset(&action.sa_mask);
  for (auto signal: {SIGSEGV, SIGILL, SIGFPE, SIGBUS, SIGABRT}) ::sigaction(signal, &action, nullptr);
}
#endif
}  // namespace system_clock
