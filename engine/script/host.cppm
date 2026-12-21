export module dnc.engine.script.host;
import std;
import dnc.engine.unicode;
import dnc.engine.world;
import dnc.engine.script;
import dnc.engine.script.dialect;

export namespace engine::script {
class LineMap {
 public:
  struct Entry {
    int          lineStart_{}, lineEnd_{}, lineStartOriginal_{}, lineEndOriginal_{};
    std::wstring path_;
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
};
enum class ReadError { missing, encoding };

struct IncludeCallbacks {
  // A size requests validation only. A full read returns BOM-prefixed UTF-16LE.
  std::function_ref<std::expected<IncludeInput, ReadError>(std::wstring const&, std::optional<std::uint32_t>)> read;
  std::function_ref<std::wstring(std::wstring)> canonical;
  std::function_ref<std::wstring(std::wstring)> disk_name;
  std::wstring_view                             module_directory;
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
};

class IncludeExpander {
 public:
  explicit IncludeExpander(IncludeCallbacks callbacks): callbacks_(callbacks) {}

  [[nodiscard]] static auto normalize(std::span<char const> bytes) -> std::vector<char>;
  [[nodiscard]] auto        verify_expansion(Expansion const& saved, std::uint64_t seed, int root_lines) const -> bool;
  [[nodiscard]] auto        expand(
    std::wstring const&   path,
    std::span<char const> source,
    LineMap&              lines,
    Cache                 cache,
    DialectProfile const& profile,
    bool                  force_text = false
  ) const -> std::expected<Expanded, IncludeError>;

 private:
  IncludeCallbacks callbacks_;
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

  explicit CommonArea(std::shared_ptr<Gate> gate = std::make_shared<Gate>()): gate_(std::move(gate)) {}

  CommonArea(CommonArea const&)                    = delete;
  auto operator=(CommonArea const&) -> CommonArea& = delete;

  ~CommonArea() {
    std::lock_guard guard(*gate_);
    gate_->invalidate();
  }

  auto clear() -> void {
    std::lock_guard guard(*gate_);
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
      fields_.erase(name);
      gate_->invalidate();
    }
  }

  auto replace(Map map) -> void {
    std::lock_guard guard(*gate_);
    for (auto const& row: map) row.second.publish();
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
  std::shared_ptr<Gate> gate_;
  world::Slots<Cell>    fields_;
};

template<class Cell, class Area, class Ref>
class BasicCommonDataStore {
  using Gate = typename Area::Gate;
  std::atomic<std::uint64_t> epoch_{1};
  std::atomic<std::uint32_t> readers_{};
  std::shared_ptr<Gate>      gate_ = std::make_shared<Gate>();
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
    if (!areas_.find(name)) areas_[name] = Ref(new Area(gate_));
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

  auto copy(std::string const& dest, std::string const& source) -> void {
    std::lock_guard guard(*gate_);
    if (auto* src = borrow(areas_.find(source))) {
      Ref target(new Area(gate_));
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

  template<bool Named, bool Write>
  auto access(
    bool                         owner_thread,
    world::FieldSlotCache<Cell>& fc,
    auto&                        sites,
    Cell const*                  area,
    Cell const&                  key,
    Cell const&                  input,
    auto&&                       intern_key
  ) -> Cell {
    std::unique_lock guard(*gate_, std::defer_lock);
    if (!owner_thread || !exclusive()) guard.lock();
    auto const                            version = epoch();
    auto*                                 slot    = fc.slot;
    std::optional<std::unique_lock<Gate>> other;
    if (!fc.matches(area, key, version, gate_.get())) {
      auto cached = [&](unsigned i, Cell const& item) -> world::Key const& {
        return sites[i].resolve(item, names_.identity(), [&]() -> auto& { return intern_key(item); });
      };
      auto* data = Named ? borrow(areas_.locate(cached(0, *area), false)) : current();
      fc.slot    = nullptr;
      if (!data) return Write ? Cell{} : input;
      if (data->gate_ != gate_) other.emplace(*data->gate_);
      slot = data->fields_.locate(cached(Named ? 1 : 0, key), Write);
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
    if constexpr (Write) {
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
  void*                                  string_type;
  std::function_ref<void*(Value const&)> array_type;
};

[[nodiscard]] auto encode_record(Value const& item) -> std::vector<std::byte>;
[[nodiscard]] auto decode_record(std::span<std::byte const> bytes, RecordTypes types) -> Value;
}  // namespace engine::script
