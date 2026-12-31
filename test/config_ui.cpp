#include <SDL3/SDL_events.h>
#include <SDL3/SDL_process.h>
import std;
import dnc.engine.core.directory;
import dnc.engine.platform;
import dnc.engine.core.config;
import dnc.engine.core.record;
import dnc.vendor.imgui;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;
import dnc.engine.graphics.imgui_host;
import dnc.config.view;
import dnc.config.cli;
import dnc.engine.platform.config_text;
import dnc.engine.session.presentation;
import dnc.engine.core.diag;

namespace chrono = std::chrono;
namespace fs = std::filesystem;
namespace ranges = std::ranges;

namespace {
void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::println(stderr, "UI check failed at line {}", loc.line());
    std::terminate();
  }
}

void theme_options(std::string_view program) {
  using namespace engine;
  check(config::defaults().at("ui_theme") == "auto");
  check(presentation::is_flag("socd_last_input"));
  check(presentation::default_options().at("socd_last_input") == "0");
  auto defaults = config::defaults();
  check(defaults.at("hdr_mode") == "off");
  for (auto key: {"hdr_black_nits", "hdr_peak_nits", "hdr_paper_white", "hdr_ui_nits"})
    check(defaults.at(key) == "auto");
  check(defaults.at("hdr_display_id").empty());
  for (auto value: {"auto", "0", "0.0", "0.01", "1.99", "2.00"}) check(config::valid("hdr_black_nits", value));
  for (auto value: {"", "2.01", "0.001", "-0", "1e0", "1.", "nan", ".4", "0..0"})
    check(!config::valid("hdr_black_nits", value));
  check(presentation::format_black_nits(.1f) == "0.10");
  check(!config::valid("hdr_display_id", std::string(49, 'a')) && !config::valid("hdr_display_id", "zzzz"));
  graphics::HdrConfig saved{
    .paper_white_nits = 180, .peak_nits = 750, .ui_nits = 140, .black_nits = .2f, .display_id = "ba01"
  };
  graphics::DisplayHdrInfo monitor{
    .hdr_active = true, .min_nits = .01f, .max_nits = 410, .sdr_white_nits = 240, .display_id = "bc02"
  };
  auto effective = graphics::resolve_hdr(saved, monitor);
  check(
    graphics::hdr_display_mismatch(saved, monitor)
    && effective.black_nits == .01f
    && effective.peak_nits == 410
    && effective.paper_white_nits == 240
    && effective.ui_nits == 240
  );
  monitor.display_id = "ba01";
  effective          = graphics::resolve_hdr(saved, monitor);
  check(
    !graphics::hdr_display_mismatch(saved, monitor)
    && effective.black_nits == .2f
    && effective.peak_nits == 750
    && effective.paper_white_nits == 180
    && effective.ui_nits == 140
  );
  for (int n = 0; n <= 10000; ++n)
    check(std::abs(graphics::pq_to_nits(graphics::nits_to_pq(static_cast<float>(n))) - static_cast<float>(n)) < .5f);
  check(
    graphics::default_peak_slider_max(600) == 1000
    && graphics::default_peak_slider_max(601) == 2000
    && graphics::default_peak_slider_max(1200) == 2000
    && graphics::default_peak_slider_max(1201) == 4000
  );
  auto mask = config_ui::build_taiji_calibration_mask();
  check(mask.size() == 256 * 256 * 4);
  auto sample = [&](unsigned x, unsigned y, unsigned red, unsigned green) {
    auto i = (256 * y + x) * 4;
    check(mask[i] == red && mask[i + 1] == green && mask[i + 2] == 0 && mask[i + 3] == 255);
  };
  sample(0, 0, 0, 0);
  sample(128, 65, 255, 0);
  sample(128, 190, 0, 255);
  sample(50, 128, 255, 0);
  sample(204, 128, 0, 255);
  sample(108, 5, 0, 0);
  sample(147, 250, 0, 0);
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

  auto dir = fs::path(std::format("theme-test-{}", chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directory(dir));
  config::Configuration initial_config(engine::io::utf8_path(dir.wstring()));
  check(initial_config.is_log_file() && initial_config.graphics.at("pause_on_blur") == "1");
  check(presentation::match_visual_preset(initial_config.graphics) == presentation::VisualPreset::hd_smooth);
  check(!initial_config.graphics.contains("gpu_boost") && !config::is_flag("gpu_boost"));
  auto exe = dir / "dnc_config.exe";
  check(fs::copy_file(fs::path(program).parent_path() / "dnc_config.exe", exe));
  auto process = [&](char const* option, int expected, std::string_view output) {
    auto                                                        path = exe.string();
    std::array<char const*, 3> args{path.c_str(), option, nullptr};
    std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> child(
      SDL_CreateProcess(args.data(), true), SDL_DestroyProcess
    );
    check(static_cast<bool>(child));
    int                                        code = -1;
    std::size_t                                size{};
    std::unique_ptr<void, decltype(&SDL_free)> bytes(SDL_ReadProcess(child.get(), &size, &code), SDL_free);
    check(code == expected && size == output.size());
    if (size) check(bytes && std::string_view(static_cast<char const*>(bytes.get()), size) == output);
  };
  constexpr auto offset_key = "legacy_multiline_string_line_offset";
  check(config::defaults().at(offset_key) == "auto");
  for (auto setting: {"on", "off", "auto"}) {
    auto const option = std::format("--legacy-multiline-string-line-offset={}", setting);
    process(option.c_str(), 0, "");
    check(initial_config.load_config_file() && initial_config.graphics.at(offset_key) == setting);
    check(!fs::exists(dir / "config.dat"));
  }
  process("--legacy-multiline-string-line-offset=1", 2, "");
  check(config::defaults().at("game_mode") == "auto");
  for (auto value: {"auto", "woo", "ph3", "ph3sx_130", "ph3sx", "zlabel"}) check(config::valid("game_mode", value));
  for (auto value: {"", "Woo", "1"}) check(!config::valid("game_mode", value));
  process("--get-timing", 0, "high_refresh=1 logic_fps=auto game_fps=60 audio_sample_rate=auto audio_speed=original\n");
  for (auto arg: {"--high-refresh=0", "--logic-fps=97", "--game-fps=120", "--audio-rate=88200", "--audio-speed=follow"})
    process(arg, 0, "");
  process("--get-timing", 0, "high_refresh=0 logic_fps=97 game_fps=120 audio_sample_rate=88200 audio_speed=follow\n");
  for (auto arg: {"--logic-fps=14", "--logic-fps=481", "--logic-fps=60.5", "--game-fps=59", "--game-fps=301",
                  "--game-fps=60.5", "--game-fps=100x", "--audio-rate=22050", "--audio-speed=bogus", "--high-refresh=2"})
    process(arg, 2, "");
  for (auto arg: {"--high-refresh=1", "--logic-fps=auto", "--game-fps=60", "--audio-rate=auto", "--audio-speed=original"})
    process(arg, 0, "");
  for (auto rate: presentation::audio_rates) check(config::valid("audio_sample_rate", rate));
  for (auto fps: {"15", "480"}) check(config::valid("logic_fps", fps));
  check(!config::valid("game_fps", "59") && !config::valid("game_fps", "301"));
  for (auto fps: {"60", "300"}) check(config::valid("game_fps", fps));
  process("--separate-text=0", 0, "");
  process("--get-graphics", 0, "sprite_filter=bicubic filter=sharp_bilinear subpixel=1 separate_text=0 cas=1 cas_sharpness=35 fxaa=0 fxaa_strength=100\r\n");
  process("--separate-text=bogus", 2, "");
  process("--separate_text=1", 0, "");
  process("--subpixel=0", 0, "");
  process("--get-graphics", 0, "sprite_filter=bicubic filter=sharp_bilinear subpixel=0 separate_text=1 cas=1 cas_sharpness=35 fxaa=0 fxaa_strength=100\r\n");
  process("--subpixel=bogus", 2, "");
  process("--subpixel=1", 0, "");
  process("--get-graphics", 0, "sprite_filter=bicubic filter=sharp_bilinear subpixel=1 separate_text=1 cas=1 cas_sharpness=35 fxaa=0 fxaa_strength=100\r\n");
  check(fs::exists(dir / "dnc_config.dat") && !fs::exists(dir / "config.dat"));
  process("--get-game-mode", 0, "game_mode=auto\n");
  process("--game-mode=ph3", 0, "");
  process("--get-game-mode", 0, "game_mode=ph3\n");
  process("--game-mode=ph3sx_130", 0, "");
  process("--get-game-mode", 0, "game_mode=ph3sx_130\n");
  process("--game-mode=ph3sx", 0, "");
  process("--get-game-mode", 0, "game_mode=ph3sx\n");
  process("--game-mode=zlabel", 0, "");
  process("--get-game-mode", 0, "game_mode=zlabel\n");
  process("--game-mode=woo", 0, "");
  process("--game-mode=bogus", 2, "");
  process("--get-game-mode", 0, "game_mode=woo\n");
  process("--game-mode=auto", 0, "");
  process("--get-game-mode", 0, "game_mode=auto\n");
  check(fs::exists(dir / "dnc_config.dat") && !fs::exists(dir / "config.dat"));
  process("--invalid-option", 2, "");
  process("--get-ui-theme", 0, "ui_theme=auto\n");
  process("--ui-theme=dark", 0, "");
  {
    auto        path = exe.string();
    std::array<char const*, 4> args{path.c_str(), "--allow-multiple", "--get-ui-theme", nullptr};
    std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> child(SDL_CreateProcess(args.data(), true), SDL_DestroyProcess);
    check(static_cast<bool>(child));
    int                                        code = -1;
    std::size_t                                size{};
    std::unique_ptr<void, decltype(&SDL_free)> bytes(SDL_ReadProcess(child.get(), &size, &code), SDL_free);
    check(code == 0 && size == std::string_view("ui_theme=dark\n").size());
    check(bytes && std::string_view(static_cast<char const*>(bytes.get()), size) == "ui_theme=dark\n");
  }
  {
    config::Configuration fresh{engine::io::utf8_path(dir.wstring())};
    auto const            original = fresh.graphics;
    auto const            window   = fresh.get_window_size();
    constexpr auto invalid = std::to_array<std::string_view>({"--mute=1", "--window-size=1280x960", "--gpu=bad"});
    check(desktop::cli(fresh, invalid) == 2);
    check(fresh.graphics == original && fresh.get_window_size() == window);
  }
  auto command = [&](std::string_view option, int expected, std::string_view output) {
    config::Configuration fresh(engine::io::utf8_path(dir.wstring()));
    std::string           out;
    auto                  code = desktop::cli(fresh, std::span{&option, 1}, &out);
    if (code != expected || out != output) std::println(stderr, "{} returned {} with output {:?}", option, code, out);
    check(code == expected && out == output);
  };
  command("--get-ui-theme", 0, "ui_theme=dark\n");
  command("--get-backend", 0, "backend=auto\n");
  command("--get-options", 0, std::format("ui_language={} script_codepage=auto\n", platform::default_ui_language()));
  command("--pause-on-blur=2", 2, "");
  command("--pause-on-blur=0", 0, "");
  check(config::Configuration(engine::io::utf8_path(dir.wstring())).graphics.at("pause_on_blur") == "0");
  command("--pause-on-blur=1", 0, "");
  command("--gpu_boost=1", 2, "");
  command("--get-ime", 0, "disable_ime=1\n");
  command("--get-mute", 0, "mute=0\n");
  command("--get-display", 0, "vsync=1 gpu=auto\n");
  command("--get-skip-key", 0, "skip_key=1\n");
  command("--skip-key=0", 0, "");
  command("--get-skip-key", 0, "skip_key=0\n");
  command("--skip_key=1", 0, "");
  command("--get-skip-key", 0, "skip_key=1\n");
  command("--skip-key=2", 2, "");
  command("--get-socd-last-input", 0, "socd_last_input=0\n");
  command("--socd-last-input=1", 0, "");
  command("--get-socd-last-input", 0, "socd_last_input=1\n");
  command("--socd-last-input=0", 0, "");
  command("--get-socd-last-input", 0, "socd_last_input=0\n");
  command("--socd_last_input=1", 0, "");
  command("--get-socd-last-input", 0, "socd_last_input=1\n");
  command("--socd-last-input=2", 2, "");
  command("--get-socd-last-input", 0, "socd_last_input=1\n");
  command("--socd_last_input=0", 0, "");
  command(
    "--get-hdr",
    0,
    "hdr_mode=off hdr_style=danmaku_glow hdr_black_nits=auto hdr_paper_white=auto hdr_peak_nits=auto hdr_boost=100 "
    "hdr_saturation=100 "
    "hdr_ui_nits=auto\n"
  );
  command("--window-size=2880x2160", 0, "");
  command("--get-window-size", 0, "window_size=2880x2160\n");
  command("--window-size=3841x2160", 2, "");
  command("--window-size=", 0, "");
  command("--get-window-size", 0, "window_size=\n");
  command("--hdr-paper-white=auto", 0, "");
  command("--hdr-peak-nits=auto", 0, "");
  command("--hdr-black-nits=0.12", 0, "");
  command("--hdr-black-nits=0.123", 2, "");
  command("--hdr-ui-nits=auto", 0, "");
  command("--hdr-peak-nits=10000", 0, "");
  command("--hdr-display-id=a012:Bb33:00000001", 0, "");
  command("--hdr-boost=auto", 2, "");
  command("--hdr-mode=on", 0, "");
  command("--hdr_style=cinema_soft", 0, "");
  command("--hdr-boost=201", 2, "");
  command("--sprite-filter=bicubic", 0, "");
  command("--sprite-filter=cubic", 2, "");
  command("--hdr-black-nits=2.01", 2, "");
  command("--hdr-peak-nits=10001", 2, "");
  command("--hdr-ui-nits=0", 2, "");
  command("--hdr-mode=bogus", 2, "");
  command("--hdr-style=bogus", 2, "");
  command(
    "--get-graphics", 0, "sprite_filter=bicubic filter=sharp_bilinear subpixel=1 separate_text=1 cas=1 cas_sharpness=35 fxaa=0 fxaa_strength=100\n"
  );
  command(
    "--get-hdr",
    0,
    "hdr_mode=on hdr_style=cinema_soft hdr_black_nits=0.12 hdr_paper_white=auto hdr_peak_nits=10000 hdr_boost=100 "
    "hdr_saturation=100 "
    "hdr_ui_nits=auto\n"
  );
  for (auto value: {"light", "auto", "dark"}) {
    check(config::valid("ui_theme", value));
    command(std::format("--ui-theme={}", value).c_str(), 0, "");
    command("--get-ui-theme", 0, std::format("ui_theme={}\n", value));
    check(config::Configuration(engine::io::utf8_path(dir.wstring())).graphics.at("ui_theme") == value);
  }
  command("--ui-theme=bogus", 2, "");
  command("--get-ui-theme", 0, "ui_theme=dark\n");
  check(!fs::exists(dir / "config.dat"));
  config::Configuration cfg(engine::io::utf8_path(dir.wstring()));
  auto                  draft = config_ui::ConfigModel::from_configuration(cfg);
  check(presentation::make_sprite_filter(draft.graphics) == graphics::sprite_filter::bicubic);
  auto const hdr = presentation::make_present_config(draft.graphics).hdr;
  check(hdr.black_nits == .12f && hdr.display_id == "a012:Bb33:00000001" && hdr.peak_nits == 10000);
  check(hdr.mode == graphics::hdr_mode::on && hdr.style == graphics::hdr_style::cinema_soft);
  auto reset = [&] {
    check(presentation::match_visual_preset(draft.graphics) == presentation::VisualPreset::hd_smooth);
    check(draft.graphics.at("hdr_mode") == "off");
    for (auto const& [key, value]: config::defaults())
      if (key.starts_with("hdr_") || key == "sprite_filter") check(draft.graphics.at(key) == value);
  };
  for (auto setting: presentation::light_settings) draft.graphics[setting.key] = std::to_string(setting.max);
  presentation::apply_visual_preset(draft.graphics, presentation::VisualPreset::classic);
  draft.reset_tab(config_ui::ConfigTab::graphics);
  reset();
  check(draft.graphics.at("ui_theme") == "dark");
  static_assert(config_text::game_modes.size() == presentation::game_modes.size());
  for (auto mode: presentation::game_modes) {
    draft.graphics["game_mode"] = mode;
    draft.reset_tab(config_ui::ConfigTab::option);
    check(draft.graphics.at("ui_theme") == "dark" && draft.graphics.at("game_mode") == mode);
    check(presentation::game_modes[std::to_underlying(presentation::parse_game_mode(mode))] == mode);
  }
  draft.reset_tab(config_ui::ConfigTab::device);
  check(draft.graphics.at("game_mode") == "auto");
  draft.graphics["ui_theme"]       = "light";
  draft.graphics["hdr_mode"]       = "auto";
  draft.graphics["hdr_saturation"] = "72";
  presentation::apply_visual_preset(draft.graphics, presentation::VisualPreset::balanced);
  draft.reset_all();
  reset();
  check(draft.graphics.at("ui_theme") == "auto");
  draft.apply_to(cfg);
  check(cfg.save_config_file(true));
  command("--get-ui-theme", 0, "ui_theme=auto\n");
  auto const           file = (dir / "dnc_config.dat").wstring();
  record::RecordBuffer legacy;
  check(legacy.read_from_file(engine::io::utf8_path(file)) && !legacy.is_exists("gpu_boost") && legacy.get_record_as_boolean("bLogFile"));
  for (int old: {1, 2, 3, 0}) {
    check(legacy.set_record_as_integer("fpsType", old));
    check(legacy.write_to_file(engine::io::utf8_path(file)) && cfg.load_config_file());
    check(cfg.get_fps_type() == old && cfg.save_config_file(true));
    check(legacy.read_from_file(engine::io::utf8_path(file)) && legacy.get_record_as_integer("fpsType") == old);
  }
  check(legacy.set_record_as_boolean("gpu_boost", true) && legacy.set_record_as_integer("padIndex", -2));
  check(legacy.write_to_file(engine::io::utf8_path(file)) && !cfg.load_config_file() && !cfg.save_editor());
  check(legacy.set_record_as_integer("padIndex", 0));
  check(legacy.set_record_as_boolean("bLogFile", false) && legacy.set_record_as_boolean("pause_on_blur", false));
  check(legacy.write_to_file(engine::io::utf8_path(file)) && cfg.load_config_file());
  check(!cfg.graphics.contains("gpu_boost") && !cfg.is_log_file() && cfg.graphics.at("pause_on_blur") == "0");
  auto aligned = [](auto const& keys, int pad) {
    return ranges::all_of(keys, [&](auto const& key) { return key.get_pad_index() == pad; });
  };
  check(!cfg.get_pad_index() && aligned(cfg.keys(), 0));
  check(cfg.save_config_file(true) && legacy.read_from_file(engine::io::utf8_path(file)) && !legacy.is_exists("gpu_boost"));
  check(legacy.get_record_as_integer("padIndex") == 0 && !legacy.get_record_as_boolean("bLogFile"));
  draft = config_ui::ConfigModel::from_configuration(cfg);
  draft.set_pad_index(2);
  check(aligned(draft.keys, 2));
  draft.keys[0].set_pad_index(1);
  draft.apply_to(cfg);
  check(aligned(cfg.keys(), 2) && cfg.save_editor() && cfg.load_config_file() && aligned(cfg.keys(), 2));
  check(!cfg.is_log_file() && cfg.graphics.at("pause_on_blur") == "0");
  draft.set_pad_index(-1);
  draft.reset_tab(config_ui::ConfigTab::option);
  check(draft.log_file && draft.graphics.at("pause_on_blur") == "1" && !draft.pad_index && aligned(draft.keys, 0));
  check(!fs::exists(dir / "dnc_config.log"));
  check(fs::remove(dir / "dnc_config.dat") && !fs::exists(dir / "config.dat"));
  check(fs::remove(exe) && fs::remove(dir));
}

void footer_geometry(engine::imgui::Host& host, desktop::View& view, float dpi) {
  using namespace engine;

  struct Viewport {
    int width, height, rows;
  };

  constexpr auto sizes = std::to_array<Viewport>({
    {920, 688, 1},
    {880, 640, 1},
    {700, 520, 2},
    {440, 520, 3}
  });
  for (auto theme: config_text::theme_values) {
    view.draft.graphics.at("ui_theme") = theme;
    view.style(config_ui::resolve_theme(config_ui::system_dark, false, theme), dpi);
    for (auto lang: config_text::languages) {
      view.draft.graphics.at("ui_language") = lang;
      for (auto [width, height, rows]: sizes) {
        auto w = static_cast<int>(static_cast<float>(width) * dpi);
        auto h = static_cast<int>(static_cast<float>(height) * dpi);
        host.begin({w, h, 1});
        check(view.draw() == desktop::Action::none);
        for (auto tab: {config_ui::ConfigTab::device, config_ui::ConfigTab::graphics}) {
          gui::EndFrame();
          host.begin({w, h, 1});
          view.tab = tab;
          check(view.draw() == desktop::Action::none);
          if (tab == config_ui::ConfigTab::graphics) {
            check(view.number_rects.size() == 12);
            for (std::size_t i = 0; i < view.number_rects.size(); ++i) {
              auto box = view.number_rects[i];
              check(
                box.min_x >= 0 && box.max_x <= static_cast<float>(w) && box.max_x > box.min_x && box.max_y > box.min_y
              );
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
          verify(a.min_x >= 0 && a.max_x <= static_cast<float>(w) && a.min_y >= 0 && a.max_y <= static_cast<float>(h));
          verify(a.min_x < a.max_x && a.min_y < a.max_y);
          if (i % 2) verify(a.min_y == bounds[i - 1].min_y);
          for (auto b: std::span(bounds).first(i)) {
            if (a.min_y == b.min_y) verify(a.min_x >= b.max_x + 4 * dpi || b.min_x >= a.max_x + 4 * dpi);
            else verify(a.min_y >= b.max_y || b.min_y >= a.max_y);
          }
        }
        auto const left = bounds[0], middle = bounds[2], right = bounds[4];
        verify(left.min_x == style.WindowPadding.x);
        verify(std::abs(bounds[5].max_x + style.WindowPadding.x - static_cast<float>(w)) <= 1);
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
  for (auto const& row:
       {hdr_title,
        hdr_mode_label,
        hdr_style,
        hdr_boost_label,
        hdr_saturation_label,
        hdr_calibration_label,
        hdr_calibrate_btn,
        hdr_reset_auto_btn,
        hdr_status_auto,
        hdr_status_custom,
        hdr_status_switched,
        hdr_status_sdr,
        wizard_title,
        wizard_sdr_notice,
        wizard_step1_guide,
        wizard_step2_guide,
        wizard_step3_guide,
        wizard_step3_left,
        wizard_step3_right,
        wizard_black_label,
        wizard_peak_label,
        wizard_paper_label,
        wizard_ui_label,
        wizard_ui_follow,
        wizard_use_display_peak,
        wizard_use_display_black,
        wizard_match_desktop,
        wizard_expand_range,
        wizard_hardware_info,
        wizard_prev,
        wizard_next,
        wizard_apply,
        unavailable_fallback,
        cpu_rendering,
        theme,
        title,
        automatic,
        game_section,
        game_mode_label,
        auto_detected_format,
        auto_skip_tip,
        high_refresh_tip,
        dynamic_delay_tip,
        socd_tip,
        audio_speed_tip,
        separate_text_tip,
        fxaa_tip,
        cas_tip,
        skip_key,
        socd_last_input,
        no_pad,
        gpu_label,
        high_refresh,
        logic_fps,
        game_speed,
        sample_rate,
        audio_speed,
        subpixel,
        separate_text,
        fxaa,
        display,
        general,
        pad,
        bind_hint,
        reset,
        reset_tab,
        reset_all,
        downloads,
        github,
        save_error,
        start_error,
        link_error,
        cache_error,
        update_section,
        check_updates,
        checking_updates,
        up_to_date,
        update_check_failed,
        complete,
        partial,
        empty_cache,
        cli_empty_cache,
        cli_cache_error})
    validate(row);
  for (auto rows: std::initializer_list<std::span<Text const>>{
         themes,
         tabs,
         engine::config_text::main,
         device,
         game_modes,
         engine::config_text::graphics,
         gpu,
         presets,
         hdr_modes,
         hdr_styles,
         wizard_steps,
         sampling,
         filters,
         columns,
         actions,
         options,
         speed_modes,
         pages,
         maintenance
       })
    for (auto const& row: rows) validate(row);
  check(tabs[0][1] == "基本");
  check(tabs[3][1] == "其他");
  check(CacheResult::cleared(2, 123, 0).status[1] == "清除 2 个缓存文件，释放 123 字节，失败 0 项。");
}
}  // namespace

auto main(int argc, char** argv) -> int {
  auto const arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const arguments_view{arguments};
  if (arguments_view.empty()) return 2;
  {
    std::array<std::string_view, 2> gui_args{"tool", "--allow-multiple"};
    auto gui = engine::platform::startup_arguments(gui_args);
    check(gui.allow_multiple && gui.options.empty());
    std::array<std::string_view, 3> cli_args{"tool", "--get-ui-theme", "--allow-multiple"};
    auto cli = engine::platform::startup_arguments(cli_args);
    check(cli.allow_multiple && cli.options.size() == 1 && cli.options.front() == cli_args[1]);
  }
  using namespace engine;
  using namespace engine::config_ui;
  auto const probe_start = chrono::steady_clock::now();
  auto const real        = config::choices(true);
  auto const elapsed     = chrono::duration<double, std::milli>(chrono::steady_clock::now() - probe_start);
  std::println("config::choices(true) {:.3f} ms", elapsed.count());
  using namespace graphics;
  auto const inspected = BackendList<D3d12Backend, D3d11Backend, VulkanBackend>::enumerate({}, true);
  check(real.size() == inspected.size() + 1 && real.front().name == "auto");
  auto verify = [&]<class Backend>(std::size_t i) {
    auto const& caps   = inspected[i];
    auto const& choice = real[i + 1];
    check(
      caps.name == Backend::backend_name && choice.name == caps.name
      && caps.available == choice.available
      && caps.high_performance == choice.high_performance
      && caps.integrated == choice.integrated
    );
    check(caps.high_performance == Backend::supports_gpu(gpu_preference::high_performance));
    check(caps.integrated == Backend::supports_gpu(gpu_preference::integrated));
    if constexpr (!std::same_as<Backend, VulkanBackend>) {
      auto const warp = Backend::inspect_capabilities({.prefer_warp = true}, true);
      check(warp.available && !warp.high_performance && !warp.integrated);
    }
  };
  verify.template operator()<D3d12Backend>(0);
  verify.template operator()<D3d11Backend>(1);
  verify.template operator()<VulkanBackend>(2);
  theme_options(arguments_view[0]);
  bool                 warp_capture = arguments_view.size() == 2 && arguments_view[1] == "--capture-warp";
  if (warp_capture) {
    std::error_code ec;
    fs::create_directories("build/ux", ec);
    check(!ec);
  }
  bool                 capture = arguments_view.size() == 2 && arguments_view[1] == "--capture";
  presentation::Output output;
  auto                 renderer = std::make_unique<graphics::Renderer<graphics::D3d11Backend>>();
  auto&                gpu      = *renderer;
  check(static_cast<bool>(gpu.initialize({.prefer_warp = !capture, .enable_debug_layer = true, .prewarm = false})));
  check(gpu.telemetry().is_warp != capture);
  output.install(std::move(renderer));
  imgui::Host   host;
  imgui::Stats  stats;
  desktop::View view{};
  view.backends = {
    {.name = "auto", .available = true, .high_performance = true, .integrated = true},
    {.name = "d3d12", .available = false},
    {.name = "d3d11", .available = true},
    {.name = "vulkan", .available = true}
  };
  for (float dpi: {1.f, 1.25f, 1.5f}) {
    int  w = static_cast<int>(920 * dpi), h = static_cast<int>(688 * dpi);
    auto target = gpu.create_render_target(static_cast<unsigned>(w), static_cast<unsigned>(h));
    check(static_cast<bool>(target));
    for (auto mode: {ThemeMode::light, ThemeMode::dark, ThemeMode::high_contrast}) {
      view.style(mode, dpi);
      for (auto lang: config_text::languages) {
        view.draft.graphics["ui_language"] = lang;
        for (auto tab: {ConfigTab::device, ConfigTab::graphics, ConfigTab::key, ConfigTab::option}) {
          view.tab = tab;
          bool pixels_needed = capture
                            || (warp_capture && dpi == 1 && lang == "zh-CN" && tab == ConfigTab::device)
                            || (dpi == 1 && lang == "en" && (tab == ConfigTab::device || tab == ConfigTab::graphics));
          for (int i = 0; i < 3; ++i) {
            host.begin({w, h, 1});
            if (tab == ConfigTab::option) {
              auto version = std::string_view{"0.1.3"};
              view.checking_update = i == 1;
              if (i == 2)
                view.update_status = std::vformat(config_text::up_to_date[view.language()], std::make_format_args(version));
            }
            if (i == 0 && tab == ConfigTab::device && lang == "en") translations();
            check(view.draw() == desktop::Action::none);
            if (tab == ConfigTab::option) {
              auto const& status_box = view.update_status_rect;
              auto const& button     = view.check_update_rect;
              if (i == 0) check(status_box.min_x == 0 && status_box.max_x == 0);
              else {
                check(status_box.min_x > button.max_x && status_box.max_y > status_box.min_y);
                check(std::abs((status_box.min_y + status_box.max_y - button.min_y - button.max_y) * .5f) <= 2.f * dpi);
                check(status_box.max_y - status_box.min_y <= button.max_y - button.min_y);
              }
              check(view.download_links[0].max_x < view.download_links[1].min_x
                    && view.download_links[0].min_y >= button.max_y);
              view.update_status.clear();
            }
            if (pixels_needed && i == 2)
              check(static_cast<bool>(host.submit(output, stats, *target)) && stats.draws && stats.passes == 1);
            else gui::EndFrame();
          }
          if (tab == ConfigTab::device) {
            auto const& socd = view.socd_last_input_rect;
            check(socd.min_x > 0 && socd.min_x < socd.max_x && socd.max_x <= static_cast<float>(w));
            check(socd.min_y > 0 && socd.min_y < socd.max_y && socd.max_y < view.footer_layout.controls[0].min_y);
            auto const& box = view.game_mode_rect;
            check(box.min_x > 0 && box.min_x < box.max_x && box.max_x <= static_cast<float>(w));
            check(box.min_y > 0 && box.min_y < box.max_y && box.max_y < view.footer_layout.controls[0].min_y);
            auto const& audio = view.audio_speed_rect;
            check(audio.min_x > 0 && audio.min_x < audio.max_x && audio.max_x <= static_cast<float>(w));
            check(audio.min_y > 0 && audio.min_y < audio.max_y && audio.max_y < view.footer_layout.controls[0].min_y);
          }
          if (!pixels_needed) continue;
          unsigned                  width{}, height{};
          std::vector<std::uint8_t> pixels;
          check(static_cast<bool>(gpu.readback_rgba(*target, width, height, pixels)));
          check(width == static_cast<unsigned>(w) && height == static_cast<unsigned>(h));
          auto sample = [&](int x, int y) {
            auto off = (static_cast<std::size_t>(y) * width + static_cast<unsigned>(x)) * 4;
            return (static_cast<unsigned>(pixels[off]) << 16)
                 | (static_cast<unsigned>(pixels[off + 1]) << 8)
                 | pixels[off + 2];
          };
          check(sample(5, 5) == view.palette.window_bg);
          check(
            sample(
              static_cast<int>(static_cast<float>(32 + std::to_underlying(tab) * 222) * dpi), static_cast<int>(30 * dpi)
            )
            == view.palette.accent
          );
          if (
            warp_capture && dpi == 1 && lang == "zh-CN" && tab == ConfigTab::device && mode != ThemeMode::high_contrast
          ) {
            check(gpu.telemetry().debug_layer_active);
            auto file = std::format("build/ux/config-{}.rgba", std::to_underlying(mode));
            check(io::atomic_write(io::native_path(file), std::as_bytes(std::span(pixels))).has_value());
          }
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
      if (capture) check(static_cast<bool>(host.submit(output, stats, *target)));
      else gui::EndFrame();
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
    view.custom_sizes = {
      {1120,  840},
      {1120,  840},
      {1160,  880},
      {1920, 1280},
      {1760, 1320}
    };
    view.draft.graphics["audio_sample_rate"] = "unexpected";
    check(
      draw() == none && view.window_enabled.size() > 10 && view.draft.graphics.at("audio_sample_rate") == "unexpected"
    );
    view.custom_sizes.clear();
    view.draft.graphics["audio_sample_rate"] = "auto";
    view.draft.graphics["window_size"].clear();
    auto toggle = [&](desktop::View::Rect box) {
      check(click((box.min_x + box.max_x) * (.5f / dpi), (box.min_y + box.max_y) * (.5f / dpi)) == none);
    };
    toggle(view.auto_skip_rect);
    check(view.draft.fps_type == 3);
    toggle(view.high_refresh_rect);
    check(view.draft.graphics.at("high_refresh") == "0");
    view.draft.graphics["game_fps"] = "120";
    check(draw() == none);
    toggle(view.game_fps_reset_rect);
    check(view.draft.graphics.at("game_fps") == "60");
    check(view.draft.graphics.at("socd_last_input") == "0");
    toggle(view.socd_last_input_rect);
    check(view.draft.graphics.at("socd_last_input") == "1");
    toggle(view.socd_last_input_rect);
    check(view.draft.graphics.at("socd_last_input") == "0");
    toggle(view.socd_last_input_rect);
    check(view.draft.graphics.at("socd_last_input") == "1");
    view.draft.reset_tab(ConfigTab::device);
    check(view.draft.graphics.at("socd_last_input") == "0");
    check(!view.draft.fps_type && view.draft.graphics.at("high_refresh") == "1"
          && view.draft.graphics.at("logic_fps") == "auto" && view.draft.graphics.at("audio_speed") == "original");
    toggle(view.mute_rect);
    check(view.draft.graphics.at("mute") == "1");
    check(click(793, 32) == none && view.tab == ConfigTab::option);
    check(draw() == none && draw() == none);
    auto center = [dpi](desktop::View::Rect const& rect) {
      return std::array{(rect.min_x + rect.max_x) * (.5f / dpi), (rect.min_y + rect.max_y) * (.5f / dpi)};
    };
    auto [ime_x, ime_y] = center(view.disable_ime_rect);
    auto [blur_x, blur_y] = center(view.pause_on_blur_rect);
    auto [skip_x, skip_y] = center(view.skip_key_rect);
    check(click(ime_x, ime_y) == none && view.draft.graphics.at("disable_ime") == "0");
    check(click(blur_x, blur_y) == none && view.draft.graphics.at("pause_on_blur") == "0");
    check(click(skip_x, skip_y) == none && view.draft.graphics.at("skip_key") == "0");
    SDL_Event scroll{};
    scroll.type = SDL_EVENT_MOUSE_WHEEL;
    scroll.wheel.y = -20;
    host.event(scroll);
    check(draw() == none);
    auto [auto_x, auto_y] = center(view.auto_update_rect);
    check(click(auto_x, auto_y) == none && view.draft.graphics.at("auto_update") == "0");
    auto [check_x, check_y] = center(view.check_update_rect);
    check(click(check_x, check_y) == check_update);
    auto [github_x, github_y] = center(view.download_links[0]);
    auto [site_x, site_y] = center(view.download_links[1]);
    check(click(github_x, github_y) == releases && click(site_x, site_y) == download);
    view.busy = true;
    check(click(720, 654) == none && click(842, 654) == none && click(70, 654) == none);
    engine::diag::PrecompileProgress progress{.done = 0, .total = 1, .current_file = "main.dnh"};
    check(view.set_cache_progress(progress) && !view.set_cache_progress(progress));
    progress.total = 2;
    check(view.set_cache_progress(progress));
    progress.done = 1;
    check(view.set_cache_progress(progress));
    progress.current_file = "script/main.dnh";
    check(view.set_cache_progress(progress) && !view.set_cache_progress(progress));
    scroll.wheel.y = 20;
    host.event(scroll);
    check(draw() == none);
    auto [cancel_x, cancel_y] = center(view.cancel_cache_rect);
    check(click(cancel_x, cancel_y) == cancel_cache);
    view.busy = false;
    view.cache_progress.reset();
    check(click(720, 654) == save && click(842, 654) == cancel && click(70, 654) == start);
    view.draft.set_pad_index(2);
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
      for (auto const& item: real)
        std::println(
          "{}: high_performance={} integrated={}",
          item.name,
          item.high_performance,
          item.integrated
        );
      check(draw() == none && draw() == none);
      auto [text_x, text_y] = center(view.separate_text_rect);
      check(click(text_x, text_y) == none && view.draft.graphics.at("separate_text") == "0");
      check(click(text_x, text_y) == none && view.draft.graphics.at("separate_text") == "1");
      auto [sub_x, sub_y] = center(view.subpixel_rect);
      check(click(sub_x, sub_y) == none && view.draft.graphics.at("subpixel") == "0");
      check(click(sub_x, sub_y) == none && view.draft.graphics.at("subpixel") == "1");
      auto& preference = view.draft.graphics.at("gpu");
      auto& backend    = view.draft.graphics.at("backend");
      backend          = "auto";
      auto menu =
        [&](std::string_view name, bool high, bool integrated, std::string_view saved, std::string_view preview) {
        view.backends.front() = {.name = "auto", .available = true, .high_performance = high, .integrated = integrated};
        preference            = saved;
        check(draw() == none && draw() == none && preference == saved);
        check(view.gpu_preview == preview);
        check(click(550, 175) == none && draw() == none && draw() == none && view.popup_open);
        check(preference == saved);
        if (capture) {
          unsigned                  width{}, height{};
          std::vector<std::uint8_t> pixels;
          check(static_cast<bool>(gpu.readback_rgba(*target, width, height, pixels)));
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
      view.backends.front() = {.name = "auto", .available = true, .high_performance = true, .integrated = true};
    }
    footer_geometry(host, view, dpi);
    check(static_cast<bool>(gpu.destroy_render_target(*target)));
  }
  view.tab = ConfigTab::graphics;
  view.draft.reset_all();
  view.draft.graphics["hdr_mode"]    = "on";
  view.draft.graphics["ui_language"] = "zh-CN";
  view.display                       = {.hdr_active = false};
  view.active_hdr                    = graphics::hdr_output::scrgb;
  auto& io                           = gui::GetIO();
  auto  render                       = [&](int w, int h, graphics::RenderTargetHandle target = {}) {
    host.begin({w, h, 1});
    check(view.draw(target.generation ? &output : nullptr) == desktop::Action::none && !view.preview_failed);
    if (target.generation)
      check(static_cast<bool>(host.submit(output, stats, target, view.ui_nits(), view.encoded)) && stats.passes == 1);
    else gui::EndFrame();
  };
  auto inspect = [&](int w, int h, graphics::RenderTargetHandle target, unsigned step) {
    if (!capture) return;
    unsigned           tw{}, th{};
    std::vector<float> pixels;
    check(gpu.readback_rgba16f(target, tw, th, pixels) && static_cast<int>(tw) == w && static_cast<int>(th) == h);
    check(
      io::atomic_write(std::format(L"build/config4/hdr-{}-{}x{}.raw", step, w, h), std::as_bytes(std::span(pixels)))
        .has_value()
    );
  };
  auto fp16 = [&](int w, int h) {
    auto target = gpu.create_render_target(
      {static_cast<unsigned>(w), static_cast<unsigned>(h), false, 1, graphics::pixel_format::rgba16_float}
    );
    check(static_cast<bool>(target));
    return *target;
  };
  view.style(ThemeMode::dark, 1);
  for (int i = 0; i < 3; ++i) render(1000, 940);
  check(view.hdr_preview == "开启（不可用，回退为 SDR）" && view.hdr_status == config_text::hdr_status_sdr[1]);
  view.display = {.hdr_active = true, .min_nits = .05f, .max_nits = 410, .sdr_white_nits = 240, .display_id = "beef"};
  if (capture) {
    auto monitor = graphics::query_display_hdr();
    if (monitor.hdr_active) view.display = monitor;
    std::println(
      "Capture GPU={} HDR={} peak={} desktop={} black={}",
      gpu.telemetry().adapter_name,
      view.display.hdr_active,
      view.display.max_nits,
      view.display.sdr_white_nits,
      view.display.min_nits
    );
  }
  view.active_hdr       = graphics::hdr_output::sdr;
  view.open_calibration = true;
  render(1000, 940);
  check(!view.calibrating && view.hdr_status == config_text::hdr_status_sdr[1]);
  view.active_hdr                 = graphics::hdr_output::scrgb;
  view.draft.graphics["hdr_mode"] = "auto";
  for (int i = 0; i < 3; ++i) render(1000, 940);
  if (capture) {
    auto target = fp16(1000, 940);
    render(1000, 940, target);
    inspect(1000, 940, target, 0);
    view.open_calibration = true;
    render(1000, 940);
    for (unsigned step = 0; step < 3; ++step) {
      view.calibration_step = step;
      render(1000, 940, target);
      inspect(1000, 940, target, step + 1);
    }
    io.AddKeyEvent(ImGuiKey_Escape, true);
    render(1000, 940);
    io.AddKeyEvent(ImGuiKey_Escape, false);
    render(1000, 940);
    check(static_cast<bool>(gpu.destroy_render_target(target)));
  }
  view.display  = {.hdr_active = true, .min_nits = .05f, .max_nits = 410, .sdr_white_nits = 240, .display_id = "beef"};
  auto& options = view.draft.graphics;
  options["hdr_display_id"]  = "fade";
  options["hdr_peak_nits"]   = "750";
  options["hdr_paper_white"] = "200";
  options["hdr_ui_nits"]     = "120";
  for (float dpi: {1.f, 1.25f, 1.5f})
    for (auto [width, height]: {
           std::pair{920, 688},
           std::pair{880, 640},
           std::pair{700, 520}
    }) {
      int w = static_cast<int>(static_cast<float>(width) * dpi), h = static_cast<int>(static_cast<float>(height) * dpi);
      graphics::RenderTargetHandle card{};
      auto                         draw  = [&] { render(w, h); };
      auto click = [&](desktop::View::Rect box) {
        io.AddMousePosEvent((box.min_x + box.max_x) / 2, (box.min_y + box.max_y) / 2);
        draw();
        io.AddMouseButtonEvent(0, true);
        draw();
        io.AddMouseButtonEvent(0, false);
        draw();
        draw();
      };
      auto key = [&](auto code) {
        io.AddKeyEvent(code, true);
        draw();
        io.AddKeyEvent(code, false);
        draw();
      };
      auto input = [&](unsigned index, std::string_view text) {
        click(view.calibration_rects.at(index));
        for (char ch: text) {
          io.AddInputCharacter(static_cast<unsigned>(ch));
          draw();
        }
        key(ImGuiKey_Enter);
      };
      for (auto mode: {ThemeMode::light, ThemeMode::dark, ThemeMode::high_contrast}) {
        view.style(mode, dpi);
        for (auto lang: config_text::languages) {
          bool interact   = dpi == 1 && lang == "en" && mode == ThemeMode::light && width == 920;
          bool screenshot = capture && dpi == 1 && lang == "zh-CN" && mode == ThemeMode::dark;
          if (interact || screenshot) card = fp16(w, h);
          options["ui_language"] = lang;
          draw();
          auto saved            = options;
          view.open_calibration = true;
          draw();
          draw();
          check(view.calibrating && options.at("hdr_peak_nits") == "auto" && options.at("hdr_display_id").empty());
          options["hdr_paper_white"] = "200";
          options["hdr_ui_nits"]     = "120";
          for (unsigned step = 0; step < 3; ++step) {
            if (step) click(view.calibration_rects.at(step + 1));
            // Input-only frames retain the same geometry. Submit each inspected step once.
            render(w, h, card);
            check(view.calibration_step == step && view.popup_open);
            auto const& items = view.calibration_rects;
            check(items.size() >= 14);
            for (std::size_t i = 0; i < items.size(); ++i) {
              auto a = items[i];
              if (
                a.min_x < 0
                || a.min_y < 0
                || a.max_x > static_cast<float>(w)
                || a.max_y > static_cast<float>(h)
                || a.max_x <= a.min_x
                || a.max_y <= a.min_y
              ) {
                std::println(
                  stderr,
                  "{} {} {} step={} box {} [{} {} {} {}]",
                  w,
                  h,
                  lang,
                  step,
                  i,
                  a.min_x,
                  a.min_y,
                  a.max_x,
                  a.max_y
                );
                check(false);
              }
              for (auto const& b: std::span(items).first(i)) {
                if (a.min_x >= b.max_x || b.min_x >= a.max_x || a.min_y >= b.max_y || b.min_y >= a.max_y) continue;
                std::println(
                  stderr,
                  "{} {} {} step={} box {} [{} {} {} {}] overlaps {} [{} {} {} {}]",
                  w,
                  h,
                  lang,
                  step,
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
            check(std::abs((items[5].max_x - items[5].min_x) / 2.4f - (items[5].max_y - items[5].min_y)) < 1.1f);
            if (screenshot) inspect(w, h, card, step + 1);
            if (!interact) continue;
            std::vector<float> preview;
            unsigned           pw{}, ph{};
            check(gpu.readback_rgba16f(view.preview_target, pw, ph, preview) && pw == 768 && ph == 320);
            auto nit = [&](unsigned x, unsigned y = 160) { return 80 * preview[4 * (pw * y + x)]; };
            if (step == 0) {
              check(nit(20) == 0 && std::abs(nit(330) - 12) < .02f && std::abs(nit(438) - .05f) < .001f);
              key(ImGuiKey_RightArrow);
              check(options.at("hdr_black_nits") == "0.06");
              io.AddMouseWheelEvent(0, -1);
              draw();
              draw();
              check(options.at("hdr_black_nits") == "0.05");
              input(8, "0.12");
              check(options.at("hdr_black_nits") == "0.12");
            } else if (step == 1) {
              check(
                std::abs(nit(20) - .5f) < .001f
                && nit(110) == 10000
                && nit(330) == 410
                && std::abs(nit(438) - 18) < .02f
              );
              input(8, "5010");
              check(options.at("hdr_peak_nits") == "5010" && view.expand_peak_range);
              input(8, "410");
              io.AddKeyEvent(ImGuiMod_Ctrl, true);
              draw();
              key(ImGuiKey_LeftArrow);
              io.AddKeyEvent(ImGuiMod_Ctrl, false);
              draw();
              check(options.at("hdr_peak_nits") == "409");
            } else {
              check(
                nit(20) == 240 && nit(384) == 0 && nit(720) == 200 && nit(522) == 120 && std::abs(nit(630) - 16) < .02f
              );
              input(10, "240");
              input(14, "999");
              check(options.at("hdr_paper_white") == "240" && options.at("hdr_ui_nits") == "500");
              view.display.hdr_active = false;
              draw();
              click(view.calibration_rects.back());
              check(view.calibrating);
              view.display.hdr_active = true;
              draw();
            }
          }
          click(*ranges::min_element(std::span(view.calibration_rects).last(4), {}, &desktop::View::Rect::min_x));
          check(!view.popup_open && options == saved);
          if (interact) {
            view.open_calibration = true;
            draw();
            draw();
            input(8, "0.08");
            click(view.calibration_rects.back());
            check(view.calibration_step == 1);
            click(view.calibration_rects.back());
            check(view.calibration_step == 2);
            click(view.calibration_rects.back());
            check(!view.popup_open && options.at("hdr_display_id") == "beef" && options.at("hdr_black_nits") == "0.08");
            options               = saved;
            view.open_calibration = true;
            draw();
            draw();
            key(ImGuiKey_Escape);
            check(!view.popup_open && options == saved);
          }
          if (card.generation) {
            check(static_cast<bool>(gpu.destroy_render_target(card)));
            card = {};
          }
        }
      }
    }
  check(
    gpu.destroy_render_target(view.scene)
    && gpu.destroy_render_target(view.preview_target)
    && gpu.destroy_texture(view.sprite)
  );
  std::println("243 HDR wizard layouts, device fallback, inputs, rollback and FP16 levels verified");
  if (warp_capture)
    std::println(
      "config WARP={} debug={} errors={}",
      gpu.telemetry().is_warp,
      gpu.telemetry().debug_layer_active,
      gpu.telemetry().debug_error_count
    );
  check(static_cast<bool>(gpu.wait_idle()) && !gpu.telemetry().debug_error_count);
  std::println("108 footer layouts, including 27 extreme narrow viewports");
  std::println("108 UI layouts, three palettes, three DPI levels, three languages, four tabs. Debug errors 0");
}
