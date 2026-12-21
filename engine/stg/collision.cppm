export module dnc.engine.stg.collision;
import std;
export import dnc.engine.collision;

export namespace engine::stg {
using HitCircle = collision::Circle;
using HitLine   = collision::Segment;

struct HitShapes {
  std::vector<HitCircle> circles;
  std::vector<HitLine>   lines;

  void clear() {
    circles.clear();
    lines.clear();
  }
};

struct Hitboxes: HitShapes {
  struct Origin {
    int x, y;
  };

  [[nodiscard]] auto relative(std::size_t index, Origin origin) const noexcept -> HitCircle {
    auto c = circles[index];
    c.x    = static_cast<int>(c.x + origin.x);
    c.y    = static_cast<int>(c.y + origin.y);
    return c;
  }
};

struct IntersectionState {
  int              count{};
  std::vector<int> ids;

  void ClearIntersected() { count = 0; }

  [[nodiscard]] auto IsIntersected() const -> bool { return count != 0; }

  void SetIntersected() { ++count; }

  [[nodiscard]] auto GetIntersectedCount() const -> int { return count; }

  void ClearIntersectedIdList() { ids.clear(); }

  void AddIntersectedId(int id) { ids.push_back(id); }

  auto& GetIntersectedIdList() { return ids; }
};

struct IntersectionPoint {
  int id, x, y;

  [[nodiscard]] auto GetPoint() const noexcept -> IntersectionPoint const& { return *this; }

  [[nodiscard]] auto GetObjectID() const noexcept -> int { return id; }
};

enum class TargetKind : std::uint8_t { player, enemy_to_shot, enemy_to_player, player_shot, enemy_shot, player_spell };

template<class Shape>
struct TargetEntry {
  Shape               shape;
  collision::OwnerRef owner;
};

struct CheckResult {
  std::size_t candidates{}, batches{}, registrations{};
};

class IntersectionSpace {
  double                         width_;
  collision::Frame               frame_;
  std::vector<IntersectionPoint> points_;
  void                           flip_points();

 public:
  explicit IntersectionSpace(collision::Extent extent): width_(extent.width), frame_(extent) {}

  [[nodiscard]] auto points() const noexcept -> std::vector<IntersectionPoint> const& { return points_; }

  [[nodiscard]] auto target_count() const noexcept -> std::size_t { return frame_.registrations(); }

  [[nodiscard]] auto        visible(HitCircle c) const -> bool;
  [[nodiscard]] static auto is_intersected(HitShapes const&, HitShapes const&) -> bool;

  [[nodiscard]] auto update(collision::TargetIndex index, auto const& shape) { return frame_.update(index, shape); }

  template<class Shape>
  void add(TargetEntry<Shape> const& target, std::vector<collision::TargetIndex>* indices = nullptr) {
    auto const& shape = target.shape;
    auto        owner = target.owner;
    using enum collision::Channel;
    using enum collision::Side;
    auto push = [&](auto channel, auto side) {
      auto index = [&] {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(shape)>, collision::Circle>)
          return frame_.push_circle(channel, side, shape, owner);
        else return frame_.push_line(channel, side, shape, owner);
      }();
      if (index.valid() && indices) indices->push_back(index);
    };
    using enum collision::TargetType;
    switch (owner.target_type) {
    case player     : push(player_enemy, a); break;
    case player_shot:
    case player_spell:
      push(player_shot_enemy, a);
      if (owner.flags & collision::erase_shot) push(player_shot_enemy_shot, a);
      break;
    case enemy:
      if (owner.flags & collision::enemy_to_player) push(player_enemy, b);
      if (owner.flags & collision::enemy_to_shot) push(player_shot_enemy, b);
      break;
    case enemy_shot:
      push(player_enemy, b);
      push(player_shot_enemy_shot, b);
      break;
    }
  }

  auto check_target_list(simd::Plan const& plan, auto&& hit, auto&& valid, auto&& revision) -> CheckResult {
    flip_points();
    CheckResult result;
    using enum collision::Channel;
    for (auto channel: {player_enemy, player_shot_enemy, player_shot_enemy_shot}) {
      frame_.run(channel, plan, [&](collision::OwnerRef a, collision::OwnerRef b) {
        auto kind = b.target_type == collision::TargetType::enemy_shot ? TargetKind::enemy_shot
                  : channel == player_enemy                            ? TargetKind::enemy_to_player
                                                                       : TargetKind::enemy_to_shot;
        hit(a, b, kind);
      }, valid, revision);
      result.candidates += frame_.stats().candidates;
      result.batches    += frame_.stats().batches;
    }
    result.registrations = target_count();
    frame_.clear();
    return result;
  }
};
}  // namespace engine::stg
