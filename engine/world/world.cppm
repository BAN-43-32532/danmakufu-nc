export module dnh.engine.world;
import std;

export namespace engine::world {
// Script ids are scoped to one manager. The generation is internal.
using Id = std::uint32_t;

// The clock advances only on ticks eligible to spawn children. Insertion
// after equal deadlines preserves the order of sibling registrations.
class ShotReservations {
 public:
  struct Child {
    unsigned frame;
    Id       id;
    double   radius, angle;
  };

  std::vector<Child> entries;

  void add(Child child) {
    child.frame += clock_;
    auto at      = std::ranges::upper_bound(entries, child.frame, {}, &Child::frame);
    entries.insert(at, child);
  }

  void step(auto&& emit) {
    auto due = std::ranges::equal_range(entries, clock_++, {}, &Child::frame);
    for (auto const& child: due) emit(child);
    entries.erase(due.begin(), due.end());
  }

 private:
  unsigned clock_{};
};

struct Handle {
  Id generation{};
};

static_assert(sizeof(Handle) == 4);

class Ring {
  std::vector<Id> slots_;
  std::size_t     head_{}, count_{};

 public:
  void reset(std::size_t capacity) {
    slots_.resize(capacity);
    head_ = count_ = 0;
  }

  auto size() const noexcept -> std::size_t { return count_; }

  void push(Id id) noexcept {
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
};

static_assert(sizeof(Slot) == 8);

class SlotTable {
  struct Activation {
    Id id;
    Id generation : 24;
    Id ticks      : 1;
  };

  std::vector<Slot>          slots_;
  std::vector<Activation>    active_;
  std::vector<Id>            work_, pins_;
  std::vector<unsigned char> queued_, suspended_;
  Ring                       free_;
  bool                       dirty_{};
  Id                         serial_{};

  auto bind(Id id, Kind kind, Id row) -> Id {
    // Zero denotes the unissued generation. Never compare just an id across a callback.
    constexpr auto mask = Slot::mask;
    serial_             = serial_ % mask + 1;
    slots_[id]          = Slot{serial_ | (static_cast<Id>(kind) << 24U), row};
    pins_[id]           = 0;
    queued_[id] = suspended_[id] = 0;
    return id;
  }

 public:
  auto capacity() const noexcept -> std::size_t { return slots_.size(); }

  auto unused() const noexcept -> std::size_t { return free_.size(); }

  auto size() const noexcept -> std::size_t { return active_.size(); }

  auto count(bool observe) const noexcept -> std::size_t { return observe ? size() : work_.size(); }

  auto work(std::size_t i, bool observe) const noexcept -> Id { return observe ? static_cast<Id>(i) : work_[i]; }

  auto current(Id id) const noexcept -> Handle { return {slots_[id].generation()}; }

  auto kind(Id id) const noexcept -> Kind { return id < capacity() ? slots_[id].kind() : Kind::vacant; }

  auto row(Id id) const noexcept -> Id { return slots_[id].row; }

  void relocate(Id id, Id row) noexcept { slots_[id].row = row; }

  auto valid(Id id, Handle h) const noexcept -> bool {
    return kind(id) != Kind::vacant && slots_[id].generation() == h.generation;
  }

  auto ordered(std::size_t i) const noexcept -> Id {
    auto a = active_[i];
    return valid(a.id, {a.generation}) ? a.id : ~Id{};
  }

  void recycle(Id id) noexcept {
    if (kind(id) == Kind::vacant && !queued_[id]) {
      queued_[id] = 1;
      free_.push(id);
    }
  }

  void grow(std::size_t n) {
    if (n <= capacity()) return;
    slots_.resize(n);
    pins_.resize(n);
    suspended_.resize(n);
    // Woo rebuilds free ids in ascending order on growth, even for retained tombstones.
    free_.reset(n);
    queued_.assign(n, 0);
    for (Id id = 0; id < n; ++id) recycle(id);
  }

  void clear() {
    auto n = capacity();
    slots_.clear();
    active_.clear();
    work_.clear();
    pins_.clear();
    suspended_.clear();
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

  void activate(Id id, bool ticks) {
    suspended_[id] = 0;
    if (ticks) work_.push_back(static_cast<Id>(size()));
    active_.push_back({id, slots_[id].generation() & Slot::mask, ticks});
    ++pins_[id];
  }

  // Item collection keeps its registration until the next item pass.
  auto retain(Id id) -> Handle {
    ++pins_[id];
    return current(id);
  }

  void drop(Id id, Handle ticket) {
    if (id >= capacity() || current(id).generation != ticket.generation || !pins_[id]) return;
    --pins_[id];
    if (!pins_[id]) recycle(id);
  }

  void suspend(Id id) {
    suspended_[id] = 1;
    dirty_         = true;
  }

  auto erase(Id id) -> bool {
    slots_[id].tag &= Slot::mask;
    dirty_          = true;
    return pins_[id] == 0;
  }

  void compact(auto&& release) {
    if (!dirty_) return;
    dirty_          = false;
    std::size_t dst = 0;
    work_.clear();
    for (auto a: active_) {
      if (slots_[a.id].generation() != a.generation) continue;
      if (kind(a.id) == Kind::vacant || suspended_[a.id]) {
        if (!--pins_[a.id] && kind(a.id) == Kind::vacant) release(a.id);
        continue;
      }
      if (a.ticks) work_.push_back(static_cast<Id>(dst));
      active_[dst++] = a;
    }
    active_.resize(dst);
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

  void erase(Id row) noexcept {
    if (!alive(row)) return;
    live_[row / width] &= ~(std::uint64_t{1} << (row % width));
    ++deleted_;
  }

  void each(auto&& visit) const {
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
    if (deleted_ <= std::min<std::size_t>(2000, count() / 10)) return false;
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
  Identity epoch = Identity{new Epoch};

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
    Id    handle;
    KeyId key;
  };

  void erase(Property property) {
    auto [head, key] = property;
    Id previous{};
    for (auto p = head; p; p = pool_[p].next) {
      auto& block = pool_[p];
      for (auto& cell: block.cells) {
        if (cell.key != key) continue;
        cell = Cell{};
        if (previous && std::ranges::none_of(block.cells, [](Cell const& c) { return c.key != 0; })) {
          pool_[previous].next = block.next;
          block.next           = std::exchange(free_, p);
        }
        return;
      }
      previous = p;
    }
  }

  auto block_count() const noexcept -> std::size_t { return pool_.size() - 1; }

  void release(Id& head) {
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

  void columns(auto&& f) {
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
    bool z_write{}, z_test{}, fog{};
    int  cull{};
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

  void erase(Id row) {
    rows_.erase(row);
    texture[row] = Texture{};
    shader[row]  = Shader{};
    extra[row].clear();
  }

  void compact(SlotTable& table) {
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

  void remove(Id id) {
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

  auto due(Id id, int frame) const noexcept -> bool {
    return pending(id) && active_[index_[id] - 1].first.frame == frame;
  }

  void schedule(Id id, int frame, Pattern pattern) {
    if (!pending(id)) {
      if (id >= index_.size()) index_.resize(std::size_t{id} + 1);
      active_.push_back({
        id, {frame, std::move(pattern), 0}
      });
      index_[id] = static_cast<Id>(active_.size());
      return;
    }
    auto* slot = &active_[index_[id] - 1].first;
    while (slot->frame < frame && slot->next) slot = &overflow_[slot->next];
    if (slot->frame == frame) {
      slot->pattern = std::move(pattern);
      return;
    }
    Id    node = free_ ? free_ : static_cast<Id>(overflow_.size());
    Entry entry{frame, std::move(pattern), 0};
    if (frame < slot->frame) std::swap(*slot, entry);
    slot->next = node;
    if (free_) {
      free_           = overflow_[node].next;
      overflow_[node] = std::move(entry);
    } else overflow_.push_back(std::move(entry));
  }

  auto take(Id id, int frame) -> std::optional<Pattern> {
    if (!due(id, frame)) return {};
    auto& first  = active_[index_[id] - 1].first;
    auto  result = std::move(first.pattern);
    if (first.next) first = pop(first.next);
    else remove(id);
    return result;
  }

  void erase(Id id) {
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

  auto operator[](std::size_t i) const noexcept -> Point const& { return points_[(head_ + i) % points_.size()]; }

  void push(Point point, int length) {
    auto next = count_ + static_cast<std::size_t>(count_ < static_cast<std::size_t>(std::max(length, 0)));
    if (!next) return;
    if (next > points_.size()) {
      std::vector<Point> larger(std::max(next, points_.size() * 2));
      for (std::size_t i = 0; i < count_; ++i) larger[i] = (*this)[i];
      points_.swap(larger);
      head_ = 0;
    }
    head_          = head_ ? head_ - 1 : points_.size() - 1;
    points_[head_] = point;
    count_         = next;
  }
};

// Only lasers occupy these columns. Physical compaction of either table
// is independent; the shared shot row carries the current laser row.
class LaserColumns {
  CompactingSoA rows_;

  void columns(auto&& visit) {
    visit(
      kind, length, width, hit_width, trim_start, trim_end, tail_x, tail_y, direction, growth, source, tip, item_spacing
    );
  }

 public:
  static constexpr Id       absent = ~Id{};
  std::vector<Beam>         kind;
  std::vector<int>          length, width, hit_width, trim_start, trim_end;
  std::vector<double>       tail_x, tail_y, direction, growth, tip, item_spacing;
  std::vector<std::uint8_t> source;

  auto append(Id id, Beam form) -> Id {
    auto i = rows_.append(id);
    columns([](auto&... col) { (col.emplace_back(), ...); });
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

  void set_length(Id i, int pixels) {
    length[i] = pixels;
    if (trim_start[i] < 0) trim_start[i] = static_cast<int>(pixels * .1);
    if (trim_end[i] < 0) trim_end[i] = static_cast<int>(pixels * .1);
  }

  void set_width(Id i, int pixels) {
    width[i] = pixels;
    if (hit_width[i] < 0) hit_width[i] = pixels / 4;
  }

  void erase(Id i) { rows_.erase(i); }

  void compact(SlotTable const& table, std::vector<Id>& index) {
    if (rows_.compact([&](Id src, Id dst) {
      columns([&](auto&... col) { ((col[dst] = col[src]), ...); });
    }, [&](Id id, Id dst) { index[table.row(id)] = dst; })) {
      columns([&](auto&... col) { (col.resize(rows_.count()), ...); });
    }
  }
};

template<class Vec, class Shader, bool projectile>
class BodyColumns: public DrawColumns<Vec, Shader> {
  CompactingSoA rows_;

  void columns(auto&& apply) {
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
    bool clip{true}, erase{}, spell{}, custom{}, collision{true}, convert{true}, hit{};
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

  void advance(Id i)
  requires projectile {
    if (graze[i] > 0 && graze[i] != std::numeric_limits<int>::max()) --graze[i];
    if (delay[i] > 0) --delay[i];
    else delay[i] = 0;
    ++this->age[i];
    this->angle[i].z = static_cast<float>(this->angle[i].z + spin[i]);
    if (this->fade[i] >= 0) --this->fade[i];
  }

  void erase(Id i) {
    if constexpr (projectile)
      if (laser_row[i] != LaserColumns::absent) lasers.erase(laser_row[i]);
    rows_.erase(i);
    this->shader[i] = Shader{};
  }

  void compact(SlotTable& table, auto& motion) {
    if (rows_.compact([&](Id src, Id dst) {
      columns([&](auto&... col) { ((col[dst] = std::move(col[src])), ...); });
      motion[dst] = std::move(motion[src]);
    }, [&](Id id, Id dst) { table.relocate(id, dst); })) {
      columns([&](auto&... col) { (col.resize(rows_.count()), ...); });
      motion.erase(motion.begin() + static_cast<std::ptrdiff_t>(rows_.count()), motion.end());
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
    if (resolved_ && generation_ == generation && held_.shares(input)) return *resolved_;
    auto const& key = slow();
    held_           = input;
    generation_     = generation;
    property_       = 0;
    resolved_       = &key;
    return key;
  }
};

// Site numbers are instruction offsets. Allocate only the pages containing
// CommonData calls, keeping the bytecode immutable and shared across machines.
template<class Value>
class CallSites {
  using Pair                                   = std::array<Site<Value>, 2>;
  static constexpr auto                entries = std::max<std::size_t>(1, 4096 / sizeof(Pair));
  std::vector<std::unique_ptr<Pair[]>> pages_;

 public:
  auto at(std::size_t pc) -> Pair& {
    auto page = pc / entries;
    if (pages_.size() <= page) pages_.resize(page + 1);
    if (!pages_[page]) pages_[page] = std::make_unique<Pair[]>(entries);
    return pages_[page][pc % entries];
  }
};

class Names {
  Identity                                         identity_ = Identity{new Epoch};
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

  void clear() {
    identity_ = Identity{new Epoch};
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
  Identity                               owner_;
  Map                                    rows_;
  std::vector<typename Map::value_type*> slots_;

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
      owner_ = key.identity;
    }
    if (key.slot < slots_.size()) {
      auto* p = slots_[key.slot];
      if (p && owner_) return &p->second;
    }
    auto it = rows_.find(key.name);
    if (it == rows_.end()) {
      if (!create) return nullptr;
      it = rows_.try_emplace(key.name).first;
    }
    if (slots_.size() <= key.slot) slots_.resize(key.slot + 1);
    slots_[key.slot] = &*it;
    return &it->second;
  }

  auto keys() const -> std::vector<std::string> {
    std::vector<std::string> out;
    out.reserve(rows_.size());
    for (auto const& row: rows_) out.push_back(row.first);
    return out;
  }

  auto rows() const noexcept -> Map const& { return rows_; }

  auto operator[](std::string const& name) -> T& { return rows_[name]; }

  void replace(Map next) {
    slots_.clear();
    rows_.swap(next);
  }

  void erase(std::string const& name) {
    slots_.clear();
    rows_.erase(name);
  }

  void clear() {
    slots_.clear();
    rows_.clear();
  }
};

template<class T>
struct Events {
  int                type{};
  std::span<T const> args{};

  auto send(int code, std::span<T const> values, T& result, auto&& run) -> T {
    struct Restore {
      Events& dest;
      Events  saved;
      T&      output;
      T       previous;

      ~Restore() {
        dest   = saved;
        output = std::move(previous);
      }
    } guard{*this, *this, result, std::move(result)};

    type   = code;
    args   = values;
    result = T{};
    run();
    return result;
  }
};
}  // namespace engine::world
