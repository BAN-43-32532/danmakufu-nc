module;
#include <version>
#include <windows.h>
module dnc.engine.platform.process;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.utility;

using engine::utility::PathProperty;

namespace {
struct Handle {
  explicit Handle(HANDLE value = nullptr) noexcept: h(value) {}

  Handle(Handle const&)            = delete;
  Handle(Handle&&)                 = delete;
  Handle& operator=(Handle const&) = delete;
  Handle& operator=(Handle&&)      = delete;
  HANDLE  h{};

  ~Handle() {
    if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
  }
};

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

namespace engine::platform::process {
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

auto module_directory() -> std::string {
  std::wstring dir(32768, L'\0');
  auto const   length = GetModuleFileNameW(nullptr, dir.data(), DWORD(dir.size()));
  if (!length || length >= dir.size()) return {};
  dir.resize(dir.find_last_of(L"\\/", length) + 1);
  return engine::io::utf8_path(dir);
}

static auto
with_directory(std::wstring const& path, std::function_ref<bool(std::wstring const&)> visit, Removal& result) -> void {
  auto dir   = engine::io::extended_path(path);
  auto attrs = GetFileAttributesW(dir.c_str());
  if (
    attrs == INVALID_FILE_ATTRIBUTES
    && (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)
  )
    return;
  if (
    attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) || !(attrs & FILE_ATTRIBUTE_DIRECTORY)
  ) {
    ++result.failures;
    return;
  }
  // Pin the directory against renames. Never traverse subdirectories or links.
  HANDLE pin = CreateFileW(
    dir.c_str(),
    FILE_READ_ATTRIBUTES,
    FILE_SHARE_READ | FILE_SHARE_WRITE,
    nullptr,
    OPEN_EXISTING,
    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
    nullptr
  );
  BY_HANDLE_FILE_INFORMATION info{};
  if (
    pin == INVALID_HANDLE_VALUE
    || !GetFileInformationByHandle(pin, &info)
    || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
  ) {
    if (pin != INVALID_HANDLE_VALUE) CloseHandle(pin);
    ++result.failures;
    return;
  }
  bool const keep = visit(dir);
  CloseHandle(pin);
  if (!keep && !RemoveDirectoryW(dir.c_str()) && GetLastError() != ERROR_DIR_NOT_EMPTY) ++result.failures;
}

auto with_cache_root(std::string const& path, std::function_ref<void()> clear, Removal& result) -> void {
  with_directory(engine::io::native_path(path), [&](std::wstring const&) {
    clear();
    return false;
  }, result);
}

auto remove_files(std::string const& path, std::function_ref<bool(std::string_view)> matches, Removal& result)
  -> void {
  with_directory(engine::io::native_path(path), [&](std::wstring const& dir) {
    WIN32_FIND_DATAW item{};
    auto             find = FindFirstFileW(engine::io::extended_path(dir + L"\\*").c_str(), &item);
    bool             keep = false;
    if (find != INVALID_HANDLE_VALUE) {
      do {
        std::wstring_view name = item.cFileName;
        if (name == L"." || name == L"..") continue;
        if ((item.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) || !matches(engine::io::utf8_path(name))) {
          keep = true;
          continue;
        }
        if (DeleteFileW(engine::io::extended_path(dir + L"\\" + item.cFileName).c_str())) {
          ++result.files;
          result.bytes += (static_cast<unsigned long long>(item.nFileSizeHigh) << 32) + item.nFileSizeLow;
        } else ++result.failures;
      } while (FindNextFileW(find, &item));
      if (GetLastError() != ERROR_NO_MORE_FILES) ++result.failures;
      FindClose(find);
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND) ++result.failures;
    return keep;
  }, result);
}

auto run(std::string const& dir, std::string const& exe, std::string args) -> std::optional<ProcessResult> {
  return run(dir, exe, std::move(args), {});
}

auto run(std::string const& dir, std::string const& exe, std::string args, RunCallbacks callbacks)
  -> std::optional<ProcessResult> {
  auto command = engine::io::native_path(args);
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  Handle              input, output;
  if (!CreatePipe(&input.h, &output.h, &sa, 0) || !SetHandleInformation(input.h, HANDLE_FLAG_INHERIT, 0)) return {};
  Handle null{CreateFileW(
    L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr
  )};
  if (null.h == INVALID_HANDLE_VALUE) return {};
  STARTUPINFOW startup{};
  startup.cb         = sizeof(startup);
  startup.dwFlags    = STARTF_USESTDHANDLES;
  startup.hStdOutput = startup.hStdError = output.h;
  startup.hStdInput                      = null.h;
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(
        engine::io::extended_path(engine::io::native_path(exe)).c_str(),
        command.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        engine::io::native_path(dir).c_str(),
        &startup,
        &pi
      ))
    return {};
  Handle process{pi.hProcess}, thread{pi.hThread};
  if (!CloseHandle(std::exchange(output.h, nullptr))) return {};
  std::string text;
  std::array<char, 4096> buffer{};
  std::string line;
  DWORD       n = 0, code = 1;
  for (;;) {
    if (callbacks.stop.stop_requested()) TerminateProcess(process.h, 1);
    DWORD available{};
    if (!PeekNamedPipe(input.h, nullptr, 0, nullptr, &available, nullptr)) {
      if (GetLastError() != ERROR_BROKEN_PIPE) return {};
      break;
    }
    if (available) {
      if (!ReadFile(input.h, buffer.data(), std::min<DWORD>(available, sizeof buffer), &n, nullptr)) {
        if (GetLastError() != ERROR_BROKEN_PIPE) return {};
        break;
      }
      auto part = std::string_view(buffer.data(), n);
      text.append(part);
      line.append(part);
      for (;;) {
        auto const end = line.find('\n');
        if (end == line.npos) break;
        if (callbacks.on_line) (*callbacks.on_line)(std::string_view(line).substr(0, end));
        line.erase(0, end + 1);
      }
      continue;
    }
    auto const wait = WaitForSingleObject(process.h, 10);
    if (wait == WAIT_OBJECT_0) {
      if (!PeekNamedPipe(input.h, nullptr, 0, nullptr, &available, nullptr) || !available) break;
    } else if (wait != WAIT_TIMEOUT) return {};
  }
  if (!line.empty() && callbacks.on_line) (*callbacks.on_line)(line);
  if (WaitForSingleObject(process.h, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess(process.h, &code)) return {};
  return ProcessResult{std::move(text), code};
}
}  // namespace engine::platform::process
