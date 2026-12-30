module;
#if defined(__GNUC__) && !defined(__clang__)
#  include <algorithm>
#  include <cstddef>
#  include <cstdint>
#  include <map>
#  include <memory>
#  include <optional>
#  include <span>
#  include <string>
#  include <utility>
#  include <vector>
#endif
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#ifndef __EMSCRIPTEN__
#  include <fontconfig/fontconfig.h>
#endif

export module dnc.vendor.font;
#if !defined(__GNUC__) || defined(__clang__)
import std;
#endif

export namespace font {
struct Bitmap {
  int                       width{}, height{}, left{}, top{}, advance{};
  std::vector<std::uint8_t> data;
};

struct Style {
  std::string family;
  int         pixels{}, weight{};
  bool        italic{};
  auto        operator<=>(Style const&) const = default;
};

#ifdef __EMSCRIPTEN__
auto fallback(Style const& style, char32_t code, bool render) -> std::optional<Bitmap>;
#endif

class Collection {
  struct Close {
    auto operator()(FT_Face value) const noexcept -> void { FT_Done_Face(value); }
  };

  using Face = std::unique_ptr<FT_FaceRec_, Close>;

  struct Custom {
    std::vector<std::byte> bytes;
    Face                   face;
  };

  FT_Library            library_{};
  std::vector<Custom>   installed_;
  std::map<Style, Face> faces_;

  auto open(Style const& style, char32_t code) -> Face {
    if (!library_) return {};
#ifndef __EMSCRIPTEN__
    auto pattern = std::unique_ptr<FcPattern, decltype(&FcPatternDestroy)>{FcPatternCreate(), FcPatternDestroy};
    if (!pattern) return {};
    FcPatternAddString(pattern.get(), FC_FAMILY, reinterpret_cast<FcChar8 const*>(style.family.c_str()));
    FcPatternAddInteger(pattern.get(), FC_WEIGHT, style.weight >= 600 ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddInteger(pattern.get(), FC_SLANT, style.italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
    if (code) {
      auto charset = std::unique_ptr<FcCharSet, decltype(&FcCharSetDestroy)>{FcCharSetCreate(), FcCharSetDestroy};
      if (!charset) return {};
      FcCharSetAddChar(charset.get(), code);
      FcPatternAddCharSet(pattern.get(), FC_CHARSET, charset.get());
    }
    FcConfigSubstitute(nullptr, pattern.get(), FcMatchPattern);
    FcDefaultSubstitute(pattern.get());
    FcResult result{};
    auto     match = std::unique_ptr<FcPattern, decltype(&FcPatternDestroy)>{
      FcFontMatch(nullptr, pattern.get(), &result), FcPatternDestroy
    };
    FcChar8* path{};
    if (!match || FcPatternGetString(match.get(), FC_FILE, 0, &path) != FcResultMatch) return {};
    int index{};
    FcPatternGetInteger(match.get(), FC_INDEX, 0, &index);
    FT_Face face{};
    if (!FT_New_Face(library_, reinterpret_cast<char const*>(path), index, &face)) return Face{face};
#else
    static_cast<void>(code);
    if (!style.family.contains('/') && !style.family.contains('\\') && !style.family.contains("..")) {
      for (auto const* suffix: {".ttf", ".otf"}) {
        auto const name = style.family + suffix;
        FT_Face    face{};
        if (!FT_New_Face(library_, name.c_str(), 0, &face)) return Face{face};
      }
    }
#endif
    return {};
  }

  auto select(Style const& style, char32_t code) -> FT_Face {
    for (auto const& font: installed_) {
      auto* f = font.face.get();
      if (f->family_name && style.family == f->family_name && (!code || FT_Get_Char_Index(f, code))) return f;
    }
    auto [it, fresh] = faces_.try_emplace(style);
    if (fresh) it->second = open(style, 0);
    auto* f = it->second.get();
    if (f && (!code || FT_Get_Char_Index(f, code))) return f;
    for (auto const& font: installed_)
      if (FT_Get_Char_Index(font.face.get(), code)) return font.face.get();
#ifdef __EMSCRIPTEN__
    return nullptr;
#else
    if (auto next = open(style, code); next && FT_Get_Char_Index(next.get(), code)) {
      auto key   = style;
      key.family = next->family_name ? next->family_name : style.family;
      return faces_.try_emplace(key, std::move(next)).first->second.get();
    }
    return f;
#endif
  }

 public:
  Collection() {
    if (FT_Init_FreeType(&library_)) library_ = nullptr;
  }

  Collection(Collection const&)                    = delete;
  auto operator=(Collection const&) -> Collection& = delete;

  ~Collection() {
    faces_.clear();
    installed_.clear();
    if (library_) FT_Done_FreeType(library_);
  }

  auto install(std::span<std::byte const> bytes) -> bool {
    if (!library_ || bytes.empty() || !std::in_range<FT_Long>(bytes.size())) return false;
    Custom font{
      {bytes.begin(), bytes.end()},
      {}
    };
    FT_Face face{};
    if (
      FT_New_Memory_Face(
        library_, reinterpret_cast<FT_Byte const*>(font.bytes.data()), static_cast<FT_Long>(bytes.size()), 0, &face
      )
    )
      return false;
    font.face.reset(face);
    installed_.push_back(std::move(font));
    return true;
  }

  auto family(Style const& style) -> std::string {
    auto* f = select(style, 0);
    return f && f->family_name ? f->family_name : "";
  }

  auto glyph(Style const& style, char32_t code, bool render) -> std::optional<Bitmap> {
    auto* f = select(style, code);
#ifdef __EMSCRIPTEN__
    if (!f) return fallback(style, code, render);
#endif
    if (!f || FT_Set_Pixel_Sizes(f, 0, static_cast<unsigned>(style.pixels)) || FT_Load_Char(f, code, FT_LOAD_DEFAULT))
      return {};
    auto* slot = f->glyph;
    if (style.weight >= 600 && !(f->style_flags & FT_STYLE_FLAG_BOLD)) FT_GlyphSlot_Embolden(slot);
    if (style.italic && !(f->style_flags & FT_STYLE_FLAG_ITALIC)) FT_GlyphSlot_Oblique(slot);
    Bitmap result{.advance = static_cast<int>((slot->advance.x + 32) / 64), .data = {}};
    if (!render) return result;
    if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL)) return {};
    auto const& map = slot->bitmap;
    if (map.width > 16384 || map.rows > 16384) return {};
    result.width  = static_cast<int>(map.width);
    result.height = static_cast<int>(map.rows);
    result.left   = slot->bitmap_left;
    result.top    = static_cast<int>(f->size->metrics.ascender / 64) - slot->bitmap_top;
    result.data.resize(static_cast<std::size_t>(map.width) * map.rows);
    for (unsigned y{}; y < map.rows; ++y) {
      auto const* row = map.buffer + static_cast<std::ptrdiff_t>(y) * map.pitch;
      auto*       out = result.data.data() + static_cast<std::size_t>(map.width) * y;
      if (map.pixel_mode == FT_PIXEL_MODE_GRAY) std::ranges::copy(std::span{row, map.width}, out);
      else if (map.pixel_mode == FT_PIXEL_MODE_MONO) {
        for (unsigned x{}; x < map.width; ++x) out[x] = (row[x / 8] & (128u >> (x % 8))) ? 255 : 0;
      } else return {};
    }
    return result;
  }
};
}  // namespace font
