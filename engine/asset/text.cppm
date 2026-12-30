export module dnc.engine.asset.text;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.graphics;

// --- merged from engine/text/text.cppm ---

export namespace engine::text {
enum class alignment : std::uint8_t { leading, center, trailing };

struct TextStyle {
  std::string  family{"Yu Gothic UI"};
  float        font_size_px{24}, raster_scale{1};
  int          weight{400};
  std::uint8_t charset{1};
  bool         italic{}, underline{};
  float        max_width{};
  alignment    align{};
  math::Color  top_color{1, 1, 1, 1}, bottom_color{1, 1, 1, 1};
  float        outline_width_px{};
  math::Color  outline_color{0, 0, 0, 1};
  float        shadow_offset_x{}, shadow_offset_y{};
  math::Color  shadow_color{0, 0, 0, 0.5f};
  bool         shadow_border{};
};

// Positions and metrics are logical pixels. UVs address the physical R8 atlas.
using glyph_page = std::shared_ptr<std::vector<std::uint8_t> const>;

struct TextQuads {
  // Contiguous runs [0, shadows), [shadows, bodies), [bodies, end).
  std::size_t shadows{}, bodies{};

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

// --- merged from engine/text/layout.cppm ---

export namespace engine::text {
enum class Border : std::uint8_t { none, outline, shadow };

struct FontStyle {
  std::wstring  family;
  int           height{}, width{}, escapement{}, orientation{}, weight{400};
  std::uint8_t  italic{}, underline{}, strike{}, charset{}, output{}, clip{}, quality{}, pitch{};
  std::uint32_t top{0xff8080ff}, bottom{0xff2020ff}, edge{0x80ffffff};
  Border        border{};
  int           thickness{2};

  [[nodiscard]] auto inset() const noexcept -> int { return border == Border::none ? 0 : thickness; }

  auto operator<=>(FontStyle const&) const = default;
};

struct GlyphCacheKey {
  char32_t  code{};
  FontStyle font;
  auto      operator<=>(GlyphCacheKey const&) const = default;
};

template<class Glyph, std::size_t Limit = 512>
class GlyphCache {
  static_assert(Limit > 0);
  std::map<GlyphCacheKey, Glyph> entries_;

 public:
  [[nodiscard]] auto find(GlyphCacheKey const& key) const -> Glyph {
    auto it = entries_.find(key);
    return it == entries_.end() ? Glyph{} : it->second;
  }

  auto add(GlyphCacheKey key, Glyph const& value) -> void {
    entries_.try_emplace(std::move(key), value);
    if (entries_.size() >= Limit) clear();
  }

  auto clear() -> void { entries_.clear(); }

  [[nodiscard]] auto size() const noexcept -> std::size_t { return entries_.size(); }
};

enum class Align : std::uint8_t { left, right, top, bottom, center };

struct LayoutOptions {
  FontStyle font;
  int       width{std::numeric_limits<int>::max()}, height{std::numeric_limits<int>::max()};
  int       left{}, top{}, spacing{}, leading{4}, fixed_width{};
  Align     horizontal{Align::left}, vertical{Align::top};
  bool      markup{true}, extended{};
};

struct Extent {
  int width{}, height{};
};

struct Mark {
  std::size_t  index{};
  FontStyle    font;
  int          offset_x{}, offset_y{};
  std::wstring ruby;
  int          pitch{};
};

struct Line {
  int                   width{}, height{};
  std::vector<char32_t> codes;
  std::vector<Mark>     marks;
};

struct TextInfo {
  int               width{}, height{}, first{1}, last{};
  bool              indent{};
  std::vector<Line> lines;
  std::wstring      diagnostic;
};

struct Placement {
  int               x{}, y{}, size{};
  char32_t          code{};
  std::wstring_view ruby{};
  int               pitch{}, leading{}, weight{700};
  std::uint8_t      italic{};
  std::uint32_t     top{}, bottom{}, edge{};
};

using Measure = engine::FunctionRef<Extent(std::wstring_view, FontStyle const&)>;
[[nodiscard]] auto layout_text(
  std::wstring_view                           source,
  LayoutOptions const&                        options,
  Measure                                     measure,
  engine::FunctionRef<int(std::wstring_view)> ruby_units
) -> TextInfo;
auto
place_text(TextInfo const& info, LayoutOptions const& options, engine::FunctionRef<std::optional<int>(Placement)> draw)
  -> void;

class TextStepper {
  std::size_t  next_{};
  std::wstring source_, text_;

 public:
  auto clear() -> void;
  auto source(std::wstring text) -> void;
  auto advance() -> void;

  [[nodiscard]] auto pending() const noexcept -> bool { return next_ < source_.size(); }

  [[nodiscard]] auto text() const noexcept -> std::wstring const& { return text_; }
};

struct RasterMetrics {
  int   pixels{};
  float scale{};
};

[[nodiscard]] auto rasterize(GlyphAtlas& atlas, GlyphCacheKey const& key, RasterMetrics metrics)
  -> std::optional<TextQuads>;
[[nodiscard]] auto clamp_pixel(std::int64_t pixel) noexcept -> int;
}  // namespace engine::text
