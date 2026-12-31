export module dnc.test.texture;
import std;
import dnc.engine.graphics;
import dnc.engine.core.type;
import dnc.engine.asset.image;

namespace ranges = std::ranges;

export namespace media {
using namespace engine::graphics;

[[nodiscard]] auto sample(auto& gpu, TextureHandle texture, unsigned side = 4) -> std::array<unsigned, 4> {
  auto target = gpu.create_render_target(side, side);
  if (!target) return {};
  auto const     s     = static_cast<float>(side);
  constexpr auto white = 0xffffffffu;
  Vertex2d const a{0, 0, 0, 0, 0, white}, b{s, 0, 0, 1, 0, white}, c{0, s, 0, 0, 1, white}, d{s, s, 0, 1, 1, white};
  RenderPass     pass{*target};
  pass.draws.push_back({
    {a, b, c, c, b, d},
    texture, blend_mode::opaque
  });
  pass.draws.back().sampler = sampler_mode::point_clamp;
  unsigned                  w{}, h{};
  std::vector<std::uint8_t> out;
  if (
    !gpu.submit({{pass}})
    || !gpu.readback_rgba(*target, w, h, out)
    || !gpu.destroy_render_target(*target)
    || w != side
    || h != side
  )
    return {};
  auto const offset = 4uz * ((h / 2) * w + w / 2);
  return {out[offset], out[offset + 1], out[offset + 2], out[offset + 3]};
}

[[nodiscard]] auto blocks(auto& gpu) -> bool {
  using enum pixel_format;
  unsigned checked{};
  for (auto f: {bc1, bc2, bc3, bc4, bc5, bc6h_unsigned, bc6h_signed, bc7, bc7_srgb}) {
    auto const             bytes = mip_layout(f, 4, 4).slice_size;
    std::vector<std::byte> payload(3 * bytes);
    // One block per level, 4x4 down to 1x1. White BC7 mode 6, black BC6H mode 1.
    for (auto i = 0uz; i < 3; ++i) {
      auto* p = payload.data() + i * bytes;
      if (f == bc7 || f == bc7_srgb) {
        p[0] = std::byte{0xc0};
        ranges::fill_n(p + 1, 7, std::byte{255});
        p[8] = std::byte{1};
      } else if (f == bc4 || f == bc5) {
        p[0] = std::byte{255};
        if (f == bc5) p[8] = std::byte{255};
      } else if (f != bc6h_unsigned && f != bc6h_signed) {
        if (f == bc2 || f == bc3) {
          if (f == bc2) ranges::fill_n(p, 8, std::byte{255});
          else p[0] = std::byte{255};
          p += 8;
        }
        p[1] = std::byte{0xf8};
      }
    }
    auto texture = gpu.create_texture(4, 4, f, payload, {.levels = 3});
    if (!gpu.supports_texture(f)) {
      if (texture || texture.error() != engine::error::unsupported_format) return false;
      std::println("BC format {} unsupported", static_cast<unsigned>(f));
      continue;
    }
    if (!texture) return false;
    auto const got      = sample(gpu, *texture);
    auto const expected = std::array<unsigned, 4>{
      f == bc6h_signed || f == bc6h_unsigned ? 0u : 255u,
      f == bc5 || f == bc7 || f == bc7_srgb ? 255u : 0u,
      f == bc7 || f == bc7_srgb ? 255u : 0u,
      255u
    };
    std::println("BC format {} sampled {} {} {} {}", static_cast<unsigned>(f), got[0], got[1], got[2], got[3]);
    if (got != expected || !gpu.destroy_texture(*texture)) return false;
    ++checked;
  }
  auto const errors = gpu.telemetry().debug_error_count;
  std::println(
    "BC sampled={} debug_error_count={} debug_layer={}", checked, errors, gpu.telemetry().debug_layer_active
  );
  return !errors && gpu.wait_idle().has_value();
}
}  // namespace media
