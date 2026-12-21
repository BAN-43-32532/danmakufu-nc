export module dnc.engine.collision;
import std;
export import dnc.engine.ecs;

export namespace engine::collision {
using ecs::Box;
using simd::Circle;
using simd::Segment;
using Id = std::uint32_t;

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
  Id     id;
  double x, y;
};

struct Statistics {
  std::size_t candidates{}, batches{}, rebuilds{};
  bool        indexed{}, budget_exceeded{};
};

[[nodiscard]] auto intersect(Circle const&, Circle const&) noexcept -> bool;
[[nodiscard]] auto intersect(Circle const&, Segment const&) noexcept -> bool;

[[nodiscard]] constexpr auto intersect(Segment const&, Segment const&) noexcept -> bool { return false; }

[[nodiscard]] auto bounds(Circle const&) noexcept -> Box;
[[nodiscard]] auto bounds(Segment const&) noexcept -> Box;
[[nodiscard]] auto clipped(Box, double width) noexcept -> Box;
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
  double                   width_, pitch_;
  Box                      field_;
  std::uint64_t            changes_{};
  Statistics               stats_{};

  [[nodiscard]] auto columns(Channel, Side) noexcept -> Columns&;
  [[nodiscard]] auto register_box(Channel, Side, Box, RectDomainCheck) -> TargetIndex;
  [[nodiscard]] auto build(Space const&) -> bool;
  auto               gather(Channel, simd::Plan const&, std::optional<Key>) -> void;
  [[nodiscard]] auto key(Space const&, Id, Id) const noexcept -> Key;

 public:
  explicit Frame(Extent size, double pitch = 32.);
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
    stats_                   = {};
    auto const&        space = spaces_[std::to_underlying(channel)];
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
