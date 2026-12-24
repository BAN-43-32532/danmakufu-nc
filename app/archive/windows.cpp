module;
#include <version>  // Load GCC configuration before the Win32 SDK enters extern C.
#include <windows.h>
module dnc.archive.platform;
import std;
import dnc.engine.assets.unicode;

namespace archive_app {
auto emit(std::string_view text, bool failure) -> bool {
  auto handle = GetStdHandle(failure ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
  if (!handle || handle == INVALID_HANDLE_VALUE) return true;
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
