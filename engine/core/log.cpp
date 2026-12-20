module;
#include <cstdio>
#include <ctime>

#include "log_spdlog_bridge.hpp"
module dnc.engine.log;
import std;
import dnc.engine.unicode;

namespace engine::log {
namespace {
[[nodiscard]] auto open_log_file(std::filesystem::path const& path, bool append) noexcept -> std::FILE* {
#ifdef _WIN32
  return _wfopen(path.c_str(), append ? L"ab+" : L"wb");
#else
  return std::fopen(path.c_str(), append ? "ab+" : "wb");
#endif
}

[[nodiscard]] auto seek_log64(std::FILE* file, std::int64_t offset, int origin) noexcept -> bool {
#ifdef _WIN32
  return _fseeki64(file, offset, origin) == 0;
#else
  return fseeko(file, static_cast<off_t>(offset), origin) == 0;
#endif
}

[[nodiscard]] auto tell_log64(std::FILE* file) noexcept -> std::int64_t {
#ifdef _WIN32
  return _ftelli64(file);
#else
  return static_cast<std::int64_t>(ftello(file));
#endif
}

[[nodiscard]] auto to_local_time(std::time_t time, std::tm& out) noexcept -> bool {
#ifdef _WIN32
  return localtime_s(&out, &time) == 0;
#else
  return localtime_r(&time, &out) != nullptr;
#endif
}

// Keep well-formed subsequences byte-for-byte. Reject overlong sequences,
// encoded surrogates and code points outside the Unicode range.
auto clean(std::string_view input) -> std::string {
  std::string result;
  result.reserve(input.size());
  while (!input.empty()) {
    auto const     lead   = static_cast<unsigned char>(input[0]);
    unsigned const length = lead < 0x80 ? 1 : lead < 0xc2 ? 0 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : lead < 0xf5 ? 4 : 0;
    unsigned       n      = 1;
    while (n < length && n < input.size()) {
      auto const b = static_cast<unsigned char>(input[n]);
      if ((b & 0xc0) != 0x80) break;
      if (
        n == 1
        && ((lead == 0xe0 && b < 0xa0) || (lead == 0xed && b >= 0xa0) || (lead == 0xf0 && b < 0x90) || (lead == 0xf4 && b >= 0x90))
      )
        break;
      ++n;
    }
    if (n == length) result.append(input.substr(0, n));
    else result.append("\xef\xbf\xbd");
    input.remove_prefix(n);
  }
  return result;
}

constexpr std::string_view labels[]{"DEBUG", "INFO", "WARN", "ERROR"};
thread_local FileLog*      consumer{};
}  // namespace

struct FileLog::Impl {
  struct FlushState {
    std::mutex              mutex;
    std::condition_variable completed;
    std::optional<status>   result;

    auto signal(status value) noexcept -> void {
      std::lock_guard lock(mutex);
      result = value;
      completed.notify_one();
    }

    auto wait() noexcept -> status {
      std::unique_lock lock(mutex);
      completed.wait(lock, [&] { return result.has_value(); });
      return *result;
    }
  };

  using FlushRequest = std::shared_ptr<FlushState>;
  using Event        = std::variant<Record, FlushRequest>;

  FileLog&                   owner;
  std::filesystem::path      path, backup;
  std::atomic<std::uint64_t> limit{};
  std::mutex                 mutex;
  bridge::Queue*             queue{};
  bool                       failed{};
  std::FILE*                 file{};
  std::uint64_t              size{};
  std::optional<Record>      previous;
  unsigned                   repeats{};

  explicit Impl(FileLog& parent): owner(parent) {}

  ~Impl() { shutdown(); }

  auto post(Event event) -> bool {
    std::lock_guard lock(mutex);
    if (!queue) return false;
    bridge::post(queue, new Event(std::move(event)));
    return true;
  }

  auto shutdown() noexcept -> void {
    bridge::Queue* pending;
    {
      std::lock_guard lock(mutex);
      pending = std::exchange(queue, nullptr);
    }
    bridge::close(pending);
    if (file) std::fclose(std::exchange(file, nullptr));
  }

  [[nodiscard]] auto reopen_append() -> bool {
    file = open_log_file(path, true);
    if (!file || !seek_log64(file, 0, SEEK_END)) {
      if (file) std::fclose(std::exchange(file, nullptr));
      return false;
    }
    auto const end = tell_log64(file);
    if (end < 0) {
      std::fclose(std::exchange(file, nullptr));
      return false;
    }
    size = static_cast<std::uint64_t>(end);
    if (!size) {
      if (std::fwrite("\xef\xbb\xbf", 1, 3, file) != 3) {
        std::fclose(std::exchange(file, nullptr));
        return false;
      }
      size = 3;
    }
    return true;
  }

  [[nodiscard]] auto rotate(bool allow_fallback = true) -> bool {
    if (file && std::fclose(std::exchange(file, nullptr)) != 0) failed = true;
    std::error_code ec;
    std::filesystem::rename(path, backup, ec);
    if (ec) { return allow_fallback && reopen_append(); }
    file = open_log_file(path, false);
    if (!file) return allow_fallback && reopen_append();
    size = 3;
    if (std::fwrite("\xef\xbb\xbf", 1, 3, file) != 3) {
      std::fclose(std::exchange(file, nullptr));
      return false;
    }
    return true;
  }

  [[nodiscard]] auto start() -> bool {
    if (!reopen_append()) return false;
    if (size >= 2) {
      if (!seek_log64(file, 0, SEEK_SET)) return false;
      auto const first  = std::fgetc(file);
      auto const second = std::fgetc(file);
      if (!seek_log64(file, 0, SEEK_END)) return false;
      if (first == 255 && second == 254 && !rotate(false)) return false;
    }
    queue = bridge::create(this, receive);
    return true;
  }

  auto emit(Record const& record) -> void {
    if (!file && !reopen_append()) failed = true;
    auto const seconds = std::chrono::floor<std::chrono::seconds>(record.timestamp);
    auto const millis  = std::chrono::duration_cast<std::chrono::milliseconds>(record.timestamp - seconds).count();
    auto const time    = std::chrono::system_clock::to_time_t(seconds);
    std::tm    local{};
    if (!file || !to_local_time(time, local)) failed = true;
    else {
      auto line = std::format(
        "{:04}/{:02}/{:02} {:02}:{:02}:{:02}.{:03} [{}]",
        local.tm_year + 1900,
        local.tm_mon + 1,
        local.tm_mday,
        local.tm_hour,
        local.tm_min,
        local.tm_sec,
        millis,
        labels[std::to_underlying(record.level)]
      );
      if (!record.channel.empty()) line.append("[").append(record.channel).append("]");
      line.append(" ").append(record.message).append("\r\n");
      if (std::fwrite(line.data(), 1, line.size(), file) != line.size() || std::fflush(file) != 0) failed = true;
      size += line.size();
      if (size > limit.load(std::memory_order_relaxed) && !rotate()) failed = true;
    }
    owner.dispatch(record);
  }

  auto finish_run() -> void {
    if (repeats) {
      previous->message = std::format("[repeated {} times]", repeats);
      emit(*previous);
      repeats = 0;
    }
    previous.reset();
  }

  auto consume(Record record) -> void {
    if (
      previous
      && previous->level == record.level
      && previous->channel == record.channel
      && previous->message == record.message
    ) {
      previous->timestamp = record.timestamp;
      if (++repeats == 1000) finish_run();
      return;
    }
    finish_run();
    emit(record);
    if (size > 3) previous = std::move(record);  // Never fold across a rotation.
  }

  auto drain() -> status {
    finish_run();
    if (!file || std::fflush(file) != 0) failed = true;
    if (failed) return std::unexpected(error::platform_unavailable);
    return {};
  }

  static auto receive(void* context, void* data) noexcept -> void {
    auto& self = *static_cast<Impl*>(context);
    consumer   = &self.owner;
    std::unique_ptr<Event> event(static_cast<Event*>(data));
    if (!event) (void) self.drain();
    else if (auto* record = std::get_if<Record>(event.get())) self.consume(std::move(*record));
    else std::get<FlushRequest>(*event)->signal(self.drain());
    consumer = nullptr;
  }
};

FileLog::FileLog() = default;

FileLog::~FileLog() { close(); }

auto FileLog::current() -> std::shared_ptr<Impl> {
  std::lock_guard lock(mutex_);
  return impl_;
}

auto FileLog::open(std::filesystem::path path, std::uint64_t limit) -> status {
  if (consumer == this) return std::unexpected(error::invalid_handle);
  std::lock_guard       lifecycle(lifecycle_);
  std::shared_ptr<Impl> old;
  {
    std::lock_guard lock(mutex_);
    old = std::move(impl_);
  }
  if (old) old->shutdown();
  std::shared_ptr<Impl> next = std::make_unique<Impl>(*this);
  next->path                 = std::move(path);
  next->backup               = next->path;
  next->backup              += "_";
  next->limit                = limit;
  if (!next->start()) return std::unexpected(error::platform_unavailable);
  std::lock_guard lock(mutex_);
  impl_ = std::move(next);
  return {};
}

auto FileLog::set_limit(std::uint64_t bytes) noexcept -> void {
  if (auto impl = current()) impl->limit.store(bytes, std::memory_order_relaxed);
}

auto FileLog::set_min_level(Level level) noexcept -> void { minimum_.store(level, std::memory_order_relaxed); }

auto FileLog::write(std::string_view message, Level level, std::string_view channel) -> void {
  if (consumer == this || level < minimum_.load(std::memory_order_relaxed) || level > Level::error) return;
  if (auto impl = current())
    impl->post(Record{std::chrono::system_clock::now(), level, clean(channel), clean(message)});
}

auto FileLog::write_wide(std::wstring_view message, Level level, std::string_view channel) -> void {
  if (level < minimum_.load(std::memory_order_relaxed)) return;
  if (auto bytes = text::to_utf8(message)) return write(*bytes, level, channel);
  std::string bytes;
  while (!message.empty()) {
    auto const start = message;
    auto const cp    = text::take_point(message);
    if (text::scalar(cp))
      bytes += text::to_utf8(start.substr(0, start.size() - message.size())).value_or("\xef\xbf\xbd");
    else bytes += "\xef\xbf\xbd";
  }
  write(bytes, level, channel);
}

auto FileLog::add_sink(Sink sink) -> SinkId {
  if (!sink) return 0;
  std::shared_ptr<Sink> target = std::make_unique<Sink>(std::move(sink));
  std::lock_guard       lock(sinks_mutex_);
  sinks_.emplace(++next_id_, std::move(target));
  return next_id_;
}

auto FileLog::remove_sink(SinkId id) -> void {
  decltype(sinks_)::node_type removed;
  std::lock_guard             lock(sinks_mutex_);
  removed = sinks_.extract(id);
}

auto FileLog::dispatch(Record const& record) -> void {
  std::vector<std::shared_ptr<Sink>> targets;
  {
    std::lock_guard lock(sinks_mutex_);
    targets.reserve(sinks_.size());
    for (auto const& [id, sink]: sinks_) targets.push_back(sink);
  }
  for (auto const& sink: targets) (*sink)(record);
}

auto FileLog::flush() -> status {
  auto impl = current();
  if (!impl || consumer == this) return std::unexpected(error::invalid_handle);
  std::shared_ptr<Impl::FlushState> request = std::make_unique<Impl::FlushState>();
  if (!impl->post(request)) return std::unexpected(error::invalid_handle);
  return request->wait();
}

auto FileLog::close() -> void {
  if (consumer == this) return;
  std::lock_guard       lifecycle(lifecycle_);
  std::shared_ptr<Impl> old;
  {
    std::lock_guard lock(mutex_);
    old = std::move(impl_);
  }
  if (old) old->shutdown();
}
}  // namespace engine::log
