module dnc.engine.stg.actor;
import std;

namespace engine::stg {
void EnemyCore::apply_hit(Hit kind, double damage) {
  if (kind == Hit::shot || kind == Hit::spell_shot) ++intersected_player_shot_count;
  damage = kind == Hit::other ? 0 : damage * (kind == Hit::shot ? rate_damage_shot : rate_damage_spell) / 100;
  life   = std::max(life - damage, 0.);
}

auto BossStepData::current_score() const -> std::int64_t {
  if (is_durable_spell) return score;
  if (original_timer <= 0) return 0;
  double rate  = double(timer) / double(original_timer);
  auto   value = double(score) * rate;
  if (value >= double(std::numeric_limits<std::int64_t>::max())) return std::numeric_limits<std::int64_t>::max();
  if (value <= double(std::numeric_limits<std::int64_t>::min())) return std::numeric_limits<std::int64_t>::min();
  return static_cast<std::int64_t>(value);
}

void settle(BossStepData& step, BossSceneCallbacks cb) {
  bool expired = step.timer == 1;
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
    sx /= 1.41421356;
    sy /= 1.41421356;
  }
  pos.x = std::min(std::max(pos.x + sx, double(clip.left)), double(clip.right));
  pos.y = std::min(std::max(pos.y + sy, double(clip.top)), double(clip.bottom));
  return pos;
}

void PlayerCore::accept_spell(PlayerStats& stats) {
  if (state != PlayerState::hit) return;
  state               = PlayerState::normal;
  stats.rebirth_frame = std::max(stats.rebirth_frame - rebirth_loss_frame, 0);
}

void PlayerCore::tick(PlayerStats& stats, PlayerCallbacks cb, bool notify_shootdown) {
  using enum PlayerState;
  // Transitions intentionally fall through to the later phases of this tick.
  if (state == normal) {
    if (hit_id != -1) {
      state     = hit;
      countdown = stats.rebirth_frame;
      cb.hit(hit_id);
    } else {
      cb.graze();
      if (cb.bomb()) cb.cast();
      if (invincibility_frame <= 0) cb.register_hits();
    }
  }
  if (state == hit) {
    if (cb.bomb()) cb.cast();
    if (state == hit) --countdown;
    if (state == hit && countdown < 0) {
      if (!cb.last_spell()) --stats.life;
      if (notify_shootdown) cb.shot_down();
      if (!notify_shootdown) {
        cb.respawn();
        state = normal;
      } else if (stats.life >= 0) {
        cb.visible(false);
        state     = down;
        countdown = down_state_frame;
      } else state = end;
    }
  }
  if (state == down) --countdown;
  if (state == down && countdown <= 0) {
    cb.visible(true);
    cb.respawn();
    state = normal;
    cb.rebirth();
  }
  if (state == end) cb.visible(false);
  invincibility_frame = std::max(invincibility_frame - 1, 0);
  hit_id              = -1;
}

void PlayerCore::circles(
  Position                                 offset,
  std::optional<double>                    body,
  double                                   graze,
  std::function_ref<void(HitCircle, bool)> add
) {
  if (body) add({offset.x, offset.y, *body}, false);
  add({offset.x, offset.y, float(body.value_or(0) + graze)}, true);
}
}  // namespace engine::stg
