module;
#include <spdlog/async_logger.h>
#include <spdlog/details/thread_pool.h>
#include <spdlog/sinks/callback_sink.h>
#include <algorithm>
#include <array>
#include <bit>

module dnc.vendor.spdlog;

namespace engine::log::bridge {
struct Queue {
  std::shared_ptr<spdlog::details::thread_pool> pool;
  std::shared_ptr<spdlog::async_logger> logger;
};

auto create(void* context, Handler handler) -> Queue* {
  // spdlog::async_logger requires shared ownership and keeps a weak pool.
  // Queue releases the logger first, then drains and joins the pool.
  std::shared_ptr<spdlog::details::thread_pool> pool = std::make_unique<spdlog::details::thread_pool>(
      8192, 1, [] {}, [=] { handler(context, nullptr); });
  std::shared_ptr<spdlog::sinks::callback_sink_st> sink = std::make_unique<spdlog::sinks::callback_sink_st>(
      [=](spdlog::details::log_msg const& msg) {
        std::array<char, sizeof(void*)> payload{};
        if (msg.payload.size() != payload.size()) return;
        std::ranges::copy_n(msg.payload.data(), payload.size(), payload.begin());
        handler(context, std::bit_cast<void*>(payload));
      });
  std::shared_ptr<spdlog::async_logger> logger = std::make_unique<spdlog::async_logger>(
      "dnc", sink, pool, spdlog::async_overflow_policy::block);
  return new Queue{std::move(pool), std::move(logger)};
}

auto post(Queue* queue, void* event) -> void {
  // async_logger copies the opaque handle into the queue before returning.
  auto const payload = std::bit_cast<std::array<char, sizeof(event)>>(event);
  queue->logger->log(spdlog::level::info, spdlog::string_view_t{payload.data(), payload.size()});
}

auto close(Queue* queue) noexcept -> void {
  delete queue;  // The pool drains queued messages and joins its worker.
}
}
