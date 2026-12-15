module;
#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_init.h>
#include <string_view>
#include <utility>

module dnh.engine.platform;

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

struct GamepadHub::Impl {
  std::array<SDL_Gamepad*, 4> devices{};
  bool                        active{};

  ~Impl() {
    for (auto* pad: devices)
      if (pad) SDL_CloseGamepad(pad);
    if (active) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
  }

  auto refresh() -> void {
    for (auto& pad: devices) {
      if (pad && !SDL_GamepadConnected(pad)) SDL_CloseGamepad(std::exchange(pad, nullptr));
    }
    int   count{};
    auto* ids = SDL_GetGamepads(&count);
    for (int i = 0; i < count; ++i) {
      if (SDL_GetGamepadFromID(ids[i])) continue;
      for (auto& pad: devices) {
        if (pad) continue;
        pad = SDL_OpenGamepad(ids[i]);
        break;
      }
    }
    SDL_free(ids);
  }

  static constexpr int dead_zone = 16'384;

  auto consume(SDL_Event const& event, InputState& input) -> void {
    if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED) refresh();
    if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
      auto const& motion = event.gaxis;
      if (motion.axis != SDL_GAMEPAD_AXIS_LEFTX && motion.axis != SDL_GAMEPAD_AXIS_LEFTY) return;
      for (std::size_t i = 0; i < devices.size(); ++i) {
        if (!devices[i] || SDL_GetGamepadID(devices[i]) != motion.which) continue;
        auto const base = motion.axis == SDL_GAMEPAD_AXIS_LEFTX ? 0U : 2U;
        input.on_pad_button(i, base, motion.value < -dead_zone);
        input.on_pad_button(i, base + 1, motion.value > dead_zone);
      }
      return;
    }
    if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.type != SDL_EVENT_GAMEPAD_BUTTON_UP) return;
    for (std::size_t i = 0; i < devices.size(); ++i) {
      if (!devices[i] || SDL_GetGamepadID(devices[i]) != event.gbutton.which) continue;
      auto const button = event.gbutton.button;
      input.on_pad_button(i, 4U + button, event.gbutton.down);
      if (button >= SDL_GAMEPAD_BUTTON_DPAD_UP && button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
        constexpr std::array<unsigned, 4> directions{2, 3, 0, 1};
        input.on_pad_button(i, directions[button - SDL_GAMEPAD_BUTTON_DPAD_UP], event.gbutton.down);
      }
    }
  }
};

GamepadHub::GamepadHub(): impl_(std::make_unique<Impl>()) {}

GamepadHub::~GamepadHub() = default;

auto GamepadHub::initialize() -> status {
  if (impl_->active) return {};
  if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return std::unexpected(error::platform_unavailable);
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
    if (button == SDL_BUTTON_LEFT) on_mouse_button(0, event.button.down);
    else if (button == SDL_BUTTON_RIGHT) on_mouse_button(1, event.button.down);
    else if (button == SDL_BUTTON_MIDDLE) on_mouse_button(2, event.button.down);
    else if (button == SDL_BUTTON_X1 || button == SDL_BUTTON_X2) on_mouse_button(button - 1U, event.button.down);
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

    input.on_pad_button(i, 0, x < -Impl::dead_zone || down(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    input.on_pad_button(i, 1, x > Impl::dead_zone || down(SDL_GAMEPAD_BUTTON_DPAD_RIGHT));
    input.on_pad_button(i, 2, y < -Impl::dead_zone || down(SDL_GAMEPAD_BUTTON_DPAD_UP));
    input.on_pad_button(i, 3, y > Impl::dead_zone || down(SDL_GAMEPAD_BUTTON_DPAD_DOWN));
    for (unsigned b = 0; b < 32; ++b) {
      input.on_pad_button(i, b + 4, b < SDL_GAMEPAD_BUTTON_COUNT && down(static_cast<SDL_GamepadButton>(b)));
    }
  }
}
}  // namespace engine::platform
