module;
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <utility>

export module dnh.engine.core.types;

export namespace engine {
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

// Callbacks use absolute byte offsets. A zero read means EOF or failure.
class ByteSource {
 public:
  // One owned range reader. An empty destination requests a seek.
  using reader = std::move_only_function<std::size_t(std::uint64_t, std::span<std::byte>)>;

  ByteSource(std::uint64_t length, reader read_at): length_(length), read_at_(std::move(read_at)) {}

  static auto memory(std::span<std::byte const> bytes) -> ByteSource {
    return {bytes.size(), [bytes](std::uint64_t offset, std::span<std::byte> out) -> std::size_t {
      if (out.empty()) return 1;
      auto range = bytes.subspan(offset);
      auto n     = std::min(out.size(), range.size());
      std::ranges::copy(range.first(n), out.begin());
      return n;
    }};
  }

  auto seek(std::uint64_t offset) -> bool {
    if (!read_at_ || offset > length_ || !read_at_(offset, {})) return false;
    cursor_ = offset;
    return true;
  }

  auto size() const -> std::uint64_t { return read_at_ ? length_ : 0; }

  auto tell() const -> std::uint64_t { return read_at_ ? cursor_ : 0; }

  auto read(std::span<std::byte> out) -> std::size_t {
    if (!read_at_) return 0;
    out = out.first(std::min(out.size(), length_ - cursor_));
    std::size_t done{};
    while (done < out.size()) {
      auto n = read_at_(cursor_, out.subspan(done));
      if (!n || n > out.size() - done) break;
      cursor_ += n;
      done    += n;
    }
    return done;
  }

 private:
  std::uint64_t length_{}, cursor_{};
  reader        read_at_;
};
}  // namespace engine
