export module dnc.engine.stg.data;
import std;
import dnc.engine.core.callback;

namespace ranges = std::ranges;

export namespace engine::stg {
struct RectI {
  int  left{}, top{}, right{}, bottom{};
  auto operator==(RectI const&) const -> bool = default;
};

struct AnimFrame {
  RectI rect;
  int   frame;
};

struct CollisionCircle {
  double radius{}, dx{}, dy{};
};

struct AnimatedEntry {
  int                    texture_index{-1};
  RectI                  rect;
  std::vector<AnimFrame> frames;
  int                    total_frames{};
  int                    render_blend{1};
  int                    alpha{255};
  bool                   is_alpha_set{};
  [[nodiscard]] auto     rect_at(int frame) const noexcept -> RectI;
};

struct ShotDataEntry: AnimatedEntry {
  std::vector<CollisionCircle> collisions;
  RectI                        delay_rect{-1, -1, -1, -1};
  std::uint32_t                delay_color{0xff808080};
  double                       angular_velocity{}, angular_velocity_rand_min{}, angular_velocity_rand_max{};
  bool                         fixed_angle{};
  int                          delay_render_blend{3};
  int                          delay_id{-1};
};

struct ItemDataEntry: AnimatedEntry {
  int   type_item{-1};
  RectI out_rect;
  bool  has_out{};
};

// Ordinary sprite IDs fit in a 16-bit slot. Higher script-defined IDs
// stay sparse: loading a single large ID must not allocate every lower slot.
template<class Value>
class DataIndex {
  static constexpr auto                  direct_count = 1uz << 16u;
  std::vector<Value>                     direct_;
  std::unordered_map<std::size_t, Value> sparse_;
  std::size_t                            extent_{};
  Value                                  empty_{};

 public:
  auto put(std::size_t id, Value value) -> void {
    if (id < direct_count) {
      if (direct_.size() <= id) direct_.resize(id + 1);
      direct_[id] = std::move(value);
    } else sparse_.insert_or_assign(id, std::move(value));
    extent_ = ranges::max(extent_, id + 1);
  }

  [[nodiscard]] auto empty() const noexcept -> bool { return !extent_; }

  [[nodiscard]] auto size() const noexcept -> std::size_t { return extent_; }

  [[nodiscard]] auto operator[](std::size_t id) const noexcept -> Value const& {
    if (id < direct_.size()) return direct_[id];
    if (id < extent_ && id >= direct_count) {
      auto const it = sparse_.find(id);
      if (it != sparse_.end()) return it->second;
    }
    return empty_;
  }
};

template<class Entry>
struct DataTable {
  // Published entries may still be in use by a renderer during a reload.
  DataIndex<std::shared_ptr<Entry const>> entries;
  std::vector<std::string>                textures;
  std::vector<std::size_t>                updated;
  Entry                                   defaults;
  int                                     error_line{1};
};

using ShotDataTable  = DataTable<ShotDataEntry>;
using ItemDataTable  = DataTable<ItemDataEntry>;
using ResolveTexture = engine::FunctionRef<int(std::string const&)>;
using ParseResult    = std::expected<void, std::string>;
[[nodiscard]] auto
parse_shot_data(std::span<char const>, std::string_view, ShotDataTable&, ResolveTexture, bool extended = false)
  -> ParseResult;
[[nodiscard]] auto
parse_item_data(std::span<char const>, std::string_view, ItemDataTable&, ResolveTexture, bool extended = false)
  -> ParseResult;
}  // namespace engine::stg
