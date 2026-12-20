#include <cstdio>
#include <cstdlib>
#include <directx/GraphicsSession.hpp>
import std;
import dnc.engine.graphics;
import dnc.engine.image;
import dnc.engine.platform;

namespace {
auto check(bool ok, std::source_location loc = std::source_location::current()) -> void {
  if (!ok) {
    std::fprintf(stderr, "residency failed at %u\n", loc.line());
    std::exit(1);
  }
}

auto make_image(std::uint8_t channel) {
  std::shared_ptr<directx::GpuImage> image = std::make_unique<directx::GpuImage>();
  image->pixels = {64, 64, std::vector<std::uint8_t>(64 * 64 * 4, channel)};
  auto encoded  = engine::image::encode_bmp(image->pixels);
  check(bool(encoded));
  image->encoded = std::move(*encoded);
  return image;
}
}  // namespace

auto check_residency() -> void {
  {
    directx::GraphicsSession session;
    session.device = {.width = 64, .height = 64, .prefer_warp = true};
    session.width = session.height = 64;
    session.start();
    auto       a = make_image(1), b = make_image(2);
    auto const h = session.resolve(a);
    check(h.generation && session.resolve(b).generation && !a->pixels.rgba.capacity());
    check(session.resolve(a) == h);
    a.reset();
    b.reset();
    session.cache_limit = 64 * 64 * 4;
    session.collect();
    while (session.drain_retired_step()) {}
    check(session.images.size() == 1 && session.images.front()->handle == h);
    auto reused = make_image(1);
    check(session.resolve(reused) == h && !reused->pixels.rgba.capacity());
    check(session.resolve(reused, true).generation && !reused->pixels.rgba.capacity());
    session.start();
    check(session.resolve(reused).generation && !reused->pixels.rgba.capacity());
    for (std::uint8_t i = 2; i < 34; ++i) check(session.resolve(make_image(i)).generation != 0);
    session.scene(2);
    session.collect();
    check(session.images.size() == 33);
    engine::platform::FramePacer pacer;
    auto const                   deadline = pacer.now_ns() + 100'000'000;
    unsigned                     steps{};
    pacer.run_slack_maintenance(deadline, 1'000'000, [&] {
      auto const before = session.images.size();
      auto const more   = session.drain_retired_step();
      check(session.images.size() + 1 >= before);
      ++steps;
      return more;
    });
    check(steps >= 32 && session.images.size() == 1 && session.resolve(reused).generation);
    {
      std::shared_ptr<directx::GpuImage> glyph_img = std::make_unique<directx::GpuImage>();
      glyph_img->glyph = true;
      glyph_img->page  = std::make_unique<std::vector<std::uint8_t>>(session.atlas.side() * session.atlas.side(), 128);
      auto const h1    = session.resolve(glyph_img);
      check(h1.generation != 0 && session.old_pages.size() == 1 && session.stale_maps.empty());
      session.collect();
      while (session.drain_retired_step()) {}
      check(session.old_pages.size() == 1 && session.resolve(glyph_img) == h1);
      glyph_img.reset();
      session.collect();
      check(session.old_pages.empty() && !session.stale_maps.empty());
      while (session.drain_retired_step()) {}
      check(session.stale_maps.empty());
    }
    check(!session.resolve(std::make_unique<directx::GpuImage>()).generation);
    std::printf("residency: LRU, restore, mip, 32 expired and 1 pinned, slack steps=%u\n", steps);
  }
}
