module;
#include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#include <initguid.h>

// The DirectWrite declarations use the C interface.
#include <dwrite_3.h>
#include <windows.h>

module dnc.engine.assets.text;
import std;
import dnc.engine.assets.unicode;
import dnc.engine.core.types;
import dnc.engine.graphics;
import dnc.engine.core.math;

namespace engine::text {
namespace {
constexpr auto unavailable = std::unexpected(error::platform_unavailable);
constexpr auto invalid     = std::unexpected(error::invalid_argument);

template<class object_type>
class Com {
 public:
  Com() = default;

  ~Com() { reset(); }

  Com(Com&& other) noexcept: ptr_(std::exchange(other.ptr_, nullptr)) {}

  auto operator=(Com&& other) noexcept -> Com& {
    if (this != &other) {
      reset();
      ptr_ = std::exchange(other.ptr_, nullptr);
    }
    return *this;
  }

  auto reset() -> void {
    if (ptr_) IUnknown_Release(reinterpret_cast<IUnknown*>(ptr_));
    ptr_ = nullptr;
  }

  auto get() const -> object_type* { return ptr_; }

  auto put() -> object_type** {
    reset();
    return &ptr_;
  }

  auto address() -> void** { return reinterpret_cast<void**>(put()); }

 private:
  object_type* ptr_{};
};

auto widen(std::string_view value) -> std::wstring { return from_utf8(value).value_or(std::wstring{}); }

struct FontKey {
  std::wstring name;
  bool         bold, italic;
  auto         operator<=>(FontKey const&) const = default;
};

struct Face {
  Com<IDWriteFontFace> font;
  unsigned             id{};
};

struct GlyphKey {
  unsigned face;
  UINT16   glyph;
  unsigned size_q16;
  unsigned radius;
  auto     operator<=>(GlyphKey const&) const = default;
};

struct Glyph {
  unsigned x{}, y{}, width{}, height{};
  int      left{}, top{};
};

struct Character {
  Face*  face;
  UINT16 glyph;
  UINT32 position;
};

constexpr unsigned gutter = 2;
}  // namespace

struct GlyphAtlas::Impl {
  Com<IDWriteFactory2>               factory;
  Com<IDWriteFontCollection>         collection;
  Com<IDWriteFactory5>               custom;
  Com<IDWriteInMemoryFontFileLoader> loader;
  std::vector<Com<IDWriteFontFile>>  files;

  ~Impl() {
    if (loader.get())
      IDWriteFactory5_UnregisterFontFileLoader(custom.get(), reinterpret_cast<IDWriteFontFileLoader*>(loader.get()));
  }

  // Installing a font validates its file immediately. A burst of installs
  // needs only one merge with the system collection, at the first lookup.
  bool collection_pending{};

  auto install(std::span<std::byte const> bytes) -> status {
    if (bytes.empty() || bytes.size() > std::numeric_limits<std::uint32_t>::max() || !side) return invalid;
    if (!loader.get()) {
      if (
        FAILED(IDWriteFactory2_QueryInterface(factory.get(), IID_IDWriteFactory5, custom.address()))
        || FAILED(IDWriteFactory5_CreateInMemoryFontFileLoader(custom.get(), loader.put()))
      )
        return unavailable;
      if (
        FAILED(
          IDWriteFactory5_RegisterFontFileLoader(custom.get(), reinterpret_cast<IDWriteFontFileLoader*>(loader.get()))
        )
      ) {
        loader.reset();
        return unavailable;
      }
    }
    Com<IDWriteFontFile>        file;
    Com<IDWriteFontSetBuilder1> builder;
    if (
      FAILED(IDWriteInMemoryFontFileLoader_CreateInMemoryFontFileReference(
        loader.get(),
        reinterpret_cast<IDWriteFactory*>(factory.get()),
        bytes.data(),
        static_cast<UINT32>(bytes.size()),
        nullptr,
        file.put()
      ))
      || FAILED(IDWriteFactory5_CreateFontSetBuilder(custom.get(), builder.put()))
      || FAILED(IDWriteFontSetBuilder1_AddFontFile(builder.get(), file.get()))
    )
      return invalid;
    files.push_back(std::move(file));
    collection_pending = true;
    fonts.clear();
    reset();
    return {};
  }

  auto refresh() -> status {
    if (!collection_pending) return {};
    Com<IDWriteFontSetBuilder1> builder;
    Com<IDWriteFontSet>         system, combined;
    Com<IDWriteFontCollection>  replacement;
    Com<IDWriteFontCollection1> updated;
    if (
      FAILED(IDWriteFactory5_CreateFontSetBuilder(custom.get(), builder.put()))
      || FAILED(IDWriteFontSetBuilder1_AddFontFile(builder.get(), files.back().get()))
    )
      return unavailable;
    for (auto& installed: std::span(files).first(files.size() - 1))
      if (FAILED(IDWriteFontSetBuilder1_AddFontFile(builder.get(), installed.get()))) return unavailable;
    if (
      FAILED(IDWriteFactory5_GetSystemFontSet(custom.get(), system.put()))
      || FAILED(IDWriteFontSetBuilder1_AddFontSet(builder.get(), system.get()))
      || FAILED(IDWriteFontSetBuilder1_CreateFontSet(builder.get(), combined.put()))
      || FAILED(IDWriteFactory5_CreateFontCollectionFromFontSet(custom.get(), combined.get(), updated.put()))
      || FAILED(IDWriteFontCollection1_QueryInterface(updated.get(), IID_IDWriteFontCollection, replacement.address()))
    )
      return unavailable;
    collection         = std::move(replacement);
    collection_pending = false;
    return {};
  }

  std::map<FontKey, Face>                    fonts;
  std::map<GlyphKey, Glyph>                  cache;
  unsigned                                   side{}, x{}, y{}, row_height{};
  bool                                       dirty{};
  std::uint64_t                              epoch{1};
  std::shared_ptr<std::vector<std::uint8_t>> data = std::make_unique<std::vector<std::uint8_t>>();

  auto reset() -> void {
    // Every glyph lies in the packed prefix. Consecutive font installs can
    // invalidate an already blank page without writing it all over again.
    auto const rows = y + row_height;
    x = y = row_height = 0;
    cache.clear();
    // Quads that have not yet been submitted must retain the previous page.
    if (data.use_count() == 1) std::ranges::fill(std::span(*data).first(std::size_t{rows} * side), 0);
    else data = std::make_unique<std::vector<std::uint8_t>>(std::size_t{side} * side);
    dirty = true;
    ++epoch;
  }

  explicit Impl(unsigned extent) {
    if (extent <= gutter * 2 || extent > 16384) return;
    if (
      FAILED(DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED, IID_IDWriteFactory2, reinterpret_cast<IUnknown**>(factory.put())
      ))
      || FAILED(IDWriteFactory2_GetSystemFontCollection(factory.get(), collection.put(), false))
    )
      return;
    side = extent;
    data->resize(std::size_t{side} * side);
  }

  auto font(FontKey const& key) -> Face* {
    if (auto it = fonts.find(key); it != fonts.end()) return &it->second;
    UINT32 index{};
    BOOL   exists{};
    if (FAILED(IDWriteFontCollection_FindFamilyName(collection.get(), key.name.c_str(), &index, &exists)) || !exists)
      return nullptr;
    Com<IDWriteFontFamily> family;
    Com<IDWriteFont>       match;
    Face                   face;
    if (
      FAILED(IDWriteFontCollection_GetFontFamily(collection.get(), index, family.put()))
      || FAILED(IDWriteFontFamily_GetFirstMatchingFont(
        family.get(),
        key.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        key.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
        match.put()
      ))
      || FAILED(IDWriteFont_CreateFontFace(match.get(), face.font.put()))
    )
      return nullptr;
    face.id = static_cast<unsigned>(fonts.size());
    return &fonts.emplace(key, std::move(face)).first->second;
  }

  std::uint64_t raster_count{};

  auto raster(Face const& face, GlyphKey const& key) -> result<Glyph> {
    if (key.radius > 64) return invalid;
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    auto const em_px = static_cast<float>(key.size_q16) / 16.f;
    ++raster_count;
    DWRITE_GLYPH_RUN             run{face.font.get(), em_px, 1, &key.glyph, nullptr, nullptr, false, 0};
    Com<IDWriteGlyphRunAnalysis> analysis;
    if (
      FAILED(IDWriteFactory2_CreateGlyphRunAnalysis(
        factory.get(),
        &run,
        nullptr,
        DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
        DWRITE_MEASURING_MODE_NATURAL,
        DWRITE_GRID_FIT_MODE_DISABLED,
        DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
        0,
        0,
        analysis.put()
      ))
    )
      return unavailable;
    RECT           rect{};
    constexpr auto mask = DWRITE_TEXTURE_ALIASED_1x1;
    if (FAILED(IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis.get(), mask, &rect))) return unavailable;
    if (rect.right <= rect.left || rect.bottom <= rect.top) return Glyph{};
    auto const width  = static_cast<unsigned>(rect.right - rect.left),
               height = static_cast<unsigned>(rect.bottom - rect.top);
    auto const radius = key.radius;
    auto const w = width + 2 * radius, h = height + 2 * radius;
    if (w + 2 * gutter > side || h + 2 * gutter > side) return invalid;
    if (x + w + 2 * gutter > side) {
      x          = 0;
      y         += row_height;
      row_height = 0;
    }
    if (y + h + 2 * gutter > side) reset();
    std::vector<BYTE> coverage(std::size_t{width} * height);
    if (
      FAILED(IDWriteGlyphRunAnalysis_CreateAlphaTexture(
        analysis.get(), mask, &rect, coverage.data(), static_cast<UINT32>(coverage.size())
      ))
    )
      return unavailable;
    Glyph glyph{
      x + gutter, y + gutter, w, h, rect.left - static_cast<int>(radius), rect.top - static_cast<int>(radius)
    };
    // Dilate the coverage mask with a circular kernel for the stroke.
    if (!radius) {
      for (unsigned j = 0; j < height; ++j)
        std::ranges::copy_n(&coverage[std::size_t{j} * width], width, &(*data)[(glyph.y + j) * side + glyph.x]);
    } else {
      std::array<unsigned, 129> spans{};
      for (unsigned dy = 0; dy <= 2 * radius; ++dy) {
        auto const v = static_cast<int>(dy) - static_cast<int>(radius);
        spans[dy] =
          static_cast<unsigned>(std::sqrt(static_cast<double>(radius * radius - static_cast<unsigned>(v * v))));
      }
      for (unsigned j = 0; j < height; ++j)
        for (unsigned i = 0; i < width; ++i) {
          auto const alpha = coverage[std::size_t{j} * width + i];
          if (!alpha) continue;
          for (unsigned dy = 0; dy <= 2 * radius; ++dy) {
            auto const span  = spans[dy];
            auto const start = (glyph.y + j + dy) * side + glyph.x + i + radius - span;
            for (unsigned k = 0; k <= span * 2; ++k) (*data)[start + k] = std::max((*data)[start + k], alpha);
          }
        }
    }
    x         += w + 2 * gutter;
    row_height = std::max(row_height, h + 2 * gutter);
    dirty      = true;
    cache.emplace(key, glyph);
    return glyph;
  }

  auto layout(std::wstring const& value, TextStyle const& style) -> result<TextQuads> {
    if (!side) return unavailable;
    auto const scale = style.raster_scale, em = style.font_size_px * scale;
    if (
      !(style.font_size_px > 0
        && scale > 0
        && em >= 1
        && em <= static_cast<float>(side)
        && style.max_width >= 0
        && style.max_width <= 1e7f
        && style.outline_width_px >= 0
        && style.outline_width_px * scale <= 64)
      || style.align > alignment::trailing
    )
      return invalid;
    if (!refresh()) return unavailable;
    auto const                size_q16 = static_cast<unsigned>(std::lround(em * 16.f));
    std::vector<std::wstring> names{
      widen(style.family), L"Yu Gothic UI", L"Segoe UI", L"Meiryo", L"Microsoft YaHei", L"MS Gothic"
    };
    auto const find_face = [&](std::wstring const& name) { return font({name, style.bold, style.italic}); };
    auto const primary   = std::ranges::find_if(names, find_face);
    if (primary == names.end()) return unavailable;
    Com<IDWriteTextFormat> format;
    if (
      FAILED(IDWriteFactory2_CreateTextFormat(
        factory.get(),
        primary->c_str(),
        collection.get(),
        style.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
        style.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        style.font_size_px,
        L"ja-JP",
        format.put()
      ))
    )
      return unavailable;
    Com<IDWriteTextLayout> layout;
    if (
      FAILED(IDWriteFactory2_CreateTextLayout(
        factory.get(),
        value.data(),
        static_cast<UINT32>(value.size()),
        format.get(),
        style.max_width > 0 ? style.max_width : 1e7f,
        1e7f,
        layout.put()
      ))
    )
      return unavailable;
    std::vector<Character> characters;
    for (UINT32 i = 0; i < value.size();) {
      auto const   pos  = i;
      auto         rest = std::wstring_view{value}.substr(i);
      UINT32 const cp   = take_point(rest);
      if (!scalar(cp)) return invalid;
      i = static_cast<UINT32>(value.size() - rest.size());
      if (cp <= 32 || cp == 0x3000) continue;
      UINT16 glyph{};
      for (auto const& name: names) {
        auto* face = find_face(name);
        if (!face || FAILED(IDWriteFontFace_GetGlyphIndices(face->font.get(), &cp, 1, &glyph)) || !glyph) continue;
        if (
          name != *primary
          && FAILED(IDWriteTextLayout_SetFontFamilyName(layout.get(), name.c_str(), DWRITE_TEXT_RANGE{pos, i - pos}))
        )
          return unavailable;
        characters.push_back({face, glyph, pos});
        break;
      }
      if (characters.empty() || characters.back().position != pos) characters.push_back({find_face(*primary), 0, pos});
    }
    if (style.max_width > 0) {
      auto const align = style.align == alignment::center   ? DWRITE_TEXT_ALIGNMENT_CENTER
                       : style.align == alignment::trailing ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                            : DWRITE_TEXT_ALIGNMENT_LEADING;
      if (FAILED(IDWriteTextLayout_SetTextAlignment(layout.get(), align))) return unavailable;
    }
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(IDWriteTextLayout_GetMetrics(layout.get(), &metrics))) return unavailable;
    UINT32                           count{};
    std::vector<DWRITE_LINE_METRICS> lines(metrics.lineCount);
    if (
      lines.empty() || FAILED(IDWriteTextLayout_GetLineMetrics(layout.get(), lines.data(), metrics.lineCount, &count))
    )
      return unavailable;
    TextQuads                             result{metrics.widthIncludingTrailingWhitespace, metrics.height, {}};
    std::vector<graphics::SpriteInstance> strokes, body;
    std::vector<glyph_page>               stroke_pages, body_pages;
    auto const                            radius = static_cast<unsigned>(std::ceil(style.outline_width_px * scale));
    unsigned                              line{}, end = lines.front().length;
    for (auto ch: characters) {
      while (ch.position >= end && line + 1 < count) end += lines[++line].length;
      float                   px{}, py{};
      DWRITE_HIT_TEST_METRICS hit{};
      if (FAILED(IDWriteTextLayout_HitTestTextPosition(layout.get(), ch.position, false, &px, &py, &hit)))
        return unavailable;
      auto const quad = [&](Glyph const& g, math::Color color) {
        graphics::SpriteInstance item;
        item.x            = px + static_cast<float>(g.left) / scale;
        item.y            = py + lines[line].baseline + static_cast<float>(g.top) / scale;
        item.w            = static_cast<float>(g.width) / scale;
        item.h            = static_cast<float>(g.height) / scale;
        auto const extent = static_cast<float>(side);
        item.u0           = static_cast<float>(g.x) / extent;
        item.v0           = static_cast<float>(g.y) / extent;
        item.u1           = static_cast<float>(g.x + g.width) / extent;
        item.v1           = static_cast<float>(g.y + g.height) / extent;
        item.mode         = graphics::sprite_mode::glyph;
        item.color        = color.to_argb_u32();
        return item;
      };
      auto base = raster(*ch.face, {ch.face->id, ch.glyph, size_q16, 0});
      if (!base) return std::unexpected(base.error());
      if (!base->width) continue;
      body_pages.push_back(data);
      if (style.shadow_offset_x != 0 || style.shadow_offset_y != 0) {
        auto shadow = quad(*base, style.shadow_color);
        shadow.x   += style.shadow_offset_x;
        shadow.y   += style.shadow_offset_y;
        result.instances.push_back(shadow);
        result.pages.push_back(data);
      }
      if (radius) {
        auto outline = raster(*ch.face, {ch.face->id, ch.glyph, size_q16, radius});
        if (!outline) return std::unexpected(outline.error());
        strokes.push_back(quad(*outline, style.outline_color));
        stroke_pages.push_back(data);
      }
      auto item         = quad(*base, style.top_color);
      item.mode         = graphics::sprite_mode::gradient_glyph;
      item.bottom_color = style.bottom_color.to_argb_u32();
      body.push_back(item);
    }
    result.instances.insert(result.instances.end(), strokes.begin(), strokes.end());
    result.instances.insert(result.instances.end(), body.begin(), body.end());
    result.pages.insert(result.pages.end(), stroke_pages.begin(), stroke_pages.end());
    result.pages.insert(result.pages.end(), body_pages.begin(), body_pages.end());
    return result;
  }
};

GlyphAtlas::GlyphAtlas(std::uint32_t side): impl_(std::make_unique<Impl>(side)) {}

GlyphAtlas::~GlyphAtlas()                                        = default;
GlyphAtlas::GlyphAtlas(GlyphAtlas&&) noexcept                    = default;
auto GlyphAtlas::operator=(GlyphAtlas&&) noexcept -> GlyphAtlas& = default;

auto GlyphAtlas::layout(std::string_view utf8, TextStyle const& style) -> result<TextQuads> {
  if (utf8.empty()) return TextQuads{};
  auto value = widen(utf8);
  if (value.empty()) return invalid;
  return impl_->layout(value, style);
}

auto GlyphAtlas::rasterizations() const noexcept -> std::uint64_t { return impl_->raster_count; }

auto GlyphAtlas::prewarm(std::string_view utf8, TextStyle const& style) -> status {
  if (utf8.empty()) return {};
  auto const value = widen(utf8);
  if (value.empty()) return invalid;
  std::wstring     unique;
  std::set<UINT32> seen;
  auto             rest = std::wstring_view(value);
  while (!rest.empty()) {
    auto const before = rest;
    auto const cp     = take_point(rest);
    if (!scalar(cp)) return invalid;
    if (cp > 32 && cp != 0x3000 && seen.insert(cp).second) unique.append(before.substr(0, before.size() - rest.size()));
  }
  if (!unique.empty()) {
    auto result = impl_->layout(unique, style);
    if (!result) return std::unexpected(result.error());
  }
  return {};
}

auto GlyphAtlas::side() const -> std::uint32_t { return impl_->side; }

auto GlyphAtlas::install_font(std::span<std::byte const> bytes) -> status { return impl_->install(bytes); }

auto GlyphAtlas::has_family(std::string_view family) const -> bool {
  UINT32 index{};
  BOOL   exists{};
  return impl_->refresh()
      && impl_->collection.get()
      && SUCCEEDED(
           IDWriteFontCollection_FindFamilyName(impl_->collection.get(), widen(family).c_str(), &index, &exists)
      )
      && exists;
}

auto GlyphAtlas::reset() -> void { impl_->reset(); }

auto GlyphAtlas::epoch() const -> std::uint64_t { return impl_->epoch; }

auto GlyphAtlas::page() const -> glyph_page { return impl_->data; }

auto GlyphAtlas::pixels() const -> std::span<std::uint8_t const> { return *impl_->data; }

auto GlyphAtlas::dirty() const -> bool { return impl_->dirty; }

auto GlyphAtlas::mark_uploaded() -> void { impl_->dirty = false; }
}  // namespace engine::text
