module dnc.engine.script.client;
import std;
import dnc.vendor.sdl;
import dnc.engine.asset.unicode;
import dnc.engine.core.directory;

namespace engine::runtime {
auto client_thread_id() noexcept -> std::uint64_t { return std::hash<std::thread::id>{}(std::this_thread::get_id()); }

auto local_datetime() -> std::wstring {
  SDL_Time     now{};
  SDL_DateTime date{};
  if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &date, true)) return {};
  return std::format(
    L"{:04}{:02}{:02}{:02}{:02}{:02}", date.year, date.month, date.day, date.hour, date.minute, date.second
  );
}

auto script_listing(std::wstring const& dir, bool directories) -> std::vector<std::wstring> {
  std::vector<std::wstring> result;
  auto const                entries = io::list_directory(io::utf8_path(dir));
  if (!entries) return result;
  for (auto const& entry: *entries) {
    if (entry.is_directory != directories || entry.is_reparse_point) continue;
    auto const name = text::from_utf8(entry.name);
    if (name) result.push_back(dir + *name + (directories ? L"\\" : L""));
  }
  return result;
}

auto disk_name_native(std::wstring path) -> std::wstring { return path; }
}  // namespace engine::runtime
