module dnc.engine.session.preload;
import std;
import dnc.vendor.sdl;
import dnc.engine.asset.unicode;

namespace ranges = std::ranges;
namespace views = std::views;

namespace engine::preload {
auto Queue::start(
  PreloadManifest    manifest,
  jobs::JobSystem&   jobs,
  content::Catalog&  catalog,
  vfs::FileSystem&   files,
  std::string const& root
) -> status {
  std::lock_guard control(control_);
  reset_locked();
  ++queue_id_;
  catalog_ = &catalog;
  state_   = std::make_unique<State>();
  fonts_   = std::move(manifest.fonts);
  scheduled_.clear();
  jobs_  = &jobs;
  files_ = &files;
  root_  = root;
  for (auto& path: manifest.textures)
    if (!enqueue_locked(std::move(path))) {
      reset_locked();
      return std::unexpected(error::platform_unavailable);
    }
  return {};
}

auto Queue::enqueue(std::string path) -> void {
  std::scoped_lock lock{control_};
  if (state_ && scheduled_.size() < 512) static_cast<void>(enqueue_locked(std::move(path)));
}

auto Queue::enqueue_locked(std::string path) -> bool {
  if (!scheduled_.insert(path).second) return true;
  auto&       catalog    = *catalog_;
  auto&       files      = *files_;
  auto const& root       = root_;
  auto const  generation = catalog.ticket();
  ++state_->pending;
  if (!jobs_->post_compute([state = state_, &catalog, &files, root, generation, path] {
    struct Done {
      State& state;
      ~Done() { --state.pending; }
    } done{*state};
    if (state->cancelled || !catalog.valid(generation)) return;
    DecodedTexture        item;
    auto                  entry = catalog.resolve(files, path, root, item.ticket);
    constexpr std::size_t limit = 128u << 20u;
    if (!entry || item.ticket != generation || !entry->size || entry->size > limit) return;
    item.encoded.resize(static_cast<std::size_t>(entry->size));
    if (!entry->read(item.encoded) || state->cancelled) return;
    auto const header = image::probe(item.encoded);
    if (!header || std::uint64_t{header->width} * header->height > (limit - item.encoded.size()) / 4) return;
    auto decoded = image::prepare_texture(item.encoded, bmp_color_key(path));
    if (!decoded) return;
    item.keyed = bmp_color_key(path);

    item.path             = path;
    item.pixels           = std::move(*decoded);
    auto const      bytes = item.encoded.size() + item.pixels.rgba.size();
    std::lock_guard lock(state->mutex);
    if (state->cancelled || !catalog.valid(item.ticket) || bytes > limit - state->bytes) return;
    state->bytes += bytes;
    state->ready.push_back(std::move(item));
  })) {
    --state_->pending;
    scheduled_.erase(path);
    return false;
  }
  return true;
}

auto Queue::take_ready(std::size_t max_count) -> std::vector<DecodedTexture> {
  std::vector<DecodedTexture> ready;
  std::unique_lock            control(control_, std::try_to_lock);
  if (!control || !state_) return ready;
  std::unique_lock lock(state_->mutex, std::try_to_lock);
  if (!lock) return ready;
  while (max_count-- && !state_->ready.empty()) {
    auto& item     = state_->ready.back();
    state_->bytes -= item.pixels.rgba.size() + item.encoded.size();
    item.queue_id  = queue_id_;
    if (catalog_->valid(item.ticket)) ready.push_back(std::move(item));
    state_->ready.pop_back();
  }
  return ready;
}

auto Queue::warm_fonts(text::GlyphAtlas& atlas) -> status {
  std::vector<FontWarmup> fonts;
  {
    std::lock_guard lock(control_);
    fonts.swap(fonts_);
  }
  for (auto const& f: fonts) {
    if (auto ok = atlas.prewarm(f.utf8, f.style); !ok) return ok;
  }
  return {};
}

auto Queue::configure(jobs::JobSystem& jobs, content::Catalog& catalog, vfs::FileSystem& files, std::string const& root)
  -> void {
  auto const* name = SDL_getenv("DNC_PRELOAD");
  if (!start({}, jobs, catalog, files, root) || !name) return;
  auto bytes = vfs::read_file_bytes(name);
  if (!bytes || bytes->empty()) return;
  PreloadManifest   manifest;
  std::string const content(std::from_range, *bytes | views::transform([](std::byte b) {
    return std::bit_cast<char>(b);
  }));
  std::string_view  input{content};
  while (!input.empty()) {
    auto const end  = input.find('\n');
    auto       line = input.substr(0, end);
    input.remove_prefix(end == std::string_view::npos ? input.size() : end + 1);
    if (line.ends_with('\r')) line.remove_suffix(1);
    if (line.empty() || line.starts_with('#')) continue;
    if (line.starts_with("font ")) manifest.fonts.push_back({std::string(line.substr(5)), {}});
    else if (text::from_utf8(line)) manifest.textures.push_back(vfs::canonicalize_path(root + std::string(line)));
  }
  if (!start(std::move(manifest), jobs, catalog, files, root)) return;
}

auto Queue::take_matching(std::string const& path, std::vector<std::byte> const& bytes) -> std::shared_ptr<GpuImage> {
  std::scoped_lock control{control_};
  if (!state_) return {};
  std::scoped_lock lock{state_->mutex};
  auto             it = ranges::find(state_->ready, path, &DecodedTexture::path);
  if (it == state_->ready.end() || it->encoded != bytes || !catalog_->valid(it->ticket)) return {};
  state_->bytes -= it->pixels.rgba.size() + it->encoded.size();
  auto item      = std::make_unique<GpuImage>();
  item->pixels   = std::move(it->pixels);
  item->encoded  = std::move(it->encoded);
  item->keyed    = it->keyed;
  item->ticket   = it->ticket;
  item->queue_id = queue_id_;
  state_->ready.erase(it);
  return item;
}

auto Residency::find_preloaded(std::string const& path, std::vector<std::byte> const& bytes)
  -> std::shared_ptr<GpuImage> {
  std::lock_guard lock(published_mutex);
  auto            it = published.find(path);
  if (it == published.end()) {
    auto ready = warmup.take_matching(path, bytes);
    if (ready) ++preload_hits;
    return ready;
  }
  auto item = it->second.lock();
  published.erase(it);
  if (item && warmup.valid(item->ticket, item->queue_id) && item->encoded == bytes) {
    ++preload_hits;
    return item;
  }
  return {};
}
}  // namespace engine::preload
