module dnc.engine.core.vfs;
import std;

namespace fs = std::filesystem;

namespace engine::vfs {
auto module_path() -> std::string {
  std::error_code ec;
  return fs::read_symlink("/proc/self/exe", ec).native();
}
}  // namespace engine::vfs
