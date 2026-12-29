module;
#include <version>
#include <windows.h>
module dnc.engine.session.vfs_host;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;

namespace engine::runtime {
auto identity(std::string const& path) -> FileIdentity {
  auto h = CreateFileW(
    io::extended_path(io::native_path(path)).c_str(),
    FILE_READ_ATTRIBUTES,
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
    nullptr,
    OPEN_EXISTING,
    0,
    nullptr
  );
  if (h == INVALID_HANDLE_VALUE) return {};
  FILE_BASIC_INFO            basic{};
  BY_HANDLE_FILE_INFORMATION file{};
  bool const                 ok =
    GetFileInformationByHandle(h, &file) && GetFileInformationByHandleEx(h, FileBasicInfo, &basic, sizeof basic);
  if (!CloseHandle(h) || !ok) return {};
  return {
    .index  = (std::uint64_t{file.nFileIndexHigh} << 32u) | file.nFileIndexLow,
    .change = static_cast<std::uint64_t>(basic.ChangeTime.QuadPart),
    .write  = static_cast<std::uint64_t>(basic.LastWriteTime.QuadPart),
    .length = (std::uint64_t{file.nFileSizeHigh} << 32u) | file.nFileSizeLow,
    .volume = file.dwVolumeSerialNumber
  };
}
}  // namespace engine::runtime
