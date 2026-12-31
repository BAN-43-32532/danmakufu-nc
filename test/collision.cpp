import std;
import dnc.engine.sim.ecs;

namespace ranges = std::ranges;

namespace {
using namespace engine::collision;
using enum Channel;

void check(bool result, std::source_location loc = std::source_location::current()) {
  if (result) return;
  std::println("collision check failed on line {}", loc.line());
  std::terminate();
}

void geometry() {
  Segment const beam({0, 0}, {10, 0}, 2);
  Segment const dot({0, 0}, {0, 0}, 2);
  check(intersect(Circle{0, 0, 2}, Circle{5, 0, 3}));
  check(intersect({-1, 0, 1}, beam) && intersect({11, 0, 1}, beam));
  check(!intersect({-1.01, 0, 1}, beam) && !intersect({11.01, 0, 1}, beam));
  check(intersect({0, 2.5, 1}, beam));
  check(intersect({0, 1, 1}, dot) && !intersect({0, 1.01, 1}, dot));
  check(!intersect({5, 3, 1}, beam));
  check(intersect({5, std::nextafter(3., 0.), 1}, beam));
  check(!intersect(beam, beam) && !intersect(dot, beam));
  check(!intersect(beam, Segment({4, -5}, {4, 5}, 3)));
  auto const edge = clipped({-15, -9, 3.5, 700}, 640);
  check(edge.left == 0 && edge.right == 3 && edge.bottom == 640);
  check(clipped({0, 457, 4, 498}, 640).bottom == 498);
  Frame      frame({640, 480});
  auto const inf = std::numeric_limits<double>::infinity();
  check(!accepts({1, 0, 0, 2}, {0, 0, 2, 2}));
  check(!frame.push_circle(player_enemy, Side::a, {inf, 0, 1}, {}).valid());
  check(!frame.push_circle(player_enemy, Side::a, {0, 0, -1}, {}).valid());
  auto const    nan = std::numeric_limits<double>::quiet_NaN();
  Segment const invalid({0, 0}, {nan, 0}, 1);
  check(!frame.push_line(player_enemy, Side::a, invalid, {}).valid());
  check(!frame.push_circle(player_enemy, Side::a, {745, 0, 2}, {}, RectDomainCheck::raw).valid());
  check(frame.push_circle(player_enemy, Side::a, {745, 0, 2}, {}).valid());
  check(frame.push_circle(player_enemy, Side::a, {742, 0, 2}, {}, RectDomainCheck::raw).valid());
}

auto always = [](OwnerRef) { return true; };
auto fixed  = []() { return 0; };

void compare(engine::simd::Plan const& plan, unsigned rows, double pitch, bool over = false) {
  Frame                      frame({640, 480}, pitch);
  std::vector<std::uint64_t> actual, expected;
  auto const                 point = [](unsigned i) {
    return Circle{static_cast<double>(i % 32) * 16, static_cast<double>(i / 32) * 16, 3.};
  };
  auto const                 beam  = [&](unsigned i) {
    auto const c = point(i);
    return over ? Segment({0, 0}, {640, 480}, 100) : Segment({c.x, c.y}, {c.x + 9, c.y + 3}, 2);
  };
  for (unsigned i = 0; i < rows; ++i) {
    auto const c = point(i);
    auto const a = i % 4 == 3 ? frame.push_line(player_enemy, Side::a, beam(i), {i})
                              : frame.push_circle(player_enemy, Side::a, c, {i});
    check(a.valid());
    for (unsigned j = 0; j < 1025; ++j) {
      auto const b = point(j);
      if (!i)
        check((j % 5 == 0 ? frame.push_line(player_enemy, Side::b, beam(j), {j})
                          : frame.push_circle(player_enemy, Side::b, b, {j}))
                .valid());
      auto const yes =
        i % 4 == 3 ? (j % 5 != 0 && intersect(b, beam(i))) : (j % 5 == 0 ? intersect(c, beam(j)) : intersect(c, b));
      if (yes) expected.push_back((std::uint64_t{i} << 32) | j);
    }
  }
  frame.run(player_enemy, plan, [&](OwnerRef a, OwnerRef b) {
    actual.push_back((std::uint64_t{a.id} << 32) | b.id);
  }, always, fixed);
  auto const stats = frame.stats();
  check(stats.indexed == (rows > 4 && pitch == 32 && !over));
  if (rows > 4 && !stats.indexed) check(stats.budget_exceeded);
  if (rows == 1) check(stats.candidates < 1025 && stats.batches > 4);
  ranges::sort(actual);
  check(!expected.empty() && actual == expected);
}

void revision() {
  Frame              f({640, 480});
  engine::simd::Plan plan;
  auto const         add = [&](Side side, unsigned id, double x) {
    auto i = f.push_circle(player_shot_enemy_shot, side, {x, 10, 2}, {id, 4, OwnerKind::world_shot});
    check(i.valid());
    return i;
  };
  for (unsigned i = 0; i < 64; ++i) add(Side::a, i, i == 0 ? 10. : 520.);
  add(Side::b, 0, 10);
  add(Side::b, 1, 10);
  auto moved = add(Side::b, 2, 200);
  auto left  = add(Side::b, 3, 10);
  for (unsigned i = 4; i < 1024; ++i) add(Side::b, i, 350);
  unsigned              epoch = 0;
  std::vector<unsigned> seen;
  auto                  callback = [&](OwnerRef, OwnerRef b) {
    seen.push_back(b.id);
    if (b.id == 0) {
      check(f.stats().indexed);
      ++epoch;
      check(static_cast<bool>(f.update(moved, Circle{10, 10, 2})));
      check(static_cast<bool>(f.update(left, Circle{220, 10, 2})));
      add(Side::b, 1024, 10);
    }
  };
  f.run(player_shot_enemy_shot, plan, callback, [&](OwnerRef owner) { return !epoch || owner.id != 1; }, [&] {
    return epoch;
  });
  check(f.stats().rebuilds == 1 && seen == std::vector<unsigned>{0});
  f.clear();
  check(!f.update(moved, Circle{}));
  for (auto flags: {0u, static_cast<unsigned>(player_graze)}) {
    OwnerRef player{0, 1, OwnerKind::legacy_slot, TargetType::player, static_cast<std::uint8_t>(flags)};
    check(f.push_circle(player_enemy, Side::a, {10, 10, 2}, player).valid());
  }
  check(f.push_circle(player_enemy, Side::b, {10, 10, 2}, {42}).valid());
  seen.clear();
  f.run(player_enemy, plan, [&](OwnerRef a, OwnerRef b) {
    check(b.id == 42);
    seen.push_back(a.flags);
  }, always, fixed);
  check(seen == std::vector<unsigned>{0, player_graze});
}

void extended() {
  constexpr auto mode = Geometry::ph3sx_obb;
  Frame          frame({320, 480}, 32., mode);
  auto const     plan = engine::simd::Plan{};
  check(!frame.push_circle(player_enemy, Side::a, {421, 0, 0}, {}).valid());
  check(frame.push_circle(player_enemy, Side::a, {420.9, 0, 0}, {}).valid());
  frame.clear();
  check(!intersect(
    Circle{
      2., 0., 4.
  },
    Segment{{2., 0.}, {2., 0.}, 2.},
    mode
  ));
  check(intersect(Circle{0., 0., 1.}, Circle{2.00000001, 0., 1.}, mode));
  check(!intersect(Circle{0., 0., 1.}, Circle{2.00000001, 0., 1.}));
  for (unsigned i{}; i < 2; ++i) check(frame.push_circle(player_enemy, Side::a, {10, 10, 1}, {i}).valid());
  for (unsigned i{}; i < 3; ++i) check(frame.push_circle(player_enemy, Side::b, {10, 10, 1}, {i}).valid());
  std::vector<unsigned> order;
  auto                  hit = [&](OwnerRef a, OwnerRef b) { order.push_back(a.id * 10 + b.id); };
  frame.run(player_enemy, plan, hit, always, fixed);
  check(order == std::vector<unsigned>{0, 10, 1, 11, 2, 12});
  order.clear();
  check(frame.push_circle(player_enemy, Side::a, {10, 10, 1}, {2}).valid());
  frame.run(player_enemy, plan, hit, always, fixed);
  check(order == std::vector<unsigned>{0, 1, 2, 10, 11, 12, 20, 21, 22});
}

void points() {
  Frame    f({640, 480});
  OwnerRef enemy{7, 1, OwnerKind::legacy_slot, TargetType::enemy, enemy_to_player | enemy_to_shot};
  check(f.push_circle(player_enemy, Side::b, {1, 2, 3}, enemy).valid());
  check(f.push_circle(player_shot_enemy, Side::b, {1, 2, 3}, enemy).valid());
  enemy.id    = 8;
  enemy.flags = enemy_to_player;
  check(f.push_circle(player_enemy, Side::b, {2, 3, 4}, enemy).valid());
  enemy.id    = 9;
  enemy.flags = enemy_to_shot;
  check(f.push_circle(player_shot_enemy, Side::b, {4, 5, 6}, enemy).valid());
  Segment const line({1, 2}, {4, 5}, 2);
  check(f.push_line(player_shot_enemy, Side::b, line, enemy).valid());
  check(f.enemy_points().empty());
  f.flip_points();
  f.clear();
  auto p = f.enemy_points();
  check(p.size() == 2 && p[0].id == 7 && p[1].id == 9 && p[1].x == 4);
  f.flip_points();
  check(f.enemy_points().empty());
}
}  // namespace

int main() {
  geometry();
  extended();
  points();
  revision();
  for (auto name: {"scalar", "sse2", "sse41", "avx2", "avx512"}) {
    engine::simd::Plan plan;
    if (!plan.select(name)) continue;
    for (auto n: {1u, 4u, 32u}) compare(plan, n, 32.);
    compare(plan, 32, 0.01);
    compare(plan, 32, 32., true);
    std::println("{} passed", name);
  }
}
