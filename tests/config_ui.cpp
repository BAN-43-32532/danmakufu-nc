#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <imgui.h>
#include <SDL3/SDL.h>
import std;
import dnc.engine.core.types;
import dnc.engine.assets.unicode;
import dnc.engine.graphics.imgui_host;
#include "../app/config/view.hpp"

namespace {
void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::println(stderr, "UI check failed at line {}", loc.line());
    std::abort();
  }
}

void translations() {
  using namespace engine::config_text;
  auto validate = [](Text const& words) {
    for (auto word: words) {
      check(!word.empty() && !word.contains("(&F)") && !word.contains("(&X)") && !word.ends_with(" "));
      auto wide = engine::text::from_utf8(word);
      check(wide.has_value());
      for (auto c: *wide) {
        if (!ImGui::GetFont()->IsGlyphInFont(static_cast<ImWchar>(c))) {
          std::println(stderr, "Missing glyph {} U+{:04x}", word, static_cast<unsigned>(c));
          check(false);
        }
      }
    }
  };
  for (auto const& row:
       {title,      automatic,   no_pad,    gpu_label, fxaa,        display,         general,        pad,
        bind_hint,  reset,       reset_tab, reset_all, downloads,   github,          save_error,     start_error,
        link_error, cache_error, complete,  partial,   empty_cache, cli_empty_cache, cli_cache_error})
    validate(row);
  for (auto rows: std::initializer_list<std::span<Text const>>{
         tabs,
         engine::config_text::main,
         device,
         engine::config_text::graphics,
         gpu,
         presets,
         sampling,
         filters,
         columns,
         actions,
         options,
         rates,
         pages,
         maintenance
       })
    for (auto const& row: rows) validate(row);
  check(CacheResult::cleared(2, 123, 0).status[1] == "清除 2 个缓存文件，释放 123 字节，失败 0 项。");
}
}  // namespace

auto main(int argc, char** argv) -> int {
  using namespace engine;
  using namespace engine::config_ui;
  bool                 capture = argc == 2 && std::string_view(argv[1]) == "--capture";
  presentation::Output output;
  auto                 renderer = std::make_unique<graphics::Renderer<graphics::D3d11Backend>>();
  auto&                gpu      = *renderer;
  check(bool(gpu.initialize({.prefer_warp = true, .enable_debug_layer = true})));
  check(gpu.telemetry().is_warp);
  output.install(std::move(renderer));
  imgui::Host   host;
  imgui::Stats  stats;
  desktop::View view{};
  view.backends = {
    {  L"auto",  true},
    { L"d3d12", false},
    { L"d3d11",  true},
    {L"vulkan",  true}
  };
  for (float dpi: {1.f, 1.25f, 1.5f}) {
    int  w = static_cast<int>(920 * dpi), h = static_cast<int>(688 * dpi);
    auto target = gpu.create_render_target(static_cast<unsigned>(w), static_cast<unsigned>(h));
    check(bool(target));
    for (auto mode: {ThemeMode::light, ThemeMode::dark, ThemeMode::high_contrast}) {
      view.style(mode, dpi);
      for (auto lang: config_text::languages) {
        view.draft.graphics["ui_language"] = lang;
        for (auto tab: {ConfigTab::device, ConfigTab::graphics, ConfigTab::key, ConfigTab::option}) {
          view.tab = tab;
          for (int i = 0; i < 3; ++i) {
            host.begin({w, h, 1});
            if (i == 0 && tab == ConfigTab::device && lang == "en") translations();
            check(view.draw() == desktop::Action::none);
            check(bool(host.submit(output, stats, *target)) && stats.draws);
          }
          unsigned                  width{}, height{};
          std::vector<std::uint8_t> pixels;
          check(bool(gpu.readback_rgba(*target, width, height, pixels)));
          check(width == static_cast<unsigned>(w) && height == static_cast<unsigned>(h));
          auto sample = [&](int x, int y) {
            auto off = (static_cast<std::size_t>(y) * width + static_cast<unsigned>(x)) * 4;
            return (unsigned(pixels[off]) << 16) | (unsigned(pixels[off + 1]) << 8) | pixels[off + 2];
          };
          check(sample(5, 5) == view.palette.window_bg);
          check(
            sample(static_cast<int>(float(32 + std::to_underlying(tab) * 222) * dpi), static_cast<int>(30 * dpi))
            == view.palette.accent
          );
          if (capture) {
            auto file = std::format(
              "build/config4/{}-{}-{}-{}.rgba",
              lang,
              static_cast<int>(dpi * 100),
              std::to_underlying(mode),
              std::to_underlying(tab)
            );
            check(io::atomic_write(std::wstring(std::from_range, file), std::as_bytes(std::span(pixels))).has_value());
          }
        }
      }
    }
    // Drive the same SDL event bridge without moving a system cursor on a non-input desktop.
    auto draw = [&] {
      host.begin({w, h, 1});
      auto action = view.draw();
      check(bool(host.submit(output, stats, *target)));
      return action;
    };
    auto click = [&](float x, float y) {
      SDL_Event event{};
      event.type     = SDL_EVENT_MOUSE_MOTION;
      event.motion.x = x * dpi;
      event.motion.y = y * dpi;
      host.event(event);
      check(draw() == desktop::Action::none);
      event               = {};
      event.type          = SDL_EVENT_MOUSE_BUTTON_DOWN;
      event.button.button = SDL_BUTTON_LEFT;
      event.button.down   = true;
      event.button.x      = x * dpi;
      event.button.y      = y * dpi;
      host.event(event);
      check(draw() == desktop::Action::none);
      event.type        = SDL_EVENT_MOUSE_BUTTON_UP;
      event.button.down = false;
      host.event(event);
      return draw();
    };
    using enum desktop::Action;
    view.draft.reset_all();
    check(click(120, 34) == none && view.tab == ConfigTab::device);
    check(draw() == none && draw() == none);
    check(click(54, 326) == none && view.draft.graphics.at("mute") == "1");
    check(click(793, 32) == none && view.tab == ConfigTab::option);
    check(draw() == none && draw() == none);
    check(click(54, 254) == none && view.draft.graphics.at("auto_update") == "0");
    check(click(54, 295) == none && view.draft.graphics.at("disable_ime") == "0");
    view.busy = true;
    check(click(720, 654) == none && click(842, 654) == none && click(70, 654) == none);
    view.busy = false;
    check(click(720, 654) == save && click(842, 654) == cancel && click(70, 654) == start);
    view.draft.pad_index = 2;
    view.pads            = {"1  Gamepad"};
    check(click(575, 34) == none && view.tab == ConfigTab::key);
    check(draw() == none && draw() == none);
    check(view.draft.pad_index == 2);
    check(click(76, 227) == none && view.capture == 0);
    view.advance();
    check(view.capture == 1);
    check(click(120, 34) == none && !view.capture);
    check(bool(gpu.destroy_render_target(*target)));
  }
  check(bool(gpu.wait_idle()) && !gpu.telemetry().debug_error_count);
  std::println("108 UI renders, three palettes, three DPI levels, three languages, four tabs. WARP debug errors 0");
}
