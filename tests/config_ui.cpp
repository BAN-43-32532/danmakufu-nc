#include <SDL3/SDL_events.h>
#include <SDL3/SDL_process.h>
import std;
import dnc.engine.core.config;
import dnc.engine.core.log;
import dnc.engine.graphics.overlay;
import dnc.vendor.imgui;
import dnc.engine.core.types;
import dnc.engine.assets.unicode;
import dnc.engine.graphics.imgui_host;
import dnc.config.view;
import dnc.engine.platform.config_text;
import dnc.engine.session.presentation;

namespace {
void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::println(stderr, "UI check failed at line {}", loc.line());
    std::terminate();
  }
}

void theme_options(char const* program) {
  using namespace engine;
  namespace fs = std::filesystem;
  check(config::defaults().at("ui_theme") == "auto");
  for (auto setting: presentation::light_settings) {
    check(config::defaults().at(setting.key) == setting.initial);
    for (int n: {setting.min, setting.max}) check(config::valid(setting.key, std::to_string(n)));
    for (int n: {setting.min - 1, setting.max + 1}) check(!config::valid(setting.key, std::to_string(n)));
    for (auto value: {"", "1.2", "-0", "100a", "999999999999"}) check(!config::valid(setting.key, value));
  }
  check(config::valid("sprite_filter", "bicubic") && !config::valid("sprite_filter", "cubic"));
  for (auto mode: presentation::hdr_modes) check(config::valid("hdr_mode", mode));
  for (auto style: presentation::hdr_styles) check(config::valid("hdr_style", style));
  for (auto value: {"", "bogus", "Dark", "1"}) check(!config::valid("ui_theme", value));

  auto dir = fs::path(std::format("theme-test-{}", std::chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directory(dir));
  auto exe = dir / "dnc_config.exe";
  check(fs::copy_file(fs::path(program).parent_path() / "dnc_config.exe", exe));
  auto command = [&](char const* option, int expected, std::string_view output) {
    auto                                                        path = exe.string();
    char const*                                                 args[]{path.c_str(), option, nullptr};
    std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> child(
      SDL_CreateProcess(args, true), SDL_DestroyProcess
    );
    check(bool(child));
    int                                        code = -1;
    std::size_t                                size{};
    std::unique_ptr<void, decltype(&SDL_free)> bytes(SDL_ReadProcess(child.get(), &size, &code), SDL_free);
    check(code == expected && size == output.size());
    if (size) check(bytes && std::string_view(static_cast<char const*>(bytes.get()), size) == output);
  };
  command("--get-ui-theme", 0, "ui_theme=auto\n");
  command(
    "--get-hdr",
    0,
    "hdr_mode=off hdr_style=danmaku_glow hdr_paper_white=auto hdr_peak_nits=auto hdr_boost=100 hdr_saturation=100 "
    "hdr_ui_nits=200\n"
  );
  command("--window-size=2880x2160", 0, "");
  command("--get-window-size", 0, "window_size=2880x2160\n");
  command("--window-size=3841x2160", 2, "");
  command("--window-size=", 0, "");
  command("--get-window-size", 0, "window_size=\n");
  command("--hdr-paper-white=auto", 0, "");
  command("--hdr-peak-nits=auto", 0, "");
  command("--hdr-boost=auto", 2, "");
  command("--hdr-mode=on", 0, "");
  command("--hdr_style=cinema_soft", 0, "");
  command("--hdr-boost=201", 2, "");
  command("--sprite-filter=bicubic", 0, "");
  command(
    "--get-hdr",
    0,
    "hdr_mode=on hdr_style=cinema_soft hdr_paper_white=auto hdr_peak_nits=auto hdr_boost=100 hdr_saturation=100 "
    "hdr_ui_nits=200\n"
  );
  for (auto value: {"light", "auto", "dark"}) {
    check(config::valid("ui_theme", value));
    command(std::format("--ui-theme={}", value).c_str(), 0, "");
    command("--get-ui-theme", 0, std::format("ui_theme={}\n", value));
    check(config::Configuration(dir.wstring()).graphics.at("ui_theme") == value);
  }
  command("--ui-theme=bogus", 2, "");
  command("--get-ui-theme", 0, "ui_theme=dark\n");
  check(!fs::exists(dir / "config.dat"));
  config::Configuration cfg(dir.wstring());
  auto                  draft = config_ui::ConfigModel::from_configuration(cfg);
  check(presentation::make_sprite_filter(draft.graphics) == graphics::sprite_filter::bicubic);
  auto const hdr = presentation::make_present_config(draft.graphics).hdr;
  check(hdr.mode == graphics::hdr_mode::on && hdr.style == graphics::hdr_style::cinema_soft);
  auto reset = [&] {
    for (auto const& [key, value]: config::defaults())
      if (key.starts_with("hdr_") || key == "sprite_filter") check(draft.graphics.at(key) == value);
  };
  for (auto setting: presentation::light_settings) draft.graphics[setting.key] = std::to_string(setting.max);
  draft.reset_tab(config_ui::ConfigTab::graphics);
  reset();
  check(draft.graphics.at("ui_theme") == "dark");
  draft.reset_tab(config_ui::ConfigTab::option);
  check(draft.graphics.at("ui_theme") == "dark");
  draft.graphics["ui_theme"]       = "light";
  draft.graphics["hdr_mode"]       = "auto";
  draft.graphics["hdr_saturation"] = "72";
  draft.reset_all();
  reset();
  check(draft.graphics.at("ui_theme") == "auto");
  draft.apply_to(cfg);
  check(cfg.save_config_file(true));
  command("--get-ui-theme", 0, "ui_theme=auto\n");
  check(fs::remove(dir / "dnc_config.dat") && !fs::exists(dir / "config.dat"));
  check(fs::remove(exe) && fs::remove(dir));
}

void overlay_themes(engine::presentation::Output& output, engine::graphics::RenderTargetHandle target) {
  using namespace engine;
  using enum config_ui::ThemeMode;
  log::FileLog     file;
  overlay::Overlay overlay;
  overlay.attach(file, "Theme test", true, false);
  for (auto mode: {light, dark, high_contrast, light}) {
    overlay.set_theme(mode);
    check(bool(overlay.render(output, 920, 688, 1.f, target)) && overlay.stats().draws);
    auto const  palette = config_ui::palette_for(mode);
    auto const& colors  = gui::GetStyle().Colors;
    auto        matches = [&](int index, std::uint32_t rgb) {
      auto a = colors[index], b = imgui::color(rgb);
      check(a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w);
    };
    matches(ImGuiCol_WindowBg, palette.window_bg);
    matches(ImGuiCol_Text, palette.text);
    matches(ImGuiCol_CheckMark, palette.accent);
  }
}

void footer_geometry(engine::imgui::Host& host, desktop::View& view, float dpi) {
  using namespace engine;

  struct Viewport {
    int width, height, rows;
  };

  constexpr Viewport sizes[]{
    {920, 688, 1},
    {880, 640, 1},
    {700, 520, 2},
    {440, 520, 3}
  };
  for (auto theme: config_text::theme_values) {
    view.draft.graphics.at("ui_theme") = theme;
    view.style(config_ui::resolve_theme(config_ui::system_dark, false, theme), dpi);
    for (auto lang: config_text::languages) {
      view.draft.graphics.at("ui_language") = lang;
      for (auto [width, height, rows]: sizes) {
        auto w = static_cast<int>(float(width) * dpi);
        auto h = static_cast<int>(float(height) * dpi);
        host.begin({w, h, 1});
        check(view.draw() == desktop::Action::none);
        for (auto tab: {config_ui::ConfigTab::device, config_ui::ConfigTab::graphics}) {
          gui::EndFrame();
          host.begin({w, h, 1});
          view.tab = tab;
          check(view.draw() == desktop::Action::none);
          if (tab == config_ui::ConfigTab::graphics) {
            check(view.number_rects.size() == 21);
            for (std::size_t i = 0; i < view.number_rects.size(); ++i) {
              auto box = view.number_rects[i];
              check(box.min_x >= 0 && box.max_x <= float(w) && box.max_x > box.min_x && box.max_y > box.min_y);
              for (auto prev: std::span(view.number_rects).first(i))
                check(
                  box.min_x >= prev.max_x
                  || prev.min_x >= box.max_x
                  || box.min_y >= prev.max_y
                  || prev.min_y >= box.max_y
                );
            }
          }
        }
        auto const& controls = view.footer_layout.controls;
        auto        verify   = [&](bool ok, std::source_location loc = std::source_location::current()) {
          if (ok) return;
          std::println(stderr, "Footer {}x{} dpi={} {} {} rows={}", w, h, dpi, lang, theme, view.footer_layout.rows);
          for (auto r: controls) std::println(stderr, "({}, {}) to ({}, {})", r.min_x, r.min_y, r.max_x, r.max_y);
          check(false, loc);
        };
        verify(view.footer_layout.rows == rows);
        auto const& style       = gui::GetStyle();
        auto const  label_width = [&](config_text::Text const& text) {
          return gui::CalcTextSize(text[view.language()].data()).x + style.ItemInnerSpacing.x;
        };
        auto bounds      = controls;
        bounds[2].min_x -= label_width(config_text::main[3]);
        bounds[3].min_x -= label_width(config_text::theme);
        for (std::size_t i = 0; i < bounds.size(); ++i) {
          auto a = bounds[i];
          verify(a.min_x >= 0 && a.max_x <= float(w) && a.min_y >= 0 && a.max_y <= float(h));
          verify(a.min_x < a.max_x && a.min_y < a.max_y);
          if (i % 2) verify(a.min_y == bounds[i - 1].min_y);
          for (auto b: std::span(bounds).first(i)) {
            if (a.min_y == b.min_y) verify(a.min_x >= b.max_x + 4 * dpi || b.min_x >= a.max_x + 4 * dpi);
            else verify(a.min_y >= b.max_y || b.min_y >= a.max_y);
          }
        }
        auto const left = bounds[0], middle = bounds[2], right = bounds[4];
        verify(left.min_x == style.WindowPadding.x);
        verify(std::abs(bounds[5].max_x + style.WindowPadding.x - float(w)) <= 1);
        if (rows == 1) {
          verify(left.min_y == middle.min_y && middle.min_y == right.min_y);
          verify(std::abs((middle.min_x - bounds[1].max_x) - (right.min_x - bounds[3].max_x)) <= 2);
        } else {
          verify(middle.min_x == left.min_x && middle.max_y < left.min_y);
          verify(rows == 2 ? left.min_y == right.min_y : left.max_y < right.min_y);
        }
        auto const combo_padding = 2 * style.FramePadding.x + gui::GetFrameHeight();
        for (auto text: {"English", "简体中文", "日本語"})
          verify(controls[2].max_x - controls[2].min_x >= gui::CalcTextSize(text).x + combo_padding);
        for (auto const& items: config_text::themes)
          for (auto text: items)
            verify(controls[3].max_x - controls[3].min_x >= gui::CalcTextSize(text.data()).x + combo_padding);
        gui::EndFrame();
      }
    }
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
        if (!gui::GetFont()->IsGlyphInFont(static_cast<ImWchar>(c))) {
          std::println("Missing glyph {} U+{:04x}", word, static_cast<unsigned>(c));
          check(false);
        }
      }
    }
  };
  for (auto const& row: {hdr_title,     hdr_style,  anchors,     clipping,        sdr_preview,
                         detect,        calibrate,  close_panel, hdr_fallback,    unavailable_fallback,
                         cpu_rendering, theme,      title,       automatic,       no_pad,
                         gpu_label,     fxaa,       display,     general,         pad,
                         bind_hint,     reset,      reset_tab,   reset_all,       downloads,
                         github,        save_error, start_error, link_error,      cache_error,
                         complete,      partial,    empty_cache, cli_empty_cache, cli_cache_error})
    validate(row);
  for (auto help: calibration_guide) check(std::ranges::count(help, '\n') == 2);
  for (auto rows: std::initializer_list<std::span<Text const>>{
         themes,
         tabs,
         engine::config_text::main,
         device,
         engine::config_text::graphics,
         gpu,
         presets,
         hdr_modes,
         hdr_styles,
         light_labels,
         cards,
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
  theme_options(argv[0]);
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
    {L"auto", true, true, true},
    {L"d3d12", false},
    {L"d3d11", true},
    {L"vulkan", true}
  };
  for (float dpi: {1.f, 1.25f, 1.5f}) {
    int  w = static_cast<int>(920 * dpi), h = static_cast<int>(688 * dpi);
    auto target = gpu.create_render_target(static_cast<unsigned>(w), static_cast<unsigned>(h));
    check(bool(target));
    if (dpi == 1.f) {
      overlay_themes(output, *target);
      host.activate();
    }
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
    view.display_bounds                = {1920, 1080};
    view.draft.graphics["window_size"] = "2880x2160";
    check(draw() == none && view.window_preview.contains("1440 x 1080") && view.window_preview.contains("2880 x 2160"));
    check(view.window_enabled[4] && !view.window_enabled[6] && !view.window_enabled[7] && !view.window_enabled[8]);
    check(view.draft.graphics.at("window_size") == "2880x2160");
    view.display_bounds = {3840, 2160};
    check(draw() == none && view.window_enabled[8] && view.window_preview == "2880 x 2160");
    view.draft.graphics["window_size"].clear();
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
    if (dpi == 1.f) {
      view.draft.graphics.at("ui_language") = "zh-CN";
      view.tab                              = ConfigTab::graphics;
      view.style(ThemeMode::light, dpi);
      auto real = config::choices(true);
      for (auto const& item: real)
        std::println(
          "{}: high_performance={} integrated={}",
          text::to_utf8(item.name).value_or(""),
          item.high_performance,
          item.integrated
        );
      auto& preference = view.draft.graphics.at("gpu");
      auto& backend    = view.draft.graphics.at("backend");
      backend          = "auto";
      auto menu =
        [&](std::string_view name, bool high, bool integrated, std::string_view saved, std::string_view preview) {
        view.backends.front() = {L"auto", true, high, integrated};
        preference            = saved;
        check(draw() == none && draw() == none && preference == saved);
        check(view.gpu_preview == preview);
        check(click(550, 175) == none && draw() == none && draw() == none && view.popup_open);
        check(preference == saved);
        if (capture) {
          unsigned                  width{}, height{};
          std::vector<std::uint8_t> pixels;
          check(bool(gpu.readback_rgba(*target, width, height, pixels)));
          auto file = std::format("build/config4/gpu-{}.rgba", name);
          check(io::atomic_write(std::wstring(std::from_range, file), std::as_bytes(std::span(pixels))).has_value());
        }
      };
      auto const& local = real.front();
      menu(
        "local",
        local.high_performance,
        local.integrated,
        "auto",
        local.high_performance || local.integrated ? "自动" : "自动（GPU 不可用，使用 CPU 渲染）"
      );
      check(click(20, 14) == none && draw() == none && !view.popup_open);
      menu("integrated", false, true, "high_performance", "高性能（不可用，回退为集成显卡）");
      check(click(500, 240) == none && preference == "high_performance" && view.popup_open);
      check(click(500, 266) == none && preference == "integrated" && !view.popup_open);
      menu("discrete", true, false, "integrated", "集成显卡（不可用，回退为高性能）");
      check(click(500, 266) == none && preference == "integrated" && view.popup_open);
      check(click(500, 240) == none && preference == "high_performance");
      menu("cpu", false, false, "high_performance", "高性能（不可用，回退为 CPU）");
      for (float y: {240.f, 266.f}) check(click(500, y) == none && preference == "high_performance" && view.popup_open);
      check(click(500, 212) == none && preference == "auto" && !view.popup_open);
      check(draw() == none && view.gpu_preview == "自动（GPU 不可用，使用 CPU 渲染）");
      preference = "integrated";
      check(draw() == none && preference == "integrated" && view.gpu_preview == "集成显卡（不可用，回退为 CPU）");

      backend                           = "d3d12";
      view.backends[2].high_performance = true;
      check(draw() == none && backend == "d3d12" && view.backend_preview == "D3D12（不可用，回退为D3D11）");
      check(preference == "integrated" && view.gpu_preview == "集成显卡（不可用，回退为高性能）");
      view.draft.graphics.at("ui_language") = "en";
      check(draw() == none && view.backend_preview == "D3D12 (unavailable, falling back to D3D11)");
      check(view.gpu_preview == "Integrated (unavailable, falling back to High Performance)");
      view.draft.graphics.at("ui_language") = "ja";
      check(draw() == none && view.gpu_preview == "内蔵 GPU（利用不可、高性能にフォールバック）");
      check(view.backend_preview == "D3D12（利用不可、D3D11にフォールバック）");
      view.draft.graphics.at("ui_language") = "zh-CN";
      auto open_backend                     = [&] {
        check(draw() == none && click(550, 134) == none && draw() == none && draw() == none && view.popup_open);
        check(backend == "d3d12" && preference == "integrated");
      };
      open_backend();
      check(click(500, 199) == none && view.popup_open && backend == "d3d12");
      check(click(500, 225) == none && backend == "d3d11" && preference == "integrated");
      backend = "d3d12";
      open_backend();
      check(click(500, 171) == none && backend == "auto" && preference == "integrated");
      backend                    = "d3d12";
      view.backends[2].available = view.backends[3].available = false;
      check(draw() == none && backend == "d3d12" && view.backend_preview == "D3D12（不可用，回退为自动）");
      view.backends[2].available = view.backends[3].available = true;
      backend = preference  = "auto";
      view.backends.front() = {L"auto", true, true, true};
    }
    footer_geometry(host, view, dpi);
    check(bool(gpu.destroy_render_target(*target)));
  }
  view.tab     = ConfigTab::graphics;
  view.display = {.max_nits = 4500, .sdr_white_nits = 70};
  view.detect_display();
  check(view.draft.graphics.at("hdr_paper_white") == "80" && view.draft.graphics.at("hdr_peak_nits") == "4000");
  view.draft.reset_all();
  view.draft.graphics["hdr_mode"]        = "on";
  view.draft.graphics["sprite_filter"]   = "bicubic";
  view.display                           = {.hdr_active = true, .max_nits = 410, .sdr_white_nits = 240};
  view.draft.graphics["hdr_paper_white"] = "200";
  view.open_calibration                  = true;
  view.active_hdr                        = graphics::hdr_output::scrgb;
  view.draft.graphics["hdr_ui_nits"]     = "120";
  for (float dpi: {1.f, 1.25f, 1.5f})
    for (auto size: {
           std::pair{920, 688},
           std::pair{880, 640},
           std::pair{700, 520}
    }) {
      int  w = int(float(size.first) * dpi), h = int(float(size.second) * dpi);
      auto target = gpu.create_render_target(unsigned(w), unsigned(h));
      check(bool(target));
      for (auto mode: {ThemeMode::light, ThemeMode::dark, ThemeMode::high_contrast}) {
        view.style(mode, dpi);
        for (auto lang: config_text::languages) {
          view.draft.graphics.at("ui_language") = lang;
          for (int i = 0; i < 2; ++i) {
            host.begin({w, h, 1});
            check(view.draw(&output) == desktop::Action::none && !view.preview_failed && view.popup_open);
            check(bool(host.submit(output, stats, *target, view.ui_nits(), view.encoded)));
          }
          if (dpi == 1 && lang == "en" && mode == ThemeMode::light && size.first == 920) {
            auto redraw = [&] {
              host.begin({w, h, 1});
              check(view.draw(&output) == desktop::Action::none && view.popup_open);
              check(bool(host.submit(output, stats, *target, view.ui_nits(), view.encoded)));
            };
            auto input = [&](unsigned row, std::string_view digits, bool enter = true) {
              auto  box = view.calibration_rects.at(7 + 3 * row);
              auto& io  = gui::GetIO();
              io.AddMousePosEvent((box.min_x + box.max_x) / 2, (box.min_y + box.max_y) / 2);
              redraw();
              io.AddMouseButtonEvent(0, true);
              redraw();
              io.AddMouseButtonEvent(0, false);
              redraw();
              for (char digit: digits) {
                io.AddInputCharacter(unsigned(digit));
                redraw();
              }
              if (!enter) {
                io.AddMousePosEvent(150, box.min_y + 2);
                redraw();
                io.AddMouseButtonEvent(0, true);
                redraw();
                io.AddMouseButtonEvent(0, false);
                redraw();
                return;
              }
              SDL_Event event{};
              event.type         = SDL_EVENT_KEY_DOWN;
              event.key.scancode = SDL_SCANCODE_RETURN;
              host.event(event);
              redraw();
              event.type = SDL_EVENT_KEY_UP;
              host.event(event);
              redraw();
            };
            input(1, "410");
            check(view.draft.graphics.at("hdr_peak_nits") == "410");
            input(0, "240");
            check(view.draft.graphics.at("hdr_paper_white") == "240");
            input(4, "999", false);
            check(view.draft.graphics.at("hdr_ui_nits") == "400");
            view.draft.graphics["hdr_style"] = "accurate";
            redraw();
            input(2, "150");
            check(view.draft.graphics.at("hdr_boost") == "100");
            view.draft.graphics["hdr_style"]       = "danmaku_glow";
            view.draft.graphics["hdr_peak_nits"]   = "auto";
            view.draft.graphics["hdr_paper_white"] = "200";
            view.draft.graphics["hdr_ui_nits"]     = "120";
            redraw();
          }
          if (capture && dpi == 1 && lang == "zh-CN" && mode == ThemeMode::dark) {
            std::vector<std::uint8_t> pixels;
            unsigned                  tw{}, th{};
            check(bool(gpu.readback_rgba(*target, tw, th, pixels)));
            check(
              io::atomic_write(std::format(L"build/config4/balance-{}x{}.rgba", w, h), std::as_bytes(std::span(pixels)))
                .has_value()
            );
          }
          auto const& items = view.calibration_rects;
          check(items.size() == 24 && view.draft.graphics.at("hdr_mode") == "on");
          auto card = items[3];
          for (unsigned i = 0; i < 3; ++i) {
            float center = card.min_x + (float(i) + .5f) * (card.max_x - card.min_x) / 3;
            check(std::abs((items[i].min_x + items[i].max_x) / 2 - center) < 2);
          }
          check(std::abs((card.max_x - card.min_x) * 168 / 768 - (card.max_y - card.min_y)) < 1.1f);
          for (std::size_t i = 0; i < items.size(); ++i) {
            auto a = items[i];
            check(
              a.min_x >= 0
              && a.min_y >= 0
              && a.max_x <= float(w)
              && a.max_y <= float(h)
              && a.max_x > a.min_x
              && a.max_y > a.min_y
            );
            for (auto const& b: std::span(items).first(i)) {
              if (a.min_x >= b.max_x || b.min_x >= a.max_x || a.min_y >= b.max_y || b.min_y >= a.max_y) continue;
              std::println(
                stderr,
                "{}x{} {} {} conflict {} [{} {} {} {}] vs {} [{} {} {} {}]",
                w,
                h,
                lang,
                dpi,
                i,
                a.min_x,
                a.min_y,
                a.max_x,
                a.max_y,
                &b - items.data(),
                b.min_x,
                b.min_y,
                b.max_x,
                b.max_y
              );
              check(false);
            }
          }
        }
      }
      check(bool(gpu.destroy_render_target(*target)));
    }
  std::vector<float> preview;
  unsigned           pw{}, ph{};
  check(gpu.readback_rgba16f(view.preview_target, pw, ph, preview) && pw == 768 && ph == 168);
  auto patch = [&](unsigned x, unsigned y = 84) { return preview[4 * (pw * y + x)]; };
  std::println(
    "FP16 nits peak={}/{} white={}/{} UI={} black={}/{}",
    80 * patch(10),
    80 * patch(128),
    80 * patch(270),
    80 * patch(490),
    80 * patch(384),
    80 * patch(532),
    80 * patch(640)
  );
  check(patch(10) == 125 && patch(128) == 5.125f && patch(270) == 3 && patch(490) == 2.5f && patch(384) == 1.5f);
  check(patch(532) == 0 && patch(640) > 0 && patch(640) < .25f);
  for (auto [y, gray]: {
         std::pair{ 50u, .02f},
         std::pair{ 84u, .04f},
         std::pair{122u, .08f}
  }) {
    float brightest = 0;
    for (unsigned x = 512; x < 768; ++x) brightest = std::max(brightest, patch(x, y));
    check(std::abs(brightest - 2.5f * std::pow(gray, 2.2f)) < .0001f);
  }
  check(
    gpu.destroy_render_target(view.scene)
    && gpu.destroy_render_target(view.preview_target)
    && gpu.destroy_texture(view.sprite)
  );
  std::println("81 HDR calibration layouts, FP16 peak and paper white verified");
  check(bool(gpu.wait_idle()) && !gpu.telemetry().debug_error_count);
  std::println("108 footer layouts, including 27 extreme narrow viewports");
  std::println("108 UI renders, three palettes, three DPI levels, three languages, four tabs. WARP debug errors 0");
}
