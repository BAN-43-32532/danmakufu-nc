export module dnc.engine.stg.data;
import std;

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
};

struct ItemDataEntry: AnimatedEntry {
  int   type_item{-1};
  RectI out_rect;
};

template<class Entry>
struct DataTable {
  // Published entries may still be in use by a renderer during a reload.
  std::vector<std::shared_ptr<Entry const>> entries;
  std::vector<std::wstring>                 textures;
  std::vector<std::size_t>                  updated;
  Entry                                     defaults;
  int                                       error_line{1};
};

using ShotDataTable  = DataTable<ShotDataEntry>;
using ItemDataTable  = DataTable<ItemDataEntry>;
using ResolveTexture = std::function_ref<int(std::wstring const&)>;
using ParseResult    = std::expected<void, std::wstring>;
[[nodiscard]] auto parse_shot_data(std::span<char const>, std::wstring_view, ShotDataTable&, ResolveTexture)
  -> ParseResult;
[[nodiscard]] auto parse_item_data(std::span<char const>, std::wstring_view, ItemDataTable&, ResolveTexture)
  -> ParseResult;
}  // namespace engine::stg
