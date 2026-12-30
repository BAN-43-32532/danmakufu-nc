module dnc.engine.core.type;
import std;
import dnc.engine.core.callback;

namespace engine::io {
namespace chrono = std::chrono;
auto discard(Path const& path) noexcept -> void;

auto
atomic_write(Path const& path, Bytes data, bool durable, Bytes prefix, engine::FunctionRef<bool(Path const&)> verify)
  -> Status {
  // Exclusive creation prevents concurrent processes sharing a staging file.
  auto temp = path;
  temp     += native_path(
    std::format(
      ".{}.{}.tmp",
      chrono::steady_clock::now().time_since_epoch().count(),
      std::hash<std::thread::id>{}(std::this_thread::get_id())
    )
  );
  auto file = File::create(temp);
  if (!file) return std::unexpected(file.error());
  auto result = file->write(0, prefix);
  if (result) result = file->write(prefix.size(), data);
  if (result && durable) result = file->flush();
  auto const closed = file->close();
  if (result && !closed) result = closed;
  if (result && !verify(temp)) result = std::unexpected(Error::read);
  if (result) {
    result = replace(temp, path, durable);
    if (result || result.error() == Error::flush) return result;
  }
  discard(temp);
  return result;
}
}  // namespace engine::io
