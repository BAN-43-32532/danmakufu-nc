module dnc.engine.platform;
import std;
import dnc.engine.platform.target;

namespace engine::platform {
auto instance_key(std::string_view app, std::string_view directory) -> std::string {
  std::string path{directory};
  std::ranges::replace(path, '\\', '/');
  auto normalized =
    std::filesystem::path(std::u8string_view{reinterpret_cast<char8_t const*>(path.data()), path.size()})
      .lexically_normal()
      .generic_u8string();
  while (normalized.size() > 1 && normalized.back() == '/') normalized.pop_back();
  std::uint64_t hash{14695981039346656037ULL};
  for (auto ch: normalized) {
    if constexpr (target::windows) {
      if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    }
    hash = (hash ^ ch) * 1099511628211ULL;
  }
  return std::format("{}.{:016x}", app, hash);
}
}  // namespace engine::platform
