module dnc.engine.script.stg_control_bindings;
import std;
import dnc.engine.script.dx_bindings;

namespace engine::script {
auto bounded_increment(CounterUpdate update) noexcept -> std::int64_t {
  auto [current, amount] = update;
  using Range            = std::numeric_limits<std::int64_t>;
  auto delta             = number<std::int64_t>(amount);
  if (current > 0) return std::min(delta, Range::max() - current);
  if (current < 0) return std::max(delta, Range::min() - current);
  return delta;
}

static_assert(stg_control_constants.size() == 16);
static_assert(stg_control_constants_tail.size() == 37);
}  // namespace engine::script
