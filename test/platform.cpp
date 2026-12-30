#include <version>
#include <cstdint>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <windows.h>
// The IMM header requires Win32 handle declarations.
#include <imm.h>

import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.platform.config_ui;
import dnc.engine.core.config;
import dnc.engine.core.record;
import dnc.engine.asset.unicode;
import dnc.engine.session.render_session;
import dnc.engine.platform;
import dnc.engine.platform.process;
import dnc.engine.platform.desktop;
import dnc.engine.platform.input_map;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;
namespace ranges = std::ranges;
namespace views  = std::views;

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
  std::print(std::cerr, "platform check failed at {}:{:d}\n", where.file_name(), where.line());
  std::terminate();
}

auto socd() -> void {
  using Directions = engine::input::SocdResolver::Directions;
  engine::input::SocdResolver resolver;
  for (auto const raw: {
         Directions{1, 1, 1, 1},
         Directions{3, 3, 3, 3},
         Directions{2, 3, 3, 2},
         Directions{0, 2, 2, 0}
  })
    check(resolver.step(false, raw) == raw);

  // Left then right. Releasing the winner immediately pushes left again.
  check(resolver.step(true, {1, 0}) == Directions{1, 0});
  check(resolver.step(true, {3, 1}) == Directions{2, 1});
  check(resolver.step(true, {3, 3}) == Directions{0, 3});
  check(resolver.step(true, {3, 2}) == Directions{1, 2});
  check(resolver.step(true, {3, 0}) == Directions{3, 0});
  check(resolver.step(true, {2, 0}) == Directions{2, 0});

  // Right then left, with independent priority changes on the vertical axis.
  check(resolver.step(true, {0, 1, 1, 0}) == Directions{0, 1, 1, 0});
  check(resolver.step(true, {1, 3, 3, 0}) == Directions{1, 2, 3, 0});
  check(resolver.step(true, {3, 3, 3, 1}) == Directions{3, 0, 2, 1});
  check(resolver.step(true, {2, 3, 3, 3}) == Directions{2, 1, 0, 3});
  check(resolver.step(true, {0, 3, 3, 2}) == Directions{0, 3, 1, 2});
  check(resolver.step(true, {0, 2, 2, 0}) == Directions{0, 2, 2, 0});

  check(resolver.step(true, {1, 1, 1, 1}) == Directions{});
  check(resolver.step(true, {3, 3, 3, 3}) == Directions{});
  check(resolver.step(true, {2, 3, 3, 2}) == Directions{0, 1, 1, 0});
  check(resolver.step(true, {1, 3, 3, 1}) == Directions{1, 2, 2, 1});
  resolver.reset();
  check(resolver.step(true, {3, 3, 3, 3}) == Directions{});
  check(resolver.step(true, {3, 2, 2, 3}) == Directions{1, 0, 0, 1});
  resolver.reset();
  check(resolver.step(true, {}) == Directions{});
}

auto font_resolution() -> void {
  for (auto const* family: {L"Segoe UI", L"DNC Missing Family 8C"}) {
    engine::text::FontStyle font{.family = family, .height = 24, .charset = desktop::default_charset};
    auto const              mapped = desktop::resolve_font_face(font);
    check(!mapped.empty());
    for (int i{}; i < 32; ++i) check(desktop::resolve_font_face(font) == mapped);
    font.top = 0;
    check(desktop::resolve_font_face(font) == mapped);
  }
}

auto configuration() -> void {
  using namespace engine::config_ui;
  static_assert(resolve_theme(2, true, "light") == ThemeMode::high_contrast);
  static_assert(resolve_theme(1, false, "dark") == ThemeMode::dark);
  static_assert(resolve_theme(2, false, "light") == ThemeMode::light);
  static_assert(resolve_theme(2, false, "auto") == ThemeMode::dark);
  static_assert(resolve_theme(0, false) == ThemeMode::light);
  static_assert(resolve_theme(2, false, "unknown") == ThemeMode::dark);
  constexpr auto light = palette_for(ThemeMode::light), dark = palette_for(ThemeMode::dark),
                 high     = palette_for(ThemeMode::high_contrast);
  auto           contrast = [](std::uint32_t a, std::uint32_t b) {
    auto luminance = [](std::uint32_t rgb) {
      auto channel = [](unsigned v) {
        auto s = static_cast<double>(v & 255) / 255.;
        return s <= .04045 ? s / 12.92 : std::pow((s + .055) / 1.055, 2.4);
      };
      return .2126 * channel(rgb >> 16) + .7152 * channel(rgb >> 8) + .0722 * channel(rgb);
    };
    double x = luminance(a), y = luminance(b);
    return (ranges::max(x, y) + .05) / (ranges::min(x, y) + .05);
  };
  for (auto bg: {dark.panel_bg, dark.control_bg}) {
    check(contrast(dark.text, bg) >= 7);
    check(contrast(dark.muted_text, bg) >= 4.5);
  }
  check(contrast(dark.accent_text, dark.accent) >= 7);
  check(dark.border > dark.control_bg);
  static_assert(light.text < light.window_bg && dark.text > dark.window_bg && dark.panel_bg != light.panel_bg);
  static_assert(high.window_bg == 0 && high.text == 0xffffff && high.accent == 0xffff00);
  check(localized_key_name(14, Language::zh_cn) == "退格" && localized_key_name(0x70, Language::en) == "Kana");
  check(
    localized_key_name(0x94, Language::ja) == "半角/全角" && localized_key_name(0x52, Language::ja) == "テンキー 0"
  );
  for (auto [id, scan]: scan_table | views::enumerate) {
    if (!scan) continue;
    for (auto language: {Language::en, Language::zh_cn, Language::ja}) {
      auto label = localized_key_name(static_cast<int>(id), language);
      auto wide  = engine::text::from_utf8(label);
      check(wide && !label.empty() && !label.ends_with(' '));
      if (language != Language::ja) {
        check(!label.contains("変換") && !label.contains("漢字"));
        check(ranges::none_of(*wide, [](wchar_t c) { return c >= 0x3040 && c <= 0x30ff; }));
      }
    }
  }
  auto dir = fs::current_path() / std::format("config-ui-{}", chrono::steady_clock::now().time_since_epoch().count());
  check(fs::create_directory(dir));
  engine::config::Configuration cfg(engine::io::utf8_path(dir.wstring()));
  using namespace engine::presentation;
  auto sizes = window_size_presets(640, 480);
  check(
    sizes
    == std::vector<WindowExtent>{
      { 640,  480},
      { 800,  600},
      { 960,  720},
      {1280,  960},
      {1440, 1080},
      {1600, 1200},
      {1920, 1440},
      {2560, 1920},
      {2880, 2160}
  }
  );
  check(fit_window(sizes.back(), {1920, 1080}, sizes) == WindowExtent{1440, 1080});
  check(fit_window({1280, 960}, {1920, 961}, sizes) == WindowExtent{1280, 960});
  check(
    client_bounds(0).width == std::numeric_limits<int>::max()
    && client_bounds(0).height == std::numeric_limits<int>::max()
  );
  {
    std::vector<WindowExtent> custom{
      { 640,  480},
      {1120,  840},
      {1280,  960},
      {1600, 1200}
    };
    check(fit_window({1600, 1200}, {1920, 961}, custom) == WindowExtent{1280, 960});
    check(fit_window({1280, 960}, {1920, 900}, custom) == WindowExtent{1120, 840});
  }
  for (auto size: sizes) check(parse_window_size(format_window_size(size)) == size);
  auto wide = window_size_presets(1280, 720);
  check(wide.front() == WindowExtent{1280, 720} && wide.back() == WindowExtent{3840, 2160});
  check(ranges::is_sorted(wide, {}, &WindowExtent::height));
  check(!parse_window_size("320x239") && !parse_window_size("320x240 ") && parse_window_size("320x240"));
  auto model                               = ConfigModel::from_configuration(cfg);
  model.graphics["ui_language"]            = "ja";
  model.graphics["ignored_update_version"] = "1.0.0";
  model.graphics["mute"]                   = "1";
  model.mode_screen                        = 0;
  model.size_window                        = 2;
  model.fps_type                           = 3;
  model.pad_index                          = 2;
  model.log_window                         = true;
  model.log_file                           = true;
  model.mouse_visible                      = false;
  model.graphics["auto_update"]            = "0";
  model.graphics["script_codepage"]        = "cp932";
  model.graphics["disable_ime"]            = "0";
  model.graphics["backend"]                = "d3d11";
  model.graphics["gpu"]                    = "integrated";
  model.graphics["vsync"]                  = "1";
  model.graphics["pause_on_blur"]          = "0";
  engine::presentation::apply_visual_preset(model.graphics, engine::presentation::VisualPreset::hd_smooth);
  check(model.capture_key(1, 0x1d) && model.capture_pad(1, 2, 19));
  check(
    !model.capture_key(12, 1) && !model.capture_key(0, -1) && !model.capture_key(0, 256) && !model.capture_key(0, 0)
  );
  check(
    !model.capture_pad(1, -1, 0)
    && !model.capture_pad(1, 4, 0)
    && !model.capture_pad(1, 0, 20)
    && !model.capture_pad(12, 0, 1)
  );
  model.apply_to(cfg);
  auto round = ConfigModel::from_configuration(cfg);
  check(
    round.graphics == model.graphics && round.keys[1].get_key_code() == 0x1d && round.keys[1].get_pad_button() == 19
  );
  check(round.pad_index == 2 && round.keys[1].get_pad_index() == 2 && round.size_window == 2 && round.log_file);
  auto page = model;
  page.reset_tab(ConfigTab::graphics);
  check(
    page.graphics.at("mute") == "1" && page.log_window && page.pad_index == 2 && page.graphics.at("backend") == "auto"
  );
  page.reset_tab(ConfigTab::device);
  check(
    page.graphics.at("mute") == "0"
    && page.graphics.at("script_codepage") == "auto"
    && page.log_window
    && page.pad_index == 2
    && page.mode_screen == 1
    && !page.fps_type
    && !page.size_window
  );
  page.reset_tab(ConfigTab::key);
  check(page.log_file && page.graphics.at("disable_ime") == "0" && !page.pad_index);
  page.graphics["script_codepage"] = "cp936";
  page.reset_tab(ConfigTab::option);
  check(page.graphics.at("vsync") == "1" && page.graphics.at("skip_key") == "1");
  check(page.graphics.at("script_codepage") == "cp936");
  check(page.log_file && !page.log_window && page.mouse_visible && !fs::exists(dir / "config.dat"));
  page.graphics["script_codepage"] = "auto";
  round.reset_all();
  auto expected                      = engine::config::defaults();
  expected["ui_language"]            = "ja";
  expected["ignored_update_version"] = "1.0.0";
  check(round.graphics == expected && page.graphics == expected);
  for (auto const& [a, b]: views::zip(round.keys, engine::input::defaults))
    check(
      a.get_key_code() == b.get_key_code()
      && a.get_pad_button() == b.get_pad_button()
      && a.get_pad_index() == b.get_pad_index()
    );
  check(cfg.save_config_file());
  engine::record::RecordBuffer legacy, custom;
  check(legacy.read_from_file(engine::io::utf8_path((dir / "config.dat").wstring())) && legacy.get_entry_count() == 10);
  check(custom.read_from_file(engine::io::utf8_path((dir / "dnc_config.dat").wstring())));
  for (auto const& key: expected | views::keys) check(!legacy.is_exists(key) && custom.is_exists(key));
  check(fs::remove(dir / "config.dat") && fs::remove(dir / "dnc_config.dat") && fs::remove(dir));
}

auto timing() -> void {
  for (int i = 0; i < 4; ++i) {
    check(next_key(true, i) == std::array{1, 3, 3, 3}[i]);
    check(next_key(false, i) == std::array{0, 2, 0, 2}[i]);
  }
  check(!timed(false, 0) && timed(false, 1) && timed(true, 0) && timed(true, 2));
  check(!wait_for_sample(1) && wait_for_sample(0) && wait_for_sample(-1));
  std::println("Woo key transitions=8/8 static timer and automatic timer recovery passed");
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
  ranges::sort(errors);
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
    check(static_cast<bool>(lock.configure({})));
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
    check(static_cast<bool>(non_int.configure({})));
    constexpr std::int64_t refresh_144 = 6'944'444;
    auto const             base_144    = 100 * tick;
    auto const             first_adj   = non_int.correction(101 * tick, {base_144 - 1'000'000, refresh_144}, base_144);
    check(first_adj == 0);
    check(
      non_int.correction(102 * tick + first_adj, {base_144 - 1'000'000 + 2 * refresh_144, refresh_144}, base_144 + tick)
      == 0
    );
  }
  for (std::int64_t refresh: {33'366'700, 33'333'333, 20'000'000, 41'666'667}) {
    FramePacer low;
    check(static_cast<bool>(low.configure({})));
    auto const                                  base     = tick * 100;
    auto                                        target   = base;
    auto const                                  half     = refresh == 33'366'700 || refresh == 33'333'333;
    int                                         presents = 0, slots = 0;
    engine::session::RenderSession::PresentSlot slot;
    FramePacer                                  simulated;
    check(static_cast<bool>(simulated.configure({.frame_delay = false})));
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
      now                 = ranges::max(deadline, end);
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
  check(blocked.last_work_ns() == 1'500'000 && !blocked.work_p99_ns() && !blocked.dynamic_delay_ns());
  for (int i = 1; i <= 60; ++i) {
    blocked.begin_at((100 + i) * tick);
    blocked.finish_at((101 + i) * tick, tick - 1'500'000, {});
  }
  check(blocked.work_p99_ns() == 1'500'000 && blocked.dynamic_delay_ns() == tick - 2'000'000);
  for (auto config: {Pacing{.fast_mode = true}, Pacing{.pseudo_slow = .5}, Pacing{.uncapped = true}}) {
    check(static_cast<bool>(blocked.configure(config)));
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
    check(pad_input.pad_button(0, 4 + SDL_GAMEPAD_BUTTON_DPAD_DOWN) == key_state::free);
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
  std::println("SDL simulated gamepad hotplug, stick, D-pad tap and disconnect passed");
}
}  // namespace

auto main(int argc, char** argv) -> int {
  auto arguments = engine::platform::normalize_arguments(argc, argv);
  auto incoming  = std::vector<std::string>{"C:/archive test/中文.dat", "C:/archive test/日本語"};
  if (arguments.size() == 2 && arguments[1] == "--forward") {
    SingleInstance sender;
    if (sender.acquire("dnc_platform_forward", process::module_directory())) return 1;
    return sender.forward(incoming) ? 0 : 2;
  }
  if (arguments.size() == 2 && arguments[1] == "--probe-pipe") {
    if (!process::emit_bytes("first\nsecond\nready")) return 1;
    auto const output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (auto const errors = GetStdHandle(STD_ERROR_HANDLE); errors && errors != output) CloseHandle(errors);
    CloseHandle(output);
    Sleep(5000);
    return 2;
  }
  {
    auto const               dir = process::module_directory();
    std::stop_source         stop;
    std::vector<std::string> lines;
    std::jthread             interrupt;
    auto const               child = process::run(
      dir, dir + "dnc_platform_test.exe", "dnc_platform_test.exe --probe-pipe", {.on_line = [&](std::string_view line) {
      lines.emplace_back(line);
      if (line == "ready")
        interrupt = std::jthread{[&] {
          Sleep(30);
          stop.request_stop();
        }};
    }, .stop = stop.get_token()}
    );
    check(lines == std::vector<std::string>{"first", "second", "ready"});
    check(!child && child.error() == process::ProcessError::cancelled);
  }
  constexpr DWORD fault{0xc0000005u};
  if (arguments.size() == 2 && arguments[1] == "--probe-crash") {
    RaiseException(fault, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    return 1;
  }
  {
    auto const              dir = process::module_directory();
    std::stop_source        timeout;
    std::mutex              mutex;
    std::condition_variable timer;
    bool                    finished{};
    std::jthread            watchdog{[&] {
      std::unique_lock lock{mutex};
      if (!timer.wait_for(lock, chrono::seconds{5}, [&] { return finished; })) timeout.request_stop();
    }};
    auto const              child = process::run(
      dir, dir + "dnc_platform_test.exe", "dnc_platform_test.exe --probe-crash", {.stop = timeout.get_token()}
    );
    {
      std::lock_guard lock{mutex};
      finished = true;
    }
    timer.notify_one();
    check(!timeout.stop_requested() && child && child->code == fault);
    check(child->text.starts_with("dnc fatal exception code=0xc0000005 addr=0x"));
  }
  check(engine::platform::normalize_arguments(0, argv).empty());
  check(engine::platform::normalize_arguments(-1, argv).empty());
  check(engine::platform::normalize_arguments(3, nullptr).empty());
  std::array<char const*, 4> raw_arguments{"dnc.exe", nullptr, "--headless", "stage.dnh"};
  auto normalized = engine::platform::normalize_arguments(static_cast<int>(raw_arguments.size()), raw_arguments.data());
  check(normalized.size() == 4 && normalized[0] == "dnc.exe" && normalized[1].empty());
  check(normalized[2] == "--headless" && normalized[3] == "stage.dnh");
  auto directory = std::format("{}\\single-instance", fs::current_path().string());
  auto variant   = directory;
  ranges::replace(variant, '\\', '/');
  for (auto& ch: variant)
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - ('a' - 'A'));
  variant += "///";
  SingleInstance canonical, alias;
  check(canonical.acquire("dnc_platform_test", "C:/a//b/./c/.."));
  check(!alias.acquire("dnc_platform_test", "c:\\a\\b\\"));
  canonical.release();
  canonical.release();
  check(alias.acquire("dnc_platform_test", "C:/a/b"));
  SingleInstance first;
  check(first.acquire("dnc_platform_test", directory) && first.locked());
  SingleInstance same_directory;
  check(!same_directory.acquire("dnc_platform_test", variant));
  SingleInstance other_directory;
  check(other_directory.acquire("dnc_platform_test", directory + "/other"));
  SingleInstance other_app;
  check(other_app.acquire("dnc_platform_test_other", directory));
  SingleInstance moved(std::move(other_app));
  check(moved.locked() && !other_app.locked());
  check(!other_app.acquire("dnc_platform_test_other", directory));
  other_app = std::move(moved);
  moved.release();
  check(other_app.locked() && !moved.acquire("dnc_platform_test_other", directory));
  other_app.release();
  SingleInstance after_release;
  check(after_release.acquire("dnc_platform_test_other", directory));
  first.release();
  check(same_directory.acquire("dnc_platform_test", variant));
  std::println("SingleInstance directory normalization, isolation, move and release passed");
  ErrorDialogSpec spec{
    .heading  = "Load failed",
    .summary  = "Missing file",
    .details  = "路径",
    .log_path = "C:\\日志\\game.log",
    .headless = true
  };
  check(show_error_dialog(spec) == DialogAction::suppressed);
  auto const report = format_error_clipboard(spec);
  check(default_error_title().starts_with("dnc v") && std::ranges::count(default_error_title(), '.') == 2);
  check(report.starts_with(
    std::string{default_error_title()}
    + "\r\n\r\nLoad failed\r\n\r\nMissing file\r\n\r\n路径\r\n\r\nLog: C:\\日志\\game.log"
  ));
  check(report.contains("revision="));
  check(format_error_clipboard({.title = "Config", .summary = "Busy"}).starts_with("Config\r\n\r\nBusy\r\n"));
  if (arguments.size() == 2 && arguments[1] == "--window") {
    Window window;
    window.set_ime_enabled(false);
    check(window.ime_enabled());
    check(window.open({.title = "dnc platform", .width = 854, .height = 480, .disable_ime = true}).has_value());
    auto hwnd = static_cast<HWND>(window.native_handle());
    check(hwnd && IsWindow(hwnd) && !IsWindowVisible(hwnd));
    same_directory.release();
    check(first.acquire("dnc_platform_test", directory));
    std::vector<std::string> received;
    check(first.listen(window.sdl_window(), [&](auto batch) {
      received = std::move(batch);
      return true;
    }));
    first.publish_window(window.sdl_window());
    check(!same_directory.acquire("dnc_platform_test", variant));
    check(!same_directory.forward({}) && !same_directory.forward(std::array{std::string{"relative"}}));
    check(same_directory.forward(incoming) && received == incoming && !IsWindowVisible(hwnd));
    first.release();
    SingleInstance receiver;
    auto           dir = process::module_directory();
    check(receiver.acquire("dnc_platform_forward", dir));
    received.clear();
    check(receiver.listen(window.sdl_window(), [&](auto batch) {
      received = std::move(batch);
      return true;
    }));
    receiver.publish_window(window.sdl_window());
    std::atomic_bool done{};
    bool             accepted{};
    std::jthread     sender{[&] {
      auto result = process::run(dir, dir + "dnc_platform_test.exe", "dnc_platform_test.exe --forward", {});
      accepted    = result && result->code == 0;
      done.store(true);
    }};
    while (!done.load()) {
      MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_SENDMESSAGE);
      MSG message{};
      PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
    }
    sender.join();
    check(accepted && received == incoming && !IsWindowVisible(hwnd));
    receiver.release();
    check(first.acquire("dnc_platform_test", directory));
    first.publish_window(window.sdl_window());
    check(same_directory.activate_existing() && !IsWindowVisible(hwnd));
    first.release();
    check(!same_directory.activate_existing() && !IsWindowVisible(hwnd));
    std::println("Hidden SDL window publication, ownership and release passed");
    check(window.ime_enabled());
    // A private desktop can have no default IME. Exercise a real, owned context in that case.
    auto       initial = ImmGetContext(hwnd);
    bool const owned   = !initial;
    if (owned) {
      initial = ImmCreateContext();
      check(initial != nullptr);
      ImmAssociateContext(hwnd, initial);
      check(ImmGetContext(hwnd) == initial);
    }
    check(ImmReleaseContext(hwnd, initial));
    window.set_ime_focus(true);
    check(!window.ime_enabled() && !ImmGetContext(hwnd));
    window.set_ime_focus(false);
    auto restored = ImmGetContext(hwnd);
    check(window.ime_enabled() && restored == initial && ImmReleaseContext(hwnd, restored));
    window.set_ime_focus(true);
    window.set_ime_text_input(true);
    check(window.ime_enabled());
    window.set_ime_text_input(false);
    check(!window.ime_enabled() && !ImmGetContext(hwnd));
    for (int i = 0; i < 2; ++i) {
      window.set_ime_enabled(true);
      auto context = ImmGetContext(hwnd);
      check(window.ime_enabled() && context && ImmReleaseContext(hwnd, context));
      window.set_ime_enabled(false);
      window.set_ime_enabled(false);
      check(!window.ime_enabled() && !ImmGetContext(hwnd));
    }
    window.set_ime_enabled(true);
    if (owned) {
      check(ImmAssociateContext(hwnd, nullptr) == initial);
      check(ImmDestroyContext(initial));
    }
    check(SDL_GetHintBoolean(SDL_HINT_WINDOWS_RAW_KEYBOARD, false));
    check(AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(hwnd), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2));
    std::println("Per-Monitor V2 and SDL raw keyboard hint verified");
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
  if (arguments.size() == 2 && arguments[1] == "--gamepad") {
    gamepad();
    return 0;
  }
  for (bool disabled: {true, false}) {
    ImePolicy ime{.disabled = disabled};
    for (bool focused: {true, false, true}) {
      ime.focused = focused;
      for (bool active: {false, true, false}) {
        ime.text_input = active;
        check(ime.suppress() == (disabled && focused && !active));
        check(ime.start_text() == (focused && active));
      }
    }
  }
  socd();
  font_resolution();
  configuration();
  timing();
  input();
}
