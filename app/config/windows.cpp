#include <cstddef>
#include <SDL3/SDL_video.h>
#include <windows.h>
import std;
import dnc.engine.core.types;
import dnc.engine.core.utility;
import dnc.engine.core.config;
import dnc.engine.assets.unicode;
#include "console.hpp"
#include "platform.hpp"

using engine::utility::PathProperty;

namespace {
bool write_bytes(DWORD stream, std::string_view s) {
  auto h = GetStdHandle(stream);
  if (!h || h == INVALID_HANDLE_VALUE) return true;
  while (!s.empty()) {
    DWORD wrote{};
    if (
      !WriteFile(h, s.data(), static_cast<DWORD>(std::min<std::size_t>(s.size(), MAXDWORD)), &wrote, nullptr) || !wrote
    )
      return false;
    s.remove_prefix(wrote);
  }
  return true;
}

bool write_line(DWORD stream, std::string_view s) {
  std::string lines;
  for (char ch: s) {
    if (ch == '\n') lines += '\r';
    lines += ch;
  }
  return write_bytes(stream, lines);
}
}  // namespace

namespace desktop {
bool emit_bytes(std::string_view text) { return write_bytes(STD_OUTPUT_HANDLE, text); }

bool emit_line(std::string_view text) { return write_line(STD_OUTPUT_HANDLE, text); }

bool emit_error(std::string_view text) { return write_line(STD_ERROR_HANDLE, text); }

auto native_handle(SDL_Window* window) -> void* {
  return SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
}

auto high_contrast() noexcept -> bool {
  HIGHCONTRASTW value{};
  value.cbSize = sizeof(value);
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(value), &value, 0)
      && (value.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

void title_bar(void* owner, bool dark) noexcept {
  auto module = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!module) return;
  using SetAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
  auto set           = std::bit_cast<SetAttribute>(GetProcAddress(module, "DwmSetWindowAttribute"));
  BOOL value         = dark;
  auto hwnd          = static_cast<HWND>(owner);
  if (set && FAILED(set(hwnd, 20, &value, sizeof(value)))) set(hwnd, 19, &value, sizeof(value));
  FreeLibrary(module);
}

auto launch() -> bool {
  auto dir  = PathProperty::get_module_directory();
  auto path = engine::io::extended_path(dir + L"dnc.exe");
  if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
    path = engine::io::extended_path(dir + L"th_dnh.exe");
  PROCESS_INFORMATION process{};
  STARTUPINFOW        info{};
  info.cb = sizeof(info);
  if (!CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &info, &process))
    return false;
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}
}  // namespace desktop

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR args, int) {
  auto tokens = engine::text::split_command_line(args ? args : L"");
  if (!tokens) return 2;
  auto root = PathProperty::get_module_directory();
  if (root.empty()) return 1;
  engine::config::Configuration config(root);
  if (!tokens->empty()) return desktop::cli(config, *tokens);
  return desktop::run(config);
}
