module;
#include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#include <windows.h>
module dnc.config.platform;
import std;
import dnc.engine.core.types;
import dnc.engine.core.utility;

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

[[noreturn]] void invalid_arguments() noexcept {
  // WriteFile is synchronous. SDL maps both failure cases to 1, while the CLI requires 2.
  ExitProcess(2);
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
