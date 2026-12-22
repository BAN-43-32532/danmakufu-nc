module;
#include <cstdlib>
#include <windows.h>

// Common controls depend on the declarations in windows.h.
#include <commctrl.h>
#include <shellapi.h>
export module dnc.engine.platform.config_controls;
import std;
import dnc.engine.platform.config_text;

export namespace engine::config_text {
inline bool open_download_link(HWND owner, LPARAM lparam) {
  // Win32 passes the original pointer through a pointer-sized integer.
  // NOLINTNEXTLINE(performance-no-int-to-ptr)
  auto* link = reinterpret_cast<PNMLINK>(lparam);
  if (!link) return false;
  std::wstring_view url(link->item.szUrl);
  if (url != L"https://lenen.vip/dnc" && url != L"https://github.com/BAN-43-32532/danmakufu-nc/releases/latest")
    return false;
  ShellExecuteW(owner, L"open", link->item.szUrl, nullptr, nullptr, SW_SHOWNORMAL);
  return true;
}

// Keep the native field and popup sizes. Move only the closed field's origin.
inline void center_choice(HWND box, HWND row) {
  RECT field{}, target{};
  if (!GetWindowRect(box, &field) || !GetWindowRect(row, &target)) return;
  POINT origin{field.left, target.top + ((target.bottom - target.top) - (field.bottom - field.top)) / 2};
  if (origin.y == field.top) return;
  ScreenToClient(GetParent(box), &origin);
  SetWindowPos(box, nullptr, origin.x, origin.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// Only literal-backed labels are passed to the common controls.
struct Localizer {
  int language;

  void menu(HWND window, int exit_id) const {
    constexpr Text file{L"&File", L"文件(&F)", L"ファイル(&F)"};
    constexpr Text exit{L"E&xit\tAlt+F4", L"退出(&X)\tAlt+F4", L"終了(&X)\tAlt+F4"};
    SetWindowTextW(window, std::wstring(title[language]).c_str());
    auto bar   = GetMenu(window);
    auto popup = GetSubMenu(bar, 0);
    ModifyMenuW(
      bar, 0, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(popup), std::wstring(file[language]).c_str()
    );
    ModifyMenuW(popup, exit_id, MF_BYCOMMAND | MF_STRING, exit_id, std::wstring(exit[language]).c_str());
    DrawMenuBar(window);
  }

  void tab_titles(HWND tab) const {
    for (int i = 0; i < std::ssize(tabs); ++i) {
      TCITEMW item{};
      item.mask = TCIF_TEXT;
      std::wstring label(tabs[i][language]);
      item.pszText = label.data();
      SendMessageW(tab, TCM_SETITEMW, i, reinterpret_cast<LPARAM>(&item));
    }
  }

  template<std::size_t N>
  void captions(HWND panel, Text const (&labels)[N], std::array<int, N> ids) const {
    for (std::size_t i = 0; i < N; ++i) SetDlgItemTextW(panel, ids[i], labels[i][language].data());
  }

  void combo(HWND panel, int id, std::span<Text const> labels) const {
    auto box   = GetDlgItem(panel, id);
    auto index = SendMessageW(box, CB_GETCURSEL, 0, 0);
    SendMessageW(box, CB_RESETCONTENT, 0, 0);
    for (auto const& label: labels)
      SendMessageW(box, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label[language].data()));
    SendMessageW(box, CB_SETCURSEL, index == CB_ERR ? 0 : index, 0);
  }

  void list(HWND view, std::span<Text const> headers, std::span<Text const> rows) const {
    for (int i = 0; i < std::ssize(headers); ++i) {
      LVCOLUMNW column{};
      column.mask = LVCF_TEXT;
      std::wstring label(headers[i][language]);
      column.pszText = label.data();
      SendMessageW(view, LVM_SETCOLUMNW, i, reinterpret_cast<LPARAM>(&column));
    }
    for (int i = 0; i < std::ssize(rows); ++i) {
      LVITEMW      row{};
      std::wstring label(rows[i][language]);
      row.pszText = label.data();
      SendMessageW(view, LVM_SETITEMTEXTW, i, reinterpret_cast<LPARAM>(&row));
    }
  }
};
}  // namespace engine::config_text
