module;
#ifdef _WIN32
#  include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#  include <windows.h>
#endif

module dnc.engine.core.log;
import std;
import dnc.vendor.spdlog;
import dnc.engine.core.types;
import dnc.engine.assets.unicode;

namespace engine::log {
auto sanitize_path(LogPath target) -> std::wstring {
  auto const [path, root] = target;
  // Only lexical reduction is needed. Do not consult the process working directory
  // or pull the filesystem and locale backends into the configuration utility.
  auto normalize          = [](std::wstring_view input) {
    std::wstring text(input);
    std::ranges::replace(text, L'\\', L'/');
    std::wstring_view rest(text);
    bool const        unc = rest.starts_with(L"//");
    std::wstring      result;
    if (unc) result = L"//";
    else if (rest.size() > 1 && rest[1] == L':') {
      result = rest.substr(0, 2);
      rest.remove_prefix(2);
      if (rest.starts_with(L'/')) result += L'/';
    } else if (rest.starts_with(L'/')) result = L"/";
    auto const                     boundary = result.size();
    std::vector<std::wstring_view> parts;
    for (auto part: rest | std::views::split(L'/')) {
      std::wstring_view name(part);
      if (name.empty() || name == L".") continue;
      if (name == L"..") {
        if (parts.size() > (unc ? 2u : 0u) && parts.back() != L"..") parts.pop_back();
        else if (!boundary) parts.push_back(name);
      } else parts.push_back(name);
    }
    for (auto part: parts) {
      if (result.size() > boundary) result += L'/';
      result.append(part);
    }
    if (!result.empty() && rest.ends_with(L'/') && !result.ends_with(L'/')) result += L'/';
    return result;
  };
  auto value = normalize(path);
  auto base  = normalize(root);
  while (base.size() > 1 && base.ends_with(L'/')) base.pop_back();
  auto matches = [&] {
    if (base.empty() || base.size() > value.size()) return false;
#ifdef _WIN32
    if (base.size() > std::size_t(INT_MAX)) return false;
    return CompareStringOrdinal(value.data(), int(base.size()), base.data(), int(base.size()), TRUE) == CSTR_EQUAL;
#else
    return value.starts_with(base);
#endif
  };
  if (matches()) {
    if (value.size() == base.size()) return L".";
    if (value[base.size()] == L'/') return value.substr(base.size() + 1);
  }
  if (
    value.starts_with(L'/') || (value.size() > 1 && value[1] == L':') || value.starts_with(L"../") || value == L".."
  ) {
    if (
      (path.starts_with(L"//") || path.starts_with(L"\\\\"))
      && std::ranges::count(value, L'/') < (value.starts_with(L"//") ? 4 : 3)
    )
      return L"<external>";
    auto file = value.substr(value.find_last_of(L"/:") + 1);
    if (file.empty() || file == L"..") return L"<external>";
    return L"<external>/" + file;
  }
  return value;
}

// Legacy diagnostics can embed paths in brackets, quotes or nested compiler messages.
auto sanitize_message(std::wstring_view message, std::wstring_view root) -> std::wstring {
  std::wstring result;
  std::size_t  start{};
  for (std::size_t i = 0; i + 2 < message.size(); ++i) {
    auto slash = [](wchar_t c) { return c == L'/' || c == L'\\'; };
    if (
      !(message[i + 1] == L':' && slash(message[i + 2]))
      && !(slash(message[i]) && slash(message[i + 1]) && (!i || message[i - 1] != L':'))
    )
      continue;
    auto end = message.find_first_of(L"\r\n]\"'<>|", i);
    if (end == std::wstring_view::npos) end = message.size();
    result.append(message.substr(start, i - start))
      .append(sanitize_path({.path = message.substr(i, end - i), .root = root}));
    start = end;
    i     = end - 1;
  }
  result.append(message.substr(start));
  return result;
}

namespace {
[[nodiscard]] auto to_local_time(std::chrono::sys_seconds time, std::tm& out) noexcept -> bool {
  using namespace std::chrono;
#ifdef _WIN32
  auto const     date = floor<days>(time);
  year_month_day day{date};
  hh_mm_ss       clock{time - date};
  SYSTEMTIME     utc{
    static_cast<WORD>(int(day.year())),
    static_cast<WORD>(unsigned(day.month())),
    0,
    static_cast<WORD>(unsigned(day.day())),
    static_cast<WORD>(clock.hours().count()),
    static_cast<WORD>(clock.minutes().count()),
    static_cast<WORD>(clock.seconds().count()),
    0
  };
  SYSTEMTIME local{};
  if (!SystemTimeToTzSpecificLocalTimeEx(nullptr, &utc, &local)) return false;
  out.tm_year = local.wYear - 1900;
  out.tm_mon  = local.wMonth - 1;
  out.tm_mday = local.wDay;
  out.tm_hour = local.wHour;
  out.tm_min  = local.wMinute;
  out.tm_sec  = local.wSecond;
#else
  auto           local = current_zone()->to_local(time);
  auto           date  = floor<days>(local);
  year_month_day day{date};
  hh_mm_ss       clock{local - date};
  out.tm_year = int(day.year()) - 1900;
  out.tm_mon  = int(unsigned(day.month())) - 1;
  out.tm_mday = int(unsigned(day.day()));
  out.tm_hour = int(clock.hours().count());
  out.tm_min  = int(clock.minutes().count());
  out.tm_sec  = int(clock.seconds().count());
#endif
  return true;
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
      if ((b & 0xc0u) != 0x80) break;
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

// The configuration tool also links FileLog. Keep its timestamp path integer-only.
void append_field(std::string& line, auto value, std::string_view separator, std::size_t width = 2) {
  auto const digits = std::to_string(value);
  if (digits.size() < width) line.append(width - digits.size(), '0');
  line.append(digits).append(separator);
}

void append_clock(std::string& line, std::tm const& local, std::chrono::milliseconds millis) {
  append_field(line, local.tm_hour, ":");
  append_field(line, local.tm_min, ":");
  append_field(line, local.tm_sec, ".");
  append_field(line, millis.count(), "", 3);
}

constexpr std::string_view labels[]{"DEBUG", "INFO", "WARN", "ERROR"};

// A sink can forward to another log synchronously. Check the full chain
// before entering a log or waiting for its own asynchronous worker.
struct Dispatch {
  FileLog const*  log{};
  Dispatch const* caller{};
};

thread_local Dispatch const* consumer{};

[[nodiscard]] auto dispatching(FileLog const* log) noexcept -> bool {
  for (auto frame = consumer; frame; frame = frame->caller)
    if (frame->log == log) return true;
  return false;
}
}  // namespace

auto local_timestamp(std::chrono::system_clock::time_point timestamp) -> std::string {
  using namespace std::chrono;
  auto const secs = floor<seconds>(timestamp);
  std::tm    local{};
  if (!to_local_time(secs, local)) return "--:--:--.---";
  std::string result;
  append_clock(result, local, duration_cast<milliseconds>(timestamp - secs));
  return result;
}

struct FileLog::Impl {
  struct FlushState {
    std::mutex              mutex;
    std::condition_variable completed;
    std::optional<status>   result;

    auto signal(status value) noexcept -> void {
      std::scoped_lock lock(mutex);
      result = value;
      completed.notify_one();
    }

    auto wait() noexcept -> status {
      std::unique_lock lock(mutex);
      completed.wait(lock, [&] { return result.has_value(); });
      return result.value_or(status(std::unexpected(error::platform_unavailable)));
    }
  };

  struct Event {
    Record      record{};
    // flush() waits synchronously until signal() releases the request mutex.
    FlushState* flush{};
  };

  FileLog&                   owner;
  io::Path                   path, backup;
  std::atomic<std::uint64_t> limit{};
  std::mutex                 mutex;
  bridge::Queue*             queue{};
  bool                       failed{};
  io::File                   file;
  std::uint64_t              size{};
  std::optional<Record>      previous;
  unsigned                   repeats{};

  explicit Impl(FileLog& parent): owner(parent) {}

  ~Impl() { shutdown(); }

  auto post(std::unique_ptr<Event> event) -> bool {
    std::scoped_lock lock(mutex);
    if (!queue) return false;
    // A closed queue leaves ownership here. A live queue drains every opaque
    // event exactly once in receive(), including during shutdown.
    bridge::post(queue, event.release());
    return true;
  }

  auto shutdown() noexcept -> void {
    bridge::Queue* pending;
    {
      std::scoped_lock lock(mutex);
      pending = std::exchange(queue, nullptr);
    }
    bridge::close(pending);
    if (!file.close()) failed = true;
  }

  [[nodiscard]] auto reopen_append() -> bool {
    auto opened = io::File::append(path);
    if (!opened) return false;
    auto const end = opened->size();
    if (!end) return false;
    size = *end;
    if (!size) {
      constexpr auto bom = std::string_view("\xef\xbb\xbf");
      if (!opened->write(0, std::as_bytes(std::span(bom)))) return false;
      size = bom.size();
    }
    file = std::move(*opened);
    return true;
  }

  [[nodiscard]] auto rotate(bool allow_fallback = true) -> bool {
    if (!file.close()) failed = true;
    if (!io::replace(path, backup) && !allow_fallback) return false;
    return reopen_append();
  }

  [[nodiscard]] auto start() -> bool {
    if (!reopen_append()) return false;
    if (size >= 2) {
      auto header = std::uint16_t{};
      auto reader = io::File::reader(path);
      if (!reader || !reader->read_exact(0, std::as_writable_bytes(std::span(&header, 1))) || !reader->close())
        return false;
      if (header == 0xfeff && !rotate(false)) return false;
    }

    queue = bridge::create(this, receive);
    return true;
  }

  auto emit(Record const& record) -> void {
    if (!file && !reopen_append()) failed = true;
    auto const seconds = std::chrono::floor<std::chrono::seconds>(record.timestamp);
    auto const millis  = std::chrono::duration_cast<std::chrono::milliseconds>(record.timestamp - seconds);
    std::tm    local{};
    if (!file || !to_local_time(seconds, local)) failed = true;
    else {
      auto line = std::string{};
      line.reserve(32 + record.channel.size() + record.message.size());
      append_field(line, local.tm_year + 1900, "/", 4);
      append_field(line, local.tm_mon + 1, "/");
      append_field(line, local.tm_mday, " ");
      append_clock(line, local, millis);
      line.push_back(' ');
      line.append("[").append(labels[std::to_underlying(record.level)]).append("]");
      if (!record.channel.empty()) line.append("[").append(record.channel).append("]");
      line.append(" ").append(record.message).append("\r\n");
      if (!file.write(size, std::as_bytes(std::span(line)))) failed = true;
      size += line.size();
      if (size > limit.load(std::memory_order_relaxed) && !rotate()) failed = true;
    }
    owner.dispatch(record);
  }

  auto finish_run() -> void {
    if (repeats && previous) {
      previous->message = "[repeated " + std::to_string(repeats) + " times]";
      emit(*previous);
      repeats = 0;
    }
    previous.reset();
  }

  auto consume(Record record) -> void {
    if (!record.to_file) return owner.dispatch(record);
    if (
      previous
      && record.channel != "script"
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
    if (!file || !file.flush()) failed = true;
    if (failed) return std::unexpected(error::platform_unavailable);
    return {};
  }

  // The argument types and order are fixed by the callback ABI.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  static auto receive(void* context, void* data) noexcept -> void {
    auto&          self = *static_cast<Impl*>(context);
    Dispatch const frame{&self.owner, consumer};
    consumer = &frame;
    std::unique_ptr<Event> event(static_cast<Event*>(data));
    if (!event) {
      if (!self.drain()) self.failed = true;
    } else if (event->flush) event->flush->signal(self.drain());
    else self.consume(std::move(event->record));
    consumer = frame.caller;
  }
};

FileLog::FileLog() = default;

FileLog::~FileLog() { close(); }

auto FileLog::current() -> std::shared_ptr<Impl> {
  std::scoped_lock lock(mutex_);
  return impl_;
}

auto FileLog::open(io::Path path, std::uint64_t limit) -> status {
  if (dispatching(this)) return std::unexpected(error::invalid_handle);
  std::scoped_lock      lifecycle(lifecycle_);
  std::shared_ptr<Impl> old;
  {
    std::scoped_lock lock(mutex_);
    old = std::move(impl_);
  }
  if (old) old->shutdown();
  std::shared_ptr<Impl> next = std::make_unique<Impl>(*this);
  next->path                 = std::move(path);
  next->backup               = next->path;
  next->backup              += std::filesystem::path::value_type{'_'};
  next->limit                = limit;
  if (!next->start()) return std::unexpected(error::platform_unavailable);
  std::scoped_lock lock(mutex_);
  impl_ = std::move(next);
  return {};
}

auto FileLog::set_limit(std::uint64_t bytes) noexcept -> void {
  if (auto impl = current()) impl->limit.store(bytes, std::memory_order_relaxed);
}

auto FileLog::set_min_level(Level level) noexcept -> void { minimum_.store(level, std::memory_order_relaxed); }

auto FileLog::write(std::string_view message, Level level, std::string_view channel) -> void {
  auto const disk = level >= minimum_.load(std::memory_order_relaxed);
  if (dispatching(this) || (!disk && level < sink_floor_.load()) || level > Level::error) return;
  if (auto impl = current())
    impl->post(
      std::make_unique<Impl::Event>(
        Record{std::chrono::system_clock::now(), level, clean(channel), clean(message), disk}
      )
    );
  else {
    Dispatch const frame{this, consumer};
    consumer = &frame;
    dispatch({std::chrono::system_clock::now(), level, clean(channel), clean(message), disk});
    consumer = frame.caller;
  }
}

auto FileLog::write_wide(std::wstring_view message, Level level, std::string_view channel) -> void {
  if (level < minimum_.load(std::memory_order_relaxed) && level < sink_floor_.load()) return;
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

auto FileLog::register_sink(Sink sink, std::optional<Level> minimum) -> SinkId {
  std::scoped_lock lock(sinks_mutex_);
  sinks_.emplace(++next_id_, Observer{std::move(sink), minimum});
  if (minimum && *minimum < sink_floor_.load()) sink_floor_.store(*minimum);
  return next_id_;
}

auto FileLog::remove_sink(SinkId id) -> void {
  decltype(sinks_)::node_type removed;
  std::scoped_lock            lock(sinks_mutex_);
  removed    = sinks_.extract(id);
  auto floor = Level::error;
  for (auto const& [key, observer]: sinks_)
    if (observer.minimum) floor = std::min(floor, *observer.minimum);
  sink_floor_.store(floor);
}

auto FileLog::dispatch(Record const& record) -> void {
  std::vector<Sink> targets;
  {
    std::scoped_lock lock(sinks_mutex_);
    targets.reserve(sinks_.size());
    for (auto const& [id, observer]: sinks_)
      if (observer.minimum ? record.level >= *observer.minimum : record.to_file) targets.push_back(observer.sink);
  }
  for (auto const& sink: targets) sink(record);
}

auto FileLog::flush() -> status {
  auto impl = current();
  if (!impl || dispatching(this)) return std::unexpected(error::invalid_handle);
  Impl::FlushState request;
  if (!impl->post(std::make_unique<Impl::Event>(Record{}, &request))) return std::unexpected(error::invalid_handle);
  return request.wait();
}

auto FileLog::close() -> void {
  if (dispatching(this)) return;
  std::scoped_lock      lifecycle(lifecycle_);
  std::shared_ptr<Impl> old;
  {
    std::scoped_lock lock(mutex_);
    old = std::move(impl_);
  }
  if (old) old->shutdown();
}
}  // namespace engine::log
