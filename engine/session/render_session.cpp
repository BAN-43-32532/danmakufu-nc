module dnc.engine.session.render_session;
import dnc.engine.core.type;
import dnc.engine.graphics.backend;
import dnc.engine.core.vfs;

namespace ranges = std::ranges;

namespace engine::session {
namespace chrono = std::chrono;
namespace {
using graphics_backends = gfx::Backends;
// Four additions/subtractions of rounded camera coordinates may accumulate four ULPs.
constexpr float    affine_tolerance{4.f * std::numeric_limits<float>::epsilon()};
constexpr unsigned fill_point = 1, fill_wireframe = 2, fill_solid = 3;
constexpr unsigned cull_none = 1, cull_cw = 2, cull_ccw = 3;
}  // namespace

auto RenderSession::start() -> bool {
  release_scratch();
  pivot_source = {};
  slot         = {};
  initial_clears_.clear();
  pending_.clear();
  batches_.clear();
  frame        = {};
  queued_draws = 0;
  queued_bytes = 0;
  break_sprites();
  binding   = {};
  glyph_map = {};
  stale_maps.clear();
  old_pages.clear();
  for (auto& i: images) {
    i->cost           = 0;
    i->handle         = {};
    i->premult_handle = {};
    i->mip            = {};
    i->rt             = {};
  }
  for (auto& e: effects) e->handle = {};
  effects.clear();
  images.clear();
  {
    std::lock_guard lock(published_mutex);
    published.clear();
  }
  arena_.reset();
  instances_.clear();
  premult_bytes = 0;
  resident_ = scan_ = oldest_ = effect_scan_ = 0;
  sweeping_ = refresh_budget_ = false;
  glyph_scan_                 = 0;
  pacer                       = {};
  canvas                      = {};
  output                      = {};
  current                     = {};
  device_owner_->reset();
  auto const profiling = hooks_.profiling && hooks_.profiling();
  auto       begin     = profiling ? chrono::steady_clock::now() : chrono::steady_clock::time_point{};
  auto       record    = [&](char const* phase) {
    if (!profiling) return;
    auto end = chrono::steady_clock::now();
    io::diagnostic(
      std::format("graphics {}={:.4f}\n", phase, chrono::duration<double, std::milli>(end - begin).count())
    );
    begin = end;
  };
  auto attempt =
    [&]<class backend_type>(std::type_identity<backend_type>, gfx::DeviceConfig const& selected) -> engine::status {
    auto candidate = std::make_unique<gfx::Renderer<backend_type>>();
    record("probe");
    auto ok = candidate->initialize(selected);
    record("initialize");
    if (!ok) {
      if (selected.require_gpu && candidate->telemetry().adapter_name.empty()) return ok;
      auto message = std::string("Backend initialization failed: ") + backend_type::backend_name.data();
      io::diagnostic(
        std::format("{} (hr=0x{:08x})\n", message.c_str(), static_cast<unsigned>(candidate->telemetry().last_hresult))
      );
      if (hooks_.message) hooks_.message(message, true);
      return ok;
    }
    if (hooks_.message)
      hooks_.message(
        std::format("backend_actual={} adapter=[{}]", backend_type::backend_name, candidate->telemetry().adapter_name),
        false
      );
    device_owner_->install(std::move(candidate));
    return {};
  };
  // Initialization already tests the actual adapter and falls back on failure.
  // An independent capability probe can create a second device on a different GPU.
  bool const direct = !profiling || !hooks_.profile_probe;
  auto       result = graphics_backends::start(request.name, device, attempt, direct);
  if (!result && !request.strict && request.name != "auto" && !request.name.empty()) {
    io::diagnostic(std::format("Configured backend {} unavailable, falling back to auto\n", request.name.c_str()));
    if (hooks_.message) hooks_.message("Configured backend unavailable, falling back to auto", true);
    request.name = "auto";
    result       = graphics_backends::start(request.name, device, attempt, direct);
  }
  if (!result) {
    io::diagnostic(std::format("Unavailable backend: {}\n", request.name.c_str()));
    if (hooks_.failure) hooks_.failure("Unavailable graphics backend");
    return false;
  }
  auto const info = with_renderer([](auto& gpu) { return gpu.telemetry(); });
  if (request.gpu != gfx::gpu_preference::automatic) {
    bool const high = request.gpu == gfx::gpu_preference::high_performance;
    if (info.is_warp || high == info.uma) {
      auto const requested = high ? "high_performance" : "integrated";
      auto const actual    = info.is_warp ? "CPU" : info.uma ? "integrated" : "high_performance";
      auto       message   = std::format("GPU {} unavailable, using {}", requested, actual);
      io::diagnostic(message + "\n");
      if (hooks_.message) hooks_.message(message, true);
    }
  }
  if (profiling)
    io::diagnostic(
      std::format(
        "adapter={} warp={} window={}\n",
        info.adapter_name.c_str(),
        static_cast<int>(info.is_warp),
        static_cast<int>(device.window != nullptr)
      )
    );
  if (profiling && device_owner_->backend() == backend_kind::d3d11)
    io::diagnostic(
      std::format(
        "d3d11 factory={:.4f} create={:.4f} builtin={:.4f} states={:.4f}\n",
        info.factory_ms,
        info.device_ms,
        info.builtin_ms,
        info.states_ms
      )
    );
  budget_ = gfx::memory_budget(info.luid, info.uma);
  record("budget");
  failed = false;
  resize(device.width, device.height);
  record("targets");
  return !failed && canvas.generation;
}

auto RenderSession::resize(unsigned w, unsigned h, bool refresh) -> void {
  if (!active() || !w || !h || width <= 0 || height <= 0) return;
  bool const resizing_canvas = current == canvas;
  if (canvas.generation) {
    if (!refresh && device.width == w && device.height == h) return;
    flush();
    if (failed || !with_renderer([&](auto& gpu) { return gpu.resize(w, h); })) {
      failed = true;
      return;
    }
    release_scratch();
    release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(canvas); }));
    canvas = {};
    if (!device.window && output.generation) {
      release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(output); }));
      output = {};
    }
  }
  device.width         = w;
  device.height        = h;
  auto const old_scale = scale;
  scale                = ranges::min(
    static_cast<float>(w) / static_cast<float>(width), static_cast<float>(h) / static_cast<float>(height)
  );
  if (gfx::uses_logical_canvas(present.filter)) scale = 1;
  present.canvas_scale = scale;
  if (old_scale != scale) {
    for (auto const& image: images) {
      if (!image->auto_scale || !image->rt.generation) continue;
      auto const selected{current == image->rt};
      auto const logical_w{static_cast<float>(image->pixels.width)};
      auto const logical_h{static_cast<float>(image->pixels.height)};
      auto const s{
        scale > 1.f && !gfx::uses_logical_canvas(present.filter)
          ? ranges::max(1.f, ranges::min({scale, 4096.f / logical_w, 4096.f / logical_h}))
          : 1.f
      };
      auto const new_w{static_cast<unsigned>(std::lround(logical_w * s))};
      auto const new_h{static_cast<unsigned>(std::lround(logical_h * s))};
      if (new_w == image->rt_width && new_h == image->rt_height && s == image->target_scale) continue;
      auto const old_rt{image->rt};
      auto const old_handle{image->handle};
      auto const new_rt{checked(with_renderer([&](auto& gpu) {
        return gpu.create_render_target({new_w, new_h, true, 1, image->rt_format});
      }))};
      if (!new_rt.generation) {
        failed = true;
        continue;
      }
      if (!image->pending_clear && old_handle.generation) {
        auto const quad{display_quad(math::identity(), {logical_w, logical_h})};
        auto       copy_frame{gfx::RenderFrame{}};
        copy_frame.passes.push_back(
          gfx::RenderPass{
            .target         = new_rt,
            .clear          = {.color = {0, 0, 0, 0}, .enabled = true},
            .draws          = {gfx::Draw2d{
              .vertices  = {quad.begin(), quad.end()},
              .texture   = old_handle,
              .blend     = gfx::blend_mode::opaque,
              .sampler   = gfx::sampler_mode::linear_clamp,
              .primitive = gfx::topology::triangle_strip,
              .cull      = gfx::cull_mode::none
            }},
            .clear_depth    = {.enabled = false},
            .viewport       = {0, 0, static_cast<int>(new_w), static_cast<int>(new_h)},
            .logical_width  = logical_w,
            .logical_height = logical_h
        }
        );
        if (!with_renderer([&](auto& gpu) { return gpu.submit(copy_frame); })) failed = true;
      } else {
        auto& clear       = initial_clears_.emplace_back();
        clear.target      = new_rt;
        clear.clear.color = {0, 0, 0, 0};
      }
      release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(old_rt); }));
      image->rt           = new_rt;
      image->handle       = checked(with_renderer([&](auto& gpu) { return gpu.render_target_texture(new_rt); }));
      image->rt_width     = new_w;
      image->rt_height    = new_h;
      image->target_scale = s;
      if (selected) {
        current         = new_rt;
        offscreen_scale = s;
      }
    }
  }
  canvas_antialias = antialias;
  canvas           = checked(with_renderer([&](auto& gpu) {
    auto const active_hdr = gpu.telemetry().active_hdr;
    auto const output_hdr = device.window ? active_hdr : present.output_override.value_or(active_hdr);
    canvas_format_ =
      output_hdr == gfx::hdr_output::sdr ? gfx::pixel_format::rgba8_unorm : gfx::pixel_format::rgba16_float;
    return gpu.create_render_target(
      {static_cast<unsigned>(std::lround(static_cast<float>(width) * scale)),
       static_cast<unsigned>(std::lround(static_cast<float>(height) * scale)),
       true,
       static_cast<std::uint8_t>(canvas_antialias ? 4 : 1),
       canvas_format_}
    );
  }));
  if (resizing_canvas) current = canvas;
  if (!canvas.generation) return;
  if (!scratch_for(canvas).generation) {
    failed = true;
    return;
  }
  if (!device.window) output = checked(with_renderer([&](auto& gpu) { return gpu.create_render_target(w, h); }));
}

auto RenderSession::resolve(std::shared_ptr<GpuImage> const& image, bool mip) -> gfx::TextureHandle {
  if (!image || !active()) return {};
  if (image->glyph) {
    // A text object can span more than one atlas page before its first draw.
    if (!image->page) return {};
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
      if (glyph_map.generation) atlas.mark_uploaded();
    }
    return glyph_map;
  }
  auto& h = mip && !image->pixels.native_levels && !image->target ? image->mip : image->handle;
  epoch_.touch(image->stamp);
  auto apply_clears = [&] {
    auto pixel = [&](int v) { return static_cast<int>(std::lround(static_cast<float>(v) * image->target_scale)); };
    for (auto const& entry: image->clears) {
      auto& clear{initial_clears_.emplace_back()};
      clear.target      = image->rt;
      clear.clear.color = math::Color::from_argb_u32(entry.color);
      auto const& r{entry.rect};
      clear.clear_rect = {pixel(r.left), pixel(r.top), pixel(r.right), pixel(r.bottom)};
    }
    image->clears.clear();
    image->pending_clear = false;
  };
  if (image->target && image->pending_clear && h.generation) {
    auto& clear       = initial_clears_.emplace_back();
    clear.target      = image->rt;
    clear.clear.color = {0, 0, 0, 0};
  }
  if (h.generation) {
    if (image->target) apply_clears();
    return h;
  }
  auto& p = image->pixels;
  if (!image->target && !image->handle.generation && !image->mip.generation) {
    // Compare source bytes, not paths: scripts may replace a file between loads.
    std::scoped_lock lock{published_mutex};
    for (auto& old: images) {
      if (
        image->encoded.empty()
        || old.use_count() != 1
        || old->target
        || !warmup.valid(old->ticket, old->queue_id)
        || epoch_.expired(old->stamp)
        || old->keyed != image->keyed
        || old->pad_to_power != image->pad_to_power
        || old->encoded != image->encoded
      )
        continue;
      image->handle         = old->handle;
      image->premult_handle = old->premult_handle;
      image->src_width      = old->src_width;
      image->src_height     = old->src_height;
      image->opaque_bounds  = old->opaque_bounds;
      image->has_semi_alpha = old->has_semi_alpha;
      image->all_opaque     = old->all_opaque;
      image->mip            = old->mip;
      image->cost           = old->cost;
      old                   = image;
      ++hits_;
      if (h.generation) {
        std::vector<std::uint8_t>().swap(p.rgba);
        return h;
      }
      break;
    }
  }
  if (!image->target && !p.native_levels && p.rgba.empty()) {
    if (image->encoded.empty()) return {};
    // A later mip request or device restore must reproduce the first upload.
    auto decoded = engine::image::decode(image->encoded);
    if (!decoded) {
      if (hooks_.failure) hooks_.failure("Texture restore failed");
      return {};
    }
    engine::image::apply_color_key(*decoded, image->keyed);
    p = std::move(*decoded);
  }
  // D3DX_DEFAULT stretches to power-of-two dimensions while preserving normalized UVs.
  if (
    !image->target
    && !p.native_levels
    && image->pad_to_power
    && p.width
    && p.height
    && (!std::has_single_bit(p.width) || !std::has_single_bit(p.height))
  ) {
    auto const                w{std::bit_ceil(p.width)}, height_out{std::bit_ceil(p.height)};
    std::vector<std::uint8_t> scaled(static_cast<std::size_t>(w) * height_out * 4);
    for (unsigned y{}; y < height_out; ++y) {
      auto const row{static_cast<std::size_t>(y) * p.height / height_out * p.width};
      for (unsigned x{}; x < w; ++x) {
        auto const from{row + static_cast<std::size_t>(x) * p.width / w};
        auto const to{static_cast<std::size_t>(y) * w + x};
        ranges::copy_n(p.rgba.data() + from * 4, 4, scaled.data() + to * 4);
      }
    }
    p = {.width = w, .height = height_out, .rgba = std::move(scaled)};
  }
  // Invalidated targets keep their residency entry across resize.
  bool const add = !image->mip.generation
                && !image->handle.generation
                && (!image->auto_scale || !ranges::contains(images, image));
  if (image->target) {
    auto const s =
      image->auto_scale && scale > 1.f && !gfx::uses_logical_canvas(present.filter)
        ? ranges::max(
            1.f, ranges::min({scale, 4096.f / static_cast<float>(p.width), 4096.f / static_cast<float>(p.height)})
          )
        : 1.f;
    image->target_scale = s;
    image->rt_width     = s == 1.f ? p.width : static_cast<unsigned>(std::lround(static_cast<float>(p.width) * s));
    image->rt_height    = s == 1.f ? p.height : static_cast<unsigned>(std::lround(static_cast<float>(p.height) * s));
    image->rt_format    = gfx::pixel_format::rgba8_unorm;
    image->rt           = checked(with_renderer([&](auto& gpu) {
      return gpu.create_render_target({image->rt_width, image->rt_height, true, 1, image->rt_format});
    }));
    if (!image->rt.generation) return {};
    h = checked(with_renderer([&](auto& gpu) { return gpu.render_target_texture(image->rt); }));
    if (!h.generation) {
      release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(image->rt); }));
      image->rt = {};
      return {};
    }
    // Linear filtering can reach outside the logical viewport into the power-of-two padding.
    auto& clear       = initial_clears_.emplace_back();
    clear.target      = image->rt;
    clear.clear.color = {0, 0, 0, 0};
    apply_clears();
  } else {
    auto const upload = image->upload_view(mip);
    auto       result = with_renderer([&](auto& gpu) {
      return gpu.create_texture(upload.width, upload.height, upload.format, upload.data, upload.desc);
    });
    if (!result && result.error() == error::unsupported_format && p.native_levels) {
      // Preserve legacy DXT files whose top level Direct3D cannot represent.
      if (auto decoded = engine::image::decode(image->encoded)) {
        p = std::move(*decoded);
        image->remember_alpha();
        return resolve(image, mip);
      }
    }
    h = checked(std::move(result));
    if (!h.generation) return {};
    auto const bytes = upload.data.size();
    auto const cost  = bytes + (upload.desc.generate_mipmaps ? bytes / 3 : 0);
    resident_       += cost;
    image->cost     += cost;
    uploaded_       += bytes;
    with_renderer([&](auto& gpu) { cache_alpha(gpu, *image); });
    std::vector<std::uint8_t>().swap(p.rgba);
  }
  if (add) images.push_back(image);
  return h;
}

auto RenderSession::resolve(std::shared_ptr<GpuEffect> const& effect) -> gfx::ShaderHandle {
  if (!effect || !active()) return {};
  if (!effect->handle.generation) {
    effect->handle = checked(with_renderer([&](auto& gpu) { return gpu.create_shader(effect->program); }));
    if (effect->handle.generation) effects.push_back(effect);
  }
  return effect->handle;
}

auto RenderSession::collect() -> void {
  arena_.reset();
  instances_.clear();
  begin_sweep();
  resume_warmup();
  if (frames % 120 == 119) refresh_budget_ = true;
}

auto RenderSession::area(gfx::Region r) const -> gfx::Region {
  auto const s     = active_scale();
  auto       pixel = [s](long v) { return static_cast<int>(std::lround(static_cast<float>(v) * s)); };
  return {pixel(r.left), pixel(r.top), pixel(r.right), pixel(r.bottom)};
}

auto RenderSession::pass(bool clearing) -> gfx::RenderPass& {
  auto [x, y, w, h] = viewport;
  auto rect         = area({x, y, x + w, y + h});
  if (!clearing && !frame.passes.empty()) {
    auto& last = frame.passes.back();
    // prepare_frame splits any reads of the active target after texture resolution.
    if (
      last.target == current
      && last.viewport == rect
      && last.logical_width == static_cast<float>(w)
      && last.logical_height == static_cast<float>(h)
    )
      return last;
  }
  auto& p = frame.passes.emplace_back();

  p.clear.enabled       = false;
  p.clear_depth.enabled = false;
  p.target              = current;
  p.set_canvas_light(canvas, canvas_format_, present.hdr, [&] {
    return with_renderer([](auto& gpu) { return gpu.telemetry().display_hdr; });
  });
  p.viewport       = rect;
  p.logical_width  = static_cast<float>(w);
  p.logical_height = static_cast<float>(h);
  return p;
}

auto RenderSession::release_scratch() noexcept -> void {
  last_present_.reset();
  for (auto target: {preview.canvas, preview.layer})
    if (target.generation)
      release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(target); }));
  for (auto const& entry: replicas_)
    for (auto value: {entry.private_target, entry.history})
      if (value.generation)
        release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(value); }));
  replicas_.clear();
  active_replicas_ = 0;
  preview          = {};
  for (auto const& entry: scratch_)
    if (!with_renderer([&](auto& gpu) { return gpu.destroy_render_target(entry.target); })) failed = true;
  scratch_.clear();
  if (text_layer_.generation) {
    release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(text_layer_); }));
    text_layer_ = {};
  }
}

auto RenderSession::scratch_for(gfx::RenderTargetHandle target) -> gfx::RenderTargetHandle {
  auto     format = target == canvas ? canvas_format_ : gfx::pixel_format::rgba8_unorm;
  unsigned w = device.width, h = device.height;
  if (target == canvas) {
    w = static_cast<unsigned>(std::lround(static_cast<float>(width) * scale));
    h = static_cast<unsigned>(std::lround(static_cast<float>(height) * scale));
  } else if (target != output) {
    auto const it = ranges::find_if(images, [&](auto const& image) { return image->rt == target; });
    if (it == images.end()) {
      if (hooks_.failure) hooks_.failure("Unknown snapshot target");
      return {};
    }
    format = (*it)->rt_format;
    w      = (*it)->rt_width;
    h      = (*it)->rt_height;
  }
  for (auto const& entry: scratch_)
    if (entry.width == w && entry.height == h && entry.format == format) return entry.target;
  auto const rt = checked(with_renderer([&](auto& gpu) { return gpu.create_render_target({w, h, false, 1, format}); }));
  scratch_.push_back({w, h, rt, format});
  return rt;
}

auto RenderSession::display_quad(math::Mat4 const& matrix, math::Vec2 extent) -> std::array<gfx::Vertex2d, 4> {
  auto const [w, h] = extent;
  auto vertex       = [&](float u, float v) {
    auto const& m = matrix.m;
    float       x = w * u, y = h * v;
    auto        row = [&](unsigned i) { return x * m[0][i] + y * m[1][i] + m[3][i]; };
    auto        div = row(3);
    if (!std::isfinite(div) || div == 0) return gfx::Vertex2d{};
    return gfx::Vertex2d{row(0) / div, row(1) / div, row(2) / div, u, v, 0xffffffffu};
  };
  return {vertex(0, 0), vertex(1, 0), vertex(0, 1), vertex(1, 1)};
}

auto RenderSession::transform_canvas(math::Mat4 const& matrix, bool effect) -> void {
  if (!canvas.generation || (!effect && matrix.m == math::identity().m)) return;
  auto temp = scratch_for(canvas);
  if (!temp.generation) return;
  auto texture = checked(with_renderer([&](auto& gpu) { return gpu.render_target_texture(temp); }));
  if (!texture.generation) return;
  auto& copy         = frame.passes.emplace_back();
  copy.target        = temp;
  copy.copy_source   = canvas;
  copy.clear.enabled = copy.clear_depth.enabled = false;
  auto& output_pass                             = frame.passes.emplace_back();
  output_pass.target                            = canvas;
  output_pass.clear.enabled                     = true;
  output_pass.clear_depth.enabled               = false;
  output_pass.logical_width                     = static_cast<float>(width);
  output_pass.logical_height                    = static_cast<float>(height);
  output_pass.viewport                          = {
    0,
    0,
    static_cast<int>(std::lround(static_cast<float>(width) * scale)),
    static_cast<int>(std::lround(static_cast<float>(height) * scale))
  };
  auto& draw     = output_pass.draws.emplace_back();
  draw.primitive = gfx::topology::triangle_strip;
  draw.cull      = gfx::cull_mode::none;
  if (effect) draw.shader = binding;
  draw.texture = texture;
  draw.sampler = gfx::sampler_mode::linear_clamp;
  auto quad    = display_quad(matrix, {static_cast<float>(width), static_cast<float>(height)});
  draw.vertices.assign(quad.begin(), quad.end());
}

auto RenderSession::prepare_frame() -> void {
  auto before = drill ? chrono::steady_clock::now() : chrono::steady_clock::time_point{};
  if (preview.capture && !batches_.empty()) preview.valid = false;
  for (auto const& item: pending_) {
    auto& batch  = item.batch == batches_.size() ? frame : batches_[item.batch];
    auto& draw   = batch.passes[item.pass].draws[item.draw];
    draw.texture = resolve(item.image, item.mip);
    if (!item.image->glyph) item.image->bind_texture(draw, item.mip);
  }
  if (drill) {
    times.resolve += chrono::duration<double, std::milli>(chrono::steady_clock::now() - before).count();
    for (auto& batch: batches_) batch.timings = &times;
    frame.timings = &times;
  }
  pending_.clear();
  // A feedback copy can split one pass into many. Convert tracked draw addresses
  // to stream ordinals first. Clear and copy passes add no draw commands.
  auto const relocate = preview.capture && preview.valid && !preview.meshes.empty();
  if (relocate) {
    auto base = 0uz, run = 0uz;
    for (auto i = 0uz; i < frame.passes.size(); ++i) {
      while (run < preview.meshes.size() && preview.meshes[run].pass == i) {
        auto& mesh  = preview.meshes[run++];
        mesh.offset = base + mesh.draw;
      }
      base += frame.passes[i].draws.size();
    }
    if (run != preview.meshes.size()) preview.reject(DrawSnapshot::Reason::geometry);
  }
  // Only change pass indices after all pending draws have been resolved.
  if (!initial_clears_.empty()) {
    auto& first = batches_.empty() ? frame : batches_.front();
    first.passes.insert_range(first.passes.begin(), initial_clears_);
    initial_clears_.clear();
  }
  auto const snapshot_feedback = [&](gfx::RenderFrame& batch, bool replay = false) {
    for (auto& pass: batch.passes)
      for (auto& run: pass.draws)
        if (run.instance_count) run.instances = std::span(instances_).subspan(run.instance_offset, run.instance_count);
    gfx::RenderTargetHandle previous{};
    gfx::TextureHandle      texture{};
    snapshots_ += gfx::snapshot_feedback(batch, [&](auto target) {
      if (previous == target && texture.generation) return texture;
      previous = target;
      texture  = checked(with_renderer([&](auto& gpu) { return gpu.render_target_texture(target); }));
      return texture;
    }, [&](auto target) { return scratch_for(target); }, [&](auto target) {
      // Even an SDR destination inversion needs a private, ordered backdrop during replay.
      return replay || (canvas_format_ == gfx::pixel_format::rgba16_float && target == canvas);
    });
  };
  for (auto& batch: batches_) {
    snapshot_feedback(batch);
    if (hooks_.submitted) hooks_.submitted(batch.passes.size());
    if (!with_renderer([&](auto& gpu) { return gpu.submit(batch); })) {
      failed = true;
      if (!with_renderer([&](auto& gpu) { return gpu.telemetry(); }).device_removed)
        if (hooks_.failure) hooks_.failure("Graphics batch submission failed");
      break;
    }
    passes += batch.passes.size();
    recycle(batch);
  }
  batches_.clear();
  snapshot_feedback(frame);
  // Trace authoritative submissions at the boundary before presentation-only
  // feedback passes and history preservation copies are inserted.
  if (hooks_.submitted && (!frame.passes.empty() || !frame.presents.empty())) hooks_.submitted(frame.passes.size());
  if (preview.capture && preview.valid && canvas_format_ != gfx::pixel_format::rgba16_float)
    snapshot_feedback(frame, true);
  if (relocate && preview.valid) {
    auto base = 0uz, run = 0uz;
    for (auto i = 0uz; i < frame.passes.size(); ++i) {
      auto const end = base + frame.passes[i].draws.size();
      while (run < preview.meshes.size() && preview.meshes[run].offset < end) {
        auto& mesh = preview.meshes[run++];
        mesh.pass  = i;
        mesh.draw  = mesh.offset - base;
      }
      base = end;
    }
    if (run != preview.meshes.size()) preview.reject(DrawSnapshot::Reason::geometry);
  }
}

// Scale the scene once, then continue the ordered 2D draw stream at output resolution.
// Never move glyphs past a depth dependency, canvas readback or offscreen pass.
auto RenderSession::compose_text() -> void {
  auto const factor = text_scale();
  if (
    factor <= 1
    || frame.presents.size() != 1
    || frame.presents.front().source != canvas
    || frame.presents.front().config.stretch_fill
  )
    return;
  auto        first = frame.passes.size();
  std::size_t offset{};
  for (auto i = frame.passes.size(); i > 0; --i) {
    auto const& pass = frame.passes[i - 1];
    if (
      pass.target != canvas
      || pass.copy_source.generation
      || pass.backdrop.generation
      || !pass.meshes.empty()
      || !pass.sprites.empty()
    )
      break;
    bool barrier{};
    for (auto j = pass.draws.size(); j > 0; --j) {
      auto const& draw = pass.draws[j - 1];
      if (draw.depth_test || draw.depth_write || draw.projected || draw.shader.shader.generation) {
        barrier = true;
        break;
      }
      if (draw.glyph) {
        first  = i - 1;
        offset = j - 1;
      }
    }
    if (barrier || pass.clear.enabled || pass.clear_depth.enabled) break;
  }
  if (first == frame.passes.size()) return;
  if (!text_layer_.generation) {
    text_layer_ = checked(with_renderer([&](auto& gpu) {
      return gpu.create_render_target({device.width, device.height, false, 1, canvas_format_});
    }));
    if (!text_layer_.generation) return;
  }
  auto const x        = (static_cast<float>(device.width) - static_cast<float>(width) * factor) * .5f;
  auto const y        = (static_cast<float>(device.height) - static_cast<float>(height) * factor) * .5f;
  auto       map_rect = [&](gfx::Region r) -> gfx::Region {
    if (!(r.right > r.left && r.bottom > r.top)) r = {0, 0, width, height};
    auto pixel = [&](int v, float origin) {
      if (present.filter == gfx::present_filter::integer_nearest) origin = std::floor(origin);
      return static_cast<int>(std::lround(origin + static_cast<float>(v) * factor));
    };
    return {pixel(r.left, x), pixel(r.top, y), pixel(r.right, x), pixel(r.bottom, y)};
  };
  gfx::RenderFrame tail;
  tail.timings = frame.timings;
  for (auto i = first; i < frame.passes.size(); ++i) {
    auto& src         = frame.passes[i];
    auto& dst         = tail.passes.emplace_back();
    dst.target        = text_layer_;
    dst.clear.enabled = dst.clear_depth.enabled = false;
    dst.viewport                                = map_rect(src.viewport);
    dst.logical_width                           = src.logical_width > 0 ? src.logical_width : static_cast<float>(width);
    dst.logical_height = src.logical_height > 0 ? src.logical_height : static_cast<float>(height);
    dst.emissive_gain  = src.emissive_gain;
    dst.ui_nits        = src.ui_nits;
    auto const begin   = src.draws.begin() + static_cast<std::ptrdiff_t>(i == first ? offset : 0);
    dst.draws.assign(std::make_move_iterator(begin), std::make_move_iterator(src.draws.end()));
    src.draws.erase(begin, src.draws.end());
    for (auto& draw: dst.draws)
      if (draw.scissor != gfx::Region{}) draw.scissor = map_rect(draw.scissor);
  }
  frame.passes.resize(first + 1);
  auto& scene_pass        = frame.presents.front();
  auto  final             = scene_pass;
  final.source            = text_layer_;
  final.config.filter     = gfx::present_filter::integer_nearest;
  final.config.enable_cas = false;
  final.config.aa         = gfx::present_aa::none;
  tail.presents.push_back(final);
  scene_pass.destination             = text_layer_;
  // Keep the intermediate in canvas space. Apply HDR encoding only once, after text.
  scene_pass.config.output_override  = gfx::hdr_output::sdr;
  scene_pass.config.calibration_step = 0;
  if (preview.capture) preview.measure(frame, false, true, false);
  capture_draws(frame, false);
  if (!with_renderer([&](auto& gpu) { return gpu.submit(frame); })) failed = true;
  passes += frame.passes.size();
  recycle(frame);
  frame = std::move(tail);
}

auto DrawSnapshot::resolve_player(ecs::Point next, bool known) noexcept -> bool {
  if (!player || (known && !next.finite())) return false;
  input_pending = !known || player->hold;
  player->to    = input_pending ? player->from : next;
  // Contact guards apply only to this display slot. Keep the native endpoint intact
  // so the next sampled direction can release a guard without rerunning game logic.
  for (auto& track: tracks) track.guarded = false;
  auto const sweep = [&] {
    auto blocked = false;
    for (auto const& beam: beams) {
      if (ecs::safe_beam(*player, beam.nodes, beam.next, player->radius + beam.radius)) continue;
      auto const& key = beam.nodes.front().key;
      for (auto& track: tracks) {
        auto const& pose = track.pose;
        if (pose.role == ecs::TrackRole::enemy_shot && pose.key.manager == key.manager && pose.key.object == key.object)
          track.guarded = true;
      }
      blocked = true;
    }
    for (auto& track: tracks) {
      auto const& pose = track.pose;
      if (!pose.lethal || (pose.role != ecs::TrackRole::enemy_shot && pose.role != ecs::TrackRole::enemy)) continue;
      if (!ecs::safe(*player, pose, player->radius + pose.radius)) {
        track.guarded = true;
        blocked       = true;
      }
    }
    return blocked;
  };
  if (player->lethal && sweep() && (player->to.x != player->from.x || player->to.y != player->from.y)) {
    player->to    = player->from;
    input_pending = true;
    sweep();
  }
  for (auto& track: tracks) {
    auto& pose = track.pose;
    if (pose.role != ecs::TrackRole::player) continue;
    if (pose.key != player->key || pose.hold) track.guarded = true;
    else pose.to = player->to;
  }
  resolved = true;
  return true;
}

auto
DrawSnapshot::attach(std::size_t child, ecs::MotionSnapshot const& parent, ecs::Point origin, double turn, bool inherit)
  -> void {
  auto&      track = tracks[child];
  auto&      p     = track.pose;
  auto const local = p.from - origin, delta = inherit ? ecs::Point{} : p.to - p.from;
  auto const center = origin + (parent.to - parent.from);
  auto const base   = nodes.size();
  nodes.push_back({
    .key = parent.key, .first = {origin},
         .last = {center, turn},
         .omega = turn
  });
  nodes.push_back(
    {.key        = p.key,
     .parent_key = parent.key,
     .first      = {local},
     .last       = {local + ecs::Pose{{}, -turn}.transform(delta)},
     .parent     = base}
  );
  track.node = base + 1;
  composed.resize(nodes.size());
  p.to      = ecs::Pose{center, turn}.transform(local) + delta;
  p.smooth  = false;
  p.easing  = 0;
  // The linear-interpolation remainder is bounded by max |p''| / 8.
  p.padding = (turn * turn * (std::hypot(local.x, local.y) + std::hypot(delta.x, delta.y))
               + 2. * std::abs(turn) * std::hypot(delta.x, delta.y))
            / 8.;
}

auto DrawSnapshot::bind_followers() -> void {
  auto remember = [&](ecs::MotionSnapshot const& anchor) {
    if (history.entries.size() >= capacity || history.find(anchor.key)) return;
    auto const* old   = prior.find(anchor.key);
    auto&       entry = history.entries.emplace_back(old ? *old : ecs::MotionHistory{});
    entry.track       = tracks.size();
    static_cast<void>(entry.push(anchor, tick));
    history.index[history.slot(anchor.key)] = static_cast<unsigned>(history.entries.size());
  };
  if (player) remember(*player);
  for (auto const& enemy: enemies) remember(enemy);
  for (auto i = 0uz; i < tracks.size(); ++i) {
    auto& track = tracks[i];
    auto& pose  = track.pose;
    if (pose.role != ecs::TrackRole::visual || pose.hold || track.node != ecs::PoseNode::root) continue;
    auto const* h = history.find(pose.key);
    if (!h || h->count < 3) continue;
    auto const follows = [&](ecs::MotionSnapshot const& anchor) {
      auto const* a = history.find(anchor.key);
      if (!a || a->count < 3 || anchor.key.manager != pose.key.manager) return false;
      auto const offset = pose.from - anchor.from;
      auto       moved  = false;
      for (auto j = 1uz; j + 1 < h->points.size(); ++j) {
        auto const d = (h->points[j] - a->points[j]) - offset;
        if (d.x != 0 || d.y != 0) return false;
        moved |= a->points[j].x != anchor.from.x || a->points[j].y != anchor.from.y;
      }
      return moved || (offset.x == 0. && offset.y == 0.);
    };
    if (player && follows(*player)) attach(i, *player, player->from, 0., true);
    else
      for (auto const& enemy: enemies) {
        if (!follows(enemy)) continue;
        auto const* sample = history.find(enemy.key);
        auto const& source = sample && sample->track < tracks.size() ? tracks[sample->track].pose : enemy;
        attach(i, source, source.from, 0., true);
        break;
      }
  }
}

auto DrawSnapshot::prepare_motion() -> void {
  bind_followers();
  for (auto i = 0uz; i < tracks.size(); ++i) {
    auto const& p = tracks[i].pose;
    if (p.cohort && !p.hold && !p.planned && !p.easing && tracks[i].node == ecs::PoseNode::root) order.push_back(i);
  }
  auto const group = [&](std::size_t i) {
    auto const& p = tracks[i].pose;
    return std::pair{p.role, p.cohort};
  };
  ranges::sort(order, {}, group);
  for (auto remaining = std::span{order}; !remaining.empty();) {
    auto const key   = group(remaining.front());
    auto const size  = static_cast<std::size_t>(ranges::find_if(remaining, [&](auto i) {
      return group(i) != key;
    }) - remaining.begin());
    auto const batch = remaining.first(size);
    remaining        = remaining.subspan(size);
    if (size < 3) continue;
    sources.clear();
    destinations.clear();
    for (auto i: batch) {
      sources.push_back(tracks[i].pose.from);
      destinations.push_back(tracks[i].pose.to);
    }
    auto const fit = ecs::Similarity::fit(sources, destinations);
    if (!fit || (fit->angle == 0. && fit->scale == 1.)) continue;
    auto const map = ecs::Pose{fit->end, fit->angle, fit->scale};
    // Accept only fits within float vertex rounding at the current raster magnitude.
    if (!ranges::all_of(batch, [&](auto i) {
      auto const& p     = tracks[i].pose;
      auto const  error = map.transform(p.from - fit->start) - p.to;
      return std::hypot(error.x, error.y) <= affine_tolerance * ranges::max(1., std::hypot(p.to.x, p.to.y));
    }))
      continue;
    auto const rate  = std::hypot(std::log(fit->scale), fit->angle);
    auto const chord = std::hypot(1. - fit->scale * std::cos(fit->angle), fit->scale * std::sin(fit->angle));
    if (chord == 0.) continue;
    for (auto i: batch) {
      auto&      p      = tracks[i].pose;
      auto const travel = map.transform(p.from - fit->start) - p.from;
      auto const error  = p.to - p.from - travel;
      auto const drift  = std::hypot(error.x, error.y) / fit->scale;
      // Bound the exponential path's second derivative, including the blended residual.
      p.padding         = ranges::max(1., fit->scale)
                        * rate
                        * (rate * (std::hypot(travel.x, travel.y) / chord + drift) + 2. * drift)
                        / 8.;
      p.smooth          = false;
      tracks[i].ring    = rings.size();
    }
    rings.push_back(*fit);
  }
}

auto DrawSnapshot::project(double u) noexcept -> bool {
  if (!valid || !(u >= last_phase && u < 1.) || projected.size() != original.size()) return false;
  for (auto& node: nodes)
    if (player && node.parent == ecs::PoseNode::root && node.key == player->key)
      node.last.center = node.first.center + (player->to - player->from);
  if (!ecs::compose(nodes, composed, u)) return false;
  for (auto const& track: tracks) {
    auto const  index  = track.index;
    auto const& p      = track.pose;
    auto const  fixed  = track.guarded || p.hold || u == 0.;
    auto        offset = ecs::Point{};
    if (!fixed) {
      if (track.node != ecs::PoseNode::root) offset = composed[track.node].center - p.from;
      else if (track.ring != ecs::PoseNode::root) offset = rings[track.ring].at(p.from, p.to, u) - p.from;
      else offset = p.at(u) - p.from;
    }
    if (!offset.finite()) return false;
    auto const affine   = !fixed && (p.omega != 0. || p.ratio_x != 1. || p.ratio_y != 1.);
    auto const rotation = affine ? p.omega * u : 0.;
    auto const scale_at = [&](double ratio) {
      return p.linear_scale ? std::lerp(1., ratio, u) : ecs::interpolate_scale(1., ratio, u);
    };
    auto const sx = affine ? scale_at(p.ratio_x) : 1.;
    auto const sy = affine ? scale_at(p.ratio_y) : 1.;
    auto       xx = 1., xy = 0., yx = 0., yy = 1.;
    if (affine) {
      auto const c = std::cos(p.angle), s = std::sin(p.angle);
      auto const a = std::cos(p.angle + rotation), b = std::sin(p.angle + rotation);
      xx = a * sx * c + b * sy * s;
      xy = a * sx * s - b * sy * c;
      yx = b * sx * c - a * sy * s;
      yy = b * sx * s + a * sy * c;
    }
    auto const transform = [&](float& x, float& y) {
      if (affine) {
        auto const dx = x - p.pivot.x, dy = y - p.pivot.y;
        x = static_cast<float>(p.pivot.x + offset.x + xx * dx + xy * dy);
        y = static_cast<float>(p.pivot.y + offset.y + yx * dx + yy * dy);
      } else {
        x += static_cast<float>(offset.x);
        y += static_cast<float>(offset.y);
      }
      return std::isfinite(x) && std::isfinite(y);
    };
    if (track.count) {
      if (vertices.size() != slice.size() || index > slice.size() || track.count > slice.size() - index) return false;
      for (auto j = index; j < index + track.count; ++j) {
        auto& dst = slice[j];
        dst       = vertices[j];
        if (!fixed && !transform(dst.x, dst.y)) return false;
      }
      continue;
    }
    if (index >= original.size()) return false;
    auto& dst = projected[index];
    dst       = original[index];
    if (fixed) continue;
    if (!transform(dst.x, dst.y)) return false;
    if (dst.mode == gfx::sprite_mode::transformed_quad) {
      if (!transform(dst.z, dst.w) || !transform(dst.h, dst.origin_x) || !transform(dst.origin_y, dst.angle_rad))
        return false;
    } else if (affine) {
      dst.w         *= static_cast<float>(sx);
      dst.h         *= static_cast<float>(sy);
      dst.origin_x  *= static_cast<float>(sx);
      dst.origin_y  *= static_cast<float>(sy);
      dst.angle_rad += static_cast<float>(rotation);
    }
  }
  return true;
}

auto RenderSession::capture_draws(gfx::RenderFrame& src, bool tail) -> void {
  auto& snapshot = preview;
  if (!snapshot.capture || !snapshot.valid || snapshot.tracks.empty()) return;
  auto reject = [&] { snapshot.reject(DrawSnapshot::Reason::resource); };
  if (src.presents.size() != 1 || src.passes.empty() || instances_.size() > DrawSnapshot::capacity) return reject();
  auto const& present_pass = src.presents.front();
  auto const  split        = !tail && text_layer_.generation && present_pass.destination == text_layer_;
  auto const  source       = tail ? text_layer_ : canvas;
  if (present_pass.source != source || (!split && present_pass.destination != output)) return reject();
  if (!tail) {
    snapshot.original  = instances_;
    snapshot.projected = snapshot.original;
    snapshot.with_text = split;
  }
  auto allocate = [&](gfx::RenderTargetHandle& target, gfx::RenderTargetDesc desc) {
    if (target.generation) return true;
    auto result = with_renderer([&](auto& gpu) { return gpu.create_render_target(desc); });
    if (!result) return false;
    target = *result;
    return true;
  };
  if (!allocate(
        snapshot.canvas,
        {static_cast<unsigned>(std::lround(static_cast<float>(width) * scale)),
         static_cast<unsigned>(std::lround(static_cast<float>(height) * scale)),
         true,
         static_cast<std::uint8_t>(canvas_antialias ? 4 : 1),
         canvas_format_}
      ))
    return reject();
  if (split && !allocate(snapshot.layer, {device.width, device.height, false, 1, canvas_format_})) return reject();
  auto& copy                   = tail ? snapshot.text : snapshot.scene;
  copy                         = src;
  copy.timings                 = nullptr;
  auto const target            = tail ? snapshot.layer : snapshot.canvas;
  copy.presents.front().source = target;
  if (split) copy.presents.front().destination = snapshot.layer;
  // Replay the original pass order. A render target handle includes its generation.
  // Establish all aliases first, so a read before the first write can see H[k-1].
  if (!tail) active_replicas_ = 0;
  auto find = [&](gfx::RenderTargetHandle logical) -> Replica* {
    for (auto& entry: std::span{replicas_}.first(active_replicas_))
      if (entry.logical == logical) return &entry;
    return nullptr;
  };
  auto texture = [&](gfx::RenderTargetHandle value) {
    return with_renderer([&](auto& gpu) { return gpu.render_target_texture(value); }).value_or(gfx::TextureHandle{});
  };
  auto seen_canvas = tail;
  for (auto const& pass: src.passes) {
    if (pass.target == source) {
      // Device::clear_render_target materializes the full canvas rectangle.
      // Both the implicit and explicit full clear erase the previous slice.
      auto const full = area({0, 0, width, height});
      if (!seen_canvas && (!pass.clear.enabled || (pass.clear_rect != gfx::Region{} && pass.clear_rect != full)))
        return reject();
      seen_canvas = true;
      continue;
    }
    if (tail || !pass.target.generation || pass.target == output) return reject();
    if (find(pass.target)) continue;
    gfx::RenderTargetDesc desc{};
    auto const persistent = ranges::find_if(images, [&](auto const& image) { return image->rt == pass.target; });
    if (persistent != images.end()) {
      auto const& image = **persistent;
      desc              = {image.rt_width, image.rt_height, true, 1, image.rt_format};
    } else {
      auto const scratch = ranges::find(scratch_, pass.target, &Snapshot::target);
      if (scratch == scratch_.end() || !pass.copy_source.generation) return reject();
      desc = {scratch->width, scratch->height, false, 1, scratch->format};
    }
    if (active_replicas_ >= gfx::submission_capacity) return reject();
    if (active_replicas_ == replicas_.size()) replicas_.emplace_back();
    auto& entry = replicas_[active_replicas_++];
    if (entry.logical != pass.target) {
      for (auto old: {entry.private_target, entry.history})
        if (old.generation) release_resource(with_renderer([&](auto& gpu) { return gpu.destroy_render_target(old); }));
      entry = {.logical = pass.target, .desc = desc};
    }
    if (!allocate(entry.private_target, desc)) return reject();
    entry.original    = texture(pass.target);
    entry.replacement = texture(entry.private_target);
    if (!entry.original.generation || !entry.replacement.generation) return reject();
    entry.version = 0;
    entry.seed    = !pass.copy_source.generation && (!pass.clear.enabled || pass.clear_rect != gfx::Region{});
  }
  if (!seen_canvas) return reject();
  auto const canvas_texture = texture(canvas);
  auto const local_canvas   = texture(snapshot.canvas);
  auto       remap          = [&](gfx::TextureHandle& handle) {
    if (!handle.generation) return;
    if (handle == canvas_texture) {
      handle = local_canvas;
      return;
    }
    for (auto& entry: std::span{replicas_}.first(active_replicas_)) {
      if (entry.original != handle) continue;
      if (!entry.version) entry.seed = true;
      handle = entry.replacement;
      return;
    }
  };
  for (auto& pass: copy.passes) {
    for (auto& mesh: pass.meshes) {
      if (mesh.blend == gfx::blend_mode::inv_destrgb && !pass.backdrop.generation) return reject();
      remap(mesh.texture);
    }
    if (pass.copy_source == canvas) pass.copy_source = snapshot.canvas;
    else if (auto* entry = find(pass.copy_source)) {
      if (!entry->version) entry->seed = true;
      pass.copy_source = entry->private_target;
    }
    auto* writer = find(pass.target);
    pass.target  = writer ? writer->private_target : target;
    remap(pass.backdrop);
    for (auto& group: pass.sprites) {
      if (group.blend == gfx::blend_mode::inv_destrgb && !pass.backdrop.generation) return reject();
      for (auto& input: group.shader.textures) remap(input);
      remap(group.texture);
    }
    for (auto& draw: pass.draws) {
      remap(draw.texture);
      // Projected background vertices, skin palettes and shader constants are
      // owned by the copied draw. Index spans can still alias an external arena.
      for (auto& input: draw.shader.textures) remap(input);
      if (!draw.indices.empty() || (draw.blend == gfx::blend_mode::inv_destrgb && !pass.backdrop.generation))
        return reject();
      if (!draw.scratch.empty()) {
        draw.vertices.assign_range(draw.scratch);
        draw.scratch = {};
      }
      if (!draw.instances.empty()) {
        if (
          draw.instance_offset > snapshot.projected.size()
          || draw.instances.size() > snapshot.projected.size() - draw.instance_offset
        )
          return reject();
        draw.instances = std::span{snapshot.projected}.subspan(draw.instance_offset, draw.instances.size());
      }
    }
    if (writer) ++writer->version;
  }
  if (tail) return;
  // A triangle merge can move the entire run. Bind only after the last merge, in
  // pass order, and copy any untracked triangles interleaved with tracked ones too.
  auto run = 0uz;
  for (auto i = 0uz; i < copy.passes.size() && run < snapshot.meshes.size(); ++i) {
    auto& rows = copy.passes[i].draws;
    for (auto j = 0uz; j < rows.size() && run < snapshot.meshes.size(); ++j) {
      auto&      draw  = rows[j];
      auto const begin = snapshot.vertices.size();
      while (run < snapshot.meshes.size()) {
        auto& mesh = snapshot.meshes[run];
        if (mesh.pass != i || mesh.draw != j) break;
        if (snapshot.vertices.size() == begin) {
          if (draw.vertices.empty() || draw.vertices.size() > DrawSnapshot::capacity * 6 - snapshot.vertices.size())
            return reject();
          snapshot.vertices.append_range(draw.vertices);
        }
        for (auto& track: std::span{snapshot.tracks}.subspan(mesh.first, mesh.count)) {
          if (track.index > draw.vertices.size() || track.count > draw.vertices.size() - track.index) return reject();
          track.index += begin;
        }
        mesh.offset = begin;
        ++run;
      }
    }
  }
  if (run != snapshot.meshes.size()) return reject();
  snapshot.slice = snapshot.vertices;
  for (auto const& mesh: snapshot.meshes) {
    auto& draw = copy.passes[mesh.pass].draws[mesh.draw];
    if (draw.vertices.empty()) continue;
    draw.scratch = std::span{snapshot.slice}.subspan(mesh.offset, draw.vertices.size());
    draw.vertices.clear();
  }
  // Seed a private history exactly once per logic anchor, before its first overwrite.
  // Every display slice starts from the same immutable surface, including after a failed present.
  std::vector<gfx::RenderPass> preserve, restore;
  for (auto& entry: std::span{replicas_}.first(active_replicas_)) {
    if (!entry.seed) continue;
    auto desc       = entry.desc;
    desc.with_depth = false;
    if (!allocate(entry.history, desc)) return reject();
    auto blit = [](auto from, auto to) {
      return gfx::RenderPass{
        .target = to, .clear = {.enabled = false}, .clear_depth = {.enabled = false}, .copy_source = from
      };
    };
    preserve.push_back(blit(entry.logical, entry.history));
    restore.push_back(blit(entry.history, entry.private_target));
  }
  if (!preserve.empty()) {
    src.passes.insert_range(src.passes.begin(), preserve);
    copy.passes.insert_range(copy.passes.begin(), restore);
  }
}

auto RenderSession::try_present_extra(
  std::uint64_t            tick,
  std::uint64_t            epoch,
  double                   u,
  chrono::nanoseconds remaining,
  ExtraBudget              budget,
  bool                     base
) -> bool {
  namespace chrono = std::chrono;
  auto& snapshot   = preview;
  snapshot.gpu.record(std::exchange(snapshot.samples.extra.ready, {}));
  budget.cpu     = ranges::max(budget.cpu, snapshot.cpu.p99);
  budget.gpu     = ranges::max(budget.gpu, snapshot.gpu.p99);
  budget.present = ranges::max(budget.present, snapshot.present.p99);
  auto skip      = [&] {
    ++snapshot.skipped;
    return false;
  };
  if (
    failed
    || !last_present_
    || !snapshot.committed
    || snapshot.tick != tick
    || snapshot.epoch != epoch
    || !budget.admits(remaining)
    || (overlay && overlay->visible())
  )
    return skip();
  auto const start  = chrono::steady_clock::now();
  auto const moving = snapshot.valid && !snapshot.tracks.empty();
  if (base && !moving) return skip();
  if (moving && !snapshot.project(u)) return skip();
  if (!moving && snapshot.last_phase > 0) return skip();
  if (!budget.admits(
        remaining - chrono::duration_cast<chrono::nanoseconds>(chrono::steady_clock::now() - start)
      ))
    return skip();
  auto const shown = with_renderer([&](auto& gpu) {
    auto const split = moving && snapshot.with_text;
    if (!gpu.extra_ready(slot.pending, split)) return false;
    slot.pending = false;
    auto& scene  = moving ? snapshot.scene : snapshot.repeat;
    snapshot.measure(scene, true, true, !split);
    if (!gpu.submit(scene)) return false;
    if (split) {
      snapshot.measure(snapshot.text, true, false, true);
      if (!gpu.submit(snapshot.text)) return false;
    }
    auto const submitted = chrono::steady_clock::now();
    if (base) {
      snapshot.cpu.record(chrono::duration_cast<chrono::nanoseconds>(submitted - start));
      return true;
    }
    auto const presented = gpu.present_extra();
    auto const finished  = chrono::steady_clock::now();
    snapshot.cpu.record(chrono::duration_cast<chrono::nanoseconds>(submitted - start));
    snapshot.present.record(chrono::duration_cast<chrono::nanoseconds>(finished - submitted));
    if (!presented) failed = true;
    if (device.window && presented.value_or(false)) slot.submitted();
    return presented.value_or(false);
  });
  if (!shown) return skip();
  if (moving) {
    snapshot.last_phase = u;
    ++snapshot.submitted;
  } else ++snapshot.held;
  return true;
}

// A display-only slot must not re-enter script rendering or lose the composited text layer.
auto RenderSession::repeat_present() -> bool {
  if (!last_present_ || failed) return false;
  wait_for_slot();
  if (!last_present_ || failed) return false;
  auto& repeat = preview.repeat;
  repeat.presents.assign(1, *last_present_);
  if (failed || !with_renderer([&](auto& gpu) { return gpu.submit(repeat); })) return false;
  auto const start = chrono::steady_clock::now();
  if (!present_frame()) return false;
  present_time = chrono::duration_cast<chrono::nanoseconds>(chrono::steady_clock::now() - start);
  if (device.window) slot.submitted();
  collect();
  ++frames;
  return true;
}

auto RenderSession::flush() -> void {
  prepare_frame();
  if (
    present.separate_text
    && device.width > static_cast<unsigned>(width)
    && device.height > static_cast<unsigned>(height)
  )
    compose_text();
  if (frame.presents.size() == 1 && frame.presents.front().destination == output) {
    last_present_ = frame.presents.front();
    if (preview.capture) {
      preview.measure(frame, false, frame.presents.front().source != text_layer_, true);
      preview.repeat.presents.assign(1, *last_present_);
      capture_draws(frame, preview.with_text);
    }
    preview.committed = preview.capture;
    preview.capture   = false;
  } else if (preview.capture && !frame.passes.empty()) preview.valid = false;
  if (!frame.passes.empty() || !frame.presents.empty()) {
    if (!with_renderer([&](auto& gpu) { return gpu.submit(frame); })) {
      failed = true;
      if (!with_renderer([&](auto& gpu) { return gpu.telemetry(); }).device_removed)
        if (hooks_.failure) hooks_.failure("Graphics frame submission failed");
    }
    passes += frame.passes.size();
    recycle(frame);
    spare_.clear();
    spare_.swap(returned_);
    ranges::reverse(spare_);
    queued_draws = 0;
    queued_bytes = 0;
    break_sprites();
    frame = {};
  }
}

auto RenderSession::readback(gfx::RenderTargetHandle handle, image::Image& image, std::optional<gfx::Region> rect)
  -> bool {
  auto& w    = image.width;
  auto& h    = image.height;
  auto& data = image.rgba;
  if (!with_renderer([&](auto& gpu) { return gpu.readback_rgba(handle, w, h, data); })) return false;
  // Only script targets expose logical pixels. Keep raw canvas/output captures physical.
  auto const it =
    ranges::find_if(images, [&](auto const& item) { return item->rt == handle && item->target_scale > 1.f; });
  if (it != images.end()) {
    auto const& target = **it;
    int const   right = static_cast<int>(target.pixels.width), bottom = static_cast<int>(target.pixels.height);
    auto const  crop = rect.value_or(gfx::Region{0, 0, right, bottom});
    int const   x0 = ranges::max(0, crop.left), y0 = ranges::max(0, crop.top);
    int const   x1 = ranges::min(right, crop.right), y1 = ranges::min(bottom, crop.bottom);
    if (x0 >= x1 || y0 >= y1 || w != target.rt_width || h != target.rt_height) return false;
    // Round absolute edges so adjacent crops share a boundary even at fractional scales.
    auto edge = [&](int n) { return static_cast<unsigned>(std::lround(static_cast<float>(n) * target.target_scale)); };
    auto const stride = w;
    w                 = static_cast<unsigned>(x1 - x0);
    h                 = static_cast<unsigned>(y1 - y0);
    for (int y = y0; y < y1; ++y) {
      auto const top = edge(y), end = edge(y + 1);
      for (int x = x0; x < x1; ++x) {
        auto const              left = edge(x), limit = edge(x + 1);
        auto const              count = (limit - left) * (end - top);
        std::array<unsigned, 4> sum{};
        for (auto v = top; v < end; ++v)
          for (auto u = left; u < limit; ++u)
            for (unsigned c = 0; c < 4; ++c) sum[c] += data[4uz * (v * stride + u) + c];
        auto const dst = 4uz * (static_cast<unsigned>(y - y0) * w + static_cast<unsigned>(x - x0));
        for (unsigned c = 0; c < 4; ++c) data[dst + c] = static_cast<std::uint8_t>((sum[c] + count / 2) / count);
      }
    }
    data.resize(4uz * w * h);
    return true;
  }
  if (rect) {
    gfx::Region r{
      ranges::max(0, rect->left),
      ranges::max(0, rect->top),
      ranges::min(static_cast<int>(w), rect->right),
      ranges::min(static_cast<int>(h), rect->bottom)
    };
    if (r.left >= r.right || r.top >= r.bottom) return false;
    auto stride = w;
    w           = static_cast<unsigned>(r.right - r.left);
    h           = static_cast<unsigned>(r.bottom - r.top);
    for (unsigned y = 0; y < h; ++y) {
      auto const dst = 4uz * y * w;
      auto const src = 4uz * ((static_cast<unsigned>(r.top) + y) * stride + static_cast<unsigned>(r.left));
      if (src != dst) ranges::copy(std::span{data}.subspan(src, 4uz * w), data.data() + dst);
    }
    data.resize(4uz * w * h);
  }

  return true;
}

auto RenderSession::save_bitmap(std::string const& path, image::Image const& image) -> bool {
  return save_image(path, image, 0);
}

auto RenderSession::save_image(std::string const& path, image::Image const& image, int format) -> bool {
  auto encoded = image::encode_image(image, format);
  return encoded && vfs::write_file_atomic(path, *encoded, false);
}

auto RenderSession::report_capture(image::Image const& pixels, std::string& report) -> bool {
  auto const& data = pixels.rgba;
  auto const  w = pixels.width, h = pixels.height;
  if (!w || !h || data.size() % 4 || static_cast<std::uint64_t>(w) * h != data.size() / 4) return false;
  unsigned           nonblack = 0, colored = 0;
  bool               grayscale{true};
  int                darkest{255}, lightest{};
  unsigned long long sum = 0;
  for (std::size_t i = 0; i < data.size(); i += 4) {
    int r = data[i], g = data[i + 1], b = data[i + 2];
    nonblack += r + g + b != 0;
    grayscale = grayscale && r == g && g == b;
    darkest   = ranges::min(darkest, r);
    lightest  = ranges::max(lightest, r);
    colored  += ranges::max({r, g, b}) - ranges::min({r, g, b}) > 8;
    sum      += static_cast<unsigned>(54 * r + 183 * g + 19 * b);
  }
  release_scratch();
  epoch_.advance();
  if (!finish_retirements()) return false;
  std::size_t cpu = 0, encoded = 0, baseline = 0;
  for (auto const& image: images) {
    cpu     += image->pixels.rgba.capacity();
    encoded += image->encoded.capacity();
    if (!image->target) baseline += static_cast<std::size_t>(image->pixels.width) * image->pixels.height * 4;
  }
  report += std::format(
    "memory local={} used={} nonlocal={} shared_used={} uma={} soft={} rgba_baseline={} rgba_retained={} encoded={} "
    "uploads_bytes={} hits={} epoch={} retired={} arena_pages={}\n",
    budget_.local,
    budget_.used,
    budget_.shared,
    budget_.shared_used,
    static_cast<int>(budget_.uma),
    budget_.soft_limit(),
    baseline,
    cpu,
    encoded,
    uploaded_,
    hits_,
    epoch_.current,
    retired_,
    arena_.pages()
  );
  auto t  = with_renderer([&](auto& gpu) { return gpu.telemetry(); });
  report += std::format(
    "warp backend={} adapter={} is_warp={} debug_active={} debug_error_count={} pending_retirements={} "
    "device_removed={} "
    "recoveries={} frames={} size={}x{} nonblack={} colored={} mean_luma={:.2f} draws={} meshes={} fx={} "
    "glyphs={} fonts={} targets={} passes={} snapshots={}\n",
    device_owner_->backend() == backend_kind::opengl   ? "opengl"
    : device_owner_->backend() == backend_kind::vulkan ? "vulkan"
    : device_owner_->backend() == backend_kind::d3d12  ? "d3d12"
                                                       : "d3d11",
    t.adapter_name.c_str(),
    static_cast<int>(t.is_warp),
    static_cast<int>(t.debug_layer_active),
    t.debug_error_count,
    t.pending_retirements,
    static_cast<int>(t.device_removed),
    recoveries,
    frames,
    w,
    h,
    nonblack,
    colored,
    static_cast<double>(sum) / (256. * w * h),
    draws,
    meshes,
    shaders,
    letters,
    fonts,
    targets,
    passes,
    snapshots_
  );

  return frames
      && nonblack
      && (colored || (grayscale && lightest - darkest > 8))
      && (!device.prefer_warp
          || t.is_warp
          || device_owner_->backend() == backend_kind::vulkan
          || device_owner_->backend() == backend_kind::opengl)
      && !t.debug_error_count
      && !t.pending_retirements
      && !t.device_removed
      && !recoveries
      && !failed;
}

auto trim_quad(gfx::SpriteInstance& q, GpuImage const& image) noexcept -> bool {
  if (
    !image.src_width
    || !image.src_height
    || image.all_opaque
    || image.target
    || image.glyph
    || q.mode != gfx::sprite_mode::transformed_quad
  )
    return true;
  auto const& box{image.opaque_bounds};
  if (!box.valid) return false;
  auto const unit{[](float v) { return v >= 0 && v <= 1; }};
  if (!unit(q.u0) || !unit(q.u1) || !unit(q.v0) || !unit(q.v1) || q.u0 == q.u1 || q.v0 == q.v1) return true;

  // A non-affine quad has a discontinuity along the original triangle diagonal.
  // Moving that diagonal would change interpolation even inside the retained area.
  auto const affine{[](float a, float b, float c, float d) {
    auto const scale{ranges::max({1.f, std::abs(a), std::abs(b), std::abs(c), std::abs(d)})};
    return std::abs((a - b) + (d - c)) <= scale * affine_tolerance;
  }};
  if (!affine(q.x, q.z, q.h, q.origin_y) || !affine(q.y, q.w, q.origin_x, q.angle_rad)) return true;

  struct Axis {
    float& first;
    float& last;
  };

  struct Interval {
    unsigned lo, hi;
  };

  auto const clip{[](Axis axis, Interval bounds, unsigned size) {
    auto const [lo, hi] = bounds;
    auto& [a, z]        = axis;
    auto const lower{static_cast<float>(lo - ranges::min(lo, trim_margin_texels)) / static_cast<float>(size)};
    auto const upper{static_cast<float>(ranges::min(size, hi + trim_margin_texels)) / static_cast<float>(size)};
    a = ranges::clamp(a, lower, upper);
    z = ranges::clamp(z, lower, upper);
  }};
  auto const src{q};
  clip({q.u0, q.u1}, {box.min_x, box.max_x}, image.src_width);
  clip({q.v0, q.v1}, {box.min_y, box.max_y}, image.src_height);
  if (q.u0 == q.u1 || q.v0 == q.v1) return false;
  if (q.u0 == src.u0 && q.u1 == src.u1 && q.v0 == src.v0 && q.v1 == src.v1) return true;

  struct Corner {
    float& x;
    float& y;
  };

  auto const corner = [&](math::Vec2 uv, Corner dest) {
    auto const [u, v] = uv;
    auto const tx     = (u - src.u0) / (src.u1 - src.u0);
    auto const ty     = (v - src.v0) / (src.v1 - src.v0);
    dest.x            = std::lerp(std::lerp(src.x, src.z, tx), std::lerp(src.h, src.origin_y, tx), ty);
    dest.y            = std::lerp(std::lerp(src.y, src.w, tx), std::lerp(src.origin_x, src.angle_rad, tx), ty);
  };
  corner({q.u0, q.v0}, {q.x, q.y});
  corner({q.u1, q.v0}, {q.z, q.w});
  corner({q.u0, q.v1}, {q.h, q.origin_x});
  corner({q.u1, q.v1}, {q.origin_y, q.angle_rad});
  return true;
}

auto RenderSession::submit_vertices(VertexStream stream, std::shared_ptr<GpuImage> const& owner) -> void {
  auto const [type, count, vertices, indices, format, sprite, linear] = stream;
  if (count == 0) return;
  if (
    count < 0 || !vertices || format < 0 || format > 3 || type < Primitive::points || type > Primitive::triangle_fan
  ) {
    failed = true;
    return;
  }
  auto*      image       = owner.get();
  // Preserve each textured 2D quad's UV bounds. Untextured strips can still batch as lists.
  bool const atlas_strip = type == Primitive::triangle_strip
                        && count == 2
                        && image
                        && !format
                        && fill == fill_solid
                        && !image->glyph
                        && !binding.shader.generation;
  auto const size = atlas_strip ? 4uz
                    : static_cast<std::size_t>(count) * (type == Primitive::points ? 1 : type <= Primitive::line_strip ? 2 : 3);
  auto const bytes =
    size * (format == 3 ? sizeof(gfx::SkinVertex) : sizeof(gfx::Vertex2d)) + binding.cbuffer_bytes.size() + 512;
  auto const required = type == Primitive::line_strip     ? static_cast<std::size_t>(count) + 1
                      : type >= Primitive::triangle_strip ? static_cast<std::size_t>(count) + 2
                                                          : size;
  if (bytes > std::numeric_limits<unsigned>::max() || (!indices.empty() && indices.size() < required)) {
    failed = true;
    return;
  }
  auto const     mode  = static_cast<gfx::blend_mode>(blend);
  bool const     hdr   = current == canvas && canvas_format_ == gfx::pixel_format::rgba16_float;
  // A subtraction run can require an extra MAX draw before the next draw or at batch end.
  unsigned const slots = 1u + static_cast<unsigned>(hdr && gfx::subtractive(mode));
  if (queued_draws + slots >= gfx::submission_capacity || queued_bytes > std::numeric_limits<unsigned>::max() - bytes) {
    batches_.push_back(std::move(frame));
    frame        = {};
    queued_draws = 0;
    queued_bytes = 0;
    break_sprites();
  }
  queued_bytes += bytes;
  bool previous =
    std::exchange(adjacent_sprite, false) && last_image == image && !(hdr && mode == gfx::blend_mode::inv_destrgb);
  last_image = image;
  auto& rows = pass(false).draws;
  if (!rows.capacity() && !spare_.empty()) {
    rows.swap(spare_.back());
    spare_.pop_back();
  }
  auto mip     = image
              && !image->target
              && (object_filters[2] < 0
                    ? (image->mipmap == preload::MipmapMode::inherit ? format != 0
                                                                     : image->mipmap == preload::MipmapMode::on)
                    : object_filters[2] > 0);
  auto publish = [&](gfx::Draw2d& d) {
    queued_draws += slots;
    ++draws;
    adjacent_sprite = !image || !image->target;
    if (!image) return;
    if (!image->glyph && d.texture.generation) epoch_.touch(image->stamp);
    else pending_.push_back({batches_.size(), frame.passes.size() - 1, rows.size() - 1, owner, mip});
  };
  auto sampler = format ? gfx::sampler_mode::anisotropic_wrap : gfx::resolve_sprite_sampler(sprite_filter, linear);
  if (ranges::any_of(object_filters, [](int f) { return f >= 0; })) {
    unsigned const fallback  = format ? 3u : sampler == gfx::sampler_mode::point_wrap ? 1u : 2u;
    auto           filter_id = [&](unsigned i, unsigned default_mode) {
      auto const id = object_filters[i];
      return id < 0 || id > 3 ? default_mode : static_cast<unsigned>(id);
    };
    constexpr auto first = std::to_underlying(gfx::sampler_mode::object_first);
    static_assert(first + 63 == std::to_underlying(gfx::sampler_mode::object_last));
    auto const filters = filter_id(0, fallback) | (filter_id(1, fallback) << 2u) | (filter_id(2, mip ? 2u : 0u) << 4u);
    sampler            = std::bit_cast<gfx::sampler_mode>(static_cast<std::uint8_t>(first + filters));
  }
  bool strip = type == Primitive::triangle_strip && count == 2, list = type == Primitive::triangles && count % 2 == 0;
  if (
    !format
    && !mip
    && (sprite || fill == fill_solid)
    && (strip || list)
    && indices.empty()
    && !depth
    && cull == cull_none
    && fill != fill_point
    && fill != fill_wireframe
    && !binding.shader.generation
    && (!image || (!image->glyph && !image->target))
  ) {
    auto src     = static_cast<TransformedVertex const*>(vertices);
    auto corners = [&](int i) {
      auto* v = src + static_cast<std::ptrdiff_t>(i) * 3;
      return std::array{v[0], v[list ? 2 : 1], v[list ? 1 : 2], v[list ? 5 : 3]};
    };
    // A shared corner must match bit for bit, including signed zero.
    auto bits  = [](TransformedVertex const& vertex) { return std::bit_cast<std::array<std::uint32_t, 7>>(vertex); };
    bool valid = true;
    for (int i = 0; i < count; i += 2) {
      auto const* q = src + static_cast<std::ptrdiff_t>(i) * 3;
      if (q[0].diffuse_color != q[1].diffuse_color || (list && q[1].position.x != q[4].position.x)) {
        valid = false;
        break;
      }
      if (list && (bits(q[1]) != bits(q[4]) || bits(q[2]) != bits(q[3]))) {
        valid = false;
        break;
      }
      auto v = corners(i);
      if (
        v[0].diffuse_color != v[1].diffuse_color
        || v[0].diffuse_color != v[2].diffuse_color
        || v[0].diffuse_color != v[3].diffuse_color
        || v[0].texcoord.x != v[2].texcoord.x
        || v[0].texcoord.y != v[1].texcoord.y
        || v[3].texcoord.x != v[1].texcoord.x
        || v[3].texcoord.y != v[2].texcoord.y
      ) {
        valid = false;
        break;
      }
    }
    if (valid) {
      auto can_merge = [&] {
        if (!previous || rows.empty()) return false;
        auto const& back = rows.back();
        return back.instance_count
            && back.blend == mode
            && back.profile == profile
            && back.sampler == sampler
            && back.alpha_threshold == threshold
            && back.comparison == comparison;
      };
      auto const start{instances_.size()};
      auto       trim{
        image
        && gfx::zero_alpha_identity(mode)
        && sampler < gfx::sampler_mode::object_first
        && sampler != gfx::sampler_mode::anisotropic_wrap
        && (!image->pad_to_power || image->handle.generation)
      };
      if (trim) {
        if (!image->src_width) image->remember_alpha();
        auto const& bounds{image->opaque_bounds};
        trim = !image->all_opaque && !image->target && !image->glyph
            && (!bounds.valid || bounds.min_x > trim_margin_texels || bounds.min_y > trim_margin_texels
                || bounds.max_x + trim_margin_texels < image->src_width
                || bounds.max_y + trim_margin_texels < image->src_height);
      }
      for (int j = 0; j < count; j += 2) {
        auto v = corners(j);
        auto x = [&](int i) { return gfx::pixel_edge(v[static_cast<unsigned>(i)].position.x, viewport.x); };
        auto y = [&](int i) { return gfx::pixel_edge(v[static_cast<unsigned>(i)].position.y, viewport.y); };
        gfx::SpriteInstance quad{
          x(0),
          y(0),
          x(1),
          y(1),
          x(2),
          y(2),
          x(3),
          y(3),
          v[0].texcoord.x,
          v[0].texcoord.y,
          v[3].texcoord.x,
          v[3].texcoord.y,
          v[0].diffuse_color,
          gfx::sprite_mode::transformed_quad
        };
        if (!trim || trim_quad(quad, *image)) {
          auto const shift = ecs::Point{static_cast<double>(viewport.x), static_cast<double>(viewport.y)};
          if (preview.drawing) {
            auto pose  = *preview.drawing;
            pose.pivot = pose.pivot - shift;
            preview.mark(instances_.size(), pose);
          } else if (!preview.pending.empty()) {
            auto const index = static_cast<std::size_t>(j) / 2;
            if (index >= preview.pending.size()) preview.valid = false;
            else {
              auto pose  = preview.pending[index];
              pose.pivot = pose.pivot - shift;
              preview.mark(instances_.size(), pose);
            }
          }
          instances_.push_back(quad);
        }
      }
      if (instances_.size() == start) return;
      if (!can_merge()) {
        auto& run           = rows.emplace_back();
        run.instance_offset = start;
        run.blend           = mode;
        run.profile         = profile;
        run.sampler         = sampler;
        run.alpha_threshold = threshold;
        run.comparison      = comparison;
        if (image) image->bind_texture(run, false);
        publish(run);
      }
      rows.back().instance_count += instances_.size() - start;
      adjacent_sprite             = true;
      return;
    }
  }
  auto& draw           = rows.emplace_back();
  draw.shader          = binding;
  draw.glyph           = image && image->glyph;
  draw.profile         = profile;
  draw.blend           = mode;
  draw.depth_test      = depth;
  draw.depth_write     = depth && write_depth;
  draw.alpha_threshold = threshold;
  draw.comparison      = comparison;
  draw.cull = cull == cull_ccw ? gfx::cull_mode::back : cull == cull_cw ? gfx::cull_mode::front : gfx::cull_mode::none;
  draw.projected = format != 0;
  // Legacy samplers wrap scrolling UVs. Glyph atlas pages always clamp.
  draw.sampler =
    draw.glyph && sampler < gfx::sampler_mode::object_first
      ? (!present.separate_text && gfx::uses_logical_canvas(present.filter) ? gfx::sampler_mode::point_clamp
                                                                            : gfx::sampler_mode::linear_clamp)
      : sampler;
  if (draw.projected) {
    draw.fog               = fog.enabled && std::isfinite(fog.start) && std::isfinite(fog.end) ? fog : gfx::FogParams{};
    draw.camera.view       = math::mul(world, view);
    draw.camera.projection = math::mul(draw.camera.view, projection);
    // D3D9 projected vertices have integer sample centers. The fixed-function
    // path needs half a logical pixel in clip space, scaled by each vertex's w.
    // Pre-transformed vertices already go through pixel_edge. Effects own their projection.
    if (!draw.shader.shader.generation && viewport.width > 0 && viewport.height > 0) {
      auto const dx = 1.f / static_cast<float>(viewport.width);
      auto const dy = 1.f / static_cast<float>(viewport.height);
      for (auto& row: draw.camera.projection.m) {
        row[0] += row[3] * dx;
        row[1] -= row[3] * dy;
      }
    }
  }
  draw.primitive = type == Primitive::points     ? gfx::topology::points
                 : atlas_strip                   ? gfx::topology::triangle_strip
                 : type <= Primitive::line_strip ? gfx::topology::lines
                                                 : gfx::topology::triangles;
  if (draw.primitive == gfx::topology::triangles) {
    draw.wireframe = fill == fill_wireframe;
    if (fill == fill_point) draw.primitive = gfx::topology::points;
  }
  if (format == 3) draw.skin.reserve(size);
  auto vertices_out     = arena_.allocate<gfx::Vertex2d>(format == 3 ? 0 : size);
  draw.scratch          = vertices_out;
  auto const light_dir  = format == 2 && lighting ? math::normalize(light.direction) : math::Vec3{};
  auto       normal_mat = world;
  if (format == 2 && lighting) {
    math::Mat4 inv{};
    if (inverse(&inv, nullptr, &world)) normal_mat = math::transpose(inv);
  }
  std::size_t next = 0;
  auto        emit = [&](int i) {
    if (!indices.empty()) i = static_cast<unsigned short>(indices[static_cast<unsigned>(i)]);
    if (format == 3) {
      draw.skin.push_back(static_cast<gfx::SkinVertex const*>(vertices)[i]);
      return;
    }
    if (format == 0) {
      // Transformed positions already include the camera clip origin. The hardware viewport adds it back once.
      auto& v              = static_cast<TransformedVertex const*>(vertices)[i];
      vertices_out[next++] = {
        gfx::pixel_edge(v.position.x, binding.vertex ? 0 : viewport.x),
        gfx::pixel_edge(v.position.y, binding.vertex ? 0 : viewport.y),
        v.position.z,
        v.texcoord.x,
        v.texcoord.y,
        v.diffuse_color
      };
      return;
    }
    if (format == 1) {
      auto& v              = static_cast<LitVertex const*>(vertices)[i];
      vertices_out[next++] = {v.position.x, v.position.y, v.position.z, v.texcoord.x, v.texcoord.y, v.diffuse_color};
      return;
    }
    auto& v = static_cast<NormalVertex const*>(vertices)[i];
    float lambert{}, highlight{};
    if (lighting) {
      auto const n      = math::mul(math::Vec4{v.normal.x, v.normal.y, v.normal.z, 0}, normal_mat);
      auto const normal = math::normalize(math::Vec3{n.x, n.y, n.z});
      lambert           = ranges::max(0.f, -math::dot(normal, light_dir));
      if (specular && lambert > 0 && material.power > 0) {
        auto const half_vector = math::normalize(
          math::Vec3{-view.m[0][2] - light_dir.x, -view.m[1][2] - light_dir.y, -view.m[2][2] - light_dir.z}
        );
        highlight = std::pow(ranges::max(0.f, math::dot(normal, half_vector)), material.power);
      }
    }
    auto channel = [&](float ColorValue::* component) {
      if (!lighting) return 1.f;
      return material.emissive.*component
           + material.diffuse.*component * lambert * (light.diffuse.*component)
           + material.ambient.*component * (light.ambient.*component)
           + material.specular.*component * highlight * (light.specular.*component);
    };
    math::Color const color{
      channel(&ColorValue::r), channel(&ColorValue::g), channel(&ColorValue::b), lighting ? material.diffuse.a : 1.f
    };
    vertices_out[next++] = {v.position.x, v.position.y, v.position.z, v.texcoord.x, v.texcoord.y, color.to_argb_u32()};
  };
  if (atlas_strip) {
    for (int i{}; i < 4; ++i) emit(i);
  } else
    for (int i = 0; i < count; ++i) switch (type) {
      case Primitive::triangles:
        emit(i * 3);
        emit(i * 3 + 1);
        emit(i * 3 + 2);
        break;
      case Primitive::triangle_strip:
        emit(i + (i % 2));
        emit(i + 1 - (i % 2));
        emit(i + 2);
        break;
      case Primitive::triangle_fan:
        emit(0);
        emit(i + 1);
        emit(i + 2);
        break;
      case Primitive::lines:
        emit(i * 2);
        emit(i * 2 + 1);
        break;
      case Primitive::line_strip:
        emit(i);
        emit(i + 1);
        break;
      case Primitive::points: emit(i); break;
      }
  auto capture_mesh = [&] {
    if (!preview.valid || (!preview.drawing && preview.pending.empty())) return;
    auto const total = rows.back().scratch.size();
    if (format || !next || total < next || (!preview.drawing && preview.pending.size() * 6 != next)) {
      preview.reject(DrawSnapshot::Reason::geometry);
      return;
    }
    auto const first  = preview.tracks.size();
    // The resolved pass is authoritative, including inherited effects. Custom vertex
    // programs may still expect local positions and supply their own WORLD matrix.
    auto       record = [&](std::size_t index, ecs::MotionSnapshot pose, std::size_t length) {
      if (binding.vertex) pose.freeze();
      pose.pivot = pose.pivot - ecs::Point{static_cast<double>(viewport.x), static_cast<double>(viewport.y)};
      preview.mark(index, pose, length);
    };
    if (preview.drawing) record(total - next, *preview.drawing, next);
    else
      for (auto j = 0uz; j < preview.pending.size(); ++j) record(total - next + j * 6, preview.pending[j], 6);
    preview.meshes.push_back(
      {.pass = frame.passes.size() - 1, .draw = rows.size() - 1, .first = first, .count = preview.tracks.size() - first}
    );
  };
  if (image) image->bind_texture(draw, mip);
  if (previous && rows.size() > 1 && gfx::merge_triangles(arena_, rows[rows.size() - 2], draw)) {
    if (image && !image->glyph && draw.texture.generation) epoch_.touch(image->stamp);
    rows.pop_back();
    capture_mesh();
    adjacent_sprite = true;
    return;
  }
  capture_mesh();
  publish(draw);
  meshes  += format >= 2;
  shaders += static_cast<bool>(binding.shader.generation);
  letters += draw.glyph;
}
}  // namespace engine::session
