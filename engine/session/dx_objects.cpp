module dnc.engine.session.entities;
import std;

namespace engine::script {
auto DxObjectState::priority_index(std::size_t count) const noexcept -> int {
  if (count <= 1) return 0;
  auto value = pri_render_ * static_cast<double>(count - 1) + .5;
  return std::isfinite(value) && value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max()
         ? static_cast<int>(value)
         : 0;
}

void SoundReservations::reserve(runtime::Player const& player, runtime::SoundPlayerState::PlayStyle const& style) {
  if (player) map_reserved_sound_.insert_or_assign(player->get_path(), Pending{player, style});
}

void SoundReservations::cancel(runtime::Player const& player) {
  if (!player) return;
  if (
    auto it = map_reserved_sound_.find(player->get_path());
    it != map_reserved_sound_.end() && it->second.player == player
  )
    map_reserved_sound_.erase(it);
}

auto SoundReservations::flush_sounds() -> bool {
  decltype(map_reserved_sound_) pending;
  pending.swap(map_reserved_sound_);
  bool ok = true;
  for (auto& item: pending | std::views::values)
    if (!item.player->start_voice_playback(item.style)) ok = false;
  return ok;
}
}  // namespace engine::script
