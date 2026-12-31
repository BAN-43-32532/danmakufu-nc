module;
#include <version>  // Load GCC configuration before the Win32 SDK enters extern C.
#include <windows.h>
module dnc.engine.platform.console;
import std;
import dnc.engine.asset.unicode;

namespace ranges = std::ranges;

namespace engine::platform::console {
auto emit(std::string_view text, bool failure) -> bool {
  // Preserve redirected streams even if attaching a parent console replaces the process handles.
  static auto const output = GetStdHandle(STD_OUTPUT_HANDLE);
  static auto const errors = GetStdHandle(STD_ERROR_HANDLE);
  auto              handle = failure ? errors : output;
  if (!handle || handle == INVALID_HANDLE_VALUE || GetFileType(handle) == FILE_TYPE_UNKNOWN) {
    static std::unique_ptr<void, decltype(&CloseHandle)> const console([] {
      if (!AttachConsole(ATTACH_PARENT_PROCESS) && GetLastError() != ERROR_ACCESS_DENIED) return HANDLE{};
      auto device = CreateFileW(
        L"CONOUT$", GENERIC_WRITE | GENERIC_READ, FILE_SHARE_WRITE | FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr
      );
      return device == INVALID_HANDLE_VALUE ? HANDLE{} : device;
    }(), CloseHandle);
    if (!console) return true;
    handle = console.get();
  }
  DWORD mode{}, sent{};
  if (GetConsoleMode(handle, &mode)) {
    auto line = engine::text::from_utf8(text);
    return line
        && WriteConsoleW(handle, line->data(), static_cast<DWORD>(line->size()), &sent, nullptr)
        && sent == line->size();
  }
  while (!text.empty()) {
    if (
      !WriteFile(
        handle,
        text.data(),
        static_cast<DWORD>(ranges::min(text.size(), static_cast<std::size_t>(MAXDWORD))),
        &sent,
        nullptr
      )
      || !sent
    )
      return false;
    text.remove_prefix(sent);
  }
  return true;
}

[[noreturn]] auto invalid_arguments() noexcept -> void {
  // SDL maps its own failure result to 1. Preserve the CLI usage code.
  ExitProcess(2);
}
}  // namespace engine::platform::console
