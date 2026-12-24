module;
#include <spdlog/async_logger.h>
#include <spdlog/details/thread_pool.h>
#include <spdlog/sinks/callback_sink.h>
#include <cstring>

module dnc.vendor.spdlog;

namespace engine::log::bridge {
struct Queue {
  std::shared_ptr<spdlog::details::thread_pool> pool;
  std::shared_ptr<spdlog::async_logger> logger;
};

auto create(void* context, Handler handler) -> Queue* {
  auto pool = std::make_shared<spdlog::details::thread_pool>(
      8192, 1, [] {}, [=] { handler(context, nullptr); });
  auto sink = std::make_shared<spdlog::sinks::callback_sink_st>(
      [=](spdlog::details::log_msg const& msg) {
        void* event{};
        std::memcpy(&event, msg.payload.data(), sizeof(event));
        handler(context, event);
      });
  auto logger = std::make_shared<spdlog::async_logger>(
      "dnc", sink, pool, spdlog::async_overflow_policy::block);
  return new Queue{std::move(pool), std::move(logger)};
}

auto post(Queue* queue, void* event) -> void {
  // async_logger copies the opaque handle into the queue before returning.
  queue->logger->log(spdlog::level::info,
                     spdlog::string_view_t{reinterpret_cast<char*>(&event), sizeof(event)});
}

auto close(Queue* queue) noexcept -> void {
  delete queue;  // The pool drains queued messages and joins its worker.
}
}
