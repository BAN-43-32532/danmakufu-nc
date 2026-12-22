module dnc.engine.runtime.texture;
import std;
import dnc.engine.core.utility;

namespace engine::runtime {
auto TextureEntry::GetImageInfo() const -> Size {
  if (loaded()) return info;
  std::scoped_lock lock(mutex);
  return info;
}

auto TextureEntry::GetWidth() const -> int {
  auto n = GetImageInfo().Width;
  return std::in_range<int>(n) ? static_cast<int>(n) : 0;
}

auto TextureEntry::GetHeight() const -> int {
  auto n = GetImageInfo().Height;
  return std::in_range<int>(n) ? static_cast<int>(n) : 0;
}

auto TextureEntry::asset() const -> std::shared_ptr<preload::GpuImage> {
  if (!loaded()) {
    auto start = std::chrono::steady_clock::now();
    while (!loaded()) {
      if (std::chrono::steady_clock::now() - start > std::chrono::seconds(10)) return {};
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }
  return image;
}

auto TextureCatalog::find(std::wstring const& name) const -> TextureRef {
  std::scoped_lock lock(index_->gate);
  auto             it = index_->entries.find(name);
  return it == index_->entries.end() ? nullptr : it->second.lock();
}

auto TextureCatalog::named(std::wstring const& name) const -> TextureRef {
  std::scoped_lock lock(index_->gate);
  auto             it = index_->named.find(name);
  return it == index_->named.end() ? nullptr : it->second;
}

void TextureCatalog::add(std::wstring const& name, TextureRef const& entry) {
  if (!entry) return;
  std::scoped_lock lock(index_->gate);
  index_->named.try_emplace(name, entry);
  ++index_->version;
}

void TextureCatalog::release(std::wstring const& name) {
  decltype(index_->named)::node_type retired;
  std::scoped_lock                   lock(index_->gate);
  retired = index_->named.extract(name);
  ++index_->version;
}

auto TextureCatalog::request(std::wstring path) -> Ticket {
  if (path.empty()) return {};
  return reserve(utility::PathProperty::GetUnique(std::move(path)));
}

auto TextureCatalog::reserve(std::wstring const& key) -> Ticket {
  if (key.empty()) return {};
  auto evict = [index = std::weak_ptr{index_}](TextureEntry* raw) {
    std::unique_ptr<TextureEntry> entry(raw);
    if (auto state = index.lock()) {
      {
        std::scoped_lock lock(state->gate);
        auto             it = state->entries.find(entry->name);
        if (it == state->entries.end() || !it->second.expired()) return;
        state->entries.erase(it);
        ++state->version;
      }
      if (state->released) (*state->released)(entry->name);
    }
  };
  std::scoped_lock lock(index_->gate);
  if (auto it = index_->named.find(key); it != index_->named.end()) return {it->second, false};
  auto& slot = index_->entries[key];
  if (auto existing = slot.lock()) return {std::move(existing), false};
  TextureRef item(new TextureEntry, evict);
  item->name = key;
  item->published.store(false);
  slot = item;
  return {std::move(item), true};
}

auto TextureCatalog::publish(TextureRef const& entry, std::shared_ptr<preload::GpuImage> image, TextureEntry::Size info)
  -> bool {
  if (!entry) return false;
  {
    std::scoped_lock lock(index_->gate, entry->mutex);
    auto             current = index_->entries.find(entry->name);
    if (
      image
      && (current == index_->entries.end() || current->second.owner_before(entry) || entry.owner_before(current->second))
    )
      return false;
    if (entry->loaded()) return false;
    entry->image.swap(image);
    entry->info = info;
    entry->published.store(true, std::memory_order_release);
  }

  return true;
}

void TextureCatalog::cancel(TextureRef const& entry) { publish(entry, {}, {}); }

auto TextureCatalog::probe(TextureRef const& entry, ImageBytes bytes) -> LoadResult {
  if (!entry || !bytes) return std::unexpected(bytes ? L"Missing texture" : bytes.error());
  auto info = image::probe(*bytes);
  if (!info) return std::unexpected(L"Invalid image header");
  std::scoped_lock lock(entry->mutex);
  if (entry->loaded()) return std::unexpected(L"Texture canceled");
  entry->info = {info->width, info->height};
  return {};
}

auto TextureCatalog::complete(
  TextureRef const&                   entry,
  session::RenderSession*             renderer,
  std::function_ref<ImageBytes(bool)> read
) -> LoadResult {
  if (!entry || entry->loaded()) return std::unexpected(L"Texture not pending");
  auto fail = [&](std::wstring_view reason) -> LoadResult {
    cancel(entry);
    return std::unexpected(reason);
  };
  auto bytes = read(!renderer);
  if (!bytes) return fail(bytes.error());
  std::shared_ptr<preload::GpuImage> gpu;
  TextureEntry::Size                 size;
  if (!renderer) {
    auto info = image::probe(*bytes);
    if (!info) return fail(L"Invalid image header");
    size = {info->width, info->height};
    gpu  = std::make_unique<preload::GpuImage>();
  } else {
    gpu = renderer->find_preloaded(entry->name, *bytes);
    if (!gpu) {
      auto decoded = image::decode(*bytes);
      if (!decoded) return fail(L"Image decoding failed");
      gpu        = std::make_unique<preload::GpuImage>();
      gpu->keyed = preload::bmp_color_key(entry->name);
      image::apply_color_key(*decoded, gpu->keyed);
      gpu->pixels  = std::move(*decoded);
      gpu->encoded = std::move(*bytes);
    }
    size = {gpu->pixels.width, gpu->pixels.height};
  }
  if (!publish(entry, std::move(gpu), size)) return fail(L"Texture canceled");
  return {};
}

auto TextureCatalog::target(std::wstring const& name, session::Extent screen) -> Ticket {
  if (screen.width <= 0 || screen.height <= 0) return {};
  auto w = graphics::target_extent(screen.width), h = graphics::target_extent(screen.height);
  if (!w || !h) return {};
  auto ticket = reserve(name);
  if (ticket.fresh) {
    std::shared_ptr<preload::GpuImage> gpu = std::make_unique<preload::GpuImage>();
    gpu->target                            = true;
    gpu->pixels                            = {w, h, {}};
    if (!publish(ticket.entry, std::move(gpu), {w, h})) return {};
  }
  return ticket;
}

auto TextureCatalog::snapshot(bool clear) -> std::vector<TextureRef> {
  std::vector<TextureRef> live;
  decltype(index_->named) old;
  std::scoped_lock        lock(index_->gate);
  for (auto const& weak: index_->entries | std::views::values)
    if (auto data = weak.lock()) live.emplace_back(std::move(data));
  if (clear) {
    old.swap(index_->named);
    index_->entries.clear();
    ++index_->version;
  }
  return live;
}

void TextureCatalog::clear() {
  for (auto const& entry: snapshot(true)) cancel(entry);
}

void TextureCatalog::invalidate() {
  for (auto const& entry: snapshot(false))
    if (entry->loaded() && entry->image) {
      auto& gpu  = *entry->image;
      gpu.rt     = {};
      gpu.handle = {};
      gpu.mip    = {};
    }
}

auto TextureCatalog::restore(session::RenderSession& renderer) -> bool {
  for (auto const& entry: snapshot(false))
    if (entry->loaded() && entry->image && entry->image->target) {
      if (!renderer.resolve(entry->image).generation && renderer.failed) return false;
    }
  return true;
}
}  // namespace engine::runtime
