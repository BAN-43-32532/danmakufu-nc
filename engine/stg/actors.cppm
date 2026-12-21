export module dnc.engine.stg.actors;
import std;
export import dnc.engine.stg.motion;
export import dnc.engine.stg.collision;

export namespace engine::stg {
template<class Ref>
struct EnemyRoster {
  std::vector<Ref> entries;

  void sweep(auto&& deleted, auto&& clear) {
    std::erase_if(entries, [&](auto& obj) {
      if (!deleted(obj)) return false;
      clear(obj);
      return true;
    });
  }

  void each(auto&& deleted, auto&& visit) {
    for (auto& obj: entries)
      if (!deleted(obj)) visit(obj);
  }
};

struct EnemyCore {
  double life{}, rate_damage_shot{100}, rate_damage_spell{100};
  int    intersected_player_shot_count{};
  enum class Hit : std::uint8_t { other, shot, spell_shot, spell };

  void add_life(double amount) { life = std::max(life + amount, 0.); }

  void apply_hit(Hit, double damage);

  [[nodiscard]] auto dead() const -> bool { return life <= 0; }
};

struct BossStepData {
  std::wstring        path;
  std::int64_t        script_id{}, score{};
  std::vector<double> max_life;
  int                 timer{-1}, original_timer{-1}, misses{}, spells{};
  bool                is_spell{}, is_last_spell{}, is_durable_spell{}, ready{};

  void set_timer(int frames) { timer = original_timer = frames; }

  [[nodiscard]] auto current_score() const -> std::int64_t;

  [[nodiscard]] auto captured() const -> bool {
    return is_spell && !misses && !spells && (is_durable_spell || timer > 0);
  }
};
enum class BossEvent : std::uint8_t { start, end, timeout, gain };

struct BossSceneCallbacks {
  std::function_ref<void(BossEvent)> event;
  std::function_ref<void()>          zero_life;
  std::function_ref<bool()>          has_life;
  std::function_ref<bool()>          exists;
};

void settle(BossStepData& step, BossSceneCallbacks callbacks);

template<class Ref = std::shared_ptr<BossStepData>>
struct BossSceneState {
  std::vector<std::vector<Ref>> steps;
  Ref                           active{};
  int                           step{}, index{-1};
  bool                          loaded{};

  void add(std::size_t group, Ref ref) {
    if (steps.size() <= group) steps.resize(group + 1);
    steps[group].push_back(std::move(ref));
  }

  auto count() const -> int { return std::size_t(step) < steps.size() ? int(steps[step].size()) : 0; }

  auto remaining() const -> int { return std::max(0, int(steps.size()) - step - 1); }

  auto is_last_step() const -> bool { return remaining() == 0; }

  void load(auto&& loader) {
    for (auto& group: steps)
      for (auto& ref: group) ref->script_id = loader(ref->path);
    loaded = true;
  }

  auto next(auto&& event, auto&& activate, auto&& start) -> bool {
    if (std::size_t(step) >= steps.size()) return false;
    if (active != nullptr) event(BossEvent::end);
    if (++index >= count()) {
      index = 0;
      do {
        if (std::size_t(++step) >= steps.size()) return false;
      } while (!count());
    }
    auto old = active;
    active   = steps[step][index];
    for (std::size_t i = 0; i < active->max_life.size(); ++i) activate(old, i, active->max_life[i]);
    start(active->script_id);
    event(BossEvent::start);
    return true;
  }

  void work(BossSceneCallbacks callbacks, auto&& advance, auto&& done) {
    if (active == nullptr) return;
    if (active->ready) {
      if (!callbacks.exists() && !advance()) done();
    } else settle(*active, callbacks);
  }

  auto maximum() const -> double {
    double sum{};
    for (int i = 0; i < count(); ++i)
      for (double v: steps[step][i]->max_life) sum += v;
    return sum;
  }

  auto life(int i, auto&& current) const -> double {
    if (i < index || i < 0 || i >= count()) return 0;
    if (i == index) return current();
    double sum{};
    for (double v: steps[step][i]->max_life) sum += v;
    return sum;
  }

  auto total(auto&& current) const -> double {
    double sum{};
    for (int i = index; i < count(); ++i) sum += life(i, current);
    return sum;
  }

  auto rates() const -> std::vector<double> {
    std::vector<double> result;
    double              rate{}, sum = maximum();
    if (!(sum > 0) || !std::isfinite(sum)) return std::vector<double>(std::size_t(count()));
    for (int i = 0; i < count(); ++i) {
      double hp{};
      for (double v: steps[step][i]->max_life) hp += v;
      rate += hp / sum;
      result.push_back(rate);
    }
    return result;
  }
};

struct PlayerStats {
  double life{2}, spell{3}, power{1};
  int    rebirth_frame{15};
};
enum class PlayerState : std::uint8_t { normal, hit, down, end };

struct PlayerInput {
  bool left, right, up, down, slow;
};

struct PlayerClip {
  int left, top, right, bottom;
};

struct PlayerCallbacks {
  std::function_ref<void(int)>  hit;
  std::function_ref<void()>     graze;
  std::function_ref<bool()>     bomb;
  std::function_ref<void()>     cast;
  std::function_ref<void()>     register_hits;
  std::function_ref<bool()>     last_spell;
  std::function_ref<void()>     shot_down;
  std::function_ref<void(bool)> visible;
  std::function_ref<void()>     respawn;
  std::function_ref<void()>     rebirth;
};

struct PlayerCore {
  void contact(collision::TargetType type, bool graze, auto&& shot_id, auto&& enemy_id, auto&& on_graze) {
    using enum collision::TargetType;
    if (graze) {
      if (type == enemy_shot) on_graze();
      return;
    }
    if (type == enemy_shot) {
      if (auto id = shot_id()) hit_id = *id;
    } else if (type == enemy) {
      if (auto id = enemy_id()) hit_id = *id;
    }
  }

  PlayerState state{};
  PlayerClip  clip{};
  double      fast_speed{4}, slow_speed{1.6}, item_radius{24};
  int         countdown{}, down_state_frame{120}, rebirth_max{15}, rebirth_loss_frame{3}, invincibility_frame{},
    auto_collect_line{-65536}, hit_id{-1};
  bool               forbid_shot{}, forbid_spell{};
  [[nodiscard]] auto move(Position pos, PlayerInput keys) const -> Position;

  [[nodiscard]] auto movable() const -> bool { return state == PlayerState::normal && hit_id == -1; }

  [[nodiscard]] auto can_cast() const -> bool {
    return state == PlayerState::normal || (state == PlayerState::hit && countdown > 0);
  }

  void accept_spell(PlayerStats&);
  void tick(PlayerStats&, PlayerCallbacks);
  static void
  circles(Position offset, std::optional<double> body, double graze, std::function_ref<void(HitCircle, bool)> add);
};
}  // namespace engine::stg
