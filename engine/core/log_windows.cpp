module;
#include <version>
#include <windows.h>
module dnc.engine.core.log;
import std;
import dnc.engine.asset.unicode;
import dnc.engine.core.type;

namespace engine::log {
namespace chrono = std::chrono;

[[nodiscard]] auto to_local_time(chrono::sys_seconds time, std::tm& out) noexcept -> bool {
  auto const             date = chrono::floor<chrono::days>(time);
  chrono::year_month_day day{date};
  chrono::hh_mm_ss       clock{time - date};
  SYSTEMTIME             utc{
    static_cast<WORD>(static_cast<int>(day.year())),
    static_cast<WORD>(static_cast<unsigned>(day.month())),
    0,
    static_cast<WORD>(static_cast<unsigned>(day.day())),
    static_cast<WORD>(clock.hours().count()),
    static_cast<WORD>(clock.minutes().count()),
    static_cast<WORD>(clock.seconds().count()),
    0
  };
  SYSTEMTIME local{};
  if (!SystemTimeToTzSpecificLocalTimeEx(nullptr, &utc, &local)) return false;
  out.tm_year = local.wYear - 1900;
  out.tm_mon  = local.wMonth - 1;
  out.tm_mday = local.wDay;
  out.tm_hour = local.wHour;
  out.tm_min  = local.wMinute;
  out.tm_sec  = local.wSecond;
  return true;
}

auto FileLog::open(std::string_view path, std::uint64_t limit) -> status {
  auto wide = text::from_utf8(path);
  if (!wide) return std::unexpected(error::invalid_argument);
  return open(io::Path(*wide), limit);
}
}  // namespace engine::log
