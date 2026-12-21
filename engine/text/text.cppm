export module dnc.engine.text;
import std;
import dnc.engine.core.types;
import dnc.engine.math;
import dnc.engine.graphics;

export namespace engine::text {
enum class alignment : std::uint8_t { leading, center, trailing };

struct TextStyle {
  std::string family{"Yu Gothic UI"};
  float       font_size_px{24}, raster_scale{1};
  bool        bold{}, italic{};
  float       max_width{};
  alignment   align{};
  math::Color top_color{1, 1, 1, 1}, bottom_color{1, 1, 1, 1};
  float       outline_width_px{};
  math::Color outline_color{0, 0, 0, 1};
  float       shadow_offset_x{}, shadow_offset_y{};
  math::Color shadow_color{0, 0, 0, 0.5f};
};

// Positions and metrics are logical pixels. UVs address the physical R8 atlas.
using glyph_page = std::shared_ptr<std::vector<std::uint8_t> const>;

struct TextQuads {
  float                                 width{}, height{};
  std::vector<graphics::SpriteInstance> instances;
  // Parallel to instances: an outline or a long run may span a page boundary.
  std::vector<glyph_page>               pages{};

  auto sprites(graphics::TextureHandle texture) const -> graphics::DrawSprites2d {
    return {instances, texture, graphics::blend_mode::alpha, graphics::sampler_mode::linear_clamp};
  }
};

class GlyphAtlas {
 public:
  explicit GlyphAtlas(std::uint32_t side = 1024);
  ~GlyphAtlas();
  GlyphAtlas(GlyphAtlas&&) noexcept;
  auto               operator=(GlyphAtlas&&) noexcept -> GlyphAtlas&;
  auto               install_font(std::span<std::byte const> bytes) -> status;
  auto               has_family(std::string_view family) const -> bool;
  [[nodiscard]] auto prewarm(std::string_view utf8, TextStyle const& style) -> status;
  [[nodiscard]] auto rasterizations() const noexcept -> std::uint64_t;
  auto               layout(std::string_view utf8, TextStyle const& style) -> result<TextQuads>;
  auto               reset() -> void;
  auto               epoch() const -> std::uint64_t;
  auto               page() const -> glyph_page;
  auto               pixels() const -> std::span<std::uint8_t const>;
  auto               side() const -> std::uint32_t;
  auto               dirty() const -> bool;
  auto               mark_uploaded() -> void;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace engine::text
