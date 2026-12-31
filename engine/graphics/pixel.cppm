export module dnc.engine.graphics.pixel;
import std;

namespace ranges = std::ranges;

export namespace engine::graphics {
enum class pixel_format : std::uint8_t {
  rgba8_unorm,
  bgra8_unorm,
  r8_unorm,
  d24_unorm_s8_uint,
  rgba16_float,
  rgb10a2_unorm,
  bc1,
  bc1_srgb,
  bc2,
  bc2_srgb,
  bc3,
  bc3_srgb,
  bc4,
  bc5,
  bc6h_unsigned,
  bc6h_signed,
  bc7,
  bc7_srgb
};

// 16384 is the D3D feature level 11 limit, including level zero.
inline constexpr unsigned max_texture_dimension{16384};
inline constexpr auto     max_texture_levels = std::bit_width(max_texture_dimension);

struct MipLevel {
  unsigned    width{}, height{}, row_pitch{};
  std::size_t slice_offset{}, slice_size{};
};

[[nodiscard]] constexpr auto compressed(pixel_format f) noexcept -> bool {
  return f >= pixel_format::bc1 && f <= pixel_format::bc7_srgb;
}

// DDS and GPU copy regions use tightly packed 4x4 BC blocks, even in the mip tail.
[[nodiscard]] constexpr auto mip_layout(pixel_format f, unsigned w, unsigned h, std::size_t offset = 0) noexcept
  -> MipLevel {
  using enum pixel_format;
  auto const small  = f == bc1 || f == bc1_srgb || f == bc4;
  auto const stride = f == r8_unorm ? 1u : f == rgba16_float ? 8u : 4u;
  auto const pitch  = compressed(f) ? ((w + 3) / 4) * (small ? 8u : 16u) : w * stride;
  auto const rows   = compressed(f) ? (h + 3) / 4 : h;
  return {w, h, pitch, offset, std::size_t{pitch} * rows};
}

[[nodiscard]] constexpr auto
valid_chain(pixel_format f, unsigned w, unsigned h, unsigned levels, std::size_t bytes, bool generate = false) noexcept
  -> bool {
  if (
    !w
    || !h
    || w > max_texture_dimension
    || h > max_texture_dimension
    || !levels
    || std::cmp_greater(levels, std::bit_width(ranges::max(w, h)))
  )
    return false;
  if (generate && (levels != 1 || compressed(f) || f == pixel_format::rgba16_float)) return false;
  for (unsigned i{}; i < levels; ++i) {
    auto const level = mip_layout(f, w, h);
    if (level.slice_size > bytes) return false;
    bytes -= level.slice_size;
    w      = ranges::max(1u, w / 2);
    h      = ranges::max(1u, h / 2);
  }
  return !bytes;
}
}  // namespace engine::graphics
