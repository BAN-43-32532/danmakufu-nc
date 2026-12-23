#include <algorithm>
#include <bit>
#include <windows.h>
// The Win32 scalar types must precede common controls.
#include <commctrl.h>
#include <commdlg.h>
#include <limits>
#include <shellapi.h>
#include <utility>

#include "Constant.hpp"
#include "MainWindow.hpp"
#include "resource.h"

namespace archive {
namespace {
constexpr UINT_PTR completion_timer = 1;

auto settings(HWND owner, std::vector<wchar_t>& buffer) -> OPENFILENAMEW {
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof dialog;
  dialog.hwndOwner   = owner;
  dialog.lpstrFile   = buffer.data();
  dialog.nMaxFile    = static_cast<DWORD>(buffer.size() - 1);
  dialog.Flags       = OFN_EXPLORER | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
  return dialog;
}

void warn(HWND window, std::wstring const& reason) {
  MessageBoxW(window, reason.c_str(), title.data(), MB_OK | MB_ICONWARNING);
}

void layout(HWND window) {
  RECT r{};
  if (!GetClientRect(window, &r)) return;
  auto const w = std::max(250L, r.right);
  auto const h = std::max(130L, r.bottom);
  MoveWindow(GetDlgItem(window, IDC_LIST_FILE), 12, 12, w - 112, h - 76, TRUE);
  MoveWindow(GetDlgItem(window, IDC_BUTTON_ADD), w - 92, 12, 80, 26, TRUE);
  MoveWindow(GetDlgItem(window, IDC_BUTTON_DELETE), w - 92, 44, 80, 26, TRUE);
  MoveWindow(GetDlgItem(window, IDC_BUTTON_ARCHIVE), w - 148, h - 54, 136, 34, TRUE);
}
}  // namespace

void MainWindow::refresh() {
  ListView_DeleteAllItems(list_);
  int index{};
  for (auto& entry: files_) {
    LVITEMW item{};
    item.mask    = LVIF_TEXT;
    item.iItem   = index;
    item.pszText = entry.name.data();
    if (ListView_InsertItem(list_, &item) != index) {
      files_.clear();
      ListView_DeleteAllItems(list_);
      warn(window_, L"Cannot display the selection. Please select fewer files.");
      break;
    }
    ListView_SetItemText(list_, index, 1, entry.directory.data());
    auto path = entry.path.wstring();
    ListView_SetItemText(list_, index, 2, path.data());
    if (index == std::numeric_limits<int>::max()) break;
    ++index;
  }
  EnableWindow(GetDlgItem(window_, IDC_BUTTON_ARCHIVE), !files_.empty());
}

void MainWindow::remove_selected() {
  auto const  count = ListView_GetItemCount(list_);
  std::size_t index{};
  std::erase_if(files_, [&](Entry const&) {
    auto const row = index++;
    return std::cmp_less(row, count) && ListView_GetItemState(list_, static_cast<int>(row), LVIS_SELECTED) != 0;
  });
  refresh();
}

void MainWindow::drop(WPARAM param) {
  auto drop_handle = std::bit_cast<HDROP>(param);
  bool failed{};
  if (job_ == Job::idle) {
    std::vector<Path> paths;
    auto const        count = DragQueryFileW(drop_handle, 0xffffffffu, nullptr, 0);
    for (UINT i = 0; i < count; ++i) {
      auto const n = DragQueryFileW(drop_handle, i, nullptr, 0);
      if (!n || n == 0xffffffffu) {
        failed = true;
        continue;
      }
      std::wstring path(n + 1, L'\0');
      if (DragQueryFileW(drop_handle, i, path.data(), n + 1) != n) {
        failed = true;
        continue;
      }
      path.resize(n);
      paths.emplace_back(path);
    }
    if (!add_many(files_, paths)) failed = true;
    refresh();
  }
  DragFinish(drop_handle);
  if (failed) warn(window_, L"Some selections were unreadable, empty, or already listed.");
}

void MainWindow::pick() {
  std::vector<wchar_t> buffer(65537);
  auto                 dialog = settings(window_, buffer);
  dialog.lpstrTitle           = L"Add files";
  dialog.Flags               |= OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST;
  if (!GetOpenFileNameW(&dialog)) {
    if (CommDlgExtendedError()) warn(window_, L"Cannot read the selection. Try selecting fewer files.");
    return;
  }
  // The common dialog pumps messages. A nested command may have started a writer.
  if (job_ != Job::idle || !IsWindow(window_)) return;
  Path const        root(buffer.data());
  auto              next = buffer.data() + root.native().size() + 1;
  std::vector<Path> paths;
  if (!*next) paths.push_back(root);
  else
    while (next < buffer.data() + buffer.size() && *next) {
      std::wstring_view name(next);
      paths.emplace_back(root / name);
      next += name.size() + 1;
    }
  auto const failed = !add_many(files_, paths);
  refresh();
  if (failed) warn(window_, L"Some files were unreadable or already listed.");
}

void MainWindow::start() {
  if (files_.empty()) return;
  std::vector<wchar_t> buffer(32769);
  auto                 dialog = settings(window_, buffer);
  dialog.lpstrTitle           = L"Create archive";
  dialog.lpstrFilter          = L"Data files\0*.dat\0All files\0*.*\0";
  dialog.lpstrDefExt          = L"dat";
  dialog.Flags               |= OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
  if (!GetSaveFileNameW(&dialog)) {
    if (CommDlgExtendedError()) warn(window_, L"Cannot select a destination.");
    return;
  }
  if (job_ != Job::idle || files_.empty() || !IsWindow(window_)) return;
  if (!SetTimer(window_, completion_timer, 100, nullptr)) {
    warn(window_, L"Cannot monitor archive creation.");
    return;
  }
  for (int key: {IDC_BUTTON_ADD, IDC_BUTTON_DELETE, IDC_BUTTON_ARCHIVE, IDC_LIST_FILE})
    EnableWindow(GetDlgItem(window_, key), FALSE);
  EnableMenuItem(GetMenu(window_), ID_MENUITEM_ADD, MF_GRAYED);
  job_    = Job::running;
  // The UI cannot change files_ until the worker joins. The worker never sends window messages.
  worker_ = std::jthread([this, output = Path(buffer.data())](std::stop_token token) {
    job_ = write(output, files_, token) ? Job::success : Job::failed;
  });
}

void MainWindow::complete() {
  auto const state = job_.load();
  if (state == Job::idle || state == Job::running) return;
  KillTimer(window_, completion_timer);
  if (worker_.joinable()) worker_.join();
  job_ = Job::idle;
  for (int key: {IDC_BUTTON_ADD, IDC_BUTTON_DELETE, IDC_BUTTON_ARCHIVE, IDC_LIST_FILE})
    EnableWindow(GetDlgItem(window_, key), TRUE);
  EnableMenuItem(GetMenu(window_), ID_MENUITEM_ADD, MF_ENABLED);
  if (state == Job::success) MessageBoxW(window_, L"Archive created.", title.data(), MB_OK);
  else warn(window_, L"Cannot create archive. Check the files and destination and the 2 GiB format limit.");
}

auto MainWindow::message(UINT code, WPARAM arg) -> INT_PTR {
  switch (code) {
  case WM_INITDIALOG: {
    list_ = GetDlgItem(window_, IDC_LIST_FILE);
    SetWindowTextW(window_, title.data());
    ListView_SetExtendedListViewStyle(list_, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    int i{};
    for (std::wstring label: {L"File", L"Directory", L"Path"}) {
      LVCOLUMNW column{};
      column.mask    = LVCF_TEXT | LVCF_WIDTH;
      column.cx      = i == 2 ? 256 : 160;
      column.pszText = label.data();
      if (ListView_InsertColumn(list_, i, &column) < 0) {
        EndDialog(window_, 1);
        return TRUE;
      }
      ++i;
    }
    DragAcceptFiles(window_, TRUE);
    refresh();
    SetWindowPos(window_, nullptr, 0, 0, 640, 480, SWP_NOMOVE | SWP_NOZORDER);
    layout(window_);
    return TRUE;
  }
  case WM_SIZE     : layout(window_); return TRUE;
  case WM_DROPFILES: drop(arg); return TRUE;
  case WM_TIMER:
    if (arg == completion_timer) complete();
    return TRUE;
  case WM_CLOSE  : EndDialog(window_, 0); return TRUE;
  case WM_COMMAND: {
    auto const id = LOWORD(arg);
    if (id == IDCANCEL || id == ID_MENUITEM_EXIT) {
      EndDialog(window_, 0);
      return TRUE;
    }
    if (job_ != Job::idle) return TRUE;
    switch (id) {
    case IDC_BUTTON_ADD     :
    case ID_MENUITEM_ADD    : pick(); break;
    case IDC_BUTTON_DELETE  : remove_selected(); break;
    case IDC_BUTTON_ARCHIVE : start(); break;
    case ID_MENUITEM_VERSION: MessageBoxW(window_, title.data(), L"Version", MB_OK); break;
    default                 : return FALSE;
    }
    return TRUE;
  }
  default: return FALSE;
  }
}

auto CALLBACK MainWindow::route(HWND window, UINT code, WPARAM arg, LPARAM data) -> INT_PTR {
  if (code == WM_INITDIALOG) SetWindowLongPtrW(window, DWLP_USER, data);
  auto* app = std::bit_cast<MainWindow*>(GetWindowLongPtrW(window, DWLP_USER));
  if (!app) return FALSE;
  app->window_ = window;
  return app->message(code, arg);
}

auto MainWindow::run(HINSTANCE app) -> int {
  return DialogBoxParamW(app, MAKEINTRESOURCEW(IDD_DIALOG_MAIN), nullptr, route, std::bit_cast<LPARAM>(this)) == 0 ? 0
                                                                                                                   : 1;
}
}  // namespace archive
