module;
#if defined(__GNUC__) && !defined(__clang__)
#  include <algorithm>
#  include <cmath>
#  include <cstddef>
#  include <cstdint>
#  include <map>
#  include <memory>
#  include <optional>
#  include <span>
#  include <string>
#  include <string_view>
#  include <utility>
#  include <vector>
#endif
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#include FT_TRUETYPE_TABLES_H
#ifndef __EMSCRIPTEN__
#  include <fontconfig/fontconfig.h>
#endif

export module dnc.vendor.font;
#if !defined(__GNUC__) || defined(__clang__)
import std;
#endif
namespace ranges = std::ranges;

export namespace font {
[[nodiscard]] inline auto canonical(std::string_view name) noexcept -> std::string_view {
  if (name == "ＭＳ ゴシック") return "MS Gothic";
  if (name == "ＭＳ Ｐゴシック") return "MS PGothic";
  if (name == "メイリオ") return "Meiryo";
  if (name == "ＭＳ 明朝") return "MS Mincho";
  if (name == "ＭＳ Ｐ明朝") return "MS PMincho";
  if (name == "游ゴシック") return "Yu Gothic";
  if (name == "游明朝") return "Yu Mincho";
  return name;
}

[[nodiscard]] inline auto generic(std::string_view name) noexcept -> char const* {
  if (name == "Consolas" || name == "Courier New") return "monospace";
  if (name == "MS Mincho" || name == "MS PMincho" || name.contains("Mincho"))
    return "\"Yu Mincho\", \"Hiragino Mincho ProN\", \"Noto Serif CJK JP\", \"SimSun\", serif";
  if (name == "MS Gothic" || name == "MS PGothic" || name == "Meiryo" || name == "Yu Gothic" || name.contains("Gothic"))
    return "\"Yu Gothic\", \"Meiryo\", \"Hiragino Kaku Gothic ProN\", \"Noto Sans CJK JP\", \"Microsoft YaHei\", "
           "sans-serif";
  if (name == "Times New Roman") return "serif";
  return "sans-serif";
}

struct Metrics {
  int em_pixels{}, cell_height{}, ascent{}, descent{};
};

struct Ratios {
  double ascent{.8}, descent{.2};
};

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
auto canvas_ratios(Style const& style) -> Ratios;
auto fallback(Style const& style, char32_t code, bool render) -> std::optional<Bitmap>;
#endif

class Collection {
  struct Close {
    auto operator()(FT_Face value) const noexcept -> void { FT_Done_Face(value); }
  };

  using Face = std::unique_ptr<FT_FaceRec_, Close>;

  struct Custom {
    std::vector<std::byte> bytes;
    std::vector<Face>      faces;
  };

  FT_Library          library_{};
  std::vector<Custom> installed_;

  struct FaceOrder {
    auto operator()(Style const& a, Style const& b) const noexcept -> bool {
      if (a.family != b.family) return a.family < b.family;
      if (a.weight != b.weight) return a.weight < b.weight;
      return a.italic < b.italic;
    }
  };

  std::map<Style, Face, FaceOrder>   faces_;
  std::map<Style, Ratios, FaceOrder> ratios_;
  static constexpr std::size_t       face_limit = 256;

  auto open(Style const& style, char32_t code) -> Face {
    if (!library_) return {};
#ifndef __EMSCRIPTEN__
    auto pattern = std::unique_ptr<FcPattern, decltype(&FcPatternDestroy)>{FcPatternCreate(), FcPatternDestroy};
    if (!pattern) return {};
    FcPatternAddString(pattern.get(), FC_FAMILY, reinterpret_cast<FcChar8 const*>(style.family.c_str()));
    FcPatternAddString(pattern.get(), FC_FAMILY, reinterpret_cast<FcChar8 const*>(generic(style.family)));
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
    // FreeType exposes italic and bold style bits even without OS/2.
    // Prefer a slant match over any CSS weight difference (1..1000).
    constexpr auto slant_penalty = 1000;
    auto const     lower         = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    auto           best          = std::numeric_limits<int>::max();
    FT_Face        selected{};
    for (auto const& font: installed_)
      for (auto const& face: font.faces) {
        auto* f = face.get();
        if (
          !f->family_name
          || !ranges::equal(style.family, std::string_view{f->family_name}, {}, lower, lower)
          || (code && !FT_Get_Char_Index(f, code))
        )
          continue;
        auto const* os     = static_cast<TT_OS2 const*>(FT_Get_Sfnt_Table(f, FT_SFNT_OS2));
        auto const  weight = os && os->usWeightClass ? static_cast<int>(os->usWeightClass)
                                                     : ((f->style_flags & FT_STYLE_FLAG_BOLD) ? 700 : 400);
        auto const  cost =
          std::abs(ranges::clamp(style.weight, 1, 1000) - weight)
          + (style.italic != static_cast<bool>(f->style_flags & FT_STYLE_FLAG_ITALIC) ? slant_penalty : 0);
        if (cost < best) {
          best     = cost;
          selected = f;
        }
      }
    if (selected) return selected;
    if (faces_.size() >= face_limit && !faces_.contains(style)) faces_.clear();
    auto [it, fresh] = faces_.try_emplace(style);
    if (fresh) it->second = open(style, 0);
    auto* f = it->second.get();
    if (f && (!code || FT_Get_Char_Index(f, code))) return f;
    for (auto const& font: installed_)
      for (auto const& face: font.faces)
        if (FT_Get_Char_Index(face.get(), code)) return face.get();
#ifdef __EMSCRIPTEN__
    return nullptr;
#else
    if (auto next = open(style, code); next && FT_Get_Char_Index(next.get(), code)) {
      auto key   = style;
      key.family = next->family_name ? next->family_name : style.family;
      if (faces_.size() >= face_limit) faces_.clear();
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

  auto install(std::span<std::byte const> bytes) -> void* {
    if (!library_ || bytes.empty() || !std::in_range<FT_Long>(bytes.size())) return nullptr;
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
      return nullptr;
    font.faces.emplace_back(face);
    // TTC face indices share one byte buffer and one removal handle.
    for (FT_Long i = 1; i < face->num_faces; ++i) {
      FT_Face child{};
      if (
        FT_New_Memory_Face(
          library_, reinterpret_cast<FT_Byte const*>(font.bytes.data()), static_cast<FT_Long>(bytes.size()), i, &child
        )
      )
        return nullptr;
      font.faces.emplace_back(child);
    }
    installed_.push_back(std::move(font));
    ratios_.clear();
    return face;
  }

  auto remove(void* handle) noexcept -> void {
    std::erase_if(installed_, [handle](Custom const& f) { return f.faces.front().get() == handle; });
    ratios_.clear();
  }

  [[nodiscard]] auto metrics(Style const& style, int requested_height) -> Metrics {
    if (ratios_.size() >= face_limit && !ratios_.contains(style)) ratios_.clear();
    auto [it, fresh] = ratios_.try_emplace(style);
    auto& r          = it->second;
    if (fresh) {
      auto* face = select(style, 0);
      if (face && face->units_per_EM) {
        auto const* os    = static_cast<TT_OS2 const*>(FT_Get_Sfnt_Table(face, FT_SFNT_OS2));
        auto const  win   = os && os->version != 0xffff && (os->usWinAscent || os->usWinDescent);
        auto const  up    = win ? os->usWinAscent : face->ascender;
        auto const  down  = win ? os->usWinDescent : -face->descender;
        auto const  units = static_cast<double>(face->units_per_EM);
        if (up > 0 && down >= 0) r = {up / units, down / units};
      }
#ifdef __EMSCRIPTEN__
      else if (!face)
        r = canvas_ratios(style);
#endif
    }
    auto const cell   = r.ascent + r.descent;
    auto const pixels = [](double value) { return static_cast<int>(std::lround(ranges::clamp(value, 1., 65535.))); };
    auto const em =
      requested_height > 0 ? pixels(requested_height / cell) : pixels(-static_cast<double>(requested_height));
    auto const height = requested_height > 0 ? requested_height : pixels(em * cell);
    auto const ascent = static_cast<int>(std::lround(height * (r.ascent / cell)));
    return {em, height, ascent, height - ascent};
  }

  auto family(Style const& style) -> std::string {
    auto* f = select(style, 0);
    return f && f->family_name ? f->family_name : "";
  }

  auto glyph(Style const& style, char32_t code, bool render) -> std::optional<Bitmap> {
    auto const baseline = render ? metrics(style, -style.pixels).ascent : 0;
    auto*      f        = select(style, code);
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
    result.top    = baseline - slot->bitmap_top;
    result.data.resize(static_cast<std::size_t>(map.width) * map.rows);
    for (unsigned y{}; y < map.rows; ++y) {
      auto const* row = map.buffer + static_cast<std::ptrdiff_t>(y) * map.pitch;
      auto*       out = result.data.data() + static_cast<std::size_t>(map.width) * y;
      if (map.pixel_mode == FT_PIXEL_MODE_GRAY) ranges::copy(std::span{row, map.width}, out);
      else if (map.pixel_mode == FT_PIXEL_MODE_MONO) {
        for (unsigned x{}; x < map.width; ++x) out[x] = (row[x / 8] & (128u >> (x % 8))) ? 255 : 0;
      } else return {};
    }
    return result;
  }
};
}  // namespace font
