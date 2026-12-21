export module dnc.engine.stg.motion;
import std;
import dnc.engine.math;
import dnc.engine.simd;
export import dnc.engine.ecs;
import dnc.engine.world;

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

struct MotionContext {
  using Point = std::optional<Position>;
  std::function_ref<Point(int)>     resolve_position{+[](int) -> Point { return {}; }};
  std::function_ref<Point()>        player_position{+[]() -> Point { return {}; }};
  std::function_ref<bool()>         player_alive{+[] { return true; }};
  std::function_ref<bool(unsigned)> attracted{+[](unsigned) { return false; }};
};
struct MotionWorld;
class MotionBody;

class MovePattern {
  friend class MotionBody;

 public:
  // Integer names are part of the existing script binding ABI.
  static constexpr int TYPE_OTHER = int(MoveKind::other), TYPE_ANGLE = int(MoveKind::angle),
                       TYPE_XY = int(MoveKind::xy), TYPE_LINE = int(MoveKind::line), NO_CHANGE = no_change;
  static constexpr int MOVE_NONE = int(ItemMoveKind::none), MOVE_TOPOSITION_A = int(ItemMoveKind::to_position_a),
                       MOVE_DOWN = int(ItemMoveKind::down), MOVE_TOPLAYER = int(ItemMoveKind::to_player),
                       MOVE_SCORE = int(ItemMoveKind::score);
  using Column                    = MoveColumn;

  MovePattern(MotionBody* target, MoveKind kind): MovePattern(target, int(kind)) {}

  void SetItemMoveType(ItemMoveKind kind) { SetItemMoveType(int(kind)); }

  auto relative_pending() const noexcept -> bool {
    return type_move_ == TYPE_ANGLE && !frame_work_ && relative_id_ != -1;
  }

  MovePattern() = default;

  MovePattern(MotionBody* target, int kind): type_move_(kind), target_(target) {
    if (kind == TYPE_XY) max_speed_ = max_speed_y_ = std::numeric_limits<int>::max();
    if (kind == TYPE_OTHER) {
      speed_         = 3;
      ang_direction_ = 270;
    }
  }

  void Move(MotionContext const& context = {});

  auto GetType() const -> int { return type_move_; }

  auto GetSpeed() const -> double;
  auto GetDirectionAngle() const -> double;

  auto GetShotDataID() const -> int { return id_shot_data_; }

  void SetShotDataID(int id) { id_shot_data_ = id; }

  void SetSpeed(double n) { parameter(Column::speed, speed_) = n; }

  void SetDirectionAngle(double n) { parameter(Column::angle, ang_direction_) = n; }

  void SetAcceleration(double n) { parameter(Column::accel, acceleration_) = n; }

  void SetAngularVelocity(double n) { parameter(Column::turn, angular_velocity_) = n; }

  void SetMaxSpeed(double n) { parameter(Column::limit, max_speed_) = n; }

  void SetRelativeObjectID(int id) { relative_id_ = id; }

  void SetSpeedX(double n) { SetSpeed(n); }

  void SetSpeedY(double n) { SetDirectionAngle(n); }

  void SetAccelerationX(double n) { SetAcceleration(n); }

  void SetAccelerationY(double n) { SetAngularVelocity(n); }

  void SetMaxSpeedX(double n) { SetMaxSpeed(n); }

  void SetMaxSpeedY(double n) { parameter(Column::limit_y, max_speed_y_) = n; }

  void SetAtSpeed(double tx, double ty, double speed);
  void SetAtFrame(double tx, double ty, double frame);
  void SetAtWait(double tx, double ty, double weight, double max_speed);

  void SetToPosition(Position pos) { pos_to_ = pos; }

  void SetItemMoveType(int mode);
  void MoveItem(bool integrate, MotionContext const& context = {});

 private:
  int         type_move_{}, frame_work_{}, id_shot_data_{NO_CHANGE}, relative_id_{-1};
  LineKind    type_line_{LineKind::none};
  int         frame_stop_{}, item_mode_{MOVE_DOWN}, frame_{};
  MotionBody* target_{};
  bool        resident_{};
  // XY reuses the speed/angle and acceleration/turn pair as X/Y.
  double      speed_{}, ang_direction_{}, acceleration_{}, angular_velocity_{}, max_speed_{}, max_speed_y_{};
  double      weight_{}, to_x_{}, to_y_{};
  Position    pos_to_{};
  auto        parameter(Column column, double& fallback) -> double&;
  void        MoveAngle(MotionContext const& context);
  void        MoveXY();
  void        MoveLine();
  void        activate(MotionContext const& context);
};

class MotionBody {
  friend class MovePattern;

 public:
  MotionBody()                             = default;
  MotionBody(MotionBody const&)            = delete;
  MotionBody& operator=(MotionBody const&) = delete;
  ~MotionBody();
  MotionBody(MotionBody&& other) noexcept;
  MotionBody& operator=(MotionBody&& other) noexcept;
  using Column = MovePattern::Column;

  auto GetPositionX() const -> double { return read_field(Column::x, posX_); }

  auto GetPositionY() const -> double { return read_field(Column::y, posY_); }

  void SetPositionX(double x) { write_field(Column::x, posX_) = x; }

  void SetPositionY(double y) { write_field(Column::y, posY_) = y; }

  auto GetSpeed() const -> double { return pattern_ ? pattern_->GetSpeed() : 0.; }

  auto GetDirectionAngle() const -> double { return pattern_ ? pattern_->GetDirectionAngle() : 0.; }

  auto AnglePattern() -> MovePattern* {
    if (!pattern_ || pattern_->GetType() != MovePattern::TYPE_ANGLE) SetPattern({this, MovePattern::TYPE_ANGLE});
    return pattern_;
  }

  void SetSpeed(double speed) { AnglePattern()->SetSpeed(speed); }

  void SetDirectionAngle(double angle) { AnglePattern()->SetDirectionAngle(angle); }

  auto GetPattern() -> MovePattern* { return pattern_; }

  void SetPattern(MovePattern pattern);
  void bind(MotionWorld& store, unsigned id, bool integrate);
  void refresh();
  void detach(bool dying = false);
  void release_slot();

  auto Bound() const -> bool { return slot_.id != ~0u; }

  [[nodiscard]] auto read_field(Column column, double fallback) const noexcept -> double;
  auto               write_field(Column column, double& fallback) -> double&;

  struct Address {
    unsigned id = ~0u, generation{};
  };

  static_assert(sizeof(Address) == 8);
  void add_pattern(int frame_delay, MovePattern pattern);
  void step(MotionContext const& context = {});

  auto address() const noexcept -> Address { return slot_; }

  auto batchable() const -> bool { return Bound() && !plan_due() && pattern_ && pattern_->target_ == this; }

  void advance_shot() {
    ++pattern_->frame_work_;
    ++frame_pattern_;
  }

  void prepare_item(MotionContext const& context) {
    pattern_->MoveItem(false, context);
    ++pattern_->frame_;
    ++frame_pattern_;
  }

  void BindMotion(MotionWorld& w, unsigned id, bool integrate) { bind(w, id, integrate); }

  void RefreshMotion() { refresh(); }

  void DetachMotion(bool dying = false) { detach(dying); }

  void AddPattern(int delay, MovePattern pattern) { add_pattern(delay, pattern); }

  void attach_reserved_pattern(MovePattern pattern);

 protected:
  Address      slot_;
  double       posX_{}, posY_{};
  MovePattern* pattern_{};
  int          frame_pattern_{};

 private:
  MovePattern  current_;
  MotionWorld* domain_{};
  unsigned     motion_id_{};
  bool         resident_allowed_{}, pending_{};
  auto         plan_due() const -> bool;
};

struct MotionWorld {
  engine::world::MovePatternStore<MovePattern> plans;
  engine::ecs::Motion                          motion;
  std::vector<MotionBody*>                     movers;

  ~MotionWorld() {
    for (auto* mover: movers)
      if (mover) mover->DetachMotion();
  }
};

static_assert(!std::is_polymorphic_v<MotionBody>);
}  // namespace engine::stg
