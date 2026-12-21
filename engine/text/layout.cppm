export module dnc.engine.text.layout;
import std;
import dnc.engine.text;

export namespace engine::text {
enum class Border : std::uint8_t { none, outline, shadow };

struct FontStyle {
  std::wstring  family;
  int           height{}, width{}, escapement{}, orientation{}, weight{};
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
  int       left{}, top{}, spacing{}, leading{4};
  Align     horizontal{Align::left}, vertical{Align::top};
  bool      markup{true};
};

struct Extent {
  int width{}, height{};
};

struct Mark {
  std::size_t  index{};
  int          size{};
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
  int               pitch{}, leading{};
};

using Measure = std::function_ref<Extent(std::wstring_view, int)>;
[[nodiscard]] auto layout_text(
  std::wstring_view                         source,
  LayoutOptions const&                      options,
  Measure                                   measure,
  std::function_ref<int(std::wstring_view)> ruby_units
) -> TextInfo;
auto
place_text(TextInfo const& info, LayoutOptions const& options, std::function_ref<std::optional<int>(Placement)> draw)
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
