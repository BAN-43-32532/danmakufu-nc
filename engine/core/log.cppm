export module dnc.engine.log;
import std;
import dnc.engine.core.types;

export namespace engine::log {
enum class Level : std::uint8_t { debug, info, warn, error };

struct Record {
  std::chrono::system_clock::time_point timestamp;
  Level level{Level::info};
  std::string channel;
  std::string message;
};

// Observers run sequentially on the writer thread and must never raise exceptions.
using Sink = std::function<void(Record const&)>;
using SinkId = std::uint64_t;

class FileLog {
 public:
  FileLog();
  ~FileLog();
  FileLog(FileLog const&)                                  = delete;
  auto               operator=(FileLog const&) -> FileLog& = delete;
  [[nodiscard]] auto open(std::filesystem::path path, std::uint64_t limit = 10ULL * 1024 * 1024) -> status;
  auto               set_limit(std::uint64_t bytes) noexcept -> void;
  auto set_min_level(Level level) noexcept -> void;
  auto write(std::string_view message, Level level = Level::info, std::string_view channel = {}) -> void;
  auto write_wide(std::wstring_view message, Level level = Level::info, std::string_view channel = {}) -> void;
  auto add_sink(Sink sink) -> SinkId;
  auto remove_sink(SinkId id) -> void;
  [[nodiscard]] auto flush() -> status;
  auto               close() -> void;

 private:
  struct Impl;
  std::atomic<Level> minimum_{Level::info};
  std::mutex sinks_mutex_;
  SinkId next_id_{};
  std::map<SinkId, std::shared_ptr<Sink>> sinks_;
  auto dispatch(Record const& record) -> void;
  auto current() -> std::shared_ptr<Impl>;
  mutable std::mutex    mutex_;
  std::mutex            lifecycle_;
  std::shared_ptr<Impl> impl_;
};
}  // namespace engine::log
