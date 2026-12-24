module;
#include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#include <windows.h>
module dnc.config.platform;
import std;
import dnc.engine.assets.image;
import dnc.engine.core.types;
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

namespace desktop {
auto icon_mask() -> std::vector<std::uint8_t> {
  auto module_handle = GetModuleHandleW(nullptr);
  auto resource      = [&](unsigned short id, unsigned short type) -> std::span<std::byte const> {
    auto info = FindResourceW(module_handle, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(type));
    if (!info) return {};
    auto data = LockResource(LoadResource(module_handle, info));
    if (!data) return {};
    return {static_cast<std::byte const*>(data), SizeofResource(module_handle, info)};
  };
  // RT_GROUP_ICON entries use zero width and height for the 256 px PNG.
  auto group = resource(100, 14);
  for (std::size_t pos = 6; pos + 14 <= group.size(); pos += 14) {
    if (group[pos] != std::byte{} || group[pos + 1] != std::byte{}) continue;
    auto id    = std::bit_cast<unsigned short>(std::array{group[pos + 12], group[pos + 13]});
    auto image = engine::image::decode(resource(id, 3));
    if (!image || image->width != 256 || image->height != 256) return {};
    std::vector<std::uint8_t> mask(256 * 256);
    // Alpha alone is a disc. Preserve the light half and eye of the two-tone logo.
    for (std::size_t i = 0; i < mask.size(); ++i) {
      auto const* pixel = image->rgba.data() + 4 * i;
      int         gray  = (int(pixel[0]) + pixel[1] + pixel[2]) / 3;
      mask[i]           = std::uint8_t(std::clamp(gray - 96, 0, 80) * pixel[3] / 80);
    }
    return mask;
  }
  return {};
}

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

auto module_directory() -> std::wstring {
  std::wstring dir(32768, L'\0');
  auto const   length = GetModuleFileNameW(nullptr, dir.data(), DWORD(dir.size()));
  if (!length || length >= dir.size()) return {};
  dir.resize(dir.find_last_of(L"\\/", length) + 1);
  return dir;
}

auto remove_files(std::wstring const& path, std::function_ref<bool(std::wstring_view)> matches, Removal& result)
  -> void {
  auto dir   = engine::io::extended_path(path);
  auto attrs = GetFileAttributesW(dir.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) return;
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
  WIN32_FIND_DATAW item{};
  auto             find = FindFirstFileW(engine::io::extended_path(dir + L"\\*").c_str(), &item);
  bool             keep = false;
  if (find != INVALID_HANDLE_VALUE) {
    do {
      std::wstring_view name = item.cFileName;
      if (name == L"." || name == L"..") continue;
      if ((item.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) || !matches(name)) {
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
  CloseHandle(pin);
  if (!keep && !RemoveDirectoryW(dir.c_str()) && GetLastError() != ERROR_DIR_NOT_EMPTY) ++result.failures;
}

auto run(std::wstring const& dir, std::wstring const& exe, std::wstring args) -> std::optional<ProcessResult> {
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
        engine::io::extended_path(exe).c_str(),
        args.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        dir.c_str(),
        &startup,
        &pi
      ))
    return {};
  Handle process{pi.hProcess}, thread{pi.hThread};
  if (!CloseHandle(std::exchange(output.h, nullptr))) return {};
  std::string text;
  char        buffer[1024]{};
  DWORD       n = 0, code = 1;
  for (;;) {
    if (!ReadFile(input.h, buffer, sizeof buffer, &n, nullptr)) {
      if (GetLastError() != ERROR_BROKEN_PIPE) return {};
      break;
    }
    if (!n) break;
    text.append(buffer, n);
  }
  if (WaitForSingleObject(process.h, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess(process.h, &code)) return {};
  return ProcessResult{std::move(text), code};
}
}  // namespace desktop
