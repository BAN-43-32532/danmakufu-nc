module dnc.engine.platform;
import std;
import dnc.vendor.sdl;

namespace engine::platform {
auto InputState::on_key_down(std::size_t scan) -> void {
  if (scan) keys_.set(scan, true);
}

auto InputState::on_key_up(std::size_t scan) -> void { keys_.set(scan, false); }

auto InputState::on_mouse_button(std::size_t button, bool down) -> void { mouse_.set(button, down); }

auto InputState::on_mouse_motion(MouseMotion delta) -> void {
  pending_.x          += delta.x;
  pending_.y          += delta.y;
  pending_.wheel      += delta.wheel;
  pending_.horizontal += delta.horizontal;
}

auto InputState::on_pad_button(std::size_t slot, std::size_t button, bool down) -> void {
  if (slot < pads_.size()) pads_[slot].set(button, down);
}

auto InputState::clear_key(std::size_t scan) -> void { keys_.clear(scan); }

auto InputState::inject_virtual(std::size_t id, bool down) -> void { injected_.set(id, down); }

auto InputState::commit_frame() -> void {
  keys_.commit();
  for (std::size_t i = 1; i < durations_.size(); ++i) {
    auto& duration = durations_[i];
    if (keys_.previous[i] != keys_.current[i]) duration = 1;
    else if (duration < std::numeric_limits<std::uint32_t>::max()) ++duration;
  }
  mouse_.commit();
  motion_ = std::exchange(pending_, {});
  for (auto& pad: pads_) pad.commit();
  injected_.commit();
}

auto InputState::reset_live_state() -> void {
  keys_.release();
  mouse_.release();
  pending_ = {};
  for (auto& pad: pads_) pad.release();
  injected_.release();
}

auto InputState::reset_keyboard() -> void {
  keys_.reset_frame();
  durations_.fill(0);
}

auto InputState::reset_mouse() -> void {
  mouse_.reset_frame();
  pending_ = {};
  motion_  = {};
}

auto InputState::reset_pads() -> void {
  for (auto& pad: pads_) pad.reset_frame();
}

auto InputState::key(std::size_t scan) const -> key_state { return keys_.get(scan); }

auto InputState::held_frames(std::size_t scan) const -> std::uint32_t {
  return scan < durations_.size() && keys_.current[scan] ? durations_[scan] : 0;
}

auto InputState::released_frames(std::size_t scan) const -> std::uint32_t {
  return scan < durations_.size() && !keys_.current[scan] ? durations_[scan] : 0;
}

auto InputState::mouse_button(std::size_t button) const -> key_state { return mouse_.get(button); }

auto InputState::pad_button(std::size_t slot, std::size_t button) const -> key_state {
  return slot < pads_.size() ? pads_[slot].get(button) : key_state::free;
}

auto InputState::virtual_key(std::size_t id) const -> key_state { return injected_.get(id); }

namespace {
constexpr int gamepad_dead_zone = 16'384;

auto clear_pad_slot(std::size_t slot, InputState& input) -> void {
  for (std::size_t b = 0; b < 36; ++b) input.on_pad_button(slot, b, false);
}
}  // namespace

auto GamepadHub::Slot::publish(std::size_t slot, InputState& input) const -> void {
  auto const combined = stick | dpad;
  for (std::size_t dir = 0; dir < 4; ++dir) input.on_pad_button(slot, dir, combined[dir]);
}

auto GamepadHub::Slot::apply(std::size_t slot, SDL_Event const& event, InputState& input) -> void {
  if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
    reset();
    clear_pad_slot(slot, input);
    return;
  }
  if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
    auto const& motion = event.gaxis;
    if (motion.axis != SDL_GAMEPAD_AXIS_LEFTX && motion.axis != SDL_GAMEPAD_AXIS_LEFTY) return;
    auto const base = motion.axis == SDL_GAMEPAD_AXIS_LEFTX ? 0UZ : 2UZ;
    stick.set(base, motion.value < -gamepad_dead_zone);
    stick.set(base + 1, motion.value > gamepad_dead_zone);
    publish(slot, input);
    return;
  }
  if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.type != SDL_EVENT_GAMEPAD_BUTTON_UP) return;
  auto const button = event.gbutton.button;
  if (button >= SDL_GAMEPAD_BUTTON_DPAD_UP && button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
    constexpr std::array<std::size_t, 4> directions{2, 3, 0, 1};
    dpad.set(directions[button - SDL_GAMEPAD_BUTTON_DPAD_UP], event.gbutton.down);
    publish(slot, input);
  } else {
    auto const index = button > SDL_GAMEPAD_BUTTON_DPAD_RIGHT ? button - 4uz : button;
    input.on_pad_button(slot, 4uz + index, event.gbutton.down);
  }
}

auto GamepadHub::Slot::poll_dirs(std::size_t slot, PollDirections state, InputState& input) -> void {
  stick.set(0, state.x < -gamepad_dead_zone);
  stick.set(1, state.x > gamepad_dead_zone);
  stick.set(2, state.y < -gamepad_dead_zone);
  stick.set(3, state.y > gamepad_dead_zone);
  dpad.set(0, state.left);
  dpad.set(1, state.right);
  dpad.set(2, state.up);
  dpad.set(3, state.down);
  publish(slot, input);
}

struct GamepadHub::Impl {
  std::array<SDL_Gamepad*, 4> devices{};
  std::array<Slot, 4>         slots{};
  bool                        active{};

  ~Impl() {
    for (auto* pad: devices)
      if (pad) SDL_CloseGamepad(pad);
    if (active) SDL_QuitSubSystem(sdl::init_gamepad);
  }

  auto refresh(InputState* input = nullptr, SDL_JoystickID removed_id = 0) -> void {
    for (std::size_t i = 0; i < devices.size(); ++i) {
      auto& pad = devices[i];
      if (pad && ((removed_id && SDL_GetGamepadID(pad) == removed_id) || !SDL_GamepadConnected(pad))) {
        SDL_CloseGamepad(std::exchange(pad, nullptr));
        slots[i].reset();
        if (input) clear_pad_slot(i, *input);
      }
    }
    int   count{};
    auto* ids = SDL_GetGamepads(&count);
    for (int i = 0; i < count; ++i) {
      if (SDL_GetGamepadFromID(ids[i])) continue;
      for (std::size_t slot = 0; slot < devices.size(); ++slot) {
        if (devices[slot]) continue;
        devices[slot] = SDL_OpenGamepad(ids[i]);
        if (devices[slot]) {
          slots[slot].reset();
          if (input) clear_pad_slot(slot, *input);
        }
        break;
      }
    }
    SDL_free(ids);
  }

  auto consume(SDL_Event const& event, InputState& input) -> void {
    if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
      refresh(&input);
      return;
    }
    if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
      refresh(&input, event.gdevice.which);
      return;
    }
    SDL_JoystickID which{};
    if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) which = event.gaxis.which;
    else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP)
      which = event.gbutton.which;
    else return;
    for (std::size_t i = 0; i < devices.size(); ++i) {
      if (devices[i] && SDL_GetGamepadID(devices[i]) == which) slots[i].apply(i, event, input);
    }
  }
};

GamepadHub::GamepadHub(): impl_(std::make_unique<Impl>()) {}

GamepadHub::~GamepadHub() = default;

auto GamepadHub::initialize() -> status {
  if (impl_->active) return {};
  if (!SDL_InitSubSystem(sdl::init_gamepad)) return std::unexpected(error::platform_unavailable);
  impl_->active = true;
  impl_->refresh();
  return {};
}

auto GamepadHub::count() const -> std::size_t {
  std::size_t slots{};
  for (std::size_t i = 0; i < impl_->devices.size(); ++i)
    if (impl_->devices[i]) slots = i + 1;
  return slots;
}

auto GamepadHub::name(std::size_t slot) const -> std::string_view {
  if (slot < impl_->devices.size() && impl_->devices[slot]) {
    if (auto const* text = SDL_GetGamepadName(impl_->devices[slot])) return text;
  }
  return {};
}

auto InputState::consume(SDL_Event const& event, GamepadHub& hub) -> void {
  switch (event.type) {
  case SDL_EVENT_KEY_DOWN:
    if (!event.key.repeat) on_key_down(event.key.scancode);
    break;
  case SDL_EVENT_KEY_UP           : on_key_up(event.key.scancode); break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP  : {
    auto const button = event.button.button;
    if (button == sdl::button_left) on_mouse_button(0, event.button.down);
    else if (button == sdl::button_right) on_mouse_button(1, event.button.down);
    else if (button == sdl::button_middle) on_mouse_button(2, event.button.down);
    else if (button == sdl::button_x1 || button == sdl::button_x2) on_mouse_button(button - 1U, event.button.down);
    break;
  }
  case SDL_EVENT_MOUSE_MOTION:
    on_mouse_motion({std::llround(event.motion.xrel), std::llround(event.motion.yrel)});
    break;
  case SDL_EVENT_MOUSE_WHEEL: {
    auto const unit = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -120.0 : 120.0;
    on_mouse_motion({.wheel = std::llround(event.wheel.y * unit), .horizontal = std::llround(event.wheel.x * unit)});
    break;
  }
  case SDL_EVENT_WINDOW_FOCUS_LOST: reset_live_state(); break;
  default:
    if (event.type >= SDL_EVENT_GAMEPAD_AXIS_MOTION && event.type <= SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED)
      hub.consume(event, *this);
    break;
  }
}

auto GamepadHub::consume(SDL_Event const& event, InputState& input) -> void {
  if (impl_->active) impl_->consume(event, input);
}

auto GamepadHub::poll(InputState& input) -> void {
  if (!impl_->active) return;
  for (std::size_t i = 0; i < impl_->devices.size(); ++i) {
    auto*      pad  = impl_->devices[i];
    auto const down = [pad](SDL_GamepadButton button) { return pad && SDL_GetGamepadButton(pad, button); };
    auto const x    = pad ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) : 0;
    auto const y    = pad ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) : 0;

    impl_->slots[i].poll_dirs(
      i,
      {x,
       y,
       down(SDL_GAMEPAD_BUTTON_DPAD_LEFT),
       down(SDL_GAMEPAD_BUTTON_DPAD_RIGHT),
       down(SDL_GAMEPAD_BUTTON_DPAD_UP),
       down(SDL_GAMEPAD_BUTTON_DPAD_DOWN)},
      input
    );
    for (unsigned b = 0; b < 32; ++b) {
      auto const button = b < SDL_GAMEPAD_BUTTON_DPAD_UP ? b : b + 4;
      input.on_pad_button(i, b + 4, button < SDL_GAMEPAD_BUTTON_COUNT && down(static_cast<SDL_GamepadButton>(button)));
    }
  }
}
}  // namespace engine::platform
