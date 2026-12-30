module;
#include <emscripten.h>
module dnc.vendor.font;
import std;

// clang-format off
EM_JS(int, dnc_canvas_glyph, (char const* family, char const* generic, int size, int weight, int italic,
                             int code, int* metrics, unsigned char* dest), {
  if (typeof document === "undefined" || code > 1114111) return 0;
  const canvas = Module.dncGlyphCanvas || (Module.dncGlyphCanvas = document.createElement("canvas"));
  const ctx = canvas.getContext("2d", {willReadFrequently: true});
  if (!ctx) return 0;
  const font = (italic ? "italic " : "") + Math.max(1, Math.min(1000, weight || 400)) +
    " " + size + "px " + JSON.stringify(UTF8ToString(family)) + ", " + UTF8ToString(generic);
  const cache = Module.dncMetrics || (Module.dncMetrics = new Map());
  const key = font + "/" + code;
  const ch = code < 0 ? "Mあg" : String.fromCodePoint(code);
  const setup = () => {
    ctx.font = font;
    ctx.textBaseline = "alphabetic";
    ctx.textAlign = "left";
  };
  let entry = cache.get(key);
  if (!entry) {
    setup();
    const info = ctx.measureText(ch);
    let up = info.fontBoundingBoxAscent, down = info.fontBoundingBoxDescent;
    if (!(up > 0 && down >= 0)) {
      const ref = code < 0 ? info : ctx.measureText("Mあg");
      up = ref.actualBoundingBoxAscent || size * 0.8;
      down = Math.max(0,ref.actualBoundingBoxDescent ?? size * 0.2);
    }
    const left = Math.floor(-info.actualBoundingBoxLeft) - 1;
    const right = Math.ceil(info.actualBoundingBoxRight) + 1;
    const above = Math.ceil(info.actualBoundingBoxAscent) + 1;
    const below = Math.ceil(info.actualBoundingBoxDescent) + 1;
    const blank = right-left <= 2 || above+below <= 2;
    entry = {above, fields:code < 0 ? [Math.round(up),Math.round(down)] :
      [blank ? 0 : right-left,blank ? 0 : above+below,left,Math.round(up)-above,Math.round(info.width)]};
    if (cache.size >= 4096) cache.clear();
    cache.set(key,entry);
  }
  HEAP32.set(entry.fields,metrics >> 2);
  if (!dest) return 1;
  const [w,h,left] = entry.fields;
  if (canvas.width < w) canvas.width = w;
  if (canvas.height < h) canvas.height = h;
  setup();
  ctx.clearRect(0,0,w,h);
  ctx.fillText(ch,-left,entry.above);
  const pixel = ctx.getImageData(0,0,w,h).data;
  for (let i=0;i<w*h;++i) HEAPU8[dest+i]=pixel[4*i+3];
  return 1;
});
// clang-format on

namespace font {
auto canvas_ratios(Style const& style) -> Ratios {
  std::array<int, 2> fields{};
  constexpr auto     reference = 100;
  if (
    !dnc_canvas_glyph(
      style.family.c_str(), generic(style.family), reference, style.weight, style.italic, -1, fields.data(), nullptr
    )
    || fields[0] <= 0
    || fields[1] < 0
  )
    return {};
  return {static_cast<double>(fields[0]) / reference, static_cast<double>(fields[1]) / reference};
}

auto fallback(Style const& style, char32_t code, bool render) -> std::optional<Bitmap> {
  std::array<int, 5> fields{};
  auto               raster = [&](unsigned char* dst) {
    return dnc_canvas_glyph(
      style.family.c_str(),
      generic(style.family),
      style.pixels,
      style.weight,
      style.italic,
      static_cast<int>(code),
      fields.data(),
      dst
    );
  };
  if (!raster(nullptr)) return {};
  auto const [width, height, left, top, advance] = fields;
  if (width < 0 || height < 0 || width > 4096 || height > 4096) return {};
  Bitmap bitmap{width, height, left, top, advance, {}};
  if (render && width && height) {
    bitmap.data.resize(static_cast<std::size_t>(width) * static_cast<unsigned>(height));
    if (!raster(bitmap.data.data())) return {};
  }
  return bitmap;
}
}  // namespace font
