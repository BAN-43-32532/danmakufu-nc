module dnc.engine.stg.actors;
import std;
import dnc.engine.core.math;
import dnc.engine.simd;
import dnc.engine.sim.ecs;
import dnc.engine.sim.world;

namespace engine::stg {
namespace {
constexpr auto radians(double a) noexcept -> double { return a * std::numbers::pi / 180; }

constexpr auto degrees(double a) noexcept -> double { return a * 180 / std::numbers::pi; }

constexpr auto square(double x) noexcept -> double { return x * x; }
}  // namespace

MotionBody::~MotionBody() { DetachMotion(true); }

void MotionBody::attach_reserved_pattern(MovePattern pattern) {
  if (!pattern_) AnglePattern();
  if (pattern.type_move_ == MovePattern::TYPE_ANGLE) {
    if (pattern.speed_ == double(MovePattern::NO_CHANGE)) pattern.speed_ = GetSpeed();
    if (pattern.ang_direction_ == double(MovePattern::NO_CHANGE)) pattern.ang_direction_ = GetDirectionAngle();
  } else if (pattern.type_move_ == MovePattern::TYPE_XY) {
    auto speed  = GetSpeed();
    auto [s, c] = engine::simd::sincos(radians(GetDirectionAngle()));
    if (pattern.speed_ == double(MovePattern::NO_CHANGE)) pattern.speed_ = speed * c;
    if (pattern.ang_direction_ == double(MovePattern::NO_CHANGE)) pattern.ang_direction_ = speed * s;
  }
  SetPattern(pattern);
}

auto MovePattern::parameter(Column col, double& fallback) -> double& {
  return resident_ ? target_->write_field(col, fallback) : fallback;
}

void MovePattern::Move(MotionContext const& context) {
  switch (type_move_) {
  case TYPE_XY   : MoveXY(); break;
  case TYPE_ANGLE: MoveAngle(context); break;
  case TYPE_LINE : MoveLine(); break;
  default        : MoveItem(true, context); break;
  }
}

void MovePattern::activate(MotionContext const& context) {
  if (relative_id_ == -1) return;
  if (auto p = context.resolve_position(relative_id_))
    parameter(Column::angle, ang_direction_) +=
      degrees(math::atan2(p->y - target_->GetPositionY(), p->x - target_->GetPositionX()));
}

void MovePattern::MoveAngle(MotionContext const& context) {
  auto& local_speed            = parameter(Column::speed, speed_);
  auto& local_ang_direction    = parameter(Column::angle, ang_direction_);
  auto& local_acceleration     = parameter(Column::accel, acceleration_);
  auto& local_angular_velocity = parameter(Column::turn, angular_velocity_);
  auto& local_max_speed        = parameter(Column::limit, max_speed_);
  if (frame_work_ == 0) activate(context);

  if (local_acceleration != 0) {
    local_speed += local_acceleration;
    if (local_acceleration > 0) local_speed = std::min(local_speed, local_max_speed);
    if (local_acceleration < 0) local_speed = std::max(local_speed, local_max_speed);
  }
  if (local_angular_velocity != 0) { local_ang_direction += local_angular_velocity; }

  double ang        = radians(local_ang_direction);
  auto const [s, c] = engine::simd::sincos(ang);
  double sx         = local_speed * c;
  double sy         = local_speed * s;
  double px         = target_->GetPositionX() + sx;
  double py         = target_->GetPositionY() + sy;

  target_->SetPositionX(px);
  target_->SetPositionY(py);

  frame_work_++;
}

void MovePattern::MoveXY() {
  auto& local_speed_x        = parameter(Column::speed, speed_);
  auto& local_speed_y        = parameter(Column::angle, ang_direction_);
  auto& local_acceleration_x = parameter(Column::accel, acceleration_);
  auto& local_acceleration_y = parameter(Column::turn, angular_velocity_);
  auto& local_max_speedX     = parameter(Column::limit, max_speed_);
  auto& local_max_speed_y    = parameter(Column::limit_y, max_speed_y_);

  if (local_acceleration_x != 0) {
    local_speed_x += local_acceleration_x;
    if (local_acceleration_x > 0) local_speed_x = std::min(local_speed_x, local_max_speedX);
    if (local_acceleration_x < 0) local_speed_x = std::max(local_speed_x, local_max_speedX);
  }
  if (local_acceleration_y != 0) {
    local_speed_y += local_acceleration_y;
    if (local_acceleration_y > 0) local_speed_y = std::min(local_speed_y, local_max_speed_y);
    if (local_acceleration_y < 0) local_speed_y = std::max(local_speed_y, local_max_speed_y);
  }

  double px = target_->GetPositionX() + local_speed_x;
  double py = target_->GetPositionY() + local_speed_y;

  target_->SetPositionX(px);
  target_->SetPositionY(py);

  frame_work_++;
}

auto MovePattern::GetSpeed() const -> double {
  if (type_move_ == TYPE_OTHER) return 0.;
  auto x = resident_ ? target_->read_field(Column::speed, speed_) : speed_;
  if (type_move_ != TYPE_XY) return x;
  auto y = resident_ ? target_->read_field(Column::angle, ang_direction_) : ang_direction_;
  return std::sqrt(x * x + y * y);
}

auto MovePattern::GetDirectionAngle() const -> double {
  if (type_move_ == TYPE_OTHER) return 0.;
  auto y = resident_ ? target_->read_field(Column::angle, ang_direction_) : ang_direction_;
  if (type_move_ != TYPE_XY) return y;
  auto x = resident_ ? target_->read_field(Column::speed, speed_) : speed_;
  return degrees(::engine::math::atan2(y, x));
}

void MovePattern::MoveLine() {
  if (type_line_ == LineKind::speed || type_line_ == LineKind::frame) {
    double ang        = radians(ang_direction_);
    auto const [s, c] = engine::simd::sincos(ang);
    double sx         = speed_ * c;
    double sy         = speed_ * s;
    double px         = target_->GetPositionX() + sx;
    double py         = target_->GetPositionY() + sy;

    target_->SetPositionX(px);
    target_->SetPositionY(py);
    frame_stop_--;
    if (frame_stop_ <= 0) {
      type_line_ = LineKind::none;
      speed_     = 0;
    }
  } else if (type_line_ == LineKind::weight) {
    double nx   = target_->GetPositionX();
    double ny   = target_->GetPositionY();
    double dist = std::sqrt(square(to_x_ - nx) + square(to_y_ - ny));
    if (dist < 1 || !std::isfinite(dist) || weight_ <= 0 || !std::isfinite(weight_)) {
      type_line_ = LineKind::none;
      speed_     = 0;
    } else {
      speed_ = dist / weight_;
      if (speed_ > max_speed_) speed_ = max_speed_;
      double ang        = radians(ang_direction_);
      auto const [s, c] = engine::simd::sincos(ang);
      double sx         = speed_ * c;
      double sy         = speed_ * s;
      double px         = target_->GetPositionX() + sx;
      double py         = target_->GetPositionY() + sy;
      target_->SetPositionX(px);
      target_->SetPositionY(py);
    }
  }
}

// Keep the positional script ABI for line commands.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void MovePattern::SetAtSpeed(double tx, double ty, double speed) {
  type_line_    = LineKind::speed;
  to_x_         = tx;
  to_y_         = ty;
  double nx     = target_->GetPositionX();
  double ny     = target_->GetPositionY();
  double dist   = std::sqrt(square(tx - nx) + square(ty - ny));
  double frames = speed > 0 && std::isfinite(speed) ? dist / speed : -1.;
  if (!(frames >= 0 && frames < double(std::numeric_limits<int>::max()) + 1)) {
    type_line_ = LineKind::none;
    speed_     = 0;
    return;
  }
  speed_         = speed;
  ang_direction_ = degrees(::engine::math::atan2(ty - ny, tx - nx));
  frame_stop_    = static_cast<int>(frames);
}

// Keep the positional script ABI for line commands.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void MovePattern::SetAtFrame(double tx, double ty, double frame) {
  type_line_  = LineKind::frame;
  to_x_       = tx;
  to_y_       = ty;
  double nx   = target_->GetPositionX();
  double ny   = target_->GetPositionY();
  double dist = std::sqrt(square(tx - nx) + square(ty - ny));
  speed_      = frame > 0 && frame < double(std::numeric_limits<int>::max()) + 1 ? dist / frame : -1.;
  if (!(speed_ >= 0) || !std::isfinite(speed_)) {
    type_line_ = LineKind::none;
    speed_     = 0;
    return;
  }
  ang_direction_ = degrees(::engine::math::atan2(ty - ny, tx - nx));
  frame_stop_    = static_cast<int>(frame);
}

// Keep the positional script ABI for line commands.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void MovePattern::SetAtWait(double tx, double ty, double weight, double max_speed) {
  type_line_ = LineKind::weight;
  to_x_      = tx;
  to_y_      = ty;
  if (
    !(weight > 0) || !std::isfinite(weight) || !std::isfinite(max_speed) || !std::isfinite(tx) || !std::isfinite(ty)
  ) {
    type_line_ = LineKind::none;
    speed_     = 0;
    return;
  }
  weight_        = weight;
  max_speed_     = max_speed;
  double nx      = target_->GetPositionX();
  double ny      = target_->GetPositionY();
  speed_         = max_speed_;
  ang_direction_ = degrees(::engine::math::atan2(ty - ny, tx - nx));
}

MotionBody::MotionBody(MotionBody&& other) noexcept: MotionBody() { *this = std::move(other); }

auto MotionBody::operator=(MotionBody&& other) noexcept -> MotionBody& {
  if (this == &other) return *this;
  DetachMotion(true);
  slot_             = std::exchange(other.slot_, Address{});
  posX_             = other.posX_;
  posY_             = other.posY_;
  frame_pattern_    = other.frame_pattern_;
  current_          = other.current_;
  current_.target_  = this;
  pattern_          = other.pattern_ ? &current_ : nullptr;
  domain_           = std::exchange(other.domain_, nullptr);
  motion_id_        = other.motion_id_;
  resident_allowed_ = other.resident_allowed_;
  pending_          = std::exchange(other.pending_, false);
  other.pattern_    = nullptr;

  if (domain_) domain_->movers[motion_id_] = this;
  return *this;
}

void MotionBody::bind(MotionWorld& store, unsigned id, bool integrate) {
  DetachMotion();
  if (id >= store.movers.size()) store.movers.resize(std::size_t{id} + 1);
  if (auto* prior = store.movers[id]) prior->DetachMotion();
  store.movers[id]  = this;
  motion_id_        = id;
  domain_           = &store;
  resident_allowed_ = integrate;
  RefreshMotion();
}

auto MotionBody::plan_due() const -> bool { return pending_ && domain_->plans.due(motion_id_, frame_pattern_); }

void MotionBody::add_pattern(int delay, MovePattern pattern) {
  if (!delay) {
    attach_reserved_pattern(pattern);
    return;
  }
  if (!domain_) return;
  domain_->plans.schedule(motion_id_, static_cast<int>(unsigned(frame_pattern_) + unsigned(delay)), pattern);
  pending_ = true;
}

void MotionBody::step(MotionContext const& context) {
  if (!pattern_) return;
  if (plan_due()) {
    auto next = domain_->plans.take(motion_id_, frame_pattern_);
    pending_  = domain_->plans.pending(motion_id_);
    if (next) attach_reserved_pattern(*next);
  }
  pattern_->Move(context);
  ++frame_pattern_;
}

auto MotionBody::read_field(Column column, double fallback) const noexcept -> double {
  if (Bound()) {
    auto const& pool = domain_->motion;
    if (auto const* s = pool.slot({slot_.id, slot_.generation})) return pool.read(*s, static_cast<ecs::Field>(column));
  }
  return fallback;
}

auto MotionBody::write_field(Column column, double& fallback) -> double& {
  if (Bound()) {
    auto& pool = domain_->motion;
    if (auto const* s = pool.slot({slot_.id, slot_.generation})) return pool.field(*s, static_cast<ecs::Field>(column));
  }
  return fallback;
}

void MotionBody::release_slot() {
  if (!Bound()) return;
  auto&               pool = domain_->motion;
  engine::ecs::Handle h{slot_.id, slot_.generation};
  if (auto* s = pool.slot(h)) {
    using engine::ecs::Field;
    posX_                = pool.read(*s, Field::x);
    posY_                = pool.read(*s, Field::y);
    // Preserve exact lane values when changing the resident mode.
    auto* p              = &current_;
    p->speed_            = pool.read(*s, Field::speed);
    p->ang_direction_    = pool.read(*s, Field::angle);
    p->acceleration_     = pool.read(*s, Field::accel);
    p->angular_velocity_ = pool.read(*s, Field::turn);
    p->max_speed_        = pool.read(*s, Field::limit);
    p->max_speed_y_      = pool.read(*s, Field::limit_y);
    pool.erase(h);
  }
  current_.resident_ = false;
  slot_              = {};
}

void MotionBody::detach(bool dying) {
  if (!domain_) return;
  if (pending_) domain_->plans.erase(motion_id_);
  pending_                    = false;
  domain_->movers[motion_id_] = nullptr;
  if (dying && Bound()) {
    domain_->motion.erase({slot_.id, slot_.generation});
    slot_              = {};
    current_.resident_ = false;
  } else release_slot();
  domain_ = nullptr;
}

void MotionBody::SetPattern(MovePattern pattern) {
  release_slot();
  current_           = pattern;
  current_.target_   = this;
  current_.resident_ = false;
  pattern_           = &current_;
  RefreshMotion();
}

void MotionBody::refresh() {
  using namespace engine::ecs;
  release_slot();
  auto* p = pattern_;
  if (!domain_ || !resident_allowed_ || !p || p->type_move_ == MovePattern::TYPE_LINE) return;
  auto kind = p->type_move_ == MovePattern::TYPE_XY ? Kind::linear : Kind::polar;
  if (p->type_move_ == MovePattern::TYPE_OTHER) {
    if (p->item_mode_ == MovePattern::MOVE_NONE) return;
    kind = Kind::item;
  }
  auto h = domain_->motion.append(
    motion_id_,
    kind,
    {posX_, posY_, p->speed_, p->ang_direction_, p->acceleration_, p->angular_velocity_, p->max_speed_, p->max_speed_y_}
  );
  slot_        = {h.id, h.generation};
  p->resident_ = true;
}

void MovePattern::SetItemMoveType(int type) {
  if (type == item_mode_) return;
  item_mode_ = type;
  if (target_ && target_->GetPattern() == this) target_->RefreshMotion();
}

void MovePattern::MoveItem(bool integrate, MotionContext const& context) {
  auto&  velocity          = parameter(Column::speed, speed_);
  auto&  direction_degrees = parameter(Column::angle, ang_direction_);
  bool   attract           = context.attracted(target_->motion_id_);
  double px                = target_->GetPositionX();
  double py                = target_->GetPositionY();
  if (item_mode_ == MOVE_TOPLAYER || attract) {
    velocity    = 8;
    auto player = context.player_position();
    if (!player || !context.player_alive()) return;
    double angle      = math::atan2(player->y - py, player->x - px);
    direction_degrees = degrees(angle);
  } else if (item_mode_ == MOVE_TOPOSITION_A) {
    double tarX = px;
    double tarY = py;

    double to_x = pos_to_.x;
    double to_y = pos_to_.y;
    velocity    = std::sqrt(square(to_x - tarX) + square(to_y - tarY)) / 16;

    double angle      = ::engine::math::atan2(to_y - tarY, to_x - tarX);
    direction_degrees = degrees(angle);
    if (frame_ == 60) {
      velocity          = 0;
      direction_degrees = 90;
      item_mode_        = MOVE_DOWN;
    }
  } else if (item_mode_ == MOVE_DOWN) {
    velocity += 3.0f / 60.0f;
    if (velocity > 2.5f) velocity = 2.5f;
    direction_degrees = 90;
  } else if (item_mode_ == MOVE_SCORE) {
    velocity          = 1;
    direction_degrees = 270;
  }

  if (!integrate) return;
  if (item_mode_ != MOVE_NONE) {
    auto const direction = engine::simd::sincos(radians(direction_degrees));
    double     sx        = velocity * direction.cosine;
    double     sy        = velocity * direction.sine;
    px                   = target_->GetPositionX() + sx;
    py                   = target_->GetPositionY() + sy;
    target_->SetPositionX(px);
    target_->SetPositionY(py);
  }

  frame_++;
  if (item_mode_ == MOVE_DOWN && !target_->Bound()) target_->RefreshMotion();
}
}  // namespace engine::stg
