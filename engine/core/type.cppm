export module dnc.engine.core.type;
import std;
import dnc.engine.core.callback;
import dnc.vendor.llfio;

export namespace engine::limit {
// Bound recursion, total value count and decoded storage independently for untrusted records.
inline constexpr std::uint32_t max_record_depth               = 64;
inline constexpr std::uint32_t max_record_items               = 1u << 20u;
inline constexpr std::size_t   max_record_payload_bytes       = 64u << 20u;
// Start with one page and double only when the inflater reports insufficient space.
inline constexpr std::size_t   initial_inflate_bytes          = 4096;
// Allocation budgets for exact render targets and decoded image surfaces.
inline constexpr std::uint32_t max_exact_target_extent        = 4096;
inline constexpr std::size_t   max_image_pixels               = 16384ull * 16384ull;
// Limit recursive ruby layout in script-supplied text.
inline constexpr std::uint32_t max_ruby_depth                 = 32;
// Limit resident samples and metadata separately, including libraries of tiny effects.
inline constexpr std::size_t   max_static_audio_cache_bytes   = 64u << 20u;
inline constexpr std::uint32_t max_static_audio_cache_entries = 512;
// Cap premultiplied alpha copies to one 4096-square RGBA8 page.
inline constexpr std::uint64_t max_premult_cache_bytes        = 4096ull * 4096ull * 4ull;
// Limit symmetry scans to sprite-sized regions and remember up to 2048 rectangles per atlas.
// Retain at most one 2048-square RGBA8 page including its encoded key until frame collection.
inline constexpr std::size_t   max_pivot_cache_entries{2048};
inline constexpr int           max_pivot_extent{512};
inline constexpr std::size_t   max_pivot_bytes{2048uz * 2048 * 4};
// Catmull-Rom touches two texels on each side of the sample center.
inline constexpr std::uint32_t sprite_trim_margin_texels      = 2;
// Budget for 16 families x 16 size/style combinations shared across atlases, and 8 x 8 per atlas.
inline constexpr std::size_t   max_font_resolve_cache_entries = 256;
inline constexpr std::size_t   max_layout_font_cache_entries  = 64;
// A script-generated polygon may use up to 512 KiB for its 2D vertices.
inline constexpr int           max_polygon_sides              = 65536;
}  // namespace engine::limit

// --- merged from engine/core/file.cppm ---

export namespace engine::io {
using Path  = std::filesystem::path::string_type;
using Bytes = std::span<std::byte const>;
enum class Error : std::uint8_t { open, read, write, size, close, flush, replace };
using Status = std::expected<void, Error>;

inline constexpr auto script_cache = L"dnc_cache\\script";
inline constexpr auto shader_cache = L"dnc_cache\\shader";
inline constexpr auto native_key   = L"native.key";

[[nodiscard]] auto extended_path(Path const& path) -> Path;

class File {
  struct Close {
    auto operator()(bridge::Handle* handle) const noexcept -> void { bridge::destroy(handle); }
  };

  std::unique_ptr<bridge::Handle, Close> handle_;

  [[nodiscard]] static auto open(Path const& path, bridge::Access mode) noexcept -> std::expected<File, Error> {
    File file;
    file.handle_.reset(bridge::open(extended_path(path).c_str(), mode));
    if (!file) return std::unexpected(Error::open);
    return file;
  }

 public:
  [[nodiscard]] static auto reader(Path const& path) noexcept -> std::expected<File, Error> {
    return open(path, bridge::Access::read);
  }

  [[nodiscard]] static auto append(Path const& path) noexcept -> std::expected<File, Error> {
    return open(path, bridge::Access::append);
  }

  [[nodiscard]] static auto create(Path const& path) noexcept -> std::expected<File, Error> {
    return open(path, bridge::Access::exclusive);
  }

  [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

  [[nodiscard]] auto size() const noexcept -> std::expected<std::uint64_t, Error> {
    bridge::Size value{};
    if (!handle_ || !bridge::extent(*handle_, value)) return std::unexpected(Error::size);
    return value;
  }

  [[nodiscard]] auto read(std::uint64_t offset, std::span<std::byte> data) const noexcept
    -> std::expected<std::size_t, Error> {
    bridge::Size actual{};
    if (!handle_ || (!data.empty() && !bridge::read(*handle_, offset, data.data(), data.size(), actual)))
      return std::unexpected(Error::read);
    if (actual > data.size()) return std::unexpected(Error::read);
    return static_cast<std::size_t>(actual);
  }

  [[nodiscard]] auto read_exact(std::uint64_t offset, std::span<std::byte> data) const noexcept -> Status {
    while (!data.empty()) {
      auto const n = read(offset, data);
      if (!n || !*n) return std::unexpected(Error::read);
      offset += *n;
      data    = data.subspan(*n);
    }
    return {};
  }

  [[nodiscard]] auto write(std::uint64_t offset, Bytes data) noexcept -> Status {
    if (!handle_ || !bridge::write(*handle_, offset, data.data(), data.size())) return std::unexpected(Error::write);
    return {};
  }

  [[nodiscard]] auto flush() noexcept -> Status {
    if (!handle_ || !bridge::flush(*handle_)) return std::unexpected(Error::flush);
    return {};
  }

  [[nodiscard]] auto close() noexcept -> Status {
    if (!bridge::close(handle_.release())) return std::unexpected(Error::close);
    return {};
  }
};

auto               diagnostic(std::string_view text) noexcept -> void;
[[nodiscard]] auto file_size(Path const& path) noexcept -> std::expected<std::uint64_t, Error>;
[[nodiscard]] auto directories(Path const& path) -> bool;
[[nodiscard]] auto replace(Path const& from, Path const& to, bool durable = false) noexcept -> Status;

inline auto accept_write(Path const&) noexcept -> bool { return true; }

[[nodiscard]] auto atomic_write(
  Path const&                            path,
  Bytes                                  data,
  bool                                   durable = false,
  Bytes                                  prefix  = {},
  engine::FunctionRef<bool(Path const&)> verify  = accept_write
) -> Status;
}  // namespace engine::io

// --- merged from engine/core/type.cppm ---

export namespace engine {
// Byte buffers are filled by I/O or a decoder before the first read.
// Keep the allocation extent with its owner, including after a move.
template<class T>
requires(std::same_as<T, std::byte> || std::same_as<T, std::uint8_t>) class ByteStorage {
  struct Release {
    std::size_t size{};

    auto operator()(T* p) const noexcept -> void { std::allocator<T>{}.deallocate(p, size); }
  };

  std::unique_ptr<T, Release> data_{nullptr, Release{}};

 public:
  ByteStorage() = default;

  explicit ByteStorage(std::size_t size) {
    if (!size) return;
    auto* p = std::allocator<T>{}.allocate(size);
    std::uninitialized_default_construct_n(p, size);
    data_ = std::unique_ptr<T, Release>{p, Release{size}};
  }

  [[nodiscard]] auto get() const noexcept -> T* { return data_.get(); }

  [[nodiscard]] auto size() const noexcept -> std::size_t { return data_ ? data_.get_deleter().size : 0; }
};

struct VoiceHandle {
  std::uint32_t index{};
  std::uint32_t generation{};
  auto          operator==(VoiceHandle const&) const -> bool = default;
};

static_assert(
  std::is_standard_layout_v<VoiceHandle> && sizeof(VoiceHandle) == 8 && alignof(VoiceHandle) == alignof(std::uint32_t)
);

enum class error : std::uint8_t {
  invalid_argument,
  invalid_handle,
  invalid_stream,
  unsupported_format,
  read_failed,
  platform_unavailable,
  seek_failed,
  cancelled,
  write_failed
};
template<class value_type>
using result = std::expected<value_type, error>;
using status = result<void>;

// Memory views borrow their storage. Owned buffers and file slices move with the decoder.
class ByteSource {
 public:
  ByteSource()                                     = default;
  ByteSource(ByteSource const&)                    = delete;
  auto operator=(ByteSource const&) -> ByteSource& = delete;

  ByteSource(ByteSource&& other) noexcept { *this = std::move(other); }

  auto operator=(ByteSource&& other) noexcept -> ByteSource& {
    if (this != &other) {
      backing_ = std::move(other.backing_);
      view_    = std::exchange(other.view_, {});
      bytes_   = std::move(other.bytes_);
      file_    = std::move(other.file_);
      start_   = std::exchange(other.start_, 0);
      length_  = std::exchange(other.length_, 0);
      cursor_  = std::exchange(other.cursor_, 0);
      limit_   = std::exchange(other.limit_, std::numeric_limits<std::size_t>::max());
      valid_   = std::exchange(other.valid_, false);
    }
    return *this;
  }

  [[nodiscard]] static auto memory(std::span<std::byte const> bytes) noexcept -> ByteSource {
    ByteSource result;
    result.view_   = bytes;
    result.length_ = bytes.size();
    result.valid_  = true;
    return result;
  }

  [[nodiscard]] static auto owned(std::vector<std::byte> bytes) noexcept -> ByteSource {
    ByteSource result;
    result.length_ = bytes.size();
    result.bytes_  = std::move(bytes);
    result.valid_  = true;
    return result;
  }

  // Share immutable memory or a positional file slice, never a decoder's cursor.
  [[nodiscard]] static auto shared(std::shared_ptr<ByteSource const> backing) noexcept -> ByteSource {
    if (!backing || !*backing) return {};
    ByteSource result;
    result.length_  = backing->size();
    result.valid_   = true;
    result.backing_ = std::move(backing);
    return result;
  }

  struct Slice {
    std::uint64_t offset{}, length{};
  };

  [[nodiscard]] static auto file(io::Path::value_type const* path, Slice slice) noexcept -> ByteSource {
    if (!path) return {};
    ByteSource result;
    auto       file = io::File::reader(path);
    if (!file) return {};
    auto const end = file->size();
    if (!end || slice.offset > *end || slice.length > *end - slice.offset) return {};
    result.file_   = std::move(*file);
    result.start_  = slice.offset;
    result.length_ = slice.length;
    result.valid_  = true;
    if (!result.seek(0)) return {};
    return result;
  }

  [[nodiscard]] auto valid() const noexcept -> bool { return valid_; }

  [[nodiscard]] explicit operator bool() const noexcept { return valid_; }

  // A borrowed memory view must not escape into deferred decoding.
  auto retain_view() -> void {
    if (!view_.empty()) {
      bytes_.assign(view_.begin(), view_.end());
      view_ = {};
    }
  }

  auto set_read_limit(std::size_t bytes) noexcept -> void { limit_ = bytes; }

  [[nodiscard]] auto seek(std::uint64_t offset) noexcept -> bool {
    if (!valid_ || offset > length_) return false;
    cursor_ = offset;
    return true;
  }

  [[nodiscard]] auto size() const noexcept -> std::uint64_t { return length_; }

  [[nodiscard]] auto tell() const noexcept -> std::uint64_t { return cursor_; }

  [[nodiscard]] auto read(std::span<std::byte> out) noexcept -> std::size_t {
    auto const done = read_at(cursor_, out);
    cursor_        += done;
    return done;
  }

 private:
  auto read_at(std::uint64_t offset, std::span<std::byte> out) const noexcept -> std::size_t {
    if (!valid_) return 0;
    auto const  count = static_cast<std::size_t>(std::ranges::min(std::uint64_t{out.size()}, length_ - offset));
    std::size_t done{};
    while (done < count) {
      auto const chunk = std::ranges::min(count - done, limit_);
      if (!chunk) break;
      auto const part = out.subspan(done, chunk);
      auto       n    = chunk;
      if (backing_) n = backing_->read_at(offset, part);
      else if (file_) n = file_.read(start_ + offset, part).value_or(0);
      else {
        auto const bytes = view_.empty() ? std::span<std::byte const>{bytes_.data(), bytes_.size()} : view_;
        std::ranges::copy(bytes.subspan(static_cast<std::size_t>(offset), chunk), part.begin());
      }
      if (!n) break;
      done   += n;
      offset += n;
    }
    return done;
  }

  std::shared_ptr<ByteSource const> backing_;
  std::span<std::byte const>        view_;
  std::vector<std::byte>            bytes_;
  io::File                          file_;
  std::uint64_t                     start_{}, length_{}, cursor_{};
  std::size_t                       limit_{std::numeric_limits<std::size_t>::max()};
  bool                              valid_{};
};
}  // namespace engine
