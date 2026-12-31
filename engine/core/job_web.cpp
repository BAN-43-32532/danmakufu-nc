module dnc.engine.core.job;
import std;

namespace ranges = std::ranges;

namespace engine::jobs::detail {
[[nodiscard]] auto topology() -> Topology {
  Topology result;
  result.logical     = ranges::max(1u, std::thread::hardware_concurrency());
  result.performance = result.logical;
  result.classes     = 1;
  return result;
}

[[nodiscard]] auto apply([[maybe_unused]] Topology const& cpu) noexcept -> ThreadPolicy { return {false, false}; }

auto name_worker(bool) noexcept -> void {}
}  // namespace engine::jobs::detail
