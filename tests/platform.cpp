#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <windows.h>
#include <imm.h>

import std;
import dnc.engine.session.render_session;
import dnc.engine.platform;

namespace {
// Reference rules for the original frame and playback contracts.
constexpr auto next_key(bool down, int previous) noexcept -> int {
  if (down) return previous == 0 ? 1 : 3;
  return previous == 1 || previous == 3 ? 2 : 0;
}

constexpr auto timed(bool timer, int skip_rate) noexcept -> bool { return timer || skip_rate != 0; }

constexpr auto wait_for_sample(int auto_skip_count) noexcept -> bool { return auto_skip_count <= 0; }

using namespace engine::platform;

auto check(bool condition, std::source_location where = std::source_location::current()) -> void {
  if (condition) return;
  std::print(stderr, "platform check failed at {}:{:d}\n", where.file_name(), where.line());
  std::exit(1);
}

auto timing() -> void {
  for (int i = 0; i < 4; ++i) {
    check(next_key(true, i) == std::array{1, 3, 3, 3}[i]);
    check(next_key(false, i) == std::array{0, 2, 0, 2}[i]);
  }
  check(!timed(false, 0) && timed(false, 1) && timed(true, 0) && timed(true, 2));
  check(!wait_for_sample(1) && wait_for_sample(0) && wait_for_sample(-1));
  std::puts("Woo key transitions=8/8 static timer and automatic timer recovery passed");
  InputState live;
  int        previous = 0;
  for (auto expected: {1, 2, 3, 2, 0}) {
    if (expected == 1 || expected == 3) {
      live.on_key_down(4);
      live.on_key_up(4);
      live.on_mouse_button(0, true);
      live.on_mouse_button(0, false);
      live.on_pad_button(0, 4, true);
      live.on_pad_button(0, 4, false);
    }
    live.commit_frame();
    for (auto state: {live.key(4), live.mouse_button(0), live.pad_button(0, 4)})
      check(next_key(state == key_state::push || state == key_state::hold, previous) == expected);
    previous = expected;
  }
  // Consecutive-frame sub-frame quick taps (no release frame in between) must stay pressed.
  for (auto expected: {1, 3, 3, 2, 0}) {
    if (expected == 1 || expected == 3) {
      live.on_key_down(7);
      live.on_key_up(7);
      live.on_mouse_button(1, true);
      live.on_mouse_button(1, false);
      live.on_pad_button(1, 5, true);
      live.on_pad_button(1, 5, false);
    }
    live.commit_frame();
    for (auto state: {live.key(7), live.mouse_button(1), live.pad_button(1, 5)})
      check(next_key(state == key_state::push || state == key_state::hold, previous) == expected);
    previous = expected;
  }
  FrameClock                  clock;
  std::array<std::int64_t, 9> errors{};
  for (auto& error: errors) {
    auto const deadline = clock.now_ns() + 4'000'000;
    clock.sleep_until(deadline);
    error = clock.now_ns() - deadline;
    check(error >= 0);
  }
  std::ranges::sort(errors);
  std::print("sleep median={:d} ns max={:d} ns\n", errors[4], errors.back());
  check(errors[4] < 1'000'000);
  FramePacer cadence;
  cadence.begin_frame();
  auto const first = cadence.end_frame();
  cadence.run_slack_maintenance(first, 500'000, [] { return false; });
  cadence.begin_frame();
  auto const previous_delay = cadence.dynamic_delay_ns();
  auto const second         = cadence.end_frame();
  check(second - first == cadence.period_ns() + cadence.dynamic_delay_ns() - previous_delay);
  constexpr std::int64_t tick = 16'666'667;
  for (std::int64_t refresh: {16'683'350, 8'333'333, 6'944'444, 5'555'556, 4'166'667}) {
    FramePacer lock;
    check(bool(lock.configure({})));
    auto const k      = (tick + refresh / 2) / refresh;
    auto const base   = 100 * tick;
    auto       target = base;
    // Non-integral displays may align once. Count the next 3600 intervals.
    if (refresh == 6'944'444) check(lock.correction(base, {base, refresh}, base) == 0);
    for (int i = 0; i < 3600; ++i) {
      auto const edge       = base + (target - base) / refresh * refresh;
      auto const correction = lock.correction(target + tick, {edge, refresh}, target);
      check(std::abs(correction) <= 250'000);
      target += tick + correction;
    }
    auto const expected = refresh == 6'944'444 ? tick : k * refresh;
    check(target == base + 3600 * expected);
    check(lock.correction(target, {1, refresh}, target) == 0);
    check(lock.correction(target, {target + 1000, refresh, true}, target) == 0);
    check(lock.correction(target, {}, target) == 0);
  }
  {
    FramePacer non_int;
    check(bool(non_int.configure({})));
    constexpr std::int64_t refresh_144 = 6'944'444;
    auto const             base_144    = 100 * tick;
    auto const             first_adj   = non_int.correction(101 * tick, {base_144 - 1'000'000, refresh_144}, base_144);
    check(std::abs(first_adj) > 250'000);
    check(
      non_int.correction(102 * tick + first_adj, {base_144 - 1'000'000 + 2 * refresh_144, refresh_144}, base_144 + tick)
      == 0
    );
  }
  for (std::int64_t refresh: {33'366'700, 33'333'333, 20'000'000, 41'666'667}) {
    FramePacer low;
    check(bool(low.configure({})));
    auto const                                  base     = tick * 100;
    auto                                        target   = base;
    auto const                                  half     = refresh == 33'366'700 || refresh == 33'333'333;
    int                                         presents = 0, slots = 0;
    engine::session::RenderSession::PresentSlot slot;
    FramePacer                                  simulated;
    check(bool(simulated.configure({.frame_delay = false})));
    auto now = base;
    check(simulated.correction(base, {base, refresh}, base) == 0);
    check(low.correction(base, {base, refresh}, base) == 0);
    for (int i = 1; i <= 3600; ++i) {
      auto const edge   = base + (target - base) / refresh * refresh;
      auto const adjust = low.correction(target + tick, {edge, refresh}, target);
      check(std::abs(adjust) <= 250'000);
      target += tick + adjust;
      check(target - base == (half ? i * refresh / 2 : i * tick));
      auto const show = low.present_due(1e9 / static_cast<double>(refresh), true);
      if (half) check(show == (i % 2 == 0));
      // Model a fully blocking Present(1) and feed actual elapsed time back into the pacer.
      simulated.begin_at(now);
      auto const ready = now + 1'000'000;
      auto const last  = base + (ready - base) / refresh * refresh;
      auto const end   = show ? last + refresh : ready;
      if (show) {
        if (slot.consume()) ++slots;
        ++presents;
        check(!slot.consume());
        slot.submitted();
      }
      auto const deadline = simulated.finish_at(end, end - ready, {show ? end : last, refresh});
      now                 = std::max(deadline, end);
      check(simulated.last_work_ns() == 1'000'000 && std::abs(now - target) <= refresh);
    }
    check(std::abs(now - target) < 100'000);
    if (slot.consume()) ++slots;
    check(slots == presents && presents == (half ? 1800 : refresh == 20'000'000 ? 3000 : 1440));
    std::print(
      "refresh={:d} ns ticks=3600 duration={:d} ns presents={:d} slots={:d}\n", refresh, target - base, presents, slots
    );
    low.reset_deadline();
    check(!low.present_due(30, true) && !low.present_due(30, false) && low.present_due(30, true));
    check(low.present_due(0, true) && low.present_due(60, true));
  }
  FramePacer blocked;
  blocked.begin_at(100 * tick);
  blocked.finish_at(101 * tick, tick - 1'500'000, {});
  check(blocked.work_p99_ns() == 1'500'000 && blocked.dynamic_delay_ns() == tick - 2'000'000);
  for (auto config: {Pacing{.fast_mode = true}, Pacing{.pseudo_slow = .5}, Pacing{.uncapped = true}}) {
    check(bool(blocked.configure(config)));
    check(blocked.correction(101 * tick, {100 * tick - 50'000, tick}, 100 * tick) == 0);
  }
  FramePacer pacer;
  check(pacer.period_ns() == 16'666'667);
  check(!pacer.configure({.tick_hz = 0}));
  check(pacer.configure({.fast_mode = true}) && pacer.period_ns() == 833'333);
  check(pacer.configure({.pseudo_slow = 0.5}) && pacer.period_ns() == 33'333'333);
  check(pacer.configure({.tick_hz = 100}) && pacer.period_ns() == 10'000'000);
  for (int i = 0; i < 118; ++i) pacer.record_work(2'000'000);
  pacer.record_work(4'000'000);
  pacer.record_work(15'000'000);
  check(pacer.work_p99_ns() == 4'000'000 && pacer.dynamic_delay_ns() == 5'500'000);
  for (int i = 0; i < 119; ++i) {
    auto const prev_delay = pacer.dynamic_delay_ns();
    pacer.record_work(1'000'000);
    auto const cur_delay = pacer.dynamic_delay_ns();
    check(cur_delay >= prev_delay && cur_delay - prev_delay <= 200'000);
  }
  check(pacer.work_p99_ns() == 1'000'000 && pacer.dynamic_delay_ns() < 8'500'000);
  check(pacer.configure({.tick_hz = 100, .fast_mode = true}).has_value());
  check(pacer.dynamic_delay_ns() == 0);
  pacer.record_work(9'000'000);
  check(pacer.configure({.tick_hz = 100}).has_value());
  check(pacer.work_p99_ns() == 1'000'000 && pacer.dynamic_delay_ns() > 5'500'000);
  check(pacer.configure({.tick_hz = 100, .pseudo_slow = 0.5}).has_value());
  check(pacer.dynamic_delay_ns() == 0);
  pacer.record_work(25'000'000);
  check(pacer.configure({.tick_hz = 100}).has_value());
  check(pacer.work_p99_ns() == 1'000'000 && pacer.dynamic_delay_ns() > 5'500'000);
  check(pacer.configure({.frame_delay = false}) && pacer.dynamic_delay_ns() == 0);
  check(pacer.work_p99_ns() == 0);
  check(pacer.configure({.fast_mode = true}).has_value());
  pacer.record_work(30'000);
  check(pacer.configure({}) && pacer.work_p99_ns() == 0 && pacer.dynamic_delay_ns() == 0);
  auto const rate = display_rate({.tick_hz = 30});
  check(rate.hz == 60 && rate.ticks_ratio == 2);
  auto const     deadline = pacer.now_ns() + 6'000'000;
  constexpr auto reserve  = 2'000'000;
  std::int64_t   last{};
  int            steps{};
  pacer.run_slack_maintenance(deadline, reserve, [&] {
    // A thread may be preempted between the pacer's clock read and this callback.
    // Once a step observes the reserve, the pacer must not dispatch another one.
    check(last < deadline - reserve);
    last = pacer.now_ns();
    ++steps;
    return true;
  });
  check(steps > 0 && pacer.now_ns() >= deadline);
  std::print("maintenance steps={:d} remaining={:d} ns\n", steps, deadline - last);

  auto const reserved_deadline = pacer.now_ns() + reserve;
  pacer.run_slack_maintenance(reserved_deadline, reserve, [] {
    check(false);
    return true;
  });
  check(pacer.now_ns() >= reserved_deadline);
  pacer.run_slack_maintenance(deadline, 0, [] {
    check(false);
    return true;
  });
  steps                     = 0;
  auto const abort_deadline = pacer.now_ns() + 200'000'000;
  pacer.run_slack_maintenance(abort_deadline, reserve, [&] {
    ++steps;
    return false;
  });
  check(steps == 1 && pacer.now_ns() < abort_deadline - 100'000'000);
  steps                     = 0;
  auto const reset_deadline = pacer.now_ns() + 200'000'000;
  pacer.run_slack_maintenance(reset_deadline, reserve, [&] {
    ++steps;
    pacer.reset_deadline();
    return true;
  });
  check(steps == 1 && pacer.now_ns() < reset_deadline - 100'000'000);
  check(pacer.configure({.uncapped = true}).has_value());
  pacer.begin_frame();
  auto const end = pacer.end_frame();
  check(end <= pacer.now_ns() && pacer.dynamic_delay_ns() == 0);
  pacer.run_slack_maintenance(pacer.now_ns() + 1'000'000, 0, [] {
    check(false);
    return true;
  });
}

auto input() -> void {
  static_assert(dik_to_scancode(0x1e) == 4 && dik_to_scancode(0x9d) == 228);
  static_assert(dik_to_scancode(0xc8) == 82 && dik_to_scancode(0x48) == 96);
  static_assert(scancode_to_dik(88) == 0x9c && scancode_to_dik(69) == 0x58);
  unsigned mapped{};
  for (unsigned i = 0; i < 256; ++i) {
    auto const scan = dik_to_scancode(static_cast<std::uint8_t>(i));
    if (!scan) continue;
    check(scancode_to_dik(scan) == i);
    ++mapped;
  }
  check(mapped >= 140 && scancode_to_dik(512) == 0);
  InputState state;
  GamepadHub hub;
  hub.poll(state);
  SDL_Event event{};
  event.type         = SDL_EVENT_KEY_DOWN;
  event.key.scancode = SDL_SCANCODE_Z;
  state.consume(event, hub);
  event.type = SDL_EVENT_KEY_UP;
  state.consume(event, hub);
  event.type          = SDL_EVENT_MOUSE_BUTTON_DOWN;
  event.button.button = SDL_BUTTON_RIGHT;
  event.button.down   = true;
  state.consume(event, hub);
  event.type        = SDL_EVENT_MOUSE_BUTTON_UP;
  event.button.down = false;
  state.consume(event, hub);
  event.type            = SDL_EVENT_MOUSE_WHEEL;
  event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
  event.wheel.y         = 0.5F;
  event.wheel.x         = -1;
  state.consume(event, hub);
  state.commit_frame();
  check(state.key(SDL_SCANCODE_Z) == key_state::push && state.mouse_button(1) == key_state::push);
  check(state.mouse_motion().wheel == 60 && state.mouse_motion().horizontal == -120);
  event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
  state.consume(event, hub);
  state.commit_frame();
  check(state.key(SDL_SCANCODE_Z) == key_state::pull && state.mouse_button(1) == key_state::pull);
  check(hub.count() == 0 && state.key(4) == key_state::free);
  state.on_key_down(4);
  state.on_key_up(4);
  state.on_mouse_button(4, true);
  state.on_mouse_button(4, false);
  state.on_mouse_motion({1, 2});
  state.on_mouse_motion({2, -3});
  state.on_mouse_motion({.wheel = 120});
  state.on_mouse_motion({.wheel = 120, .horizontal = -120});
  state.on_pad_button(3, 35, true);
  state.on_pad_button(3, 35, false);
  state.on_pad_button(0, 2, true);
  state.inject_virtual(6, true);
  state.commit_frame();
  check(state.key(4) == key_state::push && state.held_frames(4) == 1);
  check(state.mouse_button(4) == key_state::push && state.pad_button(3, 35) == key_state::push);
  check(state.mouse_motion().x == 3 && state.mouse_motion().y == -1);
  check(state.mouse_motion().wheel == 240 && state.mouse_motion().horizontal == -120);
  check(state.virtual_key(6) == key_state::push && state.pad_button(0, 2) == key_state::push);
  state.on_key_down(511);
  state.commit_frame();
  check(state.key(4) == key_state::pull && state.released_frames(4) == 1 && state.held_frames(4) == 0);
  check(state.mouse_button(4) == key_state::pull && state.pad_button(3, 35) == key_state::pull);
  check(state.mouse_motion().x == 0 && state.mouse_motion().wheel == 0);
  check(state.virtual_key(6) == key_state::hold && state.pad_button(0, 2) == key_state::hold);
  state.commit_frame();
  check(state.key(4) == key_state::free && state.released_frames(4) == 2);
  check(state.key(511) == key_state::hold && state.held_frames(511) == 2);
  state.reset_keyboard();
  check(state.key(511) == key_state::free);
  state.commit_frame();
  check(state.key(511) == key_state::push);
  state.on_key_down(5);
  state.reset_live_state();
  state.commit_frame();
  check(state.key(5) == key_state::free && state.key(511) == key_state::pull);
  check(state.virtual_key(6) == key_state::pull && state.pad_button(0, 2) == key_state::pull);
  check(state.pad_button(4, 0) == key_state::free && state.key(512) == key_state::free);
  {
    GamepadHub::Slot slot;
    InputState       pad_input;
    SDL_Event        ev{};
    ev.type           = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    ev.gbutton.button = SDL_GAMEPAD_BUTTON_DPAD_DOWN;
    ev.gbutton.down   = true;
    slot.apply(0, ev, pad_input);
    ev.type        = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    ev.gaxis.axis  = SDL_GAMEPAD_AXIS_LEFTY;
    ev.gaxis.value = 500;
    slot.apply(0, ev, pad_input);
    ev.gaxis.axis  = SDL_GAMEPAD_AXIS_LEFTX;
    ev.gaxis.value = -400;
    slot.apply(0, ev, pad_input);
    pad_input.commit_frame();
    check(pad_input.pad_button(0, 3) == key_state::push);
    slot.poll_dirs(0, {300, -300, false, false, false, true}, pad_input);
    pad_input.commit_frame();
    check(pad_input.pad_button(0, 3) == key_state::hold);
    slot.poll_dirs(0, {-25'000, 0, false, false, false, true}, pad_input);
    pad_input.commit_frame();
    check(pad_input.pad_button(0, 0) == key_state::hold || pad_input.pad_button(0, 0) == key_state::push);
    check(pad_input.pad_button(0, 3) == key_state::hold);
    ev.type = SDL_EVENT_GAMEPAD_REMOVED;
    slot.apply(0, ev, pad_input);
    pad_input.commit_frame();
    check(pad_input.pad_button(0, 0) == key_state::pull && pad_input.pad_button(0, 3) == key_state::pull);
  }
  std::print("DIK round trips={:d}, sub-frame taps and focus reset passed\n", mapped);
}

// Run explicitly on an isolated desktop. The default test never opens an input device.
auto gamepad() -> void {
  GamepadHub hub;
  check(hub.initialize().has_value());
  SDL_VirtualJoystickDesc desc{};
  SDL_INIT_INTERFACE(&desc);
  desc.type     = SDL_JOYSTICK_TYPE_GAMEPAD;
  desc.name     = "dnh simulated pad";
  desc.naxes    = SDL_GAMEPAD_AXIS_COUNT;
  desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  auto const id = SDL_AttachVirtualJoystick(&desc);
  check(id != 0);
  InputState state;
  auto const sample = [&] {
    SDL_Event event{};
    while (SDL_PollEvent(&event)) state.consume(event, hub);
    hub.poll(state);
    state.commit_frame();
  };
  sample();
  std::size_t slot{};
  while (slot < hub.count() && hub.name(slot) != desc.name) ++slot;
  check(slot < hub.count());
  auto* pad = SDL_GetJoystickFromID(id);
  check(pad && SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_SOUTH, true));
  check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, -25000));
  sample();
  check(state.pad_button(slot, 0) == key_state::push && state.pad_button(slot, 4) == key_state::push);
  check(SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN, true));
  check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, 25000));
  SDL_UpdateJoysticks();
  check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, 0));
  check(SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN, false));
  sample();
  check(state.pad_button(slot, 3) == key_state::push && state.pad_button(slot, 4) == key_state::hold);
  check(state.pad_button(slot, 1) == key_state::push);
  check(SDL_DetachVirtualJoystick(id));
  sample();
  check(state.pad_button(slot, 4) == key_state::pull && hub.name(slot).empty());
  std::puts("SDL simulated gamepad hotplug, stick, D-pad tap and disconnect passed");
}
}  // namespace

auto main(int argc, char** argv) -> int {
  ErrorDialogSpec spec{
    .heading  = "Load failed",
    .summary  = "Missing file",
    .details  = "路径",
    .log_path = "C:\\日志\\game.log",
    .headless = true
  };
  check(show_error_dialog(spec) == DialogAction::suppressed);
  check(
    format_error_clipboard(spec)
    == "Danmakufu: New Classic\r\n\r\nLoad failed\r\n\r\nMissing file\r\n\r\n路径\r\n\r\nLog: C:\\日志\\game.log"
  );
  check(format_error_clipboard({.title = "Config", .summary = "Busy"}) == "Config\r\n\r\nBusy");
  if (argc == 2 && std::string_view{argv[1]} == "--window") {
    Window window;
    window.set_ime_enabled(false);
    check(window.ime_enabled());
    check(window.open({.title = "dnh platform", .width = 854, .height = 480, .disable_ime = true}).has_value());
    auto hwnd = static_cast<HWND>(window.native_handle());
    check(hwnd && IsWindow(hwnd) && !IsWindowVisible(hwnd));
    check(!window.ime_enabled() && !ImmGetContext(hwnd));
    for (int i = 0; i < 2; ++i) {
      window.set_ime_enabled(true);
      auto context = ImmGetContext(hwnd);
      check(window.ime_enabled() && context && ImmReleaseContext(hwnd, context));
      window.set_ime_enabled(false);
      window.set_ime_enabled(false);
      check(!window.ime_enabled() && !ImmGetContext(hwnd));
    }
    check(SDL_GetHintBoolean(SDL_HINT_WINDOWS_RAW_KEYBOARD, false));
    check(AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(hwnd), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2));
    std::puts("Per-Monitor V2 and SDL raw keyboard hint verified");
    auto const info = window.metrics();
    check(info.width > 0 && info.height > 0 && info.pixel_width > 0 && info.pixel_height > 0 && info.rate.hz > 0);
    std::print(
      "SDL hidden HWND {:d}x{:d} pixels={:d}x{:d} {:.2f} Hz\n",
      info.width,
      info.height,
      info.pixel_width,
      info.pixel_height,
      info.rate.hz
    );
    return 0;
  }
  if (argc == 2 && std::string_view{argv[1]} == "--gamepad") {
    gamepad();
    return 0;
  }
  timing();
  input();
}
