module dnc.engine.preload;
import std;
import dnc.engine.unicode;

namespace engine::preload {
auto Queue::start(
  PreloadManifest     manifest,
  jobs::JobSystem&    jobs,
  content::Catalog&   catalog,
  vfs::FileSystem&    files,
  std::wstring const& root
) -> status {
  cancel();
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
      constexpr std::size_t limit = 128u << 20;
      if (!entry || item.ticket != generation || !entry->size || entry->size > limit) return;
      item.encoded.resize(entry->size);
      if (!entry->read(item.encoded) || state->cancelled) return;
      auto const header = image::probe(item.encoded);
      if (!header || std::uint64_t{header->width} * header->height > (limit - item.encoded.size()) / 4) return;
      auto decoded = image::decode(item.encoded);
      if (!decoded) return;
      item.keyed = path.find(L".bmp") != std::wstring::npos;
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
      cancel();
      return std::unexpected(error::platform_unavailable);
    }
  }
  return {};
}

auto Queue::take_ready(std::size_t max_count) -> std::vector<DecodedTexture> {
  std::vector<DecodedTexture> ready;
  if (!state_) return ready;
  std::unique_lock lock(state_->mutex, std::try_to_lock);
  if (!lock) return ready;
  while (max_count-- && !state_->ready.empty()) {
    auto& item     = state_->ready.back();
    state_->bytes -= item.pixels.rgba.size() + item.encoded.size();
    if (valid(item.ticket)) ready.push_back(std::move(item));
    state_->ready.pop_back();
  }
  return ready;
}

auto Queue::warm_fonts(text::GlyphAtlas& atlas) -> status {
  for (auto const& f: std::exchange(fonts_, {})) {
    if (auto ok = atlas.prewarm(f.utf8, f.style); !ok) return ok;
  }
  return {};
}

auto
Queue::configure(jobs::JobSystem& jobs, content::Catalog& catalog, vfs::FileSystem& files, std::wstring const& root)
  -> void {
  auto const* name = std::getenv("DNC_PRELOAD");
  if (!name) return;
  auto file = text::from_utf8(name);
  if (!file) return;
  auto bytes = vfs::read_file_bytes(*file);
  if (!bytes || bytes->empty()) return;
  PreloadManifest    manifest;
  std::istringstream input(std::string(reinterpret_cast<char const*>(bytes->data()), bytes->size()));
  for (std::string line; std::getline(input, line);) {
    if (line.ends_with('\r')) line.pop_back();
    if (line.empty() || line.starts_with('#')) continue;
    if (line.starts_with("font ")) manifest.fonts.push_back({line.substr(5), {}});
    else if (auto path = text::from_utf8(line)) manifest.textures.push_back(vfs::canonicalize_path(root + *path));
  }
  static_cast<void>(start(std::move(manifest), jobs, catalog, files, root));
}

auto Residency::find_preloaded(std::wstring const& path, std::vector<std::byte> const& bytes)
  -> std::shared_ptr<GpuImage> {
  std::lock_guard lock(published_mutex);
  auto            it = published.find(path);
  if (it == published.end()) return {};
  auto item = it->second.lock();
  published.erase(it);
  if (item && warmup.valid(item->ticket) && item->encoded == bytes) return item;
  return {};
}
}  // namespace engine::preload
