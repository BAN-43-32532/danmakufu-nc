#pragma once
#include <filesystem>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

namespace archive {
using Path = std::filesystem::path;

struct Entry {
  Path         path;
  std::wstring directory;
  std::wstring name;
};

using Selection = std::vector<Entry>;

[[nodiscard]] auto add(Selection& files, Path const& path) -> bool;
[[nodiscard]] auto add_many(Selection& files, std::span<Path const> paths) -> bool;
[[nodiscard]] auto write(Path const& output, std::span<Entry const> entries, std::stop_token stop) -> bool;
}  // namespace archive
