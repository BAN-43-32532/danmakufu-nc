module;
#include <cstdint>
#include <cstdio>

export module dnc.engine.core.types;
import std;

export namespace engine {
namespace detail {
[[nodiscard]] inline auto open_binary_read(std::filesystem::path const& path) noexcept -> std::FILE* {
#ifdef _WIN32
  return _wfopen(path.c_str(), L"rb");
#else
  return std::fopen(path.c_str(), "rb");
#endif
}

[[nodiscard]] inline auto seek_file64(std::FILE* file, std::int64_t offset, int origin) noexcept -> bool {
#ifdef _WIN32
  return _fseeki64(file, offset, origin) == 0;
#else
  return fseeko(file, static_cast<off_t>(offset), origin) == 0;
#endif
}

[[nodiscard]] inline auto tell_file64(std::FILE* file) noexcept -> std::int64_t {
#ifdef _WIN32
  return _ftelli64(file);
#else
  return static_cast<std::int64_t>(ftello(file));
#endif
}
}  // namespace detail

struct VoiceHandle {
  std::uint32_t index{};
  std::uint32_t generation{};
  auto          operator==(VoiceHandle const&) const -> bool = default;
};

static_assert(sizeof(VoiceHandle) == 8);

enum class error : std::uint8_t {
  invalid_argument,
  invalid_handle,
  invalid_stream,
  unsupported_format,
  read_failed,
  platform_unavailable,
  seek_failed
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
      view_   = std::exchange(other.view_, {});
      bytes_  = std::move(other.bytes_);
      file_   = std::move(other.file_);
      start_  = std::exchange(other.start_, 0);
      length_ = std::exchange(other.length_, 0);
      cursor_ = std::exchange(other.cursor_, 0);
      limit_  = std::exchange(other.limit_, std::numeric_limits<std::size_t>::max());
      valid_  = std::exchange(other.valid_, false);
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

  struct Slice {
    std::uint64_t offset{}, length{};
  };

  [[nodiscard]] static auto file(wchar_t const* path, Slice slice) noexcept -> ByteSource {
    if (!path) return {};
    ByteSource result;
    result.file_.reset(detail::open_binary_read(std::filesystem::path(path)));
    if (!result.file_ || !detail::seek_file64(result.file_.get(), 0, SEEK_END)) return {};
    auto const end = detail::tell_file64(result.file_.get());
    if (
      end < 0
      || slice.offset > static_cast<std::uint64_t>(end)
      || slice.length > static_cast<std::uint64_t>(end) - slice.offset
    )
      return {};
    result.start_  = slice.offset;
    result.length_ = slice.length;
    result.valid_  = true;
    if (!result.seek(0)) return {};
    return result;
  }

  [[nodiscard]] auto valid() const noexcept -> bool { return valid_; }

  [[nodiscard]] explicit operator bool() const noexcept { return valid_; }

  auto set_read_limit(std::size_t bytes) noexcept -> void { limit_ = bytes; }

  [[nodiscard]] auto seek(std::uint64_t offset) noexcept -> bool {
    if (!valid_ || offset > length_) return false;
    if (file_ && !detail::seek_file64(file_.get(), static_cast<std::int64_t>(start_ + offset), SEEK_SET)) return false;
    cursor_ = offset;
    return true;
  }

  [[nodiscard]] auto size() const noexcept -> std::uint64_t { return length_; }

  [[nodiscard]] auto tell() const noexcept -> std::uint64_t { return cursor_; }

  [[nodiscard]] auto read(std::span<std::byte> out) noexcept -> std::size_t {
    if (!valid_) return 0;
    auto const  count = std::min(out.size(), length_ - cursor_);
    std::size_t done{};
    while (done < count) {
      auto const chunk = std::min(count - done, limit_);
      if (!chunk) break;
      auto const part = out.subspan(done, chunk);
      auto       n    = chunk;
      if (file_) n = std::fread(part.data(), 1, part.size(), file_.get());
      else {
        auto const bytes = view_.empty() ? std::span<std::byte const>{bytes_.data(), bytes_.size()} : view_;
        std::ranges::copy(bytes.subspan(cursor_, chunk), part.begin());
      }
      if (!n) break;
      done    += n;
      cursor_ += n;
    }
    return done;
  }

 private:
  struct Close {
    auto operator()(std::FILE* f) const noexcept -> void { std::fclose(f); }
  };

  std::span<std::byte const>        view_;
  std::vector<std::byte>            bytes_;
  std::unique_ptr<std::FILE, Close> file_;
  std::uint64_t                     start_{}, length_{}, cursor_{};
  std::size_t                       limit_{std::numeric_limits<std::size_t>::max()};
  bool                              valid_{};
};
}  // namespace engine
