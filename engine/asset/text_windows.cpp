module;
#include <version>
#include <initguid.h>

// The DirectWrite declarations use the C interface.
#include <dwrite_3.h>
#include <windows.h>

module dnc.engine.asset.text;
import std;
import dnc.engine.asset.unicode;
import dnc.engine.core.type;
import dnc.engine.graphics;
import dnc.engine.graphics.com;
import dnc.engine.core.math;
import dnc.engine.platform.desktop;

namespace ranges = std::ranges;
namespace views  = std::views;

namespace engine::text {
namespace {
constexpr auto unavailable = std::unexpected(error::platform_unavailable);
constexpr auto invalid     = std::unexpected(error::invalid_argument);

using graphics::detail::Com;

auto widen(std::string_view value) -> std::wstring { return from_utf8(value).value_or(std::wstring{}); }

struct FontKey {
  std::wstring name;
  int          weight{400};
  bool         italic{};
  auto         operator<=>(FontKey const&) const = default;
};

struct Face {
  Com<IDWriteFontFace> font;
  unsigned             id{};
  bool                 cff{};
  std::wstring         family;
  DWRITE_FONT_WEIGHT   weight{DWRITE_FONT_WEIGHT_NORMAL};
  DWRITE_FONT_STRETCH  stretch{DWRITE_FONT_STRETCH_NORMAL};
  DWRITE_FONT_STYLE    style{DWRITE_FONT_STYLE_NORMAL};
};

auto cff_outlines(IDWriteFontFace* face) -> bool {
  auto const type = IDWriteFontFace_GetType(face);
  if (type != DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION) return type == DWRITE_FONT_FACE_TYPE_CFF;
  for (auto tag: {DWRITE_MAKE_OPENTYPE_TAG('C', 'F', 'F', ' '), DWRITE_MAKE_OPENTYPE_TAG('C', 'F', 'F', '2')}) {
    void const* table{};
    void*       context{};
    UINT32      size{};
    BOOL        exists{};
    if (SUCCEEDED(IDWriteFontFace_TryGetFontTable(face, tag, &table, &size, &context, &exists)) && exists) {
      IDWriteFontFace_ReleaseFontTable(face, context);
      return true;
    }
  }
  return false;
}

struct GlyphKey {
  unsigned face;
  UINT16   glyph;
  unsigned size_q16;
  unsigned radius;
  bool     shadow_border{};
  unsigned leading{};
  bool     symmetric{};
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
  Com<IDWriteFontSet>                font_set;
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
    font_set           = std::move(combined);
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
    auto const rows = ranges::max(y + row_height, side ? 1u : 0u);
    x = y = row_height = 0;
    cache.clear();
    // Quads that have not yet been submitted must retain the previous page.
    if (data.use_count() == 1) ranges::fill(std::span(*data).first(std::size_t{rows} * side), 0);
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
    Com<IDWriteFontCollection1> system;
    if (SUCCEEDED(IDWriteFontCollection_QueryInterface(collection.get(), IID_IDWriteFontCollection1, system.address())))
      IDWriteFontCollection1_GetFontSet(system.get(), font_set.put());
    side = extent;
    data->resize(std::size_t{side} * side);
  }

  // A Win32/full name can select a single weight inside a larger WWS family.
  // Resolve both the collection name and the face attributes before shaping.
  auto family_name(IDWriteFontSet* matches, UINT32 candidate, UINT32& index) const -> std::wstring {
    for (auto property:
         {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, DWRITE_FONT_PROPERTY_ID_FAMILY_NAME}) {
      Com<IDWriteLocalizedStrings> names;
      BOOL                         exists{};
      if (FAILED(IDWriteFontSet_GetPropertyValues(matches, candidate, property, &exists, names.put())) || !exists)
        continue;
      for (UINT32 i{}; i < IDWriteLocalizedStrings_GetCount(names.get()); ++i) {
        UINT32 length{};
        if (FAILED(IDWriteLocalizedStrings_GetStringLength(names.get(), i, &length)) || !length) continue;
        std::wstring name(length + 1, L'\0');
        if (FAILED(IDWriteLocalizedStrings_GetString(names.get(), i, name.data(), length + 1))) continue;
        name.resize(length);
        if (SUCCEEDED(IDWriteFontCollection_FindFamilyName(collection.get(), name.c_str(), &index, &exists)) && exists)
          return name;
      }
    }
    return {};
  }

  auto resolve_alias(FontKey const& key, Face& face, UINT32& index) const -> bool {
    if (!font_set.get()) return false;
    for (auto property:
         {DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME,
          DWRITE_FONT_PROPERTY_ID_FULL_NAME,
          DWRITE_FONT_PROPERTY_ID_PREFERRED_FAMILY_NAME,
          DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME}) {
      DWRITE_FONT_PROPERTY query{.propertyId = property, .propertyValue = key.name.c_str(), .localeName = nullptr};
      Com<IDWriteFontSet>  matches;
      if (FAILED(IDWriteFontSet_GetMatchingFonts(font_set.get(), &query, 1, matches.put()))) continue;
      int        best  = std::numeric_limits<int>::max();
      auto const count = IDWriteFontSet_GetFontCount(matches.get());
      for (UINT32 i{}; i < count; ++i) {
        Com<IDWriteFontFaceReference> reference;
        Com<IDWriteFontFace3>         candidate;
        if (
          FAILED(IDWriteFontSet_GetFontFaceReference(matches.get(), i, reference.put()))
          || FAILED(IDWriteFontFaceReference_CreateFontFace(reference.get(), candidate.put()))
        )
          continue;
        auto weight   = IDWriteFontFace3_GetWeight(candidate.get());
        auto style    = IDWriteFontFace3_GetStyle(candidate.get());
        auto stretch  = IDWriteFontFace3_GetStretch(candidate.get());
        auto distance = std::abs(static_cast<int>(weight) - key.weight)
                      + (style == (key.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL) ? 0 : 1000)
                      + std::abs(static_cast<int>(stretch) - static_cast<int>(DWRITE_FONT_STRETCH_NORMAL));
        if (distance >= best) continue;
        UINT32 family_index{};
        auto   name = family_name(matches.get(), i, family_index);
        if (name.empty()) continue;
        best         = distance;
        index        = family_index;
        face.family  = std::move(name);
        // Full names such as "Segoe UI Light" select their own face at the default weight.
        face.weight  = key.weight == 400 ? weight : static_cast<DWRITE_FONT_WEIGHT>(key.weight);
        face.style   = key.italic ? DWRITE_FONT_STYLE_ITALIC : style;
        face.stretch = stretch;
      }
      if (best != std::numeric_limits<int>::max()) return true;
    }
    return false;
  }

  auto font(FontKey const& key) -> Face* {
    if (key.name.empty()) return nullptr;
    if (auto it = fonts.find(key); it != fonts.end()) return it->second.font.get() ? &it->second : nullptr;
    UINT32 index{};
    BOOL   exists{};
    Face   face;
    if (FAILED(IDWriteFontCollection_FindFamilyName(collection.get(), key.name.c_str(), &index, &exists)))
      return nullptr;
    if (exists) {
      face.family = key.name;
      face.weight = static_cast<DWRITE_FONT_WEIGHT>(key.weight);
      if (key.italic) face.style = DWRITE_FONT_STYLE_ITALIC;
    } else if (!resolve_alias(key, face, index)) {
      // Negative entries are invalidated along with faces when a font is installed.
      fonts.try_emplace(key);
      return nullptr;
    }
    Com<IDWriteFontFamily> family;
    Com<IDWriteFont>       match;
    if (
      FAILED(IDWriteFontCollection_GetFontFamily(collection.get(), index, family.put()))
      || FAILED(
        IDWriteFontFamily_GetFirstMatchingFont(family.get(), face.weight, face.stretch, face.style, match.put())
      )
      || FAILED(IDWriteFont_CreateFontFace(match.get(), face.font.put()))
    )
      return nullptr;
    face.id  = static_cast<unsigned>(fonts.size());
    face.cff = cff_outlines(face.font.get());
    if (GetEnvironmentVariableW(L"DNC_TRACE_FONT", nullptr, 0))
      io::diagnostic(
        std::format(
          "font requested={} family={} weight={} face={}\n",
          to_utf8(key.name).value_or(""),
          to_utf8(face.family).value_or(""),
          static_cast<int>(IDWriteFont_GetWeight(match.get())),
          face.id
        )
      );
    return &fonts.emplace(key, std::move(face)).first->second;
  }

  auto gdi_family(std::wstring const& requested, TextStyle const& style, int weight) const -> std::wstring {
    FontStyle query{
      .family  = requested,
      .height  = static_cast<int>(style.font_size_px),
      .weight  = weight,
      .italic  = static_cast<std::uint8_t>(style.italic),
      .charset = style.charset
    };
    auto        mapped = platform::desktop::resolve_font_face(query);
    auto const& name   = mapped.empty() ? requested : mapped;
    LOGFONTW    spec{};
    spec.lfHeight  = query.height;
    spec.lfWeight  = weight;
    spec.lfItalic  = query.italic;
    spec.lfCharSet = style.charset;
    ranges::copy(name | views::take(LF_FACESIZE - 1), spec.lfFaceName);
    Com<IDWriteGdiInterop>       interop;
    Com<IDWriteFont>             match;
    Com<IDWriteFontFamily>       family;
    Com<IDWriteLocalizedStrings> names;
    UINT32                       length{};
    if (
      FAILED(IDWriteFactory2_GetGdiInterop(factory.get(), interop.put()))
      || FAILED(IDWriteGdiInterop_CreateFontFromLOGFONT(interop.get(), &spec, match.put()))
      || FAILED(IDWriteFont_GetFontFamily(match.get(), family.put()))
      || FAILED(IDWriteFontFamily_GetFamilyNames(family.get(), names.put()))
      || FAILED(IDWriteLocalizedStrings_GetStringLength(names.get(), 0, &length))
      || !length
    )
      return mapped;
    std::wstring resolved(length + 1, L'\0');
    if (FAILED(IDWriteLocalizedStrings_GetString(names.get(), 0, resolved.data(), length + 1))) return mapped;
    resolved.resize(length);
    return resolved;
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
        key.symmetric ? DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC : DWRITE_RENDERING_MODE_GDI_NATURAL,
        key.symmetric ? DWRITE_MEASURING_MODE_NATURAL : DWRITE_MEASURING_MODE_GDI_NATURAL,
        key.symmetric ? DWRITE_GRID_FIT_MODE_DISABLED : DWRITE_GRID_FIT_MODE_ENABLED,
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
    auto const width   = static_cast<unsigned>(rect.right - rect.left),
               height  = static_cast<unsigned>(rect.bottom - rect.top);
    auto const radius  = key.radius;
    auto const leading = key.shadow_border ? key.leading : radius;
    auto const w = width + leading + radius, h = height + leading + radius;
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
      x + gutter, y + gutter, w, h, rect.left - static_cast<int>(leading), rect.top - static_cast<int>(leading)
    };
    // Shadow borders use a clipped Manhattan kernel in the same single coverage layer.
    if (!radius) {
      for (unsigned j = 0; j < height; ++j)
        ranges::copy_n(&coverage[std::size_t{j} * width], width, &(*data)[(glyph.y + j) * side + glyph.x]);
    } else {
      // Compact shadows have little room on the clipped sides. Keep their
      // solid lining at 1/8 coverage, but fade faint samples proportionally.
      // Larger masks and full outlines expand at the original coverage.
      auto const gain = key.shadow_border && leading <= 2 && radius <= 4 ? 8u : 1u;
      for (unsigned j = 0; j < height; ++j)
        for (unsigned i = 0; i < width; ++i) {
          auto const alpha = coverage[std::size_t{j} * width + i];
          if (!alpha) continue;
          auto const inner = static_cast<BYTE>(ranges::min(255u, gain * alpha));
          for (unsigned dy = 0; dy <= leading + radius; ++dy) {
            auto const vertical = dy < leading ? leading - dy : dy - leading;
            auto const span     = radius - vertical;
            auto const left     = leading - ranges::min(leading, span);
            auto const row      = (glyph.y + j + dy) * side + glyph.x + i;
            for (unsigned dx = left; dx <= leading + span; ++dx) {
              auto&      dst      = (*data)[row + dx];
              auto const distance = vertical + (dx < leading ? leading - dx : dx - leading);
              if (!distance) dst = 255;
              else if (distance < radius) dst = ranges::max(dst, inner);
              else {
                auto contribution = 2u * alpha / distance;
                if (key.shadow_border && (dx <= leading || dy <= leading)) contribution /= 2;
                dst = static_cast<BYTE>(ranges::min(255u, dst + contribution));
              }
            }
          }
        }
    }
    x         += w + 2 * gutter;
    row_height = ranges::max(row_height, h + 2 * gutter);
    dirty      = true;
    cache.emplace(key, glyph);
    return glyph;
  }

  auto layout(std::wstring const& value, TextStyle const& style) -> result<TextQuads> {
    if (!side) return unavailable;
    auto const scale = style.raster_scale, em = style.font_size_px * scale;
    if (
      !(style.font_size_px > 0
        && style.font_size_px < 0x1p31f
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
      widen(style.family), L"MS Gothic", L"Meiryo", L"Yu Gothic UI", L"Segoe UI", L"Microsoft YaHei"
    };
    auto const weight    = ranges::clamp(style.weight, 1, 999);
    auto const find_face = [&](std::wstring const& name) {
      return font({.name = name, .weight = weight, .italic = style.italic});
    };
    // Installed faces and their Win32/full-name aliases take priority over GDI substitution.
    if (!find_face(names.front())) names.front() = gdi_family(names.front(), style, weight);
    Face* primary{};
    for (auto const& name: names) {
      primary = find_face(name);
      if (primary) break;
    }
    if (!primary) return unavailable;
    Com<IDWriteTextFormat> format;
    if (
      FAILED(IDWriteFactory2_CreateTextFormat(
        factory.get(),
        primary->family.c_str(),
        collection.get(),
        primary->weight,
        primary->style,
        primary->stretch,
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
      if (cp <= 32 || cp == 0x3000) {
        if (style.underline && (cp == 32 || cp == 0x3000)) characters.push_back({primary, 0, pos});
        continue;
      }
      UINT16 glyph{};
      for (auto const& name: names) {
        auto* face = find_face(name);
        if (!face || FAILED(IDWriteFontFace_GetGlyphIndices(face->font.get(), &cp, 1, &glyph)) || !glyph) continue;
        if (face != primary) {
          DWRITE_TEXT_RANGE range{.startPosition = pos, .length = i - pos};
          if (
            FAILED(IDWriteTextLayout_SetFontFamilyName(layout.get(), face->family.c_str(), range))
            || FAILED(IDWriteTextLayout_SetFontWeight(layout.get(), face->weight, range))
            || FAILED(IDWriteTextLayout_SetFontStyle(layout.get(), face->style, range))
            || FAILED(IDWriteTextLayout_SetFontStretch(layout.get(), face->stretch, range))
          )
            return unavailable;
        }
        characters.push_back({face, glyph, pos});
        break;
      }
      if (characters.empty() || characters.back().position != pos) characters.push_back({primary, 0, pos});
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
    TextQuads result{};
    result.width  = metrics.widthIncludingTrailingWhitespace;
    result.height = metrics.height;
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
      if (style.underline && hit.width > 0) {
        DWRITE_FONT_METRICS face_metrics{};
        IDWriteFontFace_GetMetrics(ch.face->font.get(), &face_metrics);
        auto const unit = style.font_size_px / static_cast<float>(face_metrics.designUnitsPerEm);
        // Sample the center of the reserved corner texel, outside every glyph's gutter.
        if (!data->front()) {
          data->front() = 255;
          dirty         = true;
        }
        graphics::SpriteInstance rule;
        rule.x  = px;
        rule.y  = py + lines[line].baseline - static_cast<float>(face_metrics.underlinePosition) * unit;
        rule.w  = hit.width;
        rule.h  = ranges::max(1.f / scale, static_cast<float>(face_metrics.underlineThickness) * unit);
        rule.u0 = rule.u1 = rule.v0 = rule.v1 = .5f / static_cast<float>(side);
        rule.color                            = style.bottom_color.to_argb_u32();
        rule.mode                             = graphics::sprite_mode::glyph;
        body.push_back(rule);
        body_pages.push_back(data);
      }
      if (!ch.glyph && (value[ch.position] == L' ' || value[ch.position] == 0x3000)) continue;
      GlyphKey key{.face = ch.face->id, .glyph = ch.glyph, .size_q16 = size_q16, .radius = 0};
      key.symmetric = ch.face->cff && (scale > 1.f || size_q16 % 16 != 0);
      auto base     = raster(*ch.face, key);
      if (!base) return std::unexpected(base.error());
      if (!base->width) continue;
      body_pages.push_back(data);
      if (!style.shadow_border && (style.shadow_offset_x != 0 || style.shadow_offset_y != 0)) {
        auto shadow = quad(*base, style.shadow_color);
        shadow.x   += style.shadow_offset_x;
        shadow.y   += style.shadow_offset_y;
        result.instances.push_back(shadow);
        result.pages.push_back(data);
      }
      if (radius) {
        key.radius        = radius;
        key.shadow_border = style.shadow_border;
        if (style.shadow_border)
          key.leading = static_cast<unsigned>(std::ceil(ranges::min(scale, static_cast<float>(radius))));
        auto outline = raster(*ch.face, key);
        if (!outline) return std::unexpected(outline.error());
        auto stroke   = quad(*outline, style.outline_color);
        stroke.color |= 0xff000000u;
        (style.shadow_border ? result.instances : strokes).push_back(stroke);
        (style.shadow_border ? result.pages : stroke_pages).push_back(data);
      }
      auto item         = quad(*base, style.top_color);
      item.mode         = graphics::sprite_mode::gradient_glyph;
      item.bottom_color = style.bottom_color.to_argb_u32();
      body.push_back(item);
    }
    result.shadows = result.instances.size();
    result.bodies  = result.shadows + strokes.size();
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
  return impl_->collection.get() && impl_->refresh() && impl_->font({.name = widen(family)});
}

auto GlyphAtlas::reset() -> void { impl_->reset(); }

auto GlyphAtlas::epoch() const -> std::uint64_t { return impl_->epoch; }

auto GlyphAtlas::page() const -> glyph_page { return impl_->data; }

auto GlyphAtlas::pixels() const -> std::span<std::uint8_t const> { return *impl_->data; }

auto GlyphAtlas::dirty() const -> bool { return impl_->dirty; }

auto GlyphAtlas::mark_uploaded() -> void { impl_->dirty = false; }
}  // namespace engine::text
