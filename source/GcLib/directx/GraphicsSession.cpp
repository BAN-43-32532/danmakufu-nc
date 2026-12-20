#include <cstdio>
#include "RenderObject.hpp"
import std;
#include "../gstd/Order.hpp"
#include "../gstd/FrameProfile.hpp"
#include "Texture.hpp"
using namespace directx;

namespace {
// Only inspect driver availability. Power policy remains under driver control.
auto probe_nvapi() -> void {
  auto module = LoadLibraryExW(L"nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!module) return;
  using query_type               = void* (*)(unsigned);
  using call_type                = int    (*)();
  auto                     query = std::bit_cast<query_type>(GetProcAddress(module, "nvapi_QueryInterface"));
  if (query) {
    auto init   = std::bit_cast<call_type>(query(0x0150e828u));
    auto unload = std::bit_cast<call_type>(query(0xd22bdd7eu));
    if (init && unload && init() == 0) unload();
  }
  FreeLibrary(module);
}

auto release_resource(engine::status status) -> void {
  if (!status) gstd::RuntimeFailure::report(L"Invalid GPU resource retirement");
}

auto checked(auto r) -> typename decltype(r)::value_type {
  if (!r) { gstd::RuntimeFailure::report(L"GPU resource allocation failed"); return {}; }
  return *r;
}
}  // namespace

auto GraphicsSession::start() -> bool {
  release_scratch();
  slot = {};
  initial_clears_.clear();
  pending_.clear();
  batches_.clear();
  frame        = {};
  queued_draws = 0;
  binding      = {};
  glyph_map    = {};
  stale_maps.clear();
  old_pages.clear();
  for (auto& i: images) {
    i->cost = 0;
    i->handle = {};
    i->mip    = {};
    i->rt     = {};
  }
  for (auto& e: effects) e->handle = {};
  effects.clear();
  images.clear();
  arena_.reset();
  instances_.clear();
  resident_ = scan_ = oldest_ = effect_scan_ = 0;
  sweeping_ = refresh_budget_ = false;
  canvas  = {};
  output  = {};
  current = {};
  device_owner_->reset();
  auto const profile=woo::Profile::get()!=nullptr;
  auto begin=profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  auto record=[&](char const* phase){
    if(!profile)return;
    auto end=std::chrono::steady_clock::now();
    std::fprintf(stderr,"graphics %s=%.4f\n",phase,std::chrono::duration<double,std::milli>(end-begin).count());
    begin=end;
  };
  auto attempt = [&]<class backend_type>(std::type_identity<backend_type>) -> engine::status {
    auto candidate = std::make_unique<gfx::Renderer<backend_type>>();
    record("probe");
    auto ok        = candidate->initialize(device);
    record("initialize");
    if (!ok) {
      auto message = std::string("Backend initialization failed: ") + backend_type::backend_name.data();
      std::fprintf(stderr, "%s (hr=0x%08x)\n", message.c_str(), unsigned(candidate->telemetry().last_hresult));
      gstd::Logger::WriteTop(gstd::StringUtility::ConvertMultiToWide(message));
      return ok;
    }
    device_owner_->install(std::move(candidate));
    return {};
  };
  // Initialization already tests the actual adapter and falls back on failure.
  // An independent capability probe can create a second device on a different GPU.
  bool const direct = !profile || std::getenv("DNH_PROFILE_PROBE")==nullptr;
  auto result = graphics_backends::select_and_run(request.name, device, attempt, direct);
  if (!result && !request.strict && request.name != "auto" && !request.name.empty()) {
    std::fprintf(stderr, "Configured backend %s unavailable, falling back to auto\n", request.name.c_str());
    gstd::Logger::WriteTop(L"Configured backend unavailable, falling back to auto");
    request.name = "auto";
    result       = graphics_backends::select_and_run(request.name, device, attempt,direct);
  }
  if (!result) {
    std::fprintf(stderr, "Unavailable backend: %s\n", request.name.c_str());
    gstd::RuntimeFailure::report(L"Unavailable graphics backend: " + gstd::StringUtility::ConvertMultiToWide(request.name));
    return false;
  }
  if (device.native_window && !device.prefer_warp && request.gpu_boost) {
    auto stats = with_renderer([](auto& r) { return r.telemetry(); });
    if (!stats.is_warp && stats.adapter_name.contains("NVIDIA")) probe_nvapi();
  }
  auto const info = with_renderer([](auto& gpu) { return gpu.telemetry(); });
  if (woo::Profile::get()) std::fprintf(stderr, "adapter=%s warp=%d window=%d\n",info.adapter_name.c_str(), int(info.is_warp),int(device.native_window!=nullptr));
  if (profile && device_owner_->backend()==backend_kind::d3d11)
    std::fprintf(stderr,"d3d11 factory=%.4f create=%.4f builtin=%.4f states=%.4f\n",
      info.factory_ms,info.device_ms,info.builtin_ms,info.states_ms);
  budget_ = gfx::memory_budget(info.luid, info.uma);
  record("budget");
  failed = false;
  resize(device.width, device.height);
  record("targets");
  return !failed && canvas.generation;
}

auto GraphicsSession::resize(unsigned w, unsigned h) -> void {
  if (!active() || !w || !h) return;
  bool const resizing_canvas = current == canvas;
  if (canvas.generation) {
    if (device.width == w && device.height == h) return;
    flush();
    if (failed || !with_renderer([&](auto& gpu) { return gpu.resize(w, h); })) {
      failed = true;
      return;
    }
    release_scratch();
    release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(canvas); }));
    canvas = {};
    if (!device.native_window && output.generation) {
      release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(output); }));
      output = {};
    }
  }
  device.width  = w;
  device.height = h;
  scale         = std::min(float(w) / width, float(h) / height);
  if (gfx::uses_logical_canvas(present.filter)) scale = 1;
  canvas = checked(with_renderer([&](auto& gpu) {
    return gpu.create_render_target(
      {unsigned(std::lround(width * scale)), unsigned(std::lround(height * scale)), true}
    );
  }));
  if (resizing_canvas) current = canvas;
  if (!device.native_window) output = checked(with_renderer([&](auto& gpu) { return gpu.create_render_target(w, h); }));
}

auto GraphicsSession::resolve(std::shared_ptr<GpuImage> const& image, bool mip) -> gfx::TextureHandle {
  if (!image || !active()) return {};
  if (image->glyph) {
    // A text object can span more than one atlas page before its first draw.
    if (image->page != atlas.page()) {
      auto& handle = old_pages[image->page];
      if (!handle.generation) {
        handle = checked(with_renderer([&](auto& gpu) {
          return gpu.create_texture(
            atlas.side(), atlas.side(), gfx::pixel_format::r8_unorm, std::as_bytes(std::span(*image->page))
          );
        }));
      }
      return handle;
    }
    if (!glyph_map.generation || atlas.dirty()) {
      if (glyph_map.generation) stale_maps.push_back(glyph_map);
      glyph_map = checked(with_renderer([&](auto& gpu) {
        return gpu.create_texture(
          atlas.side(), atlas.side(), gfx::pixel_format::r8_unorm, std::as_bytes(atlas.pixels())
        );
      }));
      atlas.mark_uploaded();
    }
    return glyph_map;
  }
  auto& h = mip && !image->target ? image->mip : image->handle;
  epoch_.touch(image->stamp);
  if (h.generation) return h;
  auto& p = image->pixels;
  if (!image->target && !image->handle.generation && !image->mip.generation) {
    // Compare source bytes, not paths: scripts may replace a file between loads.
    for (auto& old : images) {
      if (old.use_count() != 1 || old->target || epoch_.expired(old->stamp) ||
          old->keyed != image->keyed || old->encoded != image->encoded) continue;
      image->handle = old->handle;
      image->mip = old->mip;
      image->cost = old->cost;
      old = image;
      ++hits_;
      if (h.generation) {
        std::vector<std::uint8_t>().swap(p.rgba);
        return h;
      }
      break;
    }
  }
  if (!image->target && p.rgba.empty()) {
    if (image->encoded.empty()) return {};
    // A later mip request or device restore must reproduce the first upload.
    auto decoded = engine::image::decode(image->encoded);
    if (!decoded) { gstd::RuntimeFailure::report(L"Texture restore failed"); return {}; }
    engine::image::apply_color_key(*decoded, image->keyed);
    p = std::move(*decoded);
  }
  if (!image->mip.generation && !image->handle.generation) images.push_back(image);
  if (image->target) {
    image->rt = checked(with_renderer([&](auto& gpu) { return gpu.create_render_target({p.width, p.height, true}); }));
    if (!image->rt.generation) return {};
    h = checked(with_renderer([&](auto& gpu) { return gpu.render_target_texture(image->rt); }));
    // Linear filtering can reach outside the logical viewport into the power-of-two padding.
    auto& clear       = initial_clears_.emplace_back();
    clear.target      = image->rt;
    clear.clear.color = {0, 0, 0, 0};
  } else {
    h = checked(with_renderer([&](auto& gpu) {
      return gpu.create_texture(
        p.width, p.height, gfx::pixel_format::rgba8_unorm, std::as_bytes(std::span(p.rgba)), {mip}
      );
    }));
    auto const bytes = p.rgba.size();
    auto const cost = bytes + (mip ? bytes / 3 : 0);
    resident_ += cost;
    image->cost += cost;
    uploaded_ += bytes;
    std::vector<std::uint8_t>().swap(p.rgba);
  }
  return h;
}

auto GraphicsSession::resolve(std::shared_ptr<GpuEffect> const& effect) -> gfx::ShaderHandle {
  if (!effect || !active()) return {};
  if (!effect->handle.generation) {
    effect->handle = checked(with_renderer([&](auto& gpu) { return gpu.create_shader(effect->program); }));
    effects.push_back(effect);
  }
  return effect->handle;
}

auto GraphicsSession::collect() -> void {
  arena_.reset();
  instances_.clear();
  for (auto it = old_pages.begin(); it != old_pages.end();) {
    if (it->first.use_count() <= 1) {
      stale_maps.push_back(it->second);
      it = old_pages.erase(it);
    } else ++it;
  }
  // If a frame had no slack, continue the previous sweep instead of
  // restarting at the back of the vector and starving older entries.
  if (!sweeping_) {
    sweeping_ = true;
    scan_ = images.size();
    oldest_ = SIZE_MAX;
    effect_scan_ = effects.size();
  }
  if (frames % 120 == 119) refresh_budget_ = true;
}

auto GraphicsSession::evict(std::size_t index) -> void {
  auto& i = images[index];
  if (i->rt.generation) release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(i->rt); }));
  else if (i->handle.generation)
    release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_texture(i->handle); }));
  if (i->mip.generation) release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_texture(i->mip); }));
  resident_ -= i->cost;
  ++retired_;
  if (oldest_ == images.size() - 1) oldest_ = index;
  if (index + 1 != images.size()) i = std::move(images.back());
  images.pop_back();
}

// All references in the submitted frame have been consumed. Bound each step
// to one candidate. Never evict a handle still held by a script.
auto GraphicsSession::maintain() -> bool {
  if (!stale_maps.empty()) {
    release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_texture(stale_maps.back()); }));
    stale_maps.pop_back();
    return true;
  }
  if (refresh_budget_) {
    auto const info = with_renderer([](auto& gpu) { return gpu.telemetry(); });
    budget_ = gfx::memory_budget(info.luid, info.uma);
    refresh_budget_ = false;
    return true;
  }
  if (effect_scan_) {
    auto& e = effects[--effect_scan_];
    if (e.use_count() == 1) {
      release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_shader(e->handle); }));
      if (effect_scan_ + 1 != effects.size()) e = std::move(effects.back());
      effects.pop_back();
    }
    return true;
  }
  if (scan_) {
    auto const& i = images[--scan_];
    if (i.use_count() == 1) {
      if (i->target || epoch_.expired(i->stamp)) evict(scan_);
      else if (oldest_ >= images.size() || i->stamp.use < images[oldest_]->stamp.use) oldest_ = scan_;
    }
    return true;
  }
  if (resident_ > std::min(cache_limit, budget_.soft_limit()) && oldest_ < images.size()) {
    if (images[oldest_].use_count() == 1) evict(oldest_);
    oldest_ = SIZE_MAX;
    scan_ = images.size();
    return true;
  }
  sweeping_ = false;
  return false;
}

auto GraphicsSession::area(RECT r) const -> gfx::Region {
  float s     = current == canvas ? scale : 1;
  auto  pixel = [s](long v) { return int(std::lround(v * s)); };
  return {pixel(r.left), pixel(r.top), pixel(r.right), pixel(r.bottom)};
}

auto GraphicsSession::pass(bool clearing) -> gfx::RenderPass& {
  auto [x, y, w, h] = viewport;
  auto rect         = area({x, y, x + w, y + h});
  if (!clearing && !frame.passes.empty()) {
    auto& last = frame.passes.back();
    // prepare_frame splits any reads of the active target after texture resolution.
    if (last.target == current && last.viewport == rect && last.logical_width == w && last.logical_height == h)
      return last;
  }
  auto& p               = frame.passes.emplace_back();

  p.clear.enabled       = false;
  p.clear_depth.enabled = false;
  p.target              = current;
  p.viewport            = rect;
  p.logical_width       = float(w);
  p.logical_height      = float(h);
  return p;
}

auto GraphicsSession::release_scratch() noexcept -> void {
  for (auto const& entry: scratch_)
    if (!with_renderer([&](auto& gpu) { return gpu.destroy_render_target(entry.target); })) failed = true;
  scratch_.clear();
}

auto GraphicsSession::scratch_for(gfx::RenderTargetHandle target) -> gfx::RenderTargetHandle {
  unsigned w = device.width, h = device.height;
  if (target == canvas) {
    w = unsigned(std::lround(width * scale));
    h = unsigned(std::lround(height * scale));
  } else if (target != output) {
    auto const it = std::ranges::find_if(images, [&](auto const& image) { return image->rt == target; });
    if (it == images.end()) { gstd::RuntimeFailure::report(L"Unknown snapshot target"); return {}; }
    w = (*it)->pixels.width;
    h = (*it)->pixels.height;
  }
  for (auto const& entry: scratch_)
    if (entry.width == w && entry.height == h) return entry.target;
  auto const rt = checked(with_renderer([&](auto& gpu) { return gpu.create_render_target({w, h, false}); }));
  scratch_.push_back({w, h, rt});
  return rt;
}

auto GraphicsSession::prepare_frame() -> void {
  auto before=drill?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
  for (auto const& item: pending_) {
    auto& batch  = item.batch == batches_.size() ? frame : batches_[item.batch];
    auto& draw   = batch.passes[item.pass].draws[item.draw];
    draw.texture = resolve(item.image, draw.projected);
  }
  if(drill){
    times.resolve+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-before).count();
    for(auto& batch:batches_)batch.timings=&times;
    frame.timings=&times;
  }
  pending_.clear();
  // Only change pass indices after all pending draws have been resolved.
  if (!initial_clears_.empty()) {
    auto& first = batches_.empty() ? frame : batches_.front();
    first.passes.insert_range(first.passes.begin(), initial_clears_);
    initial_clears_.clear();
  }
  auto const snapshot_feedback = [&](gfx::RenderFrame& batch) {
    for(auto& pass:batch.passes)for(auto& run:pass.draws)if(run.instance_count)
      run.instances=std::span(instances_).subspan(run.instance_offset,run.instance_count);
    snapshots_ += gfx::snapshot_feedback(
      batch,
      [&](auto target) { return checked(with_renderer([&](auto& gpu) { return gpu.render_target_texture(target); })); },
      [&](auto target) { return scratch_for(target); }
    );
  };
  for (auto& batch: batches_) {
    snapshot_feedback(batch);
    woo::Order::mark(woo::Order::submit,batch.passes.size());
    if (!with_renderer([&](auto& gpu) { return gpu.submit(batch); })) {
      failed = true;
      if (!with_renderer([&](auto& gpu) { return gpu.telemetry(); }).device_removed)
        gstd::RuntimeFailure::report(L"Graphics batch submission failed");
      break;
    }
    passes += batch.passes.size();
    recycle(batch);
  }
  batches_.clear();
  snapshot_feedback(frame);
}

auto GraphicsSession::flush() -> void {
  prepare_frame();
  if (!frame.passes.empty() || !frame.presents.empty()) {
    woo::Order::mark(woo::Order::submit,frame.passes.size());
    if (!with_renderer([&](auto& gpu) { return gpu.submit(frame); })) {
      failed = true;
      if (!with_renderer([&](auto& gpu) { return gpu.telemetry(); }).device_removed)
        gstd::RuntimeFailure::report(L"Graphics frame submission failed");
    }
    passes      += frame.passes.size();
    recycle(frame);
    spare_.clear();
    spare_.swap(returned_);
    std::ranges::reverse(spare_);
    queued_draws = 0;
    frame        = {};
  }
}

auto GraphicsSession::capture(gfx::RenderTargetHandle handle, std::wstring const& path, RECT const* rect, bool report)
  -> bool {
  flush();
  engine::image::Image image;
  auto&                w    = image.width;
  auto&                h    = image.height;
  auto&                data = image.rgba;
  {
    woo::Part readback(woo::Profile::readback);
    if (!with_renderer([&](auto& gpu) { return gpu.readback_rgba(handle, w, h, data); })) return false;
  }
  if (rect) {
    RECT bounds{0, 0, LONG(w), LONG(h)}, r{};
    if (!IntersectRect(&r, &bounds, rect)) return false;
    auto stride = w;
    w           = r.right - r.left;
    h           = r.bottom - r.top;
    for (unsigned y = 0; y < h; ++y)
      std::memmove(data.data() + 4 * y * w, data.data() + 4 * ((r.top + y) * stride + r.left), 4 * w);
    data.resize(w * h * 4);
  }
  if (!path.empty()) {
    woo::Part bmp(woo::Profile::write_bmp);
    auto encoded = engine::image::encode_bmp(image);
    if (!encoded) return false;
    std::ofstream out(std::filesystem::path(path), std::ios::binary);
    if (!out.write(reinterpret_cast<char const*>(encoded->data()), encoded->size()).flush()) return false;
  }
  if (!report) return true;
  unsigned           nonblack = 0, colored = 0;
  unsigned long long sum = 0;
  for (size_t i = 0; i < data.size(); i += 4) {
    int r = data[i], g = data[i + 1], b = data[i + 2];
    nonblack += r + g + b != 0;
    colored  += std::max({r, g, b}) - std::min({r, g, b}) > 8;
    sum      += 54 * r + 183 * g + 19 * b;
  }
  release_scratch();
  epoch_.advance();
  sweeping_ = false;
  collect();
  while (maintain()) {}
  if (!with_renderer([&](auto& gpu) { return gpu.wait_for_frame(); })) return false;
  while (drain_retired_step()) {}
  std::size_t cpu = 0, encoded = 0, baseline = 0;
  for (auto const& image : images) {
    cpu += image->pixels.rgba.capacity();
    encoded += image->encoded.capacity();
    if (!image->target) baseline += std::size_t(image->pixels.width) * image->pixels.height * 4;
  }
  std::printf("memory local=%llu used=%llu nonlocal=%llu shared_used=%llu uma=%d soft=%llu rgba_baseline=%zu rgba_retained=%zu encoded=%zu uploads_bytes=%llu hits=%llu epoch=%llu retired=%llu arena_pages=%zu\n",
    budget_.local, budget_.used, budget_.shared, budget_.shared_used, budget_.uma, budget_.soft_limit(), baseline, cpu, encoded, uploaded_, hits_, epoch_.current, retired_, arena_.pages());
  auto t = with_renderer([&](auto& gpu) { return gpu.telemetry(); });
  std::printf(
    "warp backend=%s adapter=%s is_warp=%d debug_active=%d debug_error_count=%llu pending_retirements=%llu "
    "device_removed=%d "
    "recoveries=%llu frames=%llu size=%ux%u nonblack=%u colored=%u mean_luma=%.2f draws=%llu meshes=%llu fx=%llu "
    "glyphs=%llu fonts=%llu targets=%llu passes=%llu snapshots=%llu\n",
    device_owner_->backend() == backend_kind::vulkan ? "vulkan" : device_owner_->backend() == backend_kind::d3d12 ? "d3d12" : "d3d11",
    t.adapter_name.c_str(),
    t.is_warp,
    t.debug_layer_active,
    t.debug_error_count,
    t.pending_retirements,
    t.device_removed,
    recoveries,
    frames,
    w,
    h,
    nonblack,
    colored,
    double(sum) / (256. * w * h),
    draws,
    meshes,
    shaders,
    letters,
    fonts,
    targets,
    passes,
    snapshots_
  );
  std::fflush(stdout);
  return frames
      && nonblack
      && colored
      && (!device.prefer_warp || t.is_warp || device_owner_->backend() == backend_kind::vulkan)
      && !t.debug_error_count
      && !t.pending_retirements
      && !t.device_removed
      && !recoveries
      && !failed;
}

auto GraphicsSession::draw(
  int                    type,
  int                    count,
  void const*            vertices,
  std::span<short const> indices,
  Texture*               texture,
  int                    format,
  bool                   sprite
) -> void {
  draw_data(type, count, vertices, indices, texture ? texture->SharedData().get() : nullptr, format, sprite);
}

auto GraphicsSession::draw_data(int type, int count, void const* vertices, std::span<short const> indices,
                                TextureData const* texture, int format, bool sprite) -> void {
  if (!active() || count <= 0) return;
  auto image = texture ? texture->asset() : nullptr;
  woo::Order::mark(woo::Order::draw,type,count);
  auto append_draw=[&]() -> gfx::Draw2d& {
    if(queued_draws>=gfx::submission_capacity-1){
      batches_.push_back(std::move(frame));
      frame={};
      queued_draws=0;
    }
    auto& rows=pass(false).draws;
    if(!rows.capacity()&&!spare_.empty()){rows.swap(spare_.back());spare_.pop_back();}
    ++queued_draws;
    return rows.emplace_back();
  };
  // Only adjacent, unshaded, non-feedback quads can share a draw.
  // Pending image identity stays stable until prepare_frame resolves the handle.
  bool previous=std::exchange(adjacent_sprite,false);
  auto sampler = gfx::resolve_sprite_sampler(sprite_filter, filter == DirectGraphics::MODE_TEXTURE_FILTER_LINEAR);
  bool strip=type==D3DPT_TRIANGLESTRIP&&count==2;
  bool list=type==D3DPT_TRIANGLELIST&&count%2==0;
  if(sprite&&(strip||list)&&indices.empty()&&!depth&&cull==D3DCULL_NONE&&fill!=D3DFILL_POINT&&fill!=D3DFILL_WIREFRAME
      &&!binding.shader.generation&&(!image||(!image->glyph&&!image->target))){
    auto src=static_cast<VERTEX_TLX const*>(vertices);
    // Item streams are emitted as 0,2,1,1,2,3. Preserve the logical list draw
    // and reject a truncated or non-rectangular batch before publishing it.
    auto corners=[&](int i){
      auto* v=src+i*3;
      return std::array{v[0],v[list?2:1],v[list?1:2],v[list?5:3]};
    };
    bool valid=true;
    for(int i=0;i<count;i+=2){
      auto v=corners(i);
      auto const* q=src+i*3;
      if(list&&(std::memcmp(q+1,q+4,sizeof(*q))||std::memcmp(q+2,q+3,sizeof(*q)))){valid=false;break;}
      if(v[0].diffuse_color!=v[1].diffuse_color||v[0].diffuse_color!=v[2].diffuse_color||v[0].diffuse_color!=v[3].diffuse_color
        ||v[0].texcoord.x!=v[2].texcoord.x||v[0].texcoord.y!=v[1].texcoord.y
        ||v[3].texcoord.x!=v[1].texcoord.x||v[3].texcoord.y!=v[2].texcoord.y){valid=false;break;}
    }
    if(valid){
      auto [vx,vy,vw,vh]=viewport;
      auto rect=area({vx,vy,vx+vw,vy+vh});
      auto mode=static_cast<gfx::blend_mode>(blend);
      auto can_merge=[&]{
        if(!previous||frame.passes.empty())return false;
        auto const& p=frame.passes.back();
        if(p.target!=current||p.viewport!=rect||p.logical_width!=float(vw)||p.logical_height!=float(vh)||p.draws.empty())return false;
        auto const& back=p.draws.back();
        if(!back.instance_count||back.blend!=mode||back.sampler!=sampler||
            back.alpha_threshold!=threshold||back.comparison!=comparison)return false;
        if(pending_.empty())return !image;
        auto const& last=pending_.back();
        if(last.batch!=batches_.size()||last.pass+1!=frame.passes.size()||last.draw+1!=p.draws.size())return !image;
        return last.image==image;
      };
      if(!can_merge()){
        auto& run=append_draw();
        run.instance_offset=instances_.size();
        run.blend=mode;
        run.legacy_blend=true;
        run.sampler=sampler;
        run.alpha_threshold=threshold;
        run.comparison=comparison;
        if(image)pending_.push_back({batches_.size(),frame.passes.size()-1,frame.passes.back().draws.size()-1,image});
        ++draws;
      }
      frame.passes.back().draws.back().instance_count+=count/2;
      for(int j=0;j<count;j+=2){
        auto v=corners(j);
        auto x=[&](int i){return gfx::pixel_edge(v[i].position.x,viewport.X);};
        auto y=[&](int i){return gfx::pixel_edge(v[i].position.y,viewport.Y);};
        instances_.push_back({x(0),y(0),x(1),y(1),x(2),y(2),x(3),y(3),
          v[0].texcoord.x,v[0].texcoord.y,v[3].texcoord.x,v[3].texcoord.y,v[0].diffuse_color,gfx::sprite_mode::transformed_quad});
      }
      adjacent_sprite=true;
      return;
    }
  }
  auto& draw = append_draw();
  if (image) pending_.push_back({batches_.size(), frame.passes.size() - 1, frame.passes.back().draws.size() - 1, image});
  draw.shader          = binding;
  draw.glyph           = image && image->glyph;
  draw.legacy_blend    = true;
  draw.blend           = static_cast<gfx::blend_mode>(blend);
  draw.depth_test      = depth;
  draw.depth_write     = depth && write_depth;
  draw.alpha_threshold = threshold;
  draw.comparison      = comparison;
  draw.cull            = cull == D3DCULL_CCW ? gfx::cull_mode::back
                       : cull == D3DCULL_CW  ? gfx::cull_mode::front
                                             : gfx::cull_mode::none;
  draw.projected       = format != 0;
  // Legacy samplers wrap scrolling UVs. Glyph atlas pages always clamp.
  draw.sampler = format ? gfx::sampler_mode::anisotropic_wrap
               : draw.glyph ? gfx::sampler_mode::linear_clamp
               : gfx::resolve_sprite_sampler(sprite_filter, filter == DirectGraphics::MODE_TEXTURE_FILTER_LINEAR);
  if (draw.projected) {
    draw.fog               = fog.enabled && std::isfinite(fog.start) && std::isfinite(fog.end) && fog.end > fog.start ? fog : gfx::FogParams{};
    draw.camera.view       = world * view;
    draw.camera.projection = draw.camera.view * projection;
  }
  ++draws;
  meshes        += format >= 2;
  shaders       += bool(binding.shader.generation);
  letters       += draw.glyph;
  draw.primitive = type == D3DPT_POINTLIST ? gfx::topology::points
                 : type <= D3DPT_LINESTRIP ? gfx::topology::lines
                                           : gfx::topology::triangles;
  if (draw.primitive == gfx::topology::triangles) {
    draw.wireframe = fill == D3DFILL_WIREFRAME;
    if (fill == D3DFILL_POINT) draw.primitive = gfx::topology::points;
  }
  auto const size = std::size_t(count) * (type == D3DPT_POINTLIST ? 1 : type <= D3DPT_LINESTRIP ? 2 : 3);
  if (format == 3) draw.skin.reserve(size);
  auto vertices_out = arena_.allocate<gfx::Vertex2d>(format == 3 ? 0 : size);
  draw.scratch = vertices_out;
  auto const light_dir  = format == 2 && lighting ? woo::m::normalize(light.direction) : woo::Vec3{};
  auto       normal_mat = world;
  if (format == 2 && lighting) {
    woo::Mat4 inv{};
    if (woo::inverse(&inv, nullptr, &world)) normal_mat = woo::m::transpose(inv);
  }
  std::size_t next = 0;
  auto emit      = [&](int i) {
    if (!indices.empty()) i = static_cast<unsigned short>(indices[i]);
    if (format == 3) {
      draw.skin.push_back(static_cast<gfx::SkinVertex const*>(vertices)[i]);
      return;
    }
    if (format == 0) {
      // Transformed positions already include the camera clip origin. The hardware viewport adds it back once.
      auto& v = static_cast<VERTEX_TLX const*>(vertices)[i];
      vertices_out[next++] = {gfx::pixel_edge(v.position.x, viewport.X),
         gfx::pixel_edge(v.position.y, viewport.Y),
         v.position.z,
         v.texcoord.x,
         v.texcoord.y,
         v.diffuse_color};
      return;
    }
    if (format == 1) {
      auto& v = static_cast<VERTEX_LX const*>(vertices)[i];
      vertices_out[next++] = {v.position.x, v.position.y, v.position.z, v.texcoord.x, v.texcoord.y, v.diffuse_color};
      return;
    }
    auto& v = static_cast<VERTEX_NX const*>(vertices)[i];
    float lambert{};
    if (lighting) {
      auto n = woo::m::mul(woo::Vec4{v.normal.x, v.normal.y, v.normal.z, 0}, normal_mat);
      lambert = std::max(0.f, -woo::m::dot(woo::m::normalize(woo::Vec3{n.x, n.y, n.z}), light_dir));
    }
    auto d = material.Diffuse, a = material.Ambient, e = material.Emissive;
    auto channel = [&](float diffuse, float ambient, float emission) {
      return lighting ? emission + diffuse * lambert * .5f + ambient * (.5f + 192.f / 255) : 1.f;
    };
    auto color =
      woo::m::Color{channel(d.r, a.r, e.r), channel(d.g, a.g, e.g), channel(d.b, a.b, e.b), lighting ? d.a : 1.f};
    vertices_out[next++] = {v.position.x, v.position.y, v.position.z, v.texcoord.x, v.texcoord.y, color.to_argb_u32()};
  };
  for (int i = 0; i < count; ++i) switch (type) {
    case D3DPT_TRIANGLELIST:
      emit(i * 3);
      emit(i * 3 + 1);
      emit(i * 3 + 2);
      break;
    case D3DPT_TRIANGLESTRIP:
      emit(i + (i & 1));
      emit(i + 1 - (i & 1));
      emit(i + 2);
      break;
    case D3DPT_TRIANGLEFAN:
      emit(0);
      emit(i + 1);
      emit(i + 2);
      break;
    case D3DPT_LINELIST:
      emit(i * 2);
      emit(i * 2 + 1);
      break;
    case D3DPT_LINESTRIP:
      emit(i);
      emit(i + 1);
      break;
    case D3DPT_POINTLIST: emit(i); break;
    }
}
