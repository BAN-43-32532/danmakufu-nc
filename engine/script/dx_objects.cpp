module dnc.engine.script.dx_objects;
import std;

namespace engine::script {
auto DxObjectState::priority_index(std::size_t count) const noexcept -> int {
  if (count <= 1) return 0;
  auto value = priRender_ * static_cast<double>(count - 1) + .5;
  return std::isfinite(value) && value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max()
         ? static_cast<int>(value)
         : 0;
}

void SoundReservations::reserve(runtime::Player const& player, runtime::SoundPlayerState::PlayStyle const& style) {
  if (player) mapReservedSound_.insert_or_assign(player->GetPath(), Pending{player, style});
}

void SoundReservations::cancel(runtime::Player const& player) {
  if (!player) return;
  if (auto it = mapReservedSound_.find(player->GetPath()); it != mapReservedSound_.end() && it->second.player == player)
    mapReservedSound_.erase(it);
}

auto SoundReservations::flush_sounds() -> bool {
  decltype(mapReservedSound_) pending;
  pending.swap(mapReservedSound_);
  bool ok = true;
  for (auto& item: pending | std::views::values)
    if (!item.player->Play(item.style)) ok = false;
  return ok;
}
}  // namespace engine::script
