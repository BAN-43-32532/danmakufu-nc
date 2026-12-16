module;
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <memory>
#include <mutex>
#include <spdlog/async_logger.h>
#include <spdlog/details/thread_pool.h>
#include <spdlog/sinks/callback_sink.h>
#include <string>
#include <string_view>
#include <utility>
#include <windows.h>
module dnh.engine.log;
import dnh.engine.unicode;

namespace engine::log {
struct FileLog::Impl {
  std::wstring                                  path, backup;
  std::atomic<std::uint64_t>                    limit{};
  std::atomic<bool>                             failed{}, pending{};
  std::mutex                                    barrier;
  std::FILE*                                    file{};
  std::uint64_t                                 size{};
  std::shared_ptr<spdlog::details::thread_pool> worker;
  std::shared_ptr<spdlog::async_logger>         logger;

  ~Impl() {
    worker.reset();
    logger.reset();
    if (file) std::fclose(file);
  }

  [[nodiscard]] auto rotate() -> bool {
    if (file) {
      auto const closed = std::fclose(std::exchange(file, nullptr));
      if (closed != 0) return false;
    }
    if (!MoveFileExW(path.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
    file = _wfopen(path.c_str(), L"wb");
    size = 3;
    return file && std::fwrite("\xef\xbb\xbf", 1, 3, file) == 3;
  }

  [[nodiscard]] auto start() -> bool {
    file = _wfopen(path.c_str(), L"ab+");
    if (!file || _fseeki64(file, 0, SEEK_END) != 0) return false;
    auto const end = _ftelli64(file);
    if (end < 0) return false;
    size = static_cast<std::uint64_t>(end);
    if (!size) {
      if (std::fwrite("\xef\xbb\xbf", 1, 3, file) != 3) return false;
      size = 3;
    } else {
      if (_fseeki64(file, 0, SEEK_SET) != 0) return false;
      auto const first  = std::fgetc(file);
      auto const second = std::fgetc(file);
      if (_fseeki64(file, 0, SEEK_END) != 0) return false;
      if (first == 255 && second == 254 && !rotate()) return false;
    }
    // One consumer preserves rotation order. Backpressure never discards a message.
    worker    = std::make_shared<spdlog::details::thread_pool>(8192, 1);
    auto sink = std::make_shared<spdlog::sinks::callback_sink_st>([this](spdlog::details::log_msg const& msg) {
      if (msg.level == spdlog::level::critical) {
        if (!file || std::fflush(file) != 0) failed = true;
        pending.store(false);
        pending.notify_one();
      } else if (!append(msg)) failed = true;
    });
    logger    = std::make_shared<spdlog::async_logger>("file", sink, worker, spdlog::async_overflow_policy::block);
    return true;
  }

  [[nodiscard]] auto append(spdlog::details::log_msg const& msg) -> bool {
    if (!file) return false;
    auto const seconds = std::chrono::floor<std::chrono::seconds>(msg.time);
    auto const millis  = std::chrono::duration_cast<std::chrono::milliseconds>(msg.time - seconds).count();
    auto const time    = spdlog::log_clock::to_time_t(seconds);
    std::tm    local{};
    if (localtime_s(&local, &time) != 0) return false;
    auto const n = std::fprintf(
      file,
      "%04d/%02d/%02d %02d:%02d:%02d.%03d ",
      local.tm_year + 1900,
      local.tm_mon + 1,
      local.tm_mday,
      local.tm_hour,
      local.tm_min,
      local.tm_sec,
      static_cast<int>(millis)
    );
    if (
      n < 0
      || std::fwrite(msg.payload.data(), 1, msg.payload.size(), file) != msg.payload.size()
      || std::fwrite("\r\n", 1, 2, file) != 2
    )
      return false;
    size += static_cast<std::uint64_t>(n) + msg.payload.size() + 2;
    return size <= limit.load() || rotate();
  }
};

FileLog::FileLog()  = default;
FileLog::~FileLog() = default;

auto FileLog::open(std::wstring path, std::uint64_t limit) -> status {
  close();
  auto next    = std::make_unique<Impl>();
  next->path   = std::move(path);
  next->backup = next->path + L"_";
  next->limit  = limit;
  if (!next->start()) return std::unexpected(error::platform_unavailable);
  impl_ = std::move(next);
  return {};
}

auto FileLog::set_limit(std::uint64_t bytes) noexcept -> void {
  if (impl_) impl_->limit = bytes;
}

auto FileLog::write(std::wstring_view message) -> void {
  if (!impl_) return;
  auto bytes = text::to_utf8(message);
  if (!bytes) {
    impl_->failed = true;
    return;
  }
  impl_->logger->log(spdlog::level::info, spdlog::string_view_t(*bytes));
}

auto FileLog::flush() -> status {
  if (!impl_) return std::unexpected(error::invalid_handle);
  // Async logger flush normally only enqueues. A private marker acknowledges fflush.
  std::lock_guard const guard(impl_->barrier);
  impl_->pending.store(true);
  impl_->logger->log(spdlog::level::critical, spdlog::string_view_t{""});
  impl_->pending.wait(true);
  if (impl_->failed.load()) return std::unexpected(error::platform_unavailable);
  return {};
}

auto FileLog::close() -> void { impl_.reset(); }
}  // namespace engine::log
