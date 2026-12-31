#include <cstdlib>
import dnc.engine.session.render_session;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.graphics;
import dnc.engine.asset.image;
import dnc.engine.platform;
import dnc.engine.session.preload;
import dnc.engine.session.content;
import dnc.engine.core.job;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;
namespace ranges = std::ranges;

namespace {
auto check(bool ok, std::source_location loc = std::source_location::current()) -> void {
  if (!ok) {
    std::print(std::cerr, "residency failed at {:d}\n", loc.line());
    std::terminate();
  }
}

auto const hooks = [] {
  engine::session::RenderHooks result;
  result.failure.emplace([](std::string const&) { check(false); });
  return result;
}();

auto gpu_fallback() -> void {
  using enum engine::graphics::gpu_preference;
  std::vector<std::string> warnings;
  auto                     capture = hooks;
  capture.message.emplace([&](std::string const& message, bool warning) {
    if (warning) warnings.push_back(message);
  });
  engine::runtime::GraphicsHost session(capture);
  session.width = session.height = 64;
  session.device                 = {.width = 64, .height = 64, .prefer_warp = true, .prewarm = false};
  session.request.name           = "d3d11";
  for (auto gpu: {automatic, high_performance, integrated}) {
    warnings.clear();
    session.device.gpu = session.request.gpu = gpu;
    check(session.start() && session.request.gpu == gpu);
    if (gpu == automatic) check(warnings.empty());
    else {
      auto requested = gpu == integrated ? "integrated" : "high_performance";
      check(warnings.size() == 1 && warnings.front() == std::format("GPU {} unavailable, using CPU", requested));
    }
  }
}

auto make_image(std::uint8_t channel) {
  std::shared_ptr<engine::preload::GpuImage> image = std::make_unique<engine::preload::GpuImage>();
  image->pixels                                    = {64, 64, std::vector<std::uint8_t>(64 * 64 * 4, channel)};
  auto encoded                                     = engine::image::encode_bmp(image->pixels);
  check(static_cast<bool>(encoded));
  image->encoded = std::move(*encoded);
  return image;
}

auto failed_registration() -> void {
  int                          errors{};
  engine::session::RenderHooks reports;
  reports.failure.emplace([&](std::string const& message) {
    check(message.contains("GPU resource allocation failed"));
    ++errors;
  });
  engine::runtime::GraphicsHost host{reports};
  host.width = host.height = 64;
  host.device              = {.width = 64, .height = 64, .prefer_warp = true, .prewarm = false};
  host.request.name        = "d3d11";
  check(host.start());
  auto img = make_image(55);
  img->pixels.rgba.pop_back();
  std::shared_ptr<engine::preload::GpuEffect> effect   = std::make_unique<engine::preload::GpuEffect>();
  auto const                                  bytes    = host.resident_;
  auto const                                  uploaded = host.uploaded_;
  for (int i{}; i < 2; ++i) {
    check(!host.resolve(img).generation && !host.resolve(effect).generation);
    check(host.images.empty() && host.effects.empty());
    check(host.resident_ == bytes && host.uploaded_ == uploaded && img->cost == 0);
  }
  check(errors == 4 && img->pixels.rgba.size() == 64 * 64 * 4 - 1);
  img->pixels.rgba.push_back(55);
  check(host.resolve(img).generation && host.images.size() == 1 && img->pixels.rgba.empty());
}

auto warmup_cancel_race() -> void {
  engine::content::Catalog catalog;
  engine::vfs::FileSystem  vfs;
  engine::jobs::JobSystem  jobs;
  check(static_cast<bool>(jobs.start({2})));
  engine::preload::Residency session;
  auto                       image = make_image(1);
  check(static_cast<bool>(session.warmup.start({}, jobs, catalog, vfs, "")));
  image->ticket   = catalog.ticket();
  image->queue_id = 1;
  check(session.warmup.valid(image->ticket, image->queue_id));
  session.warmup.cancel();
  check(static_cast<bool>(session.warmup.start({}, jobs, catalog, vfs, "")));
  check(!session.warmup.valid(image->ticket, image->queue_id));
  std::barrier  gate(2);
  constexpr int rounds = 128;
  std::jthread  reader([&] {
    for (int i = 0; i < rounds; ++i) {
      {
        std::lock_guard lock(session.published_mutex);
        session.published["stale.bmp"] = image;
      }
      gate.arrive_and_wait();
      check(!session.find_preloaded("stale.bmp", image->encoded));
      gate.arrive_and_wait();
    }
  });
  for (int i = 0; i < rounds; ++i) {
    gate.arrive_and_wait();
    session.warmup.cancel();
    if (i % 2) catalog.change([] { return true; });
    check(static_cast<bool>(session.warmup.start({}, jobs, catalog, vfs, "")));
    gate.arrive_and_wait();
  }
  reader.join();
  jobs.stop();
}

// Recreate the device through the same session entry as the loss handler.
// Each committed texture must be restorable after its CPU pixels were discarded.
auto restore_batch(std::string const& backend) -> void {
  namespace gfx = engine::graphics;
  if (backend == "vulkan" && !gfx::VulkanBackend::probe({})) return;
  engine::content::Catalog catalog;
  engine::vfs::FileSystem  vfs;
  engine::jobs::JobSystem  jobs;
  check(static_cast<bool>(jobs.start({2})));
  engine::runtime::GraphicsHost session(hooks);
  session.width = session.height = 64;
  session.device                 = {.width = 64, .height = 64, .prefer_warp = backend != "vulkan", .prewarm = false};
  session.request.name           = backend;
  session.request.strict         = true;
  check(session.start());
  auto const root =
    fs::temp_directory_path() / ("dnc_warm_" + std::to_string(chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(root);
  engine::preload::PreloadManifest manifest;
  manifest.fonts.push_back({"Score 001122", {}});
  auto const count = backend == "d3d11" ? 132u : 4u;
  for (unsigned i = 0; i < count; ++i) {
    auto path   = (root / (std::to_string(i) + (i ? ".bmp" : ".BmP"))).generic_wstring();
    auto pixels = make_image(static_cast<std::uint8_t>(i + 1));
    check(engine::vfs::write_file_atomic(engine::io::utf8_path(path), pixels->encoded));
    manifest.textures.push_back(engine::io::utf8_path(path));
  }
  check(static_cast<bool>(session.warmup.start(manifest, jobs, catalog, vfs, "")));
  for (int i = 0; i < 5000 && session.warmup.pending(); ++i) std::this_thread::sleep_for(chrono::milliseconds(1));
  check(!session.warmup.pending());
  session.scene(1);
  check(session.images.empty());
  for (unsigned i{}; i < (count + 3) / 4; ++i) {
    session.begin_slack();
    check(!session.slack_step(100));
    check(session.slack_step(8'000'000));
    check(session.images.size() == ranges::min(count, (i + 1) * 4));
  }
  check(session.atlas.rasterizations());
  check(session.images.size() == count && !session.warmup.has_work());
  auto image = session.find_preloaded(manifest.textures[0], make_image(1)->encoded);
  check(image && image->handle.generation && image->pixels.rgba.empty() && image->keyed);
  static_assert(engine::preload::bmp_color_key("texture.BMP"));
  static_assert(!engine::preload::bmp_color_key("folder.bmp/texture.png"));

  // Restart with the same catalog ticket. A previous queue must not become valid again.
  session.warmup.cancel();
  check(static_cast<bool>(session.warmup.start({}, jobs, catalog, vfs, "")));
  check(!session.find_preloaded(manifest.textures[2], make_image(3)->encoded));
  catalog.change([] { return true; });
  check(!session.find_preloaded(manifest.textures[1], make_image(2)->encoded));
  check(session.start() && !image->handle.generation && session.resolve(image).generation);
  for (auto const& path: manifest.textures) check(fs::remove(path));
  fs::remove(root);
  jobs.stop();
}
}  // namespace

int main() {
  gpu_fallback();
  failed_registration();
  warmup_cancel_race();
  for (auto name: {"d3d12", "d3d11", "vulkan"}) restore_batch(name);
  {
    engine::runtime::GraphicsHost session(hooks);
    session.device = {.width = 64, .height = 64, .prefer_warp = true, .prewarm = false};
    session.width = session.height = 64;
    check(session.start());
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
    check(session.start());
    check(session.resolve(reused).generation && !reused->pixels.rgba.capacity());
    for (std::uint8_t i = 2; i < 34; ++i) check(session.resolve(make_image(i)).generation != 0);
    session.scene(2);
    session.collect();
    check(session.images.size() == 33);
    session.begin_slack();
    auto const initial = session.pacer.telemetry();
    check(initial.pending >= 33 && initial.debt > 0 && !session.slack_step(0));
    auto const initial_size = session.images.size();
    check(session.slack_step(1'000'000) && session.images.size() + 1 >= initial_size);
    check(session.pacer.telemetry().completed == 1 && session.pacer.telemetry().debt + 1 == initial.debt);
    session.begin_slack();
    engine::platform::FramePacer pacer;
    auto const                   deadline = pacer.now() + chrono::milliseconds{100};
    unsigned                     steps{};
    pacer.run_slack_maintenance(deadline, chrono::milliseconds{1}, [&] {
      auto const before = session.images.size();
      auto const left   = ranges::max(chrono::nanoseconds::zero(), deadline - pacer.now() - chrono::milliseconds{1});
      auto       more   = session.slack_step(static_cast<std::uint64_t>(left.count()));
      if (!more && session.images.size() > 1) {
        session.begin_slack();
        more = session.slack_step(static_cast<std::uint64_t>(left.count()));
      }
      check(session.images.size() + 1 >= before);
      ++steps;
      return more;
    });
    check(steps >= 32 && session.images.size() == 1 && session.resolve(reused).generation);
    check(session.finish_retirements() && !session.retirement.pending && !session.pacer.telemetry().debt);
    {
      std::shared_ptr<engine::preload::GpuImage> glyph_img = std::make_unique<engine::preload::GpuImage>();
      glyph_img->glyph                                     = true;
      glyph_img->page = std::make_unique<std::vector<std::uint8_t>>(session.atlas.side() * session.atlas.side(), 128);
      auto const h1   = session.resolve(glyph_img);
      check(h1.generation != 0 && session.old_pages.size() == 1 && session.stale_maps.empty());
      session.collect();
      while (session.drain_retired_step()) {}
      check(session.old_pages.size() == 1 && session.resolve(glyph_img) == h1);
      glyph_img.reset();
      session.collect();
      check(session.old_pages.size() == 1 && session.stale_maps.empty());
      while (session.drain_retired_step()) {}
      check(session.old_pages.empty() && session.stale_maps.empty());
    }
    check(!session.resolve(std::make_unique<engine::preload::GpuImage>()).generation);
    std::print("residency: LRU, restore, mip, 32 expired and 1 pinned, slack steps={:d}\n", steps);
  }
}
