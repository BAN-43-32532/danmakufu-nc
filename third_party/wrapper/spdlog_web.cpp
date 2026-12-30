module dnc.vendor.spdlog;

namespace engine::log::bridge {
struct Queue {
  void*   context;
  Handler handler;
};

auto create(void* context, Handler handler) -> Queue* { return new Queue{context, handler}; }

// MEMFS writes complete synchronously on the browser thread. Preserve the
// existing event ownership and flush barrier without creating a worker.
auto post(Queue* queue, void* event) -> void { queue->handler(queue->context, event); }

auto close(Queue* queue) noexcept -> void {
  if (!queue) return;
  queue->handler(queue->context, nullptr);
  delete queue;
}
}  // namespace engine::log::bridge
