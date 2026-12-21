export module dnc.engine.stg.items;
import std;
export import dnc.engine.stg.shots;
import dnc.engine.math;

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
  std::function_ref<void(std::int64_t)> popup;
  std::function_ref<void(std::int64_t)> score;
  std::function_ref<void(int, bool)>    notify;
  std::function_ref<void()>             erase;
};

struct Pickup {
  int          type;
  bool         user, show_score;
  std::int64_t value;
  void         collect(ItemCallbacks cb) const;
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

  std::vector<Circle> circles;
  std::set<int>       types;
  bool                all{}, cancel{};
  [[nodiscard]] auto  attracts(Collector const&, Position, int type) const -> bool;

  void work(
    auto&            entries,
    Collector const& c,
    auto&            items,
    auto&&           current,
    auto&&           release,
    auto&&           movement,
    auto&&           normal,
    auto&&           collect
  ) {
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
      Position p{mover->GetPositionX(), mover->GetPositionY()};
      bool     active = normal();
      auto     dx = c.player.x - p.x, dy = c.player.y - p.y;
      if (active && std::sqrt(dx * dx + dy * dy) <= c.radius) {
        collect(entry.id);
        row = current(entry);
        if (!row) continue;
        mover = movement(entry.id);
      }
      auto& flags = items.flags[*row];
      if (!active || cancel) {
        if (flags.attract) mover->refresh();
        flags.attract = false;
      } else if (flags.permit && attracts(c, p, items.type[*row])) flags.attract = true;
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

bool fade_item(auto& items, unsigned row) {
  auto& ticks      = items.fade[row];
  auto  alpha      = static_cast<unsigned>(255 - ticks * 8) & 255u;
  items.color[row] = alpha * 0x01010101u;
  return ticks++ > 30;
}

bool batch_item(auto& items, unsigned r, MotionBody& body, auto&& select, auto&& move) {
  auto& flags = items.flags[r];
  auto  kind  = items.type[r];
  bool  score = !flags.user && kind == score_popup;
  if (
    body.GetPattern()->GetType() != MovePattern::TYPE_OTHER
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

void tick_item(
  auto&       items,
  unsigned    row,
  MotionBody& mover,
  auto&&      player,
  auto&&      move,
  auto&&      normal,
  auto&&      collect,
  auto&&      erase,
  auto&&      clip
) {
  if (mover.GetPattern()->GetType() != MovePattern::TYPE_OTHER && items.flags[row].attract) {
    auto target = player();
    auto angle  = math::atan2(target.y - mover.GetPositionY(), target.x - mover.GetPositionX());
    mover.SetSpeed(8);
    mover.SetDirectionAngle(angle * 180 / std::numbers::pi);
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

void digits(std::int64_t score, Position pos, std::function_ref<void(Digit)> emit);

struct ItemDraw {
  Position   position;
  math::Vec3 angle, scale;
  float      z;
  Color      color;
  int        age, blend;
  void       render(ItemDataEntry const&, TextureSize, math::Mat4 const&, QuadBatchBuilder&) const;
};
}  // namespace engine::stg
