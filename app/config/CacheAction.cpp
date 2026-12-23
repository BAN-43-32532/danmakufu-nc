#include <cstddef>
#include <process.h>
#include <windows.h>
import std;
import dnc.engine.core.types;
#include "CacheAction.hpp"
import dnc.engine.assets.unicode;
import dnc.engine.core.diag;

namespace {
bool recognized(std::wstring_view name, bool shader) {
  auto const dot = name.rfind(L'.');
  if (dot == name.npos || !dot) return false;
  auto const suffix = name.substr(dot);
  name              = name.substr(0, dot);
  if (!shader) {
    return (suffix == L".seq" || suffix == L".src" || suffix == L".ir" || suffix == L".sse2" || suffix == L".avx2")
        && name.find_first_not_of(L"0123456789") == name.npos;
  }
  if (suffix != L".bin") return false;
  if (name.starts_with(L"dxbc-")) name.remove_prefix(5);
  else if (name.starts_with(L"spv-")) name.remove_prefix(4);
  else return false;
  return name.size() == 16 && name.find_first_not_of(L"0123456789abcdef") == name.npos;
}

auto clear(std::wstring const& base) -> CacheResult {
  unsigned           removed = 0, failures = 0;
  unsigned long long bytes = 0;
  for (bool shader: {false, true}) {
    auto dir   = engine::io::extended_path(base + (shader ? L"dnc_shader_cache" : L"dnc_script_cache"));
    auto attrs = GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) continue;
    if (
      attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) || !(attrs & FILE_ATTRIBUTE_DIRECTORY)
    ) {
      ++failures;
      continue;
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
      ++failures;
      continue;
    }
    WIN32_FIND_DATAW item{};
    auto             find = FindFirstFileW(engine::io::extended_path(dir + L"\\*").c_str(), &item);
    bool             keep = false;
    if (find != INVALID_HANDLE_VALUE) {
      do {
        std::wstring_view name = item.cFileName;
        if (name == L"." || name == L"..") continue;
        if (
          (item.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
          || !recognized(name, shader)
        ) {
          keep = true;
          continue;
        }
        if (DeleteFileW(engine::io::extended_path(dir + L"\\" + item.cFileName).c_str())) {
          ++removed;
          bytes += (static_cast<unsigned long long>(item.nFileSizeHigh) << 32) + item.nFileSizeLow;
        } else ++failures;
      } while (FindNextFileW(find, &item));
      if (GetLastError() != ERROR_NO_MORE_FILES) ++failures;
      FindClose(find);
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND) ++failures;
    CloseHandle(pin);
    if (!keep && !RemoveDirectoryW(dir.c_str()) && GetLastError() != ERROR_DIR_NOT_EMPTY) ++failures;
  }
  return CacheResult::cleared(removed, bytes, failures);
}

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
}  // namespace

bool emit_line(DWORD stream, std::string_view s) {
  std::string lines;
  for (char ch: s) {
    if (ch == '\n') lines += '\r';
    lines += ch;
  }
  return emit_bytes(stream, lines);
}

bool emit_bytes(DWORD stream, std::string_view s) {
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

static CacheResult cache_action(bool compile, int page) {
  auto const error = CacheResult::message(
    {L"Check the executable and cache directories.",
     L"缓存操作失败，请检查执行器和缓存目录。",
     L"実行ファイルとキャッシュフォルダーを確認してください。"}
  );
  std::wstring dir(32768, L'\0');
  auto const   length = GetModuleFileNameW(nullptr, dir.data(), DWORD(dir.size()));
  if (!length || length >= dir.size()) return error;
  dir.resize(dir.find_last_of(L"\\/", length) + 1);
  if (dir.empty()) return error;
  if (!compile) return clear(dir);
  auto         exe  = dir + L"dnc.exe";
  std::wstring args = L"\"" + exe + L"\" --precompile . --simd=auto";
  args             += std::array{L" --codepage=auto", L" --codepage=cp932", L" --codepage=cp936"}[page];
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  Handle              input, output;
  if (!CreatePipe(&input.h, &output.h, &sa, 0) || !SetHandleInformation(input.h, HANDLE_FLAG_INHERIT, 0)) return error;
  Handle null{CreateFileW(
    L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr
  )};
  if (null.h == INVALID_HANDLE_VALUE) return error;
  STARTUPINFOW startup{};
  startup.cb         = sizeof(startup);
  startup.dwFlags    = STARTF_USESTDHANDLES;
  startup.hStdOutput = startup.hStdError = output.h;
  startup.hStdInput                      = null.h;
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(
        engine::io::extended_path(exe).c_str(), args.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &startup, &pi
      ))
    return error;
  Handle process{pi.hProcess}, thread{pi.hThread};
  if (!CloseHandle(std::exchange(output.h, nullptr))) return error;
  std::string text;
  char        buffer[1024]{};
  DWORD       n = 0, code = 1;
  for (;;) {
    if (!ReadFile(input.h, buffer, sizeof buffer, &n, nullptr)) {
      if (GetLastError() != ERROR_BROKEN_PIPE) return error;
      break;
    }
    if (!n) break;
    text.append(buffer, n);
  }
  if (WaitForSingleObject(process.h, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess(process.h, &code)) return error;
  using namespace engine::diag;
  std::optional<PrecompileSummary> summary;
  std::optional<Diagnostic>        first;
  for (auto part: std::views::split(text, '\n')) {
    auto const line = std::string_view(part);
    if (auto parsed = parse_summary_line(line)) summary = *parsed;
    else if (!first) {
      auto item = parse_diagnostic_line(line);
      if (item && item->severity == Severity::error) first = std::move(item);
    }
  }
  if (!summary) return error;
  auto const&  s       = *summary;
  bool const   success = !code && !s.errors && !first && (s.scripts || s.shaders);
  std::wstring detail;
  if (first) {
    if (!emit_line(STD_ERROR_HANDLE, format_diagnostic_line(*first) + "\n")) return error;
    auto name = first->path.substr(first->path.find_last_of("\\/") + 1);
    detail    = engine::text::from_utf8(name + " (" + first->message + ")").value_or(L"?");
  }
  return CacheResult::compiled(success, s, detail);
}

struct CacheJob::State {
  State(State const&)                 = delete;
  State(State&&)                      = delete;
  State&      operator=(State const&) = delete;
  State&      operator=(State&&)      = delete;
  CacheResult result;
  HANDLE      worker{};
  bool        compile{};
  int         page{};

  State(bool value, int index): compile(value), page(index) {
    worker = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, run, this, 0, nullptr));
  }

  static unsigned __stdcall run(void* context) {
    auto& state  = *static_cast<State*>(context);
    state.result = cache_action(state.compile, state.page);
    return 0;
  }

  ~State() {
    if (worker) {
      WaitForSingleObject(worker, INFINITE);
      CloseHandle(worker);
    }
  }
};

CacheJob::CacheJob()  = default;
CacheJob::~CacheJob() = default;

bool CacheJob::start(bool compile, int page) {
  if (busy() || page < 0 || page >= std::ssize(ui::encodings)) return false;
  auto job = std::make_unique<State>(compile, page);
  if (!job->worker) return false;
  state_ = std::move(job);
  return true;
}

bool CacheJob::poll(CacheResult& out) {
  if (!busy() || WaitForSingleObject(state_->worker, 0) != WAIT_OBJECT_0) return false;
  auto complete = std::move(state_);
  out           = std::move(complete->result);
  return true;
}
