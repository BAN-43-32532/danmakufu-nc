import std;
import dnc.engine.core.types;
import dnc.engine.assets.unicode;
#include "CacheAction.hpp"
#include "console.hpp"
#include "platform.hpp"

namespace desktop {
using engine::config::Configuration;

int cli(Configuration& config, std::span<std::wstring const> tokens) {
  auto& options = config.graphics;
  if (tokens.size() == 1) {
    auto const& token = tokens.front();
    if (token == L"--precompile-cache" || token == L"--clear-cache") {
      CacheJob        job;
      ui::CacheResult result{};
      if (!job.start(
            token == L"--precompile-cache", ui::index(ui::encodings, options.at("script_codepage")), ui::Report::cli
          ))
        return 1;
      while (!job.poll(result)) std::this_thread::sleep_for(std::chrono::milliseconds(10));
      auto const& detail = result.status[static_cast<std::size_t>(ui::index(ui::languages, options.at("ui_language")))];
      return emit_line(std::string(result.success ? "cache ok=1\n" : "cache ok=0\n") + detail + "\n") && result.success
             ? 0
             : 1;
    }
    if (token == L"--list-backends") {
      for (auto const& choice: engine::config::choices()) {
        auto name = engine::text::to_utf8(choice.name);
        if (!name || !emit_line(*name + (choice.available ? "=1\n" : "=0\n"))) return 1;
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
      auto const emit = token == L"--get-options" || token == L"--get-ime" ? emit_bytes : emit_line;
      return emit(line + "\n") ? 0 : 1;
    };
    if (token == L"--get-options") return print({"ui_language", "script_codepage"});
    if (token == L"--get-ime") return print({"disable_ime"});
    if (token == L"--get-mute") return print({"mute"});
    if (token == L"--get-display") return print({"vsync", "gpu"});
    if (token == L"--get-graphics")
      return print({"sprite_filter", "filter", "cas", "cas_sharpness", "fxaa", "fxaa_strength", "gpu_boost"});
    if (token == L"--get-backend") return print({"backend"});
  }
  for (std::wstring_view arg: tokens) {
    auto pos = arg.find(L'=');
    if (
      !arg.starts_with(L"--")
      || pos == arg.npos
      || pos < 3
      || arg.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.=") != arg.npos
    )
      return 2;
    std::string key(std::from_range, arg.substr(2, pos - 2)), setting(std::from_range, arg.substr(pos + 1));
    if (key == "disable-ime") key = "disable_ime";
    if (!options.contains(key) || !engine::config::valid(key, setting)) return 2;
    if (key == "backend" && !std::ranges::any_of(engine::config::choices(), [&](auto const& choice) {
      return choice.available && choice.name == arg.substr(pos + 1);
    }))
      return 2;
    options.at(key) = setting;
  }
  return config.save_config_file(true) ? 0 : 1;
}
}  // namespace desktop
