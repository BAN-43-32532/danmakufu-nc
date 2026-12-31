module dnc.engine.stg.actor;
import std;
import dnc.engine.core.callback;

namespace ranges = std::ranges;

namespace engine::stg {
auto EnemyCore::begin_frame() -> void {
  intersected_player_shot_count = 0;
  if (!direct_rates) return;
  previous_damage = previous_life.value_or(life) - life;
  previous_life   = life;
  frame_damage    = 0.;
}

auto EnemyCore::apply_hit(Hit kind, Damage hit) -> void {
  auto [damage, shot_data_id, damage_reduction_rate] = hit;
  if (kind == Hit::other) return;
  bool const shot{kind == Hit::shot || kind == Hit::spell_shot};
  int const  prior_hits{intersected_player_shot_count};
  if (shot) ++intersected_player_shot_count;
  damage *= kind == Hit::shot ? rate_damage_shot : rate_damage_spell;
  if (direct_rates) {
    if (shot) {
      auto const it{shot_rates.find(shot_data_id)};
      if (it != shot_rates.end()) damage *= it->second;
    }
    if (shot && damage_reduction_rate != 0.) {
      auto const divisor{1. + static_cast<double>(prior_hits) * damage_reduction_rate};
      if (divisor > 0.) damage /= divisor;
    }
    if (frame_damage + damage > maximum_damage) damage = maximum_damage - frame_damage;
    frame_damage += damage;
  } else {
    damage /= 100.;
    if (shot && damage_reduction_rate != 0.) {
      auto const divisor{1. + static_cast<double>(prior_hits) * damage_reduction_rate};
      if (divisor > 0.) damage /= divisor;
    }
  }
  add_life(-damage);
}

auto BossStepData::current_score() const -> std::int64_t {
  if (is_durable_spell) return score;
  if (original_timer <= 0) return 0;
  double rate  = static_cast<double>(timer) / static_cast<double>(original_timer);
  auto   value = static_cast<double>(score) * rate;
  if (value >= static_cast<double>(std::numeric_limits<std::int64_t>::max()))
    return std::numeric_limits<std::int64_t>::max();
  if (value <= static_cast<double>(std::numeric_limits<std::int64_t>::min()))
    return std::numeric_limits<std::int64_t>::min();
  return static_cast<std::int64_t>(value);
}

auto settle(BossStepData& step, BossSceneCallbacks cb) -> void {
  bool const expired = step.timer == 1;
  if (step.timer > 0) --step.timer;
  if (expired || (step.is_last_spell && step.misses > 0)) {
    cb.zero_life();
    if (expired) cb.event(BossEvent::timeout);
  }
  if (cb.has_life()) return;
  if (step.captured()) cb.event(BossEvent::gain);
  step.ready = true;
}

auto PlayerCore::move(Position pos, PlayerInput keys) const -> Position {
  double sx{}, sy{};
  double speed = keys.slow ? slow_speed : fast_speed;
  if (keys.left && !keys.right) sx += -speed;
  if (!keys.left && keys.right) sx += speed;
  if (keys.up && !keys.down) sy += -speed;
  if (!keys.up && keys.down) sy += speed;
  if (sx != 0 && sy != 0) {
    if (extended) {
      constexpr double diagonal{1. / std::numbers::sqrt2};
      sx *= diagonal;
      sy *= diagonal;
    } else {
      sx /= 1.41421356;
      sy /= 1.41421356;
    }
  }
  pos.x =
    ranges::min(ranges::max(pos.x + sx, static_cast<double>(clip.left)), static_cast<double>(clip.right));
  pos.y =
    ranges::min(ranges::max(pos.y + sy, static_cast<double>(clip.top)), static_cast<double>(clip.bottom));
  return pos;
}

auto PlayerCore::accept_spell(PlayerStats& stats) -> void {
  if (state != PlayerState::hit) return;
  state               = PlayerState::normal;
  stats.rebirth_frame = ranges::max(stats.rebirth_frame - rebirth_loss_frame, 0);
}

auto PlayerCore::tick(PlayerStats& stats, PlayerCallbacks cb, bool notify_shootdown) -> void {
  using enum PlayerState;
  switch (state) {
  case normal:
    if (extended || hit_id == -1) {
      if (!extended) cb.graze();
      if (cb.bomb()) cb.cast();
      if (extended || invincibility_frame <= 0) cb.register_hits();
      break;
    }
    // Classic collisions are consumed on the following tick, including its deathbomb check.
    state     = hit;
    countdown = stats.rebirth_frame;
    cb.hit(hit_id);
    [[fallthrough]];
  case hit:
    if (cb.bomb()) cb.cast();
    if (state != hit) break;
    if (countdown > 0) {
      --countdown;
      break;
    }
    countdown = -1;
    if (!cb.last_spell()) --stats.life;
    if (extended) stats.rebirth_frame = rebirth_max;
    if (!notify_shootdown) {
      countdown = 0;
      cb.visible(true);
      cb.respawn();
      state = normal;
      break;
    }
    cb.shot_down();
    if (!extended || stats.life >= 0 || !enable_state_end) cb.visible(false);
    if (stats.life < 0 && enable_state_end) {
      state = end;
      break;
    }
    state     = down;
    countdown = down_state_frame;
    if (extended) break;
    [[fallthrough]];
  case down:
    if (countdown > 0) --countdown;
    if (countdown <= 0) {
      cb.visible(true);
      cb.respawn();
      state = normal;
      cb.rebirth();
    }
    break;
  case end: cb.visible(false); break;
  }
  invincibility_frame = invincibility_frame > 0 ? invincibility_frame - 1 : 0;
  hit_id              = -1;
}

auto PlayerCore::circles(
  Position                                   offset,
  std::optional<double>                      body,
  double                                     graze,
  engine::FunctionRef<void(HitCircle, bool)> add
) -> void {
  if (body) add({offset.x, offset.y, *body}, false);
  add({offset.x, offset.y, static_cast<float>(body.value_or(0) + graze)}, true);
}
}  // namespace engine::stg
