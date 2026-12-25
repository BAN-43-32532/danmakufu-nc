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
  bool              utf16_source{};
};

// Keep a resolver ticket with the open file. A late read cannot populate a
// newer mount's dependency table. File contents are never shared across runs.
class Catalog {
  std::mutex                                                 mutex_;
  std::atomic<std::uint64_t>                                 generation_{1};
  std::map<std::wstring, std::shared_ptr<Fingerprint const>> stamps_;
  bool                                                       closed_{};

 public:
  [[nodiscard]] auto ticket() const noexcept -> std::uint64_t { return generation_.load(); }

  [[nodiscard]] auto valid(std::uint64_t value) const noexcept -> bool { return value && value == ticket(); }

  auto resolve(vfs::FileSystem& files, std::wstring const& path, std::wstring_view root, std::uint64_t& ticket)
    -> result<vfs::Entry> {
    {
      std::scoped_lock guard(mutex_);
      ticket = generation_;
      if (closed_) return std::unexpected(error::invalid_handle);
    }
    return files.resolve(io::utf8_path(path), io::utf8_path(root));
  }

  auto change(auto&& update) -> void {
    if (!ticket() || !update()) return;
    decltype(stamps_) retired;
    std::scoped_lock  guard(mutex_);
    if (closed_) return;
    ++generation_;
    retired.swap(stamps_);
  }

  auto lookup(std::wstring const& path, auto&& visit) -> bool {
    std::shared_ptr<Fingerprint const> saved;
    {
      std::scoped_lock guard(mutex_);
      auto const       it = stamps_.find(path);
      if (it == stamps_.end()) return false;
      saved = it->second;
    }
    if (!visit(*saved)) return false;
    std::scoped_lock guard(mutex_);
    auto const       it = stamps_.find(path);
    return it != stamps_.end() && saved == it->second;
  }

  auto publish(std::uint64_t ticket, std::wstring const& path, Fingerprint stamp) -> bool {
    std::scoped_lock guard(mutex_);
    if (closed_ || ticket != generation_) return false;
    stamps_.insert_or_assign(path, std::make_unique<Fingerprint>(std::move(stamp)));
    return true;
  }

  void close() {
    decltype(stamps_) retired;
    std::scoped_lock  guard(mutex_);
    retired.swap(stamps_);
    generation_ = 0;
    closed_     = true;
  }
};
}  // namespace engine::content
