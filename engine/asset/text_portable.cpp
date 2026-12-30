module dnc.engine.asset.text;
import std;
import dnc.vendor.font;
import dnc.engine.asset.unicode;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.graphics;

namespace engine::text {
struct GlyphAtlas::Impl {
  struct Glyph {
    graphics::SpriteInstance sprite{};
    float                    advance{};
  };

  font::Collection                                  fonts;
  std::map<std::pair<font::Style, char32_t>, Glyph> glyphs;
  std::shared_ptr<std::vector<std::uint8_t>>        data;
  unsigned                                          side{}, x{}, y{}, height{};
  bool                                              dirty{};
  std::uint64_t                                     epoch{}, count{};

  explicit Impl(unsigned n): side{n >= 4 && n <= 16384 ? n : 0} { reset(); }

  auto reset() -> void {
    data = std::make_unique<std::vector<std::uint8_t>>(static_cast<std::size_t>(side) * side);
    glyphs.clear();
    x = y  = 1;
    height = 0;
    dirty  = true;
    ++epoch;
  }

  auto lookup(font::Style const& style, char32_t c) -> result<Glyph> {
    auto key = std::pair{style, c};
    if (auto it = glyphs.find(key); it != glyphs.end()) return it->second;
    auto bitmap = fonts.glyph(style, c, true);
    if (!bitmap) return std::unexpected(error::platform_unavailable);
    auto const w = static_cast<unsigned>(bitmap->width), h = static_cast<unsigned>(bitmap->height);
    if (w + 2 > side || h + 2 > side) return std::unexpected(error::invalid_argument);
    if (x + w + 1 > side) {
      x      = 1;
      y     += height + 2;
      height = 0;
    }
    if (y + h + 1 > side) reset();
    for (unsigned row{}; row < h; ++row) {
      auto src = std::span{bitmap->data}.subspan(row * w, w);
      std::ranges::copy(src, data->data() + (y + row) * side + x);
    }
    auto const unit = 1.f / static_cast<float>(side);
    Glyph      g{
      .sprite =
        {.x    = static_cast<float>(bitmap->left),
                 .y    = static_cast<float>(bitmap->top),
                 .w    = static_cast<float>(w),
                 .h    = static_cast<float>(h),
                 .u0   = static_cast<float>(x) * unit,
                 .v0   = static_cast<float>(y) * unit,
                 .u1   = static_cast<float>(x + w) * unit,
                 .v1   = static_cast<float>(y + h) * unit,
                 .mode = graphics::sprite_mode::gradient_glyph},
      .advance = static_cast<float>(bitmap->advance)
    };
    glyphs.emplace(std::move(key), g);
    x     += w + 2;
    height = std::ranges::max(height, h);
    dirty  = true;
    ++count;
    return g;
  }
};

GlyphAtlas::GlyphAtlas(std::uint32_t side): impl_{std::make_unique<Impl>(side)} {}

GlyphAtlas::~GlyphAtlas()                                        = default;
GlyphAtlas::GlyphAtlas(GlyphAtlas&&) noexcept                    = default;
auto GlyphAtlas::operator=(GlyphAtlas&&) noexcept -> GlyphAtlas& = default;

auto GlyphAtlas::install_font(std::span<std::byte const> bytes) -> status {
  if (!impl_->fonts.install(bytes)) return std::unexpected(error::invalid_argument);
  reset();
  return {};
}

auto GlyphAtlas::has_family(std::string_view family) const -> bool {
  return !family.empty() && impl_->fonts.family({.family = std::string{family}, .pixels = 16, .weight = 400}) == family;
}

auto GlyphAtlas::layout(std::string_view utf8, TextStyle const& style) -> result<TextQuads> {
  TextQuads out;
  if (utf8.empty()) return out;
  auto const scale = style.raster_scale, em = style.font_size_px * scale;
  if (
    !(scale > 0
      && em >= 1
      && em <= static_cast<float>(side())
      && style.max_width >= 0
      && style.max_width <= 1e7f
      && style.outline_width_px >= 0
      && style.outline_width_px * scale <= 64)
    || style.align > alignment::trailing
  )
    return std::unexpected(error::invalid_argument);
  auto value = from_utf8(utf8);
  if (!value) return std::unexpected(value.error());
  auto codes = to_utf32(*value);
  if (!codes) return std::unexpected(codes.error());
  font::Style const face{style.family, static_cast<int>(std::round(em)), style.weight, style.italic};
  float             x{}, y{};
  std::size_t       first{};
  auto              finish_line = [&] {
    auto shift = std::ranges::max(0.f, style.max_width - x);
    if (style.align == alignment::center) shift *= .5f;
    if (style.align != alignment::leading)
      for (auto& item: std::span{out.instances}.subspan(first)) item.x += shift;
    first     = out.instances.size();
    out.width = std::ranges::max(out.width, x);
    x         = 0;
    y        += style.font_size_px;
  };
  auto emit = [&](graphics::SpriteInstance const& sprite) {
    out.instances.push_back(sprite);
    out.pages.push_back(page());
  };
  for (auto code: *codes) {
    if (code == U'\r') continue;
    if (code == U'\n') {
      finish_line();
      continue;
    }
    auto g = impl_->lookup(face, code);
    if (!g) return std::unexpected(g.error());
    auto const advance = g->advance / scale;
    if (style.max_width > 0 && x > 0 && x + advance > style.max_width) finish_line();
    auto item = g->sprite;
    item.x    = x + item.x / scale;
    item.y    = y + item.y / scale;
    item.w   /= scale;
    item.h   /= scale;
    if (item.w > 0 && item.h > 0) {
      auto offset = [&](float dx, float dy, math::Color color) {
        auto copy  = item;
        copy.x    += dx;
        copy.y    += dy;
        copy.color = copy.bottom_color = color.to_argb_u32();
        emit(copy);
      };
      if (style.shadow_offset_x != 0 || style.shadow_offset_y != 0)
        offset(style.shadow_offset_x, style.shadow_offset_y, style.shadow_color);
      if (style.outline_width_px > 0) {
        for (int dx = -1; dx <= 1; ++dx)
          for (int dy = -1; dy <= 1; ++dy)
            if (dx || dy)
              offset(
                static_cast<float>(dx) * style.outline_width_px,
                static_cast<float>(dy) * style.outline_width_px,
                style.outline_color
              );
      }
      item.color        = style.top_color.to_argb_u32();
      item.bottom_color = style.bottom_color.to_argb_u32();
      emit(item);
    }
    if (style.underline && advance > 0)
      emit(
        {.x     = x,
         .y     = y + style.font_size_px,
         .w     = advance,
         .h     = 1.f / scale,
         .color = style.bottom_color.to_argb_u32(),
         .mode  = graphics::sprite_mode::solid}
      );
    x += advance;
  }
  finish_line();
  out.height = y;
  return out;
}

auto GlyphAtlas::prewarm(std::string_view utf8, TextStyle const& style) -> status {
  if (auto q = layout(utf8, style); !q) return std::unexpected(q.error());
  return {};
}

auto GlyphAtlas::rasterizations() const noexcept -> std::uint64_t { return impl_->count; }

auto GlyphAtlas::reset() -> void { impl_->reset(); }

auto GlyphAtlas::epoch() const -> std::uint64_t { return impl_->epoch; }

auto GlyphAtlas::page() const -> glyph_page { return impl_->data; }

auto GlyphAtlas::pixels() const -> std::span<std::uint8_t const> { return *impl_->data; }

auto GlyphAtlas::side() const -> std::uint32_t { return impl_->side; }

auto GlyphAtlas::dirty() const -> bool { return impl_->dirty; }

auto GlyphAtlas::mark_uploaded() -> void { impl_->dirty = false; }
}  // namespace engine::text
