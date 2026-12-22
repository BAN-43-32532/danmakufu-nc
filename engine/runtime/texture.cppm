export module dnc.engine.runtime.texture;
import std;
import dnc.engine.render_session;
import dnc.engine.callback;
import dnc.engine.geometry;

export namespace engine::runtime {
using ImageBytes = std::expected<std::vector<std::byte>, std::wstring_view>;
using LoadResult = std::expected<void, std::wstring_view>;

struct TextureEntry {
  struct Size {
    unsigned Width{}, Height{};
  };

  std::wstring                       name;
  std::shared_ptr<preload::GpuImage> image = std::make_unique<preload::GpuImage>();
  Size                               info{};
  mutable std::mutex                 mutex;
  mutable std::condition_variable    ready;

  std::atomic_bool published{true};

  [[nodiscard]] auto loaded() const noexcept -> bool { return published.load(std::memory_order_acquire); }

  [[nodiscard]] auto GetName() const noexcept -> std::wstring const& { return name; }

  [[nodiscard]] auto GetImageInfo() const -> Size;
  [[nodiscard]] auto GetWidth() const -> int;
  [[nodiscard]] auto GetHeight() const -> int;
  [[nodiscard]] auto asset() const -> std::shared_ptr<preload::GpuImage>;
};

using TextureRef = std::shared_ptr<TextureEntry>;

struct Ticket {
  TextureRef entry;
  bool       fresh{};
};

class TextureCatalog {
  struct Index {
    std::mutex                                                    gate;
    std::unordered_map<std::wstring, std::weak_ptr<TextureEntry>> entries;
    std::map<std::wstring, TextureRef>                            named;
    std::atomic_uint64_t                                          version{1};
    std::optional<Callback<void(std::wstring const&)>>            released;
  };

  std::shared_ptr<Index> index_ = std::make_unique<Index>();
  [[nodiscard]] auto     snapshot(bool clear) -> std::vector<TextureRef>;
  auto                   publish(TextureRef const&, std::shared_ptr<preload::GpuImage>, TextureEntry::Size) -> bool;

 public:
  TextureRef const missing = []() -> TextureRef {
    auto entry = std::make_unique<TextureEntry>();
    entry->image.reset();
    return entry;
  }();
  TextureCatalog() = default;

  explicit TextureCatalog(Callback<void(std::wstring const&)> log) { index_->released.emplace(std::move(log)); }

  [[nodiscard]] auto version() const noexcept -> std::uint64_t { return index_->version.load(); }

  [[nodiscard]] auto find(std::wstring const&) const -> TextureRef;
  [[nodiscard]] auto named(std::wstring const&) const -> TextureRef;
  void               add(std::wstring const&, TextureRef const&);
  void               release(std::wstring const&);
  [[nodiscard]] auto reserve(std::wstring const& key) -> Ticket;
  [[nodiscard]] auto request(std::wstring path) -> Ticket;
  [[nodiscard]] auto target(std::wstring const&, session::Extent) -> Ticket;
  [[nodiscard]] auto complete(TextureRef const&, session::RenderSession*, std::function_ref<ImageBytes(bool)> read)
    -> LoadResult;
  [[nodiscard]] auto probe(TextureRef const&, ImageBytes) -> LoadResult;
  void               cancel(TextureRef const&);
  void               clear();
  void               invalidate();
  [[nodiscard]] auto restore(session::RenderSession&) -> bool;
};
}  // namespace engine::runtime
