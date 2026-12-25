module;
// clang-format off
#ifdef __SSE2__
#include <emmintrin.h>
#endif
#include <windows.h>
#include <objbase.h>
#include <shlwapi.h>
#include <unknwn.h>
#include <wincodec.h>
// clang-format on

module dnc.engine.asset.image;
import std;
import dnc.vendor.deflate;
import dnc.engine.graphics.com;
import dnc.engine.core.type;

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
  if (data.size() > std::numeric_limits<unsigned int>::max()) return invalid;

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
  auto const* p = data.data();
  if (data.size() >= 4 && std::ranges::equal(data.first(4), std::string_view("DDS "))) {
    if (data.size() < 128 || le32(p + 4) != 124 || le32(p + 76) != 32) return invalid;
    if (
      !(le32(p + 80) & 4u)
      || !std::ranges::equal(data.subspan(84, 4), std::string_view("DXT5"))
      || le32(p + 112)
      || le32(p + 24) > 1
    )
      return std::unexpected(error::unsupported_format);
    auto const w = le32(p + 16), h = le32(p + 12);
    // Only the top 2D surface is consumed. Some writers store a row pitch in dwLinearSize.
    auto const blocks = ((w + 3uz) / 4) * ((h + 3uz) / 4);
    if (blocks > (data.size() - 128) / 16) return invalid;
    return ImageInfo{image_format::dds_bc3, w, h, 4};
  }
  constexpr auto signature = std::to_array<byte>({137, 80, 78, 71, 13, 10, 26, 10});
  if (std::ranges::starts_with(data, signature)) {
    if (data.size() < 33 || be32(p + 8) != 13 || be32(p + 12) != 0x49484452 || p[26] || p[27] || p[28] > 1)
      return invalid;
    constexpr auto channels = std::to_array<byte>({1, 0, 3, 1, 2, 0, 4});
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

auto rgb565(unsigned word) -> pixel {
  auto const r = word >> 11u, g = (word >> 5u) & 63u, b = word & 31u;
  return {byte((r << 3u) | (r >> 2u)), byte((g << 2u) | (g >> 4u)), byte((b << 3u) | (b >> 2u)), 255};
}

auto bc3(bytes_view blocks, Image& image) -> void {
  image.rgba.resize(4uz * image.width * image.height);
  for (unsigned y = 0; y < image.height; y += 4) {
    for (unsigned x = 0; x < image.width; x += 4, blocks = blocks.subspan(16)) {
      auto const*         p = blocks.data();
      std::array<byte, 8> alpha{p[0], p[1], 0, 0, 0, 0, 0, 255};
      auto const          steps = p[0] > p[1] ? 7u : 5u;
      for (unsigned i = 1; i < steps; ++i) alpha[i + 1] = byte(((steps - i) * p[0] + i * p[1]) / steps);
      // BC3 always uses four colors, including when endpoint 0 <= endpoint 1.
      std::array<pixel, 4> colors{rgb565(le16(p + 8)), rgb565(le16(p + 10)), {}, {}};
      for (unsigned i = 0; i < 3; ++i) {
        colors[2][i] = byte((2 * colors[0][i] + colors[1][i]) / 3);
        colors[3][i] = byte((colors[0][i] + 2 * colors[1][i]) / 3);
      }
      auto const a = std::uint64_t{le32(p + 2)} | (std::uint64_t{le16(p + 6)} << 32u);
      auto const c = le32(p + 12);
      for (unsigned i = 0; i < 16; ++i) {
        auto const u = x + i % 4, v = y + i / 4;
        if (u >= image.width || v >= image.height) continue;
        auto color = colors[(c >> (2 * i)) & 3u];
        color[3]   = alpha[(a >> (3 * i)) & 7u];
        put(image, u, v, color);
      }
    }
  }
}

struct Pass {
  unsigned x, y, dx, dy;
};

constexpr auto passes = std::to_array<Pass>({
  {0, 0, 8, 8},
  {4, 0, 8, 8},
  {0, 4, 4, 8},
  {2, 0, 4, 4},
  {0, 2, 2, 4},
  {1, 0, 2, 2},
  {0, 1, 1, 2},
  {0, 0, 1, 1}
});

auto paeth(int a, int b, int c) -> int {
  auto const pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
  return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

#ifdef __SSE2__
template<unsigned Count = 4>
auto load_pixel(byte const* src) -> __m128i {
  int bits{};
  static_assert(Count <= sizeof bits);
  std::ranges::copy(std::as_bytes(std::span(src, Count)), std::as_writable_bytes(std::span(&bits, 1)).begin());
  return _mm_cvtsi32_si128(bits);
}

template<unsigned Stride>
auto store_pixel(byte* dst, __m128i x) -> void {
  // A four-byte RGB store would overwrite the next residual for in-place rows.
  int const bits = _mm_cvtsi128_si32(x);
  static_assert(Stride <= sizeof bits);
  std::ranges::copy(
    std::as_bytes(std::span(&bits, 1)).first(Stride), std::as_writable_bytes(std::span(dst, Stride)).begin()
  );
}

auto unfilter_up_sse2(byte* dst, byte const* src, byte const* prev, std::size_t n) -> void {
  if (!prev) {
    if (dst != src) std::ranges::copy_n(src, static_cast<std::ptrdiff_t>(n), dst);
    return;
  }
  std::size_t i{};
  for (; i + 16 <= n; i += 16) {
    auto const x = _mm_loadu_si128(reinterpret_cast<__m128i_u const*>(src + i));
    auto const b = _mm_loadu_si128(reinterpret_cast<__m128i_u const*>(prev + i));
    _mm_storeu_si128(reinterpret_cast<__m128i_u*>(dst + i), _mm_add_epi8(x, b));
  }
  for (; i < n; ++i) dst[i] = static_cast<byte>(src[i] + prev[i]);
}

template<unsigned Stride>
auto unfilter_sub_sse2(byte* dst, byte const* src, std::size_t n) -> void {
  if (dst != src) std::ranges::copy_n(src, Stride, dst);
  auto        a = load_pixel<Stride>(dst);
  std::size_t i = Stride;
  if constexpr (Stride == 4) {
    // Compute four independent channel prefix sums, carrying the last pixel.
    a = _mm_shuffle_epi32(a, 0);
    for (; i + 16 <= n; i += 16) {
      auto pixels = _mm_loadu_si128(reinterpret_cast<__m128i_u const*>(src + i));
      pixels      = _mm_add_epi8(pixels, _mm_slli_si128(pixels, 4));
      pixels      = _mm_add_epi8(pixels, _mm_slli_si128(pixels, 8));
      pixels      = _mm_add_epi8(pixels, a);
      _mm_storeu_si128(reinterpret_cast<__m128i_u*>(dst + i), pixels);
      a = _mm_shuffle_epi32(pixels, 0xff);
    }
  }
  for (; i + 4 <= n; i += Stride) {
    a = _mm_add_epi8(a, load_pixel(src + i));
    store_pixel<Stride>(dst + i, a);
  }
  for (; i < n; ++i) dst[i] = static_cast<byte>(src[i] + dst[i - Stride]);
}

template<unsigned Stride>
auto unfilter_avg_sse2(byte* dst, byte const* src, std::size_t n, byte const* prev) -> void {
  auto const  zero = _mm_setzero_si128();
  auto        left = zero;
  std::size_t i{};
  for (; i + 4 <= n; i += Stride) {
    auto const up   = prev ? load_pixel(prev + i) : zero;
    // PAVGB rounds up. PNG rounds down when the two low bits differ.
    auto const odd  = _mm_and_si128(_mm_xor_si128(left, up), _mm_set1_epi8(1));
    auto const mean = _mm_sub_epi8(_mm_avg_epu8(left, up), odd);
    left            = _mm_add_epi8(load_pixel(src + i), mean);
    store_pixel<Stride>(dst + i, left);
  }
  for (; i < n; ++i) {
    int const a = i >= Stride ? dst[i - Stride] : 0, b = prev ? prev[i] : 0;
    dst[i] = static_cast<byte>(src[i] + ((a + b) / 2));
  }
}

template<unsigned Stride>
auto unfilter_paeth_sse2(byte* dst, byte const* src, byte const* prev, std::size_t n) -> void {
  if (!prev) return unfilter_sub_sse2<Stride>(dst, src, n);
  for (unsigned k = 0; k < Stride; ++k) dst[k] = static_cast<byte>(src[k] + prev[k]);
  auto const  zero = _mm_setzero_si128();
  auto        a16  = _mm_unpacklo_epi8(load_pixel<Stride>(dst), zero);
  auto        c16  = _mm_unpacklo_epi8(load_pixel<Stride>(prev), zero);
  std::size_t i    = Stride;
  for (; i + 4 <= n; i += Stride) {
    auto const b16       = _mm_unpacklo_epi8(load_pixel(prev + i), zero);
    // Paeth selects the opposite endpoint outside the middle third of
    // [min(a,b), max(a,b)]. Equality prefers the endpoint over c.
    auto const lo        = _mm_min_epi16(a16, b16);
    auto const hi        = _mm_max_epi16(a16, b16);
    auto const triple    = _mm_add_epi16(c16, _mm_add_epi16(c16, c16));
    auto const t         = _mm_sub_epi16(_mm_sub_epi16(triple, b16), a16);
    auto const above     = _mm_cmpgt_epi16(t, lo);
    auto const below     = _mm_cmpgt_epi16(hi, t);
    auto const endpoints = _mm_or_si128(_mm_andnot_si128(above, hi), _mm_andnot_si128(below, lo));
    auto const pred      = _mm_or_si128(endpoints, _mm_and_si128(_mm_and_si128(above, below), c16));
    auto const out       = _mm_add_epi8(load_pixel(src + i), _mm_packus_epi16(pred, zero));
    store_pixel<Stride>(dst + i, out);
    a16 = _mm_unpacklo_epi8(out, zero);
    c16 = b16;
  }
  for (; i < n; ++i) dst[i] = static_cast<byte>(src[i] + paeth(dst[i - Stride], prev[i], prev[i - Stride]));
}

template<unsigned Stride>
auto unfilter_color(byte filter, byte* dst, byte const* src, byte const* prev, std::size_t n) -> void {
  if (filter == 1) return unfilter_sub_sse2<Stride>(dst, src, n);
  if (filter == 3) return unfilter_avg_sse2<Stride>(dst, src, n, prev);
  unfilter_paeth_sse2<Stride>(dst, src, prev, n);
}
#endif

auto unfilter(byte filter, byte* dst, bytes_view row, byte const* prev, unsigned stride) -> bool {
  auto const* src = row.data();
  auto const  n   = row.size();
  if (filter > 4) return false;
#ifdef __SSE2__
  if (filter == 0 || filter == 2) {
    unfilter_up_sse2(dst, src, filter == 2 ? prev : nullptr, n);
  } else if (stride == 4) {
    unfilter_color<4>(filter, dst, src, prev, n);
  } else if (stride == 3) {
    unfilter_color<3>(filter, dst, src, prev, n);
  } else
#endif
    if (filter == 0) {
    if (dst != src) std::ranges::copy_n(src, static_cast<std::ptrdiff_t>(n), dst);
  } else if (filter == 2) {
    if (!prev) {
      if (dst != src) std::ranges::copy_n(src, static_cast<std::ptrdiff_t>(n), dst);
    } else {
      for (std::size_t i = 0; i < n; ++i) dst[i] = static_cast<byte>(src[i] + prev[i]);
    }
  } else {
    for (std::size_t i = 0; i < n; ++i) {
      int const a    = i >= stride ? dst[i - stride] : 0;
      int const b    = prev ? prev[i] : 0;
      int const c    = prev && i >= stride ? prev[i - stride] : 0;
      int const pred = filter == 1 ? a : filter == 3 ? (a + b) / 2 : paeth(a, b, c);
      dst[i]         = static_cast<byte>(src[i] + pred);
    }
  }
  return true;
}

struct Scratch {
  std::unique_ptr<byte[]> data;
  std::size_t             capacity{};

  auto acquire(std::size_t need) -> byte* {
    if (need > capacity) {
      data     = std::make_unique_for_overwrite<byte[]>(need);
      capacity = need;
    }
    return data.get();
  }

  void trim() noexcept {
    if (capacity > 32uz * 1024 * 1024) {
      data.reset();
      capacity = 0;
    }
  }
};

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
      std::ranges::copy_n(palette.data() + 3uz * first, 3, color.data());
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
    thread_local Scratch scratch;

    struct Trim {
      Scratch& buffer;

      ~Trim() { buffer.trim(); }
    } trim{scratch};

    std::span<byte> raw{scratch.acquire(total), total};

    struct DeflateDeleter {
      auto operator()(libdeflate_decompressor* d) const noexcept -> void { libdeflate_free_decompressor(d); }
    };

    thread_local std::unique_ptr<libdeflate_decompressor, DeflateDeleter> decoder{libdeflate_alloc_decompressor()};
    if (!decoder) {
      decoder.reset(libdeflate_alloc_decompressor());
      if (!decoder) return false;
    }
    auto const rc =
      libdeflate_zlib_decompress(decoder.get(), compressed.data(), compressed.size(), raw.data(), total, nullptr);
    if (rc != LIBDEFLATE_SUCCESS) return false;
    image.rgba.resize(4ull * image.width * image.height);
    for (auto pass: layout) {
      if (pass.x >= image.width) continue;
      // A full-width RGBA pass can use the preceding output row of this pass directly.
      bool const  direct = depth == 8 && pass.dx == 1 && type == 6;
      byte const* previous{};
      for (auto y = pass.y; y < image.height; y += pass.dy) {
        auto const row    = raw.subspan(1, pitch(pass));
        auto*      output = direct ? image.rgba.data() + 4uz * y * image.width : row.data();
        if (!unfilter(raw.front(), output, row, previous, (bits + 7) / 8)) return false;
        previous = output;
        raw      = raw.subspan(1 + row.size());
        if (direct) continue;
        if (depth == 8 && pass.dx == 1 && type == 2 && alpha.empty()) {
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
  bool any_alpha = false;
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
      if (color[3]) any_alpha = true;
      put(image, x, le32(p + 22) >> 31u ? y : image.height - y - 1, color);
    }
  }
  if (stride == 4 && le32(p + 30) == 0 && !any_alpha)
    for (std::size_t i = 3; i < image.rgba.size(); i += 4) image.rgba[i] = 255;
  return true;
}

auto tga(bytes_view data, Image& image, unsigned stride) -> bool {
  auto const  flags   = data[17];
  auto const  count   = image.width * image.height;
  std::size_t pos     = 18u + data[0];
  auto const  minimum = data[2] == 10 ? ((count + 127) / 128) * (stride + 1) : count * stride;
  if (pos + minimum > data.size()) return false;
  bool any_alpha = false;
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
        if (color[3]) any_alpha = true;
        pos += stride;
      }
      auto const x = i % image.width, y = i / image.width;
      put(image, flags & 16u ? image.width - x - 1 : x, flags & 32u ? y : image.height - y - 1, color);
    }
  }
  if (stride == 4 && !(flags & 15u) && !any_alpha)
    for (std::size_t i = 3; i < image.rgba.size(); i += 4) image.rgba[i] = 255;
  return true;
}
}  // namespace

auto probe(std::span<std::byte const> bytes) -> result<ImageInfo> {
  auto info = header({reinterpret_cast<byte const*>(bytes.data()), bytes.size()});
  if (info && (!info->width || !info->height || std::size_t{info->width} * info->height > max_pixels)) return invalid;
  return info;
}

auto decode(std::span<std::byte const> bytes) -> result<Image> {
  bytes_view data{reinterpret_cast<byte const*>(bytes.data()), bytes.size()};
  Image      image{};
  if (data.size() >= 3 && data[0] == 255 && data[1] == 216 && data[2] == 255) {
    if (auto ok = jpeg(data, &image); !ok) return std::unexpected(ok.error());
    return image;
  }
  auto info = probe(bytes);
  if (!info) return std::unexpected(info.error());
  auto const [format, w, h, channels] = *info;
  image.width                         = w;
  image.height                        = h;
  bool ok{};
  switch (format) {
  case image_format::png    : ok = Png{data[24], data[25], channels, {}, {}, {}}.decode(data, image); break;
  case image_format::bmp    : ok = bmp(data, image, channels); break;
  case image_format::tga    : ok = tga(data, image, channels); break;
  case image_format::dds_bc3: bc3(data.subspan(128), image); return image;
  case image_format::jpeg   : std::unreachable();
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

// One texel of padding for alpha-only compositing. Never apply to shared sprite
// uploads: ADD_RGB also displays the RGB of fully transparent texels.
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
