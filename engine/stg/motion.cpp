module dnc.engine.stg.actor;
import std;
import dnc.engine.core.math;
import dnc.engine.simd;
import dnc.engine.sim.ecs;
import dnc.engine.sim.world;

namespace ranges = std::ranges;

namespace engine::stg {
namespace {
constexpr auto radians(double a) noexcept -> double { return a * std::numbers::pi / 180; }

constexpr auto degrees(double a) noexcept -> double { return a * 180 / std::numbers::pi; }

constexpr auto square(double x) noexcept -> double { return x * x; }
}  // namespace

MovePattern::MovePattern(MotionBody* target, int kind):
  type_move_{kind}, target_{target}, extended_{target && target->uses_extended_motion()} {
  if (kind == TYPE_XY && !extended_) max_speed_ = max_speed_y_ = std::numeric_limits<int>::max();
  if (kind == TYPE_OTHER && !extended_) {
    speed_         = 3.;
    ang_direction_ = 270.;
  }
}

auto MovePattern::set_heading(double value) -> void {
  constexpr auto circle = 2. * std::numbers::pi;
  radians_              = std::fmod(value, circle);
  if (radians_ < 0.) radians_ += circle;
  auto const unit = engine::simd::sincos(radians_);
  unit_x_         = unit.cosine;
  unit_y_         = unit.sine;
  ang_direction_  = degrees(radians_);
}

auto MovePattern::set_direction_angle(double n) -> void {
  if (extended_ && type_move_ == TYPE_ANGLE && target_ && target_->get_pattern() == this)
    return set_heading(radians(n));
  parameter(Column::angle, ang_direction_) = n;
}

auto MovePattern::velocity() const -> Position {
  if (type_move_ == TYPE_XY) {
    auto const x = resident_ ? target_->read_field(Column::speed, speed_) : speed_;
    auto const y = resident_ ? target_->read_field(Column::angle, ang_direction_) : ang_direction_;
    if (!rotated_) return {x, y};
    auto const theta  = radians(rotation_);
    auto const [s, c] = engine::simd::sincos(theta);
    return {x * c - y * s, x * s + y * c};
  }
  if (extended_ && (type_move_ == TYPE_ANGLE || type_move_ == TYPE_LINE)) return {speed_ * unit_x_, speed_ * unit_y_};
  auto const theta  = radians(get_direction_angle());
  auto const [s, c] = engine::simd::sincos(theta);
  return {speed_value() * c, speed_value() * s};
}

MotionBody::~MotionBody() { detach_motion(true); }

auto MotionBody::resize_xy(Column field, double value) -> bool {
  if (!extended_ || !pattern_ || pattern_->type_move_ != MovePattern::TYPE_XY) return false;
  auto& p = *pattern_;
  auto& x = field == Column::speed ? p.speed_ : field == Column::limit ? p.max_speed_ : p.acceleration_;
  auto& y = field == Column::speed ? p.ang_direction_ : field == Column::limit ? p.max_speed_y_ : p.angular_velocity_;
  auto const factor = value / std::hypot(x, y);
  x                *= factor;
  y                *= factor;
  return true;
}

auto MotionBody::set_speed_value(double speed) -> void {
  if (!resize_xy(Column::speed, speed)) angle_pattern()->set_speed_value(speed);
}

auto MotionBody::set_direction_angle(double angle) -> void {
  if (!extended_ || !pattern_ || pattern_->type_move_ != MovePattern::TYPE_XY)
    return angle_pattern()->set_direction_angle(angle);
  auto const theta = radians(angle);
  auto const speed = speed_value();
  auto const unit  = engine::simd::sincos(theta);
  auto const x = unit.cosine * speed, y = unit.sine * speed;
  auto const off    = radians(-pattern_->rotation_);
  auto const [s, c] = engine::simd::sincos(off);
  pattern_->set_speed_x(x * c - y * s);
  pattern_->set_speed_y(x * s + y * c);
}

auto MotionBody::set_acceleration(double value) -> void {
  if (!resize_xy(Column::accel, value)) angle_pattern()->set_acceleration(value);
}

auto MotionBody::set_max_speed(double value) -> void {
  if (!resize_xy(Column::limit, value)) angle_pattern()->set_max_speed(value);
}

auto MotionBody::set_turn(double value) -> void {
  if (extended_ && pattern_ && pattern_->type_move_ == MovePattern::TYPE_XY && pattern_->rotated_)
    pattern_->rotation_rate_ = value;
  else angle_pattern()->set_angular_velocity(value);
}

auto MotionBody::cancel_movement() -> void {
  if (!extended_) return set_pattern({this, MovePattern::TYPE_NONE});
  release_slot();
  pattern_ = nullptr;
}

auto MotionBody::attach_reserved_pattern(MovePattern pattern) -> void {
  if (!pattern_) angle_pattern();
  if (pattern.reserved_line_) {
    pattern.target_ = this;
    if (pattern.type_line_ == LineKind::speed) pattern.set_at_speed(pattern.pos_to_, pattern.pending_frames_);
    else if (pattern.type_line_ == LineKind::weight)
      pattern.set_at_wait(pattern.pos_to_, {pattern.pending_frames_, pattern.max_speed_});
    else
      pattern.set_at_frame(
        pattern.pos_to_,
        {.frames =
           ranges::clamp(std::trunc(pattern.pending_frames_), 1., static_cast<double>(std::numeric_limits<int>::max())),
         .easing = pattern.easing_ == 0 ? -1 : pattern.easing_}
      );
    pattern.reserved_line_ = false;
  }
  if (pattern.extended_angle_) {
    auto inherit = [](double& x, double y) {
      if (x == MovePattern::NO_CHANGE) x = y;
    };
    bool const angle   = pattern_->type_move_ == MovePattern::TYPE_ANGLE;
    bool const xy      = pattern_->type_move_ == MovePattern::TYPE_XY;
    auto       project = [&](Column x, double& vx, Column y, double& vy) {
      if (!xy) return 0.;
      auto const ax = pattern_->parameter(x, vx), ay = pattern_->parameter(y, vy);
      if (ax == 0. && ay == 0.) return 0.;
      auto const direction = math::atan2(ay, ax);
      return std::hypot(ax, ay) * (math::cos(direction - radians(get_direction_angle())) > 0. ? 1. : -1.);
    };
    inherit(
      pattern.acceleration_,
      angle ? pattern_->parameter(Column::accel, pattern_->acceleration_)
            : project(Column::accel, pattern_->acceleration_, Column::turn, pattern_->angular_velocity_)
    );
    inherit(pattern.angular_velocity_, angle ? pattern_->parameter(Column::turn, pattern_->angular_velocity_) : 0.);
    inherit(
      pattern.max_speed_,
      angle ? pattern_->parameter(Column::limit, pattern_->max_speed_)
            : project(Column::limit, pattern_->max_speed_, Column::limit_y, pattern_->max_speed_y_)
    );
    inherit(pattern.angular_accel_, angle ? pattern_->angular_accel_ : 0.);
    inherit(pattern.angular_limit_, angle ? pattern_->angular_limit_ : 0.);
  }
  if (pattern.type_move_ == MovePattern::TYPE_ANGLE) {
    if (pattern.speed_ == static_cast<double>(MovePattern::NO_CHANGE)) pattern.speed_ = speed_value();
    if (pattern.ang_direction_ == static_cast<double>(MovePattern::NO_CHANGE))
      pattern.ang_direction_ = get_direction_angle();
  } else if (pattern.type_move_ == MovePattern::TYPE_XY) {
    auto const xy = pattern.extended_ && pattern_->type_move_ == MovePattern::TYPE_XY;
    bool const local{pattern.rotated_ && xy && pattern_->rotated_};
    if (pattern.rotated_) {
      if (pattern.rotation_ == MovePattern::NO_CHANGE) pattern.rotation_ = local ? pattern_->rotation_ : 0.;
      if (pattern.rotation_rate_ == MovePattern::NO_CHANGE)
        pattern.rotation_rate_ = local ? pattern_->rotation_rate_ : 0.;
      if (pattern.angular_accel_ == MovePattern::NO_CHANGE)
        pattern.angular_accel_ = local ? pattern_->angular_accel_ : 0.;
      if (pattern.angular_limit_ == MovePattern::NO_CHANGE)
        pattern.angular_limit_ = local ? pattern_->angular_limit_ : -MovePattern::NO_CHANGE;
    }
    auto const [s, c] = engine::simd::sincos(radians(local ? 0. : xy ? pattern_->rotation_ : get_direction_angle()));

    struct Components {
      double& x;
      double& y;
    };

    auto inherit = [&](Components dest, Position prior) {
      auto& [x, y]                        = dest;
      auto const [previous_x, previous_y] = prior;
      if (x == MovePattern::NO_CHANGE) x = previous_x * c - previous_y * s;
      if (y == MovePattern::NO_CHANGE) y = previous_x * s + previous_y * c;
    };
    inherit(
      {.x = pattern.speed_, .y = pattern.ang_direction_},
      {.x = xy ? pattern_->parameter(Column::speed, pattern_->speed_) : speed_value(),
       .y = xy ? pattern_->parameter(Column::angle, pattern_->ang_direction_) : 0.}
    );
    if (pattern.extended_) {
      inherit(
        {.x = pattern.acceleration_, .y = pattern.angular_velocity_},
        {.x = pattern_->parameter(Column::accel, pattern_->acceleration_),
         .y = xy ? pattern_->parameter(Column::turn, pattern_->angular_velocity_) : 0.}
      );
      inherit(
        {.x = pattern.max_speed_, .y = pattern.max_speed_y_},
        {.x = pattern_->parameter(Column::limit, pattern_->max_speed_),
         .y = xy ? pattern_->parameter(Column::limit_y, pattern_->max_speed_y_) : 0.}
      );
    }
  }
  if (pattern.relative_limit_) pattern.max_speed_ += pattern.speed_;
  set_pattern(pattern);
}

auto MovePattern::parameter(Column col, double& fallback) -> double& {
  return resident_ && target_ ? target_->write_field(col, fallback) : fallback;
}

auto MovePattern::apply_movement(MotionContext const& context) -> void {
  switch (type_move_) {
  case TYPE_NONE : break;
  case TYPE_XY   : move_xy(); break;
  case TYPE_ANGLE: move_angle(context); break;
  case TYPE_LINE : move_line(); break;
  default        : move_item(true, context); break;
  }
}

auto MovePattern::activate(MotionContext const& context) -> void {
  if (relative_id_ == -1 || (relative_generation_ && !context.matches(relative_id_, relative_generation_))) return;
  if (auto p = context.resolve_position(relative_id_))
    parameter(Column::angle, ang_direction_) +=
      degrees(math::atan2(p->y - target_->get_position_y(), p->x - target_->get_position_x()));
}

auto MovePattern::move_angle(MotionContext const& context) -> void {
  auto& local_speed            = parameter(Column::speed, speed_);
  auto& local_ang_direction    = parameter(Column::angle, ang_direction_);
  auto& local_acceleration     = parameter(Column::accel, acceleration_);
  auto& local_angular_velocity = parameter(Column::turn, angular_velocity_);
  auto& local_max_speed        = parameter(Column::limit, max_speed_);
  if (frame_work_ == 0) activate(context);

  if (local_acceleration != 0) {
    local_speed += local_acceleration;
    if (local_max_speed != -NO_CHANGE) {
      if (local_acceleration > 0) local_speed = ranges::min(local_speed, local_max_speed);
      if (local_acceleration < 0) local_speed = ranges::max(local_speed, local_max_speed);
    }
  }
  if (angular_accel_ != 0) {
    local_angular_velocity += angular_accel_;
    if (angular_limit_ != -NO_CHANGE)
      local_angular_velocity = angular_accel_ > 0 ? ranges::min(local_angular_velocity, angular_limit_)
                                                  : ranges::max(local_angular_velocity, angular_limit_);
  }
  if (extended_) {
    auto const angle = frame_work_ == 0 && relative_id_ != -1 ? radians(ang_direction_) : radians_;
    if (local_angular_velocity != 0. || (frame_work_ == 0 && relative_id_ != -1))
      set_heading(angle + radians(local_angular_velocity));
    target_->set_position_x(std::fma(local_speed, unit_x_, target_->get_position_x()));
    target_->set_position_y(std::fma(local_speed, unit_y_, target_->get_position_y()));
    ++frame_work_;
    return;
  }
  if (local_angular_velocity != 0) { local_ang_direction += local_angular_velocity; }

  double ang        = radians(local_ang_direction);
  auto const [s, c] = engine::simd::sincos(ang);
  double sx         = local_speed * c;
  double sy         = local_speed * s;
  double px         = target_->get_position_x() + sx;
  double py         = target_->get_position_y() + sy;

  target_->set_position_x(px);
  target_->set_position_y(py);

  frame_work_++;
}

auto MovePattern::move_xy() -> void {
  auto& local_speed_x        = parameter(Column::speed, speed_);
  auto& local_speed_y        = parameter(Column::angle, ang_direction_);
  auto& local_acceleration_x = parameter(Column::accel, acceleration_);
  auto& local_acceleration_y = parameter(Column::turn, angular_velocity_);
  auto& local_max_speed_x    = parameter(Column::limit, max_speed_);
  auto& local_max_speed_y    = parameter(Column::limit_y, max_speed_y_);

  if (local_acceleration_x != 0) {
    local_speed_x += local_acceleration_x;
    if (local_max_speed_x != -NO_CHANGE && local_acceleration_x > 0)
      local_speed_x = ranges::min(local_speed_x, local_max_speed_x);
    if (local_max_speed_x != -NO_CHANGE && local_acceleration_x < 0)
      local_speed_x = ranges::max(local_speed_x, local_max_speed_x);
  }
  if (local_acceleration_y != 0) {
    local_speed_y += local_acceleration_y;
    if (local_max_speed_y != -NO_CHANGE && local_acceleration_y > 0)
      local_speed_y = ranges::min(local_speed_y, local_max_speed_y);
    if (local_max_speed_y != -NO_CHANGE && local_acceleration_y < 0)
      local_speed_y = ranges::max(local_speed_y, local_max_speed_y);
  }

  if (angular_accel_ != 0.) {
    rotation_rate_ += angular_accel_;
    if (angular_limit_ != -NO_CHANGE)
      rotation_rate_ =
        angular_accel_ > 0. ? ranges::min(rotation_rate_, angular_limit_) : ranges::max(rotation_rate_, angular_limit_);
  }
  rotation_ += rotation_rate_;
  double dx = local_speed_x, dy = local_speed_y;
  if (rotation_ != 0) {
    auto const [s, c] = engine::simd::sincos(radians(rotation_));
    dx                = c * local_speed_x - s * local_speed_y;
    dy                = s * local_speed_x + c * local_speed_y;
  }
  double px = target_->get_position_x() + dx;
  double py = target_->get_position_y() + dy;

  target_->set_position_x(px);
  target_->set_position_y(py);

  frame_work_++;
}

auto MovePattern::speed_value() const -> double {
  if (type_move_ == TYPE_OTHER) return 0.;
  auto x = resident_ ? target_->read_field(Column::speed, speed_) : speed_;
  if (type_move_ != TYPE_XY) return x;
  auto y = resident_ ? target_->read_field(Column::angle, ang_direction_) : ang_direction_;
  return extended_ ? std::hypot(x, y) : std::sqrt(x * x + y * y);
}

auto MovePattern::get_direction_angle() const -> double {
  if (type_move_ == TYPE_OTHER) return 0.;
  auto y = resident_ ? target_->read_field(Column::angle, ang_direction_) : ang_direction_;
  if (type_move_ != TYPE_XY) return y;
  auto x = resident_ ? target_->read_field(Column::speed, speed_) : speed_;
  if (extended_) {
    if (x != 0. || y != 0.) last_angle_ = degrees(std::atan2(y, x) + radians(rotation_));
    return last_angle_;
  }
  return degrees(::engine::math::atan2(y, x)) + rotation_;
}

auto MovePattern::line_derivative(double t) const -> double {
  switch (easing_) {
  case 1 : return 6 * t * (1 - t);
  case 2 : return 30 * t * t * (1 - t) * (1 - t);
  case 3 : return 2 * t;
  case 4 : return 2 * (1 - t);
  default: return 1;
  }
}

auto MovePattern::move_line() -> void {
  if (extended_ && type_line_ == LineKind::speed) {
    if (frame_stop_ <= 0) {
      speed_ = 0.;
      return;
    }
    --frame_stop_;
    target_->set_position_x(std::fma(speed_, unit_x_, target_->get_position_x()));
    target_->set_position_y(std::fma(speed_, unit_y_, target_->get_position_y()));
    return;
  }
  if (type_line_ == LineKind::frame && easing_ != 0 && duration_ > 0) {
    if (frame_stop_ <= 0) {
      speed_ = 0;
      return;
    }
    double t = static_cast<double>(duration_ - --frame_stop_) / duration_;
    speed_   = line_derivative(t) * speed_rate_;
    t        = ecs::line_fraction(easing_, t);
    auto x = pos_to_.x + (to_x_ - pos_to_.x) * t, y = pos_to_.y + (to_y_ - pos_to_.y) * t;
    target_->set_position_x(x);
    target_->set_position_y(y);
    return;
  }
  if (type_line_ == LineKind::speed || type_line_ == LineKind::frame) {
    double ang        = radians(ang_direction_);
    auto const [s, c] = engine::simd::sincos(ang);
    double sx         = speed_ * c;
    double sy         = speed_ * s;
    double px         = target_->get_position_x() + sx;
    double py         = target_->get_position_y() + sy;

    target_->set_position_x(px);
    target_->set_position_y(py);
    frame_stop_--;
    if (frame_stop_ <= 0) {
      type_line_ = LineKind::none;
      speed_     = 0;
    }
  } else if (type_line_ == LineKind::weight) {
    double nx   = target_->get_position_x();
    double ny   = target_->get_position_y();
    double dist = std::sqrt(square(to_x_ - nx) + square(to_y_ - ny));
    if (extended_) {
      if (remaining_ < .1) {
        target_->set_position_x(to_x_);
        target_->set_position_y(to_y_);
        speed_ = 0;
      } else {
        speed_      = ranges::min(remaining_ / weight_, max_speed_);
        remaining_ -= speed_;
        target_->set_position_x(std::fma(speed_, unit_x_, nx));
        target_->set_position_y(std::fma(speed_, unit_y_, ny));
      }
      return;
    }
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
      double px         = target_->get_position_x() + sx;
      double py         = target_->get_position_y() + sy;
      target_->set_position_x(px);
      target_->set_position_y(py);
    }
  }
}

auto MovePattern::set_at_speed(Position destination, double speed) -> void {
  auto const [tx, ty] = destination;
  if (!target_ || !std::isfinite(tx) || !std::isfinite(ty)) {
    type_line_ = LineKind::none;
    speed_     = 0;
    return;
  }
  type_line_  = LineKind::speed;
  to_x_       = tx;
  to_y_       = ty;
  double nx   = target_->get_position_x();
  double ny   = target_->get_position_y();
  double dist = extended_ ? std::hypot(tx - nx, ty - ny) : std::sqrt(square(tx - nx) + square(ty - ny));
  if (extended_ && dist > 0.) {
    unit_x_ = (tx - nx) / dist;
    unit_y_ = (ty - ny) / dist;
  }
  double frames = speed > 0 && std::isfinite(speed) ? dist / speed : -1.;
  if (!(frames >= 0 && frames < static_cast<double>(std::numeric_limits<int>::max()) + 1)) {
    type_line_ = LineKind::none;
    speed_     = 0;
    return;
  }
  speed_         = speed;
  ang_direction_ = degrees(::engine::math::atan2(ty - ny, tx - nx));
  frame_stop_    = static_cast<int>(frames);
  if (extended_) {
    frame_stop_ = static_cast<int>(ranges::min(frames + .001, static_cast<double>(std::numeric_limits<int>::max())));
    speed_      = frame_stop_ ? dist / frame_stop_ : 0.;
  }
}

auto MovePattern::set_at_frame(Position destination, Timing timing) -> void {
  auto const [frame, easing] = timing;
  auto const [tx, ty]        = destination;
  if (!target_ || !std::isfinite(tx) || !std::isfinite(ty)) {
    type_line_ = LineKind::none;
    speed_     = 0;
    return;
  }
  type_line_  = LineKind::frame;
  to_x_       = tx;
  to_y_       = ty;
  double nx   = target_->get_position_x();
  double ny   = target_->get_position_y();
  double dist = extended_ ? std::hypot(tx - nx, ty - ny) : std::sqrt(square(tx - nx) + square(ty - ny));
  if (extended_ && dist > 0.) {
    unit_x_ = (tx - nx) / dist;
    unit_y_ = (ty - ny) / dist;
  }
  speed_ = frame > 0 && frame < static_cast<double>(std::numeric_limits<int>::max()) + 1 ? dist / frame : -1.;
  if (!(speed_ >= 0) || !std::isfinite(speed_)) {
    type_line_ = LineKind::none;
    speed_     = 0;
    return;
  }
  ang_direction_ = degrees(::engine::math::atan2(ty - ny, tx - nx));
  frame_stop_    = static_cast<int>(frame);
  easing_        = easing;
  duration_      = frame_stop_;
  if (extended_ && !easing_) easing_ = -1;
  if (easing_ != 0) {
    pos_to_     = {nx, ny};
    speed_rate_ = speed_;
    speed_      = line_derivative(0) * speed_rate_;
  }
}

auto MovePattern::set_at_wait(Position destination, Approach approach) -> void {
  auto const [tx, ty]            = destination;
  auto const [weight, max_speed] = approach;
  if (!target_ || !std::isfinite(tx) || !std::isfinite(ty)) {
    type_line_ = LineKind::none;
    speed_     = 0;
    return;
  }
  type_line_ = LineKind::weight;
  to_x_      = tx;
  to_y_      = ty;
  if (!(weight > 0) || !std::isfinite(weight) || !std::isfinite(max_speed)) {
    type_line_ = LineKind::none;
    speed_     = 0;
    return;
  }
  weight_    = weight;
  max_speed_ = max_speed;
  double nx  = target_->get_position_x();
  double ny  = target_->get_position_y();
  if (extended_) {
    remaining_ = std::hypot(tx - nx, ty - ny);
    if (!std::isfinite(remaining_)) {
      type_line_ = LineKind::none;
      speed_     = 0;
      return;
    }
    unit_x_ = remaining_ != 0. ? (tx - nx) / remaining_ : 0;
    unit_y_ = remaining_ != 0. ? (ty - ny) / remaining_ : 0;
  }
  speed_         = max_speed_;
  ang_direction_ = degrees(::engine::math::atan2(ty - ny, tx - nx));
}

MotionBody::MotionBody(MotionBody&& other) noexcept: MotionBody() { *this = std::move(other); }

auto MotionBody::operator=(MotionBody&& other) noexcept -> MotionBody& {
  if (this == &other) return *this;
  detach_motion(true);
  slot_             = std::exchange(other.slot_, Address{});
  pos_x_            = other.pos_x_;
  pos_y_            = other.pos_y_;
  frame_pattern_    = other.frame_pattern_;
  extended_         = other.extended_;
  frame_move_       = other.frame_move_;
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

auto MotionBody::copy_motion(MotionBody const& source) -> void {
  if (this == &source) return;
  release_slot();
  if (pending_) domain_->plans.erase(motion_id_);
  pos_x_         = source.get_position_x();
  pos_y_         = source.get_position_y();
  frame_pattern_ = source.frame_pattern_;
  frame_move_    = source.frame_move_;
  extended_      = source.extended_;
  auto retarget  = [this](MovePattern& pattern) {
    pattern.target_   = this;
    pattern.resident_ = false;
  };
  current_ = source.current_;
  pattern_ = source.pattern_ ? &current_ : nullptr;
  retarget(current_);
  if (source.is_bound_to_slot()) {
    auto& p             = current_;
    p.speed_            = source.read_field(Column::speed, p.speed_);
    p.ang_direction_    = source.read_field(Column::angle, p.ang_direction_);
    p.acceleration_     = source.read_field(Column::accel, p.acceleration_);
    p.angular_velocity_ = source.read_field(Column::turn, p.angular_velocity_);
    p.max_speed_        = source.read_field(Column::limit, p.max_speed_);
    p.max_speed_y_      = source.read_field(Column::limit_y, p.max_speed_y_);
  }
  pending_ = source.pending_ && domain_ && domain_ == source.domain_;
  if (pending_) domain_->plans.copy_pending(source.motion_id_, motion_id_, retarget);
  refresh();
}

auto MotionBody::bind(MotionWorld& store, unsigned id, bool integrate) -> void {
  detach_motion();
  if (id >= store.movers.size()) store.movers.resize(std::size_t{id} + 1);
  if (auto* prior = store.movers[id]) prior->detach_motion();
  store.movers[id]  = this;
  motion_id_        = id;
  domain_           = &store;
  resident_allowed_ = integrate;
  refresh_motion();
}

auto MotionBody::plan_due() const -> bool {
  return pending_ && domain_->plans.due(motion_id_, {.frame = static_cast<int>(frame_pattern_), .extended = extended_});
}

auto MotionBody::add_pattern(int delay, MovePattern pattern, bool force) -> void {
  extended_        |= pattern.extended_;
  pattern.extended_ = extended_;
  if (!delay && !force) {
    attach_reserved_pattern(pattern);
    return;
  }
  if (!domain_) return;
  domain_->plans.schedule(
    motion_id_,
    static_cast<int>(static_cast<unsigned>(frame_pattern_) + static_cast<unsigned>(delay)),
    pattern,
    pattern.extended_
  );
  pending_ = true;
}

auto MotionBody::valid_motion() const noexcept -> bool {
  if (extended_ || !pattern_) return true;
  // A classic invalid velocity must not poison the last position. A later setter can repair it.
  auto const& p = *pattern_;
  if (is_bound_to_slot() && p.resident_) {
    auto const& pool = domain_->motion;
    auto const* slot = pool.slot({slot_.id, slot_.generation});
    if (!slot) return false;
    for (auto column: {Column::speed, Column::angle, Column::accel, Column::turn, Column::limit, Column::limit_y})
      if (!std::isfinite(pool.read(*slot, static_cast<ecs::Field>(column)))) return false;
    return true;
  }
  return std::isfinite(p.speed_)
      && std::isfinite(p.ang_direction_)
      && std::isfinite(p.acceleration_)
      && std::isfinite(p.angular_velocity_)
      && std::isfinite(p.max_speed_)
      && std::isfinite(p.max_speed_y_);
}

auto MotionBody::preview(MotionInput input, ecs::MotionSnapshot* pose) const noexcept
  -> std::expected<Position, PreviewError> {
  // copy_motion materializes resident double lanes. The detached destination has no arena,
  // plan store, event sink or ECS slot. Only the local pattern may mutate this value.
  if (!valid_motion()) return std::unexpected(PreviewError::invalid);
  MotionBody value;
  value.copy_motion(*this);
  if (pending_ && (pattern_ || extended_)) {
    // Bound FIFO inspection to one cache line of plan references per object.
    constexpr auto plan_limit = 64uz / sizeof(MovePattern const*);
    auto           count      = 0uz;
    auto           error      = PreviewError::capacity;
    if (!domain_->plans.inspect_due(
          motion_id_, {.frame = static_cast<int>(frame_pattern_), .extended = extended_}, [&](MovePattern next) {
      if (++count > plan_limit) return false;
      if (extended_ && next.id_shot_data_ != MovePattern::NO_CHANGE) {
        error = PreviewError::image;
        return false;
      }
      next.target_   = &value;
      next.resident_ = false;
      value.attach_reserved_pattern(next);
      return true;
    }
        ))
      return std::unexpected(error);
  }
  if (auto* pattern = value.pattern_) {
    if (pattern->relative_pending()) return std::unexpected(PreviewError::relative);
    if (pattern->type_code() == MovePattern::TYPE_OTHER && (!input.item_known || (input.player_alive && !input.player)))
      return std::unexpected(PreviewError::input);
    if (!value.valid_motion()) return std::unexpected(PreviewError::invalid);
    pattern->apply_movement({.player_position = [&] { return input.player; }, .player_alive = [&] {
      return input.player_alive;
    }, .attracted = [&](unsigned) { return input.attracted; }, .extended = extended_});
  }
  if (!std::isfinite(value.pos_x_) || !std::isfinite(value.pos_y_)) return std::unexpected(PreviewError::invalid);
  if (pose) {
    pose->planned = plan_due();
    if (
      pattern_
      && !pose->planned
      && pattern_->type_code() == MovePattern::TYPE_LINE
      && pattern_->type_line_ == LineKind::frame
      && pattern_->frame_stop_ > 0
      && pattern_->duration_ > 0
    ) {
      pose->duration = pattern_->duration_;
      pose->frame    = pose->duration - pattern_->frame_stop_;
      pose->easing   = pattern_->easing_;
    }
    if (pose->native_spin) pose->omega += radians(value.get_direction_angle() - get_direction_angle());
  }
  return Position{value.pos_x_, value.pos_y_};
}

auto MotionBody::step(MotionContext const& context) -> void {
  if (extended_) ++frame_move_;
  if (!pattern_ && (!extended_ || !pending_)) return;
  while (plan_due()) {
    auto next = domain_->plans.take(motion_id_, static_cast<int>(frame_pattern_), extended_);
    pending_  = domain_->plans.pending(motion_id_);
    if (next) {
      attach_reserved_pattern(*next);
      if (extended_ && next->id_shot_data_ != MovePattern::NO_CHANGE) context.image(next->id_shot_data_);
    }
  }
  if (!pattern_) angle_pattern();
  if (valid_motion()) pattern_->apply_movement(context);
  ++frame_pattern_;
}

auto MotionBody::read_field(Column column, double fallback) const noexcept -> double {
  if (is_bound_to_slot()) {
    auto const& pool = domain_->motion;
    if (auto const* s = pool.slot({slot_.id, slot_.generation})) return pool.read(*s, static_cast<ecs::Field>(column));
  }
  return fallback;
}

auto MotionBody::write_field(Column column, double& fallback) -> double& {
  if (is_bound_to_slot()) {
    auto& pool = domain_->motion;
    if (auto const* s = pool.slot({slot_.id, slot_.generation})) return pool.field(*s, static_cast<ecs::Field>(column));
  }
  return fallback;
}

auto MotionBody::release_slot() -> void {
  if (!is_bound_to_slot()) return;
  auto&               pool = domain_->motion;
  engine::ecs::Handle h{slot_.id, slot_.generation};
  if (auto* s = pool.slot(h)) {
    using engine::ecs::Field;
    pos_x_               = pool.read(*s, Field::x);
    pos_y_               = pool.read(*s, Field::y);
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

auto MotionBody::detach(bool dying) -> void {
  if (!domain_) return;
  if (pending_) domain_->plans.erase(motion_id_);
  pending_                    = false;
  domain_->movers[motion_id_] = nullptr;
  if (dying && is_bound_to_slot()) {
    domain_->motion.erase({slot_.id, slot_.generation});
    slot_              = {};
    current_.resident_ = false;
  } else release_slot();
  domain_ = nullptr;
}

auto MotionBody::set_pattern(MovePattern pattern) -> void {
  release_slot();
  current_           = pattern;
  current_.target_   = this;
  current_.resident_ = false;
  pattern_           = &current_;
  extended_         |= pattern.extended_;
  current_.extended_ = extended_;
  if (extended_ && current_.type_move_ == MovePattern::TYPE_ANGLE)
    current_.set_heading(radians(current_.ang_direction_));
  refresh_motion();
}

auto MotionBody::refresh() -> void {
  release_slot();
  auto* p = pattern_;
  if (
    extended_
    || !domain_
    || !resident_allowed_
    || !p
    || p->type_move_ == MovePattern::TYPE_LINE
    || p->extended_angle_
    || p->rotated_
    || p->type_move_ == MovePattern::TYPE_NONE
  )
    return;
  auto kind = p->type_move_ == MovePattern::TYPE_XY ? engine::ecs::Kind::linear : engine::ecs::Kind::polar;
  if (p->type_move_ == MovePattern::TYPE_OTHER) {
    if (p->item_mode_ == MovePattern::MOVE_NONE) return;
    kind = engine::ecs::Kind::item;
  }
  auto h = domain_->motion.append(
    motion_id_,
    kind,
    {pos_x_,
     pos_y_,
     p->speed_,
     p->ang_direction_,
     p->acceleration_,
     p->angular_velocity_,
     p->max_speed_,
     p->max_speed_y_}
  );
  slot_        = {h.id, h.generation};
  p->resident_ = true;
}

auto MovePattern::set_item_move_type(int type) -> void {
  if (type == item_mode_) return;
  item_mode_ = type;
  if (target_ && target_->get_pattern() == this) target_->refresh_motion();
}

auto MovePattern::move_item(bool integrate, MotionContext const& context) -> void {
  auto&      velocity          = parameter(Column::speed, speed_);
  auto&      direction_degrees = parameter(Column::angle, ang_direction_);
  bool       attract           = context.attracted(target_->motion_id_);
  double     px                = target_->get_position_x();
  double     py                = target_->get_position_y();
  bool const follow            = item_mode_ == MOVE_TOPLAYER || attract;
  auto       player            = follow && context.player_alive() ? context.player_position() : MotionContext::Point{};
  if ((follow || (homing_ && !context.player_alive())) && !player) {
    item_mode_ = MOVE_DOWN;
    velocity   = 0;
  }
  if (player) {
    velocity          = context.extended ? (frame_ ? velocity : 6.) + .075 : 8.;
    auto angle        = math::atan2(player->y - py, player->x - px);
    direction_degrees = degrees(angle);
    auto const unit   = engine::simd::sincos(angle);
    unit_x_           = unit.cosine;
    unit_y_           = unit.sine;
  } else if (item_mode_ == MOVE_TOPOSITION_A) {
    auto const dx = pos_to_.x - px, dy = pos_to_.y - py;
    velocity = (context.extended ? std::hypot(dx, dy) : std::sqrt(square(dx) + square(dy))) / 16.;
    if (!context.extended || !frame_) {
      auto angle        = math::atan2(dy, dx);
      direction_degrees = degrees(angle);
      auto const unit   = engine::simd::sincos(angle);
      unit_x_           = unit.cosine;
      unit_y_           = unit.sine;
    }
    if (frame_ == 60) {
      velocity          = 0;
      direction_degrees = 90;
      item_mode_        = MOVE_DOWN;
      unit_x_           = 0;
      unit_y_           = 1;
    }
  } else if (item_mode_ == MOVE_DOWN) {
    auto const gravity = context.extended ? 3. / 60. : static_cast<double>(3.f / 60.f);
    velocity           = ranges::min(2.5, velocity + gravity);
    direction_degrees  = 90;
    unit_x_            = 0;
    unit_y_            = 1;
  } else if (item_mode_ == MOVE_SCORE) {
    velocity          = 1;
    direction_degrees = 270;
    unit_x_           = 0;
    unit_y_           = -1;
  }
  homing_ = player.has_value();

  if (!integrate) return;
  if (item_mode_ != MOVE_NONE) {
    auto const direction = context.extended ? engine::simd::Pair{.sine = unit_y_, .cosine = unit_x_}
                                            : engine::simd::sincos(radians(direction_degrees));
    double     sx        = velocity * direction.cosine;
    double     sy        = velocity * direction.sine;
    px                   = target_->get_position_x() + sx;
    py                   = target_->get_position_y() + sy;
    target_->set_position_x(px);
    target_->set_position_y(py);
  }

  frame_++;
  if (item_mode_ == MOVE_DOWN && !target_->is_bound_to_slot()) target_->refresh_motion();
}
}  // namespace engine::stg
