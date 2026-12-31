export module dnc.engine.script.host;
import std;
import dnc.engine.core.callback;
import dnc.engine.asset.unicode;
import dnc.engine.sim.world;
import dnc.engine.script;
import dnc.engine.script.dialect;

namespace ranges = std::ranges;

export namespace engine::script {
class LineMap {
 public:
  struct Entry {
    int          line_start{}, line_end{}, line_start_original{}, line_end_original{};
    std::wstring path;
  };

  auto               add(std::wstring path, int line_add, int line_count) -> bool;
  [[nodiscard]] auto lookup(int line) const -> Entry;
  [[nodiscard]] auto path_at(int line) const noexcept -> std::wstring_view;

  [[nodiscard]] auto root_path() const noexcept -> std::wstring_view { return root_; }

  auto clear() noexcept -> void {
    entries_.clear();
    root_.clear();
  }

 private:
  [[nodiscard]] auto find(int line) const noexcept -> Entry const*;
  std::vector<Entry> entries_;
  std::wstring       root_;
};

struct IncludeInput {
  std::vector<char> normalized;
  std::uint64_t     digest{};
  std::uint32_t     size{};
  bool              utf16_source{};
};
enum class ReadError : std::uint8_t { missing, encoding };

struct IncludeCallbacks {
  // A size requests validation only. A full read returns BOM-prefixed UTF-16LE.
  engine::FunctionRef<std::expected<IncludeInput, ReadError>(std::wstring const&, std::optional<std::uint32_t>)> read;
  engine::FunctionRef<std::wstring(std::wstring)> canonical;
  engine::FunctionRef<std::wstring(std::wstring)> disk_name;
  std::wstring_view                               module_directory;
};

struct IncludeError {
  std::wstring      message;
  int               line{};
  std::vector<char> source;
};

struct Expanded {
  std::vector<char> source;
  Expansion         dependencies;
  std::uint64_t     seed{};
  int               root_lines{};
  bool              manifest_hit{};
  bool              used_fallback{};
};

enum class IncludeScope : std::uint8_t { global, stage, package };

struct IncludeExpander {
  [[nodiscard]] static auto normalize(std::span<char const> bytes) -> std::vector<char>;
  [[nodiscard]] static auto
  verify_expansion(IncludeCallbacks callbacks, std::uint64_t seed, Expansion const& saved, int root_lines) -> bool;
  [[nodiscard]] static auto expand(
    IncludeCallbacks      callbacks,
    std::wstring const&   path,
    std::span<char const> source,
    LineMap&              lines,
    Cache                 cache,
    DialectProfile const& profile,
    bool                  force_text     = false,
    bool                  converted_root = {},
    IncludeScope          scope          = IncludeScope::global
  ) -> std::expected<Expanded, IncludeError>;
};

// An imported replay area may outlive its original store. Disconnect the
// epoch under its gate before destroying the store, retaining the mutex.
template<class Mutex>
struct CommonGate: Mutex {
  std::atomic<std::uint64_t>* epoch{};

  auto invalidate() const noexcept -> void {
    if (epoch) epoch->fetch_add(1, std::memory_order_release);
  }
};

template<class Cell = Value, class Mutex = std::recursive_mutex>
class CommonArea {
 public:
  using Gate = CommonGate<Mutex>;
  using Map  = typename world::Slots<Cell>::Map;

  explicit CommonArea(std::shared_ptr<Gate> gate = std::make_unique<Gate>()): gate_(std::move(gate)) {}

  CommonArea(CommonArea const&)                    = delete;
  auto operator=(CommonArea const&) -> CommonArea& = delete;

  ~CommonArea() {
    std::lock_guard guard(*gate_);
    gate_->invalidate();
  }

  auto clear() -> void {
    std::lock_guard guard(*gate_);
    tokens_.clear();
    fields_.clear();
    gate_->invalidate();
  }

  auto contains(std::string const& name) -> bool {
    std::lock_guard guard(*gate_);
    return fields_.find(name) != nullptr;
  }

  auto get(std::string const& name, Cell const& fallback = {}) -> Cell {
    std::lock_guard guard(*gate_);
    auto*           item = fields_.find(name);
    return item ? *item : fallback;
  }

  auto set(std::string const& name, Cell item) -> void {
    std::lock_guard guard(*gate_);
    item.publish();
    fields_[name] = std::move(item);
  }

  auto erase(std::string const& name) -> void {
    std::lock_guard guard(*gate_);
    if (fields_.find(name)) {
      tokens_.erase(name);
      fields_.erase(name);
      gate_->invalidate();
    }
  }

  auto replace(Map map) -> void {
    std::lock_guard guard(*gate_);
    for (auto const& row: map) row.second.publish();
    tokens_.clear();
    fields_.replace(std::move(map));
    gate_->invalidate();
  }

  auto copy(CommonArea const& src) -> void {
    if (&src != this)
      replace([&] {
        std::lock_guard guard(*src.gate_);
        return src.fields_.rows();
      }());
  }

  auto keys() const -> std::vector<std::string> {
    std::lock_guard guard(*gate_);
    return fields_.keys();
  }

 protected:
  template<class, class, class>
  friend class BasicCommonDataStore;
  std::shared_ptr<Gate>                gate_;
  world::Slots<Cell>                   fields_;
  // Erasure invalidates the identity even if a later key reuses the same storage.
  std::map<std::string, std::uint64_t> tokens_;
};

template<class Cell, class Area, class Ref>
class BasicCommonDataStore {
  using Gate = typename Area::Gate;
  std::atomic<std::uint64_t> epoch_{1};
  std::atomic<std::uint32_t> readers_{};
  std::shared_ptr<Gate>      gate_ = std::make_unique<Gate>();
  world::Names               names_;
  Ref*                       active_{};
  std::string                default_name_;
  world::Slots<Ref>          areas_;

  static auto borrow(Ref* ref) -> Area* { return ref ? ref->operator->() : nullptr; }

 public:
  BasicCommonDataStore() {
    gate_->epoch = &epoch_;
    create("");
  }

  BasicCommonDataStore(BasicCommonDataStore const&)                    = delete;
  auto operator=(BasicCommonDataStore const&) -> BasicCommonDataStore& = delete;

  ~BasicCommonDataStore() {
    std::lock_guard guard(*gate_);
    gate_->epoch = nullptr;
  }

  class SharedAccessScope {
    BasicCommonDataStore& store_;

   public:
    explicit SharedAccessScope(BasicCommonDataStore& store) noexcept: store_(store) {
      store_.readers_.fetch_add(1, std::memory_order_acq_rel);
    }

    SharedAccessScope(SharedAccessScope const&)                    = delete;
    auto operator=(SharedAccessScope const&) -> SharedAccessScope& = delete;

    ~SharedAccessScope() { store_.readers_.fetch_sub(1, std::memory_order_release); }
  };

  auto exclusive() const noexcept -> bool { return readers_.load(std::memory_order_acquire) == 0; }

  auto epoch() const noexcept -> std::uint64_t { return epoch_.load(std::memory_order_acquire); }

  auto gate() const noexcept -> Gate& { return *gate_; }

  auto make_area() const -> Ref { return Ref(std::make_unique<Area>(gate_)); }

  auto clear() -> void {
    std::lock_guard guard(*gate_);
    active_ = nullptr;
    areas_.clear();
    names_.clear();
    gate_->invalidate();
  }

  auto contains(std::string const& name) -> bool {
    std::lock_guard guard(*gate_);
    return areas_.find(name) != nullptr;
  }

  auto create(std::string const& name) -> void {
    std::lock_guard guard(*gate_);
    if (!areas_.find(name)) areas_[name] = Ref(std::make_unique<Area>(gate_));
  }

  auto erase(std::string const& name) -> void {
    std::lock_guard guard(*gate_);
    active_ = nullptr;
    areas_.erase(name);
    gate_->invalidate();
  }

  auto get(std::string const& name) -> Ref {
    std::lock_guard guard(*gate_);
    auto*           ref = areas_.find(name);
    return ref ? *ref : Ref{};
  }

  auto set(std::string const& name, Ref area) -> void {
    std::lock_guard guard(*gate_);
    areas_[name] = std::move(area);
    gate_->invalidate();
  }

  struct CopyArea {
    std::string const& dest;
    std::string const& source;
  };

  auto copy(CopyArea request) -> void {
    auto const& [dest, source] = request;
    std::lock_guard guard(*gate_);
    if (auto* src = borrow(areas_.find(source))) {
      Ref target(std::make_unique<Area>(gate_));
      target->copy(*src);
      areas_[dest] = std::move(target);
      gate_->invalidate();
    }
  }

  auto keys() const -> std::vector<std::string> {
    std::lock_guard guard(*gate_);
    return areas_.keys();
  }

  auto default_name() const -> std::string {
    std::lock_guard guard(*gate_);
    return default_name_;
  }

  auto select(std::string name) -> void {
    std::lock_guard guard(*gate_);
    if (default_name_ != name) {
      active_       = nullptr;
      default_name_ = std::move(name);
      gate_->invalidate();
    }
  }

  // Borrowed slots and interned names require a pinned gate or exclusive access.
  auto current() -> Area* {
    if (!active_) active_ = areas_.find(default_name_);
    return borrow(active_);
  }

  auto intern(std::u32string_view text, std::size_t hint, auto&& encode) -> world::Key const& {
    return names_.intern(text, hint, encode);
  }

  template<bool Named, bool write_buffer_bytes>
  auto access(
    bool                         owner_thread,
    world::FieldSlotCache<Cell>& fc,
    auto&                        sites,
    Cell const*                  area,
    Cell const&                  key,
    auto&&                       intern_key,
    Cell const&                  input
  ) -> Cell {
    std::unique_lock guard(*gate_, std::defer_lock);
    if (!owner_thread || !exclusive()) guard.lock();
    auto const             version = epoch();
    auto*                  slot    = fc.slot;
    std::unique_lock<Gate> other;
    if (!fc.matches(area, key, version, gate_.get())) {
      auto cached = [&](unsigned i, Cell const& item) -> world::Key const& {
        return sites[i].resolve(item, names_.identity(), [&]() -> auto& { return intern_key(item); });
      };
      auto* data = Named ? borrow(areas_.locate(cached(0, *area), false)) : current();
      fc.slot    = nullptr;
      if (!data) return write_buffer_bytes ? Cell{} : input;
      if (data->gate_ != gate_) other = std::unique_lock{*data->gate_};
      slot = data->fields_.locate(cached(Named ? 1 : 0, key), write_buffer_bytes);
      if (!slot) return input;
      if (!other) {
        if constexpr (Named) fc.area_held = *area;
        fc.key_held   = key;
        fc.epoch      = version;
        fc.owner_gate = gate_.get();
        fc.gate_pin   = gate_;
        fc.slot       = slot;
      }
    }
    if constexpr (write_buffer_bytes) {
      if (!slot->shares(input)) {
        input.publish();
        *slot = input;
      }
      return {};
    }
    return *slot;
  }
};

using CommonDataStore = BasicCommonDataStore<Value, CommonArea<>, std::shared_ptr<CommonArea<>>>;

struct RecordTypes {
  void*                                    string_type;
  engine::FunctionRef<void*(Value const&)> array_type;
};

[[nodiscard]] auto encode_record(Value const& item, bool typed = false) -> std::vector<std::byte>;
[[nodiscard]] auto decode_record(std::span<std::byte const> bytes, RecordTypes types, bool typed = false) -> Value;

// Load callbacks and Initialize may synchronously start another script. Never
// hold the registry mutex across user code or a wait for a worker publication.
template<class Owner, class Cell, class Hooks, class Run = std::vector<Owner>>
class ScriptRegistry {
  using Id = std::int64_t;

  struct Load {
    Owner           owner;
    std::wstring    path;
    std::thread::id loader{};
    std::uint64_t   ticket{};
    bool            discarded{};
  };

  std::atomic<Id>*   sequence_;
  Id                 local_{};
  mutable std::mutex mutex_;
  std::wstring       error_;
  std::map<Id, Load> loads_;
  std::uint64_t      generation_{};
  std::vector<Owner> starting_, ready_;
  Run                running_;
  std::uint64_t      running_version_{};
  std::map<Id, Cell> results_;
  bool               closing_{};

  auto lookup(Id id, bool search_load = true) const -> Owner {
    if (search_load)
      if (auto it = loads_.find(id); it != loads_.end() && !it->second.discarded) return it->second.owner;
    for (auto const& item: starting_)
      if (Hooks::id(item) == id) return item;
    for (auto const& item: ready_)
      if (Hooks::id(item) == id) return item;
    for (auto const& item: running_)
      if (Hooks::id(item) == id) return item;
    return {};
  }

  auto close_matching(auto&& match, bool main_thread) -> std::vector<Owner> {
    std::vector<Owner> cleanup;
    std::lock_guard    guard(mutex_);
    auto               scan = [&](auto const& queue) {
      for (auto const& item: queue) {
        if (!match(item)) continue;
        Hooks::end(item);
        auto result = Hooks::result(item);
        result.publish();
        results_[Hooks::id(item)] = std::move(result);
        // Preserve the legacy eviction order even for out-of-order closures.
        if (results_.size() > max_closed_results) results_.erase(results_.begin());
        if (Hooks::needs_cleanup(item)) {
          if (main_thread) cleanup.push_back(item);
          else Hooks::defer_cleanup(item);
        }
      }
    };
    scan(running_);
    scan(ready_);
    scan(starting_);
    return cleanup;
  }

 public:
  static constexpr std::size_t max_closed_results = 100;

  explicit ScriptRegistry(std::atomic<Id>* sequence = nullptr): sequence_(sequence) {}

  auto issue() -> Id {
    std::lock_guard guard(mutex_);
    return sequence_ ? ++*sequence_ : ++local_;
  }

  auto set_error(std::wstring error) -> void {
    std::lock_guard guard(mutex_);
    error_ = std::move(error);
  }

  auto error() const -> std::wstring {
    std::lock_guard guard(mutex_);
    return error_;
  }

  auto failed() const -> bool {
    std::lock_guard guard(mutex_);
    return !error_.empty();
  }

  auto find(Id id, bool search_load = true) const -> Owner {
    std::lock_guard guard(mutex_);
    return lookup(id, search_load);
  }

  auto enqueue(Owner const& owner, std::wstring path) -> std::uint64_t {
    auto const       id = Hooks::id(owner);
    std::scoped_lock lock(mutex_);
    if (++generation_ == 0) ++generation_;
    loads_[id] = {owner, std::move(path), {}, generation_};
    return generation_;
  }

  struct Ticket {
    std::uint64_t value{};
  };

  auto claim(Id id, Ticket token = {}) -> std::wstring {
    auto             ticket = token.value;
    std::scoped_lock lock(mutex_);
    auto             it = loads_.find(id);
    if (it == loads_.end() || it->second.path.empty() || (ticket && it->second.ticket != ticket)) return {};
    it->second.loader = std::this_thread::get_id();
    return std::exchange(it->second.path, {});
  }

  // A synchronous worker can already have taken the path. Only its owner can publish after that.
  auto cancel_pending(Owner const& owner, std::uint64_t ticket) -> void {
    auto const id = Hooks::id(owner);
    {
      std::scoped_lock lock(mutex_);
      auto             it = loads_.find(id);
      if (it == loads_.end() || it->second.ticket != ticket || it->second.path.empty()) return;
      loads_.erase(it);
    }
    Hooks::publish(owner);
  }

  auto publish(Owner const& owner, bool success) -> void {
    auto const id = Hooks::id(owner);
    {
      std::scoped_lock lock(mutex_);
      auto             it = loads_.find(id);
      if (it == loads_.end()) {
        if (success) loads_.emplace(id, Load{owner, {}});
      } else if (it->second.owner == owner) {
        if (success && !it->second.discarded) it->second = Load{owner, {}};
        else loads_.erase(it);
      }
    }
    Hooks::publish(owner);
  }

  // Boss data is queried before Initialize. A loader may need to claim its own
  // queued dependency, but must never block on its own Loading event.
  [[nodiscard]] auto await_load(Id id, bool worker, auto&& load) -> Owner {
    Owner        owner;
    std::wstring path;
    {
      std::scoped_lock guard(mutex_);
      auto             it = loads_.find(id);
      if (it == loads_.end() || it->second.discarded) return lookup(id, false);
      auto& slot = it->second;
      owner      = slot.owner;
      if (!Hooks::loaded(owner)) {
        if (slot.loader == std::this_thread::get_id()) {
          error_ = L"Circular script load";
          return {};
        }
        if (worker && !slot.path.empty()) {
          slot.loader = std::this_thread::get_id();
          path.swap(slot.path);
        }
      }
    }
    if (!path.empty()) load(std::move(path), owner);
    Hooks::wait(owner);
    std::scoped_lock guard(mutex_);
    return lookup(id) == owner ? owner : Owner{};
  }

  auto unload(Id id) -> void {
    Owner pending;
    {
      std::lock_guard guard(mutex_);
      auto            it = loads_.find(id);
      if (it == loads_.end()) return;
      auto& state = it->second;
      if (state.loader != std::thread::id{}) {
        // The loader publishes completion after relinquishing its mutable data.
        state.discarded = true;
        return;
      }
      if (!state.path.empty()) pending = state.owner;
      loads_.erase(it);
    }
    if (pending) Hooks::publish(pending);
  }

  auto running(Id id) const -> bool {
    std::lock_guard guard(mutex_);
    auto            includes = [id](auto const& queue) {
      return ranges::any_of(queue, [id](auto const& item) { return Hooks::id(item) == id; });
    };
    return includes(running_) || includes(ready_) || includes(starting_);
  }

  auto start(Id id, bool worker, auto&& load, auto&& initialize, bool unload_after_start = true) -> void {
    auto owner = await_load(id, worker, load);
    if (!owner) return;
    {
      std::lock_guard guard(mutex_);
      auto            it = loads_.find(id);
      if (it == loads_.end() || it->second.discarded || it->second.owner != owner || lookup(id, false)) return;
      if (unload_after_start) loads_.erase(it);
      Hooks::starting(owner, worker);
      if (worker) starting_.push_back(owner);
      else {
        running_.push_back(owner);
        ++running_version_;
      }
    }
    bool const ok = !failed() && initialize(owner);
    if (worker) {
      std::lock_guard guard(mutex_);
      std::erase(starting_, owner);
      Hooks::starting(owner, false);
      if (ok && error_.empty()) ready_.push_back(owner);
    }
  }

  // Only the main thread appends to the running sequence. Worker starts are
  // made visible in completion order at the next work boundary.
  auto work(int type, auto&& dispatch) -> void {
    {
      std::lock_guard guard(mutex_);
      if (!ready_.empty()) ++running_version_;
      running_.insert(running_.end(), std::make_move_iterator(ready_.begin()), std::make_move_iterator(ready_.end()));
      ready_.clear();
      closing_ = false;
    }
    auto it = running_.begin();
    while (it != running_.end()) {
      auto owner = *it;
      if constexpr (requires { owner->paused(); }) {
        if (owner->paused()) {
          ++it;
          continue;
        }
      }
      if (type != -1 && Hooks::type(owner) != type) {
        ++it;
        continue;
      }
      bool const                           ending = Hooks::ended(owner);
      ranges::range_difference_t<Run> position{};
      if constexpr (ranges::random_access_range<Run>) position = it - running_.begin();
      if (!dispatch(owner, ending)) return;
      if constexpr (ranges::random_access_range<Run>) it = running_.begin() + position;
      if (ending) {
        std::lock_guard guard(mutex_);
        it = running_.erase(it);
        ++running_version_;
        closing_ = true;
      } else {
        ++it;
        closing_ |= Hooks::ended(owner);
      }
    }
  }

  // The manager joins its loaders before orphaning. Drop owners outside the registry lock.
  auto orphan() -> void {
    decltype(loads_)   loads;
    Run                running;
    std::vector<Owner> starting, ready;
    {
      std::lock_guard lock(mutex_);
      loads.swap(loads_);
      running.swap(running_);
      starting.swap(starting_);
      ready.swap(ready_);
      ++running_version_;
      closing_ = false;
    }
    for (auto const& [id, state]: loads)
      if (!state.path.empty()) Hooks::publish(state.owner);
  }

  auto running() noexcept -> Run& { return running_; }

  [[nodiscard]] auto running_version() const noexcept -> std::uint64_t { return running_version_; }

  auto has_closing() const noexcept -> bool { return closing_; }

  auto close(Id id, bool main_thread) -> std::vector<Owner> {
    return close_matching([&](Owner const& item) { return Hooks::id(item) == id; }, main_thread);
  }

  auto close_type(int type, bool main_thread) -> std::vector<Owner> {
    return close_matching([&](Owner const& item) { return Hooks::type(item) == type; }, main_thread);
  }

  auto closed(Id id) const -> bool {
    std::lock_guard guard(mutex_);
    auto            owner = lookup(id);
    return owner == nullptr || Hooks::ended(owner);
  }

  auto saved_result(Id id, bool search_load, bool search_closed = true) const -> std::optional<Cell> {
    std::lock_guard guard(mutex_);
    auto            owner = lookup(id, search_load);
    if (owner != nullptr && Hooks::loaded(owner) && !Hooks::initializing(owner)) return Hooks::result(owner);
    if (search_closed)
      if (auto it = results_.find(id); it != results_.end()) return it->second;
    return {};
  }

  auto result(Id id) const -> Cell { return saved_result(id, true).value_or(Cell{}); }
};
}  // namespace engine::script
