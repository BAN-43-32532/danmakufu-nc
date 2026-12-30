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
    unsigned                 x{}, y{};
  };

  struct Key {
    font::Style face;
    char32_t    code{};
    unsigned    radius{}, leading{};
    bool        shadow{};
    auto        operator<=>(Key const&) const = default;
  };

  font::Collection                           fonts;
  std::map<Key, Glyph>                       glyphs;
  std::shared_ptr<std::vector<std::uint8_t>> data;
  unsigned                                   side{}, x{}, y{}, row_height{};
  bool                                       dirty{};
  std::uint64_t                              epoch{}, count{};

  explicit Impl(unsigned n): side{n >= 4 && n <= 16384 ? n : 0} { reset(); }

  auto reset() -> void {
    if (!data || data.use_count() > 1)
      data = std::make_unique<std::vector<std::uint8_t>>(static_cast<std::size_t>(side) * side);
    else std::ranges::fill(*data, 0);
    if (side) data->front() = 255;
    glyphs.clear();
    x = y      = 2;
    row_height = 0;
    dirty      = true;
    ++epoch;
  }

  auto lookup(Key const& key, Glyph const* base = nullptr) -> result<Glyph> {
    if (auto it = glyphs.find(key); it != glyphs.end()) return it->second;
    auto const   radius = key.radius, leading = key.leading;
    // A separate owner keeps the source alive if placing the stroke rolls the page.
    auto const   source = base ? data : nullptr;
    font::Bitmap bitmap;
    if (!base) {
      auto value = fonts.glyph(key.face, key.code, true);
      if (!value) return std::unexpected(error::platform_unavailable);
      bitmap = std::move(*value);
    }
    auto const width  = base ? static_cast<unsigned>(base->sprite.w) : static_cast<unsigned>(bitmap.width);
    auto const height = base ? static_cast<unsigned>(base->sprite.h) : static_cast<unsigned>(bitmap.height);
    auto const w = width + leading + radius, h = height + leading + radius;
    if (w + 4 > side || h + 4 > side) return std::unexpected(error::invalid_argument);
    if (x + w + 2 > side) {
      x          = 2;
      y         += row_height + 4;
      row_height = 0;
    }
    if (y + h + 2 > side) reset();
    auto const& coverage = bitmap.data;
    // Shadow borders use a clipped Manhattan kernel in the same single coverage layer.
    if (!radius) {
      for (unsigned j = 0; j < height; ++j)
        std::ranges::copy(std::span{coverage}.subspan(std::size_t{j} * width, width), &(*data)[(y + j) * side + x]);
    } else {
      // Compact shadows have little room on the clipped sides. Keep their
      // solid lining at 1/8 coverage, but fade faint samples proportionally.
      // Larger masks and full outlines expand at the original coverage.
      auto const gain = key.shadow && leading <= 2 && radius <= 4 ? 8u : 1u;
      for (unsigned j = 0; j < height; ++j)
        for (unsigned i = 0; i < width; ++i) {
          auto const alpha = (*source)[(base->y + j) * side + base->x + i];
          if (!alpha) continue;
          auto const inner = static_cast<std::uint8_t>(std::ranges::min(255u, gain * alpha));
          for (unsigned dy = 0; dy <= leading + radius; ++dy) {
            auto const vertical = dy < leading ? leading - dy : dy - leading;
            auto const span     = radius - vertical;
            auto const left     = leading - std::ranges::min(leading, span);
            auto const row      = (y + j + dy) * side + x + i;
            for (unsigned dx = left; dx <= leading + span; ++dx) {
              auto&      dst      = (*data)[row + dx];
              auto const distance = vertical + (dx < leading ? leading - dx : dx - leading);
              if (!distance) dst = 255;
              else if (distance < radius) dst = std::ranges::max(dst, inner);
              else {
                auto contribution = 2u * alpha / distance;
                if (key.shadow && (dx <= leading || dy <= leading)) contribution /= 2;
                dst = static_cast<std::uint8_t>(std::ranges::min(255u, dst + contribution));
              }
            }
          }
        }
    }
    auto const unit = 1.f / static_cast<float>(side);
    Glyph      g{
      .sprite =
        {.x    = base ? base->sprite.x - static_cast<float>(leading) : static_cast<float>(bitmap.left),
                 .y    = base ? base->sprite.y - static_cast<float>(leading) : static_cast<float>(bitmap.top),
                 .w    = static_cast<float>(w),
                 .h    = static_cast<float>(h),
                 .u0   = static_cast<float>(x) * unit,
                 .v0   = static_cast<float>(y) * unit,
                 .u1   = static_cast<float>(x + w) * unit,
                 .v1   = static_cast<float>(y + h) * unit,
                 .mode = graphics::sprite_mode::gradient_glyph},
      .advance = base ? base->advance : static_cast<float>(bitmap.advance),
      .x       = x,
      .y       = y
    };
    glyphs.emplace(key, g);
    x         += w + 4;
    row_height = std::ranges::max(row_height, h);
    dirty      = true;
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
  family = font::canonical(family);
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
  font::Style const face{
    std::string{font::canonical(style.family)}, static_cast<int>(std::round(em)), style.weight, style.italic
  };
  auto const metrics = impl_->fonts.metrics(face, -face.pixels);
  auto const radius  = static_cast<unsigned>(std::ceil(style.outline_width_px * scale));
  auto const leading = style.shadow_border
                       ? static_cast<unsigned>(std::ceil(std::ranges::min(scale, static_cast<float>(radius))))
                       : radius;
  TextQuads  strokes, body;
  float      x{}, y{};
  std::array layers{&out, &strokes, &body};
  std::array<std::size_t, 3> first{};
  auto                       finish_line = [&] {
    auto shift = std::ranges::max(0.f, style.max_width - x);
    if (style.align == alignment::center) shift *= .5f;
    if (style.align != alignment::leading)
      for (std::size_t i{}; i < layers.size(); ++i) {
        auto* layer = layers[i];
        auto& start = first[i];
        for (auto& item: std::span{layer->instances}.subspan(start)) item.x += shift;
        start = layer->instances.size();
      }
    out.width = std::ranges::max(out.width, x);
    x         = 0;
    y        += static_cast<float>(metrics.cell_height) / scale;
  };
  auto emit = [&](TextQuads& layer, graphics::SpriteInstance sprite) {
    layer.instances.push_back(sprite);
    layer.pages.push_back(page());
  };
  auto quad = [&](Impl::Glyph const& g) {
    auto item = g.sprite;
    item.x    = x + item.x / scale;
    item.y    = y + item.y / scale;
    item.w   /= scale;
    item.h   /= scale;
    item.mode = graphics::sprite_mode::glyph;
    return item;
  };
  for (auto code: *codes) {
    if (code == U'\r') continue;
    if (code == U'\n') {
      finish_line();
      continue;
    }
    auto g = impl_->lookup({face, code});
    if (!g) return std::unexpected(g.error());
    auto const advance = g->advance / scale;
    if (style.max_width > 0 && x > 0 && x + advance > style.max_width) finish_line();
    if (style.underline && advance > 0) {
      auto const               uv = .5f / static_cast<float>(side());
      graphics::SpriteInstance rule;
      rule.x  = x;
      rule.y  = y + static_cast<float>(metrics.ascent + metrics.descent / 2) / scale;
      rule.w  = advance;
      rule.h  = std::ranges::max(1.f / scale, style.font_size_px / 16.f);
      rule.u0 = rule.u1 = rule.v0 = rule.v1 = uv;
      rule.color                            = style.bottom_color.to_argb_u32();
      rule.mode                             = graphics::sprite_mode::glyph;
      emit(body, rule);
    }
    if (g->sprite.w > 0 && g->sprite.h > 0) {
      auto item = quad(*g);
      if (!style.shadow_border && (style.shadow_offset_x != 0 || style.shadow_offset_y != 0)) {
        auto shadow  = item;
        shadow.x    += style.shadow_offset_x;
        shadow.y    += style.shadow_offset_y;
        shadow.color = style.shadow_color.to_argb_u32();
        emit(out, shadow);
      }
      item.mode         = graphics::sprite_mode::gradient_glyph;
      item.color        = style.top_color.to_argb_u32();
      item.bottom_color = style.bottom_color.to_argb_u32();
      emit(body, item);
      if (radius) {
        auto outline = impl_->lookup({face, code, radius, leading, style.shadow_border}, &*g);
        if (!outline) return std::unexpected(outline.error());
        auto stroke  = quad(*outline);
        stroke.color = style.outline_color.to_argb_u32() | 0xff000000u;
        emit(style.shadow_border ? out : strokes, stroke);
      }
    }
    x += advance;
  }
  finish_line();
  out.height = y;
  out.shadows = out.instances.size();
  out.bodies  = out.shadows + strokes.instances.size();
  for (auto* layer: {&strokes, &body}) {
    out.instances.append_range(layer->instances);
    out.pages.append_range(layer->pages | std::views::as_rvalue);
  }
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
