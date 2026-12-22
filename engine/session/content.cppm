export module dnc.engine.session.content;
import std;
export import dnc.engine.core.vfs;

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
  std::mutex                                                 mutex_;
  std::atomic<std::uint64_t>                                 generation_{1};
  std::map<std::wstring, std::shared_ptr<Fingerprint const>> stamps_;
  bool                                                       closed_{};

  void invalidate() {
    ++generation_;
    stamps_.clear();
    // Prefetched programs contain no VFS handles. Take() requires a freshly
    // validated dependency key before any image can become visible.
  }

 public:
  [[nodiscard]] auto ticket() const noexcept -> std::uint64_t { return generation_.load(); }

  [[nodiscard]] auto valid(std::uint64_t value) const noexcept -> bool { return value && value == ticket(); }

  auto resolve(vfs::FileSystem& files, std::wstring const& path, std::wstring_view root, std::uint64_t& ticket)
    -> result<vfs::Entry> {
    {
      std::lock_guard guard(mutex_);
      ticket = generation_;
      if (closed_) return std::unexpected(error::invalid_handle);
    }
    return files.resolve(path, root);
  }

  auto change(auto&& update) -> void {
    std::lock_guard guard(mutex_);
    if (!closed_ && update()) invalidate();
  }

  auto lookup(std::wstring const& path, auto&& visit) -> bool {
    std::shared_ptr<Fingerprint const> saved;
    {
      std::lock_guard guard(mutex_);
      auto const      it = stamps_.find(path);
      if (it == stamps_.end()) return false;
      saved = it->second;
    }
    if (!visit(*saved)) return false;
    std::lock_guard guard(mutex_);
    auto const      it = stamps_.find(path);
    return it != stamps_.end() && saved == it->second;
  }

  auto publish(std::uint64_t ticket, std::wstring const& path, Fingerprint stamp) -> bool {
    std::lock_guard guard(mutex_);
    if (closed_ || ticket != generation_) return false;
    stamps_.insert_or_assign(path, std::shared_ptr<Fingerprint const>(new Fingerprint(std::move(stamp))));
    return true;
  }

  void close() {
    std::lock_guard guard(mutex_);
    if (!closed_) invalidate();
    generation_ = 0;
    closed_     = true;
  }
};
}  // namespace engine::content
