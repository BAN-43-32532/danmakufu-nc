module dnc.engine.core.log;
import std;
import dnc.engine.asset.unicode;
import dnc.engine.core.type;
import dnc.vendor.sdl;

namespace engine::log {
namespace chrono = std::chrono;

auto to_local_time(chrono::sys_seconds time, std::tm& out) noexcept -> bool {
  SDL_DateTime local{};
  auto const   ticks = chrono::duration_cast<chrono::nanoseconds>(time.time_since_epoch());
  if (!SDL_TimeToDateTime(ticks.count(), &local, true)) return false;
  out.tm_year = local.year - 1900;
  out.tm_mon  = local.month - 1;
  out.tm_mday = local.day;
  out.tm_hour = local.hour;
  out.tm_min  = local.minute;
  out.tm_sec  = local.second;
  return true;
}

auto FileLog::open(std::string_view path, std::uint64_t limit) -> status { return open(io::Path(path), limit); }
}  // namespace engine::log
