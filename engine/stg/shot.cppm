export module dnc.engine.stg.shot;
import std;
import dnc.engine.core.callback;
export import dnc.engine.stg.actor;
export import dnc.engine.stg.data;
export import dnc.engine.session.render_type;
export import dnc.engine.sim.world;
import dnc.engine.core.math;
import dnc.engine.simd;

namespace ranges = std::ranges;

// --- merged from engine/stg/shot.cppm ---

export namespace engine::stg {
using session::TransformedVertex;
using world::Beam;
using Color = session::PackedColor;

struct TextureSize {
  float width, height;
};

struct RectF {
  float left{}, top{}, right{}, bottom{};
};

struct QuadBatchBuilder {
  struct Parameters {
    math::Mat4 world{math::identity()};
    Color      tint{0xffffffffu};
  };

  std::vector<ecs::MotionSnapshot> motion{};
  std::vector<TransformedVertex>   vertices;
  static constexpr std::size_t     limit = 65536;
  bool                             extended{};
  Parameters*                      parameters{};

  auto clear() -> void {
    vertices.clear();
    motion.clear();
  }

  auto append(std::array<TransformedVertex, 4> const&) -> void;
  auto quad(RectI src, RectI dest, TextureSize size, Color color, math::Mat4 const& matrix) -> void;
  auto quad(RectI src, RectF dest, TextureSize size, Color color, math::Mat4 const& matrix, bool subpixel) -> void;
};

[[nodiscard]] auto centered(RectI src) -> RectI;
[[nodiscard]] auto centered_f(RectI src) -> RectF;
[[nodiscard]] auto modulate(Color, double, bool alpha_only) -> Color;
[[nodiscard]] auto scale_alpha(Color, float rate) noexcept -> Color;
[[nodiscard]] auto sprite_rotation(math::Vec3 angles, double roll) -> math::Mat4;

struct ShotTransform {
  int                   act{};
  std::array<double, 8> params{};
};

enum class Switch : std::uint8_t { inherit, off, on };

constexpr auto override_with(bool enabled) -> Switch { return enabled ? Switch::on : Switch::off; }

constexpr auto enabled(Switch state, bool fallback) -> bool {
  return state == Switch::inherit ? fallback : state == Switch::on;
}

enum class Removal : std::uint8_t { none, clip, immediate, fade, to_item, faded };

struct ShotStyle {
  std::vector<ShotTransform> transforms;
  std::size_t                next_transform{};
  int                        wait{};
  double                     trim_start{.1}, trim_end{.1};

  struct Ramp {
    double start{}, end{}, rate{1};
    int    lerp{};

    struct Phase {
      int remaining, mode;
    };

    auto evaluate(Phase phase) const -> double {
      auto const [remaining, phase_mode] = phase;
      double t                           = rate != 0. ? remaining / rate : 0;
      if (phase_mode != 1) return ranges::min(start + t, end);
      if (lerp == 1) t = t * t * (3 - 2 * t);
      if (lerp == 2) t = t * t * t * (10 + t * (6 * t - 15));
      if (lerp == 3) t *= t;
      if (lerp == 4) t = 1 - (1 - t) * (1 - t);
      return std::lerp(start, end, t);
    }
  };

  struct Node {
    std::int64_t          handle{};
    float                 width{1};
    std::optional<double> angle;
    unsigned              color{0xffffffffu};
  };

  std::deque<Node> nodes;
  bool             track_nodes{}, player_notified{}, penetrate_shot{true}, tip_connect{}, uniform_motion{};
  int              smooth{};
  double           angle_rounding{}, laser_turn{}, damage_reduction_rate{};

  auto find_node(std::int64_t handle) const -> std::size_t {
    auto it = ranges::find(nodes, handle, &Node::handle);
    return static_cast<std::size_t>(it - nodes.begin());
  }

  std::unordered_map<std::uint64_t, int> cooldown;
  Ramp                                   size{.5, 2, 15}, alpha{1, 1, 15};
  Switch                                 fixed{}, rounding{};
  double                                 scale_x{1}, scale_y{1}, velocity{};
  float                                  extension{}, length{-1.f};
  double                                 source_x{1}, source_y{1};
  unsigned                               tint{};
  int                                    mode{}, blend{}, graphic{-1}, end_graphic{-1}, limit{}, hit_interval{};
  Removal                                expiry{Removal::fade};
  bool                                   move{};
  bool custom_trim{}, custom_size{}, custom_spin{}, color_mix{}, scale_mix{}, end{}, cap{};
};

struct ShotDraw {
  Position                   position;
  double                     direction;
  float                      z;
  math::Vec3                 angle, scale;
  Color                      color;
  int                        age, delay, fade, blend, source_blend, delay_blend;
  Beam                       form;
  world::LaserColumns const& beams;
  unsigned                   slot;
  world::CurveHistory const* curve;
  ShotStyle const*           style{};
  bool                       subpixel{};
  std::array<float, 2>       pivot_offset{};
  bool                       body_only{}, source_only{}, custom_delay_graphic{}, extended{};
  auto                       render_end(
    ShotDataEntry const&,
    TextureSize,
    math::Mat4 const&,
    engine::FunctionRef<QuadBatchBuilder*(int)> batch
  ) const -> void;
  auto
  render(ShotDataEntry const&, TextureSize, math::Mat4 const&, engine::FunctionRef<QuadBatchBuilder*(int)> batch) const
    -> void;
};

inline constexpr double spell_resist = 256. * 256. * 256.;
inline constexpr int    fade_frames  = 30;

struct ShotCallbacks {
  engine::FunctionRef<void()>    move;
  engine::FunctionRef<void(int)> image;
  engine::FunctionRef<void()>    reserved;
  engine::FunctionRef<void()>    finish;
  engine::FunctionRef<bool()>    deleted;
};

struct ShotArea {
  int      owner;
  Position center;
  double   radius;
  bool     protect;
  bool     extended{};
  bool     unbounded{};

  auto visit(auto& entries, auto&& resolve, auto&& apply) const -> void {
    // sx evaluates the square in 32 bits, then promotes it for comparison.
    // Use unsigned multiplication to define the original wrapped result.
    auto const r =
      extended && radius >= 0. && radius <= std::numeric_limits<int>::max() ? static_cast<std::uint32_t>(radius) : 0u;
    auto const square = static_cast<std::int32_t>(r * r);
    for (std::size_t i = 0; i < entries.size(); ++i) {
      auto shot = resolve(entries[i]);
      if (
        !shot
        || (owner != 2 && owner != shot->owner)
        || (protect && (extended ? shot->resist : shot->life == spell_resist))
      )
        continue;
      if (!unbounded) {
        auto const dx = center.x - shot->position.x, dy = center.y - shot->position.y;
        if (extended) {
          if (!(std::abs(dx) <= radius && std::abs(dy) <= radius && dx * dx + dy * dy <= square)) continue;
        } else if (!(std::sqrt(dx * dx + dy * dy) <= radius)) continue;
      }
      apply(entries[i].id);
    }
  }
};

struct ShotLocation {
  Position position;
  double   life;
  int      owner;
  bool     resist{};
};

auto compact_shots(auto& entries, auto&& retain, auto&& release) -> void {
  std::size_t dst{};
  for (std::size_t i = 0; i < entries.size(); ++i) {
    auto e = entries[i];
    if (!retain(e)) {
      release(e);
      continue;
    }
    if (i != dst) entries[dst] = e;
    ++dst;
  }
  entries.resize(dst);
}

[[nodiscard]] auto removal_mode(int type) -> Removal;

struct ShotGeometry {
  Position                   pos;
  double                     angle;
  Beam                       form;
  world::LaserColumns const& beams;
  unsigned                   slot;
  world::CurveHistory const* curve;
  bool                       extended{};
  ShotStyle const*           style{};
  [[nodiscard]] auto         outside(RectI clip) const -> bool;
  auto                       targets(HitShapes&, ShotDataEntry const&, double spin, bool player_owned) const -> void;
  auto                       convert(
    bool                                      ready,
    engine::FunctionRef<void(double, double)> emit,
    engine::FunctionRef<void(double, double)> reward
  ) const -> void;
};

template<class Columns>
struct ShotCore {
  Columns&         data;
  unsigned         row;
  bool             extended{};
  ShotStyle const* style{};

  auto resistant() const -> bool { return extended ? data.rules[row].resist : data.life[row] == spell_resist; }

  auto geometry(MotionBody& body, world::CurveHistory const* curve) const -> ShotGeometry {
    return {
      {body.get_position_x(), body.get_position_y()},
      body.get_direction_angle(),
      data.form(row),
      data.lasers,
      data.laser_row[row],
      curve,
      extended,
      style
    };
  }

  auto advance(MotionBody& body, world::CurveHistory* curve, ShotCallbacks cb, bool delay_motion = false) -> void {
    auto form = data.form(row);
    if (form == Beam::curve && !curve) return;
    auto& beams = data.lasers;
    auto  i     = data.laser_row[row];
    if (form == Beam::loose && !data.age[row]) {
      beams.tail_x[i] = body.get_position_x();
      beams.tail_y[i] = body.get_position_y();
    }
    bool const   moving = !data.delay[row] || delay_motion || (!extended && form == Beam::curve);
    bool const   uniform{form == Beam::curve && style && style->uniform_motion};
    double const before_x{uniform ? body.get_position_x() : 0.}, before_y{uniform ? body.get_position_y() : 0.};
    if (moving) cb.move();
    if (form == Beam::curve) {
      if (moving && uniform) {
        auto const dx{body.get_position_x() - before_x}, dy{body.get_position_y() - before_y};
        for (std::size_t j{}; j < curve->size(); ++j) {
          (*curve)[j].x += dx;
          (*curve)[j].y += dy;
        }
      } else if (extended && !uniform)
        curve->push(
          {static_cast<float>(body.get_position_x()), static_cast<float>(body.get_position_y())}, beams.length[i], true
        );
      else if (moving) curve->push({body.get_position_x(), body.get_position_y()}, beams.length[i], false);
    } else if (form == Beam::normal || form == Beam::straight) {
      auto* p = body.get_pattern();
      if (!extended && p && p->get_shot_data_id() != no_change && p->get_shot_data_id() != data.image[row])
        cb.image(p->get_shot_data_id());
    } else if (moving) {
      auto& x  = beams.tail_x[i];
      auto& y  = beams.tail_y[i];
      auto  dx = x - body.get_position_x(), dy = y - body.get_position_y();
      if (extended) {
        beams.distance[i] = std::hypot(dx, dy);
        if (beams.distance[i] >= beams.length[i]) {
          x = body.get_position_x() - static_cast<float>(beams.length[i]) * beams.axis_x[i];
          y = body.get_position_y() - static_cast<float>(beams.length[i]) * beams.axis_y[i];
        }
      } else if (body.valid_motion() && std::sqrt(dx * dx + dy * dy) > beams.length[i]) {
        auto const d = simd::sincos(body.get_direction_angle() * std::numbers::pi / 180);
        x           += body.speed_value() * d.cosine;
        y           += body.speed_value() * d.sine;
      }
    }
    if (extended && form != Beam::normal) {
      auto const angle          = form == Beam::straight ? beams.direction[i] : body.get_direction_angle();
      auto const [sine, cosine] = simd::sincos(angle * std::numbers::pi / 180.);
      beams.axis_x[i]           = static_cast<float>(cosine);
      beams.axis_y[i]           = static_cast<float>(sine);
    }
    if (!data.delay[row]) cb.reserved();
    if (form == Beam::normal) data.advance(row);
    else {
      auto const delayed = data.delay[row] > 0;
      data.delay[row]    = delayed ? data.delay[row] - 1 : 0;
      if (form == Beam::straight) {
        if (extended) {
          auto const previous = static_cast<float>(beams.growth[i]);
          beams.growth[i]     = delayed        ? ranges::max(.05f, previous - .1f)
                              : !data.age[row] ? 1.f
                                               : ranges::min(1.f, previous + .1f);
        } else if (!data.delay[row]) beams.growth[i] = ranges::min(1., beams.growth[i] + .1);
      }
      ++data.age[row];
      if (data.fade[row] >= 0) --data.fade[row];
    }
    cb.finish();
    if (form != Beam::normal && !cb.deleted() && data.graze[row] > 0) --data.graze[row];
  }

  auto finish(bool clock, auto&& outside) -> Removal {
    if (extended && data.life[row] <= 0) return Removal::immediate;
    if (data.rules[row].clip && outside()) return Removal::clip;
    if (data.life[row] <= 0) return Removal::immediate;
    if (!extended && data.fade[row] == 0) return Removal::faded;
    if (clock && !data.delay[row]) {
      if (data.expiry[row] <= 0) {
        if (extended) {
          if (style && style->expiry != Removal::fade) return style->expiry;
          return data.fade[row] == 0 ? Removal::faded : Removal::fade;
        }
        return data.form(row) == Beam::straight ? Removal::fade : Removal::immediate;
      }
      --data.expiry[row];
    }
    return data.fade[row] == 0 ? Removal::faded : Removal::none;
  }

  auto hit(collision::TargetType type, bool erase, auto&& convert, auto&& deleted) -> void {
    using enum collision::TargetType;
    if (type == player && data.graze[row] <= 0)
      data.graze[row] = extended && data.interval[row] <= 0 ? std::numeric_limits<int>::max() : data.interval[row];
    if (resistant()) return;
    if ((type == player_spell || type == player_shot) && erase) {
      convert();
      if (deleted()) return;
    }
    auto const damage = type == enemy || (type == enemy_shot && (!style || style->penetrate_shot));
    if (extended) {
      if (damage) --data.life[row];
    } else if (data.form(row) == Beam::normal) {
      data.life[row] = ranges::max(data.life[row] - (damage ? 1. : 0.), 0.);
    }
  }

  auto set_image(int id, auto&& lookup, auto&& random) -> void {
    if (data.form(row) != Beam::normal) {
      data.image[row] = id;
      return;
    }
    bool const preserve = extended && id < 0;
    if (preserve && id == std::numeric_limits<int>::min()) return;
    auto old        = lookup();
    data.image[row] = preserve ? -id : id;
    auto entry      = lookup();
    if (!entry || entry == old) return;
    double const low = entry->angular_velocity_rand_min, high = entry->angular_velocity_rand_max;
    if (extended) {
      auto const velocity = low == high ? low : random(low, high);
      if (preserve) return;
      data.spin[row]    = velocity;
      data.angle[row].z = 0;
      return;
    }
    if (data.spin[row] != 0) {
      data.spin[row]    = 0;
      data.angle[row].z = 0;
    }
    if (low != 0 || high != 0) data.spin[row] = random(low, high);
  }
};

auto batch_shot(auto& data, unsigned r, MotionBody& body, world::ShotReservations* schedule, auto&& select) -> bool {
  auto*      p       = body.get_pattern();
  bool const delayed = data.delay[r] > 0, terminal = data.terminal(r);
  if (
    p->relative_pending()
    || data.delay[r] < 0
    || (!delayed && schedule && !schedule->empty())
    || (p->get_shot_data_id() != no_change && p->get_shot_data_id() != data.image[r])
    || !select(delayed, terminal)
  )
    return false;
  if (!delayed) {
    if (schedule) schedule->advance_empty();
    body.advance_shot();
  }
  data.advance(r);
  if (!data.delay[r] && !terminal) --data.expiry[r];
  return true;
}
}  // namespace engine::stg

// --- merged from engine/stg/item.cppm ---

export namespace engine::stg {
enum ItemType : int {
  extra_life = -65536,
  life_small,
  spell,
  spell_small,
  power,
  power_small,
  point,
  point_small,
  score_popup,
  bonus,
  user_item = 0
};

struct ItemCallbacks {
  engine::FunctionRef<void(std::int64_t)> popup;
  engine::FunctionRef<void(std::int64_t)> score;
  engine::FunctionRef<void(int, bool)>    notify;
  engine::FunctionRef<void()>             erase;
};

struct Pickup {
  int          type;
  bool         user, show_score;
  std::int64_t value;
  auto         collect(ItemCallbacks cb) const -> void;
};

struct Collector {
  Position player;
  double   radius;
  int      auto_collect_line;
};

struct Collection {
  struct Circle {
    Position center;
    double   radius;
  };

  struct ItemOptions {
    int                   mask{15};
    Switch                rounding{};
    std::optional<double> radius;
    bool                  intersection{true}, auto_delete{true}, default_motion{true};
  };

  std::unordered_map<int, ItemOptions> options;
  std::vector<Circle>                  circles;
  std::set<int>                        types;
  bool                                 all{}, cancel{};
  [[nodiscard]] auto                   attracts(Collector const&, Position, int type, ItemOptions const&) const -> bool;

  auto work(
    auto&            entries,
    Collector const& c,
    auto&            items,
    auto&&           current,
    auto&&           release,
    auto&&           movement,
    auto&&           normal,
    auto&&           collect
  ) -> void {
    std::size_t dst{};
    for (std::size_t src = 0; src < entries.size(); ++src) {
      auto entry = entries[src];
      auto row   = current(entry);
      if (!row) {
        release(entry);
        continue;
      }
      entries[dst++] = entry;
      auto*    mover = movement(entry.id);
      Position p{mover->get_position_x(), mover->get_position_y()};
      bool     active = normal();
      auto     dx = c.player.x - p.x, dy = c.player.y - p.y;
      auto     config = options.find(entry.id);
      auto     rule   = config == options.end() ? ItemOptions{} : config->second;
      if (active && rule.intersection && std::sqrt(dx * dx + dy * dy) <= rule.radius.value_or(c.radius)) {
        collect(entry.id);
        row = current(entry);
        if (!row) continue;
        mover = movement(entry.id);
      }
      auto& flags = items.flags[*row];
      if (!active || cancel) {
        if (flags.attract) mover->refresh();
        flags.attract = false;
      } else if (flags.permit && attracts(c, p, items.type[*row], rule)) flags.attract = true;
    }
    entries.resize(dst);
    circles.clear();
    types.clear();
    all = cancel = false;
  }
};

struct ItemFrame {
  Position           position;
  [[nodiscard]] auto outside(TextureSize screen) const -> bool;
};

auto fade_item(auto& items, unsigned row) -> bool {
  auto& ticks      = items.fade[row];
  auto  alpha      = static_cast<unsigned>(255 - ticks * 8) & 255u;
  items.color[row] = alpha * 0x01010101u;
  return ticks++ > 30;
}

auto batch_item(auto& items, unsigned r, MotionBody& body, auto&& select, auto&& move) -> bool {
  auto& flags = items.flags[r];
  auto  kind  = items.type[r];
  bool  score = !flags.user && kind == score_popup;
  if (
    !body.get_pattern()
    || body.get_pattern()->type_code() != MovePattern::TYPE_OTHER
    || (!flags.user && kind == bonus)
    || (score && items.fade[r] > 30)
    || !select()
  )
    return false;
  move();
  if (score) fade_item(items, r);
  if (flags.user) ++items.age[r];
  return true;
}

auto tick_item(
  auto&       items,
  unsigned    row,
  MotionBody& mover,
  auto&&      player,
  auto&&      move,
  auto&&      normal,
  auto&&      collect,
  auto&&      erase,
  auto&&      clip,
  bool        default_movement = true
) -> void {
  if (
    default_movement
    && (!mover.get_pattern() || mover.get_pattern()->type_code() != MovePattern::TYPE_OTHER)
    && items.flags[row].attract
  ) {
    auto target = player();
    auto angle  = math::atan2(target.y - mover.get_position_y(), target.x - mover.get_position_x());
    mover.set_speed_value(8);
    mover.set_direction_angle(angle * 180 / std::numbers::pi);
  }
  move();
  if (items.flags[row].user) ++items.age[row];
  else if (items.type[row] == bonus && !normal()) {
    collect();
    return;
  } else if (items.type[row] == score_popup && fade_item(items, row)) {
    erase();
    return;
  }
  clip();
}

struct ItemIcon {
  RectI  src;
  double scale, y;
  Color  color;
};

[[nodiscard]] auto item_icon(int type, Position position) -> ItemIcon;

struct Digit {
  RectI  src;
  double left, top, right, bottom;
};

auto digits(std::int64_t score, Position pos, engine::FunctionRef<void(Digit)> emit) -> void;

struct ItemDraw {
  Position   position;
  math::Vec3 angle, scale;
  float      z;
  Color      color;
  int        age, blend;
  bool       subpixel{}, snap{};
  auto       render(ItemDataEntry const&, TextureSize, math::Mat4 const&, QuadBatchBuilder&) const -> void;
};
}  // namespace engine::stg
