module dnc.engine.core.vfs;
import std;

namespace engine::vfs {
auto module_path() -> std::string {
  std::error_code ec;
  return std::filesystem::read_symlink("/proc/self/exe", ec).native();
}
}  // namespace engine::vfs
