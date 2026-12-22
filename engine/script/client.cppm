export module dnc.engine.script.client;
import std;
import dnc.engine.script;
import dnc.engine.script.host;
import dnc.engine.script.vm;

export namespace engine::script {
struct SourceStamp {
  bool          manifest{};
  std::uint64_t root_digest{}, bindings{}, seed{};
  unsigned      root_size{};
  int           root_lines{};
  Expansion     dependencies;
};

template<class Handle>
class CompilationCache {
  std::mutex                                  mutex_;
  std::map<std::wstring, Handle, std::less<>> compiled_;

 public:
  void clear() {
    decltype(compiled_) retired;
    std::scoped_lock    lock(mutex_);
    compiled_.swap(retired);
  }

  void publish(std::wstring name, Handle data) {
    std::scoped_lock lock(mutex_);
    std::swap(compiled_[std::move(name)], data);
  }

  [[nodiscard]] Handle find(std::wstring_view name, std::uint64_t signature) {
    std::scoped_lock lock(mutex_);
    auto             it = compiled_.find(name);
    if (it == compiled_.end() || it->second == Handle{} || it->second->bindings != signature) return {};
    return it->second;
  }
};

struct Compilation {
  std::uint64_t      digest{};
  bool               hit{}, force_text{};
  [[nodiscard]] bool verify(SourceStamp const& saved, IncludeCallbacks callbacks, std::uint64_t hash) const;
  [[nodiscard]] bool compile(
    SourceStamp&                  unit,
    std::uint64_t                 bindings,
    std::function_ref<bool(bool)> expand,
    std::function_ref<bool()>     build
  );
};

class Execution {
  std::unique_ptr<VirtualMachine> machine_;

 public:
  void reset() noexcept { machine_.reset(); }

  [[nodiscard]] VirtualMachine* get() const noexcept { return machine_.get(); }

  [[nodiscard]] bool attach(CompiledScript* code, void* context);
  [[nodiscard]] bool run(std::optional<std::string_view> event = {});
  void               pause(bool paused);
};

[[nodiscard]] std::wstring error_source(std::span<char const> bytes, int line);

// The registry outlives an in-flight notification, but links never own managers.
template<class Owner, class Cell, class Hooks, class Run = std::vector<Owner>>
class ScriptGroup {
  using Registry = ScriptRegistry<Owner, Cell, Hooks, Run>;

  struct Node {
    Registry          table;
    std::atomic<bool> attached{true}, paused{};

    explicit Node(std::atomic<std::int64_t>* ids): table(ids) {}
  };

  std::shared_ptr<Node>            node_;
  std::vector<std::weak_ptr<Node>> links_;

  static void deliver(std::shared_ptr<Node> const& node, auto& send) {
    if (!node || !node->attached || node->paused) return;
    auto& live     = node->table.running();
    // Keep owners alive across nested broadcasts, including self-close.
    auto  snapshot = std::vector<Owner>(std::from_range, live);
    for (auto const& owner: snapshot) {
      if (!node->attached || node->paused) break;
      if (!Hooks::ended(owner) && !send(owner)) break;
    }
  }

 public:
  explicit ScriptGroup(std::atomic<std::int64_t>* ids = nullptr): node_(std::make_unique<Node>(ids)) {}

  ScriptGroup(ScriptGroup const&)                    = delete;
  ScriptGroup(ScriptGroup&&)                         = delete;
  auto operator=(ScriptGroup const&) -> ScriptGroup& = delete;
  auto operator=(ScriptGroup&&) -> ScriptGroup&      = delete;

  ~ScriptGroup() { detach(); }

  void detach() noexcept { node_->attached = false; }

  [[nodiscard]] auto pin_registry() const noexcept -> std::shared_ptr<Registry> { return {node_, &node_->table}; }

  [[nodiscard]] Registry& table() noexcept { return node_->table; }

  void link(ScriptGroup& other) { links_.emplace_back(other.node_); }

  static void mutual(ScriptGroup& a, ScriptGroup& b) {
    a.link(b);
    b.link(a);
  }

  void pause(bool paused) noexcept { node_->paused = paused; }

  void broadcast(auto send) {
    auto local = node_;
    std::erase_if(links_, [](auto const& weak) {
      auto n = weak.lock();
      return !n || !n->attached;
    });
    auto links = links_;
    deliver(local, send);
    for (auto const& weak: links) {
      if (!local->attached) break;
      deliver(weak.lock(), send);
    }
  }

  void work(int type, auto dispatch) {
    auto node = node_;
    if (!node->attached || node->paused) return;
    node->table.work(type, [&](Owner const& owner, bool ending) {
      if (!node->attached) return false;
      return dispatch(owner, ending, ending ? "Finalize" : "MainLoop");
    });
  }

  [[nodiscard]] int threads(auto count) {
    int total{};
    for (auto const& owner: table().running()) {
      int n  = std::max(0, count(owner));
      total += std::min(n, std::numeric_limits<int>::max() - total);
    }
    return total;
  }

  void terminate(auto stop) {
    auto run = std::vector<Owner>(std::from_range, table().running());
    for (auto const& owner: run) stop(owner);
  }
};
}  // namespace engine::script
