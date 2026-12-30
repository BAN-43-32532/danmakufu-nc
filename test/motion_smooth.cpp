import std;
import dnc.engine.stg.actor;
import dnc.engine.platform.input_map;
import dnc.engine.core.record;

namespace {
using namespace engine::stg;

auto check(bool value, std::source_location at = std::source_location::current()) -> void {
  if (value) return;
  std::println(std::cerr, "motion failure at {}", at.line());
  std::terminate();
}

auto compare(MotionBody& body) -> void {
  auto const x = body.get_position_x(), y = body.get_position_y();
  auto const frame = body.move_frame();
  auto const next  = body.preview();
  check(next && body.move_frame() == frame && body.get_position_x() == x && body.get_position_y() == y);
  body.step();
  check(next->x == body.get_position_x() && next->y == body.get_position_y());
}

auto native() -> void {
  for (auto extended: {false, true}) {
    MotionWorld world;
    MotionBody  body{extended};
    body.bind(world, 1, true);
    body.set_speed_value(3.8);
    body.set_acceleration(.5);
    body.set_max_speed(4.);
    check(body.preview()->x == 4.);
    body.set_turn(10.);
    body.angle_pattern()->set_angular_ramp({.acceleration = 1., .limit = 12.});
    compare(body);
    MovePattern xy{&body, MoveKind::xy};
    xy.set_speed_x(2.);
    xy.set_speed_y(-1.);
    xy.set_acceleration_x(1.);
    xy.set_max_speed_x(2.5);
    xy.set_acceleration_y(-.25);
    xy.set_max_speed_y(-2.);
    body.add_pattern(1, xy);
    compare(body);
    check(world.plans.size() == 1 && body.preview() && world.plans.size() == 1);
    compare(body);
    check(world.plans.size() == 0);
    for (auto easing: {0, 1, 2, 3, 4}) {
      MovePattern line{&body, MoveKind::line};
      line.set_at_frame({.x = 72. + easing, .y = 19. - easing}, {.frames = 5, .easing = easing});
      body.set_pattern(line);
      for (auto i = 0; i < 6; ++i) compare(body);
    }
    MovePattern approach{&body, MoveKind::line};
    approach.set_at_wait({.x = 93., .y = 53.}, {.weight = 3., .max_speed = 5.});
    body.set_pattern(approach);
    for (auto i = 0; i < 30; ++i) compare(body);
    if (extended) {
      xy.set_shot_data_id(12);
      body.add_pattern(0, xy, true);
      check(body.preview().error() == PreviewError::image && world.plans.size() == 1);
    }
    MotionBody  item{extended};
    MovePattern follow{&item, MoveKind::other};
    follow.set_item_move_type(ItemMoveKind::to_player);
    item.set_pattern(follow);
    auto const target = Position{50., 90.};
    auto const p      = item.preview({.player = target, .item_known = true});
    item.step({.player_position = [&]() -> MotionContext::Point { return target; }, .extended = extended});
    check(p && p->x == item.get_position_x() && p->y == item.get_position_y());
  }
}

auto poses() -> void {
  using namespace engine::ecs;
  auto const key = PoseKey{
    .manager = 1, .epoch = 2, .object = {3, 4}
  };
  auto nodes = std::array{
    PoseNode{.key = key, .first = {{10, 10}}, .last = {{20, 10}, std::numbers::pi}},
    PoseNode{.key = key, .parent_key = key, .first = {{1, 0}}, .last = {{3, 0}}, .parent = 0}
  };
  std::array<Pose, 2> out{};
  check(compose(nodes, out, .5) && out[1].center.x == 15 && out[1].center.y == 12);
  ++nodes[0].key.object.generation;
  check(!compose(nodes, out, .5));
  auto const a =
               std::array{
                 Point{-1, 0},
                 Point{ 1, 0}
  },
             b   = std::array{Point{0, -1}, Point{0, 1}};
  auto const fit = Similarity::fit(a, b);
  check(fit.has_value());
  auto const middle = fit->at(a.front(), b.front(), .5);
  check(std::abs(middle.dot(middle) - 1.) < 1e-12);
  MotionSnapshot player{},shot{.from={-6,0},.to={6,0}};
  check(!safe(player, shot, 2));
  shot.from.y = shot.to.y = 3;
  check(safe(player, shot, 2));
  auto beam = std::array{
    MotionSnapshot{key, {-6, 3}, {-6, 3}},
    MotionSnapshot{key,  {6, 3},  {6, 3}}
  };
  auto ids = std::array{key, key};
  check(safe_beam(player, beam, ids, 2));
  ++ids[1].primitive;
  check(!safe_beam(player, beam, ids, 2));
}

auto inputs() -> void {
  engine::input::KeyReplayManager source, tape;
  source.add(1);
  tape.add(1);
  for (auto state: {1, 3, 2, 0}) source.update(false, [&](int) { return state; }, [](int, int) {});
  engine::record::RecordBuffer data;
  check(source.write(data) && tape.read(data));
  PlayerCore player{
    .clip = {0, 0, 100, 100}
  };
  for (auto state: {1, 3, 2, 0}) {
    check(!tape.peek(9) && tape.peek(1) == state && tape.peek(1) == state);
    int applied = -1;
    tape.update(true, [](int) { return 0; }, [&](int, int v) { applied = v; });
    check(applied == state);
    auto const next =
      player.preview({50, 50}, PlayerInput{false, applied == 1 || applied == 3, false, false, false}, true);
    check(next && next->x == (state == 1 || state == 3 ? 54. : 50.));
  }
  check(!player.preview({}, std::nullopt, true));
  player.state = PlayerState::hit;
  check(!player.preview({}, PlayerInput{}, true));
}
}  // namespace

auto motion_smooth() -> void {
  native();
  poses();
  inputs();
}
