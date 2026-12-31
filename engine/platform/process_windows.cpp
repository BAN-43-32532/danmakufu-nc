module;
#include <version>
#include <windows.h>
module dnc.engine.platform.process;
import std;
import dnc.engine.core.callback;
import dnc.engine.platform.console;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.utility;

namespace ranges = std::ranges;

using engine::utility::PathProperty;

namespace {
struct Handle {
  explicit Handle(HANDLE value = nullptr) noexcept: h(value) {}

  Handle(Handle const&)                      = delete;
  Handle(Handle&&)                           = delete;
  auto   operator=(Handle const&) -> Handle& = delete;
  auto   operator=(Handle&&) -> Handle&      = delete;
  HANDLE h{};

  ~Handle() {
    if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
  }
};

auto write_line(DWORD stream, std::string_view s) -> bool {
  std::string lines;
  for (char ch: s) {
    if (ch == '\n') lines += '\r';
    lines += ch;
  }
  return engine::platform::console::emit(lines, stream == STD_ERROR_HANDLE);
}
}  // namespace

namespace engine::platform::process {
auto emit_bytes(std::string_view text) -> bool { return console::emit(text); }

auto emit_line(std::string_view text) -> bool { return write_line(STD_OUTPUT_HANDLE, text); }

auto emit_error(std::string_view text) -> bool { return write_line(STD_ERROR_HANDLE, text); }

[[noreturn]] auto invalid_arguments() noexcept -> void { console::invalid_arguments(); }

auto game_executable(std::string const& directory) -> std::string {
  auto const path = directory + "dnc.exe";
  return GetFileAttributesW(io::extended_path(io::native_path(path)).c_str()) == INVALID_FILE_ATTRIBUTES
         ? directory + "th_dnh.exe"
         : path;
}

auto launch() -> bool {
  auto const          dir  = PathProperty::get_module_directory();
  auto const          path = io::extended_path(io::native_path(game_executable(io::utf8_path(dir))));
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
  auto const   length = GetModuleFileNameW(nullptr, dir.data(), static_cast<DWORD>(dir.size()));
  if (!length || length >= dir.size()) return {};
  dir.resize(dir.find_last_of(L"\\/", length) + 1);
  return engine::io::utf8_path(dir);
}

static auto
with_directory(std::wstring const& path, engine::FunctionRef<bool(std::wstring const&)> visit, Removal& result)
  -> void {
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

auto with_cache_root(std::string const& path, engine::FunctionRef<void()> clear, Removal& result) -> void {
  with_directory(engine::io::native_path(path), [&](std::wstring const&) {
    clear();
    return false;
  }, result);
}

auto remove_files(std::string const& path, engine::FunctionRef<bool(std::string_view)> matches, Removal& result)
  -> void {
  with_directory(engine::io::native_path(path), [&](std::wstring const& dir) {
    WIN32_FIND_DATAW item{};
    auto             find = FindFirstFileW(engine::io::extended_path(dir + L"\\*").c_str(), &item);
    bool             keep = false;
    if (find != INVALID_HANDLE_VALUE) {
      do {
        std::wstring_view name = item.cFileName;
        if (name == L"." || name == L"..") continue;
        if (
          (item.dwFileAttributes & (DWORD{FILE_ATTRIBUTE_DIRECTORY} | DWORD{FILE_ATTRIBUTE_REPARSE_POINT}))
          || !matches(engine::io::utf8_path(name))
        ) {
          keep = true;
          continue;
        }
        if (DeleteFileW(engine::io::extended_path(dir + L"\\" + item.cFileName).c_str())) {
          ++result.files;
          result.bytes += (static_cast<unsigned long long>(item.nFileSizeHigh) << 32u) + item.nFileSizeLow;
        } else ++result.failures;
      } while (FindNextFileW(find, &item));
      if (GetLastError() != ERROR_NO_MORE_FILES) ++result.failures;
      FindClose(find);
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND) ++result.failures;
    return keep;
  }, result);
}

auto run(std::string const& dir, std::string const& exe, std::string const& args, RunCallbacks const& callbacks)
  -> std::expected<ProcessResult, ProcessError> {
  if (callbacks.stop.stop_requested()) return std::unexpected{ProcessError::cancelled};
  constexpr auto      failed     = std::unexpected{ProcessError::launch};
  constexpr auto      pipe_error = std::unexpected{ProcessError::pipe};
  auto                command    = engine::io::native_path(args);
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  Handle              input, output;
  if (!CreatePipe(&input.h, &output.h, &sa, 0) || !SetHandleInformation(input.h, HANDLE_FLAG_INHERIT, 0))
    return pipe_error;
  Handle null{CreateFileW(
    L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr
  )};
  if (null.h == INVALID_HANDLE_VALUE) return failed;
  // Parallel cache jobs must not keep one another's pipe writers alive.
  SIZE_T bytes{};
  InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
  if (!bytes) return failed;
  auto const                               release = [](void* p) noexcept { HeapFree(GetProcessHeap(), 0, p); };
  std::unique_ptr<void, decltype(release)> storage{HeapAlloc(GetProcessHeap(), 0, bytes), release};
  if (!storage) return failed;
  STARTUPINFOEXW info{};
  info.lpAttributeList = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.get());
  if (!InitializeProcThreadAttributeList(info.lpAttributeList, 1, 0, &bytes)) return failed;
  std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>, decltype(&DeleteProcThreadAttributeList)>
             attributes{info.lpAttributeList, DeleteProcThreadAttributeList};
  std::array inherited{output.h, null.h};
  if (!UpdateProcThreadAttribute(
        attributes.get(),
        0,
        PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
        static_cast<void*>(inherited.data()),
        sizeof(inherited),
        nullptr,
        nullptr
      ))
    return failed;
  auto& startup      = info.StartupInfo;
  startup.cb         = sizeof(info);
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
        CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
        nullptr,
        engine::io::native_path(dir).c_str(),
        &startup,
        &pi
      ))
    return failed;
  Handle             process{pi.hProcess}, thread{pi.hThread};
  std::stop_callback cancel{callbacks.stop, [&] { TerminateProcess(process.h, 1); }};
  if (!CloseHandle(std::exchange(output.h, nullptr))) return pipe_error;
  std::string text;
  std::string buffer(4096, '\0');
  std::size_t line{};
  DWORD       n = 0, code = 1;
  for (;;) {
    DWORD available{};
    if (!PeekNamedPipe(input.h, nullptr, 0, nullptr, &available, nullptr)) {
      if (GetLastError() != ERROR_BROKEN_PIPE) return pipe_error;
      break;
    }
    if (available) {
      if (!ReadFile(
            input.h, buffer.data(), ranges::min(available, static_cast<DWORD>(buffer.size())), &n, nullptr
          )) {
        if (GetLastError() != ERROR_BROKEN_PIPE) return pipe_error;
        break;
      }
      auto offset = text.size();
      text.append(buffer.data(), n);
      for (;;) {
        auto const end = text.find('\n', offset);
        if (end == text.npos) break;
        callbacks.on_line(std::string_view{text}.substr(line, end - line));
        offset = line = end + 1;
      }
      continue;
    }
    auto const wait = WaitForSingleObject(process.h, 10);
    if (wait == WAIT_OBJECT_0) {
      if (!PeekNamedPipe(input.h, nullptr, 0, nullptr, &available, nullptr) || !available) break;
    } else if (wait != WAIT_TIMEOUT) return std::unexpected{ProcessError::wait};
  }
  if (line != text.size()) callbacks.on_line(std::string_view{text}.substr(line));
  if (WaitForSingleObject(process.h, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess(process.h, &code))
    return std::unexpected{ProcessError::wait};
  if (callbacks.stop.stop_requested()) return std::unexpected{ProcessError::cancelled};
  return ProcessResult{.text = std::move(text), .code = code};
}
}  // namespace engine::platform::process
