module;
// clang-format off
#if defined(__SSE2__) && !(defined(__linux__) && defined(__GNUC__) && !defined(__clang__))
#include <emmintrin.h>
#endif
// clang-format on

module dnc.engine.asset.image;
import std;
import dnc.vendor.deflate;
import dnc.vendor.webp;
#if defined(__linux__) && defined(__GNUC__) && !defined(__clang__)
import dnc.vendor.intrinsic;
#endif
import dnc.engine.core.type;

namespace engine::image {
namespace {
using byte                       = std::uint8_t;
using bytes_view                 = std::span<byte const>;
using pixel                      = std::array<byte, 4>;
constexpr auto        invalid    = std::unexpected(error::invalid_stream);
constexpr std::size_t max_pixels = limit::max_image_pixels;

auto le16(byte const* p) -> unsigned { return p[0] | (unsigned{p[1]} << 8u); }

auto le32(byte const* p) -> unsigned { return le16(p) | (le16(p + 2) << 16u); }

auto be16(byte const* p) -> unsigned { return (unsigned{p[0]} << 8u) | p[1]; }

auto be32(byte const* p) -> unsigned { return (be16(p) << 16u) | be16(p + 2); }

auto dds_pitch(byte const* p) -> std::size_t {
  return le32(p + 8) & 8u ? le32(p + 20) : std::size_t{le32(p + 16)} * (le32(p + 88) / 8);
}

// DDS_HEADER follows the four byte signature. DDS_HEADER_DXT10 adds five DWORDs.
constexpr auto legacy_size = 128uz, extended_size = 148uz;
constexpr auto four_cc = 4u, texture_2d = 3u, cube = 4u;
using Format = graphics::pixel_format;

auto surface(bytes_view data) -> result<Surface> {
  if (data.size() < legacy_size || !std::ranges::starts_with(data, std::string_view{"DDS "})) return invalid;
  auto const* p = data.data();
  if (le32(p + 4) != 124 || le32(p + 76) != 32) return invalid;
  if (le32(p + 112) || le32(p + 24) > 1 || !(le32(p + 80) & four_cc)) return std::unexpected(error::unsupported_format);
  auto w = le32(p + 16), h = le32(p + 12);
  if (!w || !h || std::uint64_t{w} * h > max_pixels) return invalid;
  auto const code   = data.subspan(84, 4);
  auto const is     = [&](std::string_view tag) { return std::ranges::equal(code, tag); };
  auto       offset = legacy_size;
  Surface    out{};
  auto&      f = out.format;
  if (is("DX10")) {
    if (data.size() < extended_size) return invalid;
    if (le32(p + 132) != texture_2d || (le32(p + 136) & cube) || le32(p + 140) != 1)
      return std::unexpected(error::unsupported_format);
    offset = extended_size;
    // Numeric values from DXGI_FORMAT, also used on non-Windows platforms.
    switch (le32(p + 128)) {
    case 10: f = Format::rgba16_float; break;
    case 28: f = Format::rgba8_unorm; break;
    case 87: f = Format::bgra8_unorm; break;
    case 71: f = Format::bc1; break;
    case 72: f = Format::bc1_srgb; break;
    case 74: f = Format::bc2; break;
    case 75: f = Format::bc2_srgb; break;
    case 77: f = Format::bc3; break;
    case 78: f = Format::bc3_srgb; break;
    case 80: f = Format::bc4; break;
    case 83: f = Format::bc5; break;
    case 95: f = Format::bc6h_unsigned; break;
    case 96: f = Format::bc6h_signed; break;
    case 98: f = Format::bc7; break;
    case 99: f = Format::bc7_srgb; break;
    default: return std::unexpected(error::unsupported_format);
    }
  } else if (is("DXT1")) f = Format::bc1;
  else if (is("DXT3")) f = Format::bc2;
  else if (is("DXT5")) f = Format::bc3;
  else if (is("ATI1") || is("BC4U")) f = Format::bc4;
  else if (is("ATI2") || is("BC5U")) f = Format::bc5;
  else return std::unexpected(error::unsupported_format);
  out.levels = std::ranges::max(1u, le32(p + 28));
  if (!graphics::valid_chain(f, w, h, out.levels, data.size() - offset)) return invalid;
  for (unsigned i{}; i < out.levels; ++i) {
    auto& level = out.mip[i];
    level       = graphics::mip_layout(f, w, h, offset);
    offset     += level.slice_size;
    w           = std::ranges::max(1u, w / 2);
    h           = std::ranges::max(1u, h / 2);
  }
  return out;
}

auto dds_header(bytes_view data) -> result<ImageInfo> {
  auto const* p = data.data();
  if (data.size() < 128 || le32(p + 4) != 124 || le32(p + 76) != 32) return invalid;
  if (le32(p + 112) || le32(p + 24) > 1) return std::unexpected(error::unsupported_format);
  auto const w = le32(p + 16), h = le32(p + 12), flags = le32(p + 80);
  if (!w || !h || std::uint64_t{w} * h > max_pixels) return invalid;
  if (flags & 4u) {
    auto const parsed = surface(data);
    if (!parsed) return std::unexpected(parsed.error());
    auto const f    = parsed->format;
    auto const kind = f == Format::bc1 || f == Format::bc1_srgb ? image_format::dds_bc1
                    : f == Format::bc2 || f == Format::bc2_srgb ? image_format::dds_bc2
                    : f == Format::bc3 || f == Format::bc3_srgb ? image_format::dds_bc3
                                                                : image_format::dds_native;
    return ImageInfo{kind, w, h, static_cast<byte>(f == Format::bc4 ? 1 : f == Format::bc5 ? 2 : 4)};
  }
  auto const depth = le32(p + 88), alpha = le32(p + 104);
  if (
    !(flags & 0x40u)
    || (depth != 24 && depth != 32)
    || le32(p + 92) != 0xff0000
    || le32(p + 96) != 0xff00
    || le32(p + 100) != 0xff
    || (alpha && (depth != 32 || alpha != 0xff000000))
    || ((flags & 1u) && !alpha)
  )
    return std::unexpected(error::unsupported_format);
  auto const pitch = dds_pitch(p);
  if (pitch < std::size_t{w} * (depth / 8) || pitch > (data.size() - 128) / h) return invalid;
  return ImageInfo{image_format::dds_rgb, w, h, static_cast<byte>(depth / 8)};
}

auto header(bytes_view data, Image* output) -> result<ImageInfo> {
  auto const* p = data.data();
  if (std::ranges::starts_with(data, std::string_view{"DDS "})) return dds_header(data);
  // RIFF size excludes its FourCC and size field. Only still images have a single texture payload.
  if (
    data.size() >= 12
    && std::ranges::starts_with(data, std::string_view{"RIFF"})
    && std::ranges::equal(data.subspan(8, 4), std::string_view{"WEBP"})
  ) {
    if (le32(p + 4) != data.size() - 8) return invalid;
    WebPBitstreamFeatures features{};
    if (webp_features(p, data.size(), &features) != VP8_STATUS_OK || features.width <= 0 || features.height <= 0)
      return invalid;
    if (features.has_animation) return std::unexpected(error::unsupported_format);
    return ImageInfo{
      image_format::webp,
      static_cast<unsigned>(features.width),
      static_cast<unsigned>(features.height),
      static_cast<byte>(features.has_alpha ? 4 : 3)
    };
  }
  if (
    std::ranges::starts_with(data, std::string_view{"GIF87a"})
    || std::ranges::starts_with(data, std::string_view{"GIF89a"})
  )
    return decode_media(data, image_format::gif, output);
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
  if (data.size() >= 3 && p[0] == 255 && p[1] == 216 && p[2] == 255)
    return decode_media(data, image_format::jpeg, output);
  if (data.size() >= 2 && p[0] == 'B' && p[1] == 'M') {
    if (data.size() < 54 || le32(p + 14) < 40 || le32(p + 14) > data.size() - 14 || le16(p + 26) != 1) return invalid;
    auto const depth = le16(p + 28), kind = le32(p + 30), h = le32(p + 22);
    bool const indexed = depth == 1 || depth == 4 || depth == 8;
    bool const rgb     = depth == 16 || depth == 24 || depth == 32;
    bool const rle     = (depth == 4 && kind == 2) || (depth == 8 && kind == 1);
    if (!(indexed && !kind) && !(rgb && (kind == 0 || kind == 3)) && !rle)
      return std::unexpected(error::unsupported_format);
    if (rle && (h >> 31u)) return invalid;
    return ImageInfo{image_format::bmp, le32(p + 18), h >> 31u ? 0u - h : h, static_cast<byte>((depth + 7) / 8)};
  }
  if (data.size() >= 18 && !(p[17] & 192u)) {
    auto const kind    = p[2] & ~8u;
    auto const depth   = p[16];
    auto const rgb     = [](byte bits) { return bits == 15 || bits == 16 || bits == 24 || bits == 32; };
    bool const indexed = kind == 1 && p[1] == 1 && le16(p + 5) && rgb(p[7]) && (depth == 8 || depth == 16);
    if (indexed || (!p[1] && ((kind == 2 && rgb(depth)) || (kind == 3 && (depth == 8 || depth == 16)))))
      return ImageInfo{image_format::tga, le16(p + 12), le16(p + 14), static_cast<byte>((depth + 7) / 8)};
  }
  return std::unexpected(error::unsupported_format);
}

auto put(Image& image, unsigned x, unsigned y, pixel const& color) -> void {
  std::ranges::copy(color, image.rgba.data() + 4uz * (y * image.width + x));
}

auto expand5(unsigned value) -> byte { return static_cast<byte>((value << 3u) | (value >> 2u)); }

auto rgb565(unsigned word) -> pixel {
  auto const green = (word >> 5u) & 63u;
  return {expand5(word >> 11u), static_cast<byte>((green << 2u) | (green >> 4u)), expand5(word & 31u), 255};
}

auto decode_blocks(bytes_view blocks, Image& image, image_format format) -> void {
  bool const bc1 = format == image_format::dds_bc1;
  bool const bc3 = format == image_format::dds_bc3;
  image.rgba.resize(4uz * image.width * image.height);
  for (unsigned y = 0; y < image.height; y += 4) {
    for (unsigned x = 0; x < image.width; x += 4, blocks = blocks.subspan(bc1 ? 8 : 16)) {
      auto const*          p     = blocks.data();
      auto const*          rgb   = p + (bc1 ? 0 : 8);
      auto const           first = le16(rgb), second = le16(rgb + 2);
      bool const           transparent = bc1 && first <= second;
      std::array<pixel, 4> colors{rgb565(first), rgb565(second), {}, {}};
      for (unsigned i{}; i < 3; ++i) {
        auto const a = colors[0][i], b = colors[1][i];
        colors[2][i] = static_cast<byte>(transparent ? (a + b) / 2 : (2 * a + b) / 3);
        colors[3][i] = static_cast<byte>(transparent ? 0 : (a + 2 * b) / 3);
      }
      colors[2][3] = 255;
      colors[3][3] = transparent ? 0 : 255;
      std::array<byte, 8> alpha{p[0], p[1], 0, 0, 0, 0, 0, 255};
      if (bc3) {
        auto const steps = p[0] > p[1] ? 7u : 5u;
        for (unsigned i = 1; i < steps; ++i) alpha[i + 1] = static_cast<byte>(((steps - i) * p[0] + i * p[1]) / steps);
      }
      auto const indices = le32(rgb + 4);
      auto const bits    = std::uint64_t{le32(p + 2)} | (std::uint64_t{le16(p + 6)} << 32u);
      for (unsigned i{}; i < 16; ++i) {
        auto const u = x + i % 4, v = y + i / 4;
        if (u >= image.width || v >= image.height) continue;
        auto color = colors[(indices >> (2 * i)) & 3u];
        if (bc3) color[3] = alpha[(bits >> (3 * i)) & 7u];
        else if (!bc1) color[3] = static_cast<byte>(((unsigned{p[i / 2]} >> (4u * (i % 2))) & 15u) * 17);
        put(image, u, v, color);
      }
    }
  }
}

auto dds_rgb(bytes_view data, Image& image, unsigned stride) -> void {
  auto const pitch = dds_pitch(data.data());
  bool const alpha = le32(data.data() + 104) != 0;
  image.rgba.resize(4uz * image.width * image.height);
  for (unsigned y{}; y < image.height; ++y) {
    auto const* row = data.data() + 128 + y * pitch;
    for (unsigned x{}; x < image.width; ++x) {
      auto const* src = row + std::size_t{x} * stride;
      put(image, x, y, {src[2], src[1], src[0], alpha ? src[3] : byte{255}});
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
#  if !(defined(__linux__) && defined(__GNUC__) && !defined(__clang__))
template<int Mask>
inline auto shuffle_epi32(__m128i value) -> __m128i {
  return _mm_shuffle_epi32(value, Mask);
}

template<int Bytes>
inline auto shift_si128(__m128i value) -> __m128i {
  return _mm_slli_si128(value, Bytes);
}
#  endif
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

// GCC 16 can lose __m128i_u's byte alignment across named modules.
// Copy the representation through byte spans so all row offsets stay valid.
auto load_vector(byte const* src) noexcept -> __m128i {
  __m128i value{};
  std::ranges::copy(std::as_bytes(std::span{src, sizeof(value)}), std::as_writable_bytes(std::span{&value, 1}).begin());
  return value;
}

auto store_vector(byte* dst, __m128i value) noexcept -> void {
  std::ranges::copy(std::as_bytes(std::span{&value, 1}), std::as_writable_bytes(std::span{dst, sizeof(value)}).begin());
}

auto unfilter_up_sse2(byte* dst, byte const* src, byte const* prev, std::size_t n) -> void {
  if (!prev) {
    if (dst != src) std::ranges::copy_n(src, static_cast<std::ptrdiff_t>(n), dst);
    return;
  }
  std::size_t i{};
  for (; i + 16 <= n; i += 16) {
    auto const x = load_vector(src + i);
    auto const b = load_vector(prev + i);
    store_vector(dst + i, _mm_add_epi8(x, b));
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
    a = shuffle_epi32<0>(a);
    for (; i + 16 <= n; i += 16) {
      auto pixels = load_vector(src + i);
      pixels      = _mm_add_epi8(pixels, shift_si128<4>(pixels));
      pixels      = _mm_add_epi8(pixels, shift_si128<8>(pixels));
      pixels      = _mm_add_epi8(pixels, a);
      store_vector(dst + i, pixels);
      a = shuffle_epi32<0xff>(pixels);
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
  ByteStorage<byte> data;

  auto acquire(std::size_t need) -> byte* {
    if (need > data.size()) data = ByteStorage<byte>{need};
    return data.get();
  }

  auto trim() noexcept -> void {
    if (data.size() > 32uz * 1024 * 1024) data = {};
  }
};

struct Png {
  unsigned          depth, type, channels;
  bytes_view        palette{}, alpha{};
  bytes_view        compressed{};
  std::vector<byte> joined{};
  DecodeDiagnostic* diagnostic{};

  auto fail(std::string_view stage, int rc = 0) const noexcept -> bool {
    if (diagnostic) *diagnostic = {stage, rc};
    return false;
  }

  auto chunks(bytes_view data) -> bool {
    bool started = false, ended = false;
    for (std::size_t pos = 8; data.size() - pos >= 12;) {
      auto const* p = data.data() + pos;
      auto const  n = be32(p);
      if (n > 0x7fffffff || n > data.size() - pos - 12) return fail("chunk_length");
      auto const tag = std::string_view(reinterpret_cast<char const*>(p + 4), 4);
      // Ignore damaged metadata only. Transparency and critical chunks still require a valid CRC.
      if ((!(p[4] & 32u) || tag == "tRNS") && libdeflate_crc32(0, p + 4, n + 4ull) != be32(p + 8 + n))
        return fail("chunk_crc_mismatch");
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
            joined.reserve(compressed.size() + payload.size());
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
    if (diagnostic) diagnostic->stage = "chunk_invalid";
    if (!chunks(data)) return false;
    if (diagnostic) diagnostic->stage = "size_mismatch";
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
      if (!decoder) return fail("decoder_allocation");
    }
    std::size_t consumed{};
    auto const  rc = libdeflate_zlib_decompress_ex(
      decoder.get(), compressed.data(), compressed.size(), raw.data(), total, &consumed, nullptr
    );
    if (rc != LIBDEFLATE_SUCCESS)
      return fail(
        rc == LIBDEFLATE_SHORT_OUTPUT || rc == LIBDEFLATE_INSUFFICIENT_SPACE ? "size_mismatch" : "zlib_error",
        static_cast<int>(rc)
      );
    if (consumed > compressed.size()) return fail("size_mismatch");
    // Some legacy encoders pad the IDAT payload after the Adler trailer.
    if (!std::ranges::all_of(compressed.subspan(consumed), [](byte v) { return v == 0; }))
      return fail("trailing_nonzero");
    image.rgba.resize(4ull * image.width * image.height);
    for (auto pass: layout) {
      if (pass.x >= image.width) continue;
      // A full-width RGBA pass can use the preceding output row of this pass directly.
      bool const  direct = depth == 8 && pass.dx == 1 && type == 6;
      byte const* previous{};
      for (auto y = pass.y; y < image.height; y += pass.dy) {
        auto const row    = raw.subspan(1, pitch(pass));
        auto*      output = direct ? image.rgba.data() + 4uz * y * image.width : row.data();
        if (!unfilter(raw.front(), output, row, previous, (bits + 7) / 8)) return fail("unfilter_invalid");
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
            if (!unpack(row, (x - pass.x) / pass.dx, color)) return fail("palette_index");
            put(image, x, y, color);
          }
      }
    }
    return raw.empty();
  }
};

auto bmp_rle(bytes_view data, Image& image, std::span<pixel const> palette, bool packed) -> bool {
  // Validate first, before a corrupt header can force allocation of a large surface.
  auto walk = [&](bool emit) {
    unsigned x{}, y{};
    auto     stream = data;
    while (stream.size() >= 2) {
      auto const count = stream[0], value = stream[1];
      stream = stream.subspan(2);
      if (!count && value == 1) return x != 0 || y != 0;
      if (y >= image.height) return false;
      if (!count && !value) {
        x = 0;
        ++y;
        continue;
      }
      if (!count && value == 2) {
        if (stream.size() < 2 || stream[0] >= image.width - x || stream[1] >= image.height - y) return false;
        x     += stream[0];
        y     += stream[1];
        stream = stream.subspan(2);
        continue;
      }
      unsigned const n       = count ? count : value;
      unsigned const size    = count ? 0 : packed ? (n + 1) / 2 : n;
      auto const     aligned = (size + 1u) & ~1u;
      if (n > image.width - x || aligned > stream.size()) return false;
      for (unsigned i{}; i < n; ++i) {
        auto const raw   = count ? value : stream[packed ? i / 2 : i];
        auto const index = packed ? (unsigned{raw} >> (i % 2 ? 0u : 4u)) & 15u : raw;
        if (index >= palette.size()) return false;
        if (emit) put(image, x, image.height - 1 - y, palette[index]);
        ++x;
      }
      stream = stream.subspan(aligned);
    }
    return false;
  };
  if (!walk(false)) return false;
  image.rgba.resize(4uz * image.width * image.height);
  // Skipped pixels (delta, early end of line or bitmap) use palette entry zero.
  for (std::size_t i{}; i < image.rgba.size(); i += 4) std::ranges::copy(palette.front(), image.rgba.data() + i);
  return walk(true);
}

auto bmp(bytes_view data, Image& image, unsigned stride) -> bool {
  auto const* p      = data.data();
  auto const  offset = le32(p + 10), dib = le32(p + 14), depth = le16(p + 28), kind = le32(p + 30);
  // bfSize is advisory. Bound all reads by the actual file and the DIB/pixel offsets.
  if (offset < 14uz + dib || offset > data.size()) return false;
  auto const pitch      = ((std::size_t{image.width} * depth + 31) / 32) * 4;
  bool const compressed = kind == 1 || kind == 2;
  if (!compressed && pitch > (data.size() - offset) / image.height) return false;
  if (depth <= 8) {
    auto const limit = 1u << depth;
    auto const count = le32(p + 46) ? le32(p + 46) : limit;
    if (count > limit || 14uz + dib + 4uz * count > offset) return false;
    std::vector<pixel> palette;
    palette.reserve(count);
    for (unsigned i{}; i < count; ++i) {
      auto const* entry = p + 14 + dib + i * 4uz;
      palette.push_back({entry[2], entry[1], entry[0], 255});
    }
    if (compressed) return bmp_rle(data.subspan(offset), image, palette, depth == 4);
    image.rgba.resize(4uz * image.width * image.height);
    for (unsigned y{}; y < image.height; ++y) {
      auto const* row = p + offset + pitch * y;
      for (unsigned x{}; x < image.width; ++x) {
        auto const bit   = x * depth;
        auto const index = (unsigned{row[bit / 8]} >> (8u - depth - bit % 8)) & (limit - 1);
        if (index >= count) return false;
        put(image, x, le32(p + 22) >> 31u ? y : image.height - y - 1, palette[index]);
      }
    }
    return true;
  }
  std::array<unsigned, 4> masks{0xff0000, 0xff00, 0xff, stride == 4 ? 0xff000000u : 0u};
  if (depth == 16) masks = {0x7c00, 0x03e0, 0x001f, 0};
  if (kind == 3) {
    if (offset < 66 || (dib != 40 && dib < 52)) return false;
    masks         = {le32(p + 54), le32(p + 58), le32(p + 62), dib >= 56 ? le32(p + 66) : 0u};
    unsigned used = depth == 32 ? 0u : ~((1u << depth) - 1);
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
      unsigned const word = stride == 4 ? le32(src) : stride == 2 ? le16(src) : le16(src) | (unsigned{src[2]} << 16u);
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
  if (stride == 4 && kind == 0 && !any_alpha)
    for (std::size_t i = 3; i < image.rgba.size(); i += 4) image.rgba[i] = 255;
  return true;
}

auto tga_color(byte const* src, unsigned depth, bool alpha) -> pixel {
  if (depth <= 16) {
    auto const word = le16(src);
    return {
      expand5((word >> 10u) & 31u),
      expand5((word >> 5u) & 31u),
      expand5(word & 31u),
      static_cast<byte>(depth == 16 && alpha && !(word & 0x8000u) ? 0 : 255)
    };
  }
  return {src[2], src[1], src[0], depth == 32 ? src[3] : byte{255}};
}

auto tga(bytes_view data, Image& image, unsigned stride) -> bool {
  auto const flags      = data[17];
  auto const count      = std::uint64_t{image.width} * image.height;
  bool const rle        = data[2] & 8u;
  bool const indexed    = data[1] == 1;
  bool const grayscale  = (data[2] & ~8u) == 3;
  auto const first      = le16(data.data() + 3);
  auto const entries    = indexed ? le16(data.data() + 5) : 0;
  auto const entry_size = (data[7] + 7uz) / 8;
  auto const start      = 18uz + data[0];
  auto       pos        = start + entries * entry_size;
  auto const minimum    = rle ? ((count + 127) / 128) * (stride + 1) : count * stride;
  if (pos > data.size() || minimum > data.size() - pos) return false;
  bool any_alpha{};
  image.rgba.resize(static_cast<std::size_t>(4u * count));
  for (unsigned i{}; i < count;) {
    if (pos >= data.size()) return false;
    unsigned const packet = rle ? data[pos++] : 0;
    auto const     n      = (packet & 127u) + 1;
    if (n > count - i) return false;
    pixel color{};
    for (unsigned j{}; j < n; ++j, ++i) {
      if (!j || !(packet & 128u)) {
        if (data.size() - pos < stride) return false;
        auto const* src = data.data() + pos;
        if (indexed) {
          auto const id = stride == 1 ? src[0] : le16(src);
          if (id < first || id - first >= entries) return false;
          color = tga_color(data.data() + start + (id - first) * entry_size, data[7], flags & 15u);
        } else if (grayscale) {
          color = {src[0], src[0], src[0], stride == 2 ? src[1] : byte{255}};
        } else color = tga_color(src, data[16], flags & 15u);
        if (color[3]) any_alpha = true;
        pos += stride;
      }
      auto const x = i % image.width, y = i / image.width;
      put(image, flags & 16u ? image.width - x - 1 : x, flags & 32u ? y : image.height - y - 1, color);
    }
  }
  if (!indexed && stride == 4 && !(flags & 15u) && !any_alpha)
    for (std::size_t i = 3; i < image.rgba.size(); i += 4) image.rgba[i] = 255;
  return true;
}

auto inspect(bytes_view data, Image* output) -> result<ImageInfo> {
  auto info = header(data, output);
  if (info && (!info->width || !info->height || std::uint64_t{info->width} * info->height > max_pixels)) return invalid;
  return info;
}
}  // namespace

auto dds_surface(std::span<std::byte const> bytes) -> result<Surface> {
  return surface({reinterpret_cast<byte const*>(bytes.data()), bytes.size()});
}

auto prepare_texture(std::span<std::byte const> bytes, bool keyed, DecodeDiagnostic* diagnostic) -> result<Image> {
  if (
    !keyed
    && bytes.size() >= legacy_size
    && std::ranges::equal(bytes.first(4), std::as_bytes(std::span{"DDS ", 4}))
    && (std::to_integer<unsigned>(bytes[80]) & four_cc)
  ) {
    auto const parsed = dds_surface(bytes);
    if (!parsed) {
      if (diagnostic) diagnostic->stage = "dds_invalid";
      return std::unexpected(parsed.error());
    }
    auto const& base = parsed->mip.front();
    return Image{
      .width          = base.width,
      .height         = base.height,
      .rgba           = {},
      .native_format  = parsed->format,
      .native_levels  = parsed->levels,
      .payload_offset = static_cast<unsigned>(base.slice_offset)
    };
  }
  auto result = decode(bytes, diagnostic);
  if (result) apply_color_key(*result, keyed);
  return result;
}

auto probe(std::span<std::byte const> bytes) -> result<ImageInfo> {
  return inspect({reinterpret_cast<byte const*>(bytes.data()), bytes.size()}, nullptr);
}

auto analyze_alpha(Image& image) noexcept -> void {
  auto& box{image.opaque_bounds};
  box                  = {};
  image.has_semi_alpha = image.opaque = image.analyzed = false;
  auto const count{std::uint64_t{image.width} * image.height};
  if (!count || count > max_pixels || image.rgba.size() != count * 4) return;
  image.analyzed = image.opaque = true;
  auto const* p{image.rgba.data()};
  for (std::uint32_t y{}; y < image.height; ++y) {
    auto left{image.width}, right{0u};
    for (std::uint32_t x{}; x < image.width; ++x, p += 4) {
      auto const alpha{p[3]};
      image.opaque &= alpha == 255;
      if (!alpha) continue;
      image.has_semi_alpha |= alpha != 255;
      left                  = std::ranges::min(left, x);
      right                 = x + 1;
    }
    if (!right) continue;
    if (!box.valid) box = {left, y, right, y + 1, true};
    else {
      box.min_x = std::ranges::min(box.min_x, left);
      box.max_x = std::ranges::max(box.max_x, right);
      box.max_y = y + 1;
    }
  }
}

auto premultiply_rgba(Image const& src) -> result<Image> {
  auto const count{std::uint64_t{src.width} * src.height};
  if (!count || count > max_pixels || src.rgba.size() != count * 4) return invalid;
  auto out{src};
  if (!out.analyzed) analyze_alpha(out);
  for (std::size_t i{}; i < out.rgba.size(); i += 4)
    for (unsigned c{}; c < 3; ++c) out.rgba[i + c] = static_cast<byte>((out.rgba[i + c] * out.rgba[i + 3] + 127) / 255);
  return out;
}

auto decode(std::span<std::byte const> bytes, DecodeDiagnostic* diagnostic) -> result<Image> {
  if (diagnostic) *diagnostic = {.stage = "header_invalid"};
  bytes_view data{reinterpret_cast<byte const*>(bytes.data()), bytes.size()};
  Image      image{};
  auto       info = inspect(data, &image);
  if (!info) return std::unexpected(info.error());
  auto const [format, w, h, channels] = *info;
  image.width                         = w;
  image.height                        = h;
  bool ok{true};
  if (diagnostic) diagnostic->stage = "pixel_data_invalid";
  switch (format) {
  case image_format::webp:
    image.rgba.resize(4uz * w * h);
    ok = WebPDecodeRGBAInto(data.data(), data.size(), image.rgba.data(), image.rgba.size(), static_cast<int>(4 * w))
      != nullptr;
    break;
  case image_format::png:
    ok = Png{.depth = data[24], .type = data[25], .channels = channels, .diagnostic = diagnostic}.decode(data, image);
    break;
  case image_format::bmp    : ok = bmp(data, image, channels); break;
  case image_format::tga    : ok = tga(data, image, channels); break;
  case image_format::dds_bc1:
  case image_format::dds_bc2:
  case image_format::dds_bc3:
    decode_blocks(data.subspan(surface(data)->mip.front().slice_offset), image, format);
    break;
  case image_format::dds_native: {
    auto const parsed  = surface(data);
    auto const f       = parsed->format;
    auto const payload = data.subspan(parsed->mip.front().slice_offset, parsed->mip.front().slice_size);
    if (f == Format::rgba8_unorm || f == Format::bgra8_unorm) {
      image.rgba.assign_range(payload);
      if (f == Format::bgra8_unorm)
        for (auto i = 0uz; i < payload.size(); i += 4) std::ranges::swap(image.rgba[i], image.rgba[i + 2]);
    } else if (f == Format::bc4 || f == Format::bc5) {
      // Each BC4 channel uses the BC3 alpha palette and 16 three-bit indices.
      auto const channel = [](byte const* p, unsigned n) -> byte {
        auto const a = unsigned{p[0]}, b = unsigned{p[1]};
        auto const bit   = n * 3;
        auto const start = std::ranges::min(bit / 8, 4u);
        auto const index = (le16(p + 2 + start) >> (bit - start * 8)) & 7u;
        if (index < 2) return p[index];
        if (a > b) return static_cast<byte>(((8 - index) * a + (index - 1) * b) / 7);
        if (index < 6) return static_cast<byte>(((6 - index) * a + (index - 1) * b) / 5);
        return index == 7 ? 255 : 0;
      };
      image.rgba.resize(4uz * w * h);
      for (unsigned y{}; y < h; ++y)
        for (unsigned x{}; x < w; ++x) {
          auto const* block = payload.data() + ((y / 4) * ((w + 3) / 4) + x / 4) * (f == Format::bc4 ? 8 : 16);
          auto const  n     = y % 4 * 4 + x % 4;
          put(
            image, x, y, {channel(block, n), static_cast<byte>(f == Format::bc5 ? channel(block + 8, n) : 0), 0, 255}
          );
        }
    } else return std::unexpected(error::unsupported_format);
    break;
  }
  case image_format::dds_rgb: dds_rgb(data, image, channels); break;
  case image_format::gif    :
  case image_format::jpeg   : break;
  }
  if (!ok) return invalid;
  if (diagnostic) *diagnostic = {};
  analyze_alpha(image);
  return image;
}

auto apply_color_key(Image& image, bool enabled) -> void {
  if (!enabled && image.analyzed) return;
  if (enabled)
    for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4)
      if (!image.rgba[i] && !image.rgba[i + 1] && !image.rgba[i + 2]) image.rgba[i + 3] = 0;
  analyze_alpha(image);
}

auto encode_bmp(Image const& image) -> result<std::vector<std::byte>> {
  auto const w = image.width, h = image.height;
  if (!w || !h || std::uint64_t{w} * h > max_pixels || image.rgba.size() != std::uint64_t{w} * h * 4) return invalid;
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

namespace {
auto encode_tga(Image const& image) -> result<std::vector<std::byte>> {
  auto const w = image.width, h = image.height;
  if (
    !w
    || !h
    || w > 65535u
    || h > 65535u
    || std::uint64_t{w} * h > max_pixels
    || image.rgba.size() != std::uint64_t{w} * h * 4
  )
    return invalid;
  std::vector<std::byte> out(18 + image.rgba.size());
  out[2]  = std::byte{2};
  out[12] = static_cast<std::byte>(w & 0xffu);
  out[13] = static_cast<std::byte>((w >> 8u) & 0xffu);
  out[14] = static_cast<std::byte>(h & 0xffu);
  out[15] = static_cast<std::byte>((h >> 8u) & 0xffu);
  out[16] = std::byte{32};
  out[17] = std::byte{0x28};
  for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
    out[18 + i + 0] = static_cast<std::byte>(image.rgba[i + 2]);
    out[18 + i + 1] = static_cast<std::byte>(image.rgba[i + 1]);
    out[18 + i + 2] = static_cast<std::byte>(image.rgba[i + 0]);
    out[18 + i + 3] = static_cast<std::byte>(image.rgba[i + 3]);
  }
  return out;
}

auto encode_dds(Image const& image) -> result<std::vector<std::byte>> {
  auto const w = image.width, h = image.height;
  if (!w || !h || std::uint64_t{w} * h > max_pixels || image.rgba.size() != std::uint64_t{w} * h * 4) return invalid;
  std::vector<std::byte> out(128 + image.rgba.size());
  auto                   put = [&](std::size_t offset, std::uint32_t value) {
    for (unsigned n = 0; n < 4; ++n) out[offset + n] = static_cast<std::byte>((value >> (8u * n)) & 0xffu);
  };
  put(0, 0x20534444u);
  put(4, 124u);
  put(8, 0x0000100fu);
  put(12, h);
  put(16, w);
  put(20, w * 4u);
  put(76, 32u);
  put(80, 0x00000041u);
  put(88, 32u);
  put(92, 0x00ff0000u);
  put(96, 0x0000ff00u);
  put(100, 0x000000ffu);
  put(104, 0xff000000u);
  put(108, 0x00001000u);
  for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
    out[128 + i + 0] = static_cast<std::byte>(image.rgba[i + 2]);
    out[128 + i + 1] = static_cast<std::byte>(image.rgba[i + 1]);
    out[128 + i + 2] = static_cast<std::byte>(image.rgba[i + 0]);
    out[128 + i + 3] = static_cast<std::byte>(image.rgba[i + 3]);
  }
  return out;
}

auto encode_ppm(Image const& image) -> result<std::vector<std::byte>> {
  auto const w = image.width, h = image.height;
  if (!w || !h || std::uint64_t{w} * h > max_pixels || image.rgba.size() != std::uint64_t{w} * h * 4) return invalid;
  auto const             header = std::format("P6\n{} {}\n255\n", w, h);
  std::vector<std::byte> out(header.size() + std::size_t{w} * h * 3);
  std::ranges::copy(std::as_bytes(std::span(header)), out.begin());
  auto dst = header.size();
  for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
    out[dst++] = static_cast<std::byte>(image.rgba[i + 0]);
    out[dst++] = static_cast<std::byte>(image.rgba[i + 1]);
    out[dst++] = static_cast<std::byte>(image.rgba[i + 2]);
  }
  return out;
}
}  // namespace

auto encode_image(Image const& image, int format) -> result<std::vector<std::byte>> {
  switch (format) {
  case 0 : return encode_bmp(image);
  case 1 : return encode_media(image, image_format::jpeg);
  case 2 : return encode_tga(image);
  case 3 : return encode_media(image, image_format::png);
  case 4 : return encode_dds(image);
  case 5 : return encode_ppm(image);
  default: return invalid;
  }
}

// One texel of padding for alpha-only compositing. Never apply to shared sprite
// uploads: ADD_RGB also displays the RGB of fully transparent texels.
auto dilate_alpha_edges(Image& image) -> void {
  if (
    !image.width
    || !image.height
    || std::uint64_t{image.width} * image.height > max_pixels
    || image.rgba.size() != 4ull * image.width * image.height
  )
    return;
  for (unsigned y = 0; y < image.height; ++y)
    for (unsigned x = 0; x < image.width; ++x) {
      auto* dst = image.rgba.data() + 4uz * (y * image.width + x);
      if (dst[3]) continue;
      unsigned                count{};
      std::array<unsigned, 3> sum{};
      for (auto j = y ? y - 1 : 0; j <= std::ranges::min(y + 1, image.height - 1); ++j)
        for (auto i = x ? x - 1 : 0; i <= std::ranges::min(x + 1, image.width - 1); ++i) {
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
