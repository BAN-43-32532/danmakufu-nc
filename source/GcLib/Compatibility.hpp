#pragma once

namespace woo {
// A successful swap queues exactly one wait. Offscreen submits never touch it.
class PresentSlot {
 public:
  auto submitted() noexcept -> void { pending_ = true; }

  [[nodiscard]] auto consume() noexcept -> bool {
    auto const pending = pending_;
    pending_           = false;
    return pending;
  }

 private:
  bool pending_{};
};

// KEY_FREE, KEY_PUSH, KEY_PULL, KEY_HOLD are stable script/replay values.
constexpr auto next_key(bool down, int previous) noexcept -> int {
  if (down) return previous == 0 ? 1 : 3;
  return previous == 1 || previous == 3 ? 2 : 0;
}

constexpr auto timed(bool timer, int skip_rate) noexcept -> bool {
  return timer || skip_rate != 0;
}

constexpr auto wait_for_sample(int auto_skip_count) noexcept -> bool {
  return auto_skip_count <= 0;
}

constexpr auto retrigger(auto file_bytes, auto const& stream) noexcept -> bool {
  return stream.uses_static_buffer(file_bytes);
}

constexpr auto keep_player(bool valid, bool auto_delete, bool playing) noexcept -> bool {
  return valid && (!auto_delete || playing);
}

constexpr auto apply_sound_info(auto& params, double start, double end) noexcept -> void {
  if (params.retrigger_if_playing) return;
  params.loop_start = start;
  params.loop_end = end;
}
}  // namespace woo
