#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <source_location>
#include <span>
#include <string_view>
#include <vector>
#include <zlib.h>
import dnh.engine.core.types;
import dnh.engine.math;
import dnh.engine.image;
import dnh.engine.graphics;

namespace {
using namespace engine;
using namespace engine::graphics;
using namespace engine::math;
static_assert(render_backend<D3d12Backend>);
static_assert(blend_spec(blend_mode::alpha).source == blend_factor::src_alpha);
static_assert(blend_spec(blend_mode::subtract).operation == blend_operation::reverse_subtract);
constexpr auto transform = mul(translation(2, 3, 4), scale(3, 2, 1));
static_assert(mul(identity(), transform) == transform && mul(transform, identity()) == transform);
static_assert(mul(Vec4{1, 1, 1, 1}, transform) == Vec4{9, 8, 5, 1});
constexpr auto projection = ortho_off_center_lh(0, 640, 480, 0, 0, 1);
static_assert(mul(Vec4{0, 0, 0, 1}, projection) == Vec4{-1, 1, 0, 1});
static_assert(mul(Vec4{640, 480, 1, 1}, projection) == Vec4{1, -1, 1, 1});
static_assert(Color::from_argb_u32(0x80402010).to_rgba8() == rgba8{64, 32, 16, 128});
static_assert(Color::from_rgba8({64, 32, 16, 128}).to_argb_u32() == 0x80402010);
static_assert(normalize(Vec3{}) == Vec3{} && normalize(Vec2{0, 2}) == Vec2{0, 1});
static_assert(look_at_lh({}, {0, 0, 1}, {0, 1, 0}) == identity());
static_assert(rotation_y(0) == identity() && rotation_z(to_radians(90)).m[0][1] == 1);
using byte_buffer = std::vector<std::uint8_t>;

auto check(bool ok, std::source_location loc = std::source_location::current()) -> void {
  if (!ok) {
    std::fprintf(stderr, "FAILED line %u\n", loc.line());
    std::exit(1);
  }
}

auto rectangle(
  float         left,
  float         top,
  float         right,
  float         bottom,
  std::uint32_t color,
  TextureHandle texture = {},
  blend_mode    blend   = {}
) -> Draw2d {
  Vertex2d const a{left, top, 0, 0, 0, color}, b{right, top, 0, 1, 0, color}, c{left, bottom, 0, 0, 1, color},
    d{right, bottom, 0, 1, 1, color};
  return {
    {a, b, c, c, b, d},
    texture, blend
  };
}

auto warp() -> void {
  Renderer<D3d12Backend> r;
  auto const             init = r.initialize({.prefer_warp = true, .enable_debug_layer = true});
  auto                   info = r.telemetry();
  std::printf(
    "WARP adapter=%s is_warp=%d debug_layer=%d hr=0x%08x\n",
    info.adapter_name.c_str(),
    info.is_warp,
    info.debug_layer_active,
    static_cast<unsigned>(info.last_hresult)
  );
  check(init && info.is_warp && !info.adapter_name.empty());
  check(!r.initialize({}) && !r.create_render_target(0, 1));
  auto a = r.create_render_target(16, 16), b = r.create_render_target(16, 16);
  check(a && b);
  auto verify = [&](RenderTargetHandle target, auto expected) {
    unsigned    w{}, h{};
    byte_buffer out;
    check(r.readback_rgba(target, w, h, out) && w == 16 && h == 16 && out.size() == 1024);
    for (unsigned y = 0; y < h; ++y)
      for (unsigned x = 0; x < w; ++x) {
        auto const  p = expected(x, y);
        auto const* v = out.data() + 4 * (y * w + x);
        if (!std::equal(p.begin(), p.end(), v)) {
          std::fprintf(
            stderr,
            "(%u,%u) got %u %u %u %u expected %u %u %u %u\n",
            x,
            y,
            v[0],
            v[1],
            v[2],
            v[3],
            p[0],
            p[1],
            p[2],
            p[3]
          );
          std::exit(1);
        }
      }
  };
  constexpr rgba8 clear{17, 56, 123, 204}, red{255, 0, 0, 255}, blue{0, 0, 255, 255};
  RenderPass      pass{*a, {Color::from_rgba8(clear)}, {}};
  check(r.submit({{pass}}) && r.present());
  verify(*a, [&](unsigned, unsigned) { return clear; });
  auto const inside  = [](unsigned x, unsigned y) { return x >= 2 && x < 11 && y >= 3 && y < 14; };
  pass.clear.enabled = false;
  pass.draws         = {rectangle(2, 3, 11, 14, 0xffff0000)};
  check(r.submit({{pass}}) && r.present());
  verify(*a, [&](unsigned x, unsigned y) { return inside(x, y) ? red : clear; });
  std::array<rgba8, 16> board{};
  for (unsigned i = 0; i < 16; ++i) board[i] = ((i / 4 + i) % 2) ? red : blue;
  auto texture = r.create_texture(4, 4, pixel_format::rgba8_unorm, std::as_bytes(std::span(board)));
  check(texture.has_value());
  pass.draws = {rectangle(0, 0, 16, 16, 0xffffffff, *texture)};
  check(r.submit({{pass}}) && r.present());
  verify(*a, [&](unsigned x, unsigned y) { return board[(y / 4) * 4 + x / 4]; });
  auto view = r.render_target_texture(*a);
  check(view && !r.destroy_texture(*view));
  pass.clear = {};
  pass.draws = {rectangle(2, 3, 11, 14, 0xffff0000)};
  RenderPass composite{*b, {Color::from_rgba8(blue)}, {rectangle(0, 0, 16, 16, 0x80ffffff, *view, blend_mode::alpha)}};
  check(
    r.submit({
      {pass, composite}
  })
    && r.present()
  );
  verify(*b, [&](unsigned x, unsigned y) { return inside(x, y) ? rgba8{128, 0, 127, 255} : blue; });
  for (auto mode: {blend_mode::add_rgb, blend_mode::add_argb}) {
    composite.draws = {rectangle(0, 0, 16, 16, 0x80ff0000, {}, mode)};
    check(r.submit({{composite}}).has_value());
    verify(*b, [&](unsigned, unsigned) {
      return mode == blend_mode::add_rgb ? rgba8{255, 0, 255, 255} : rgba8{128, 0, 255, 255};
    });
  }
  std::puts("WARP pixels=6x256 clear rectangle checkerboard rt_alpha add_rgb add_argb exact");
  check(r.destroy_texture(*texture) && r.destroy_render_target(*a) && r.destroy_render_target(*b));
  check(!r.destroy_texture(*texture) && !r.render_target_texture(*a) && !r.submit({{pass}}));
  check(r.wait_for_frame() && r.telemetry().pending_retirements == 3);
  check(r.drain_retired_step() && r.telemetry().pending_retirements == 2);
  while (r.drain_retired_step()) {}
  check(r.telemetry().retired_resources == 3);
  for (int i = 0; i < 6; ++i) {
    auto t    = r.create_texture(4, 4, pixel_format::rgba8_unorm, std::as_bytes(std::span(board)));
    auto dest = r.create_render_target(16, 16);
    check(t && dest && *t != *texture && !r.destroy_texture(*texture));
    RenderPass sample{*dest, {}, {rectangle(0, 0, 16, 16, 0xffffffff, *t)}};
    check(r.submit({{sample}}) && r.destroy_texture(*t) && r.destroy_render_target(*dest));
  }
  check(r.wait_for_frame().has_value());
  while (r.drain_retired_step()) {}
  info = r.telemetry();
  std::printf(
    "WARP frames=%llu retired_resources=%llu pending_retirements=%llu debug_error_count=%llu removed=%d hr=0x%08x\n",
    info.frames_presented,
    info.retired_resources,
    info.pending_retirements,
    info.debug_error_count,
    info.device_removed,
    static_cast<unsigned>(info.last_hresult)
  );
  check(
    info.pending_retirements == 0
    && info.retired_resources == 15
    && !info.device_removed
    && info.debug_error_count == 0
    && info.frames_presented == 4
    && info.present_p99_ns > 0
  );
}

auto bytes(byte_buffer const& data) -> std::span<std::byte const> { return std::as_bytes(std::span(data)); }

auto append(byte_buffer& data, unsigned n) -> void {
  for (int shift = 24; shift >= 0; shift -= 8) data.push_back(static_cast<std::uint8_t>(n >> shift));
}

auto chunk(byte_buffer& data, std::string_view tag, byte_buffer const& payload) -> void {
  append(data, static_cast<unsigned>(payload.size()));
  auto const start = data.size();
  data.insert(data.end(), tag.begin(), tag.end());
  data.insert(data.end(), payload.begin(), payload.end());
  append(data, crc32_z(0, data.data() + start, data.size() - start));
}

auto
png(byte_buffer const& header, byte_buffer const& rows, byte_buffer const& palette = {}, byte_buffer const& alpha = {})
  -> byte_buffer {
  byte_buffer data{137, 80, 78, 71, 13, 10, 26, 10};
  chunk(data, "IHDR", header);
  if (!palette.empty()) chunk(data, "PLTE", palette);
  if (!alpha.empty()) chunk(data, "tRNS", alpha);
  auto const n = static_cast<uLong>(rows.size());
  // A single final, uncompressed DEFLATE block needs only the repository's inflate-only zlib.
  check(n <= 65535);
  byte_buffer encoded{
    0x78,
    1,
    1,
    static_cast<std::uint8_t>(n),
    static_cast<std::uint8_t>(n >> 8),
    static_cast<std::uint8_t>(~n),
    static_cast<std::uint8_t>(~n >> 8)
  };
  encoded.insert(encoded.end(), rows.begin(), rows.end());
  append(encoded, adler32(1, rows.data(), n));
  chunk(data, "IDAT", {encoded.begin(), encoded.begin() + 2});
  chunk(data, "IDAT", {encoded.begin() + 2, encoded.end()});
  chunk(data, "IEND", {});
  return data;
}

auto images() -> void {
  using namespace engine::image;
  auto const expect = [](byte_buffer const& data, image_format format, byte_buffer const& pixels) {
    auto info  = probe(bytes(data));
    auto image = decode(bytes(data));
    check(
      info
      && info->format == format
      && image
      && image->width == info->width
      && image->height == info->height
      && image->rgba == pixels
    );
    check(!decode(bytes(data).first(data.size() - 1)));
  };
  // Two different RGBA pixels per row. Filters 0..4 encode the same row.
  byte_buffer       header{0, 0, 0, 2, 0, 0, 0, 5, 8, 6, 0, 0, 0};
  byte_buffer const raw{0, 10, 20, 30, 255, 40, 50, 60, 0,   1,  10, 20, 30,  255, 30, 30, 30, 1, 2, 0, 0, 0, 0,
                        0, 0,  0,  0,  3,   5,  10, 15, 128, 15, 15, 15, 129, 4,   0,  0,  0,  0, 0, 0, 0, 0};
  auto              data = png(header, raw);
  byte_buffer       expected;
  for (int i = 0; i < 5; ++i) expected.insert(expected.end(), {10, 20, 30, 255, 40, 50, 60, 0});
  expect(data, image_format::png, expected);
  auto image = decode(bytes(data));
  dilate_alpha_edges(*image);
  for (std::size_t i = 0; i < expected.size(); i += 8)
    check(image->rgba[i + 4] == 10 && image->rgba[i + 5] == 20 && image->rgba[i + 6] == 30 && !image->rgba[i + 7]);
  data.back() ^= 1;
  check(!decode(bytes(data)));
  auto invalid_filter    = raw;
  invalid_filter.front() = 5;
  check(!decode(bytes(png(header, invalid_filter))));
  check(!decode(bytes(png(header, {0, 1, 2, 3}))));
  check(!decode(bytes(png({0, 0, 0, 1, 0, 0, 0, 1, 8, 3, 0, 0, 0}, {0, 1}, {1, 2, 3}))));
  check(!decode(bytes(png({255, 255, 255, 255, 0, 0, 0, 1, 8, 6, 0, 0, 0}, {0, 1, 2, 3, 4}))));
  expect(
    png({0, 0, 0, 2, 0, 0, 0, 1, 16, 0, 0, 0, 0}, {0, 17, 1, 17, 2}, {}, {17, 2}),
    image_format::png,
    {17, 17, 17, 255, 17, 17, 17, 0}
  );
  expect(png({0, 0, 0, 1, 0, 0, 0, 1, 16, 2, 0, 0, 0}, {0, 1, 2, 3, 4, 5, 6}), image_format::png, {1, 3, 5, 255});
  expect(png({0, 0, 0, 1, 0, 0, 0, 1, 16, 4, 0, 0, 0}, {0, 7, 8, 9, 10}), image_format::png, {7, 7, 7, 9});
  expect(png({0, 0, 0, 1, 0, 0, 0, 1, 16, 6, 0, 0, 0}, {0, 1, 2, 3, 4, 5, 6, 7, 8}), image_format::png, {1, 3, 5, 7});
  // 8x8 Adam7. Every pass contains a distinct palette index.
  byte_buffer indices, palette, alpha;
  for (std::uint8_t i = 0; i < 7; ++i) {
    palette.insert(palette.end(), {i, 0, 0});
    alpha.push_back(static_cast<std::uint8_t>(255 - i));
    constexpr int widths[]{1, 1, 2, 2, 4, 4, 8}, heights[]{1, 1, 1, 2, 2, 4, 4};
    for (int j = 0; j < heights[i]; ++j) {
      indices.push_back(0);
      indices.insert(indices.end(), static_cast<unsigned>(widths[i]), i);
    }
  }
  expected.clear();
  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 8; ++x) {
      auto const i = static_cast<std::uint8_t>(y % 2 ? 6 : x % 2 ? 5 : y % 4 ? 4 : x % 4 ? 3 : y ? 2 : x ? 1 : 0);
      expected.insert(expected.end(), {i, 0, 0, alpha[i]});
    }
  expect(png({0, 0, 0, 8, 0, 0, 0, 8, 8, 3, 0, 0, 1}, indices, palette, alpha), image_format::png, expected);
  expect(
    png({0, 0, 0, 2, 0, 0, 0, 1, 1, 3, 0, 0, 0}, {0, 64}, {1, 2, 3, 4, 5, 6}),
    image_format::png,
    {1, 2, 3, 255, 4, 5, 6, 255}
  );
  byte_buffer bmp(54);
  bmp[0]  = 'B';
  bmp[1]  = 'M';
  bmp[10] = 54;
  bmp[14] = 40;
  bmp[18] = 1;
  bmp[22] = 2;
  bmp[26] = 1;
  bmp[28] = 24;
  bmp.insert(bmp.end(), {3, 2, 1, 0, 6, 5, 4, 0});
  expect(bmp, image_format::bmp, {4, 5, 6, 255, 1, 2, 3, 255});
  bmp.resize(54);
  bmp[10] = 66;
  bmp[22] = 254;
  bmp[23] = bmp[24] = bmp[25] = 255;
  bmp[28]                     = 32;
  bmp[30]                     = 3;
  bmp.insert(bmp.end(), {255, 0, 0, 0, 0, 255, 0, 0, 0, 0, 255, 0, 1, 2, 3, 0, 4, 5, 6, 0});
  expect(bmp, image_format::bmp, {1, 2, 3, 255, 4, 5, 6, 255});
  bmp[54] = 0;
  check(!decode(bytes(bmp)));
  byte_buffer tga(18);
  tga[2]  = 2;
  tga[12] = 1;
  tga[14] = 2;
  tga[16] = 24;
  tga.insert(tga.end(), {1, 2, 3, 4, 5, 6});
  expect(tga, image_format::tga, {6, 5, 4, 255, 3, 2, 1, 255});
  tga.resize(18);
  tga[2]  = 10;
  tga[16] = 32;
  tga[17] = 40;
  tga.insert(tga.end(), {129, 1, 2, 3, 4});
  expect(tga, image_format::tga, {3, 2, 1, 4, 3, 2, 1, 4});
  tga[18] = 130;
  check(!decode(bytes(tga)));
  std::puts("Image PNG filters=5 Adam7 palette tRNS 16bit dilation BMP TGA RLE invalid-input checks passed");
}
}  // namespace

auto main() -> int {
  images();
  warp();
}
