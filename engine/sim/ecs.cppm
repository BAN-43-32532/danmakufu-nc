export module dnc.engine.sim.ecs;
import std;
export import dnc.engine.simd;
export import dnc.engine.core.job;

// --- merged from engine/ecs/ecs.cppm ---

export namespace engine::ecs {
using Id = std::uint32_t;
enum class Kind : std::uint8_t { vacant, linear, polar, delay, fade, item };

struct Handle {
  Id   id, generation;
  auto operator==(Handle const&) const -> bool = default;
};

static_assert(sizeof(Handle) == 8);

// Anchors never own live ECS rows. A manager address is an opaque cookie scoped by epoch.
struct PoseKey {
  std::uintptr_t manager{};
  std::uint64_t  epoch{};
  Handle         object{};
  std::uint32_t  primitive{}, sequence{};
  auto           operator==(PoseKey const&) const noexcept -> bool = default;
};

struct Point {
  double x{}, y{};

  [[nodiscard]] constexpr auto operator+(Point p) const noexcept -> Point { return {x + p.x, y + p.y}; }

  [[nodiscard]] constexpr auto operator-(Point p) const noexcept -> Point { return {x - p.x, y - p.y}; }

  [[nodiscard]] constexpr auto operator*(double s) const noexcept -> Point { return {x * s, y * s}; }

  [[nodiscard]] constexpr auto dot(Point p) const noexcept -> double { return x * p.x + y * p.y; }

  [[nodiscard]] constexpr auto cross(Point p) const noexcept -> double { return x * p.y - y * p.x; }

  [[nodiscard]] auto finite() const noexcept -> bool { return std::isfinite(x) && std::isfinite(y); }
};

struct Pose {
  Point  center{};
  double angle{}, scale_x{1}, scale_y{scale_x};

  [[nodiscard]] auto transform(Point p) const noexcept -> Point {
    auto const c = std::cos(angle), s = std::sin(angle);
    p = {p.x * scale_x, p.y * scale_y};
    return center + Point{c * p.x - s * p.y, s * p.x + c * p.y};
  }
};

struct PoseNode {
  static constexpr auto root = std::numeric_limits<std::size_t>::max();
  PoseKey               key{}, parent_key{};
  Pose                  first{}, last{};
  std::size_t           parent{root};
  std::optional<double> omega{};
};

[[nodiscard]] inline auto arc(double a) noexcept -> double { return std::remainder(a, 2. * std::numbers::pi); }

[[nodiscard]] inline auto interpolate_scale(double a, double b, double u) noexcept -> double {
  if (a == b || !(a * b > 0)) return a;
  return a * std::pow(b / a, u);
}

struct PoseDelta {
  Point  offset{};
  double angle{}, sx{1}, sy{1};
};

// Parent-before-child order is the topological certificate. Lagged reads use a distinct node
// with the parent version captured at the read, identified by its sequence.
[[nodiscard]] inline auto compose(std::span<PoseNode const> nodes, std::span<Pose> out, double u) noexcept -> bool {
  if (out.size() < nodes.size() || !(u >= 0 && u <= 1)) return false;
  for (auto i = 0uz; i < nodes.size(); ++i) {
    auto const& n = nodes[i];
    auto&       p = out[i];
    p             = {
      n.first.center + (n.last.center - n.first.center) * u,
      n.first.angle + n.omega.value_or(arc(n.last.angle - n.first.angle)) * u,
      interpolate_scale(n.first.scale_x, n.last.scale_x, u),
      interpolate_scale(n.first.scale_y, n.last.scale_y, u)
    };
    if (n.parent != PoseNode::root) {
      if (n.parent >= i || nodes[n.parent].key != n.parent_key || n.key.epoch != n.parent_key.epoch) return false;
      auto const& parent = out[n.parent];
      p.center           = parent.transform(p.center);
      p.angle           += parent.angle;
      p.scale_x         *= parent.scale_x;
      p.scale_y         *= parent.scale_y;
    }
    if (!p.center.finite() || !std::isfinite(p.angle) || !std::isfinite(p.scale_x) || !std::isfinite(p.scale_y))
      return false;
  }
  return true;
}

// Least-squares 2D similarity in complex coordinates. Remove the fitted rotation and
// scale before blending residuals to keep rotating rings from contracting along chords.
struct Similarity {
  Point  start{}, end{};
  double angle{}, scale{};

  [[nodiscard]] static auto fit(std::span<Point const> a, std::span<Point const> b) noexcept
    -> std::optional<Similarity> {
    if (a.size() != b.size() || a.empty()) return {};
    Point x{}, y{};
    for (auto i = 0uz; i < a.size(); ++i) {
      x = x + a[i];
      y = y + b[i];
    }
    auto const inverse = 1. / static_cast<double>(a.size());
    x                  = x * inverse;
    y                  = y * inverse;
    auto dot = 0., cross = 0., norm = 0.;
    for (auto i = 0uz; i < a.size(); ++i) {
      auto const p = a[i] - x, q = b[i] - y;
      dot   += p.dot(q);
      cross += p.cross(q);
      norm  += p.dot(p);
    }
    if (!(norm > 0)) return {};
    auto const r = std::hypot(dot, cross) / norm;
    if (!(r > 0 && std::isfinite(r))) return {};
    return Similarity{x, y, std::atan2(cross, dot), r};
  }

  [[nodiscard]] auto at(Point a, Point b, double u) const noexcept -> Point {
    if (u == 0) return a;
    if (u == 1) return b;
    // Below sqrt(epsilon), subtracting the distant fixed point loses half the mantissa.
    constexpr auto eps = 0x1p-26;
    if (std::abs(angle) <= eps && std::abs(scale - 1.) <= eps) return a + (b - a) * u;
    auto const delta    = end - start;
    auto const z        = Point{1. - scale * std::cos(angle), scale * std::sin(angle)};
    auto const center   = start + Point{z.x * delta.x - z.y * delta.y, z.y * delta.x + z.x * delta.y} * (1. / z.dot(z));
    auto const residual = Pose{{}, -angle, 1. / scale}.transform(b - end) - (a - start);
    return Pose{center, u * angle, std::pow(scale, u)}.transform(a - center + residual * u);
  }
};

enum class TrackRole : std::uint8_t { visual, player, enemy, enemy_shot, player_shot, item };

// Polynomial definitions shared by logical motion and fractional presentation.
[[nodiscard]] constexpr auto line_fraction(int kind, double t) noexcept -> double {
  switch (kind) {
  case 1 : return t * t * (3. - 2. * t);
  case 2 : return t * t * t * (10. + t * (6. * t - 15.));
  case 3 : return t * t;
  case 4 : return t * (2. - t);
  default: return t;
  }
}

struct MotionSnapshot {
  PoseKey   key{};
  Point     from{}, to{};
  double    radius{};
  TrackRole role{TrackRole::visual};
  bool      hold{}, lethal{}, snap{};
  Point     vel_from{}, vel_to{}, pivot{};
  double    angle{}, scale_x{1}, scale_y{1}, omega{}, ratio_x{1}, ratio_y{1}, padding{};
  int       easing{}, frame{}, duration{}, parent{-1};
  unsigned  cohort{};
  bool      smooth{}, planned{}, native_spin{};

  auto tangents(Point incoming) noexcept -> void {
    auto const d = to - from;
    // A stop, reversal or scheduled change starts a new linear piece.
    smooth       = !hold && !planned && !easing && incoming.dot(d) > 0 && (incoming.x != d.x || incoming.y != d.y);
    vel_from     = smooth ? incoming : d;
    vel_to       = d;
  }

  [[nodiscard]] auto deviation() const noexcept -> double {
    if (hold) return 0.;
    auto const d = to - from;
    if (easing) return std::hypot(d.x, d.y);
    if (!smooth) return padding;
    auto const a = vel_from - d, b = vel_to - d;
    // Subtract the linear chord's Bezier controls. End controls vanish.
    return std::ranges::max(std::hypot(a.x, a.y), std::hypot(b.x, b.y)) / 3.;
  }

  auto freeze() noexcept -> void {
    hold = true;
    to   = from;
  }

  [[nodiscard]] auto at(double u) const noexcept -> Point {
    if (hold || u == 0.) return from;
    if (u == 1.) return to;
    auto const d = to - from;
    if (easing && duration > 0) {
      auto const t     = [&](double phase) { return line_fraction(easing, (frame + phase) / duration); };
      auto const start = t(0.), span = t(1.) - start;
      if (span > 0.) u = std::ranges::clamp((t(u) - start) / span, 0., 1.);
    } else if (smooth) {
      auto const cubic = vel_from + vel_to - d * 2., quadratic = d * 3. - vel_from * 2. - vel_to;
      return from + (vel_from + (quadratic + cubic * u) * u) * u;
    }
    return from + d * u;
  }
};

// A history sample is reusable only across consecutive logical frames with the same draw owner.
struct MotionHistory {
  PoseKey              key{};
  std::uint64_t        tick{};
  std::array<Point, 4> points{};
  Pose                 last{};
  PoseDelta            delta{};
  std::size_t          track{};
  std::size_t          count{};

  [[nodiscard]] auto push(MotionSnapshot const& pose, std::uint64_t anchor) noexcept -> std::optional<Point> {
    if (key != pose.key || tick + 1 != anchor) count = 0;
    key  = pose.key;
    tick = anchor;
    std::ranges::move(std::span{points}.subspan(1), points.begin());
    points.back() = pose.from;
    count         = std::ranges::min(count + 1, points.size());
    last          = {pose.from, pose.angle, pose.scale_x, pose.scale_y};
    if (count != points.size()) return {};
    auto const v0 = points[1] - points[0], v1 = points[2] - points[1], v2 = points[3] - points[2];
    auto const a = v2 - v1, jerk = a - (v1 - v0);
    auto const speed     = std::hypot(v2.x, v2.y);
    // Reserve half the collision radius for a curve's sagitta and one quarter of a step
    // for variation in acceleration. Never bridge a stop, reversal or topology change.
    // Visual-only tracks use one raster pixel as the error budget.
    auto const radius    = pose.radius > 0. ? pose.radius : 1.;
    auto const tolerance = std::ranges::min(.5 * radius, .25 * speed);
    if (speed == 0.) return pose.from;
    if (
      v1.dot(v2) <= 0
      || v0.dot(v1) <= 0
      || std::hypot(jerk.x, jerk.y) > tolerance
      || std::abs(v1.cross(v2)) > speed * tolerance
      || std::hypot(a.x, a.y) > radius
    )
      return {};
    auto const next = pose.from + v2 + a;
    return next.finite() ? std::optional{next} : std::nullopt;
  }
};

[[nodiscard]] inline auto clear_segment(Point q, Point d, double radius) noexcept -> bool {
  if (!q.finite() || !d.finite() || !(radius >= 0 && std::isfinite(radius))) return false;
  auto const end = q + d;
  if (
    std::ranges::min(q.x, end.x) > radius
    || std::ranges::max(q.x, end.x) < -radius
    || std::ranges::min(q.y, end.y) > radius
    || std::ranges::max(q.y, end.y) < -radius
  )
    return true;
  auto const n = d.dot(d);
  if (!std::isfinite(n)) return false;
  auto const p = q + d * (n > 0 ? std::ranges::clamp(-q.dot(d) / n, 0., 1.) : 0.);
  return p.dot(p) > radius * radius;
}

[[nodiscard]] inline auto safe(MotionSnapshot const& player, MotionSnapshot const& shot, double radius) noexcept
  -> bool {
  auto const q = shot.from - player.from;
  return clear_segment(q, (shot.to - player.to) - q, radius + player.deviation() + shot.deviation());
}

// A changing segment is enclosed by the initial capsule inflated by the larger
// relative endpoint displacement. This bound includes every intermediate normal.
[[nodiscard]] inline auto safe_beam(
  MotionSnapshot const&           player,
  std::span<MotionSnapshot const> nodes,
  std::span<PoseKey const>        successor,
  double                          radius
) noexcept -> bool {
  if (nodes.size() < 2 || nodes.size() != successor.size() || !(radius >= 0)) return false;
  for (auto i = 0uz; i < nodes.size(); ++i) {
    if (nodes[i].key != successor[i] || !nodes[i].to.finite()) return false;
    if (!i) continue;
    auto const drift = [&](MotionSnapshot const& n) {
      auto const d = (n.to - player.to) - (n.from - player.from);
      return std::hypot(d.x, d.y);
    };
    auto const& a = nodes[i - 1];
    auto const& b = nodes[i];
    if (!clear_segment(a.from - player.from, b.from - a.from, radius + std::ranges::max(drift(a), drift(b))))
      return false;
  }
  return true;
}

enum class Field : std::uint8_t { x, y, speed, angle, accel, turn, limit, limit_y };

struct HandleSlot {
  Id generation : 24 {};
  Id tag        : 8 {};

  [[nodiscard]] auto kind() const noexcept -> Kind { return static_cast<Kind>(tag); }

  Id location{};
};

static_assert(sizeof(HandleSlot) == 8);

class Registry {
  std::vector<HandleSlot> slots_;

 public:
  [[nodiscard]] auto find(Id id) const noexcept -> HandleSlot const* {
    return id < slots_.size() && slots_[id].kind() != Kind::vacant ? &slots_[id] : nullptr;
  }

  [[nodiscard]] auto resolve(Handle h) const noexcept -> HandleSlot const* {
    auto const* s = find(h.id);
    return s && s->generation == h.generation ? s : nullptr;
  }

  auto assign(Id id, Kind kind, Id location) -> Handle {
    if (id >= slots_.size()) slots_.resize(std::size_t{id} + 1);
    auto& s    = slots_[id];
    s.tag      = static_cast<std::uint8_t>(kind);
    s.location = location;
    return {id, s.generation};
  }

  auto relocate(Handle h, Id location) noexcept -> void {
    if (resolve(h)) slots_[h.id].location = location;
  }

  auto erase(Handle h) noexcept -> bool {
    if (!resolve(h)) return false;
    auto& s      = slots_[h.id];
    s.tag        = 0;
    s.generation = (s.generation + 1u) & 0xffffffu;
    return true;
  }
};

template<class T>
class SparseSet {
  std::vector<Id> sparse_, ids_;
  std::vector<T>  values_;

 public:
  auto values() noexcept -> std::span<T> { return values_; }

  [[nodiscard]] auto find(Id id) noexcept -> T* {
    if (id >= sparse_.size()) return nullptr;
    auto const i = sparse_[id];
    return i < ids_.size() && ids_[i] == id ? &values_[i] : nullptr;
  }

  auto get(Id id) -> T& {
    if (auto* v = find(id)) return *v;
    if (id >= sparse_.size()) sparse_.resize(std::size_t{id} + 1);
    sparse_[id] = static_cast<Id>(ids_.size());
    ids_.push_back(id);
    return values_.emplace_back();
  }

  auto erase(Id id) -> void {
    if (!find(id)) return;
    auto const i = sparse_[id];
    if (i + 1 != ids_.size()) {
      ids_[i]          = ids_.back();
      sparse_[ids_[i]] = i;
      values_[i]       = std::move(values_.back());
    }
    ids_.pop_back();
    values_.pop_back();
  }

  auto clear() -> void {
    ids_.clear();
    values_.clear();
  }
};

struct Lane {
  double x, y, a, b, c, d, e, f;
};

struct Result {
  double x, y, a, b;
  bool   outside;
};

struct MotionCost {
  double dispatch_ns{}, linear_ns{}, polar_ns{};  // fork/join and per live slot

  [[nodiscard]] auto profitable(std::size_t workers, Id linear, Id polar) const noexcept -> bool;
};

// A rolling median rejects a single interrupted observation. One sample is a
// real frame, never a synthetic fork or a replay of the same simulation.
class MotionFeedback {
  struct Window {
    std::array<double, 3> data{};
    std::size_t           count{};
    auto                  push(double value) noexcept -> void;
    [[nodiscard]] auto    median() const noexcept -> double;

    [[nodiscard]] auto ready() const noexcept -> bool { return count >= data.size(); }
  };

  Window   linear_, polar_, ratio_, excess_;
  Id       anchor_linear_{}, anchor_polar_{};
  double   overhead_{};
  unsigned wait_{}, refresh_{};
  bool     active_{};

 public:
  struct Load {
    std::size_t workers;
    Id          linear, polar;
  };

  struct Sample {
    Id     linear, polar;
    double linear_ns, polar_ns;
  };

  auto               serial(Sample sample) noexcept -> void;
  [[nodiscard]] auto probe(Load load) noexcept -> bool;
  auto               parallel(Load load, double elapsed_ns) noexcept -> void;
};

class Motion {
  MotionFeedback feedback_;
  std::size_t    measured_workers_{};
  simd::tier     measured_tier_{};

  struct Selection {
    bool                           rates_dirty{true}, constant_speed{}, constant_angle{};
    simd::Mask                     bits{}, outside{}, frozen{}, notify{};
    std::array<Id, simd::capacity> ranks{};
    Id                             count{}, held{};
  };

  template<class T>
  struct Pool {
    std::vector<std::unique_ptr<T>> chunks;
    std::vector<Selection>          meta;
    std::vector<Handle>             owners;
    std::vector<Id>                 active;
    Id                              selected{};

    [[nodiscard]] auto size() const noexcept -> std::size_t {
      return (owners.size() + simd::capacity - 1) / simd::capacity;
    }

    auto add(Handle h) -> T&;
  };

  struct Event {
    Id     rank;
    Handle handle;
    bool   notified;
  };

  std::vector<Event> events_;
  Pool<simd::Linear> linear_;
  Pool<simd::Polar>  polar_;
  Registry           registry_;
  auto               step(simd::Plan const&, simd::Bounds, jobs::JobSystem*, MotionCost const*, bool) -> bool;

 public:
  [[nodiscard]] auto contains(Id id) const noexcept -> bool { return registry_.find(id) != nullptr; }

  auto append(Id id, Kind kind, Lane const& v) -> Handle;
  auto erase(Handle h) noexcept -> bool;

  [[nodiscard]] auto slot(Handle h) const noexcept -> HandleSlot const* { return registry_.resolve(h); }

  [[nodiscard]] auto read(HandleSlot const& s, Field f) const noexcept -> double const&;
  [[nodiscard]] auto field(HandleSlot const& s, Field f) noexcept -> double&;
  [[nodiscard]] auto result(HandleSlot const& s) const noexcept -> Result;

  [[nodiscard]] auto size() const noexcept -> std::size_t { return linear_.owners.size() + polar_.owners.size(); }

  // Dense frames use all resident slots. Ordered hosts can select a subset up to a script barrier.
  struct Flags {
    bool hold, notify;
  };

  auto select(Handle h, Id rank, Flags flags = {false, false}) -> bool;

  [[nodiscard]] auto selected() const noexcept -> Id { return linear_.selected + polar_.selected; }

  [[nodiscard]] auto
  run(simd::Plan const& plan, simd::Bounds bounds, jobs::JobSystem* jobs, MotionCost const* price = nullptr) -> bool {
    return step(plan, bounds, jobs, price, false);
  }

  [[nodiscard]] auto
  run_selected(simd::Plan const& plan, simd::Bounds bounds, jobs::JobSystem* jobs, MotionCost const* price = nullptr)
    -> bool {
    return step(plan, bounds, jobs, price, true);
  }

  [[nodiscard]] auto exceptions() const noexcept -> std::span<Event const> { return events_; }

  auto reset_selection() noexcept -> void;
};

class StableOrder {
  std::vector<Id> next_, rank_;

 public:
  // Return the destination of each source entry, preserving insertion order.
  [[nodiscard]] auto scatter(std::span<Id const> keys, Id levels) -> std::span<Id const>;
};

struct Box {
  double left, top, right, bottom;
};

class Grid {
  struct Link {
    Id id, next;
  };

  double                     left_{}, top_{}, pitch_{};
  std::size_t                width_{}, height_{};
  auto                       cells(Box b, auto visit) const -> void;
  std::vector<Id>            heads_;
  std::vector<Link>          links_;
  std::vector<std::uint64_t> bits_;
  std::vector<Box>           boxes_;
  std::vector<Id>            hits_;

 public:
  // A zero size rejects the layout before allocation. The caller sets a work budget.
  [[nodiscard]] auto configure(double pitch, Box domain, std::size_t max_cells) noexcept -> bool;

  [[nodiscard]] auto cell_count() const noexcept -> std::size_t { return width_ * height_; }

  auto               reset() -> void;
  [[nodiscard]] auto append(Box box, std::size_t link_budget) -> bool;
  [[nodiscard]] auto query(Box box) -> std::span<Id const>;
};
}  // namespace engine::ecs

// --- merged from engine/collision/collision.cppm ---

export namespace engine::collision {
using ecs::Box;
using simd::Circle;
using simd::Segment;
using Id = std::uint32_t;

enum class Geometry : std::uint8_t { classic_capsule, ph3sx_obb };
enum class ShapeKind : std::uint8_t { circle, line };
enum class Channel : std::uint8_t { player_enemy, player_shot_enemy, player_shot_enemy_shot };
enum class Side : std::uint8_t { a, b };
enum class OwnerKind : std::uint8_t { world_shot, legacy_slot, detached };
enum class TargetType : std::uint8_t { player = 2, player_shot, player_spell, enemy, enemy_shot };

enum Flag : std::uint8_t { player_graze = 1, erase_shot = 2, enemy_to_shot = 4, enemy_to_player = 8 };

struct OwnerRef {
  Id           id{}, generation{};
  OwnerKind    kind{OwnerKind::detached};
  TargetType   target_type{TargetType::player};
  std::uint8_t flags{};
  Id           slot{};
};

static_assert(sizeof(OwnerRef) == 16);

struct TargetIndex {
  Channel channel;
  Side    side;
  Id      order_index;

  [[nodiscard]] auto valid() const noexcept -> bool { return order_index != std::numeric_limits<Id>::max(); }
};

enum class RectDomainCheck : std::uint8_t { clipped, raw };
enum class Error : std::uint8_t { invalid_target, invalid_shape };

struct Extent {
  double width, height;
};

struct EnemyPoint {
  Id       id;
  double   x, y;
  unsigned generation{};
};

struct Statistics {
  std::size_t candidates{}, batches{}, rebuilds{};
  bool        indexed{}, budget_exceeded{};
};

struct Point {
  float x{}, y{};
};

using polygon_view = std::span<Point const>;
[[nodiscard]] auto corners(Segment const&) noexcept -> std::array<Point, 4>;
[[nodiscard]] auto contains(polygon_view, Point) noexcept -> bool;
[[nodiscard]] auto intersect(polygon_view, polygon_view) noexcept -> bool;
[[nodiscard]] auto intersect(Circle const&, Circle const&, Geometry = Geometry::classic_capsule) noexcept -> bool;
[[nodiscard]] auto intersect(Circle const&, Segment const&, Geometry = Geometry::classic_capsule) noexcept -> bool;

[[nodiscard]] auto intersect(Segment const&, Segment const&, Geometry = Geometry::classic_capsule) noexcept -> bool;

[[nodiscard]] auto bounds(Circle const&) noexcept -> Box;
[[nodiscard]] auto bounds(Segment const&) noexcept -> Box;
[[nodiscard]] auto clipped(Box, double width, double height = -1.) noexcept -> Box;
[[nodiscard]] auto accepts(Box, Box domain) noexcept -> bool;

class Frame {
  struct Entry {
    OwnerRef  owner;
    Id        index;
    ShapeKind shape;
  };

  struct Columns {
    std::vector<Entry>         entries;
    std::vector<Box>           registration;
    std::vector<simd::Circles> circles;
    std::vector<Id>            circle_ids, line_ids;
    std::vector<Segment>       lines;
    [[nodiscard]] auto         circle(Id) const noexcept -> Circle;
    auto                       write(Id, Circle) noexcept -> void;
    [[nodiscard]] auto         box(Id) const noexcept -> Box;
    auto                       clear() noexcept -> void;
  };

  struct Space {
    Columns a, b;
  };

  struct Key {
    Id   visit, group, depth, outer, inner;
    auto operator<=>(Key const&) const = default;
  };

  struct Pair {
    Key key;
    Id  a, b;
  };

  struct Scratch {
    simd::Circles                  batch;
    simd::Hits                     hits;
    std::array<Id, simd::capacity> indices;
    ecs::Grid                      grid;
    std::vector<Pair>              pairs;
  };

  std::array<Space, 3>     spaces_;
  std::unique_ptr<Scratch> scratch_;
  std::vector<EnemyPoint>  points_, next_;
  double                   width_, height_, pitch_;
  Geometry                 geometry_;
  Box                      field_;
  std::size_t              rows_{}, cols_{};
  std::uint64_t            changes_{};
  Statistics               stats_{};

  [[nodiscard]] auto columns(Channel, Side) noexcept -> Columns&;
  [[nodiscard]] auto register_box(Channel, Side, Box, RectDomainCheck) -> TargetIndex;
  [[nodiscard]] auto build(Space const&) -> bool;
  auto               gather(Channel, simd::Plan const&, std::optional<Key>) -> void;
  [[nodiscard]] auto key(Space const&, Id, Id) const noexcept -> Key;

 public:
  explicit Frame(Extent size, double pitch = 32., Geometry geometry = Geometry::classic_capsule);
  auto clear() noexcept -> void;

  auto flip_points() noexcept -> void {
    points_.swap(next_);
    next_.clear();
  }

  [[nodiscard]] auto enemy_points() const noexcept -> std::span<EnemyPoint const> { return points_; }

  [[nodiscard]] auto push_circle(Channel, Side, Circle, OwnerRef, RectDomainCheck = RectDomainCheck::clipped)
    -> TargetIndex;
  [[nodiscard]] auto push_line(Channel, Side, Segment const&, OwnerRef, RectDomainCheck = RectDomainCheck::clipped)
    -> TargetIndex;
  [[nodiscard]] auto update(TargetIndex, Circle) -> std::expected<void, Error>;
  [[nodiscard]] auto update(TargetIndex, Segment const&) -> std::expected<void, Error>;

  [[nodiscard]] auto registrations() const noexcept -> std::size_t {
    std::size_t total{};
    for (auto const& space: spaces_) total += space.a.entries.size() + space.b.entries.size();
    return total;
  }

  [[nodiscard]] auto stats() const noexcept -> Statistics { return stats_; }

  // Copy identifiers before crossing the callback boundary. A callback may append
  // to either side, move a previously rejected target, or retire an entire owner.
  template<class callback, class validate, class revision_fn>
  requires std::invocable<callback&, OwnerRef, OwnerRef>
        && std::predicate<validate&, OwnerRef>
        && std::invocable<revision_fn&>
  auto run(Channel channel, simd::Plan const& plan, callback&& on_hit, validate&& is_valid, revision_fn&& revision)
    -> void {
    stats_            = {};
    auto const& space = spaces_[std::to_underlying(channel)];
    rows_             = space.a.entries.size();
    cols_             = space.b.entries.size();
    std::optional<Key> cursor;
    for (;;) {
      auto const before   = revision();
      auto const snapshot = changes_;
      gather(channel, plan, cursor);
      auto changed = false;
      for (auto const& pair: scratch_->pairs) {
        auto const a = space.a.entries[pair.a].owner;
        auto const b = space.b.entries[pair.b].owner;
        if (!is_valid(a) || !is_valid(b)) continue;
        on_hit(a, b);
        if (space.a.entries.size() < rows_ || space.b.entries.size() < cols_) return;
        if (revision() != before || changes_ != snapshot) {
          cursor = pair.key;
          ++stats_.rebuilds;
          changed = true;
          break;
        }
      }
      if (!changed) return;
    }
  }
};
}  // namespace engine::collision
