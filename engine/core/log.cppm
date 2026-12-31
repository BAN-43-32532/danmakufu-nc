export module dnc.engine.core.log;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.type;

namespace chrono = std::chrono;
namespace fs = std::filesystem;
namespace ranges = std::ranges;

export namespace engine::log {
enum class Level : std::uint8_t { debug, info, warn, error };

struct Record {
  chrono::system_clock::time_point timestamp;
  Level                                 level{Level::info};
  std::string                           channel;
  std::string                           message;
  bool                                  to_file{true};  // Snapshot the file threshold before asynchronous dispatch.
};

[[nodiscard]] auto local_timestamp(chrono::system_clock::time_point timestamp) -> std::string;

struct LogPath {
  std::string_view path, root;
};

[[nodiscard]] auto sanitize_path(LogPath target) -> std::string;
[[nodiscard]] auto sanitize_message(std::string_view message, std::string_view root) -> std::string;

[[nodiscard]] inline auto fingerprint(std::string_view version, std::string_view commit, std::string_view config)
  -> std::string {
  return std::format("dnc {} ({}, {})", version, commit, config);
}

class Ring {
 public:
  static constexpr std::size_t capacity = 2048;
  using Entry                           = Record;

  auto push(Record const& record) -> void {
    std::lock_guard lock{mutex_};
    entries_[next_++ % capacity] = record;
  }

  // The consumer copies only new records and never holds this lock while drawing.
  auto read(std::uint64_t cursor, auto&& receive) const -> std::uint64_t {
    std::lock_guard lock{mutex_};
    if (next_ > capacity) cursor = ranges::max(cursor, next_ - capacity);
    for (; cursor < next_; ++cursor) receive(cursor, entries_[cursor % capacity]);
    return next_;
  }

 private:
  mutable std::mutex          mutex_;
  std::uint64_t               next_{};
  std::array<Entry, capacity> entries_;
};

// Observers run on the writer thread or synchronously in sink-only mode.
using Sink   = Callback<void(Record const&)>;
using SinkId = std::uint64_t;

class FileLog {
 public:
  FileLog();
  ~FileLog();
  FileLog(FileLog const&)                                  = delete;
  auto               operator=(FileLog const&) -> FileLog& = delete;
  [[nodiscard]] auto open(std::string_view path, std::uint64_t limit = 10ULL * 1024 * 1024) -> status;
  [[nodiscard]] auto open(fs::path::string_type path, std::uint64_t limit = 10ULL * 1024 * 1024) -> status;
  auto               set_limit(std::uint64_t bytes) noexcept -> void;
  auto               set_min_level(Level level) noexcept -> void;
  auto               write(std::string_view message, Level level = Level::info, std::string_view channel = {}) -> void;
  // Legacy script diagnostics may contain unpaired UTF-16 surrogates.
  auto write_wide(std::wstring_view message, Level level = Level::info, std::string_view channel = {}) -> void;

  template<std::invocable<Record const&> F>
  auto add_sink(F sink, std::optional<Level> minimum = std::nullopt) -> SinkId {
    if constexpr (std::is_pointer_v<F>)
      if (!sink) return 0;
    return register_sink(Sink(std::move(sink)), minimum);
  }

  [[nodiscard]] auto sink_count() -> std::size_t {
    std::lock_guard lock{sinks_mutex_};
    return sinks_.size();
  }

  auto               remove_sink(SinkId id) -> void;
  [[nodiscard]] auto flush() -> status;
  auto               close() -> void;

 private:
  struct Impl;
  std::atomic<Level> minimum_{Level::info};
  std::mutex         sinks_mutex_;
  SinkId             next_id_{};

  struct Observer {
    Sink                 sink;
    std::optional<Level> minimum;
  };

  std::atomic<Level>         sink_floor_{Level::error};
  std::map<SinkId, Observer> sinks_;
  auto                       register_sink(Sink sink, std::optional<Level> minimum) -> SinkId;
  auto                       dispatch(Record const& record) -> void;
  std::atomic<std::uint64_t> limit_{};
  mutable std::mutex         mutex_;
  std::mutex                 lifecycle_;
  std::unique_ptr<Impl>      impl_;
};
}  // namespace engine::log
