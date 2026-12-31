module dnc.engine.session.input;
import std;

namespace ranges = std::ranges;
namespace views = std::views;

namespace engine::runtime {
auto InputHost::initialize(bool window) -> bool {
  if (!state || !pads) {
    local = std::make_unique<Local>();
    state = &local->state;
    pads  = &local->pads;
  }
  return !window || pads->initialize();
}

auto InputHost::motion(double axis) noexcept -> int {
  if (!(axis >= std::numeric_limits<int>::min() && axis <= std::numeric_limits<int>::max())) return 0;
  return static_cast<int>(axis);
}

auto InputHost::key(int code) const noexcept -> int {
  return code >= 0 && std::cmp_less(code, keys.size()) ? keys[static_cast<unsigned>(code)] : 0;
}

auto InputHost::button(int code) const noexcept -> int {
  return code >= 0 && std::cmp_less(code, mouse.size()) ? mouse[static_cast<unsigned>(code)] : 0;
}

auto InputHost::pad(PadButton button) const noexcept -> int {
  auto [slot, code] = button;
  if (slot < 0 || std::cmp_greater_equal(slot, pads_state.size())) return 0;
  auto const& row = pads_state[static_cast<unsigned>(slot)];
  return code >= 0 && std::cmp_less(code, row.size()) ? row[static_cast<unsigned>(code)] : 0;
}

auto InputHost::reset_pads() -> void {
  if (!state || !pads) return;
  state->reset_pads();
  if (!woo_reset) {
    pads_state = {};
    return;
  }
  auto count = ranges::min(static_cast<std::size_t>(pads->count()), pads_state.size());
  // Woo resets only the first count buttons of each of the first count pads.
  for (auto& row: pads_state | views::take(count)) ranges::fill(row | views::take(count), 0);
}

auto InputHost::update() -> void {
  if (!state || !pads) return;
  pads->poll(*state);
  state->commit_frame();
  auto next = [](int& previous, platform::key_state value) {
    bool down = value == platform::key_state::push || value == platform::key_state::hold;
    previous  = down ? (previous == 0 ? 1 : 3) : (previous == 1 || previous == 3 ? 2 : 0);
  };
  for (unsigned i = 0; i < keys.size(); ++i)
    next(keys[i], state->key(platform::dik_to_scancode(static_cast<std::uint8_t>(i))));
  for (unsigned i = 0; i < 3; ++i) next(mouse[i], state->mouse_button(i));
  for (unsigned slot = 0; slot < pads_state.size(); ++slot)
    for (unsigned i = 0; i < pads_state[slot].size(); ++i) next(pads_state[slot][i], state->pad_button(slot, i));
}
}  // namespace engine::runtime
