module;
// clang-format off
#include <version>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
// clang-format on

module dnc.engine.platform;
import std;
import dnc.vendor.sdl;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;

namespace engine::platform {
namespace {
constexpr std::string_view default_title = "dnc";
constexpr int              copy_error = 100, open_log = 101;

auto copy_report(HWND owner, std::string const& report) -> bool {
  if (SDL_SetClipboardText(report.c_str())) return true;
  auto const text = engine::text::from_utf8(report);
  if (!text) return false;
  auto const size   = (text->size() + 1) * sizeof(wchar_t);
  auto       memory = GlobalAlloc(GMEM_MOVEABLE, size);
  if (!memory) return false;
  if (auto data = GlobalLock(memory)) {
    *std::ranges::copy(*text, static_cast<wchar_t*>(data)).out = L'\0';
    GlobalUnlock(memory);
    // EmptyClipboard needs a real owner even when SDL has no video subsystem.
    auto window =
      owner ? owner : CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    if (window && OpenClipboard(window)) {
      if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory)) memory = nullptr;
      CloseClipboard();
    }
    if (!owner && window) DestroyWindow(window);
  }
  if (!memory) return true;
  GlobalFree(memory);
  return false;
}

struct DialogData {
  std::string const&  report;
  std::wstring const& log;
};

// The argument types and order are fixed by the callback ABI.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
auto CALLBACK on_dialog(HWND window, UINT event, WPARAM button, LPARAM, LONG_PTR context) -> HRESULT {
  if (event != TDN_BUTTON_CLICKED) return S_OK;
  // Win32 passes the original pointer through a pointer-sized integer.
  // NOLINTNEXTLINE(performance-no-int-to-ptr)
  auto& data = *reinterpret_cast<DialogData*>(context);
  if (button == copy_error) {
    copy_report(window, data.report);
    return S_FALSE;
  } else if (button == open_log && !data.log.empty()) {
    ShellExecuteW(window, L"open", data.log.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  } else return S_OK;
  return S_FALSE;
}

auto native_dialog(ErrorDialogSpec const& spec, std::string const& report) -> bool {
  auto const library = LoadLibraryExW(L"comctl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!library) return false;

  struct Library {
    HMODULE handle;

    ~Library() { FreeLibrary(handle); }
  } guard{library};

  // FARPROC carries an untyped SDK entry point. Cast to the exact imported signature.
  // NOLINTNEXTLINE(bugprone-bitwise-pointer-cast)
  auto const show = std::bit_cast<decltype(&TaskDialogIndirect)>(GetProcAddress(library, "TaskDialogIndirect"));
  if (!show) return false;
  auto const title   = text::from_utf8(spec.title);
  auto const heading = text::from_utf8(spec.heading);
  auto const summary = text::from_utf8(spec.summary);
  auto const details = text::from_utf8(spec.details);
  if (!title || !heading || !summary || !details) return false;
  auto const log     = text::from_utf8(spec.log_path).value_or(std::wstring{});
  auto const has_log = !log.empty() && io::file_size(log).has_value();
  DialogData data{report, log};
  auto const copy  = text::from_utf8(spec.copy_label);
  auto const close = text::from_utf8(spec.close_label);
  if (!copy || !close) return false;
  std::array<TASKDIALOG_BUTTON, 3> buttons{{{copy_error, copy->empty() ? L"Copy Error" : copy->c_str()}}};
  unsigned                         count = 1;
  if (has_log) buttons[count++] = {open_log, L"Open Log"};
  if (!close->empty()) buttons[count++] = {IDCLOSE, close->c_str()};
  TASKDIALOGCONFIG dialog{};
  dialog.cbSize     = sizeof(dialog);
  dialog.hwndParent = static_cast<HWND>(native_window_handle(spec.owner));
  dialog.dwFlags    = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
  if (close->empty()) dialog.dwCommonButtons = TDCBF_CLOSE_BUTTON;
  dialog.nDefaultButton     = IDCLOSE;
  dialog.pszMainIcon        = TD_ERROR_ICON;
  dialog.pszWindowTitle     = title->c_str();
  dialog.pszMainInstruction = heading->c_str();
  dialog.pszContent         = summary->c_str();
  if (!details->empty()) {
    dialog.pszExpandedInformation  = details->c_str();
    dialog.pszCollapsedControlText = L"Show Details";
    dialog.pszExpandedControlText  = L"Hide Details";
  }
  dialog.pButtons       = buttons.data();
  dialog.cButtons       = count;
  dialog.pfCallback     = on_dialog;
  dialog.lpCallbackData = reinterpret_cast<LONG_PTR>(&data);
  return SUCCEEDED(show(&dialog, nullptr, nullptr, nullptr));
}
}  // namespace

auto format_error_clipboard(ErrorDialogSpec const& spec) -> std::string {
  std::string result(spec.title.empty() ? default_title : spec.title);
  for (auto part: {spec.heading, spec.summary, spec.details})
    if (!part.empty()) result.append("\r\n\r\n").append(part);
  if (!spec.log_path.empty()) result.append("\r\n\r\nLog: ").append(spec.log_path);
  return result;
}

auto show_script_dialog(ScriptDialog request) -> int {
  auto const title = engine::text::from_utf8(request.title);
  auto const body  = engine::text::from_utf8(request.body);
  if (!title || !body) return 0;
  constexpr unsigned excluded =
    MB_SYSTEMMODAL | MB_TASKMODAL | MB_DEFAULT_DESKTOP_ONLY | MB_SETFOREGROUND | MB_SERVICE_NOTIFICATION;
  constexpr unsigned standard = MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2;
  static_assert((excluded & standard) == 0);
  return MessageBoxW(nullptr, body->c_str(), title->c_str(), request.flags & ~excluded);
}

auto show_error_dialog(ErrorDialogSpec const& spec) -> DialogAction {
  if (spec.headless) return DialogAction::suppressed;
  auto content = spec;
  if (content.title.empty()) content.title = default_title;
  auto const report = format_error_clipboard(content);
  if (!native_dialog(content, report)) {
    std::string const        copy(spec.copy_label.empty() ? "Copy Error" : spec.copy_label);
    std::string const        close(spec.close_label.empty() ? "Close" : spec.close_label);
    auto const               buttons = std::to_array<SDL_MessageBoxButtonData>({
      {                                                                                  0, copy_error,  copy.c_str()},
      {sdl::messagebox_button_returnkey_default | sdl::messagebox_button_escapekey_default,    IDCLOSE, close.c_str()}
    });
    std::string const        title(content.title);
    SDL_MessageBoxData const box{
      sdl::messagebox_error, spec.owner, title.c_str(), report.c_str(), 2, buttons.data(), nullptr
    };
    int selected{};
    if (SDL_ShowMessageBox(&box, &selected) && selected == copy_error)
      copy_report(static_cast<HWND>(native_window_handle(spec.owner)), report);
  }
  return DialogAction::closed;
}
}  // namespace engine::platform
