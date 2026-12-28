export module dnc.config.cli;
import std;
import dnc.engine.core.type;
import dnc.engine.script.dialect;
import dnc.config.cache;
import dnc.engine.platform.process;
import dnc.engine.core.config;
import dnc.engine.platform.config_text;

namespace desktop {
namespace ui = engine::config_text;
using engine::config::Configuration;

export auto cli(Configuration& config, std::span<std::string_view const> tokens, std::string* captured_output = nullptr)
  -> int {
  auto emit = [&](std::string_view text, bool bytes = false) {
    if (!captured_output) return bytes ? engine::platform::process::emit_bytes(text) : engine::platform::process::emit_line(text);
    captured_output->append(text);
    return true;
  };
  auto& options = config.graphics;
  if (tokens.size() == 1) {
    auto const& token = tokens.front();
    if (token == "--precompile-cache" || token == "--clear-cache") {
      CacheJob        job;
      ui::CacheResult result{};
      if (!job.start(
            token == "--precompile-cache", ui::index(ui::encodings, options.at("script_codepage")), ui::Report::cli
          ))
        return 1;
      while (!job.poll(result)) std::this_thread::sleep_for(std::chrono::milliseconds(10));
      auto const& detail = result.status[static_cast<std::size_t>(ui::index(ui::languages, options.at("ui_language")))];
      auto message = std::string(result.success ? "cache ok=1\n" : "cache ok=0\n") + detail + "\n";
      return emit(message) && result.success ? 0 : 1;
    }
    if (token == "--list-backends") {
      for (auto const& choice: engine::config::choices()) {
        if (!emit(choice.name + (choice.available ? "=1\n" : "=0\n"))) return 1;
      }
      return 0;
    }
    auto print = [&](std::initializer_list<char const*> fields) {
      std::string line;
      for (auto field: fields) {
        if (!line.empty()) line += ' ';
        line += field;
        line += '=';
        line += options.at(field);
      }
      bool const bytes = token == "--get-window-size"
                      || token == "--get-hdr"
                      || token == "--get-options"
                      || token == "--get-game-mode"
                      || token == "--get-timing"
                      || token == "--get-skip-key"
                      || token == "--get-socd-last-input"
                      || token == "--get-ime"
                      || token == "--get-ui-theme";
      return emit(line + "\n", bytes) ? 0 : 1;
    };
    if (token == "--get-options") return print({"ui_language", "script_codepage"});
    if (token == "--get-ui-theme") return print({"ui_theme"});
    if (token == "--get-detected-engine") {
      constexpr std::array names{"classic", "ph3sx", "zlabel"};
      return emit(std::format("{}\n", names[std::to_underlying(config.detected_engine())]), true) ? 0 : 1;
    }
    if (token == "--get-game-mode") return print({"game_mode"});
    if (token == "--get-timing") return print({"high_refresh", "logic_fps", "game_speed", "audio_sample_rate", "audio_speed"});
    if (token == "--get-skip-key") return print({"skip_key"});
    if (token == "--get-socd-last-input") return print({"socd_last_input"});
    if (token == "--get-ime") return print({"disable_ime"});
    if (token == "--get-mute") return print({"mute"});
    if (token == "--get-window-size") return print({"window_size"});
    if (token == "--get-display") return print({"vsync", "gpu"});
    if (token == "--get-hdr")
      return print(
        {"hdr_mode",
         "hdr_style",
         "hdr_black_nits",
         "hdr_paper_white",
         "hdr_peak_nits",
         "hdr_boost",
         "hdr_saturation",
         "hdr_ui_nits"}
      );
    if (token == "--get-graphics")
      return print({"sprite_filter", "filter", "subpixel", "separate_text", "cas", "cas_sharpness", "fxaa", "fxaa_strength"});
    if (token == "--get-backend") return print({"backend"});
  }
  bool window_changed{};
  for (std::string_view arg: tokens) {
    auto pos = arg.find('=');
    if (
      !arg.starts_with("--")
      || pos == arg.npos
      || pos < 3
      || arg.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.=:") != arg.npos
    )
      return 2;
    std::string key(std::from_range, arg.substr(2, pos - 2)), setting(std::from_range, arg.substr(pos + 1));
    if (key.starts_with("hdr-") || key == "sprite-filter") std::ranges::replace(key, '-', '_');
    if (key == "game-mode") key = "game_mode";
    if (key == "legacy-multiline-string-line-offset") key = "legacy_multiline_string_line_offset";
    if (key == "high-refresh") key = "high_refresh";
    if (key == "game-speed") key = "game_speed";
    if (key == "logic-fps") key = "logic_fps";
    if (key == "audio-rate") key = "audio_sample_rate";
    if (key == "audio-speed") key = "audio_speed";
    if (key == "separate-text") key = "separate_text";
    if (key == "skip-key") key = "skip_key";
    if (key == "socd-last-input") key = "socd_last_input";
    if (key == "window-size") key = "window_size";
    if (key == "ui-theme") key = "ui_theme";
    if (key == "pause-on-blur") key = "pause_on_blur";
    if (key == "disable-ime") key = "disable_ime";
    if (!options.contains(key) || !engine::config::valid(key, setting)) return 2;
    if (key == "backend" && !std::ranges::any_of(engine::config::choices(), [&](auto const& choice) {
      return choice.available && choice.name == setting;
    }))
      return 2;
    if (key == "window_size" && !setting.empty()) {
      int index{};
      engine::presentation::choose_window(
        {config.get_screen_width(), config.get_screen_height()},
        *engine::presentation::parse_window_size(setting),
        index,
        setting
      );
      config.set_window_size(index);
      window_changed = true;
    }
    options.at(key) = setting;
  }
  return (window_changed ? config.save_editor() : config.save_config_file(true)) ? 0 : 1;
}
}  // namespace desktop
