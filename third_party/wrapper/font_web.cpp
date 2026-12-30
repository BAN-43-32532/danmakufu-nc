module;
#include <emscripten.h>
module dnc.vendor.font;
import std;

EM_JS(int, dnc_canvas_glyph, (char const* family, int size, int weight, int italic, unsigned code, int* metrics, unsigned char* dest), {
  if (typeof document === "undefined" || code > 1114111) return 0;
  const canvas = Module.dncGlyphCanvas || (Module.dncGlyphCanvas = document.createElement("canvas"));
  const ctx = canvas.getContext("2d", {willReadFrequently: true});
  if (!ctx) return 0;
  const font = (italic ? "italic " : "") + Math.max(1, Math.min(1000, weight || 400)) +
    " " + size + "px " + JSON.stringify(UTF8ToString(family)) + ", sans-serif";
  const ch = String.fromCodePoint(code);
  ctx.font = font;
  const m = metrics >> 2;
  if (!dest) {
    const info = ctx.measureText(ch);
    const left = Math.ceil(info.actualBoundingBoxLeft);
    const above = Math.ceil(info.actualBoundingBoxAscent);
    HEAP32[m] = left + Math.ceil(info.actualBoundingBoxRight);
    HEAP32[m+1] = above + Math.ceil(info.actualBoundingBoxDescent);
    HEAP32[m+2] = -left;
    HEAP32[m+3] = size - above;
    HEAP32[m+4] = Math.round(info.width);
    return 1;
  }
  const w = HEAP32[m], h = HEAP32[m+1];
  canvas.width = w;
  canvas.height = h;
  ctx.font = font;
  ctx.fillText(ch,-HEAP32[m+2],size-HEAP32[m+3]);
  const pixel = ctx.getImageData(0,0,w,h).data;
  for (let i=0;i<w*h;++i) HEAPU8[dest+i]=pixel[4*i+3];
  return 1;
});

namespace font {
auto fallback(Style const& style,char32_t code,bool render)->std::optional<Bitmap>{
 std::array<int,5> fields{};
 auto raster=[&](unsigned char* dst){
  return dnc_canvas_glyph(style.family.c_str(),style.pixels,style.weight,style.italic,code,fields.data(),dst);
 };
 if(!raster(nullptr))return {};
 auto const [width,height,left,top,advance]=fields;
 if(width<0||height<0||width>4096||height>4096)return {};
 Bitmap bitmap{width,height,left,top,advance,{}};
 if(render&&width&&height){
   bitmap.data.resize(static_cast<std::size_t>(width)*static_cast<unsigned>(height));
   if(!raster(bitmap.data.data()))return {};
 }
 return bitmap;
}
} // namespace font
