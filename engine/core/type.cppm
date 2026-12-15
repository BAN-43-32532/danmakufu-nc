module;
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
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
  struct Ops {
    std::size_t   (*read)(void*, std::span<std::byte>) noexcept;
    bool          (*seek)(void*, std::uint64_t) noexcept;
    std::uint64_t (*tell)(void*) noexcept;
    std::uint64_t (*size)(void*) noexcept;
    void          (*destroy)(void*) noexcept;
  };

  ByteSource(void* context, Ops ops) noexcept: context_(context), ops_(ops) {}

  ByteSource(ByteSource const&)                    = delete;
  auto operator=(ByteSource const&) -> ByteSource& = delete;

  ByteSource(ByteSource&& other) noexcept: context_(std::exchange(other.context_, nullptr)), ops_(other.ops_) {}

  auto operator=(ByteSource&& other) noexcept -> ByteSource& {
    if (this != &other) {
      if (context_) ops_.destroy(context_);
      context_ = std::exchange(other.context_, nullptr);
      ops_     = other.ops_;
    }
    return *this;
  }

  ~ByteSource() {
    if (context_) ops_.destroy(context_);
  }

  // The caller keeps the backing bytes alive for the lifetime of this source.
  static auto memory(std::span<std::byte const> bytes) -> ByteSource;

  auto seek(std::uint64_t offset) -> bool { return context_ && offset <= size() && ops_.seek(context_, offset); }

  auto tell() const -> std::uint64_t { return context_ ? ops_.tell(context_) : 0; }

  auto size() const -> std::uint64_t { return context_ ? ops_.size(context_) : 0; }

  auto read(std::span<std::byte> out) -> std::size_t {
    std::size_t done{};
    while (context_ && done < out.size()) {
      auto const n = ops_.read(context_, out.subspan(done));
      if (!n || n > out.size() - done) break;
      done += n;
    }
    return done;
  }

 private:
  void* context_;
  Ops   ops_;
};
}  // namespace engine

namespace engine {
struct MemoryView {
  std::span<std::byte const> bytes;
  std::size_t                cursor{};

  static auto read(void* p, std::span<std::byte> out) noexcept -> std::size_t {
    auto&      view = *static_cast<MemoryView*>(p);
    auto const n    = std::min(out.size(), view.bytes.size() - view.cursor);
    std::ranges::copy(view.bytes.subspan(view.cursor, n), out.begin());
    view.cursor += n;
    return n;
  }

  static auto seek(void* p, std::uint64_t offset) noexcept -> bool {
    static_cast<MemoryView*>(p)->cursor = offset;
    return true;
  }

  static auto tell(void* p) noexcept -> std::uint64_t { return static_cast<MemoryView*>(p)->cursor; }

  static auto size(void* p) noexcept -> std::uint64_t { return static_cast<MemoryView*>(p)->bytes.size(); }

  static auto destroy(void* p) noexcept -> void { delete static_cast<MemoryView*>(p); }
};

auto ByteSource::memory(std::span<std::byte const> bytes) -> ByteSource {
  return {
    new MemoryView{bytes},
     {MemoryView::read, MemoryView::seek, MemoryView::tell, MemoryView::size, MemoryView::destroy}
  };
}
}  // namespace engine
