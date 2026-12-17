export module dnh.engine.content;
import std;
export import dnh.engine.vfs;
export import dnh.engine.native;

export namespace engine::content {
struct Fingerprint {
  std::uint64_t     index{}, change{}, write{}, hash{};
  unsigned          volume{}, length{};
  std::vector<char> normalized;
  std::wstring      backing;
  bool              archived{};
};

// Keep a resolver ticket with the open file. A late read cannot populate a
// newer mount's dependency table. File contents are never shared across runs.
class Catalog {
  std::mutex                          mutex_;
  std::uint64_t                       generation_{1};
  std::map<std::wstring, Fingerprint> stamps_;
  bool                                closed_{};

  void invalidate() {
    ++generation_;
    stamps_.clear();
    // Prefetched programs contain no VFS handles. Take() requires a freshly
    // validated dependency key before any image can become visible.
  }

 public:
  script::ReadAhead queue;

  auto resolve(vfs::FileSystem& files, std::wstring const& path, std::wstring_view root, std::uint64_t& ticket)
    -> result<vfs::Entry> {
    std::lock_guard guard(mutex_);
    ticket = generation_;
    if (closed_) return std::unexpected(error::invalid_handle);
    return files.resolve(path, root);
  }

  auto change(auto&& update) -> void {
    std::lock_guard guard(mutex_);
    if (closed_) return;
    update();
    invalidate();
  }

  auto lookup(std::wstring const& path, auto&& visit) -> bool {
    std::lock_guard guard(mutex_);
    auto const      it = stamps_.find(path);
    return it != stamps_.end() && visit(std::as_const(it->second));
  }

  auto publish(std::uint64_t ticket, std::wstring const& path, Fingerprint stamp) -> bool {
    std::lock_guard guard(mutex_);
    if (closed_ || ticket != generation_) return false;
    stamps_.insert_or_assign(path, std::move(stamp));
    return true;
  }

  void close() {
    std::lock_guard guard(mutex_);
    if (!closed_) invalidate();
    queue.invalidate();
    closed_ = true;
  }
};
}  // namespace engine::content
