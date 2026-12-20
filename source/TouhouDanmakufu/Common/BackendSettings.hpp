#pragma once
#include "../../GcLib/directx/GraphicsSession.hpp"
import dnc.engine.unicode;

namespace backend_settings {
using Options = engine::presentation::Options;

inline auto known_gpu(std::string_view value) -> bool { return engine::presentation::known_gpu(value); }
inline auto enabled(std::string_view value) -> bool { return engine::text::parse_bool_flag(value).value_or(false); }
inline auto defaults() -> Options { return engine::presentation::default_options(); }
inline auto is_flag(std::string_view key) -> bool { return engine::presentation::is_flag(key); }

struct Choice {
  std::wstring name;
  bool         available;
};

[[nodiscard]] inline auto choices() -> std::vector<Choice> {
  using namespace std::string_literals;
  std::vector<Choice> list{{L"auto"s, true}};
  for (auto const& item: directx::graphics_backends::enumerate({}))
    list.push_back({std::wstring(item.name.begin(), item.name.end()), item.available});
  return list;
}

inline auto valid(std::string_view key, std::string_view value) -> bool {
  if (key == "backend") return !value.empty() && directx::graphics_backends::window_flags(value).has_value();
  return engine::presentation::valid_option(key, value);
}
}  // namespace backend_settings
