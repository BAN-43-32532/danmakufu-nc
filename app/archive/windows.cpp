module;
#include <version>  // Load GCC configuration before the Win32 SDK enters extern C.
#include <windows.h>
module dnc.archive.platform;
import std;
import dnc.engine.assets.unicode;

namespace archive_app {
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
      !WriteFile(handle, text.data(), static_cast<DWORD>(std::min<std::size_t>(text.size(), MAXDWORD)), &sent, nullptr)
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

auto set_icons(void* handle) noexcept -> void {
  auto          window   = static_cast<HWND>(handle);
  constexpr int icon_id  = 100;  // dnc_archive.rc
  auto          instance = GetModuleHandleW(nullptr);
  auto          load     = [&](int cx, int cy) {
    return static_cast<HICON>(
      LoadImageW(instance, MAKEINTRESOURCEW(icon_id), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR | LR_SHARED)
    );
  };
  if (auto big = load(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON)))
    SendMessageW(window, WM_SETICON, ICON_BIG, std::bit_cast<LPARAM>(big));
  if (auto small = load(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON)))
    SendMessageW(window, WM_SETICON, ICON_SMALL, std::bit_cast<LPARAM>(small));
}
}  // namespace archive_app
