export module dnc.engine.stg.actor;
import std;
import dnc.engine.core.callback;
export import dnc.engine.sim.ecs;
import dnc.engine.core.math;
import dnc.engine.simd;
import dnc.engine.sim.world;

namespace ranges = std::ranges;

// --- merged from engine/stg/collision.cppm ---

export namespace engine::stg {
using HitCircle = collision::Circle;
using HitLine   = collision::Segment;

struct HitShapes {
  std::vector<HitCircle> circles;
  std::vector<HitLine>   lines;

  auto clear() -> void {
    circles.clear();
    lines.clear();
  }
};

struct Hitboxes: HitShapes {
  struct Origin {
    int x, y;
  };

  [[nodiscard]] auto relative(std::size_t index, Origin origin) const noexcept -> HitCircle {
    auto c = circles[index];
    c.x    = static_cast<int>(c.x + origin.x);
    c.y    = static_cast<int>(c.y + origin.y);
    return c;
  }
};

struct IntersectionState {
  int count{};

  struct Contact {
    int      id;
    unsigned generation;
  };

  std::vector<Contact> ids;

  auto clear_intersected() -> void {
    count = 0;
    ids.clear();
  }

  [[nodiscard]] auto has_intersection() const -> bool { return count != 0; }

  auto set_intersected() -> void { ++count; }

  [[nodiscard]] auto get_intersected_count() const -> int { return count; }

  auto clear_intersected_id_list() -> void { ids.clear(); }

  auto add_intersected_id(int id, unsigned generation = 0) -> void { ids.push_back({id, generation}); }

  auto& get_intersected_id_list() { return ids; }
};

struct IntersectionPoint {
  int      id, x, y;
  unsigned generation{};

  [[nodiscard]] auto get_point() const noexcept -> IntersectionPoint const& { return *this; }

  [[nodiscard]] auto get_object_id() const noexcept -> int { return id; }
};

enum class TargetKind : std::uint8_t { player, enemy_to_shot, enemy_to_player, player_shot, enemy_shot, player_spell };

template<class Shape>
struct TargetEntry {
  Shape               shape;
  collision::OwnerRef owner;
};

struct CheckResult {
  std::size_t candidates{}, batches{}, registrations{};
};

class IntersectionSpace {
  double                         width_, height_;
  collision::Frame               frame_;
  std::vector<IntersectionPoint> points_;
  auto                           flip_points() -> void;

 public:
  explicit IntersectionSpace(collision::Extent extent, collision::Geometry mode = collision::Geometry::classic_capsule):
    width_(extent.width),
    height_(mode == collision::Geometry::ph3sx_obb ? extent.height : extent.width),
    frame_(extent, 32., mode) {}

  [[nodiscard]] auto points() const noexcept -> std::vector<IntersectionPoint> const& { return points_; }

  [[nodiscard]] auto target_count() const noexcept -> std::size_t { return frame_.registrations(); }

  [[nodiscard]] auto visible(HitCircle c) const -> bool;
  [[nodiscard]] static auto
  is_intersected(HitShapes const&, HitShapes const&, collision::Geometry = collision::Geometry::classic_capsule)
    -> bool;

  [[nodiscard]] auto update(collision::TargetIndex index, auto const& shape) { return frame_.update(index, shape); }

  template<class Shape>
  auto add(TargetEntry<Shape> const& target, std::vector<collision::TargetIndex>* indices = nullptr) -> void {
    auto const& shape = target.shape;
    auto        owner = target.owner;
    using enum collision::Channel;
    using enum collision::Side;
    auto push = [&](auto channel, auto side) {
      auto index = [&] {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(shape)>, collision::Circle>)
          return frame_.push_circle(channel, side, shape, owner);
        else return frame_.push_line(channel, side, shape, owner);
      }();
      if (index.valid() && indices) indices->push_back(index);
    };
    using enum collision::TargetType;
    switch (owner.target_type) {
    case player     : push(player_enemy, a); break;
    case player_shot:
    case player_spell:
      push(player_shot_enemy, a);
      if (owner.flags & collision::erase_shot) push(player_shot_enemy_shot, a);
      break;
    case enemy:
      if (owner.flags & collision::enemy_to_player) push(player_enemy, b);
      if (owner.flags & collision::enemy_to_shot) push(player_shot_enemy, b);
      break;
    case enemy_shot:
      push(player_enemy, b);
      push(player_shot_enemy_shot, b);
      break;
    }
  }

  auto check_target_list(simd::Plan const& plan, auto&& hit, auto&& valid, auto&& revision) -> CheckResult {
    flip_points();
    CheckResult result;
    using enum collision::Channel;
    for (auto channel: {player_enemy, player_shot_enemy, player_shot_enemy_shot}) {
      frame_.run(channel, plan, [&](collision::OwnerRef a, collision::OwnerRef b) {
        auto kind = b.target_type == collision::TargetType::enemy_shot ? TargetKind::enemy_shot
                  : channel == player_enemy                            ? TargetKind::enemy_to_player
                                                                       : TargetKind::enemy_to_shot;
        hit(a, b, kind);
      }, valid, revision);
      result.candidates += frame_.stats().candidates;
      result.batches    += frame_.stats().batches;
    }
    result.registrations = target_count();
    frame_.clear();
    return result;
  }
};
}  // namespace engine::stg

// --- merged from engine/stg/motion.cppm ---

export namespace engine::stg {
enum class MoveKind : std::uint8_t { other, angle, xy, line };
enum class LineKind : std::uint8_t { speed, frame, weight, none };
enum class ItemMoveKind : std::uint8_t { none, to_position_a, down, to_player, score };
enum class MoveColumn : std::uint8_t { x, y, speed, angle, accel, turn, limit, limit_y };
inline constexpr int no_change = -256 * 256 * 256;

// Position queries must not round the two double lanes to float before atan2.
struct Position {
  double x{}, y{};
};

enum class PreviewError : std::uint8_t { invalid, relative, image, capacity, input, topology, crossing, writer };

struct MotionInput {
  std::optional<Position> player{};
  bool                    attracted{}, player_alive{true}, item_known{};
};

struct MotionContext {
  using Point = std::optional<Position>;
  engine::FunctionRef<Point(int)>     resolve_position{+[](int) -> Point { return {}; }};
  engine::FunctionRef<Point()>        player_position{+[]() -> Point { return {}; }};
  engine::FunctionRef<bool()>         player_alive{+[] { return true; }};
  engine::FunctionRef<bool(unsigned)> attracted{+[](unsigned) { return false; }};
  bool                                extended{};

  static auto skip_image(int) -> void {}

  static auto any_generation(int, unsigned) -> bool { return true; }

  engine::FunctionRef<void(int)>           image{skip_image};
  engine::FunctionRef<bool(int, unsigned)> matches{any_generation};
};

struct MotionWorld;
class MotionBody;

class MovePattern {
  friend class MotionBody;

 public:
  // Integer names are part of the existing script binding ABI.
  static constexpr int TYPE_NONE  = -1;
  static constexpr int TYPE_OTHER = static_cast<int>(MoveKind::other), TYPE_ANGLE = static_cast<int>(MoveKind::angle),
                       TYPE_XY = static_cast<int>(MoveKind::xy), TYPE_LINE = static_cast<int>(MoveKind::line),
                       NO_CHANGE         = no_change;
  static constexpr int MOVE_NONE         = static_cast<int>(ItemMoveKind::none),
                       MOVE_TOPOSITION_A = static_cast<int>(ItemMoveKind::to_position_a),
                       MOVE_DOWN         = static_cast<int>(ItemMoveKind::down),
                       MOVE_TOPLAYER     = static_cast<int>(ItemMoveKind::to_player),
                       MOVE_SCORE        = static_cast<int>(ItemMoveKind::score);
  using Column                           = MoveColumn;

  MovePattern(MotionBody* target, MoveKind kind): MovePattern(target, static_cast<int>(kind)) {}

  auto set_item_move_type(ItemMoveKind kind) -> void { set_item_move_type(static_cast<int>(kind)); }

  auto relative_pending() const noexcept -> bool {
    return type_move_ == TYPE_ANGLE && !frame_work_ && relative_id_ != -1;
  }

  MovePattern() = default;

  MovePattern(MotionBody* target, int kind);

  auto extended(bool value = true) -> void { extended_ = value; }

  auto apply_movement(MotionContext const& context = {}) -> void;

  auto type_code() const -> int { return type_move_; }

  auto speed_value() const -> double;
  auto get_direction_angle() const -> double;

  auto get_shot_data_id() const -> int { return id_shot_data_; }

  auto set_shot_data_id(int id) -> void { id_shot_data_ = id; }

  auto set_speed_value(double n) -> void { parameter(Column::speed, speed_) = n; }

  auto set_direction_angle(double n) -> void;
  auto velocity() const -> Position;

  auto set_relative_limit() noexcept -> void { relative_limit_ = true; }

  auto set_relative_generation(unsigned generation) noexcept -> void { relative_generation_ = generation; }

  auto set_acceleration(double n) -> void { parameter(Column::accel, acceleration_) = n; }

  auto set_angular_velocity(double n) -> void { parameter(Column::turn, angular_velocity_) = n; }

  auto set_max_speed(double n) -> void { parameter(Column::limit, max_speed_) = n; }

  auto set_relative_object_id(int id) -> void { relative_id_ = id; }

  struct Rotation {
    double angle{}, velocity{};
  };

  struct Ramp {
    double acceleration{}, limit{};
  };

  struct Timing {
    double frames{};
    int    easing{};
  };

  struct Approach {
    double weight{}, max_speed{};
  };

  auto set_rotation(Rotation rotation) -> void {
    auto const [angle, velocity] = rotation;
    rotated_                     = true;
    rotation_                    = angle;
    rotation_rate_               = velocity;
  }

  auto set_speed_x(double n) -> void { set_speed_value(n); }

  auto set_speed_y(double n) -> void { parameter(Column::angle, ang_direction_) = n; }

  auto set_acceleration_x(double n) -> void { set_acceleration(n); }

  auto set_acceleration_y(double n) -> void { set_angular_velocity(n); }

  auto set_max_speed_x(double n) -> void { set_max_speed(n); }

  auto set_max_speed_y(double n) -> void { parameter(Column::limit_y, max_speed_y_) = n; }

  auto reserve_line(Position destination, Timing timing) -> void {
    auto const [frames, easing] = timing;
    pos_to_                     = destination;
    pending_frames_             = frames;
    easing_                     = easing;
    reserved_line_              = true;
  }

  auto set_angular_ramp(Ramp ramp) -> void {
    auto const [accel, limit] = ramp;
    angular_accel_            = accel;
    angular_limit_            = limit;
    extended_angle_           = true;
  }

  auto reserve_speed(Position target, double speed) -> void {
    reserve_line(target, {.frames = speed});
    type_line_ = LineKind::speed;
  }

  auto reserve_weight(Position target, Approach approach) -> void {
    auto const [weight, limit] = approach;
    reserve_line(target, {.frames = weight});
    type_line_ = LineKind::weight;
    max_speed_ = limit;
  }

  auto set_rotation_ramp(Ramp ramp) -> void {
    auto const [accel, limit] = ramp;
    angular_accel_            = accel;
    angular_limit_            = limit;
  }

  auto set_turn_acceleration(double value) -> void {
    set_angular_ramp({.acceleration = value, .limit = extended_angle_ ? angular_limit_ : -NO_CHANGE});
  }

  auto set_turn_limit(double value) -> void { set_angular_ramp({.acceleration = angular_accel_, .limit = value}); }

  auto item_mode() const -> int { return type_move_ == TYPE_OTHER ? item_mode_ : MOVE_NONE; }

  auto movement_type() const -> int {
    switch (type_move_) {
    case TYPE_OTHER: return -1;
    case TYPE_ANGLE: return 1;
    case TYPE_XY   : return rotated_ ? 3 : 2;
    case TYPE_LINE : return 4;
    default        : return 0;
    }
  }

  auto set_at_speed(Position destination, double speed) -> void;
  auto set_at_frame(Position destination, Timing timing) -> void;

  auto set_at_wait(Position destination, Approach approach) -> void;

  auto set_to_position(Position pos) -> void { pos_to_ = pos; }

  auto set_item_move_type(int mode) -> void;
  auto move_item(bool integrate, MotionContext const& context = {}) -> void;

 private:
  int            type_move_{}, frame_work_{}, id_shot_data_{NO_CHANGE}, relative_id_{-1};
  LineKind       type_line_{LineKind::none};
  int            frame_stop_{}, item_mode_{MOVE_DOWN}, frame_{};
  MotionBody*    target_{};
  bool           resident_{};
  // XY reuses the speed/angle and acceleration/turn pair as X/Y.
  double         speed_{}, ang_direction_{}, acceleration_{}, angular_velocity_{}, max_speed_{}, max_speed_y_{};
  double         rotation_{}, rotation_rate_{}, speed_rate_{};
  int            easing_{}, duration_{};
  double         pending_frames_{}, angular_accel_{}, angular_limit_{};
  bool           rotated_{}, reserved_line_{}, extended_angle_{}, extended_{}, homing_{};
  double         remaining_{}, unit_x_{}, unit_y_{};
  double         weight_{}, to_x_{}, to_y_{};
  Position       pos_to_{};
  auto           parameter(Column column, double& fallback) -> double&;
  unsigned       relative_generation_{};
  bool           relative_limit_{};
  mutable double last_angle_{};
  double         radians_{};
  auto           set_heading(double value) -> void;
  auto           move_angle(MotionContext const& context) -> void;
  auto           move_xy() -> void;
  auto           line_derivative(double t) const -> double;
  auto           move_line() -> void;
  auto           activate(MotionContext const& context) -> void;
};

class MotionBody {
  friend class MovePattern;

 public:
  MotionBody() = default;

  explicit MotionBody(bool extended): extended_{extended} {}

  MotionBody(MotionBody const&)                    = delete;
  auto operator=(MotionBody const&) -> MotionBody& = delete;
  ~MotionBody();
  MotionBody(MotionBody&& other) noexcept;
  auto operator=(MotionBody&& other) noexcept -> MotionBody&;
  using Column = MovePattern::Column;

  auto get_position_x() const -> double { return read_field(Column::x, pos_x_); }

  auto get_position_y() const -> double { return read_field(Column::y, pos_y_); }

  auto set_position_x(double x) -> void { write_field(Column::x, pos_x_) = x; }

  auto set_position_y(double y) -> void { write_field(Column::y, pos_y_) = y; }

  auto speed_value() const -> double { return pattern_ ? pattern_->speed_value() : 0.; }

  auto get_direction_angle() const -> double { return pattern_ ? pattern_->get_direction_angle() : 0.; }

  auto angle_pattern() -> MovePattern* {
    if (!pattern_ || pattern_->type_code() != MovePattern::TYPE_ANGLE) set_pattern({this, MovePattern::TYPE_ANGLE});
    return pattern_;
  }

  auto set_speed_value(double speed) -> void;
  auto set_acceleration(double value) -> void;
  auto set_max_speed(double value) -> void;
  auto set_turn(double value) -> void;

  auto set_direction_angle(double angle) -> void;

  auto get_pattern() -> MovePattern* { return pattern_; }

  auto cancel_movement() -> void;

  auto set_pattern(MovePattern pattern) -> void;
  auto copy_motion(MotionBody const& source) -> void;
  auto bind(MotionWorld& store, unsigned id, bool integrate) -> void;
  auto refresh() -> void;
  auto detach(bool dying = false) -> void;
  auto release_slot() -> void;

  auto is_bound_to_slot() const -> bool { return slot_.id != ~0u; }

  [[nodiscard]] auto read_field(Column column, double fallback) const noexcept -> double;
  auto               write_field(Column column, double& fallback) -> double&;

  struct Address {
    unsigned id = ~0u, generation{};
  };

  static_assert(sizeof(Address) == 8);
  auto               add_pattern(int frame_delay, MovePattern pattern, bool force = false) -> void;
  auto               step(MotionContext const& context = {}) -> void;
  [[nodiscard]] auto preview(MotionInput input = {}, ecs::MotionSnapshot* pose = nullptr) const noexcept
    -> std::expected<Position, PreviewError>;

  auto address() const noexcept -> Address { return slot_; }

  [[nodiscard]] auto valid_motion() const noexcept -> bool;

  auto batchable() const -> bool {
    return is_bound_to_slot() && !plan_due() && pattern_ && pattern_->target_ == this && valid_motion();
  }

  auto move_frame() const -> int { return static_cast<int>(extended_ ? frame_move_ : frame_pattern_); }

  auto uses_extended_motion() const -> bool { return extended_; }

  auto motion_id() const noexcept -> unsigned { return motion_id_; }

  auto advance_shot() -> void {
    ++pattern_->frame_work_;
    ++frame_pattern_;
  }

  auto prepare_item(MotionContext const& context) -> void {
    pattern_->move_item(false, context);
    ++pattern_->frame_;
    ++frame_pattern_;
  }

  auto bind_motion(MotionWorld& w, unsigned id, bool integrate) -> void { bind(w, id, integrate); }

  auto refresh_motion() -> void { refresh(); }

  auto detach_motion(bool dying = false) -> void { detach(dying); }

  auto queue_pattern(int delay, MovePattern pattern) -> void { add_pattern(delay, pattern); }

  auto attach_reserved_pattern(MovePattern pattern) -> void;

 protected:
  Address      slot_;
  double       pos_x_{}, pos_y_{};
  MovePattern* pattern_{};
  unsigned     frame_pattern_{};

 private:
  MovePattern  current_;
  MotionWorld* domain_{};
  unsigned     motion_id_{};
  bool         resident_allowed_{}, pending_{}, extended_{};
  unsigned     frame_move_{};
  auto         resize_xy(Column, double) -> bool;
  auto         plan_due() const -> bool;
};

struct MotionWorld {
  engine::world::MovePatternStore<MovePattern> plans;
  engine::ecs::Motion                          motion;
  std::vector<MotionBody*>                     movers;

  ~MotionWorld() {
    for (auto* mover: movers)
      if (mover) mover->detach_motion();
  }
};

static_assert(!std::is_polymorphic_v<MotionBody>);
}  // namespace engine::stg

// --- merged from engine/stg/actor.cppm ---

export namespace engine::stg {
template<class Ref>
struct EnemyRoster {
  std::vector<Ref> entries;

  auto sweep(auto&& deleted, auto&& clear) -> void {
    std::erase_if(entries, [&](auto& obj) {
      if (!deleted(obj)) return false;
      clear(obj);
      return true;
    });
  }

  auto each(auto&& deleted, auto&& visit) -> void {
    for (auto& obj: entries)
      if (!deleted(obj)) visit(obj);
  }
};

struct EnemyCore {
  bool                  direct_rates{};
  double                life{}, rate_damage_shot{direct_rates ? 1. : 100.}, rate_damage_spell{direct_rates ? 1. : 100.};
  double                maximum_damage{16777216.}, frame_damage{}, previous_damage{};
  std::optional<double> previous_life{};
  std::unordered_map<int, double> shot_rates{};
  int                             intersected_player_shot_count{};
  enum class Hit : std::uint8_t { other, shot, spell_shot, spell };

  auto add_life(double amount) -> void { life = ranges::max(life + amount, 0.); }

  auto begin_frame() -> void;

  struct Damage {
    double amount;
    int    shot_data_id{-1};
    double reduction_rate{};
  };

  auto apply_hit(Hit, Damage hit) -> void;

  [[nodiscard]] auto dead() const -> bool { return life <= 0; }
};

struct BossStepData {
  std::string         path;
  std::int64_t        script_id{}, score{};
  std::vector<double> max_life;
  int                 timer{-1}, original_timer{-1}, misses{}, spells{};
  bool                is_spell{}, is_last_spell{}, is_durable_spell{}, ready{};

  auto set_timer(int frames) -> void { timer = original_timer = frames; }

  [[nodiscard]] auto current_score() const -> std::int64_t;

  [[nodiscard]] auto captured() const -> bool {
    return is_spell && !misses && !spells && (is_durable_spell || timer > 0);
  }
};
enum class BossEvent : std::uint8_t { start, end, timeout, gain };

struct BossSceneCallbacks {
  engine::FunctionRef<void(BossEvent)> event;
  engine::FunctionRef<void()>          zero_life;
  engine::FunctionRef<bool()>          has_life;
  engine::FunctionRef<bool()>          exists;
};

auto settle(BossStepData& step, BossSceneCallbacks callbacks) -> void;

template<class Step = BossStepData>
struct BossSceneState {
  // Scripts can append groups during activation. Each step keeps a stable
  // address until the scene is destroyed, independent of vector reallocation.
  std::vector<std::vector<std::unique_ptr<Step>>> steps;
  Step*                                           active{};
  int                                             step{}, index{-1};
  bool                                            loaded{};

  auto add(std::size_t group, std::unique_ptr<Step> ref) -> void {
    if (steps.size() <= group) steps.resize(group + 1);
    steps[group].push_back(std::move(ref));
  }

  auto count() const -> int {
    return static_cast<std::size_t>(step) < steps.size()
           ? static_cast<int>(steps[static_cast<std::size_t>(step)].size())
           : 0;
  }

  auto remaining() const -> int { return ranges::max(0, static_cast<int>(steps.size()) - step - 1); }

  auto is_last_step() const -> bool { return remaining() == 0; }

  auto load(auto&& loader) -> void {
    for (auto& group: steps)
      for (auto& ref: group) ref->script_id = loader(ref->path);
    loaded = true;
  }

  auto next(auto&& event, auto&& activate, auto&& start) -> bool {
    if (static_cast<std::size_t>(step) >= steps.size()) return false;
    if (active != nullptr) event(BossEvent::end);
    if (++index >= count()) {
      index = 0;
      do {
        if (static_cast<std::size_t>(++step) >= steps.size()) return false;
      } while (!count());
    }
    auto old = active;
    active   = steps[static_cast<std::size_t>(step)][static_cast<std::size_t>(index)].get();
    for (std::size_t i = 0; i < active->max_life.size(); ++i) activate(old, i, active->max_life[i]);
    start(active->script_id);
    event(BossEvent::start);
    return true;
  }

  auto work(BossSceneCallbacks callbacks, auto&& advance, auto&& done) -> void {
    if (active == nullptr) return;
    if (active->ready) {
      if (!callbacks.exists() && !advance()) done();
    } else settle(*active, callbacks);
  }

  auto maximum() const -> double {
    double sum{};
    for (int i = 0; i < count(); ++i)
      for (double v: steps[static_cast<std::size_t>(step)][static_cast<std::size_t>(i)]->max_life) sum += v;
    return sum;
  }

  auto life(int i, auto&& current) const -> double {
    if (i < index || i < 0 || i >= count()) return 0;
    if (i == index) return current();
    double sum{};
    for (double v: steps[static_cast<std::size_t>(step)][static_cast<std::size_t>(i)]->max_life) sum += v;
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
    if (!(sum > 0) || !std::isfinite(sum)) return std::vector<double>(static_cast<std::size_t>(count()));
    for (int i = 0; i < count(); ++i) {
      double hp{};
      for (double v: steps[static_cast<std::size_t>(step)][static_cast<std::size_t>(i)]->max_life) hp += v;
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
  engine::FunctionRef<void(int)>  hit;
  engine::FunctionRef<void()>     graze;
  engine::FunctionRef<bool()>     bomb;
  engine::FunctionRef<void()>     cast;
  engine::FunctionRef<void()>     register_hits;
  engine::FunctionRef<bool()>     last_spell;
  engine::FunctionRef<void()>     shot_down;
  engine::FunctionRef<void(bool)> visible;
  engine::FunctionRef<void()>     respawn;
  engine::FunctionRef<void()>     rebirth;
};

struct PlayerCore {
  bool extended{}, enable_state_end{true}, enable_graze_invincible{true};

  [[nodiscard]] auto begin_hit(PlayerStats const& stats) -> bool {
    if (state != PlayerState::normal || invincibility_frame > 0) return false;
    state     = PlayerState::hit;
    countdown = stats.rebirth_frame;
    return true;
  }

  PlayerState state{};
  PlayerClip  clip{};
  double      fast_speed{4}, slow_speed{1.6}, item_radius{24};
  int countdown{}, down_state_frame{120}, rebirth_max{15}, rebirth_loss_frame{extended ? 0 : 3}, invincibility_frame{},
    auto_collect_line{-65536}, hit_id{-1};
  bool               forbid_shot{}, forbid_spell{};
  [[nodiscard]] auto move(Position pos, PlayerInput keys) const -> Position;

  [[nodiscard]] auto movable() const -> bool { return state == PlayerState::normal && hit_id == -1; }

  [[nodiscard]] auto preview(Position current, std::optional<PlayerInput> input, bool enabled) const noexcept
    -> std::expected<Position, PreviewError> {
    if (!input || !enabled || !movable()) return std::unexpected(PreviewError::input);
    return move(current, *input);
  }

  [[nodiscard]] auto can_cast() const -> bool {
    return state == PlayerState::normal || (state == PlayerState::hit && countdown > 0);
  }

  auto accept_spell(PlayerStats&) -> void;
  auto tick(PlayerStats&, PlayerCallbacks, bool notify_shootdown = true) -> void;
  static auto
  circles(Position offset, std::optional<double> body, double graze, engine::FunctionRef<void(HitCircle, bool)> add)
    -> void;
};
}  // namespace engine::stg
