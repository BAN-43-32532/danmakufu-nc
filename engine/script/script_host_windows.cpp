module;
#include <version>
#include <windows.h>

module dnc.engine.script.client;
import std;
import dnc.engine.core.directory;

namespace engine::runtime {
auto client_thread_id() noexcept -> std::uint64_t { return GetCurrentThreadId(); }

auto local_datetime() -> std::wstring {
  SYSTEMTIME date{};
  GetLocalTime(&date);
  return std::format(
    L"{:04}{:02}{:02}{:02}{:02}{:02}", date.wYear, date.wMonth, date.wDay, date.wHour, date.wMinute, date.wSecond
  );
}

auto script_listing(std::wstring const& dir, bool directories) -> std::vector<std::wstring> {
  std::vector<std::wstring> result;
  WIN32_FIND_DATAW          data{};
  auto                      handle = FindFirstFileW(io::extended_path(dir + L"*.*").c_str(), &data);
  if (handle == INVALID_HANDLE_VALUE) return result;
  std::unique_ptr<void, decltype(&FindClose)> search{handle, FindClose};
  do {
    std::wstring_view name = data.cFileName;
    if (
      name == L"."
      || name == L".."
      || static_cast<bool>(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directories
    )
      continue;
    result.emplace_back(dir + data.cFileName);
    if (directories) result.back() += L'\\';
  } while (FindNextFileW(search.get(), &data));
  if (GetLastError() != ERROR_NO_MORE_FILES || !FindClose(search.release())) return {};
  return result;
}

auto disk_name_native(std::wstring path) -> std::wstring {
  if (script::CompiledScript::directory().empty() || path.empty() || path.find_first_of(L"*?") != path.npos)
    return path;
  WIN32_FIND_DATAW info{};
  auto             h = FindFirstFileW(io::extended_path(path).c_str(), &info);
  if (h == INVALID_HANDLE_VALUE) return path;
  if (!FindClose(h)) return path;
  auto const sep   = path.find_last_of(L"/\\");
  auto const start = sep == path.npos ? 0 : sep + 1;
  if (CompareStringOrdinal(path.c_str() + start, -1, info.cFileName, -1, TRUE) == CSTR_EQUAL)
    path.replace(start, path.npos, info.cFileName);
  return path;
}
}  // namespace engine::runtime
