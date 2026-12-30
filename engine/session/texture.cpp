module dnc.engine.session.render_session;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.utility;

namespace ranges = std::ranges;
namespace views  = std::views;

namespace engine::runtime {
namespace chrono = std::chrono;

namespace {
// Standard FNV-1a 64-bit offset basis and prime.
constexpr std::uint64_t fnv1a_offset_basis{14695981039346656037ull};
constexpr std::uint64_t fnv1a_prime{1099511628211ull};
// The entire PNG signature and the leading bytes of other supported image formats.
constexpr auto          diagnostic_prefix_bytes = 8uz;
// Bound render-thread waits if an asynchronous loader cannot complete.
constexpr auto          texture_wait_timeout    = chrono::seconds{10};
}  // namespace

auto TextureEntry::get_image_info() const -> Size {
  if (loaded()) return info;
  std::scoped_lock lock(mutex);
  return info;
}

auto TextureEntry::get_width() const -> int {
  auto n = get_image_info().width;
  return std::in_range<int>(n) ? static_cast<int>(n) : 0;
}

auto TextureEntry::get_height() const -> int {
  auto n = get_image_info().height;
  return std::in_range<int>(n) ? static_cast<int>(n) : 0;
}

auto TextureEntry::asset() const -> std::shared_ptr<preload::GpuImage> {
  if (!loaded()) {
    std::unique_lock lock(mutex);
    if (!ready.wait_for(lock, texture_wait_timeout, [this] { return loaded(); })) return {};
  }
  return image;
}

auto TextureCatalog::find(std::string const& name) const -> TextureRef {
  std::scoped_lock lock(index_->gate);
  auto             it = index_->entries.find(name);
  return it == index_->entries.end() ? nullptr : it->second.lock();
}

auto TextureCatalog::named(std::string const& name) const -> TextureRef {
  std::scoped_lock lock(index_->gate);
  auto             it = index_->named.find(name);
  return it == index_->named.end() ? nullptr : it->second;
}

auto TextureCatalog::add(std::string const& name, TextureRef const& entry) -> void {
  if (!entry) return;
  std::scoped_lock lock(index_->gate);
  index_->named.try_emplace(name, entry);
  ++index_->version;
}

auto TextureCatalog::release(std::string const& name) -> void {
  decltype(index_->named)::node_type retired;
  std::scoped_lock                   lock(index_->gate);
  retired = index_->named.extract(name);
  ++index_->version;
}

auto TextureCatalog::request(std::string_view path) -> Ticket {
  if (path.empty()) return {};
  return reserve(utility::PathProperty::get_unique(path));
}

auto TextureCatalog::reserve(std::string const& key) -> Ticket {
  if (key.empty()) return {};

  struct Resident final: TextureEntry {
    std::weak_ptr<Index> owner;

    explicit Resident(std::weak_ptr<Index> catalog): owner(std::move(catalog)) {}

    Resident(Resident const&)                    = delete;
    Resident(Resident&&)                         = delete;
    auto operator=(Resident const&) -> Resident& = delete;
    auto operator=(Resident&&) -> Resident&      = delete;

    ~Resident() {
      if (auto state = owner.lock()) {
        {
          std::scoped_lock lock(state->gate);
          auto             it = state->entries.find(name);
          if (it == state->entries.end() || !it->second.expired()) return;
          state->entries.erase(it);
          ++state->version;
        }
        if (state->released) state->released(name);
      }
    }
  };

  // The last failed resident may be released here. Its destructor acquires gate.
  TextureRef       existing;
  std::scoped_lock lock(index_->gate);
  if (auto it = index_->named.find(key); it != index_->named.end()) return {it->second, false};
  auto& slot = index_->entries[key];
  existing   = slot.lock();
  if (existing) {
    if (!existing->loaded() || existing->image) return {std::move(existing), false};
    ++index_->version;
  }
  TextureRef item = std::make_unique<Resident>(index_);
  item->name      = key;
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
    if (image && entry->mipmap != preload::MipmapMode::inherit) {
      image->mipmap       = entry->mipmap;
      image->pad_to_power = entry->pad_to_power;
    }
    entry->image.swap(image);
    entry->info = info;
    entry->published.store(true, std::memory_order_release);
  }
  entry->ready.notify_all();

  return true;
}

auto TextureCatalog::cancel(TextureRef const& entry) -> void { publish(entry, {}, {}); }

auto TextureCatalog::probe(TextureRef const& entry, ImageBytes bytes) -> LoadResult {
  if (!entry || !bytes) return std::unexpected(std::string{bytes ? "Missing texture" : bytes.error()});
  auto info = image::probe(*bytes);
  if (!info) return std::unexpected("Invalid image header");
  std::scoped_lock lock(entry->mutex);
  if (entry->loaded()) return std::unexpected("Texture canceled");
  entry->info = {info->width, info->height};
  return {};
}

auto TextureCatalog::complete(
  TextureRef const&                     entry,
  session::RenderSession*               renderer,
  engine::FunctionRef<ImageBytes(bool)> read
) -> LoadResult {
  if (!entry || entry->loaded()) return std::unexpected("Texture not pending");
  auto describe = [](ImageBytes const& bytes, std::string_view stage, int rc) {
    auto const data = bytes ? std::span<std::byte const>{*bytes} : std::span<std::byte const>{};
    auto       hash = fnv1a_offset_basis;
    for (auto v: data) hash = (hash ^ std::to_integer<unsigned>(v)) * fnv1a_prime;
    std::string prefix;
    for (auto v: data.first(ranges::min(data.size(), diagnostic_prefix_bytes)))
      std::format_to(std::back_inserter(prefix), "{:02x}", std::to_integer<unsigned>(v));
    return std::format(
      "{} zlib_rc={} bytes={} first{}={} fingerprint={:016x}",
      stage,
      rc,
      data.size(),
      diagnostic_prefix_bytes,
      prefix,
      hash
    );
  };
    auto                               bytes = read(!renderer);
    std::shared_ptr<preload::GpuImage> gpu;
    bool                               decoded_here{};
    TextureEntry::Size                 size;
    image::DecodeDiagnostic            info{};
    if (!bytes) info.stage = bytes.error();
    else if (!renderer) {
      if (auto header = image::probe(*bytes)) {
        size = {header->width, header->height};
        gpu  = std::make_unique<preload::GpuImage>();
      } else info.stage = "header_invalid";
    } else {
      gpu = renderer->find_preloaded(entry->name, *bytes);
      if (!gpu) {
        if (auto decoded = image::decode(*bytes, &info)) {
          gpu        = std::make_unique<preload::GpuImage>();
          gpu->keyed = preload::bmp_color_key(entry->name);
          image::apply_color_key(*decoded, gpu->keyed);
          gpu->pixels  = std::move(*decoded);
          decoded_here = true;
          gpu->remember_alpha();
        }
      }
      if (gpu) size = {gpu->pixels.width, gpu->pixels.height};
    }
    if (!gpu) {
      auto report = describe(bytes, info.stage, info.zlib_rc);
      cancel(entry);
      return std::unexpected(std::move(report));
    }
    if (decoded_here) gpu->encoded = std::move(*bytes);
    if (!publish(entry, std::move(gpu), size)) {
      cancel(entry);
      return std::unexpected("Texture canceled");
    }
    return {};
}

auto TextureCatalog::target(std::string const& name, session::Extent screen, bool exact, bool strict_gt) -> Ticket {
  if (
    screen.width <= 0
    || screen.height <= 0
    || (exact && (screen.width > static_cast<int>(limit::max_exact_target_extent) || screen.height > static_cast<int>(limit::max_exact_target_extent)))
  )
    return {};
  // The classic API pads the canvas. CreateRenderTargetEx supplies actual pixel dimensions.
  auto extent = [exact, strict_gt](unsigned n) { return exact ? n : graphics::target_extent(n, strict_gt); };
  auto w = extent(static_cast<unsigned>(screen.width)), h = extent(static_cast<unsigned>(screen.height));
  if (!w || !h) return {};
  auto ticket = reserve(name);
  if (
    exact
    && ticket.entry
    && !ticket.fresh
    && ticket.entry->loaded()
    && (ticket.entry->get_width() != screen.width || ticket.entry->get_height() != screen.height)
  ) {
    {
      std::scoped_lock lock(index_->gate);
      if (index_->named.contains(name)) return {};
      auto it = index_->entries.find(name);
      if (
        it != index_->entries.end() && !it->second.owner_before(ticket.entry) && !ticket.entry.owner_before(it->second)
      )
        index_->entries.erase(it);
    }
    ticket = reserve(name);
  }
  if (ticket.fresh) {
    std::shared_ptr<preload::GpuImage> gpu = std::make_unique<preload::GpuImage>();
    ticket.entry->explicit_target          = exact;
    gpu->target                            = true;
    gpu->auto_scale                        = !exact;
    gpu->pixels                            = {w, h, {}};
    if (!publish(ticket.entry, std::move(gpu), {w, h})) return {};
  }
  return ticket;
}

auto TextureCatalog::snapshot(bool clear) const -> std::vector<TextureRef> {
  std::vector<TextureRef> live;
  decltype(index_->named) old;
  std::scoped_lock        lock(index_->gate);
  live.reserve(index_->entries.size());
  for (auto const& weak: index_->entries | views::values)
    if (auto data = weak.lock()) live.emplace_back(std::move(data));
  if (clear) {
    old.swap(index_->named);
    index_->entries.clear();
    ++index_->version;
  }
  return live;
}

auto TextureCatalog::clear() -> void {
  for (auto const& entry: snapshot(true)) cancel(entry);
}

auto TextureCatalog::invalidate() -> void {
  for (auto const& entry: snapshot(false))
    if (entry->loaded() && entry->image) {
      auto& gpu          = *entry->image;
      gpu.rt             = {};
      gpu.handle         = {};
      gpu.premult_handle = {};
      gpu.mip            = {};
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
