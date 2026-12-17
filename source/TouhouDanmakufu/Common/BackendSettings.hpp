#pragma once
#include "../../GcLib/directx/GraphicsSession.hpp"

namespace backend_settings {
inline auto known_gpu(std::string_view value) -> bool {
  return value == "auto" || value == "high_performance" || value == "integrated";
}

inline auto enabled(std::string_view value) -> bool { return value == "1" || value == "true"; }

struct Choice {
  std::wstring name;
  bool         available;
};

[[nodiscard]] inline auto choices() -> std::vector<Choice> {
  std::vector<Choice> list{{L"auto", true}};
  for (auto const& item: directx::graphics_backends::enumerate({}))
    list.push_back({std::wstring(item.name.begin(), item.name.end()), item.available});
  return list;
}

using Options = std::map<std::string, std::string>;

inline auto defaults() -> Options {
  return {{"backend","auto"}, {"gpu","auto"}, {"filter","sharp_bilinear"},
          {"mute","0"}, {"vsync","0"}, {"cas","0"}, {"fxaa","0"}, {"gpu_boost","1"}};
}

inline auto is_flag(std::string_view key) -> bool {
  return key == "mute" || key == "vsync" || key == "cas" || key == "fxaa" || key == "gpu_boost";
}

inline auto valid(std::string_view key, std::string_view value) -> bool {
  if (key == "backend") return !value.empty() && directx::graphics_backends::window_flags(value).has_value();
  if (key == "gpu") return known_gpu(value);
  if (key == "filter")
    return value == "sharp_bilinear" || value == "integer_nearest" || value == "compat_bilinear" || value == "bicubic_lanczos";
  return is_flag(key) && (value == "0" || value == "1");
}
}  // namespace backend_settings
