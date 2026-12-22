module;
#ifdef _WIN32
#  include <cstdlib>
#endif
module dnc.engine.session.preload;
import std;
import dnc.engine.assets.unicode;

namespace engine::preload {
auto Queue::start(
  PreloadManifest     manifest,
  jobs::JobSystem&    jobs,
  content::Catalog&   catalog,
  vfs::FileSystem&    files,
  std::wstring const& root
) -> status {
  std::lock_guard control(control_);
  reset_locked();
  ++queue_id_;
  catalog_              = &catalog;
  state_                = std::make_unique<State>();
  fonts_                = std::move(manifest.fonts);
  auto const generation = catalog.ticket();
  for (auto& path: manifest.textures) {
    ++state_->pending;
    if (!jobs.post_compute([state = state_, &catalog, &files, root, generation, path = std::move(path)] {
      struct Done {
        State& state;
        ~Done() { --state.pending; }
      } done{*state};
      if (state->cancelled || !catalog.valid(generation)) return;
      DecodedTexture        item;
      auto                  entry = catalog.resolve(files, path, root, item.ticket);
      constexpr std::size_t limit = 128u << 20u;
      if (!entry || item.ticket != generation || !entry->size || entry->size > limit) return;
      item.encoded.resize(entry->size);
      if (!entry->read(item.encoded) || state->cancelled) return;
      auto const header = image::probe(item.encoded);
      if (!header || std::uint64_t{header->width} * header->height > (limit - item.encoded.size()) / 4) return;
      auto decoded = image::decode(item.encoded);
      if (!decoded) return;
      item.keyed = bmp_color_key(path);
      image::apply_color_key(*decoded, item.keyed);
      item.path             = path;
      item.pixels           = std::move(*decoded);
      auto const      bytes = item.encoded.size() + item.pixels.rgba.size();
      std::lock_guard lock(state->mutex);
      if (state->cancelled || !catalog.valid(item.ticket) || bytes > limit - state->bytes) return;
      state->bytes += bytes;
      state->ready.push_back(std::move(item));
    })) {
      --state_->pending;
      reset_locked();
      return std::unexpected(error::platform_unavailable);
    }
  }
  return {};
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

auto
Queue::configure(jobs::JobSystem& jobs, content::Catalog& catalog, vfs::FileSystem& files, std::wstring const& root)
  -> void {
#ifdef _WIN32
  char*       name{};
  std::size_t length{};
  if (_dupenv_s(&name, &length, "DNC_PRELOAD") != 0 || !name) return;
  auto file = text::from_utf8(name);
  std::free(name);
#else
  auto const* name = std::getenv("DNC_PRELOAD");
  if (!name) return;
  auto file = text::from_utf8(name);
#endif
  if (!file) return;
  auto bytes = vfs::read_file_bytes(*file);
  if (!bytes || bytes->empty()) return;
  PreloadManifest  manifest;
  std::string_view input(reinterpret_cast<char const*>(bytes->data()), bytes->size());
  while (!input.empty()) {
    auto const end  = input.find('\n');
    auto       line = input.substr(0, end);
    input.remove_prefix(end == std::string_view::npos ? input.size() : end + 1);
    if (line.ends_with('\r')) line.remove_suffix(1);
    if (line.empty() || line.starts_with('#')) continue;
    if (line.starts_with("font ")) manifest.fonts.push_back({std::string(line.substr(5)), {}});
    else if (auto path = text::from_utf8(line)) manifest.textures.push_back(vfs::canonicalize_path(root + *path));
  }
  if (!start(std::move(manifest), jobs, catalog, files, root)) return;
}

auto Residency::find_preloaded(std::wstring const& path, std::vector<std::byte> const& bytes)
  -> std::shared_ptr<GpuImage> {
  std::lock_guard lock(published_mutex);
  auto            it = published.find(path);
  if (it == published.end()) return {};
  auto item = it->second.lock();
  published.erase(it);
  if (item && warmup.valid(item->ticket, item->queue_id) && item->encoded == bytes) return item;
  return {};
}
}  // namespace engine::preload
