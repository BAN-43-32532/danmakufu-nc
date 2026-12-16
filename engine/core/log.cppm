module;
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
export module dnh.engine.log;
import dnh.engine.core.types;

export namespace engine::log {
class FileLog {
 public:
  FileLog();
  ~FileLog();
  FileLog(FileLog const&)                                  = delete;
  auto               operator=(FileLog const&) -> FileLog& = delete;
  [[nodiscard]] auto open(std::wstring path, std::uint64_t limit = 10ULL * 1024 * 1024) -> status;
  auto               set_limit(std::uint64_t bytes) noexcept -> void;
  auto               write(std::wstring_view message) -> void;
  [[nodiscard]] auto flush() -> status;
  auto               close() -> void;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace engine::log
