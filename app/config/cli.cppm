export module dnc.config.cli;
import std;
import dnc.engine.core.type;
import dnc.engine.script.dialect;
import dnc.config.cache;
import dnc.engine.platform.process;
import dnc.engine.core.config;
import dnc.engine.platform.config_text;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace desktop {
namespace ui = engine::config_text;
using engine::config::Configuration;

export auto cli(Configuration& config, std::span<std::string_view const> tokens, std::string* captured_output = nullptr)
  -> int {
  auto emit = [&](std::string_view text, bool bytes = false) {
    if (!captured_output)
      return bytes ? engine::platform::process::emit_bytes(text) : engine::platform::process::emit_line(text);
    captured_output->append(text);
    return true;
  };
  auto& options = config.graphics;
  if (tokens.size() == 1) {
    auto const& token = tokens.front();
    if (token == "--precompile-cache" || token == "--clear-cache") {
      CacheJob        job;
      ui::CacheResult result{};
      if (!job.start(token == "--precompile-cache", options, ui::Report::cli)) return 1;
      while (!job.poll(result)) std::this_thread::sleep_for(chrono::milliseconds(10));
      auto const& detail = result.status[static_cast<std::size_t>(ui::index(ui::languages, options.at("ui_language")))];
      auto        message = std::string(result.success ? "cache ok=1\n" : "cache ok=0\n") + detail + "\n";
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
      constexpr std::array names{"ph3", "woo", "ph3sx_130", "ph3sx", "zlabel"};
      static_assert(names.size() == std::to_underlying(engine::script::DetectedEngine::zlabel) + 1);
      return emit(std::format("{}\n", names[std::to_underlying(config.detected_engine())]), true) ? 0 : 1;
    }
    if (token == "--get-game-mode") return print({"game_mode"});
    if (token == "--get-timing")
      return print({"high_refresh", "logic_fps", "game_fps", "audio_sample_rate", "audio_speed"});
    if (token == "--get-skip-key") return print({"skip_key"});
    if (token == "--get-motion") return print({"dynamic_frame_delay", "high_refresh_mode"});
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
      return print(
        {"sprite_filter", "filter", "subpixel", "separate_text", "cas", "cas_sharpness", "fxaa", "fxaa_strength"}
      );
    if (token == "--get-backend") return print({"backend"});
  }
  auto draft        = options;
  int  window_index = config.get_window_size();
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
    ranges::replace(key, '-', '_');
    if (key == "audio_rate") key = "audio_sample_rate";
    if (!draft.contains(key) || !engine::config::valid(key, setting)) return 2;
    if (key == "backend" && !ranges::any_of(engine::config::choices(), [&](auto const& choice) {
      return choice.available && choice.name == setting;
    }))
      return 2;
    if (key == "window_size" && !setting.empty()) {
      engine::presentation::choose_window(
        {config.get_screen_width(), config.get_screen_height()},
        *engine::presentation::parse_window_size(setting),
        window_index,
        setting
      );
      window_changed = true;
    }
    draft.at(key) = std::move(setting);
  }
  options.swap(draft);
  if (window_changed) config.set_window_size(window_index);
  return (window_changed ? config.save_editor() : config.save_config_file(true)) ? 0 : 1;
}
}  // namespace desktop
