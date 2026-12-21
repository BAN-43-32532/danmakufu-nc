import std;
import dnc.engine.stg.motion;
import dnc.engine.stg.collision;
import dnc.engine.stg.data;

namespace {
using namespace engine::stg;
namespace col = engine::collision;

void check(bool ok, std::source_location where = std::source_location::current()) {
  if (!ok) {
    std::println("STG failure at line {}", where.line());
    std::exit(1);
  }
}

auto near(double a, double b) -> bool { return std::abs(a - b) < 1.e-10; }

void movement() {
  MotionWorld world;
  MotionBody  body;
  auto*       angle = body.AnglePattern();
  angle->SetRelativeObjectID(12);
  angle->SetSpeed(2);
  angle->SetMaxSpeed(3);
  angle->SetAcceleration(2);
  angle->SetDirectionAngle(-5);
  angle->SetAngularVelocity(5);
  body.bind(world, 10, true);
  int  queries{};
  auto resolve = [&](int id) -> MotionContext::Point {
    check(id == 12);
    ++queries;
    return Position{0, 100};
  };
  MotionContext ctx{resolve};
  body.step(ctx);
  check(near(body.GetPositionY(), 3) && near(body.GetDirectionAngle(), 90));
  body.step(ctx);
  check(body.GetSpeed() == 3 && near(body.GetDirectionAngle(), 95) && queries == 1);
  MovePattern xy(&body, MoveKind::xy);
  xy.SetSpeedX(1);
  xy.SetSpeedY(-2);
  xy.SetAccelerationX(3);
  xy.SetAccelerationY(-4);
  xy.SetMaxSpeedX(3);
  xy.SetMaxSpeedY(-4);
  body.SetPattern(xy);
  auto x = body.GetPositionX(), y = body.GetPositionY();
  body.step();
  check(body.GetSpeed() == 5 && body.GetPositionX() == x + 3 && body.GetPositionY() == y - 4);
  auto old = body.address();
  body.detach();
  check(!body.Bound() && world.movers[10] == nullptr && body.GetSpeed() == 5);
  MotionBody replacement;
  replacement.SetSpeed(4);
  replacement.SetDirectionAngle(30);
  replacement.bind(world, 10, true);
  auto slot = replacement.address();
  check(replacement.Bound() && slot.id == old.id && slot.generation != old.generation);
  MovePattern keep(&replacement, MoveKind::angle);
  keep.SetSpeed(no_change);
  keep.SetDirectionAngle(no_change);
  replacement.add_pattern(1, keep);
  MovePattern linear(&replacement, MoveKind::xy);
  linear.SetSpeedX(no_change);
  linear.SetSpeedY(no_change);
  replacement.add_pattern(2, linear);
  replacement.step();
  replacement.step();
  check(replacement.GetSpeed() == 4 && replacement.GetDirectionAngle() == 30);
  replacement.step();
  check(replacement.GetPattern()->GetType() == MovePattern::TYPE_XY);
  check(near(replacement.GetPositionX(), 6 * std::sqrt(3.)) && near(replacement.GetPositionY(), 6));
  MotionBody moved(std::move(replacement));
  check(world.movers[10] == &moved && !replacement.Bound());
  moved.step();
  check(near(moved.GetPositionY(), 8));
  for (auto type: {LineKind::speed, LineKind::frame, LineKind::weight}) {
    MotionBody  line;
    MovePattern p(&line, MoveKind::line);
    if (type == LineKind::speed) p.SetAtSpeed(12, 0, 4);
    if (type == LineKind::frame) p.SetAtFrame(12, 0, 3);
    if (type == LineKind::weight) p.SetAtWait(12, 0, 2, 4);
    line.SetPattern(p);
    line.step();
    check(line.GetPositionX() == 4);
    line.step();
    check(line.GetSpeed() == 4);
    line.step();
    if (type == LineKind::weight) {
      check(line.GetPositionX() == 10);
      line.step();
      line.step();
      line.step();
    }
    check(line.GetSpeed() == 0);
    line.step();
    check(line.GetPositionX() == (type == LineKind::weight ? 11.5 : 12));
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
    p.SetItemMoveType(mode);
    p.SetToPosition({32, 0});
    body.SetPattern(p);
    body.step(ctx);
    switch (mode) {
    case ItemMoveKind::none: check(body.GetPositionX() == 0 && body.GetPositionY() == 0); break;
    case ItemMoveKind::to_position_a:
      check(body.GetPositionX() == 2);
      for (int i = 1; i <= 60; ++i) body.step(ctx);
      check(body.GetPositionY() == 0);
      body.step(ctx);
      check(near(body.GetPositionY(), 3.f / 60.f));
      break;
    case ItemMoveKind::down:
      check(near(body.GetPositionY(), 2.5));
      attract = true;
      body.step(ctx);
      attract = false;
      check(body.GetPositionX() > 7.9);
      break;
    case ItemMoveKind::to_player:
      check(body.GetPositionX() == 8);
      alive = false;
      body.step(ctx);
      alive = true;
      check(body.GetPositionX() == 8);
      break;
    case ItemMoveKind::score: check(near(body.GetPositionY(), -1)); break;
    }
  }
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
  auto                   resolve = [&](std::wstring const& image) {
    ++calls;
    check(image == L"assets/s.png");
    return 0;
  };
  auto parse = [&](std::string_view bytes) { return parse_shot_data(bytes, L"assets/test.txt", shots, resolve); };
  check(parse(source).has_value());
  check(shots.entries.size() == 4 && !shots.entries[2] && shots.textures[0] == L"assets/s.png");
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
  check(!bad && bad.error() == L"Invalid argument count" && shots.error_line == 2);
  check(!parse("ShotData { id=1") && !parse("ShotData {id=3}") && calls == 1 && shots.entries[1] == one);
  check(parse("shot_image=\"./s.png\"\nShotData {id=1 collision=6}").has_value());
  check(
    shots.entries[1] != one
    && shots.entries[1]->delay_color == one->delay_color
    && shots.entries[1]->delay_rect.left == -1
  );
  check(shots.entries[3].get() == &three);
  ItemDataTable          items;
  std::string_view const text = R"(#UserItemData
item_image="./../../img/file.png"
ItemData {id=2 type=5 out=(1,2,3,4) rect=(1,1,20,20) render=ADD alpha=80
AnimationData {animation_data=(1,1,2,3,4) animation_data=(3,5,6,7,8)}}
ItemData {id=7}
)";
  check(parse_item_data(text, L"root/sub/defs.txt", items, [](auto const& path) {
    check(path == L"root/sub/../../img/file.png");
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
  check(!parse_item_data(text, L"defs.txt", items, [](auto const&) { return -1; }));
}
}  // namespace

int main() {
  movement();
  item_modes();
  hits();
  tables();
  std::println("STG motion, collision and data passed");
}
