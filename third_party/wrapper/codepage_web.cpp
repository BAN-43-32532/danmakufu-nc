module;
#include <emscripten.h>
module dnc.vendor.codepage;
import std;

// The browser supplies the WHATWG Windows-31J and GBK tables. Build the inverse
// once per page and module, preferring single bytes and the first valid pair.
EM_JS(int, convert_page, (char const* src, int size, unsigned page, int decode, int replace, char* dst), {
  try {
    const codec = new TextDecoder(page === 932 ? "shift_jis" : "gbk", {fatal:!decode || !replace});
    const input = HEAPU8.subarray(src, src + size);
    if (decode) {
      const bytes = new TextEncoder().encode(codec.decode(input));
      HEAPU8.set(bytes, dst);
      return bytes.length;
    }
    const key = "dncEncoding" + page;
    if (!Module[key]) {
      const table = new Map();
      const pair = new Uint8Array(2);
      for (let word = 0; word <= 65535; ++word) {
        const first = word >> 8;
        if (first && (first < 129 || first > 254)) continue;
        pair[0] = first;
        pair[1] = word;
        try {
          const text = codec.decode(first ? pair : pair.subarray(1));
          if (text.length === 1 && !table.has(text)) table.set(text, word);
        } catch {}
      }
      Module[key] = table;
    }
    let used = 0;
    for (const point of new TextDecoder("utf-8", {fatal:true, ignoreBOM:true}).decode(input)) {
      const word = Module[key].get(point);
      if (word === undefined) {
        if (!replace) return -1;
        HEAPU8[dst + used++] = 63;
        continue;
      }
      if (word > 255) HEAPU8[dst + used++] = word >> 8;
      HEAPU8[dst + used++] = word;
    }
    return used;
  } catch { return -1; }
});

namespace engine::codepage {
auto convert(std::string_view bytes, unsigned page, bool decode, bool replace) -> std::optional<std::string> {
  if ((page != 932 && page != 936) || bytes.size() > std::numeric_limits<int>::max() / 4u) return {};
  std::string result(bytes.size()*4, '\0');
  auto const size = convert_page(bytes.data(), static_cast<int>(bytes.size()), page, decode, replace, result.data());
  if (size < 0) return {};
  result.resize(static_cast<std::size_t>(size));
  return result;
}
}  // namespace engine::codepage
