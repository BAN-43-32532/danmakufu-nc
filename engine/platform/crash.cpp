module;
#include <version>
#ifdef _WIN32
#  include <windows.h>
#endif

module dnc.engine.platform;
import std;
#ifdef __linux__
import dnc.vendor.clock;
#endif

namespace engine::platform {
#ifdef _WIN32
namespace {
auto WINAPI fatal_exception(EXCEPTION_POINTERS* info) noexcept -> LONG {
  if (IsDebuggerPresent()) return EXCEPTION_CONTINUE_SEARCH;
  auto const&          record = *info->ExceptionRecord;
  auto const           code   = record.ExceptionCode;
  std::array<char, 96> buffer{};
  auto*                next   = buffer.data();
  auto                 append = [&](std::string_view text) { next = std::ranges::copy(text, next).out; };
  auto hex = [&](auto value) { next = std::to_chars(next, buffer.data() + buffer.size(), value, 16).ptr; };
  append("dnc fatal exception code=0x");
  hex(code);
  append(" addr=0x");
  hex(std::bit_cast<std::uintptr_t>(record.ExceptionAddress));
  *next++ = '\n';
  DWORD written{};
  WriteFile(GetStdHandle(STD_ERROR_HANDLE), buffer.data(), static_cast<DWORD>(next - buffer.data()), &written, nullptr);
  TerminateProcess(GetCurrentProcess(), code);
  return EXCEPTION_EXECUTE_HANDLER;
}
}  // namespace
#endif

auto install_crash_guard() noexcept -> void {
#ifdef _WIN32
  SetErrorMode(GetErrorMode() | SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
  SetUnhandledExceptionFilter(fatal_exception);
#  if defined(_WRITE_ABORT_MSG) && defined(_CALL_REPORTFAULT)
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#  endif
#elif defined(__linux__)
  system_clock::install_crash_guard();
#endif
}
}  // namespace engine::platform
