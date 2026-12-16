#pragma once
#include <ranges>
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

[[nodiscard]] inline auto path() -> std::wstring { return gstd::PathProperty::GetModuleDirectory() + L"dnh_woo2.ini"; }

// Only a key before the first section is a legacy backend setting. Keep the other
// executor options independent of section order, as in the original flat reader.
[[nodiscard]] inline auto load() -> std::map<std::string, std::string> {
  std::map<std::string, std::string> options;
  gstd::File file(path());
  if (file.Open()) {
    auto const size = file.GetSize();
    std::string text(size > 0 ? size : 0, '\0');
    file.Read(text.data(), static_cast<DWORD>(text.size()));
    file.Close();
    std::string_view tail(text);
    if (tail.starts_with("\xef\xbb\xbf")) tail.remove_prefix(3);
    bool flat = true;
    for (auto line: tail | std::views::split('\n')) {
      std::string_view entry(line);
      auto const first = entry.find_first_not_of(" \t\r");
      if (first == entry.npos) continue;
      entry.remove_prefix(first);
      if (entry.starts_with('[')) flat = false;
      auto const split = entry.find('=');
      if (split == entry.npos || entry.starts_with(';') || entry.starts_with('#')) continue;
      auto key = entry.substr(0, split);
      key = key.substr(0, key.find_last_not_of(" \t") + 1);
      if (!flat && (key == "backend" || key == "gpu" || key == "vsync")) continue;
      auto value = entry.substr(split + 1);
      value = value.substr(0, value.find_last_not_of(" \t\r") + 1);
      if (!value.empty()) value.remove_prefix(value.find_first_not_of(" \t"));
      options[std::string(key)] = value;
    }
  }
  std::wstring section(256, L'\0');
  auto const size = GetPrivateProfileStringW(
    L"graphics", L"backend", L"", section.data(), static_cast<DWORD>(section.size()), path().c_str()
  );
  auto& name = options["backend"];
  if (size) name.assign(section.begin(), section.begin() + size);
  if (name.empty()) name = "auto";
  for (auto key : {L"gpu", L"vsync"}) {
    auto const n = GetPrivateProfileStringW(L"graphics", key, L"", section.data(), static_cast<DWORD>(section.size()), path().c_str());
    if (n) options[key[0] == L'g' ? "gpu" : "vsync"].assign(section.begin(), section.begin() + n);
  }
  if (!known_gpu(options["gpu"])) options["gpu"] = "auto";
  options["vsync"] = enabled(options["vsync"]) ? "1" : "0";
  return options;
}

[[nodiscard]] inline auto backend() -> std::wstring {
  auto const name = load().at("backend");
  return {name.begin(), name.end()};
}

[[nodiscard]] inline auto save_option(wchar_t const* key, std::wstring const& value) -> bool {
  return WritePrivateProfileStringW(L"graphics", key, value.c_str(), path().c_str()) != FALSE;
}

[[nodiscard]] inline auto save(std::wstring const& name) -> bool {
  return WritePrivateProfileStringW(L"graphics", L"backend", name.c_str(), path().c_str()) != FALSE;
}
}  // namespace backend_settings