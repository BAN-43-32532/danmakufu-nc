import std;
import dnc.engine.core.runtime;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;
import dnc.engine.stg.replay;
import dnc.engine.stg.metadata;
import dnc.engine.stg.controller;
import dnc.engine.stg.shot;
import dnc.engine.stg.actor;
import dnc.engine.core.math;
import dnc.engine.stg.data;

auto motion_smooth() -> void;
namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
using namespace engine::stg;
namespace col = engine::collision;

void check(bool ok, std::source_location where = std::source_location::current()) {
  if (!ok) {
    std::println("STG failure at line {}", where.line());
    std::terminate();
  }
}

auto near(double a, double b) -> bool { return std::abs(a - b) < 1.e-10; }

void movement() {
  for (auto invalid: {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
    MotionBody bullet;
    bullet.set_speed_value(invalid);
    bullet.step();
    check(!bullet.valid_motion() && !std::isfinite(bullet.speed_value()) && bullet.get_position_x() == 0.);
    bullet.set_speed_value(0.);
    check(bullet.valid_motion());
    bullet.set_speed_value(2.);
    bullet.step();
    check(bullet.valid_motion() && bullet.get_position_x() == 2.);
  }
  // Woo and sx StgMovePattern_Angle::Move both clamp signed acceleration
  // before rotation and translation. Local double math and upstream FMA can differ by ulps.
  for (auto sx: {false, true})
    for (auto acceleration: {-1., 0., 1.}) {
      MotionBody mover;
      auto*      pattern = mover.angle_pattern();
      if (sx) pattern->extended();
      pattern->set_speed_value(1.);
      pattern->set_acceleration(acceleration);
      auto const limit = acceleration < 0. ? -3. : 3.;
      pattern->set_max_speed(limit);
      pattern->set_direction_angle(-90.);
      pattern->set_angular_velocity(17.);
      double speed = 1., x{}, y{};
      for (auto tick = 1; tick <= 20; ++tick) {
        speed            = ranges::clamp(speed + acceleration, -3., 3.);
        auto const theta = (-90. + 17. * tick) * std::numbers::pi / 180.;
        x               += speed * std::cos(theta);
        y               += speed * std::sin(theta);
        mover.step();
        check(mover.speed_value() == speed && near(mover.get_position_x(), x) && near(mover.get_position_y(), y));
      }
    }
  MotionWorld world;
  MotionBody  body;
  auto*       angle = body.angle_pattern();
  angle->set_relative_object_id(12);
  angle->set_speed_value(2);
  angle->set_max_speed(3);
  angle->set_acceleration(2);
  angle->set_direction_angle(-5);
  angle->set_angular_velocity(5);
  body.bind(world, 10, true);
  int  queries{};
  auto resolve = [&](int id) -> MotionContext::Point {
    check(id == 12);
    ++queries;
    return Position{0, 100};
  };
  MotionContext ctx{resolve};
  body.step(ctx);
  check(near(body.get_position_y(), 3) && near(body.get_direction_angle(), 90));
  body.step(ctx);
  check(body.speed_value() == 3 && near(body.get_direction_angle(), 95) && queries == 1);
  MovePattern xy(&body, MoveKind::xy);
  xy.set_speed_x(1);
  xy.set_speed_y(-2);
  xy.set_acceleration_x(3);
  xy.set_acceleration_y(-4);
  xy.set_max_speed_x(3);
  xy.set_max_speed_y(-4);
  body.set_pattern(xy);
  auto x = body.get_position_x(), y = body.get_position_y();
  body.step();
  check(body.speed_value() == 5 && body.get_position_x() == x + 3 && body.get_position_y() == y - 4);
  auto old = body.address();
  body.detach();
  check(!body.is_bound_to_slot() && world.movers[10] == nullptr && body.speed_value() == 5);
  {
    MotionBody  rotating;
    MovePattern orbit(&rotating, MoveKind::xy);
    orbit.set_speed_x(2);
    orbit.set_rotation({.angle = 0, .velocity = 90});
    rotating.set_pattern(orbit);
    rotating.step({});
    check(near(rotating.get_position_x(), 0) && near(rotating.get_position_y(), 2));
    check(near(rotating.get_direction_angle(), 90));
    rotating.cancel_movement();
    check(rotating.get_pattern()->type_code() == MovePattern::TYPE_NONE && rotating.speed_value() == 0);
    MovePattern ramp(&rotating, MoveKind::line);
    ramp.set_at_frame({8, 2}, {.frames = 2, .easing = 3});
    rotating.set_pattern(ramp);
    check(rotating.speed_value() == 0);
    rotating.step({});
    check(near(rotating.get_position_x(), 2) && near(rotating.speed_value(), 4));
    rotating.step({});
    check(near(rotating.speed_value(), 8));
    rotating.step({});
    check(rotating.speed_value() == 0);
  }
  {
    ShotStyle::Ramp ramp{.start = 0, .end = 1, .rate = 4, .lerp = 1};
    check(near(ramp.evaluate({.remaining = 1, .mode = 1}), .15625));
    ramp.lerp = 2;
    check(near(ramp.evaluate({.remaining = 1, .mode = 1}), .103515625));
  }
  MotionBody replacement;
  replacement.set_speed_value(4);
  replacement.set_direction_angle(30);
  replacement.bind(world, 10, true);
  auto slot = replacement.address();
  check(replacement.is_bound_to_slot() && slot.id == old.id && slot.generation != old.generation);
  MovePattern keep(&replacement, MoveKind::angle);
  keep.set_speed_value(no_change);
  keep.set_direction_angle(no_change);
  replacement.add_pattern(1, keep);
  MovePattern linear(&replacement, MoveKind::xy);
  linear.set_speed_x(no_change);
  linear.set_speed_y(no_change);
  replacement.add_pattern(2, linear);
  replacement.step();
  replacement.step();
  check(replacement.speed_value() == 4 && replacement.get_direction_angle() == 30);
  replacement.step();
  check(replacement.get_pattern()->type_code() == MovePattern::TYPE_XY);
  check(near(replacement.get_position_x(), 6 * std::sqrt(3.)) && near(replacement.get_position_y(), 6));
  MotionBody moved(std::move(replacement));
  check(world.movers[10] == &moved && !replacement.is_bound_to_slot());
  moved.step();
  check(near(moved.get_position_y(), 8));
  auto const& fixed = std::as_const(moved);
  check(near(fixed.get_position_y(), 8) && near(fixed.speed_value(), moved.speed_value()));
  MovePattern detached;
  detached.set_at_speed({12, 0}, 4);
  detached.set_at_frame({12, 0}, {.frames = 3});
  detached.set_at_wait({12, 0}, {.weight = 2, .max_speed = 4});
  check(detached.speed_value() == 0);
  for (double invalid:
       {0.,
        -1.,
        std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::denorm_min(),
        1.e20}) {
    for (auto kind: {LineKind::speed, LineKind::frame, LineKind::weight}) {
      MotionBody  target;
      MovePattern invalid_line(&target, MoveKind::line);
      if (kind == LineKind::speed) invalid_line.set_at_speed({12, 0}, invalid);
      if (kind == LineKind::frame) invalid_line.set_at_frame({12, 0}, {.frames = invalid});
      if (kind == LineKind::weight) invalid_line.set_at_wait({12, 0}, {.weight = invalid, .max_speed = 3});
      target.set_pattern(invalid_line);
      target.step();
      check(std::isfinite(target.get_position_x()) && std::isfinite(target.speed_value()));
      if (!(invalid > 0) || !std::isfinite(invalid)) check(target.get_position_x() == 0 && target.speed_value() == 0);
    }
  }
  for (auto type: {LineKind::speed, LineKind::frame, LineKind::weight}) {
    MotionBody  line;
    MovePattern p(&line, MoveKind::line);
    if (type == LineKind::speed) p.set_at_speed({12, 0}, 4);
    if (type == LineKind::frame) p.set_at_frame({12, 0}, {.frames = 3});
    if (type == LineKind::weight) p.set_at_wait({12, 0}, {.weight = 2, .max_speed = 4});
    line.set_pattern(p);
    line.step();
    check(line.get_position_x() == 4);
    line.step();
    check(line.speed_value() == 4);
    line.step();
    if (type == LineKind::weight) {
      check(line.get_position_x() == 10);
      line.step();
      line.step();
      line.step();
    }
    check(line.speed_value() == 0);
    line.step();
    check(line.get_position_x() == (type == LineKind::weight ? 11.5 : 12));
  }
}

void item_modes() {
  bool          alive = true, attract = false;
  auto          player  = []() -> MotionContext::Point { return Position{100, 0}; };
  auto          live    = [&] { return alive; };
  auto          collect = [&](unsigned) { return attract; };
  MotionContext ctx{.player_position = player, .player_alive = live, .attracted = collect};
  for (auto mode:
       {ItemMoveKind::none,
        ItemMoveKind::to_position_a,
        ItemMoveKind::down,
        ItemMoveKind::to_player,
        ItemMoveKind::score}) {
    MotionBody  body;
    MovePattern p(&body, MoveKind::other);
    p.set_item_move_type(mode);
    p.set_to_position({32, 0});
    body.set_pattern(p);
    body.step(ctx);
    switch (mode) {
    case ItemMoveKind::none: check(body.get_position_x() == 0 && body.get_position_y() == 0); break;
    case ItemMoveKind::to_position_a:
      check(body.get_position_x() == 2);
      for (int i = 1; i <= 60; ++i) body.step(ctx);
      check(body.get_position_y() == 0);
      body.step(ctx);
      check(near(body.get_position_y(), 3.f / 60.f));
      break;
    case ItemMoveKind::down:
      check(near(body.get_position_y(), 2.5));
      attract = true;
      body.step(ctx);
      attract = false;
      check(body.get_position_x() > 7.9);
      break;
    case ItemMoveKind::to_player:
      check(body.get_position_x() == 8);
      alive = false;
      body.step(ctx);
      alive = true;
      check(body.get_position_x() == 8);
      break;
    case ItemMoveKind::score: check(near(body.get_position_y(), -1)); break;
    }
  }
}

auto extended_motion() -> void {
  for (bool horizontal: {true, false}) {
    MotionBody  axis;
    MovePattern initial{&axis, MoveKind::xy};
    initial.extended();
    initial.set_speed_x(horizontal ? 1. : 0.);
    initial.set_speed_y(horizontal ? 0. : 1.);
    initial.set_acceleration_x(horizontal ? 2. : 0.);
    initial.set_acceleration_y(horizontal ? 0. : 2.);
    initial.set_max_speed_x(horizontal ? 4. : 0.);
    initial.set_max_speed_y(horizontal ? 0. : 4.);
    axis.add_pattern(0, initial);
    MovePattern polar{&axis, MoveKind::angle};
    polar.extended();
    polar.set_angular_ramp({});
    polar.set_speed_value(MovePattern::NO_CHANGE);
    polar.set_direction_angle(MovePattern::NO_CHANGE);
    polar.set_acceleration(MovePattern::NO_CHANGE);
    polar.set_max_speed(MovePattern::NO_CHANGE);
    axis.add_pattern(0, polar);
    axis.step();
    check(near(axis.speed_value(), 3.));
    axis.step();
    check(near(axis.speed_value(), 4.));
  }
  MotionWorld world;
  MotionBody  body;
  body.set_speed_value(3.);
  body.bind(world, 1, true);
  MovePattern first{&body, MoveKind::xy};
  first.extended();
  first.set_speed_x(1.);
  first.set_speed_y(2.);
  first.set_acceleration_x(3.);
  first.set_acceleration_y(4.);
  first.set_max_speed_x(8.);
  first.set_max_speed_y(9.);
  auto next = first;
  next.set_speed_x(MovePattern::NO_CHANGE);
  next.set_speed_y(MovePattern::NO_CHANGE);
  next.set_acceleration_x(MovePattern::NO_CHANGE);
  next.set_acceleration_y(MovePattern::NO_CHANGE);
  next.set_max_speed_x(MovePattern::NO_CHANGE);
  next.set_max_speed_y(MovePattern::NO_CHANGE);
  body.add_pattern(-1, first);
  body.add_pattern(-1, next);
  body.add_pattern(0, first, true);
  body.add_pattern(0, next, true);
  body.step();
  check(near(body.get_position_x(), 4.) && near(body.get_position_y(), 6.));
  body.step();
  check(near(body.get_position_x(), 11.) && near(body.get_position_y(), 15.));

  MotionBody  line;
  MovePattern speed{&line, MoveKind::line};
  speed.extended();
  speed.set_at_speed({10., 0.}, 3.);
  line.set_pattern(speed);
  for (int i{}; i < 3; ++i) line.step();
  check(near(line.get_position_x(), 10.) && near(line.speed_value(), 10. / 3.));
  line.step();
  check(line.speed_value() == 0.);
  speed.set_at_speed({10.25, 0.}, 1.);
  line.set_pattern(speed);
  line.step();
  check(near(line.get_position_x(), 10.) && line.speed_value() == 0.);
  MotionBody stopped{true};
  stopped.bind(world, 2, true);
  MovePattern angular{&stopped, MoveKind::angle};
  angular.set_direction_angle(-90.);
  angular.set_speed_value(1.);
  angular.set_shot_data_id(17);
  stopped.add_pattern(1, angular);
  int           image{};
  auto          update = [&](int id) { image = id; };
  MotionContext tick{.extended = true, .image = update};
  stopped.step(tick);
  check(stopped.get_pattern() && image == 0 && stopped.move_frame() == 1);
  stopped.step(tick);
  check(stopped.get_direction_angle() == 270. && near(stopped.get_position_y(), -1.) && image == 17);
  stopped.cancel_movement();
  stopped.step(tick);
  check(!stopped.get_pattern() && stopped.move_frame() == 3);
  MovePattern xy{&stopped, MoveKind::xy};
  xy.set_speed_x(3);
  xy.set_speed_y(-4);
  xy.set_rotation({.angle = 90.});
  stopped.set_pattern(xy);
  stopped.set_speed_value(10.);
  auto const velocity = stopped.get_pattern()->velocity();
  check(near(velocity.x, 8.) && near(velocity.y, 6.));
  stopped.set_direction_angle(180.);
  check(near(stopped.get_pattern()->velocity().x, -10.));
  MovePattern weight{&line, MoveKind::line};
  weight.extended();
  weight.set_at_wait({11., 0.}, {.weight = 2., .max_speed = 1.});
  line.set_pattern(weight);
  for (int i{}; i < 8; ++i) line.step();
  check(line.get_position_x() == 11.);

  MotionBody  item;
  MovePattern homing{&item, MoveKind::other};
  homing.set_item_move_type(ItemMoveKind::to_player);
  item.set_pattern(homing);
  bool          alive{true};
  auto          player = []() -> MotionContext::Point { return Position{100., 0.}; };
  auto          live   = [&] { return alive; };
  MotionContext ctx{.player_position = player, .player_alive = live, .extended = true};
  item.step(ctx);
  check(near(item.get_position_x(), 6.075));
  item.step(ctx);
  check(near(item.get_position_x(), 12.225));
  alive = false;
  item.step(ctx);
  check(near(item.get_position_x(), 12.225) && item.get_position_y() > 0.);
}

auto laser_geometry() -> void {
  constexpr auto mode = col::Geometry::ph3sx_obb;
  HitLine        beam{
    { 0., 0.},
    {10., 0.},
    4.
  };
  check(col::intersect(HitCircle{5., 3., 1.}, beam, mode));
  check(!col::intersect(HitCircle{5., 3.01, 1.}, beam, mode));
  check(col::intersect(HitCircle{5., 3.01, 1.}, beam));
  check(col::intersect(HitCircle{10.6, 2.7, 1.}, beam, mode));
  check(!col::intersect(HitCircle{10.8, 2.8, 1.}, beam, mode));
  check(
    col::intersect(
      beam,
      HitLine{
        {5., -4.},
        {5.,  4.},
        1.
  },
      mode
    )
  );
  check(
    col::intersect(
      beam,
      HitLine{
        {11., -4.},
        {11.,  4.},
        1.
  },
      mode
    )
  );

  IntersectionSpace field{
    {320, 640},
    mode
  };
  using enum col::TargetType;
  auto add = [&](auto shape, unsigned id, col::TargetType type) {
    field.add(
      TargetEntry{
        shape, col::OwnerRef{id, 1, col::OwnerKind::legacy_slot, type, col::enemy_to_shot}
    }
    );
  };
  add(
    HitLine{
      {10., 500.},
      {30., 500.},
      4.
  },
    1,
    player_shot
  );
  add(HitCircle{15., 503., 1.}, 2, enemy);
  add(HitCircle{15., 503.5, 1.}, 3, enemy);
  add(
    HitLine{
      {20., 490.},
      {20., 510.},
      1.
  },
    4,
    enemy
  );
  std::vector<unsigned> hits;
  auto                  visit = [&](auto a, auto b, auto) {
    check(a.id == 1);
    hits.push_back(b.id);
  };
  field.check_target_list(engine::simd::Plan{}, visit, [](auto) { return true; }, [] { return 0; });
  ranges::sort(hits);
  check(hits == std::vector<unsigned>{2, 4});
  engine::world::CurveHistory classic, modern;
  for (int i{}; i < 5; ++i) {
    auto x = static_cast<double>(i);
    classic.push({x, 0.}, 5, false);
    modern.push({x, 0.}, 5, true);
  }
  classic.push({5., 0.}, 2, false);
  modern.push({5., 0.}, 2, true);
  check(classic.size() == 5 && modern.size() == 2 && classic[4].x == 1. && modern[1].x == 4.);
}

auto extended_shot_data() -> void {
  ShotDataTable              table;
  constexpr std::string_view source{R"(shot_image="s.png"
delay_id=4
ShotData { id=1 rect=(0,0,6,9) render=SHADOW }
ShotData { id=2 collision=(1.5,-2.25,3.5) delay_id=5 render=ALPHA_INV }
ShotData { id=3 rect=(0,0,88,88) AnimationData { animation_data=(2,1,2,11,16,0) animation_data=(2,2,3,8,9) } }
ShotData { id=4 AnimationData { animation_data=(8,1,2,6,7) } rect=(2,3,9,10) }
ShotData { id=5 delay_rect=(8,5,9,7) render=INV_DESTRGB }
ShotData { id=2147483647 collision=(12,13) }
)"};
  check(parse_shot_data(source, "a/test.txt", table, [](auto const&) { return 0; }, true).has_value());
  auto const& a = *table.entries[1];
  auto const& b = *table.entries[2];
  check(a.delay_id == 4 && a.delay_color == 0xffffffffu && a.collisions.front().radius == -1.);
  check(a.render_blend == 6 && b.render_blend == 8 && b.delay_id == 5);
  auto const& c = b.collisions.front();
  check(c.radius == 1.5 && c.dx == -2.25 && c.dy == 3.5);
  auto const& d = *table.entries[3];
  check(d.rect_at(2) == RectI{1, 2, 11, 16} && d.rect_at(3) == RectI{2, 3, 8, 9});
  check(d.collisions.front().radius == 10.f / 3.f - 3.f);
  auto const& e = *table.entries[4];
  check(e.rect_at(3) == RectI{2, 3, 9, 10} && e.total_frames == 1);
  check(table.entries[5]->delay_rect.left == -1 && table.entries[5]->render_blend == 1);
  check(table.entries[5]->collisions.front().radius == 0.);
  check(table.entries.size() == 2147483648uz && !table.entries[2147483646]);
  check(table.entries[2147483647]->collisions.front().radius == 0.);
  constexpr std::string_view invalid{R"(shot_image="s.png"
ShotData { id=2 AnimationData { animation_data=(1,2,3) } }
)"};
  check(!parse_shot_data(invalid, "a/test.txt", table, [](auto const&) { return 0; }, true));
  check(table.entries[2].get() == &b);
}

void hits() {
  HitShapes a, b;
  a.circles.push_back({0, 0, 2});
  b.circles.push_back({5, 0, 3});
  check(IntersectionSpace::is_intersected(a, b));
  b.clear();
  b.lines.emplace_back(HitLine::Point{2, 0}, HitLine::Point{8, 0}, 1);
  check(IntersectionSpace::is_intersected(b, a));
  a.circles.front() = {5, 3, 2};
  check(!IntersectionSpace::is_intersected(a, b) && !IntersectionSpace::is_intersected(b, b));
  a.circles.front().y = std::nextafter(3., 0.);
  check(IntersectionSpace::is_intersected(a, b));
  IntersectionSpace space({640, 480});
  auto              add = [&](unsigned id, col::TargetType type, std::uint8_t flags = 0) {
    space.add(
      TargetEntry{
        HitCircle{90, 80, 5},
        col::OwnerRef{id, 4, col::OwnerKind::legacy_slot, type, flags}
    }
    );
  };
  using enum col::TargetType;
  add(1, player);
  add(2, player_shot);
  add(3, player_spell, col::erase_shot);
  add(4, enemy, col::enemy_to_shot);
  add(5, enemy, col::enemy_to_player);
  add(6, enemy_shot);
  check(space.points().empty() && space.target_count() == 8);
  std::vector<unsigned> pairs;
  auto                  hit = [&](auto first, auto second, TargetKind kind) {
    check(first.generation == 4 && second.generation == 4);
    check(kind==(second.id==6?TargetKind::enemy_shot:second.id==5?TargetKind::enemy_to_player:TargetKind::enemy_to_shot));
    pairs.push_back(first.id * 10 + second.id);
  };
  auto run = [&] {
    return space.check_target_list(engine::simd::Plan{}, hit, [](auto) { return true; }, [] { return 0; });
  };
  check(run().registrations == 8);
  check(pairs == std::vector<unsigned>{15, 16, 24, 34, 36});
  check(space.target_count() == 0 && space.points().size() == 1 && space.points()[0].id == 4);
  check(run().registrations == 0 && space.points().empty() && pairs.size() == 5);
}

void tables() {
  std::string_view const source = R"(#UserShotData
// test table
shot_image="./s.png"
delay_color=(1,2,3)
ShotData {
 id=1 rect=(0,0,30,60) collision=4 collision=(2,-1,3)
 render=MULTIPLY delay_render=ADD_ARGB alpha=98
 angular_velocity=rand(-2.5,4) fixed_angle=true
 AnimationData {
 animation_data=(2,10,11,12,13)
 animation_data=(3,20,21,22,23)
 }
}
delay_rect=(2,3,4,5)
ShotData /* two */ {id=3 rect=(0,0,30,60) angular_velocity=-1.5 delay_color=(4,5,6)}
)";
  ShotDataTable          shots;
  int                    calls{};
  auto                   resolve = [&](std::string const& image) {
    ++calls;
    check(image == "assets/s.png");
    return 0;
  };
  auto parse = [&](std::string_view bytes) { return parse_shot_data(bytes, "assets/test.txt", shots, resolve); };
  check(parse(source).has_value());
  check(shots.entries.size() == 4 && !shots.entries[2] && shots.textures[0] == "assets/s.png");
  auto const one = shots.entries[1];
  check(one->rect == RectI{0, 0, 30, 60} && one->delay_rect == RectI{2, 3, 4, 5} && one->delay_color == 0xff010203u);
  check(
    one->texture_index == 0
    && one->render_blend == 4
    && one->delay_render_blend == 3
    && one->alpha == 98
    && one->is_alpha_set
  );
  check(
    one->collisions.size() == 2
    && one->collisions[0].radius == 4
    && one->collisions[1].dx == -1
    && one->collisions[1].dy == 3
  );
  check(one->fixed_angle && one->angular_velocity_rand_min == -2.5 && one->angular_velocity_rand_max == 4);
  check(
    one->total_frames == 5 && one->rect_at(2).left == 10 && one->rect_at(3).left == 20 && one->rect_at(5).left == 10
  );
  auto const& three = *shots.entries[3];
  check(three.collisions[0].radius == 7 && three.rect_at(100) == three.rect);
  check(three.delay_color == 0xff040506u && three.angular_velocity == -1.5 && !three.is_alpha_set);
  auto bad = parse("shot_image=\"./s.png\"\nShotData {id=1 rect=(1,2)}");
  check(!bad && bad.error() == "Invalid argument count" && shots.error_line == 2);
  check(!parse("ShotData { id=1") && !parse("ShotData {id=3}") && calls == 1 && shots.entries[1] == one);
  check(parse("shot_image=\"./s.png\"\nShotData {id=1 collision=6}").has_value());
  check(
    shots.entries[1] != one
    && shots.entries[1]->delay_color == one->delay_color
    && shots.entries[1]->delay_rect.left == -1
  );
  check(shots.entries[3].get() == &three);
  check(parse(R"(shot_image="./s.png"
ShotData {id=4 rect=(-3.9,+2.4,8e2,10) angular_velocity=rand(+1.25,-2.5e-1)}
ShotData {id=5 rect=(-99999999999,0,99999999999,8) collision=2 angular_velocity=-4.5e-}
ShotData {id=7 collision=(3.9,-4.6,6.5) render=SHADOW delay_id=8 delay_render=INV_DESTRGB}
)")
          .has_value());
  auto const& four = *shots.entries[4];
  check(four.rect == RectI{-3, 2, 8, 10});
  check(four.angular_velocity_rand_min == 1.25 && four.angular_velocity_rand_max == -.25);
  auto const& five = *shots.entries[5];
  check(five.rect.left == std::numeric_limits<int>::min() && five.rect.right == std::numeric_limits<int>::max());
  check(five.angular_velocity == -4.5);
  check(centered(five.rect).right == std::numeric_limits<int>::max());
  check(centered_f(five.rect).left == -2147483648.f);
  auto const& seven   = *shots.entries[7];
  auto const& classic = seven.collisions.front();
  check(classic.radius == 3. && classic.dx == -4. && classic.dy == 6.);
  check(seven.render_blend == 1 && seven.delay_id == -1 && seven.delay_render_blend == 7);
  auto long_token =
    std::string("shot_image=\"./s.png\"\nShotData {id=6 angular_velocity=1") + std::string(1200, '0') + "e-1200}";
  check(parse(long_token).has_value() && shots.entries[6]->angular_velocity == 1.);
  ItemDataTable          items;
  std::string_view const text = R"(#UserItemData
item_image="./../../img/file.png"
ItemData {id=2 type=5 out=(1,2,3,4) rect=(1,1,20,20) render=ADD alpha=80
AnimationData {animation_data=(1,1,2,3,4) animation_data=(3,5,6,7,8)}}
ItemData {id=7}
)";
  check(parse_item_data(text, "root/sub/defs.txt", items, [](auto const& path) {
    check(path == "root/sub/../../img/file.png");
    return 0;
  }).has_value());
  auto const& item = *items.entries[2];
  check(item.type_item == 5 && item.out_rect == RectI{1, 2, 3, 4} && item.render_blend == 2 && item.alpha == 80);
  check(
    item.rect_at(1).left == 1
    && item.rect_at(2).left == 5
    && item.rect_at(4).left == 1
    && items.entries[7]->type_item == 7
  );
  check(!parse_item_data(text, "defs.txt", items, [](auto const&) { return -1; }));
  check(parse_item_data("item_image=\".\\a.png\"\nItemData {id=1}", "root/sub/defs.txt", items, [](auto const& path) {
    check(path == "root/sub/a.png");
    return 0;
  }).has_value());
  check(parse_item_data("item_image=\"dir./a.png\"\nItemData {id=1}", "root/sub/defs.txt", items, [](auto const& path) {
    check(path == "dir./a.png");
    return 0;
  }).has_value());
}

void projectiles() {
  using engine::math::Vec3;
  engine::world::ShotColumns<Vec3, int> shots;
  auto                                  r = shots.append({1, 0, 1, 0, 0, false});
  ShotCore                              shot{shots, r};
  MotionBody                            body;
  body.set_speed_value(5);
  shots.delay[r]   = 1;
  shots.spin[r]    = 2.5;
  shots.expiry[r]  = 10;
  int     reserved = 0;
  Removal result{};
  auto    tick = [&] {
    shot.advance(body, nullptr, {[&] { body.step(); }, [](int) { check(false); }, [&] { ++reserved; }, [&] {
      result = shot.finish(true, [&] { return shot.geometry(body, nullptr).outside({0, 0, 5, 10}); });
    }, [] { return false; }});
  };
  tick();
  check(body.get_position_x() == 0 && shots.delay[r] == 0 && shots.angle[r].z == 2.5f && reserved == 0);
  tick();
  check(body.get_position_x() == 5 && shots.angle[r].z == 5 && reserved == 1 && result == Removal::none);
  tick();
  check(result == Removal::clip && shots.expiry[r] == 8);
  shots.life[r] = 2;
  shot.hit(col::TargetType::enemy, false, [] { check(false); }, [] { return false; });
  check(shots.life[r] == 1);
  shot.hit(col::TargetType::player, false, [] { check(false); }, [] { return false; });
  check(shots.graze[r] == shots.interval[r]);
  ShotDataEntry def;
  def.collisions = {
    {4, 2, 0},
    {2, 0, 0}
  };
  HitShapes shapes;
  shot.geometry(body, nullptr).targets(shapes, def, 0, false);
  check(shapes.circles.size() == 2 && shapes.circles[0].y == 2 && shapes.circles[1].x == 10);

  struct Entry {
    unsigned id;
  };

  std::array<Entry, 4> list{
    {{0}, {1}, {2}, {3}}
  };
  std::array<ShotLocation, 4> locations{
    {{{3, 4}, 1, 1}, {{0, 0}, spell_resist, 1}, {{5, 1}, 1, 1}, {{0, 2}, 1, 0}}
  };
  std::vector<unsigned> ids;
  auto                  resolve = [&](Entry e) { return &locations[e.id]; };
  ShotArea{
    1, {0, 0},
     5, true
  }
    .visit(list, resolve, [&](auto id) { ids.push_back(id); });
  check(ids == std::vector<unsigned>{0});
  ids.clear();
  ShotArea{
    2, {0, 0},
     5, false
  }
    .visit(list, resolve, [&](auto id) { ids.push_back(id); });
  check(ids == std::vector<unsigned>{0, 1, 3});
  check(
    removal_mode(3) == Removal::immediate && removal_mode(4) == Removal::fade && removal_mode(5) == Removal::to_item
  );
  int rewards = 0;
  shot.geometry(body, nullptr).convert(false, [](double x, double y) {
    check(x == 10 && y == 0);
  }, [&](double, double) { ++rewards; });
  check(rewards == 1);
  for (auto x: {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -1.e100}) {
    auto invalid = shot.geometry(body, nullptr);
    invalid.pos  = {x, -3.75};
    invalid.convert(true, [](double px, double py) { check(px == 0 && py == -3); }, [](double, double) {});
  }
  auto     line = shots.append({2, 0, 1, 0, 0, false}, Beam::straight);
  ShotCore laser{shots, line};
  auto     i     = shots.laser_row[line];
  auto&    beams = shots.lasers;
  beams.set_width(i, 16);
  beams.set_length(i, 100);
  beams.direction[i]  = 0;
  beams.trim_start[i] = 7;
  beams.trim_end[i]   = 12;
  auto g              = laser.geometry(body, nullptr);
  g.targets(shapes, def, 0, false);
  check(shapes.lines.empty());
  beams.growth[i] = 1;
  g.targets(shapes, def, 0, false);
  check(shapes.lines.size() == 1 && shapes.lines[0].x == 17 && shapes.lines[0].u == 98 && shapes.lines[0].width == 4);
  shots.expiry[line] = 0;
  check(laser.finish(true, [] { return false; }) == Removal::fade);
  ShotStyle  settings;
  ShotCore   typed{shots, line, true, &settings};
  auto const strike = [&] { typed.hit(col::TargetType::enemy, false, [] { check(false); }, [] { return false; }); };
  shots.life[line]  = 1.5;
  shots.rules[line].resist = true;
  strike();
  check(shots.life[line] == 1.5);
  shots.rules[line].resist = false;
  strike();
  strike();
  check(shots.life[line] == -.5 && typed.finish(true, [] { return true; }) == Removal::immediate);
  shots.life[line] = 1;
  check(typed.finish(true, [] { return false; }) == Removal::fade);
  settings.expiry = Removal::to_item;
  check(typed.finish(true, [] { return false; }) == Removal::to_item);
  shots.delay[line]        = 1;
  beams.growth[i]          = .05;
  auto const advance_laser = [&] {
    typed.advance(body, nullptr, {[] {}, [](int) {}, [] {}, [] {}, [] { return false; }});
  };
  advance_laser();
  check(shots.delay[line] == 0 && beams.growth[i] == .05f);
  advance_laser();
  check(beams.growth[i] == .05f + .1f);
  // StgStraightLaserObject::Work, including the first active tick and both saturation limits.
  for (int wait: {0, 1, 15}) {
    shots.age[line]   = 0;
    shots.delay[line] = wait;
    beams.growth[i]   = .05f;
    auto growth       = wait ? .05f : 1.f;
    for (int frame{}; frame < 30; ++frame) {
      growth = frame < wait ? ranges::max(.05f, growth - .1f) : ranges::min(1.f, growth + .1f);
      advance_laser();
      check(beams.growth[i] == growth && shots.delay[line] == ranges::max(0, wait - frame - 1));
    }
  }
  shapes.clear();
  settings.scale_x = 2;
  settings.scale_y = .5;
  typed.geometry(body, nullptr).targets(shapes, def, 0, true);
  check(
    shapes.lines.size() == 1 && shapes.lines[0].x == 12.5 && shapes.lines[0].u == 57.5 && shapes.lines[0].width == 8
  );
  auto curve = shots.append({3, 0, 1, 0, 0, false}, Beam::curve);
  auto index = shots.laser_row[curve];
  beams.set_length(index, 4);
  beams.set_width(index, 8);
  engine::world::CurveHistory history;
  ShotCore                    trail{shots, curve};
  shots.delay[curve] = 2;
  for (int j = 0; j < 10; ++j)
    trail.advance(body, &history, {[&] { body.step(); }, [](int) {}, [] {}, [] {}, [] { return false; }});
  check(history.size() == 4 && history[0].x == 60 && history[3].x == 45);
  shapes.clear();
  trail.geometry(body, &history).targets(shapes, def, 0, false);
  check(shapes.lines.size() == 3);
  QuadBatchBuilder batch;
  {
    QuadBatchBuilder                 expanded{.vertices = {}, .extended = true};
    std::array<TransformedVertex, 4> quad{};
    for (int k{}; k < 11000; ++k) {
      batch.append(quad);
      expanded.append(quad);
    }
    check(batch.vertices.size() == QuadBatchBuilder::limit && expanded.vertices.size() == 66000);
    check(modulate(0x80ffffffu, std::numeric_limits<double>::quiet_NaN(), false) == 0);
    batch.clear();
  }
  def.rect = {0, 0, 8, 16};
  ShotDraw draw{
    {60, 0},
    0, 0, {},
    {1, 1, 1},
    0xffffffffu, 1, 0, -1, 0, 0, 0, Beam::curve, beams, index, &history
  };
  draw.render(def, {64, 64}, engine::math::identity(), [&](int mode) {
    check(mode == 3);
    return &batch;
  });
  check(batch.vertices.size() == 18 && batch.vertices[1].position.x == batch.vertices[6].position.x);
  batch.clear();
  auto missing = trail.geometry(body, nullptr);
  shapes.clear();
  missing.targets(shapes, def, 0, false);
  check(!missing.outside({}) && shapes.lines.empty());
  auto never = [](double, double) { check(false); };
  missing.convert(true, never, never);
  trail.advance(body, nullptr, {[] { check(false); }, [](int) {}, [] {}, [] { check(false); }, [] { return false; }});
  history.push(history[0], 4);
  draw.render(def, {64, 64}, engine::math::identity(), [&](int) { return &batch; });
  check(!batch.vertices.empty());
  for (auto const& p: batch.vertices)
    check(std::isfinite(p.position.x) && std::isfinite(p.position.y) && std::isfinite(p.position.z));
  batch.clear();
  draw.render(def, {0, 64}, engine::math::identity(), [&](int) { return &batch; });
  batch.quad(def.rect, centered(def.rect), {16, 0}, 0, engine::math::identity());
  check(batch.vertices.empty());
  batch.quad(def.rect, centered(def.rect), {16, 32}, modulate(0x80402010u, .5, true), engine::math::identity());
  auto& v = batch.vertices;
  check(v.size() == 6 && v[0].position.x == -4.5f && v[0].position.y == -8.5f && v[0].diffuse_color == 0x40402010u);
  check(v[1].texcoord.y == .5f && v[2].texcoord.x == .5f && modulate(0x80402010u, .5, false) == 0x40201008u);
  def.rect = {0, 0, 15, 15};
  ShotDraw centered_draw{
    .position     = {100.3, 100.7},
    .direction    = 0,
    .z            = 0,
    .angle        = {},
    .scale        = {1, 1, 1},
    .color        = 0xffffffffu,
    .age          = 0,
    .delay        = 10,
    .fade         = -1,
    .blend        = 0,
    .source_blend = 0,
    .delay_blend  = 0,
    .form         = Beam::normal,
    .beams        = beams,
    .slot         = index,
    .curve        = nullptr,
    .subpixel     = true
  };
  {
    auto fading     = centered_draw;
    fading.delay    = 0;
    fading.extended = true;
    fading.fade     = 15;
    ShotDataEntry translucent;
    translucent.rect  = def.rect;
    translucent.alpha = 128;
    batch.clear();
    fading.render(translucent, {64, 64}, engine::math::identity(), [&](int) { return &batch; });
    check(batch.vertices.size() == 6 && batch.vertices.front().diffuse_color == 0x40ffffffu);
  }
  // zlabel StgShot.cpp, normal Work and Render. Derive the four
  // corners from the direction vector, independently of the engine matrix.
  for (bool fractional: {false, true}) {
    for (auto fixed: {false, true}) {
      for (auto heading: {-760., 0., 47., 1080.}) {
        for (auto wait: {0, 30}) {
          ShotDataEntry sprite;
          sprite.rect = sprite.delay_rect = {4, 8, 20, 16};
          sprite.fixed_angle              = fixed;
          sprite.delay_color              = 0x7f801020u;
          sprite.alpha                    = 128;
          auto reference                  = centered_draw;
          reference.extended              = true;
          reference.subpixel              = fractional;
          reference.direction             = heading;
          reference.angle.z               = 21.f;
          reference.scale                 = {-1.75f, 3.f, 1.f};
          reference.delay                 = wait;
          reference.fade                  = wait ? -1 : 15;
          batch.clear();
          reference.render(sprite, {64, 64}, engine::math::identity(), [&](int) { return &batch; });
          check(batch.vertices.size() == 6);
          auto const theta  = (21. + (fixed ? 0. : heading + 90.)) * std::numbers::pi / 180.;
          auto const cosine = std::cos(theta), sine = std::sin(theta);
          for (auto k: {0u, 1u, 2u, 5u}) {
            auto const  right = k >= 2, bottom = k % 2 == 1;
            auto const  dx     = (right ? 8. : -8.) * (wait ? 2. : -1.75);
            auto const  dy     = (bottom ? 4. : -4.) * (wait ? 2. : 3.);
            auto const& corner = batch.vertices[k];
            check(std::abs(corner.position.x - (99.8 + dx * cosine - dy * sine)) < .001);
            check(std::abs(corner.position.y - (100.2 + dx * sine + dy * cosine)) < .001);
            check(corner.texcoord.x == (right ? 20.f : 4.f) / 64.f);
            check(corner.texcoord.y == (bottom ? 16.f : 8.f) / 64.f);
            check(corner.diffuse_color == (wait ? 0x7f801020u : 0x40ffffffu));
          }
        }
      }
    }
  }
  for (auto [delay, scale]: {
         std::pair{23, 2.f},
         std::pair{ 0, .5f}
  }) {
    centered_draw.delay = delay;
    centered_draw.scale = {scale, scale, 1};
    for (float angle: {0.f, 45.f, 90.f, 180.f}) {
      centered_draw.angle.z = angle;
      batch.clear();
      centered_draw.render(def, {64, 64}, engine::math::identity(), [&](int) { return &batch; });
      check(batch.vertices.size() == 6);
      engine::math::Vec2 center{};
      for (auto const& vertex: batch.vertices) {
        center.x += vertex.position.x / 6.f;
        center.y += vertex.position.y / 6.f;
      }
      check(std::abs(center.x - 99.8f) < 1e-4f && std::abs(center.y - 100.2f) < 1e-4f);
    }
  }
  for (auto offset: {
         std::array{ .5f,  .5f},
         std::array{-.5f, -.5f}
  }) {
    def.rect                   = offset[0] > 0 ? RectI{0, 128, 63, 191} : RectI{1, 1, 64, 64};
    centered_draw.pivot_offset = offset;
    centered_draw.delay        = 0;
    centered_draw.scale        = {1, 1, 1};
    for (float angle: {0.f, 45.f, 90.f, 180.f, 270.f}) {
      centered_draw.angle.z = angle;
      batch.clear();
      centered_draw.render(def, {256, 256}, engine::math::identity(), [&](int) { return &batch; });
      check(batch.vertices.size() == 6);
      auto const& a      = batch.vertices[0];
      auto const& b      = batch.vertices[2];
      auto const& c      = batch.vertices[1];
      auto const  u      = (32. / 256. - a.texcoord.x) / (b.texcoord.x - a.texcoord.x);
      auto const  factor = ((offset[0] > 0 ? 160. : 32.) / 256. - a.texcoord.y) / (c.texcoord.y - a.texcoord.y);
      auto const  px = a.position.x + u * (b.position.x - a.position.x) + factor * (c.position.x - a.position.x) + .5;
      auto const  py = a.position.y + u * (b.position.y - a.position.y) + factor * (c.position.y - a.position.y) + .5;
      check(std::abs(px - 100.3) < 1e-4 && std::abs(py - 100.7) < 1e-4);
    }
  }
  def.rect                   = {0, 0, 15, 15};
  centered_draw.pivot_offset = {};
  batch.clear();
  batch.quad({0, 0, 15, 15}, RectF{-7.5f, -7.5f, 7.5f, 7.5f}, {64, 64}, 0xffffffffu, engine::math::identity(), true);
  check(batch.vertices.size() == 6 && batch.vertices[0].position.x == -8.f && batch.vertices[0].position.y == -8.f);
  beams.width[index]  = 4;
  beams.tail_x[index] = 120.65;
  beams.tail_y[index] = 100.7;
  ShotDraw loose_draw{
    .position     = {100.3, 100.7},
    .direction    = 0,
    .z            = 0,
    .angle        = {},
    .scale        = {1, 1, 1},
    .color        = 0xffffffffu,
    .age          = 0,
    .delay        = 0,
    .fade         = -1,
    .blend        = 0,
    .source_blend = 0,
    .delay_blend  = 0,
    .form         = Beam::loose,
    .beams        = beams,
    .slot         = index,
    .curve        = nullptr,
    .subpixel     = true
  };
  batch.clear();
  loose_draw.render(def, {64, 64}, engine::math::identity(), [&](int) { return &batch; });
  check(batch.vertices.size() == 6);
  auto const beam_dx = batch.vertices[0].position.x - batch.vertices[1].position.x;
  auto const beam_dy = batch.vertices[0].position.y - batch.vertices[1].position.y;
  check(std::abs(std::hypot(beam_dx, beam_dy) - 20.35f) < 1e-4f);

  auto span_width = [](QuadBatchBuilder const& quad) {
    check(quad.vertices.size() == 6);
    auto const& a = quad.vertices[0].position;
    auto const& b = quad.vertices[2].position;
    return std::hypot(a.x - b.x, a.y - b.y);
  };
  beams.width[index]   = 17;
  beams.source[index]  = 1;
  def.delay_rect       = def.rect;
  auto emitter         = loose_draw;
  emitter.form         = Beam::straight;
  emitter.source_blend = 1;
  for (double angle: {0., 45., 90., 180.}) {
    beams.direction[index] = angle;
    QuadBatchBuilder body_batch, source;
    emitter.render(def, {64, 64}, engine::math::identity(), [&](int mode) {
      return mode == emitter.source_blend ? &source : &body_batch;
    });
    check(std::abs(span_width(source) * .5f - 17.f * 2 / 3) < 1e-4f);
    engine::math::Vec2 centroid{};
    for (auto corner: {0u, 1u, 2u, 5u}) {
      centroid.x += source.vertices[corner].position.x * .25f;
      centroid.y += source.vertices[corner].position.y * .25f;
    }
    check(std::abs(centroid.x - 99.8f) < 1e-4f && std::abs(centroid.y - 100.2f) < 1e-4f);
  }
  // Reference the sx centered frame axes independently of the production matrix.
  auto beam_oracle = [&](ShotDraw test, float sx, float sy, int width, int length, double angle) {
    auto const straight    = test.form == Beam::straight;
    test.extended          = true;
    test.scale             = {sx, sy, 0.f};
    beams.width[index]     = width;
    beams.length[index]    = length;
    beams.source[index]    = 0;
    beams.direction[index] = angle;
    auto const radians     = angle * std::numbers::pi / 180.;
    auto const x = std::cos(radians), y = std::sin(radians);
    beams.tail_x[index] = test.position.x + length * x;
    beams.tail_y[index] = test.position.y + length * y;
    QuadBatchBuilder output;
    test.render(def, {64, 64}, engine::math::identity(), [&](int) { return &output; });
    if (!straight && (!length || !width)) {
      check(output.vertices.empty());
      return;
    }
    check(output.vertices.size() == 6);
    auto const transverse = (straight ? ranges::max(2., std::abs(width) * beams.growth[index]) : width) * sx;
    auto const extent     = static_cast<double>(length) * sy;
    auto const mid        = (straight ? extent : length) * .5;
    for (auto k: {0u, 1u, 2u, 5u}) {
      auto const  right = k >= 2, bottom = k % 2 == 1;
      auto const  u            = (right ? .5 : -.5) * transverse * (straight ? -1. : 1.);
      auto const  longitudinal = mid + (bottom ? .5 : -.5) * extent * (straight ? -1. : 1.);
      auto const& vertex       = output.vertices[k];
      check(std::abs(vertex.position.x - (test.position.x + x * longitudinal + y * u - .5)) < .001);
      check(std::abs(vertex.position.y - (test.position.y + y * longitudinal - x * u - .5)) < .001);
      check(vertex.texcoord.x == static_cast<float>(right ? def.rect.right : def.rect.left) / 64.f);
      check(vertex.texcoord.y == static_cast<float>(bottom ? def.rect.bottom : def.rect.top) / 64.f);
    }
  };
  for (auto pixel: {false, true}) {
    emitter.subpixel = loose_draw.subpixel = pixel;
    for (auto angle: {0., -90., 45., 36045.}) {
      beams.growth[index] = .05;
      beam_oracle(emitter, 1.f, 1.f, 1, 90, angle);
      beam_oracle(emitter, 1.f, 1.f, 0, 0, angle);
      beams.growth[index] = 1.;
      for (auto sx: {-1.8f, 1.8f, 0.f, .0001f}) {
        beam_oracle(emitter, sx, 3.2f, 75, 90, angle);
        beam_oracle(loose_draw, sx, 3.2f, 75, 90, angle);
      }
      beam_oracle(loose_draw, 1.f, 1.f, 0, 90, angle);
      beam_oracle(loose_draw, 1.f, 1.f, 1, 0, angle);
    }
  }
  {
    // Effect vertices carry white diffuse. Only ICOLOR receives the object tint.
    auto colored     = emitter;
    colored.extended = colored.subpixel = true;
    colored.color                       = 0x80402010u;
    colored.scale                       = {-1.8f, 3.2f, 0.f};
    beams.width[index]                  = 75;
    beams.length[index]                 = 90;
    beams.direction[index]              = 0.;
    beams.growth[index]                 = 1.;
    QuadBatchBuilder::Parameters params;
    QuadBatchBuilder             local{.vertices = {}, .extended = true, .parameters = &params};
    colored.render(def, {64, 64}, engine::math::identity(), [&](int) { return &local; });
    check(
      local.vertices.size() == 6 && params.tint == scale_alpha(colored.color, static_cast<float>(def.alpha) / 255.f)
    );
    for (auto const& point: local.vertices) check(point.diffuse_color == 0xffffffffu);
    auto point        = local.vertices[0].position;
    point.x          += .5f;
    point.y          += .5f;
    auto const corner = engine::math::mul(point, params.world);
    check(std::abs(corner.x - 388.3f) < .001f && std::abs(corner.y - 168.2f) < .001f);
  }
  {
    // StgCurveLaserObject::Render. Four strips, five vertices per edge, including
    // the repeated closing position whose alpha belongs to the trailing edge.
    auto ribbon     = emitter;
    ribbon.form     = Beam::curve;
    ribbon.extended = ribbon.subpixel = true;
    ShotStyle style;
    style.smooth       = 1;
    ribbon.style       = &style;
    ribbon.scale       = {-2, 1, 1};
    beams.width[index] = 8;
    beams.tip[index]   = .5;
    ShotDataEntry strip;
    strip.rect  = {0, 0, 16, 16};
    strip.alpha = 255;
    for (bool closed: {false, true}) {
      engine::world::CurveHistory nodes;
      for (auto x = closed ? 3 : 4; x >= 0; --x) nodes.push({10. * x, 0.}, 5);
      ribbon.curve      = &nodes;
      style.tip_connect = closed;
      style.nodes.resize(nodes.size());
      style.nodes[1].width = .125f;
      QuadBatchBuilder output;
      ribbon.render(strip, {16, 16}, engine::math::identity(), [&](int) { return &output; });
      check(output.vertices.size() == 24);
      constexpr std::array opacities{127u, 255u, 255u, 127u, 63u};
      for (auto n = 0u; n < 5; ++n) {
        auto const& left    = output.vertices[n ? (n - 1) * 6 + 1 : 0];
        auto const  reverse = closed && n != 1 && n != 2;
        auto const  offset  = (n == 1 ? 2.f : 8.f) * (reverse ? 1.f : -1.f);
        check(
          left.position.y == offset - .5f && left.texcoord.x == 0 && left.texcoord.y == static_cast<float>(n) * .25f
        );
        check((left.diffuse_color >> 24u) == opacities[n]);
      }
    }
  }
  engine::world::CurveHistory segment;
  segment.push({0, 0}, 2);
  segment.push({12, 16}, 2);
  beams.width[index] = 15;
  draw.curve         = &segment;
  for (bool subpixel: {false, true}) {
    draw.subpixel = subpixel;
    batch.clear();
    draw.render(def, {64, 64}, engine::math::identity(), [&](int) { return &batch; });
    check(std::abs(span_width(batch) - (subpixel ? 15.f : 14.f)) < 1e-4f);
  }
}

void pickups() {
  for (auto score: std::array<std::int64_t, 3>{0, -123, std::numeric_limits<std::int64_t>::min()}) {
    int count{};
    digits(score, {}, [&](Digit digit) {
      ++count;
      check(digit.src.left == 0 && digit.src.right == 35);
    });
    check(count == 1);
  }
  engine::world::ItemColumns<engine::math::Vec3, int> items;
  auto                                                r = items.append({1, 0, point, 0, 0, false});
  MotionBody                                          body;
  body.set_position_x(3);
  body.set_position_y(4);
  Collection collection;

  struct Entry {
    int id;
  };

  std::vector<Entry> list{{1}};
  int                taken = 0;
  auto               work  = [&](bool normal) {
    collection.work(
      list,
      {
        {0, 0},
        5, 0
    },
      items,
      [&](Entry) { return std::optional{r}; },
      [](Entry) { check(false); },
      [&](int) { return &body; },
      [&] { return normal; },
      [&](int id) {
      check(id == 1);
      ++taken;
    }
    );
  };
  collection.options[1].intersection = false;
  collection.options[1].mask         = 0;
  work(true);
  check(!taken && !items.flags[r].attract);
  collection.options[1] = {};
  work(true);
  check(taken == 1 && items.flags[r].attract);
  work(false);
  check(taken == 1 && !items.flags[r].attract);
  check(
    ItemFrame{
      {-65, 0}
  }
      .outside({640, 480})
    && !ItemFrame{{0, -100}}.outside({640, 480})
  );
  std::string log;
  auto        collect = [&](Pickup p) {
    p.collect({[&](auto) { log += 'p'; }, [&](auto value) {
      check(value == 42);
      log += 's';
    }, [&](int, bool user) { log += user ? 'u' : 'e'; }, [&] { log += 'd'; }});
  };
  collect({bonus, false, false, 42});
  collect({spell, false, false, 0});
  collect({22, true, false, 42});
  check(log == "psdedsud");
  auto icon = item_icon(power_small, {0, -1});
  check(icon.y == 6 && icon.scale == .75 && icon.color == 0xffd10000u);
  ItemDataEntry def;
  def.rect     = {1, 2, 11, 12};
  def.out_rect = {4, 6, 10, 14};
  def.alpha    = 128;
  QuadBatchBuilder batch;
  ItemDraw{
    {20, -5},
    {},
    {2, 2, 1},
    0, 0xffffffffu, 0, 1
  }
    .render(def, {16, 16}, engine::math::identity(), batch);
  auto const& v = batch.vertices.front();
  for (bool snap: {false, true}) {
    QuadBatchBuilder output;
    ItemDraw         draw{
      .position = {20.75, 17.25},
      .angle    = {},
      .scale    = {1, 1, 1},
      .z        = 0,
      .color    = 0xffffffffu,
      .age      = 0,
      .blend    = 1,
      .snap     = snap
    };
    draw.render(def, {16, 16}, engine::math::identity(), output);
    auto const& corner = output.vertices.front().position;
    check(corner.x == (snap ? 14.5f : 15.25f) && corner.y == (snap ? 11.5f : 11.75f));
    check(draw.position.x == 20.75 && draw.position.y == 17.25);
  }
  {
    QuadBatchBuilder output{.vertices = {}, .extended = true};
    ItemDraw         draw{
      .position = {20.5, -5},
      .angle    = {},
      .scale    = {1, 1, 1},
      .z        = 0,
      .color    = 0xffffffffu,
      .age      = 0,
      .blend    = 1,
      .snap     = true
    };
    draw.render(def, {16, 16}, engine::math::identity(), output);
    check(output.vertices.empty());
    def.has_out = true;
    draw.render(def, {16, 16}, engine::math::identity(), output);
    check(output.vertices.size() == 6);
    auto const& p = output.vertices.front().position;
    check(p.x == 17.5f && p.y == .5f);
  }
  check(v.position.x == 16.5f && v.position.y == -.5f && v.texcoord.x == .25f && v.diffuse_color == 0x80ffffffu);
}

auto damage_rates() -> void {
  using enum EnemyCore::Hit;
  EnemyCore classic{.life = 200.};
  check(classic.rate_damage_shot == 100. && classic.rate_damage_spell == 100.);
  classic.apply_hit(shot, {.amount = 10.});
  classic.rate_damage_shot = 1.;
  classic.apply_hit(shot, {.amount = 100.});
  check(classic.life == 189.);

  EnemyCore sx{.direct_rates = true, .life = 200.};
  check(sx.rate_damage_shot == 1. && sx.rate_damage_spell == 1. && sx.maximum_damage == 16777216.);
  sx.begin_frame();
  sx.apply_hit(shot, {.amount = 10.});
  sx.rate_damage_shot  = .075;
  sx.rate_damage_spell = .5;
  sx.shot_rates[7]     = 2.;
  sx.apply_hit(shot, {.amount = 100., .shot_data_id = 7});
  sx.apply_hit(spell_shot, {.amount = 10., .shot_data_id = 7});
  sx.apply_hit(spell, {.amount = 10.});
  check(sx.life == 160. && sx.intersected_player_shot_count == 3);
  sx.begin_frame();
  check(sx.previous_damage == 40. && sx.intersected_player_shot_count == 0);
  sx.maximum_damage = 12.;
  sx.apply_hit(shot, {.amount = 100., .shot_data_id = 8});
  check(sx.life == 152.5);
  sx.apply_hit(spell, {.amount = 100.});
  sx.apply_hit(shot, {.amount = 100., .shot_data_id = 7});
  check(sx.life == 148.);
  sx.begin_frame();
  check(sx.previous_damage == 12.);
  sx.apply_hit(spell, {.amount = 4.});
  sx.begin_frame();
  check(sx.previous_damage == 2.);
  sx.begin_frame();
  check(sx.previous_damage == 0.);
}

auto extended_player() -> void {
  using enum PlayerState;
  PlayerCore  player{.extended = true, .enable_state_end = false, .down_state_frame = 2, .rebirth_max = 10};
  PlayerStats stats{.life = 0, .rebirth_frame = 0};
  check(player.rebirth_loss_frame == 0 && PlayerCore{}.rebirth_loss_frame == 3);
  int  deaths{}, rebirths{}, targets{};
  bool bomb{};
  auto frame{[&] {
    player.tick(stats, {[](int) { check(false); }, [] { check(false); }, [&] { return bomb; }, [&] {
      if (player.can_cast()) player.accept_spell(stats);
    }, [&] { ++targets; }, [] { return false; }, [&] { ++deaths; }, [](bool) {}, [] {}, [&] {
      ++rebirths;
      player.invincibility_frame = 3;
    }});
  }};
  check(player.begin_hit(stats) && !player.begin_hit(stats) && player.state == hit);
  frame();
  check(deaths == 1 && stats.life == -1 && stats.rebirth_frame == 10 && player.state == down && player.countdown == 2);
  frame();
  check(player.state == down && player.countdown == 1);
  frame();
  check(player.state == normal && rebirths == 1 && player.invincibility_frame == 2);
  frame();
  check(targets == 1 && !player.begin_hit(stats) && player.invincibility_frame == 1);
  frame();
  frame();
  check(targets == 3 && player.invincibility_frame == 0 && player.begin_hit(stats));
  bomb = true;
  frame();
  check(player.state == normal && deaths == 1 && stats.rebirth_frame == 10);
  player.enable_state_end = true;
  stats.rebirth_frame     = 0;
  check(player.begin_hit(stats));
  frame();
  check(player.state == end && deaths == 2);
}

void actors() {
  EnemyCore enemy{.life = 100, .rate_damage_shot = 50, .rate_damage_spell = 200};
  using Hit = EnemyCore::Hit;
  enemy.apply_hit(Hit::shot, {.amount = 10});
  enemy.apply_hit(Hit::spell_shot, {.amount = 10});
  enemy.apply_hit(Hit::spell, {.amount = 10});
  check(enemy.life == 55 && enemy.intersected_player_shot_count == 2);
  enemy.add_life(-60);
  check(enemy.dead() && enemy.life == 0);
  {
    BossSceneState<> growing;
    auto             first = std::make_unique<BossStepData>();
    first->max_life        = {5, 9};
    auto* step             = first.get();
    growing.add(0, std::move(first));
    int parts{};
    check(growing.next([](BossEvent) {}, [&](auto*, auto, double life) {
      growing.add(0, std::make_unique<BossStepData>());
      growing.add(4, std::make_unique<BossStepData>());
      check(growing.active == step && life == (++parts == 1 ? 5 : 9));
    }, [](auto) {}));
    check(parts == 2 && growing.active == step && growing.count() == 3);
  }
  BossSceneState<> scene;
  auto             add = [&](unsigned group, double life) {
    auto data      = std::make_unique<BossStepData>();
    data->max_life = {life};
    data->set_timer(2);
    data->is_spell = true;
    data->score    = 1000;
    scene.add(group, std::move(data));
  };
  add(0, 20);
  add(0, 60);
  add(2, 50);
  int loads = 0;
  scene.load([&](auto const&) { return ++loads; });
  check(loads == 3);
  using enum BossEvent;
  std::vector<BossEvent> events;
  auto                   send   = [&](BossEvent e) { events.push_back(e); };
  bool                   exists = true, done = false;
  int                    starts = 0;
  double                 hp{};
  auto                   advance = [&] {
    return scene.next(send, [&](auto const&, auto, double life) {
      hp     = life;
      exists = true;
    }, [&](auto id) { check(id == ++starts); });
  };
  auto tick = [&] {
    scene.work({send, [&] { hp = 0; }, [&] { return hp > 0; }, [&] { return exists; }}, advance, [&] { done = true; });
  };
  tick();
  check(!done && events.empty() && !starts);
  BossStepData invalid;
  invalid.score = 123;
  for (int timer: {-1, 0}) {
    invalid.set_timer(timer);
    check(invalid.current_score() == 0);
  }
  invalid.is_durable_spell = true;
  check(invalid.current_score() == 123);
  BossSceneState<> empty;
  empty.add(0, std::make_unique<BossStepData>());
  empty.steps[0][0]->max_life = {0, 0};
  check(empty.rates() == std::vector<double>{0.});
  check(advance() && hp == 20 && scene.maximum() == 80 && scene.remaining() == 2);
  check(scene.rates() == std::vector<double>{.25, 1.});
  hp = 0;
  tick();
  check(scene.active->current_score() == 500 && scene.active->ready && events.back() == gain);
  check(scene.total([&] { return hp; }) == 60);
  tick();
  check(scene.index == 0);
  exists = false;
  tick();
  check(hp == 60 && scene.index == 1);
  tick();
  tick();
  check(hp == 0 && events.back() == timeout && scene.active->ready);
  exists = false;
  tick();
  check(scene.is_last_step() && scene.step == 2);
  scene.active->is_durable_spell = true;
  tick();
  tick();
  check(scene.active->current_score() == 1000 && events.back() == gain);
  exists = false;
  tick();
  check(done);
  check(events == std::vector<BossEvent>{start, gain, end, start, timeout, end, start, timeout, gain, end});
  PlayerCore player;
  player.clip = {0, 0, 100, 100};
  for (int dx = -1; dx <= 1; ++dx)
    for (int dy = -1; dy <= 1; ++dy) {
      auto   p     = player.move({50, 50}, {dx < 0, dx > 0, dy < 0, dy > 0, false});
      double speed = dx && dy ? 4. / 1.41421356 : 4.;
      check(p.x == 50 + dx * speed && p.y == 50 + dy * speed);
    }
  auto edge = player.move({0, 100}, {true, false, false, true, true});
  check(edge.x == 0 && edge.y == 100);
  PlayerStats stats;
  bool        bomb     = false;
  int         rebirths = 0, deaths = 0, hits = 0, targets = 0;
  player.down_state_frame = 2;
  auto frame              = [&] {
    player.tick(stats, {[&](int) { ++hits; }, [] {}, [&] { return bomb; }, [&] {
      if (player.can_cast()) {
        player.accept_spell(stats);
        player.invincibility_frame = 3;
      }
    }, [&] { ++targets; }, [] { return false; }, [&] { ++deaths; }, [](bool) {}, [] {}, [&] { ++rebirths; }});
  };
  player.hit_id = 1;
  frame();
  check(player.state == PlayerState::hit && player.countdown == 14);
  bomb = true;
  frame();
  bomb = false;
  check(
    stats.rebirth_frame == 12
    && stats.life == 2
    && player.invincibility_frame == 2
    && player.state == PlayerState::normal
  );
  frame();
  frame();
  check(!targets);
  frame();
  check(targets == 1);
  stats.life          = 1;
  stats.rebirth_frame = 1;
  player.hit_id       = 3;
  frame();
  frame();
  check(stats.life == 0 && player.state == PlayerState::down && player.countdown == 1);
  frame();
  check(player.state == PlayerState::normal && rebirths == 1);
  player.hit_id = 4;
  frame();
  frame();
  check(stats.life == -1 && player.state == PlayerState::end && deaths == 2 && hits == 3);
  std::vector<double> radii;
  PlayerCore::circles({0, 0}, 2., 9., [&](auto c, bool is_graze) {
    check(is_graze == !radii.empty());
    radii.push_back(c.r);
  });
  check(radii == std::vector<double>{2, 11});
}

void replay_codec() {
  namespace fs = std::filesystem;
  ReplayData data;
  data.date = {2026, 3, 6, 4, 5, 6, 7, 890};
  check(data.date.format() == "2026/03/04 05:06");
  data.comment        = "字幕";
  data.total_score    = 9876543210LL;
  auto& stage         = data.stages[4];
  stage.main_id       = "Main";
  stage.rand_seed     = 0xf543f6aau;
  stage.player_life   = 4.5;
  stage.player_bombs  = 1.5;
  stage.player_power  = 3.75;
  stage.rebirth_frame = 9;
  stage.start_score   = 512;
  stage.graze         = 57;
  stage.point         = 13;
  stage.key_record    = {
    {7, 0, 1},
    {7, 1, 3}
  };
  check(stage.average_fps() == 0 && stage.fps_at(-1) == 0);
  stage.fps = {59.5f, 60.f};
  check(stage.average_fps() == 59.75 && stage.fps_at(0) == 59 && stage.fps_at(60) == 60);
  data.stages[1].end_frame = 10;
  auto raw                 = encode_replay(data);
  check(raw.has_value());
  auto result          = decode_replay(*raw);
  auto multilingual    = data;
  multilingual.comment = "字幕\U0001f31f";
  auto encoded         = encode_replay(multilingual);
  check(encoded.has_value());
  auto decoded = decode_replay(*encoded);
  check(decoded && decoded->comment == multilingual.comment && encode_replay(*decoded) == encoded);
  multilingual.comment = "\xff";
  check(!encode_replay(multilingual));
  check(result && result->stages.at(4).rand_seed == 0xf543f6aau);
  check(result && result->comment == data.comment && result->stages.begin()->first == 1);
  check(result->stages.at(4).key_record.back().state == 3 && encode_replay(*result) == raw);
  for (std::size_t n = 0; n < raw->size(); ++n) check(!decode_replay(std::span(*raw).first(n)));
  StageState playback;
  auto       player = playback.restore(result->stages.at(4));
  check(player.life == 4.5 && player.spell == 1.5 && player.power == 3.75 && player.rebirth_frame == 9);
  check(playback.score == 512 && playback.graze == 57 && playback.point == 13);
  auto offset = [&](std::string_view key) {
    auto found = ranges::search(*raw, std::as_bytes(std::span(key)));
    check(!found.empty());
    return static_cast<std::size_t>(found.end() - raw->begin());
  };
  auto damage = [&](std::size_t pos, int value) {
    auto copy = *raw;
    check(pos + 4 <= copy.size());
    ranges::copy(std::bit_cast<std::array<std::byte, 4>>(value), std::span{copy}.subspan(pos).begin());
    check(!decode_replay(copy));
  };
  damage(6, std::numeric_limits<int>::max());
  damage(11, -1);
  damage(offset("comment"), 3);
  damage(offset("version") + 4, 2);
  damage(offset("stageIndexList") + 8, 1);
  damage(offset("listFramePerSecond"), std::numeric_limits<int>::max());
  damage(offset("recordKey"), -1);
  auto copy = *raw;
  copy.emplace_back();
  check(!decode_replay(copy));
  copy                       = *raw;
  copy[offset("stage4") - 1] = std::byte{'1'};
  check(!decode_replay(copy));
  stage.key_record.back().state = 4;
  check(!encode_replay(data));
  stage.key_record.back().state = 3;
  auto root =
    fs::temp_directory_path() / ("dnc-stg-" + std::to_string(chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directory(root));
  ReplayCatalog catalog(engine::io::utf8_path((root / "Example.txt").native()));
  check(catalog.path(0).empty() && catalog.path(1).ends_with("Example_replay01.dat"));
  check(save_replay(catalog.path(1), data));
  data.comment = "replacement";
  check(!save_replay(catalog.path(1), data, [](std::string const& path) {
    check(load_replay(path).has_value());
    return false;
  }));
  check(save_replay(catalog.path(100), data));
  for (auto name: {"1.dat", "A.dat", "z.DAT", "0001.dat", "3999999999.dat"})
    check(save_replay(catalog.directory + catalog.prefix + name, data));
  auto slots = catalog.scan();
  check(slots.size() == 4 && slots.at(1).comment == "字幕" && slots.at(100).comment == data.comment);
  check(slots.at(101).path.ends_with("A.dat") && slots.at(102).path.ends_with("z.DAT"));
  check(ranges::distance(fs::directory_iterator(catalog.directory)) == 7);
  check(fs::remove_all(root) == 9);
}

void metadata() {
  namespace fs = std::filesystem;
  auto root    = fs::temp_directory_path()
               / ("dnc-players-" + std::to_string(chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directories(root / "nested"));
  auto             file    = engine::io::File::create((root / "nested" / "player.dnh").native());
  std::string_view fixture = "#TouhouDanmakufu[Player]";
  check(file && file->write(0, std::as_bytes(std::span(fixture))) && file->close());
  for (auto suffix: {"", "/", "\\"}) {
    auto players = find_players(engine::io::utf8_path(root.native()) + suffix);
    check(players.size() == 1 && players.front().id == "player");
    check(fs::equivalent(engine::io::native_path(players.front().path), root / "nested" / "player.dnh"));
  }
  check(fs::remove_all(root) == 3);
  auto parse = [](std::string_view source, bool need = true) {
    return parse_metadata({"script/0123456789.dnh", {}, std::as_bytes(std::span(source)), need});
  };
  // A translated game can keep both its Shift-JIS header and half-width kana comments.
  engine::text::set_script_codepage("cp936");
  auto mixed = parse("#\x93\x8c\x95\xfb\x92\x65\x96\x8b\x95\x97[Package]\n// \xb1\n#Title[\"Game\"]");
  engine::text::set_script_codepage("auto");
  check(mixed && mixed->type == ScriptType::package && mixed->title == "Game");
  auto info = parse(R"(#ScriptVersion[2]
#東方弾幕風[Package]
// #Image["wrong"]
#ID["1234567🌟9"] #Title["Game"] #Text["Body"]
#Image["./../../a.png"] #BGM["bgm"] #System["sys"] #Background["bg"]
#Player["a", "b"] #ScriptVersion[3])");
  check(info && info->type == ScriptType::package && info->replay_name == "1234567\xef\xbf\xbd");
  check(
    info->image == "script/../../a.png"
    && info->title == "Game"
    && info->text == "Body"
    && info->system == "sys"
    && info->background == "bg"
    && info->bgm == "bgm"
  );
  check(info->players == std::vector<std::string>{"a", "b"});
  auto typed = [](std::string_view source) {
    return parse_metadata({"script/a.dnh", {}, std::as_bytes(std::span(source)), true, true});
  };
  check(!typed("#TouhouDanmakufu[Player]"));
  constexpr std::string_view bare{"#TouhouDanmakufu[Package]"};
  auto const                 source = std::as_bytes(std::span(bare));
  check(!parse_metadata({"main.dnh", {}, source, false, true}));
  check(parse_metadata({"main.dnh", {}, source, false, false}).has_value());
  auto named = typed(R"(#TouhouDanmakufu[Player] #Title["player"] #BGM["sound.ogg"])");
  check(named && named->bgm == "DEFAULT" && named->replay_name.empty());
  check(excluded_extension(".jpg", true) && excluded_extension(".ttf", true) && !excluded_extension("jpg", true));
  auto defaults = parse("#Unknown[thing]", false);
  check(
    defaults
    && defaults->id == "0123456789"
    && defaults->replay_name == "01234567"
    && defaults->type == ScriptType::unknown
    && defaults->bgm == "DEFAULT"
  );
  check(!parse("#ScriptVersion[2]"));
  auto simple = parse(R"(#TouhouDanmakufu[Player] #Image["././test"] #ReplayName["R"])");
  check(simple && simple->type == ScriptType::player && simple->image == "script/./test" && simple->replay_name == "R");
  auto broken = parse("\n\n#TouhouDanmakufu[Stage)");
  check(!broken && broken.error().line == 3 && broken.error().message == "Invalid script header");
  check(!parse("#TouhouDanmakufu[???]", false));
  auto unknown = parse("#TouhouDanmakufu[Other]");
  check(unknown && unknown->type == ScriptType::single);
  std::wstring script = L"#東方弾幕風[Stage] #Title[\"日本語\"]";
  auto         sjis   = parse(engine::text::to_codepage(script, 932));
  check(sjis && sjis->title == "日本語" && sjis->type == ScriptType::stage);
  script.insert(0, 1, L'\ufeff');
  auto const units = engine::text::utf16_units(script);
  auto       wide  = parse_metadata({"name.txt", {}, std::as_bytes(std::span{units})});
  check(wide && wide->title == "日本語");
  check(
    excluded_extension(".dat")
    && excluded_extension("jpg")
    && !excluded_extension(".jpg")
    && !excluded_extension(".PNG")
  );
  std::vector<std::string> names{"./c", "./a", "b"};
  auto                     paths = player_paths({"C:/d/a.txt", "D:/", names});
  sort_players(paths, std::identity{});
  check(paths == std::vector<std::string>{"C:/d/a", "C:/d/c", "D:/b"});
}

void session_flow() {
  using P = Phase;
  using S = SystemStep;
  using E = ExtensionStep;
  PseudoSlowInformation slow;
  for (int rate: {-1, 0, 1, 17, 30, 45, 59, 60, 100}) {
    slow.add(rate, SlowOwner::player, 2);
    check(slow.fps() == ranges::clamp(rate, 1, 60));
    int budget{};
    for (int i = 0; i < 60; ++i) {
      budget += slow.fps();
      slow.next();
      check(slow.valid(2) == (budget >= 60) && slow.valid(1));
      budget %= 60;
    }
  }
  slow.add(25, SlowOwner::enemy, 2);
  check(slow.fps() == 25);
  slow.remove(SlowOwner::enemy, 2);
  check(slow.fps() == 60);
  StageState state;
  check(state.rect.half_width() == 192 && state.rect.half_height() == 224 && state.camera == 69);
  std::vector<P> phases;
  auto           record = [&](P p) { phases.emplace_back(p); };
  state.work({}, record);
  check(
    state.frame == 1
    && phases
         == std::vector<P>{
           P::observe,
           P::keys,
           P::system,
           P::stage,
           P::shot,
           P::item,
           P::move_player,
           P::player,
           P::objects,
           P::enemies,
           P::shots,
           P::items,
           P::enemy_hits,
           P::shot_hits,
           P::collisions,
           P::finish_hits,
           P::sample
         }
  );
  phases.clear();
  state.work({.retry = true}, record);
  check(phases == std::vector<P>{P::retry});
  state.work({.pause = true}, record);
  check(phases.back() == P::pause);
  state.paused = true;
  state.work({.package = true}, record);
  check(phases.back() == P::observe);
  state.work({}, record);
  check(phases.back() == P::pause_work);
  state.render(record);
  check(phases.back() == P::pause_render && state.frame == 1);
  state.paused = false;
  state.work({}, [&](P op) {
    record(op);
    if (op == P::player) state.ended = true;
  });
  check(phases.back() == P::player && state.frame == 1);
  SystemState system;
  system.start(true, [&](Scene s) { check(s == Scene::package && s == system.scene); });
  system.enter_stage([&] { check(system.scene == Scene::stage); });
  std::vector<S> order;
  system.control(true, [&](S op) { order.emplace_back(op); }, [&] { return &state; }, [] { return true; });
  check(
    order == std::vector<S>{S::package, S::close, S::transition, S::finish, S::package_again}
    && state.result == Result::down
    && system.scene == Scene::package
  );
  system.enter_end(false, [] { return true; });
  check(system.scene == Scene::end);
  system.enter_save([&] { check(system.scene == Scene::end); });
  check(system.scene == Scene::save);
  std::vector<E> events;
  auto           emit = [&](E op) { events.emplace_back(op); };
  system.start_extension(Extension::save, nullptr, emit);
  check(events == std::vector<E>{E::manager, E::script});
  system.resolve_extension(Extension::save, nullptr, false, static_cast<int>(Choice::cancel), emit);
  check(events[2] == E::go_end && events.back() == E::finalize);
  events.clear();
  system.start_extension(Extension::pause, &state, emit);
  check(state.paused && events == std::vector<E>{E::enter, E::manager, E::transition, E::script});
  system.resolve_extension(Extension::pause, &state, false, std::numeric_limits<double>::quiet_NaN(), emit);
  check(state.paused && events.size() == 4);
  system.resolve_extension(Extension::pause, &state, false, static_cast<int>(Choice::retry), emit);
  check(!state.paused && system.retry && events.back() == E::leave);
  system.reset_retry();
  system.resolve_extension(Extension::end, &state, false, static_cast<int>(Choice::save), emit);
  check(events[events.size() - 3] == E::go_save);
  system.enter_end(true, [] {
    check(false);
    return true;
  });
  check(system.ended);
  system.reset_retry();
  system.invalid = {20, 79};
  std::vector<PriorityRange> segments;
  system.ranges(100, [&](auto range) { segments.emplace_back(range); });
  check(segments.size() == 2 && segments.front().last == 19 && segments.back().first == 80);
  std::vector<Layer> layers;
  render_layers(state, {20, 80}, [&](Layer op, int) { layers.emplace_back(op); });
  check(
    layers.size() == 125
    && layers.front() == Layer::enter
    && layers[1] == Layer::stage
    && layers[2] == Layer::package
    && layers.back() == Layer::exit
  );
  int ticks{};
  package_work([&] { ++ticks; }, [] { return true; });
  check(ticks == 2);
  PackageState<StageStart<int, int, int>, int, int> package;
  package.initialize({.stage = 1});
  package.finish([](auto const& prev) { return StageStart<int, int, int>{.stage = 2, .previous = prev.stage}; });
  check(package.next.previous == 1 && package.retry_source().stage == 1);
  std::vector<std::jthread> writers;
  for (int i = 0; i < 4; ++i)
    writers.emplace_back([&] {
      for (int j = 0; j < 100; ++j) system.errors.push("x");
    });
  auto snapshot = system.errors.text();
  check(snapshot.size() % 5 == 0);
  writers.clear();
  system.errors.push("Retry");
  check(system.errors.pending() && system.errors.text().size() == 2000);
  system.reset_retry();
  check(!system.errors.pending() && system.errors.text().empty());
}
}  // namespace

int main() {
  // Freeze both the results and the position after rejection and wide draws.
  struct Sample {
    std::uint32_t seed;
    int           small, large;
    std::int64_t  wide, full;
    std::uint64_t real;
    std::uint32_t next;
  };

  constexpr std::array samples{
    Sample{          0,  -5, -874359469,  737107925827,  6602931244009092803, 4612562505329686879, 2678185683u},
    Sample{0xffffffffu, -29, -939108772,  196703287510,  4991960885293986265, 4619292651662414576, 2166321787u},
    Sample{      12345,  15, -235890868, -480166742620, -8489938780283858946, 4615157843857040468, 2285257250u},
    Sample{         42, -15, -861874278, -436092157831, -6345780979313412906, 4613203711467173796, 3720198231u}
  };
  for (auto const& sample: samples) {
    engine::runtime::Random stream{sample.seed};
    check(stream.integer(-34, 18) == sample.small);
    check(stream.integer(-2147483647, 100) == sample.large);
    check(stream.integer(1, 1) == 1);
    check(stream.integer64(-700000000000LL, 1000000000000LL) == sample.wide);
    using Limits = std::numeric_limits<std::int64_t>;
    check(stream.integer64(Limits::min(), Limits::max()) == sample.full);
    check(std::bit_cast<std::uint64_t>(stream.real(-1., 7.)) == sample.real);
    check(stream.integer64(0, 4294967295LL) == sample.next);
  }
  motion_smooth();
  movement();
  item_modes();
  extended_motion();
  laser_geometry();
  extended_shot_data();
  hits();
  tables();
  projectiles();
  pickups();
  damage_rates();
  extended_player();
  actors();
  replay_codec();
  metadata();
  session_flow();
  std::println("STG motion, collision, data, shots, items, actors, replay, metadata and session passed");
}
