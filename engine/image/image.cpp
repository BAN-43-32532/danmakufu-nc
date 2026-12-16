module;
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <libdeflate.h>
#include <shlwapi.h>
#include <span>
#include <string_view>
#include <vector>
#include <wincodec.h>
#include <windows.h>

#include "../graphics/com.hpp"
module dnh.engine.image;
import dnh.engine.core.types;

namespace engine::image {
namespace {
using byte                       = std::uint8_t;
using bytes_view                 = std::span<byte const>;
using pixel                      = std::array<byte, 4>;
constexpr auto        invalid    = std::unexpected(error::invalid_stream);
constexpr std::size_t max_pixels = 16384ull * 16384;

auto le16(byte const* p) -> unsigned { return p[0] | (unsigned{p[1]} << 8u); }

auto le32(byte const* p) -> unsigned { return le16(p) | (le16(p + 2) << 16u); }

auto be16(byte const* p) -> unsigned { return (unsigned{p[0]} << 8u) | p[1]; }

auto be32(byte const* p) -> unsigned { return (be16(p) << 16u) | be16(p + 2); }

// Restrict WIC to the system JPEG decoder. Other Woo formats stay on their native paths.
[[nodiscard]] auto jpeg(bytes_view data, Image* output) -> result<ImageInfo> {
  using graphics::detail::Com;
  if (data.size() > UINT_MAX) return invalid;

  struct Apartment {
    HRESULT status{CoInitializeEx(nullptr, COINIT_MULTITHREADED)};

    ~Apartment() {
      if (SUCCEEDED(status)) CoUninitialize();
    }
  } apartment;

  if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE) return invalid;
  Com<IStream> stream;
  *stream.put() = SHCreateMemStream(data.data(), static_cast<UINT>(data.size()));
  Com<IWICBitmapDecoder>     decoder;
  Com<IWICBitmapFrameDecode> frame;
  ImageInfo                  info{image_format::jpeg, 0, 0, 3};
  if (
    !stream
    || FAILED(
      CoCreateInstance(CLSID_WICJpegDecoder, nullptr, CLSCTX_INPROC_SERVER, IID_IWICBitmapDecoder, decoder.address())
    )
    || FAILED(IWICBitmapDecoder_Initialize(decoder.get(), stream.get(), WICDecodeMetadataCacheOnDemand))
    || FAILED(IWICBitmapDecoder_GetFrame(decoder.get(), 0, frame.put()))
    || FAILED(IWICBitmapFrameDecode_GetSize(frame.get(), &info.width, &info.height))
    || !info.width
    || !info.height
    || std::size_t{info.width} * info.height > max_pixels
  )
    return invalid;
  if (output) {
    Com<IWICBitmapSource> rgba;
    if (
      FAILED(WICConvertBitmapSource(
        GUID_WICPixelFormat32bppRGBA, reinterpret_cast<IWICBitmapSource*>(frame.get()), rgba.put()
      ))
    )
      return invalid;
    output->width   = info.width;
    output->height  = info.height;
    auto const size = info.width * info.height * 4;
    output->rgba.resize(size);
    if (FAILED(IWICBitmapSource_CopyPixels(rgba.get(), nullptr, info.width * 4, size, output->rgba.data())))
      return invalid;
  }
  return info;
}

auto header(bytes_view data) -> result<ImageInfo> {
  auto const*    p = data.data();
  constexpr byte signature[]{137, 80, 78, 71, 13, 10, 26, 10};
  if (std::ranges::starts_with(data, signature)) {
    if (data.size() < 33 || be32(p + 8) != 13 || be32(p + 12) != 0x49484452 || p[26] || p[27] || p[28] > 1)
      return invalid;
    constexpr byte channels[]{1, 0, 3, 1, 2, 0, 4};
    auto const     type = p[25], depth = p[24];
    if (
      type >= std::size(channels)
      || !channels[type]
      || !(
        depth == 8
        || (depth == 16 && type != 3)
        || ((type == 0 || type == 3) && (depth == 1 || depth == 2 || depth == 4))
      )
    )
      return invalid;
    return ImageInfo{image_format::png, be32(p + 16), be32(p + 20), channels[type]};
  }
  if (data.size() >= 3 && p[0] == 255 && p[1] == 216 && p[2] == 255) return jpeg(data, nullptr);
  if (data.size() >= 2 && p[0] == 'B' && p[1] == 'M') {
    if (data.size() < 54 || le32(p + 14) < 40 || le32(p + 14) > data.size() - 14 || le16(p + 26) != 1) return invalid;
    auto const depth = le16(p + 28), kind = le32(p + 30), h = le32(p + 22);
    if ((depth != 24 && depth != 32 && !(depth == 8 && kind == 0)) || (kind != 0 && kind != 3))
      return std::unexpected(error::unsupported_format);
    return ImageInfo{image_format::bmp, le32(p + 18), h >> 31u ? 0u - h : h, static_cast<byte>(depth / 8)};
  }
  if (data.size() >= 18 && !p[1] && (p[2] == 2 || p[2] == 10) && (p[16] == 24 || p[16] == 32) && !(p[17] & 192u))
    return ImageInfo{image_format::tga, le16(p + 12), le16(p + 14), static_cast<byte>(p[16] / 8)};
  return std::unexpected(error::unsupported_format);
}

auto put(Image& image, unsigned x, unsigned y, pixel const& color) -> void {
  std::ranges::copy(color, image.rgba.data() + 4uz * (y * image.width + x));
}

struct Pass {
  unsigned x, y, dx, dy;
};

constexpr Pass passes[]{
  {0, 0, 8, 8},
  {4, 0, 8, 8},
  {0, 4, 4, 8},
  {2, 0, 4, 4},
  {0, 2, 2, 4},
  {1, 0, 2, 2},
  {0, 1, 1, 2},
  {0, 0, 1, 1}
};

auto unfilter(byte filter, std::span<byte> row, bytes_view previous, unsigned stride) -> bool {
  auto const first = std::min<std::size_t>(stride, row.size());
  if (filter > 4) return false;
  if (!filter) return true;
  if (previous.empty() && filter == 4) filter = 1;
  if (filter == 1) {
    for (auto i = first; i < row.size(); ++i) row[i] += row[i - stride];
  } else if (filter == 2) {
    if (!previous.empty())
      for (std::size_t i = 0; i < row.size(); ++i) row[i] += previous[i];
  } else if (filter == 3) {
    if (previous.empty()) {
      for (auto i = first; i < row.size(); ++i) row[i] += static_cast<byte>(row[i - stride] / 2);
    } else {
      for (std::size_t i = 0; i < first; ++i) row[i] += static_cast<byte>(previous[i] / 2);
      for (auto i = first; i < row.size(); ++i) row[i] += static_cast<byte>((row[i - stride] + previous[i]) / 2);
    }
  } else {
    for (std::size_t i = 0; i < first; ++i) row[i] += previous[i];
    for (auto i = first; i < row.size(); ++i) {
      int const  a = row[i - stride], b = previous[i], c = previous[i - stride];
      auto const pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
      row[i] = static_cast<byte>(row[i] + (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
    }
  }
  return true;
}

struct Png {
  unsigned          depth, type, channels;
  bytes_view        palette{}, alpha{};
  bytes_view        compressed{};
  std::vector<byte> joined{};

  auto chunks(bytes_view data) -> bool {
    bool started = false, ended = false;
    for (std::size_t pos = 8; data.size() - pos >= 12;) {
      auto const* p = data.data() + pos;
      auto const  n = be32(p);
      if (n > 0x7fffffff || n > data.size() - pos - 12) return false;
      auto const tag = std::string_view(reinterpret_cast<char const*>(p + 4), 4);
      // Ignore damaged metadata only. Transparency and critical chunks still require a valid CRC.
      if ((!(p[4] & 32u) || tag == "tRNS") && libdeflate_crc32(0, p + 4, n + 4ull) != be32(p + 8 + n)) return false;
      auto const payload = data.subspan(pos + 8, n);
      pos               += 12ull + n;
      if (started && tag != "IDAT") ended = true;
      if (tag == "IHDR") {
        if (pos != 33) return false;
      } else if (tag == "PLTE") {
        if (
          !palette.empty()
          || !alpha.empty()
          || started
          || type == 0
          || type == 4
          || n == 0
          || n % 3
          || n > 768
          || (type == 3 && n / 3 > (1u << depth))
        )
          return false;
        palette = payload;
      } else if (tag == "tRNS") {
        if (
          started
          || !alpha.empty()
          || !n
          || !((type == 3 && n <= palette.size() / 3) || (type == 0 && n == 2) || (type == 2 && n == 6))
        )
          return false;
        alpha = payload;
      } else if (tag == "IDAT") {
        if (ended || (type == 3 && palette.empty()) || compressed.size() + n > 0x7fffffff) return false;
        started = true;
        if (compressed.empty()) compressed = payload;
        else if (!payload.empty()) {
          if (joined.empty()) {
            joined.reserve(data.size() - pos + compressed.size() + payload.size());
            joined.insert(joined.end(), compressed.begin(), compressed.end());
          }
          joined.insert(joined.end(), payload.begin(), payload.end());
          compressed = joined;
        }
      } else if (tag == "IEND") return n == 0 && started;
      else if (!(p[4] & 32u)) return false;
    }
    return false;
  }

  auto unpack(bytes_view row, unsigned offset, pixel& color) const -> bool {
    auto sample = [&](unsigned index) -> unsigned {
      auto const bit = (std::size_t{offset} * channels + index) * depth;
      if (depth == 16) return be16(row.data() + bit / 8);
      return (unsigned{row[bit / 8]} >> (8 - depth - bit % 8)) & ((1u << depth) - 1);
    };
    auto reduce = [&](unsigned value) {
      return static_cast<byte>(depth == 16 ? value >> 8u : value * 255 / ((1u << depth) - 1));
    };
    auto const first = sample(0);
    if (type == 3) {
      if (first >= palette.size() / 3) return false;
      std::copy_n(palette.data() + 3uz * first, 3, color.data());
      color[3] = first < alpha.size() ? alpha[first] : byte{255};
    } else {
      auto const gray = reduce(first);
      color           = {gray, gray, gray, 255};
      if (type == 2 || type == 6) {
        color[1] = reduce(sample(1));
        color[2] = reduce(sample(2));
      }
      if (type == 4 || type == 6) color[3] = reduce(sample(channels - 1));
      if (
        !alpha.empty()
        && first == be16(alpha.data())
        && (type == 0 || (sample(1) == be16(alpha.data() + 2) && sample(2) == be16(alpha.data() + 4)))
      )
        color[3] = 0;
    }
    return true;
  }

  auto decode(bytes_view data, Image& image) -> bool {
    if (!chunks(data)) return false;
    auto const layout = data[28] ? std::span(passes).first(7) : std::span(passes).last(1);
    auto const bits   = channels * depth;
    auto const pitch  = [&](Pass pass) {
      return (((std::size_t{image.width} + pass.dx - 1 - pass.x) / pass.dx) * bits + 7) / 8;
    };
    std::size_t total{};
    for (auto pass: layout)
      if (pass.x < image.width && pass.y < image.height)
        total += (pitch(pass) + 1ull) * ((image.height + pass.dy - 1 - pass.y) / pass.dy);
    // Even the longest DEFLATE matches cannot expand a byte by more than 1032 times.
    if (total > compressed.size() * 1032ull) return false;
    std::vector<byte> storage(total);
    auto*             decoder = libdeflate_alloc_decompressor();
    if (!decoder) return false;
    auto const rc =
      libdeflate_zlib_decompress(decoder, compressed.data(), compressed.size(), storage.data(), total, nullptr);
    libdeflate_free_decompressor(decoder);
    if (rc != LIBDEFLATE_SUCCESS) return false;
    image.rgba.resize(4ull * image.width * image.height);
    std::span<byte> raw(storage);
    for (auto pass: layout) {
      if (pass.x >= image.width) continue;
      bytes_view previous;
      for (auto y = pass.y; y < image.height; y += pass.dy) {
        auto const row = raw.subspan(1, pitch(pass));
        if (!unfilter(raw.front(), row, previous, (bits + 7) / 8)) return false;
        if (depth == 8 && pass.dx == 1 && type == 6) {
          std::ranges::copy(row, image.rgba.data() + 4uz * y * image.width);
        } else if (depth == 8 && pass.dx == 1 && type == 2 && alpha.empty()) {
          auto* dst = image.rgba.data() + 4uz * y * image.width;
          for (std::size_t i = 0; i < row.size(); i += 3) {
            *dst++ = row[i];
            *dst++ = row[i + 1];
            *dst++ = row[i + 2];
            *dst++ = 255;
          }
        } else
          for (auto x = pass.x; x < image.width; x += pass.dx) {
            pixel color{};
            if (!unpack(row, (x - pass.x) / pass.dx, color)) return false;
            put(image, x, y, color);
          }
        previous = row;
        raw      = raw.subspan(1 + row.size());
      }
    }
    return raw.empty();
  }
};

auto bmp(bytes_view data, Image& image, unsigned stride) -> bool {
  auto const* p      = data.data();
  auto const  offset = le32(p + 10), dib = le32(p + 14), pitch = (image.width * stride + 3) & ~3u;
  auto const  end = offset + std::size_t{pitch} * image.height;
  if (offset < 14ull + dib || end > data.size() || (le32(p + 2) && (end > le32(p + 2) || le32(p + 2) > data.size())))
    return false;
  if (stride == 1) {
    auto const count = le32(p + 46) ? le32(p + 46) : 256u;
    if (count > 256 || 14ull + dib + 4ull * count > offset) return false;
    auto const* palette = p + 14 + dib;
    image.rgba.resize(4ull * image.width * image.height);
    for (unsigned y = 0; y < image.height; ++y) {
      auto const* row = p + offset + std::size_t{pitch} * y;
      for (unsigned x = 0; x < image.width; ++x) {
        if (row[x] >= count) return false;
        auto const* entry = palette + 4uz * row[x];
        put(image, x, le32(p + 22) >> 31u ? y : image.height - y - 1, {entry[2], entry[1], entry[0], 255});
      }
    }
    return true;
  }
  std::array<unsigned, 4> masks{0xff0000, 0xff00, 0xff, stride == 4 ? 0xff000000u : 0u};
  if (le32(p + 30) == 3) {
    if (offset < 66 || (dib != 40 && dib < 52)) return false;
    masks         = {le32(p + 54), le32(p + 58), le32(p + 62), dib >= 56 ? le32(p + 66) : 0u};
    unsigned used = stride == 4 ? 0u : 0xff000000;
    for (unsigned i = 0; i < 4; ++i) {
      auto const mask = masks[i];
      if (!mask && i == 3) break;
      if (!mask || (used & mask) || !std::has_single_bit((mask >> static_cast<unsigned>(std::countr_zero(mask))) + 1))
        return false;
      used |= mask;
    }
  }
  image.rgba.resize(4ull * image.width * image.height);
  for (unsigned y = 0; y < image.height; ++y) {
    auto const* row = p + offset + std::size_t{pitch} * y;
    for (unsigned x = 0; x < image.width; ++x) {
      auto const*    src  = row + std::size_t{x} * stride;
      unsigned const word = stride == 4 ? le32(src) : le16(src) | (unsigned{src[2]} << 16u);
      pixel          color{0, 0, 0, 255};
      for (unsigned i = 0; i < 4; ++i)
        if (auto const mask = masks[i]) {
          auto const shift = static_cast<unsigned>(std::countr_zero(mask));
          auto const range = mask >> shift;
          color[i]         = static_cast<byte>((((word & mask) >> shift) * 255ull + range / 2) / range);
        }
      put(image, x, le32(p + 22) >> 31u ? y : image.height - y - 1, color);
    }
  }
  return true;
}

auto tga(bytes_view data, Image& image, unsigned stride) -> bool {
  auto const  flags   = data[17];
  auto const  count   = image.width * image.height;
  std::size_t pos     = 18u + data[0];
  auto const  minimum = data[2] == 10 ? ((count + 127) / 128) * (stride + 1) : count * stride;
  if (pos + minimum > data.size()) return false;
  image.rgba.resize(4ull * count);
  for (unsigned i = 0; i < count;) {
    if (pos >= data.size()) return false;
    unsigned const packet = data[2] == 10 ? data[pos++] : 0;
    auto const     n      = (packet & 127u) + 1;
    if (n > count - i) return false;
    pixel color{};
    for (unsigned j = 0; j < n; ++j, ++i) {
      if (!j || !(packet & 128u)) {
        if (data.size() - pos < stride) return false;
        color = {data[pos + 2], data[pos + 1], data[pos], stride == 4 ? data[pos + 3] : byte{255}};
        pos  += stride;
      }
      auto const x = i % image.width, y = i / image.width;
      put(image, flags & 16u ? image.width - x - 1 : x, flags & 32u ? y : image.height - y - 1, color);
    }
  }
  return true;
}
}  // namespace

auto probe(std::span<std::byte const> bytes) -> result<ImageInfo> {
  auto info = header({reinterpret_cast<byte const*>(bytes.data()), bytes.size()});
  if (info && (!info->width || !info->height || std::size_t{info->width} * info->height > max_pixels)) return invalid;
  return info;
}

auto decode(std::span<std::byte const> bytes) -> result<Image> {
  auto info = probe(bytes);
  if (!info) return std::unexpected(info.error());
  auto const [format, w, h, channels] = *info;
  bytes_view data{reinterpret_cast<byte const*>(bytes.data()), bytes.size()};
  Image      image{w, h, {}};
  bool       ok{};
  switch (format) {
  case image_format::png : ok = Png{data[24], data[25], channels, {}, {}, {}}.decode(data, image); break;
  case image_format::jpeg: ok = jpeg(data, &image).has_value(); break;
  case image_format::bmp : ok = bmp(data, image, channels); break;
  case image_format::tga : ok = tga(data, image, channels); break;
  }
  if (!ok) return invalid;
  return image;
}

auto apply_color_key(Image& image, bool enabled) -> void {
  if (!enabled) return;
  for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4)
    if (!image.rgba[i] && !image.rgba[i + 1] && !image.rgba[i + 2]) image.rgba[i + 3] = 0;
}

auto encode_bmp(Image const& image) -> result<std::vector<std::byte>> {
  auto const w = image.width, h = image.height;
  if (!w || !h || std::size_t{w} * h > max_pixels || image.rgba.size() != std::size_t{w} * h * 4) return invalid;
  auto const             pitch = (w * 3 + 3) & ~3u;
  std::vector<std::byte> out(54 + std::size_t{pitch} * h);
  auto                   put = [&](unsigned offset, std::uint32_t value) {
    for (unsigned n = 0; n < 4; ++n) out[offset + n] = static_cast<std::byte>((value >> (8 * n)) & 255u);
  };
  put(0, 0x4d42);
  put(2, static_cast<unsigned>(out.size()));
  put(10, 54);
  put(14, 40);
  put(18, w);
  put(22, h);
  put(26, 0x180001);
  put(34, pitch * h);
  for (unsigned y = 0; y < h; ++y)
    for (unsigned x = 0; x < w; ++x)
      for (unsigned k = 0; k < 3; ++k)
        out[54 + (h - y - 1) * pitch + 3 * x + k] = static_cast<std::byte>(image.rgba[4 * (y * w + x) + 2 - k]);
  return out;
}

// One texel of padding. Alpha stays zero, so new colors never propagate across atlas gaps.
auto dilate_alpha_edges(Image& image) -> void {
  if (
    !image.width
    || !image.height
    || std::size_t{image.width} * image.height > max_pixels
    || image.rgba.size() != 4ull * image.width * image.height
  )
    return;
  for (unsigned y = 0; y < image.height; ++y)
    for (unsigned x = 0; x < image.width; ++x) {
      auto* dst = image.rgba.data() + 4uz * (y * image.width + x);
      if (dst[3]) continue;
      unsigned                count{};
      std::array<unsigned, 3> sum{};
      for (auto j = y ? y - 1 : 0; j <= std::min(y + 1, image.height - 1); ++j)
        for (auto i = x ? x - 1 : 0; i <= std::min(x + 1, image.width - 1); ++i) {
          auto const* src = image.rgba.data() + 4uz * (j * image.width + i);
          if (src[3]) {
            ++count;
            for (unsigned c = 0; c < 3; ++c) sum[c] += src[c];
          }
        }
      if (count)
        for (unsigned c = 0; c < 3; ++c) dst[c] = static_cast<byte>((sum[c] + count / 2) / count);
    }
}
}  // namespace engine::image
