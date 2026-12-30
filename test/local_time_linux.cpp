import std;
import dnc.engine.core.log;

auto main() -> int {
  namespace chrono = std::chrono;
  // Shanghai observed UTC+08:00 at the Unix epoch. Include a local date rollover.
  auto const epoch = chrono::system_clock::time_point{};
  if (engine::log::local_timestamp(epoch) != "08:00:00.000") return 1;
  auto const midnight = epoch + chrono::hours{16} + chrono::milliseconds{123};
  return engine::log::local_timestamp(midnight) == "00:00:00.123" ? 0 : 1;
}
