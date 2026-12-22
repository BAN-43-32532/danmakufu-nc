export module dnc.engine.runtime.text_host;
import std;
export import dnc.engine.runtime.render_host;
export import dnc.engine.text.layout;
import dnc.engine.text;
import dnc.engine.math;

export namespace engine::runtime {
struct GlyphMetrics {
  int height{}, advance{};
};

struct GlyphSprite {
  session::Rect        destination{}, source{};
  TextureRef           page;
  session::PackedColor top{}, bottom{};
  int                  side{};
};

struct TextPlacement {
  int                  x{}, y{};
  math::Vec3           angle{}, scale{1, 1, 1};
  math::Vec2           center{};
  session::PackedColor color{0xffffffffu};
  bool                 automatic{true};
};

struct TextBatch {
  std::vector<GlyphSprite> sprites;
  void                     draw(
    RenderHost                                                          host,
    TextPlacement const&                                                placement,
    std::function_ref<void(session::VertexStream, TextureEntry const*)> submit
  ) const;
};

class TextHost {
  struct Glyph {
    text::TextQuads         quads;
    std::vector<TextureRef> pages;
    int                     width{};
  };

  using Entry = std::shared_ptr<Glyph const>;
  text::GlyphCache<Entry> cache_;
  float                   scale_{};
  std::uint64_t           epoch_{};
  void                    sync(GraphicsHost& graphics);
  [[nodiscard]] auto      glyph(
    GraphicsHost&                                                              graphics,
    text::GlyphCacheKey                                                        key,
    std::function_ref<std::optional<GlyphMetrics>(text::GlyphCacheKey const&)> measure
  ) -> Entry;

 public:
  void clear() { cache_.clear(); }

  [[nodiscard]] auto size() const noexcept -> std::size_t { return cache_.size(); }

  [[nodiscard]] auto build(
    GraphicsHost&                                                              graphics,
    text::TextInfo const&                                                      info,
    text::LayoutOptions const&                                                 options,
    std::function_ref<std::optional<GlyphMetrics>(text::GlyphCacheKey const&)> measure,
    std::function_ref<void(text::Placement, TextBatch&)>                       ruby
  ) -> TextBatch;
};
}  // namespace engine::runtime
