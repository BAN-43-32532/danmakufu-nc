module dnc.engine.script.stg_stage_bindings;
import std;

namespace engine::script {
static_assert(stg_stage_constants.size() == 82);
static_assert(stg_stagesystem_constants.size() == 1);
static_assert(stg_stageitem_constants.size() == 3);
static_assert(stg_stageshot_constants.size() == 3);
static_assert(stg_stageplayer_constants.size() == 4);
}  // namespace engine::script

namespace engine::script {
auto target_distance(TargetPosition point, TargetPosition origin) noexcept -> std::int64_t {
  auto square = [](std::int64_t delta) noexcept {
    auto value = static_cast<std::uint64_t>(delta < 0 ? -delta : delta);
    return value * value;
  };
  auto           x     = square(static_cast<std::int64_t>(point.x) - origin.x);
  auto           y     = square(static_cast<std::int64_t>(point.y) - origin.y);
  constexpr auto limit = std::numeric_limits<std::int64_t>::max();
  if (x > limit || y > static_cast<std::uint64_t>(limit) - x) return limit;
  return static_cast<std::int64_t>(x + y);
}
}  // namespace engine::script
