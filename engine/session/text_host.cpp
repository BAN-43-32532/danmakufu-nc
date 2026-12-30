module dnc.engine.session.render_session;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.math;
import dnc.engine.asset.text;
import dnc.engine.graphics;

namespace ranges = std::ranges;
namespace views  = std::views;

namespace engine::runtime {
namespace {
auto tint(session::PackedColor base, session::PackedColor color) noexcept -> session::PackedColor {
  session::PackedColor result{};
  for (unsigned shift = 0; shift < 32; shift += 8)
    result |= (((base >> shift) & 255u) * ((color >> shift) & 255u) / 255u) << shift;
  return result;
}

auto center_of(std::span<GlyphSprite const> sprites, bool subpixel = false) -> math::Vec2 {
  if (subpixel) {
    double left{}, top{}, right{}, bottom{};
    for (auto const& sprite: sprites) {
      auto const& rect = sprite.destination;
      left             = ranges::min(left, rect.left);
      top              = ranges::min(top, rect.top);
      right            = ranges::max(right, rect.right);
      bottom           = ranges::max(bottom, rect.bottom);
    }
    return {static_cast<float>((right + left) * .5), static_cast<float>((bottom + top) * .5)};
  }
  session::Primitive2DBuffer buffer;
  buffer.set_vertex_count(4);
  auto pixel = [](double v) {
    if (!std::isfinite(v) || v < std::numeric_limits<int>::min() || v > std::numeric_limits<int>::max()) return 0;
    return static_cast<int>(v);
  };
  int left{}, top{}, right{}, bottom{};
  for (auto const& sprite: sprites) {
    buffer.set_dest_rect(sprite.destination);
    auto rect = buffer.dest_rect();
    left      = ranges::min(left, pixel(rect.left));
    top       = ranges::min(top, pixel(rect.top));
    right     = ranges::max(right, pixel(rect.right));
    bottom    = ranges::max(bottom, pixel(rect.bottom));
  }
  auto const x = (std::int64_t{right} + left) / 2;
  auto const y = (std::int64_t{bottom} + top) / 2;
  return {static_cast<float>(x), static_cast<float>(y)};
}
}  // namespace

auto TextBatch::draw(
  RenderHost                                                            host,
  TextPlacement const&                                                  placement,
  engine::FunctionRef<void(session::VertexStream, TextureEntry const*)> submit
) const -> void {
  session::Transform3D transform;
  transform.angle_    = placement.angle;
  transform.scale_    = placement.scale;
  bool const changed  = transform.changed();
  bool const subpixel = host.graphics.subpixel_rendering();
  auto const center   = changed && placement.automatic ? center_of(sprites, subpixel) : placement.center;
  auto const matrix   = transform.local();
  auto       offset   = [subpixel](float value) {
    // The positive limit rounds up to 2^63 in float, so it must be exclusive.
    constexpr auto lower = static_cast<float>(std::numeric_limits<std::int64_t>::min());
    if (!std::isfinite(value) || value < lower || value >= -lower) return 0.f;
    return subpixel ? value : static_cast<float>(text::clamp_pixel(static_cast<std::int64_t>(value)));
  };
  auto const                  offset_x = offset(placement.x);
  auto const                  offset_y = offset(placement.y);
  session::SpriteList2DBuffer buffer;
  buffer.set_vertex_count(4);
  for (auto const& sprite: sprites) {
    if (!sprite.page || sprite.side <= 0) continue;
    buffer.set_source_rect(sprite.source, {sprite.side, sprite.side});
    buffer.set_dest_rect(sprite.destination);
    for (int i = 0; i < 4; ++i)
      buffer.set_vertex_color({.index = i, .color = tint(i < 2 ? sprite.top : sprite.bottom, placement.color)});
    if (changed) {
      float const half_offset = subpixel ? .5f : 0.f;
      for (auto& vertex: buffer.vertices()) {
        auto& point = vertex.position;
        auto  v =
          math::mul(math::Vec4{point.x + half_offset - center.x, point.y + half_offset - center.y, point.z, 1}, matrix);
        if (!std::isfinite(v.w) || v.w == 0) continue;
        point.x = v.x / v.w + (center.x + offset_x) - half_offset;
        point.y = v.y / v.w + (center.y + offset_y) - half_offset;
        point.z = v.z / v.w;
      }
    } else {
      auto rect    = buffer.dest_rect();
      rect.left   += offset_x;
      rect.right  += offset_x;
      rect.top    += offset_y;
      rect.bottom += offset_y;
      buffer.set_dest_rect(rect);
    }
    submit(host.expand(buffer, {}, {session::Primitive::triangle_strip}), sprite.page.get());
  }
}

auto TextHost::sync(GraphicsHost& graphics) -> void {
  auto scale = graphics.raster_scale();
  if (scale_ != scale) {
    if (scale_ != 0) graphics.atlas.reset();
    scale_ = scale;
  }
  if (epoch_ != graphics.atlas.epoch()) {
    clear();
    epoch_ = graphics.atlas.epoch();
  }
}

auto TextHost::glyph(
  GraphicsHost&                                                                graphics,
  text::GlyphCacheKey                                                          key,
  engine::FunctionRef<std::optional<GlyphMetrics>(text::GlyphCacheKey const&)> measure
) -> Entry {
  sync(graphics);
  if (auto entry = cache_.find(key)) return entry;
  auto metrics = measure(key);
  if (!metrics) return {};
  auto result = text::rasterize(graphics.atlas, key, {metrics->height, scale_});
  if (!result || result->instances.size() != result->pages.size()) return {};
  std::shared_ptr<Glyph> entry = std::make_unique<Glyph>();
  entry->width                 = text::clamp_pixel(std::int64_t{metrics->advance} + 2LL * key.font.inset());
  entry->quads                 = std::move(*result);
  auto const side              = graphics.atlas.side();
  if (side <= 0 || !std::in_range<int>(side)) return {};
  for (auto const& page: entry->quads.pages) {
    if (!page) return {};
    if (!entry->pages.empty() && entry->pages.back()->image->page == page) entry->pages.push_back(entry->pages.back());
    else {
      TextureRef texture    = std::make_unique<TextureEntry>();
      texture->image->glyph = true;
      texture->image->page  = page;
      texture->info         = {side, side};
      entry->pages.emplace_back(std::move(texture));
    }
  }
  sync(graphics);
  cache_.add(std::move(key), entry);
  return entry;
}

auto TextHost::build(
  GraphicsHost&                                                                graphics,
  text::TextInfo const&                                                        info,
  text::LayoutOptions const&                                                   options,
  engine::FunctionRef<std::optional<GlyphMetrics>(text::GlyphCacheKey const&)> measure,
  engine::FunctionRef<void(text::Placement, TextBatch&)>                       ruby
) -> TextBatch {
  TextBatch  batch, strokes, shadows;
  auto const fixed =
    options.fixed_width > 0 ? text::clamp_pixel(std::int64_t{options.fixed_width} + options.spacing) : 0;
  for (int attempt = 0; attempt < 2; ++attempt) {
    batch.sprites.clear();
    strokes.sprites.clear();
    shadows.sprites.clear();
    sync(graphics);
    auto       start = epoch_;
    auto       page  = graphics.atlas.page();
    TextureRef active_page;
    auto       style = options.font;
    text::place_text(info, options, [&](text::Placement placement) -> std::optional<int> {
      if (!placement.ruby.empty()) {
        ruby(placement, batch);
        return 0;
      }
      style.height = placement.size;
      style.weight = placement.weight;
      style.italic = placement.italic;
      style.top    = placement.top;
      style.bottom = placement.bottom;
      style.edge   = placement.edge;
      auto entry   = glyph(graphics, {placement.code, style}, measure);
      if (!entry) return fixed;
      auto side = graphics.atlas.side();
      if (side <= 0 || !std::in_range<int>(side)) return fixed;
      auto        size   = static_cast<float>(side);
      auto        border = style.inset();
      std::size_t index{};
      auto const  subpixel = graphics.subpixel_rendering();
      for (auto const& q: entry->quads.instances) {
        double      x = subpixel
                        ? static_cast<double>(placement.x) + border + q.x
                        : static_cast<float>(text::clamp_pixel(static_cast<std::int64_t>(placement.x) + border)) + q.x;
        double      y = subpixel
                        ? static_cast<double>(placement.y) + border + q.y
                        : static_cast<float>(text::clamp_pixel(static_cast<std::int64_t>(placement.y) + border)) + q.y;
        auto&       layer   = index < entry->quads.shadows ? shadows : index < entry->quads.bodies ? strokes : batch;
        // Adjacent characters on the same atlas have identical texture state.
        // Preserve a single image identity so merge_triangles can join them.
        auto const& texture = entry->pages[index++];
        if (!active_page || active_page->image->page != texture->image->page) active_page = texture;
        layer.sprites.push_back({
          {          x,           y,     x + q.w,     y + q.h},
          {q.u0 * size, q.v0 * size, q.u1 * size, q.v1 * size},
          active_page,
          q.color,
          q.mode == graphics::sprite_mode::gradient_glyph ? q.bottom_color : q.color,
          static_cast<int>(side)
        });
      }
      if (options.fixed_width > 0) return fixed;
      return text::clamp_pixel(std::int64_t{entry->width} - style.inset() + options.spacing);
    });
    if (graphics.atlas.epoch() == start && graphics.atlas.page() == page) break;
  }
  if (shadows.sprites.empty() && strokes.sprites.empty()) return batch;
  if (shadows.sprites.empty()) shadows = std::move(strokes);
  else shadows.sprites.append_range(strokes.sprites | views::as_rvalue);
  shadows.sprites.append_range(batch.sprites | views::as_rvalue);
  return shadows;
}
}  // namespace engine::runtime
