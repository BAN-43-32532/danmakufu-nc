#include <windows.h>
// The Win32 scalar types must precede common controls.
#include <commctrl.h>

#include "MainWindow.hpp"

auto WINAPI wWinMain(HINSTANCE app, HINSTANCE, PWSTR, int) -> int {
  INITCOMMONCONTROLSEX controls{sizeof(INITCOMMONCONTROLSEX), ICC_LISTVIEW_CLASSES};
  if (!InitCommonControlsEx(&controls)) return 1;
  return archive::MainWindow{}.run(app);
}
