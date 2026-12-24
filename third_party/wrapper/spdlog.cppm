export module dnc.vendor.spdlog;

export namespace engine::log::bridge {
struct Queue;
using Handler = void (*)(void*, void*) noexcept;
// Ownership of each event passes to the single consumer. A null event drains it.
auto create(void* context, Handler handler) -> Queue*;
auto post(Queue* queue, void* event) -> void;
auto close(Queue* queue) noexcept -> void;
}
