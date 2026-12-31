export module dnc.engine.session.preload;
import std;
export import dnc.engine.core.pacing;
import dnc.engine.core.type;
import dnc.engine.session.content;
import dnc.engine.core.job;
import dnc.engine.asset.image;
import dnc.engine.graphics;
import dnc.engine.graphics.shader;
import dnc.engine.asset.text;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

export namespace engine::preload {
enum class MipmapMode : std::uint8_t { inherit, off, on };

[[nodiscard]] constexpr auto bmp_color_key(std::string_view path) noexcept -> bool {
  if (path.size() < 4) return false;
  auto const ext = path.substr(path.size() - 4);
  return ext[0] == '.'
      && (ext[1] == 'b' || ext[1] == 'B')
      && (ext[2] == 'm' || ext[2] == 'M')
      && (ext[3] == 'p' || ext[3] == 'P');
}

struct FontWarmup {
  std::string     utf8;
  text::TextStyle style;
};

struct PreloadManifest {
  std::vector<std::string> textures;
  std::vector<FontWarmup>  fonts;
};

struct DecodedTexture {
  std::string            path;
  std::uint64_t          ticket{}, queue_id{};
  image::Image           pixels;
  std::vector<std::byte> encoded;
  bool                   keyed{};
};

// Only the main thread installs handles. A script can outlive a scene, so the
// cache keeps one reference until both the last client and GPU are finished.
struct GpuImage {
  inline static std::atomic<std::uint64_t> next_id{1};
  std::uint64_t                            image_id{next_id.fetch_add(1, std::memory_order_relaxed)};
  GpuImage()                                   = default;
  GpuImage(GpuImage const&)                    = delete;
  auto operator=(GpuImage const&) -> GpuImage& = delete;
  GpuImage(GpuImage&&)                         = default;
  auto operator=(GpuImage&&) -> GpuImage&      = default;
  ~GpuImage()                                  = default;
  image::Image                pixels;
  std::vector<std::byte>      encoded;
  bool                        keyed{};
  graphics::SceneEpoch::Stamp stamp;
  std::uint64_t               cost{}, ticket{}, queue_id{};
  bool                        target{}, glyph{}, pending_clear{};
  text::glyph_page            page;
  graphics::TextureHandle     handle{}, mip{}, premult_handle{};
  image::Image::Bounds        opaque_bounds{};
  std::uint32_t               src_width{}, src_height{};
  bool                        has_semi_alpha{}, all_opaque{};

  [[nodiscard]] auto upload_view(bool generate = false) const noexcept -> graphics::TextureUpload {
    auto const& p = pixels;
    if (p.native_levels && p.payload_offset <= encoded.size())
      return {
        p.width, p.height, p.native_format, std::span{encoded}.subspan(p.payload_offset), {.levels = p.native_levels}
      };
    return {p.width, p.height, graphics::pixel_format::rgba8_unorm, std::as_bytes(std::span{p.rgba}), {generate}};
  }

  auto remember_alpha() noexcept -> void {
    if (pixels.native_levels) {
      src_width  = pixels.width;
      src_height = pixels.height;
      return;
    }
    if (!pixels.analyzed) image::analyze_alpha(pixels);
    if (!pixels.analyzed) return;
    opaque_bounds  = pixels.opaque_bounds;
    has_semi_alpha = pixels.has_semi_alpha;
    all_opaque     = pixels.opaque;
    src_width      = pixels.width;
    src_height     = pixels.height;
  }

  auto bind_texture(graphics::Draw2d& draw, bool use_mip) const noexcept -> void {
    using enum graphics::blend_mode;
    auto const compatible{draw.blend == alpha || draw.blend == add_argb || draw.blend == premultiplied_alpha};
    auto const use_copy{
      compatible
      && premult_handle.generation
      && !target
      && !glyph
      && !use_mip
      && !draw.projected
      && !draw.shader.shader.generation
      && draw.profile != graphics::blend_profile::ph3_legacy
      && draw.sampler != graphics::sampler_mode::anisotropic_wrap
      && draw.sampler < graphics::sampler_mode::object_first
    };
    draw.texture = use_copy ? premult_handle : use_mip && !pixels.native_levels ? mip : handle;
    draw.scope   = use_copy ? graphics::alpha_scope::premultiplied : graphics::alpha_scope::straight;
  }

  bool                         auto_scale{};
  float                        target_scale{1.f};
  unsigned                     rt_width{}, rt_height{};
  graphics::RenderTargetHandle rt{};
  graphics::pixel_format       rt_format{};

  using PivotKey = std::array<int, 5>;

  struct PivotHash {
    auto operator()(PivotKey const& key) const noexcept -> std::size_t {
      auto h{0uz};
      for (auto value: key) h = (h ^ static_cast<unsigned>(value)) * 16777619uz;
      return h;
    }
  };

  mutable std::unordered_map<PivotKey, std::array<float, 2>, PivotHash> pivot_cache;
  mutable std::vector<PivotKey>                                         pivot_keys;
  mutable std::size_t                                                   pivot_next{};
  MipmapMode                                                            mipmap{};
  bool                                                                  pad_to_power{};

  struct Clear {
    std::uint32_t    color{};
    graphics::Region rect{};
  };

  std::vector<Clear> clears;
};

struct GpuEffect {
  bool                   warmed{};
  shader::Program        program;
  graphics::ShaderHandle handle{};
};

// The owning engine drains its workers before closing the catalog or VFS.
// Jobs only hold their own queue generation. Replacement cannot publish to it.
class Queue {
  struct State {
    std::atomic<bool>           cancelled{};
    std::mutex                  mutex;
    std::vector<DecodedTexture> ready;
    std::size_t                 bytes{};
    std::atomic<std::size_t>    pending{};
  };

  mutable std::mutex     control_;
  std::uint64_t          queue_id_{};
  std::shared_ptr<State> state_;
  content::Catalog*      catalog_{};
  jobs::JobSystem*       jobs_{};
  vfs::FileSystem*       files_{};
  std::string            root_;
  std::set<std::string>  scheduled_;
  auto                   enqueue_locked(std::string path) -> bool;

  std::vector<FontWarmup> fonts_;

  auto reset_locked() noexcept -> void {
    if (state_) state_->cancelled = true;
    state_.reset();
    catalog_ = nullptr;
    fonts_.clear();
  }

 public:
  Queue()                                = default;
  Queue(Queue const&)                    = delete;
  auto operator=(Queue const&) -> Queue& = delete;

  ~Queue() { cancel(); }

  auto cancel() noexcept -> void {
    std::lock_guard lock(control_);
    reset_locked();
  }

  [[nodiscard]] auto pending() const noexcept -> std::size_t {
    std::lock_guard lock(control_);
    return state_ ? state_->pending.load() : 0;
  }

  [[nodiscard]] auto has_work() const -> bool {
    std::scoped_lock control{control_};
    if (!fonts_.empty()) return true;
    if (!state_) return false;
    if (state_->pending.load()) return true;
    std::scoped_lock lock{state_->mutex};
    return !state_->ready.empty();
  }

  [[nodiscard]] auto valid(std::uint64_t ticket, std::uint64_t queue_id = 0) const -> bool {
    if (!ticket) return true;
    std::lock_guard lock(control_);
    return state_ && (!queue_id || queue_id == queue_id_) && catalog_->valid(ticket);
  }

  auto start(
    PreloadManifest    manifest,
    jobs::JobSystem&   jobs,
    content::Catalog&  catalog,
    vfs::FileSystem&   files,
    std::string const& root
  ) -> status;

  auto               enqueue(std::string path) -> void;
  [[nodiscard]] auto take_matching(std::string const& path, std::vector<std::byte> const& bytes)
    -> std::shared_ptr<GpuImage>;
  [[nodiscard]] auto take_ready(std::size_t max_count) -> std::vector<DecodedTexture>;

  auto warm_fonts(text::GlyphAtlas& atlas) -> status;

  // Optional UTF-8 list relative to the application directory. No script lookups.
  auto configure(jobs::JobSystem& jobs, content::Catalog& catalog, vfs::FileSystem& files, std::string const& root)
    -> void;
};

struct Retirement {
  std::uint64_t steps{}, resources{}, scene_changes{}, peak_ns{}, last_ns{}, pending{}, slack_ns{};
};

struct Residency {
  std::vector<std::shared_ptr<GpuImage>>              images;
  std::vector<std::shared_ptr<GpuEffect>>             effects;
  std::map<text::glyph_page, graphics::TextureHandle> old_pages;
  decltype(old_pages)::iterator                       cursor{};
  std::vector<graphics::TextureHandle>                stale_maps;
  graphics::SceneEpoch                                epoch_;
  graphics::MemoryBudget                              budget_;
  std::uint64_t                                       resident_{}, hits_{}, uploaded_{}, retired_{};
  std::size_t                                         scan_{}, oldest_{}, effect_scan_{};
  bool                                                sweeping_{}, refresh_budget_{};
  Retirement                                          retirement;
  std::uint64_t                                       cache_limit = std::numeric_limits<std::uint64_t>::max();

  pacing::BacklogPacer pacer;
  std::size_t          glyph_scan_{};

  auto needs_eviction() const noexcept -> bool {
    return resident_ > ranges::min(cache_limit, budget_.soft_limit()) && oldest_ < images.size();
  }

  auto host_work() const noexcept -> std::size_t {
    return scan_
         + effect_scan_
         + glyph_scan_
         + stale_maps.size()
         + static_cast<std::size_t>(refresh_budget_)
         + static_cast<std::size_t>(needs_eviction() && !scan_);
  }

  auto begin_maintenance(graphics::RetirementBacklog gpu) -> void {
    auto const ready       = host_work() + gpu.ready;
    auto const prev        = pacer.telemetry();
    retirement.pending     = ready + gpu.waiting_fence + gpu.cooling;
    auto const outstanding = prev.pending + prev.waiting_fence + prev.cooling;
    auto const produced =
      static_cast<std::size_t>(retirement.pending)
      - ranges::min(static_cast<std::size_t>(outstanding), static_cast<std::size_t>(retirement.pending));
    pacer.on_frame_begin(
      {.produced = produced, .ready_pending = ready, .waiting_fence = gpu.waiting_fence, .cooling = gpu.cooling}
    );
  }

  auto begin_sweep() -> void {
    if (sweeping_) return;
    sweeping_    = !images.empty() || !effects.empty() || !old_pages.empty();
    scan_        = images.size();
    oldest_      = std::numeric_limits<std::size_t>::max();
    effect_scan_ = effects.size();
    cursor       = old_pages.begin();
    glyph_scan_  = old_pages.size();
  }

  // Bound copies to one 4096-square RGBA8 page, also charged to normal residency.
  static constexpr std::uint64_t premult_budget{limit::max_premult_cache_bytes};
  std::uint64_t                  premult_bytes{};

  auto cache_alpha(auto& gpu, GpuImage& item) -> void {
    item.remember_alpha();
    auto const bytes{item.pixels.rgba.size()};
    auto const limit{ranges::min(cache_limit, budget_.soft_limit())};
    if (
      !item.has_semi_alpha
      || item.premult_handle.generation
      || !item.handle.generation
      || bytes > premult_budget - premult_bytes
      || resident_ >= limit
      || bytes > limit - resident_
    )
      return;
    auto copy{image::premultiply_rgba(item.pixels)};
    if (!copy) return;
    auto handle{gpu.create_texture(
      copy->width, copy->height, graphics::pixel_format::rgba8_unorm, std::as_bytes(std::span(copy->rgba))
    )};
    if (!handle) return;
    item.premult_handle = *handle;
    item.cost          += bytes;
    premult_bytes      += bytes;
    resident_          += bytes;
    uploaded_          += bytes;
  }

  auto upload(auto& gpu, std::span<std::shared_ptr<GpuImage> const> batch) -> status {
    std::vector<graphics::TextureUpload> uploads;
    uploads.reserve(batch.size());
    for (auto const& item: batch) {
      if (!item || item->glyph || item->target || item->handle.generation || item->mip.generation)
        return std::unexpected(error::invalid_argument);
      uploads.push_back(item->upload_view());
    }
    auto handles = gpu.create_textures(uploads);
    if (!handles) return std::unexpected(handles.error());
    std::size_t i{};
    for (auto const& item: batch) {
      item->handle = (*handles)[i++];
      epoch_.touch(item->stamp);
      item->cost = item->upload_view().data.size();
      resident_ += item->cost;
      uploaded_ += item->cost;
      cache_alpha(gpu, *item);
      std::vector<std::uint8_t>().swap(item->pixels.rgba);
      images.push_back(item);
    }
    return {};
  }

  std::atomic<std::uint64_t>                     preload_hits{};
  Queue                                          warmup;
  std::mutex                                     published_mutex;
  std::map<std::string, std::weak_ptr<GpuImage>> published;

  auto find_preloaded(std::string const& path, std::vector<std::byte> const& bytes) -> std::shared_ptr<GpuImage>;

  auto consume(auto& gpu, text::GlyphAtlas& atlas, std::size_t count = 4) -> status {
    if (auto ok = warmup.warm_fonts(atlas); !ok) return ok;
    auto ready = warmup.take_ready(count);
    if (ready.empty()) return {};
    std::vector<std::shared_ptr<GpuImage>> batch;
    for (auto& value: ready) {
      auto item      = std::make_unique<GpuImage>();
      item->pixels   = std::move(value.pixels);
      item->encoded  = std::move(value.encoded);
      item->keyed    = value.keyed;
      item->ticket   = value.ticket;
      item->queue_id = value.queue_id;
      batch.emplace_back(std::move(item));
    }
    if (auto ok = upload(gpu, batch); !ok) return ok;
    std::lock_guard lock(published_mutex);
    for (std::size_t i = 0; i < batch.size(); ++i) {
      if (warmup.valid(batch[i]->ticket, batch[i]->queue_id)) published[ready[i].path] = batch[i];
      else batch[i]->stamp = {};
    }
    return {};
  }

  auto drop_premult(GpuImage& item) -> void {
    if (!item.premult_handle.generation) return;
    stale_maps.push_back(std::exchange(item.premult_handle, {}));
    auto const bytes{std::uint64_t{item.src_width} * item.src_height * 4};
    premult_bytes -= bytes;
    item.cost     -= bytes;
    resident_     -= bytes;
  }

  auto evict(auto& gpu, std::size_t index, auto& release) -> void {
    auto&            item = images[index];
    // Only preloaded textures can still be promoted from a published weak reference.
    std::unique_lock lock{published_mutex, std::defer_lock};
    if (item->ticket) {
      lock.lock();
      if (item.use_count() != 1) return;
    }
    if (item->rt.generation) release(gpu.destroy_render_target(item->rt));
    else if (item->handle.generation) release(gpu.destroy_texture(item->handle));
    if (item->mip.generation) stale_maps.push_back(item->mip);
    drop_premult(*item);
    item->handle = {};
    item->mip    = {};
    item->rt     = {};
    resident_   -= std::exchange(item->cost, 0);
    ++retired_;
    if (oldest_ == images.size() - 1) oldest_ = index;
    if (index + 1 != images.size()) item = std::move(images.back());
    images.pop_back();
  }

  auto maintain(auto& gpu, auto release) -> bool {
    if (!stale_maps.empty()) {
      release(gpu.destroy_texture(stale_maps.back()));
      stale_maps.pop_back();
      return true;
    }
    if (refresh_budget_) {
      auto const info = gpu.telemetry();
      budget_         = graphics::memory_budget(info.luid, info.uma);
      refresh_budget_ = false;
      return true;
    }
    if (sweeping_ && glyph_scan_ && cursor != old_pages.end()) {
      --glyph_scan_;
      auto const it = cursor++;
      if (it->first.use_count() == 1) {
        release(gpu.destroy_texture(it->second));
        old_pages.erase(it);
      }
      return true;
    }
    if (effect_scan_) {
      auto& e = effects[--effect_scan_];
      if (e.use_count() == 1) {
        release(gpu.destroy_shader(e->handle));
        if (effect_scan_ + 1 != effects.size()) e = std::move(effects.back());
        effects.pop_back();
      }
      return true;
    }
    if (scan_) {
      auto const& i = images[--scan_];
      if (i.use_count() == 1) {
        if (i->target || epoch_.expired(i->stamp)) evict(gpu, scan_, release);
        else {
          // Reclaim optional copies before selecting a cold original for LRU eviction.
          // Defer destruction to the next maintenance step, just like a mip chain.
          if (resident_ > ranges::min(cache_limit, budget_.soft_limit())) drop_premult(*i);
          if (oldest_ >= images.size() || i->stamp.use < images[oldest_]->stamp.use) oldest_ = scan_;
        }
      }
      return true;
    }
    if (needs_eviction()) {
      if (images[oldest_].use_count() == 1) evict(gpu, oldest_, release);
      oldest_ = std::numeric_limits<std::size_t>::max();
      scan_   = images.size();
      return true;
    }
    sweeping_ = false;
    return false;
  }

  auto step(auto& gpu, auto on_error) -> bool {
    auto const begin    = chrono::steady_clock::now();
    auto const progress = gpu.drain_retired_step() || maintain(gpu, [&](status result) {
      if (!result) on_error();
      else ++retirement.resources;
    });
    if (!host_work()) sweeping_ = false;
    retirement.pending = host_work() + gpu.pending_retirements();
    if (progress) {
      ++retirement.steps;
      retirement.last_ns = static_cast<std::uint64_t>(
        chrono::duration_cast<chrono::nanoseconds>(chrono::steady_clock::now() - begin).count()
      );
      retirement.peak_ns = ranges::max(retirement.last_ns, retirement.peak_ns);
    }
    return progress;
  }
};
}  // namespace engine::preload
