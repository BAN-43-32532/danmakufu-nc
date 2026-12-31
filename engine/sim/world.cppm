export module dnc.engine.sim.world;
import std;

export namespace engine::world {
// Script ids are scoped to one manager. The generation is internal.
using Id = std::uint32_t;

struct Handle {
  Id generation{};
};

static_assert(sizeof(Handle) == 4);

// Woo deadlines are absolute eligible ticks, relative to creation of the first reservation.
class ShotReservations {
 public:
  struct Child {
    unsigned frame;
    Id       id;
    double   radius, angle;
    Handle   ticket{};
  };

 private:
  std::vector<Child> entries_, missed_;
  std::size_t        first_{};
  unsigned           clock_{};

 public:
  auto empty() const noexcept -> bool { return first_ == entries_.size(); }

  auto clock() const noexcept -> unsigned { return clock_; }

  auto advance_empty() noexcept -> void { ++clock_; }

  auto add(Child child) -> void {
    // Past deadlines never spawn, but still belong to the parent until its destruction.
    auto& list  = child.frame < clock_ ? missed_ : entries_;
    auto  begin = list.begin() + static_cast<std::ptrdiff_t>(child.frame < clock_ ? 0 : first_);
    list.insert(std::ranges::upper_bound(begin, list.end(), child.frame, {}, &Child::frame), child);
  }

  auto step(auto&& emit) -> void {
    auto now = clock_++;
    while (!empty() && entries_[first_].frame == now) {
      auto entry = entries_[first_++];
      emit(entry);
    }
    if (first_ && first_ >= entries_.size() - first_) {
      entries_.erase(entries_.begin(), entries_.begin() + static_cast<std::ptrdiff_t>(first_));
      first_ = 0;
    }
  }

  auto remaining(auto&& visit) const -> void {
    for (auto const& c: missed_) visit(c);
    for (auto const& c: std::span(entries_).subspan(first_)) visit(c);
  }
};

struct RetiredShots {
  struct Owner {
    Id               id;
    Handle           ticket;
    ShotReservations children;
  };

  std::vector<Owner> owners;

  auto collect(auto const& slots, auto&& remove) -> void {
    if (owners.empty()) return;
    auto batch = std::exchange(owners, {});
    for (auto& owner: batch) {
      if (slots.pinned(owner.id, owner.ticket)) owners.push_back(std::move(owner));
      else
        owner.children.remaining([&](auto const& child) {
          if (slots.valid(child.id, child.ticket)) remove(child.id);
        });
    }
  }
};

class Ring {
  std::vector<Id> slots_;
  std::size_t     head_{}, count_{};

 public:
  auto reset(std::size_t capacity) -> void {
    slots_.resize(capacity);
    head_ = count_ = 0;
  }

  auto size() const noexcept -> std::size_t { return count_; }

  auto push(Id id) noexcept -> void {
    if (count_ == slots_.size()) std::terminate();
    auto i                                            = head_ + count_++;
    slots_[i < slots_.size() ? i : i - slots_.size()] = id;
  }

  auto pop() noexcept -> Id {
    if (!count_) std::terminate();
    auto id = slots_[head_];
    if (++head_ == slots_.size()) head_ = 0;
    --count_;
    return id;
  }

  // Explicit script-id assignment is rare, but cannot reorder the other ids.
  auto remove(Id id) noexcept -> bool {
    auto n = count_;
    for (std::size_t i = 0; i < n; ++i) {
      auto next = pop();
      if (next != id) push(next);
    }
    return n != count_;
  }
};

enum class Kind : std::uint8_t { vacant, legacy, sprite, item, shot };

struct Slot {
  Id                  tag{};
  static constexpr Id mask = (Id{1} << 24U) - 1;

  auto generation() const noexcept -> Id { return tag & mask; }

  auto kind() const noexcept -> Kind { return static_cast<Kind>(tag >> 24U); }

  Id row{};

  [[nodiscard]] auto body() const noexcept -> bool { return kind() == Kind::shot || kind() == Kind::item; }
};

static_assert(sizeof(Slot) == 8);

class SlotTable {
  std::uint64_t revision_{};

  struct Activation {
    Id id;
    Id generation : 24;
    Id ticks      : 1;
  };

  std::vector<Slot>       slots_;
  std::vector<Activation> active_;
  std::vector<Id>         work_, pins_;

  struct WriteStamp {
    std::uint64_t tick{};
    Id            generation{};
    bool          motion{};
  };

  std::uint64_t           write_tick_{1};
  std::vector<WriteStamp> writes_;
  enum class Activity : unsigned char { absent, suspended, active };
  std::vector<unsigned char> queued_;
  std::vector<Activity>      activity_;
  Ring                       free_;
  bool                       dirty_{};
  Id                         serial_{};

  auto bind(Id id, Kind kind, Id row) -> Id {
    // Zero denotes the unissued generation. Never compare just an id across a callback.
    constexpr auto mask = Slot::mask;
    serial_             = serial_ % mask + 1;
    ++revision_;
    slots_[id]    = Slot{serial_ | (static_cast<Id>(kind) << 24U), row};
    writes_[id]   = {};
    pins_[id]     = 0;
    queued_[id]   = 0;
    activity_[id] = Activity::absent;
    return id;
  }

 public:
  auto capacity() const noexcept -> std::size_t { return slots_.size(); }

  auto unused() const noexcept -> std::size_t { return free_.size(); }

  auto size() const noexcept -> std::size_t { return active_.size(); }

  auto count(bool observe) const noexcept -> std::size_t { return observe ? size() : work_.size(); }

  auto work(std::size_t i, bool observe) const noexcept -> Id { return observe ? static_cast<Id>(i) : work_[i]; }

  [[nodiscard]] auto revision() const noexcept -> std::uint64_t { return revision_; }

  [[nodiscard]] auto resolve(Id id) const noexcept -> Slot { return id < slots_.size() ? slots_[id] : Slot{}; }

  auto current(Id id) const noexcept -> Handle { return {slots_[id].generation()}; }

  auto begin_writes() noexcept -> void { ++write_tick_; }

  auto mark_written(Id id, bool motion = true) noexcept -> void {
    if (kind(id) == Kind::vacant) return;
    auto&      stamp      = writes_[id];
    auto const generation = current(id).generation;
    if (stamp.tick != write_tick_ || stamp.generation != generation)
      stamp = {.tick = write_tick_, .generation = generation};
    stamp.motion |= motion;
  }

  [[nodiscard]] auto script_written(Id id, Id generation, bool motion_only = false) const noexcept -> bool {
    return valid(id, {generation})
        && writes_[id].tick == write_tick_
        && writes_[id].generation == generation
        && (!motion_only || writes_[id].motion);
  }

  auto kind(Id id) const noexcept -> Kind { return id < capacity() ? slots_[id].kind() : Kind::vacant; }

  auto row(Id id) const noexcept -> Id { return slots_[id].row; }

  auto relocate(Id id, Id row) noexcept -> void {
    ++revision_;
    slots_[id].row = row;
  }

  auto valid(Id id, Handle h) const noexcept -> bool {
    return kind(id) != Kind::vacant && slots_[id].generation() == h.generation;
  }

  auto ordered(std::size_t i) const noexcept -> Id {
    auto a = active_[i];
    return valid(a.id, {a.generation}) ? a.id : ~Id{};
  }

  auto recycle(Id id) noexcept -> void {
    if (kind(id) == Kind::vacant && !pins_[id] && !queued_[id]) {
      queued_[id] = 1;
      free_.push(id);
    }
  }

  auto grow(std::size_t n) -> void {
    if (n <= capacity()) return;
    slots_.resize(n);
    pins_.resize(n);
    writes_.resize(n);
    activity_.resize(n);
    // Woo rebuilds free ids in ascending order on growth, excluding retained tombstones.
    free_.reset(n);
    queued_.assign(n, 0);
    for (Id id = 0; id < n; ++id) recycle(id);
  }

  auto clear() -> void {
    auto n = capacity();
    ++revision_;
    slots_.clear();
    active_.clear();
    work_.clear();
    pins_.clear();
    writes_.clear();
    activity_.clear();
    dirty_ = false;
    grow(n);
  }

  auto insert(Kind kind = Kind::legacy, Id row = 0) -> Id { return bind(free_.pop(), kind, row); }

  auto assign(Id id) -> bool {
    auto vacant = free_.remove(id);
    dirty_      = true;
    bind(id, Kind::legacy, id);
    return vacant;
  }

  auto activate(Id id, bool ticks) -> void {
    if (std::exchange(activity_[id], Activity::active) != Activity::absent) return;
    if (ticks) work_.push_back(static_cast<Id>(size()));
    active_.push_back({id, slots_[id].generation() & Slot::mask, ticks});
    ++pins_[id];
  }

  // Item collection keeps its registration until the next item pass.
  auto retain(Id id) -> Handle {
    ++pins_[id];
    return current(id);
  }

  auto pinned(Id id, Handle ticket) const noexcept -> bool {
    return id < capacity() && current(id).generation == ticket.generation && pins_[id] != 0;
  }

  auto drop(Id id, Handle ticket) -> void {
    if (id >= capacity() || current(id).generation != ticket.generation || !pins_[id]) return;
    --pins_[id];
    if (!pins_[id]) recycle(id);
  }

  auto suspend(Id id) -> void {
    if (activity_[id] == Activity::active) activity_[id] = Activity::suspended;
    dirty_ = true;
  }

  auto erase(Id id) -> bool {
    ++revision_;
    slots_[id].tag &= Slot::mask;
    dirty_          = true;
    return pins_[id] == 0;
  }

  auto compact(auto&& release) -> void {
    if (!dirty_) return;
    dirty_          = false;
    std::size_t dst = 0;
    work_.clear();
    for (auto a: active_) {
      if (slots_[a.id].generation() != a.generation) continue;
      if (kind(a.id) == Kind::vacant || activity_[a.id] == Activity::suspended) {
        activity_[a.id] = Activity::absent;
        if (!--pins_[a.id] && kind(a.id) == Kind::vacant) release(a.id);
        continue;
      }
      if (a.ticks) work_.push_back(static_cast<Id>(dst));
      active_[dst++] = a;
    }
    active_.resize(dst);
  }
};

// One native entry owns one guard and uses one object manager. Always read
// the table. Only the previous identity is retained for precise side exits.
class SlotGuard {
  enum class State : std::uint8_t { empty, armed, rejected };
  Id    id_{};
  Slot  previous_{};
  State state_{};

 public:
  auto reset() noexcept -> void { state_ = State::empty; }

  [[nodiscard]] auto rejected() const noexcept -> bool { return state_ == State::rejected; }

  [[nodiscard]] auto accept(Id id, Slot current, bool restartable) noexcept -> bool {
    if (
      restartable
      && state_ == State::armed
      && id == id_
      && (previous_.tag != current.tag || previous_.row != current.row)
    ) [[unlikely]] {
      state_ = State::rejected;
      return false;
    }
    id_       = id;
    previous_ = current;
    state_    = State::armed;
    return true;
  }
};

// Physical rows are private to one component table. Only a safe point can
// change a live row. Logical activation order is maintained by SlotTable.
class CompactingSoA {
  static constexpr unsigned  width = std::numeric_limits<std::uint64_t>::digits;
  std::vector<Id>            ids_;
  std::vector<std::uint64_t> live_;
  std::size_t                deleted_{};

 public:
  auto count() const noexcept -> std::size_t { return ids_.size(); }

  auto deleted() const noexcept -> std::size_t { return deleted_; }

  auto append(Id id) -> Id {
    auto row = static_cast<Id>(count());
    if (row == ~Id{}) std::terminate();
    if (row % width == 0) live_.push_back(0);
    live_.back() |= std::uint64_t{1} << (row % width);
    ids_.push_back(id);
    return row;
  }

  auto alive(Id row) const noexcept -> bool { return row < count() && ((live_[row / width] >> (row % width)) & 1U); }

  auto erase(Id row) noexcept -> void {
    if (!alive(row)) return;
    live_[row / width] &= ~(std::uint64_t{1} << (row % width));
    ++deleted_;
  }

  auto each(auto&& visit) const -> void {
    for (std::size_t word = 0; word < live_.size(); ++word) {
      auto bits = live_[word];
      while (bits) {
        auto row = static_cast<Id>(word * width + static_cast<unsigned>(std::countr_zero(bits)));
        visit(ids_[row], row);
        bits &= bits - 1;
      }
    }
  }

  auto compact(auto&& move, auto&& relocate) -> bool {
    // Amortize one scan over 10% churn; cap the number of unreclaimed holes.
    if (deleted_ <= std::ranges::min(std::size_t{2000}, static_cast<std::size_t>(count() / 10))) return false;
    Id dst{};
    each([&](Id id, Id src) {
      if (src != dst) {
        move(src, dst);
        ids_[dst] = id;
        relocate(id, dst);
      }
      ++dst;
    });
    ids_.resize(dst);
    live_.assign((dst + width - 1U) / width, ~std::uint64_t{});
    if (dst % width) live_.back() = (std::uint64_t{1} << (dst % width)) - 1;
    deleted_ = 0;
    return true;
  }
};

struct Epoch {};

using Identity = std::shared_ptr<Epoch const>;
using KeyId    = std::uint32_t;

template<class Value>
class ObjPropStore {
  struct Cell {
    KeyId key{};
    Value value{};
  };

  // One entry handles the usual small set. Overflow uses the same free list.
  struct Block {
    std::array<Cell, 4> cells{};
    Id                  next{};
  };

  std::map<std::u32string, KeyId, std::less<>> names_;
  std::vector<Block>                           pool_{1};
  Id                                           free_{};

  auto allocate() -> Id {
    if (free_) {
      auto id = free_;
      free_   = std::exchange(pool_[id].next, 0U);
      return id;
    }
    if (pool_.size() >= std::numeric_limits<Id>::max()) std::terminate();
    pool_.emplace_back();
    return static_cast<Id>(pool_.size() - 1);
  }

 public:
  Identity epoch = std::make_unique<Epoch>();

  auto intern(std::u32string_view key) -> KeyId {
    auto it = names_.lower_bound(key);
    if (it != names_.end() && it->first == key) return it->second;
    if (names_.size() >= std::numeric_limits<KeyId>::max()) std::terminate();
    auto id = static_cast<KeyId>(names_.size() + 1);
    names_.emplace_hint(it, std::u32string(key), id);
    return id;
  }

  auto locate(Id& head, KeyId key, bool create) -> Value* {
    Cell* hole{};
    Id    last{};
    for (Id p = head; p; p = pool_[p].next) {
      last = p;
      for (auto& cell: pool_[p].cells) {
        if (cell.key == key) return &cell.value;
        if (!cell.key && !hole) hole = &cell;
      }
    }
    if (!create) return nullptr;
    if (!hole) {
      auto id = allocate();
      if (last) pool_[last].next = id;
      else head = id;
      hole = &pool_[id].cells.front();
    }
    hole->key = key;
    return &hole->value;
  }

  struct Property {
    Id&   handle;
    KeyId key;
  };

  auto erase(Property property) -> void {
    auto [head, key] = property;
    Id previous{};
    for (auto p = head; p; p = pool_[p].next) {
      auto& block = pool_[p];
      for (auto& cell: block.cells) {
        if (cell.key != key) continue;
        cell = Cell{};
        if (std::ranges::none_of(block.cells, [](Cell const& c) { return c.key != 0; })) {
          if (previous) pool_[previous].next = block.next;
          else head = block.next;
          block.next = std::exchange(free_, p);
        }
        return;
      }
      previous = p;
    }
  }

  [[nodiscard]] auto count(Id head) const noexcept -> std::int64_t {
    std::int64_t size{};
    for (auto i = head; i; i = pool_[i].next)
      for (auto const& cell: pool_[i].cells) size += static_cast<int>(cell.key != 0);
    return size;
  }

  struct Copy {
    Id&       destination;
    Id const& source;
  };

  auto replace(Copy request) -> void {
    auto& [destination, source] = request;
    // ph3sx clears the destination before observing the source, including self-copy.
    release(destination);
    Id last{};
    for (Id i = source; i; i = pool_[i].next) {
      auto const block   = allocate();
      pool_[block].cells = pool_[i].cells;
      if (last) pool_[last].next = block;
      else destination = block;
      last = block;
    }
  }

  auto block_count() const noexcept -> std::size_t { return pool_.size() - 1; }

  auto release(Id& head) -> void {
    while (head) {
      auto  id    = head;
      auto& block = pool_[id];
      head        = block.next;
      block       = Block{};
      block.next  = std::exchange(free_, id);
    }
  }
};

// The four corners hold the effective source UV, destination and tint, including
// any per-vertex edits. Non-quad topology has a separate cold overflow column.
template<class Vec, class Vertex, class Texture, class Shader>
class SpriteColumns {
  CompactingSoA rows_;

  auto columns(auto&& f) -> void {
    f(position,
      angle,
      scale,
      priority,
      blend,
      visible,
      active,
      camera,
      owner,
      texture,
      shader,
      quad,
      extra,
      vertex_count,
      primitive,
      flags);
  }

 public:
  struct Flags {
    bool                 z_write{}, z_test{}, fog{};
    std::array<float, 2> pivot_offset{};
    int                  cull{};
  };

  std::vector<Vec>                   position, angle, scale;
  std::vector<double>                priority;
  std::vector<int>                   blend, vertex_count, primitive;
  std::vector<unsigned char>         visible, active, camera;
  std::vector<std::int64_t>          owner;
  std::vector<Texture>               texture;
  std::vector<Shader>                shader;
  std::vector<std::array<Vertex, 4>> quad;
  std::vector<std::vector<Vertex>>   extra;
  std::vector<Flags>                 flags;

  struct Initial {
    Id           id;
    std::int64_t script;
    int          mode;
    int          topology;
    Vertex       white;
  };

  auto append(Initial const& initial) -> Id {
    auto const& [id, script, mode, topology, white] = initial;
    auto row                                        = rows_.append(id);
    columns([](auto&... column) { (column.emplace_back(), ...); });
    position[row] = angle[row] = Vec{0, 0, 0};
    scale[row]                 = Vec{1, 1, 1};
    priority[row]              = .5;
    blend[row]                 = mode;
    active[row] = visible[row] = camera[row] = 1;
    owner[row]                               = script;
    primitive[row]                           = topology;
    vertex_count[row]                        = 4;
    quad[row].fill(white);
    return row;
  }

  auto vertices(Id row) -> std::span<Vertex> {
    if (vertex_count[row] > 4) return extra[row];
    return {quad[row].data(), static_cast<std::size_t>(vertex_count[row])};
  }

  auto erase(Id row) -> void {
    rows_.erase(row);
    texture[row] = Texture{};
    shader[row]  = Shader{};
    extra[row].clear();
  }

  auto compact(SlotTable& table) -> void {
    auto moved = rows_.compact([&](Id src, Id dst) {
      columns([&](auto&... column) { ((column[dst] = std::move(column[src])), ...); });
    }, [&](Id id, Id dst) { table.relocate(id, dst); });
    if (moved) columns([&](auto&... column) { (column.resize(rows_.count()), ...); });
  }
};

// The dense list stores only owners with pending work. The first deadline is
// inline. Additional deadlines are linked by index so vector growth is safe.
template<class Pattern>
class MovePatternStore {
  struct Entry {
    int     frame{};
    Pattern pattern{};
    Id      next{};
  };

  struct Owner {
    Id    id;
    Entry first;
  };

  std::vector<Id>    index_;
  std::vector<Owner> active_;
  std::vector<Entry> overflow_{1};
  Id                 free_{};

  auto pop(Id slot) -> Entry {
    auto entry           = std::exchange(overflow_[slot], Entry{});
    overflow_[slot].next = std::exchange(free_, slot);
    return entry;
  }

  auto remove(Id id) -> void {
    auto i = index_[id] - 1;
    if (i + 1 != active_.size()) {
      active_[i]            = std::move(active_.back());
      index_[active_[i].id] = i + 1;
    }
    index_[id] = 0;
    active_.pop_back();
  }

 public:
  auto size() const noexcept -> std::size_t { return active_.size(); }

  auto blocks() const noexcept -> std::size_t { return overflow_.size() - 1; }

  auto pending(Id id) const noexcept -> bool { return id < index_.size() && index_[id]; }

  struct Clock {
    int  frame;
    bool extended{};
  };

  auto due(Id id, Clock now) const noexcept -> bool {
    auto const [frame, extended] = now;
    if (!pending(id)) return false;
    auto const deadline = active_[index_[id] - 1].first.frame;
    return extended ? static_cast<unsigned>(deadline) <= static_cast<unsigned>(frame) : deadline == frame;
  }

  auto schedule(Id id, int frame, Pattern pattern, bool fifo = false) -> void {
    if (!pending(id)) {
      if (id >= index_.size()) index_.resize(std::size_t{id} + 1);
      active_.push_back({
        id, {frame, std::move(pattern), 0}
      });
      index_[id] = static_cast<Id>(active_.size());
      return;
    }
    auto* slot   = &active_[index_[id] - 1].first;
    auto  before = [fifo](int a, int b) { return fifo ? static_cast<unsigned>(a) < static_cast<unsigned>(b) : a < b; };
    while ((before(slot->frame, frame) || (fifo && slot->frame == frame)) && slot->next) slot = &overflow_[slot->next];
    if (!fifo && slot->frame == frame) {
      slot->pattern = std::move(pattern);
      return;
    }
    Id    node = free_ ? free_ : static_cast<Id>(overflow_.size());
    Entry entry{frame, std::move(pattern), 0};
    if (before(frame, slot->frame)) std::swap(*slot, entry);
    slot->next = node;
    if (free_) {
      free_           = overflow_[node].next;
      overflow_[node] = std::move(entry);
    } else overflow_.push_back(std::move(entry));
  }

  // Duplicate the ordered linked list in linear time. Indices remain valid
  // if the active array or overflow pool grows while copying.
  auto copy_pending(Id source, Id destination, auto retarget) -> void {
    if (source == destination) return;
    erase(destination);
    if (!pending(source)) return;
    auto entry = active_[index_[source] - 1].first;
    retarget(entry.pattern);
    schedule(destination, entry.frame, std::move(entry.pattern));
    auto& first = active_[index_[destination] - 1].first;
    Id    tail{};
    while (entry.next) {
      entry = overflow_[entry.next];
      retarget(entry.pattern);
      auto const slot = free_ ? free_ : static_cast<Id>(overflow_.size());
      if (free_) free_ = overflow_[slot].next;
      else overflow_.emplace_back();
      (tail ? overflow_[tail] : first).next = slot;
      overflow_[slot]                       = {.frame = entry.frame, .pattern = std::move(entry.pattern)};
      tail                                  = slot;
    }
  }

  // Visit only the prefix that step() would consume. Never unlink a plan or retarget its owner.
  [[nodiscard]] auto inspect_due(Id id, Clock now, auto&& inspect) const -> bool {
    if (!pending(id)) return true;
    auto const* entry = &active_[index_[id] - 1].first;
    while (now.extended ? static_cast<unsigned>(entry->frame) <= static_cast<unsigned>(now.frame)
                        : entry->frame == now.frame) {
      if (!inspect(entry->pattern)) return false;
      if (!entry->next) break;
      entry = &overflow_[entry->next];
    }
    return true;
  }

  auto take(Id id, int frame, bool extended = false) -> std::optional<Pattern> {
    if (!due(id, {.frame = frame, .extended = extended})) return {};
    auto& first  = active_[index_[id] - 1].first;
    auto  result = std::move(first.pattern);
    if (first.next) first = pop(first.next);
    else remove(id);
    return result;
  }

  auto erase(Id id) -> void {
    if (!pending(id)) return;
    auto next = active_[index_[id] - 1].first.next;
    while (next) next = pop(next).next;
    remove(id);
  }
};

template<class Vec, class Shader>
struct DrawColumns {
  struct State {
    bool visible{true}, active{}, user{}, attract{}, permit{true}, show_score{true};
    bool z_write{}, z_test{}, fog{};
    int  cull{};
  };

  std::vector<int>          age, image, fade, blend;
  std::vector<std::int64_t> owner;
  std::vector<State>        flags;
  std::vector<Id>           color;
  std::vector<double>       priority;
  std::vector<Vec>          angle, scale;
  std::vector<float>        z;
  std::vector<Shader>       shader;
};

enum class Beam : std::uint8_t { normal, loose, straight, curve };

// Newest point first. Woo removes at most one old node per movement tick,
// including the tick after a script shortens a live curve.
class CurveHistory {
 public:
  struct Point {
    double x, y;
  };

 private:
  std::vector<Point> points_;
  std::size_t        head_{}, count_{};

 public:
  auto size() const noexcept -> std::size_t { return count_; }

  auto operator[](std::size_t i) noexcept -> Point& { return points_[(head_ + i) % points_.size()]; }

  auto operator[](std::size_t i) const noexcept -> Point const& { return points_[(head_ + i) % points_.size()]; }

  auto trim(int length) noexcept -> void {
    count_ = std::ranges::min(count_, static_cast<std::size_t>(std::ranges::max(0, length)));
  }

  auto push(Point point, int length, bool truncate_all = true) -> void {
    if (truncate_all) trim(length);
    auto next = count_ + static_cast<std::size_t>(count_ < static_cast<std::size_t>(std::ranges::max(length, 0)));
    if (!next) return;
    if (next > points_.size()) {
      std::vector<Point> larger(std::ranges::max(next, points_.size() * 2));
      for (std::size_t i = 0; i < count_; ++i) larger[i] = (*this)[i];
      points_.swap(larger);
      head_ = 0;
    }
    head_          = head_ ? head_ - 1 : points_.size() - 1;
    points_[head_] = point;
    count_         = next;
  }
};

// Snapshot all inputs before invoking script callbacks. An event may delete
// the source, append new beams and compact a sparse pool.
struct BeamConversion {
  int    x, y;
  double length, spacing, dx, dy;
  bool   ready;

  auto run(auto&& notify, auto&& reward) const -> void {
    for (double t = 0; t < length;) {
      auto px = x + t * dx, py = y + t * dy;
      notify(px, py);
      if (ready) reward(px, py);
      if (!(t + spacing > t)) break;
      t += spacing;
    }
  }
};

// Only lasers occupy these columns. Physical compaction of either table
// is independent; the shared shot row carries the current laser row.
class LaserColumns {
  CompactingSoA rows_;

  auto columns(auto&& visit) -> void {
    visit(
      kind,
      length,
      width,
      hit_width,
      trim_start,
      trim_end,
      tail_x,
      tail_y,
      direction,
      growth,
      source,
      tip,
      item_spacing,
      distance,
      axis_x,
      axis_y
    );
  }

 public:
  static constexpr Id       absent = ~Id{};
  std::vector<Beam>         kind;
  std::vector<int>          length, width, hit_width, trim_start, trim_end;
  std::vector<double>       tail_x, tail_y, direction, growth, tip, item_spacing, distance;
  std::vector<float>        axis_x, axis_y;
  std::vector<std::uint8_t> source;

  auto append(Id id, Beam form) -> Id {
    auto i = rows_.append(id);
    columns([](auto&... col) { (col.emplace_back(), ...); });
    axis_x[i]    = 1.f;
    kind[i]      = form;
    // Woo constructor defaults. A negative dimension inherits the first size.
    hit_width[i] = trim_start[i] = trim_end[i] = -1;
    direction[i]                               = 270.;
    growth[i]                                  = .05;
    source[i]                                  = 1;
    tip[i]                                     = 1.;
    item_spacing[i]                            = 24.;
    return i;
  }

  auto copy_row(Id origin, Id destination) -> void {
    columns([&](auto&... col) { ((col[destination] = col[origin]), ...); });
  }

  auto set_length(Id i, int pixels) -> void {
    length[i] = pixels;
    if (trim_start[i] < 0) trim_start[i] = static_cast<int>(pixels * .1);
    if (trim_end[i] < 0) trim_end[i] = static_cast<int>(pixels * .1);
  }

  auto set_width(Id i, int pixels) -> void {
    width[i] = pixels;
    if (hit_width[i] < 0) hit_width[i] = pixels / 4;
  }

  auto erase(Id i) -> void { rows_.erase(i); }

  auto compact(SlotTable const& table, std::vector<Id>& index) -> void {
    if (rows_.compact([&](Id src, Id dst) {
      columns([&](auto&... col) { ((col[dst] = col[src]), ...); });
    }, [&](Id id, Id dst) { index[table.row(id)] = dst; })) {
      columns([&](auto&... col) { (col.resize(rows_.count()), ...); });
    }
  }
};

// Appending a page leaves existing motion objects and their back-pointers
// in place. Only explicit row compaction moves live objects.
template<class T>
class PagedRows {
  static constexpr auto       width = std::bit_floor(std::ranges::max(std::size_t{1}, 16384 / sizeof(T)));
  std::vector<std::vector<T>> pages_;
  std::size_t                 size_{};

 public:
  auto size() const noexcept -> std::size_t { return size_; }

  auto operator[](std::size_t i) -> T& { return pages_[i / width][i % width]; }

  auto emplace_back(auto&&... args) -> T& {
    auto const page = size_ / width;
    if (page == pages_.size()) {
      std::vector<T> next;
      next.reserve(width);
      pages_.push_back(std::move(next));
    }
    auto& item = pages_[page].emplace_back(std::forward<decltype(args)>(args)...);
    ++size_;
    return item;
  }

  auto pop_back() -> void {
    --size_;
    pages_[size_ / width].pop_back();
  }

  auto clear() -> void {
    pages_.clear();
    size_ = 0;
  }
};

template<class Vec, class Shader, bool projectile>
class BodyColumns: public DrawColumns<Vec, Shader> {
  CompactingSoA rows_;

  auto columns(auto&& apply) -> void {
    apply(
      this->age,
      this->image,
      this->fade,
      this->blend,
      this->owner,
      this->flags,
      this->color,
      this->priority,
      this->angle,
      this->scale,
      this->z,
      this->shader
    );
    if constexpr (projectile)
      apply(laser_row, delay, graze, interval, expiry, side, source_blend, damage, life, spin, rules);
    else apply(type, score);
  }

 public:
  struct Rule {
    bool clip{true}, erase{}, spell{}, custom{}, collision{true}, convert{true}, hit{}, registered{}, resist{},
      deleting{};
  };

  std::vector<int>          type;
  std::vector<std::int64_t> score;
  std::vector<int>          delay, graze, interval, expiry, side, source_blend;
  std::vector<double>       damage, life, spin;
  std::vector<Rule>         rules;
  std::vector<Id>           laser_row;

  struct Empty {};

  [[no_unique_address]] std::conditional_t<projectile, LaserColumns, Empty> lasers;

  auto form(Id i) const noexcept -> Beam
  requires projectile {
    auto const slot = laser_row[i];
    return slot == LaserColumns::absent ? Beam::normal : lasers.kind[slot];
  }

  struct Initial {
    Id           id;
    std::int64_t script;
    int          kind, mode;
    double       layer;
    bool         user;
  };

  // The destination already owns its row and (for lasers) a distinct laser row.
  // Activation and manager registration are external to the cloned payload.
  auto copy_row(Id source, Id destination) -> void {
    auto const active = this->flags[destination].active;
    if constexpr (projectile) {
      auto const row = laser_row[destination];
      columns([&](auto&... col) { ((col[destination] = col[source]), ...); });
      laser_row[destination] = row;
      if (row != LaserColumns::absent) lasers.copy_row(laser_row[source], row);
      rules[destination].registered = false;
      rules[destination].deleting   = false;
    } else columns([&](auto&... col) { ((col[destination] = col[source]), ...); });
    this->flags[destination].active = active;
  }

  auto append(Initial init, Beam beam = Beam::normal) -> Id {
    auto i = rows_.append(init.id);
    columns([](auto&... col) { (col.emplace_back(), ...); });
    this->owner[i]      = init.script;
    this->flags[i].user = init.user;
    this->priority[i]   = init.layer;
    this->color[i]      = ~Id{};
    this->blend[i]      = init.mode;
    this->angle[i]      = Vec{0, 0, 0};
    this->scale[i]      = Vec{1, 1, 1};
    if constexpr (projectile) {
      laser_row[i]    = beam == Beam::normal ? LaserColumns::absent : lasers.append(init.id, beam);
      side[i]         = init.kind;
      source_blend[i] = init.mode;
      this->fade[i]   = -1;
      damage[i]       = 1.;
      life[i]         = beam == Beam::normal ? 5. : 256. * 256. * 256.;  // Woo spell resistance sentinels
      expiry[i]       = std::numeric_limits<int>::max();
      interval[i]     = beam == Beam::normal ? expiry[i] : 20;  // Woo laser graze cooldown
    } else {
      type[i]        = init.kind;
      this->image[i] = -1;
    }
    return i;
  }

  auto terminal(Id i) const -> bool
  requires projectile {
    return life[i] <= 0 || this->fade[i] == 1 || (delay[i] <= 1 && expiry[i] <= 0);
  }

  auto advance(Id i) -> void
  requires projectile {
    if (graze[i] > 0 && graze[i] != std::numeric_limits<int>::max()) --graze[i];
    if (delay[i] > 0) --delay[i];
    else delay[i] = 0;
    ++this->age[i];
    this->angle[i].z = static_cast<float>(this->angle[i].z + spin[i]);
    if (this->fade[i] >= 0) --this->fade[i];
  }

  auto erase(Id i) -> void {
    if constexpr (projectile)
      if (laser_row[i] != LaserColumns::absent) lasers.erase(laser_row[i]);
    rows_.erase(i);
    this->shader[i] = Shader{};
  }

  auto compact(SlotTable& table, auto& motion) -> void {
    if (rows_.compact([&](Id src, Id dst) {
      columns([&](auto&... col) { ((col[dst] = std::move(col[src])), ...); });
      motion[dst] = std::move(motion[src]);
    }, [&](Id id, Id dst) { table.relocate(id, dst); })) {
      columns([&](auto&... col) { (col.resize(rows_.count()), ...); });
      while (motion.size() > rows_.count()) motion.pop_back();
    }
    if constexpr (projectile) lasers.compact(table, laser_row);
  }
};
template<class Vec, class Shader>
using ItemColumns = BodyColumns<Vec, Shader, false>;
template<class Vec, class Shader>
using ShotColumns = BodyColumns<Vec, Shader, true>;

struct Key {
  std::string name;
  std::size_t slot;
  Identity    identity;
};

template<class Value>
class Site {
  Value      held_{};
  Identity   generation_;
  Key const* resolved_{};
  KeyId      property_{};

 public:
  auto property(Value const& input, Identity const& generation, auto&& slow) -> KeyId {
    if (property_ && generation_ == generation && held_.shares(input)) return property_;
    property_   = slow();
    held_       = input;
    generation_ = generation;
    resolved_   = nullptr;
    return property_;
  }

  auto resolve(Value const& input, Identity const& generation, auto&& slow) -> Key const& {
    if (resolved_ && generation_ == generation) {
      if (held_.shares(input)) return *resolved_;
      // A rebuilt string can have the same key but a different backing cell.
      if constexpr (requires { input.points(); }) {
        auto text = input.points();
        if (!text.empty() && text == held_.points()) return *resolved_;
      }
    }
    auto const& key = slow();
    held_           = input;
    generation_     = generation;
    property_       = 0;
    resolved_       = &key;
    return key;
  }
};

template<class Value>
struct FieldSlotCache {
  Value                       area_held{}, key_held{};
  std::uint64_t               epoch{};
  Value*                      slot{};
  void const*                 owner_gate{};
  // Retain the gate's identity across manager destruction and address reuse.
  std::shared_ptr<void const> gate_pin;

  auto matches(Value const* area, Value const& key, std::uint64_t version, void const* gate) const -> bool {
    return slot && epoch == version && owner_gate == gate && (!area || area_held.shares(*area)) && key_held.shares(key);
  }
};

// Instruction offsets index pages private to one machine, never shared bytecode.
template<class Value>
class CallSites {
  struct Entry {
    std::array<Site<Value>, 2> keys;
    FieldSlotCache<Value>      field;
  };

  static constexpr auto entries = std::ranges::max(std::size_t{1}, 4096 / sizeof(Entry));
  using Page                    = std::array<Entry, entries>;
  std::vector<std::unique_ptr<Page>> pages_;

  auto entry(std::size_t pc) -> Entry& {
    auto page = pc / entries;
    if (pages_.size() <= page) pages_.resize(page + 1);
    if (!pages_[page]) pages_[page] = std::make_unique<Page>();
    return (*pages_[page])[pc % entries];
  }

 public:
  auto at(std::size_t pc) -> std::array<Site<Value>, 2>& { return entry(pc).keys; }

  auto field_at(std::size_t pc) -> FieldSlotCache<Value>& { return entry(pc).field; }
};

class Names {
  Identity                                         identity_ = std::make_unique<Epoch>();
  std::map<std::u32string, Key, std::less<>>       names_;
  std::vector<decltype(names_)::value_type const*> index_;

 public:
  auto identity() const noexcept -> Identity const& { return identity_; }

  auto intern(std::u32string_view text, std::size_t hint, auto&& encode) -> Key const& {
    if (hint < index_.size() && index_[hint]->first == text) return index_[hint]->second;
    if (auto it = names_.find(text); it != names_.end()) return it->second;
    auto it = names_.emplace(std::u32string(text), Key{encode(), index_.size(), identity_}).first;
    index_.push_back(&*it);
    return it->second;
  }

  auto clear() -> void {
    identity_ = std::make_unique<Epoch>();
    index_.clear();
    names_.clear();
  }
};

// The ordered index is also the serialization order. Its nodes stay put
// across insertions. Reject stale hints from a different replay or manager.
template<class T>
class Slots {
 public:
  using Map = std::map<std::string, T>;

 private:
  Identity              owner_;
  Map                   rows_;
  std::vector<T*>       slots_;
  static constexpr auto unknown  = std::numeric_limits<std::size_t>::max();
  std::size_t           missing_ = unknown;

 public:
  Slots()                                = default;
  Slots(Slots const&)                    = delete;
  auto operator=(Slots const&) -> Slots& = delete;

  auto find(std::string const& name) -> T* {
    auto it = rows_.find(name);
    return it == rows_.end() ? nullptr : &it->second;
  }

  auto locate(Key const& key, bool create) -> T* {
    if (owner_ != key.identity) {
      slots_.clear();
      missing_ = unknown;
      owner_   = key.identity;
    }
    if (key.slot < slots_.size() && slots_[key.slot] && owner_) return slots_[key.slot];
    if (!create && owner_ && missing_ == key.slot) return nullptr;
    auto it = rows_.find(key.name);
    if (it == rows_.end()) {
      if (!create) {
        missing_ = key.slot;
        return nullptr;
      }
      it       = rows_.try_emplace(key.name).first;
      missing_ = unknown;
    }
    if (slots_.size() <= key.slot) slots_.resize(key.slot + 1);
    slots_[key.slot] = &it->second;
    return &it->second;
  }

  auto keys() const -> std::vector<std::string> {
    std::vector<std::string> out;
    out.reserve(rows_.size());
    for (auto const& row: rows_) out.push_back(row.first);
    return out;
  }

  auto rows() const noexcept -> Map const& { return rows_; }

  auto operator[](std::string const& name) -> T& {
    missing_ = unknown;
    return rows_[name];
  }

  auto replace(Map next) -> void {
    slots_.clear();
    missing_ = unknown;
    rows_.swap(next);
  }

  auto erase(std::string const& name) -> void {
    auto it = rows_.find(name);
    if (it == rows_.end()) return;
    // Several Unicode keys may encode to the same legacy name.
    for (auto& slot: slots_)
      if (slot == &it->second) slot = nullptr;
    rows_.erase(it);
  }

  auto clear() -> void {
    slots_.clear();
    missing_ = unknown;
    rows_.clear();
  }
};

template<class T>
struct Events {
  int                type{};
  std::span<T const> args{};

  Events()                                 = default;
  Events(Events const&)                    = delete;
  auto operator=(Events const&) -> Events& = delete;

  auto send(int code, std::span<T const> values, T& result, auto&& run, bool borrow = false) -> T {
    struct Scope {
      Events&            dest;
      int                saved;
      std::span<T const> view;
      T&                 output;
      T                  previous;
      bool               restore;

      ~Scope() {
        dest.type = saved;
        if (restore) dest.args = view;
        output = std::move(previous);
      }
    } scope{
      .dest = *this, .saved = type, .view = args, .output = result, .previous = std::move(result), .restore = borrow
    };

    type = code;
    if (borrow) args = values;
    else retain(values);
    result = T{};
    run();
    return std::move(result);
  }

 private:
  std::array<T, 4> local_{};
  std::vector<T>   overflow_{};

  auto retain(std::span<T const> values) -> void {
    // Woo keeps the most recent arguments. Copy forwards before shrinking:
    // the source may be a suffix of either storage buffer.
    auto const size = values.size();
    if (size <= local_.size()) {
      for (std::size_t i{}; i < size; ++i) local_[i] = values[i];
      for (auto i = size; i < std::ranges::min(args.size(), local_.size()); ++i) local_[i] = T{};
      overflow_.clear();
      args = std::span{local_}.first(size);
    } else {
      if (overflow_.empty()) std::ranges::fill(local_, T{});
      if (size > overflow_.size()) overflow_.resize(size);
      for (std::size_t i{}; i < size; ++i) overflow_[i] = values[i];
      overflow_.resize(size);
      args = overflow_;
    }
  }
};
}  // namespace engine::world
