module;
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>
export module dnh.engine.ecs;
export import dnh.engine.simd;
export import dnh.engine.jobs;

export namespace engine::ecs {
using Id = std::uint32_t;
enum class Kind : std::uint8_t { vacant, linear, polar, delay, fade, item };

struct Handle {
  Id   id, generation;
  auto operator==(Handle const&) const -> bool = default;
};

static_assert(sizeof(Handle) == 8);

enum class Field : std::uint8_t { x, y, speed, angle, accel, turn, limit, limit_y };

struct HandleSlot {
  Id generation : 24 {};
  Id tag        : 8 {};

  [[nodiscard]] auto kind() const noexcept -> Kind { return static_cast<Kind>(tag); }

  Id location{};
};

static_assert(sizeof(HandleSlot) == 8);

class Registry {
  std::vector<HandleSlot> slots_;

 public:
  [[nodiscard]] auto find(Id id) const noexcept -> HandleSlot const* {
    return id < slots_.size() && slots_[id].kind() != Kind::vacant ? &slots_[id] : nullptr;
  }

  [[nodiscard]] auto resolve(Handle h) const noexcept -> HandleSlot const* {
    auto const* s = find(h.id);
    return s && s->generation == h.generation ? s : nullptr;
  }

  auto assign(Id id, Kind kind, Id location) -> Handle {
    if (id >= slots_.size()) slots_.resize(std::size_t{id} + 1);
    auto& s    = slots_[id];
    s.tag      = static_cast<std::uint8_t>(kind);
    s.location = location;
    return {id, s.generation};
  }

  auto relocate(Handle h, Id location) noexcept -> void {
    if (resolve(h)) slots_[h.id].location = location;
  }

  auto erase(Handle h) noexcept -> bool {
    if (!resolve(h)) return false;
    auto& s      = slots_[h.id];
    s.tag        = 0;
    s.generation = (s.generation + 1u) & 0xffffffu;
    return true;
  }
};

template<class T>
class SparseSet {
  std::vector<Id> sparse_, ids_;
  std::vector<T>  values_;

 public:
  [[nodiscard]] auto find(Id id) noexcept -> T* {
    if (id >= sparse_.size()) return nullptr;
    auto const i = sparse_[id];
    return i < ids_.size() && ids_[i] == id ? &values_[i] : nullptr;
  }

  auto get(Id id) -> T& {
    if (auto* v = find(id)) return *v;
    if (id >= sparse_.size()) sparse_.resize(std::size_t{id} + 1);
    sparse_[id] = static_cast<Id>(ids_.size());
    ids_.push_back(id);
    return values_.emplace_back();
  }

  auto erase(Id id) -> void {
    if (!find(id)) return;
    auto const i = sparse_[id];
    if (i + 1 != ids_.size()) {
      ids_[i]          = ids_.back();
      sparse_[ids_[i]] = i;
      values_[i]       = std::move(values_.back());
    }
    ids_.pop_back();
    values_.pop_back();
  }

  auto clear() -> void {
    ids_.clear();
    values_.clear();
  }
};

struct Lane {
  double x, y, a, b, c, d, e, f;
};

struct Result {
  double x, y, a, b;
  bool   outside;
};

struct MotionCost {
  double dispatch_ns{}, linear_ns{}, polar_ns{};  // fork/join and per live slot

  [[nodiscard]] auto profitable(std::size_t workers, Id linear, Id polar) const noexcept -> bool;
};

// A rolling median rejects a single interrupted observation. One sample is a
// real frame, never a synthetic fork or a replay of the same simulation.
class MotionFeedback {
  struct Window {
    std::array<double, 3> data{};
    std::size_t           count{};
    auto                  push(double value) noexcept -> void;
    [[nodiscard]] auto    median() const noexcept -> double;

    [[nodiscard]] auto ready() const noexcept -> bool { return count >= data.size(); }
  };

  Window   linear_, polar_, ratio_, excess_;
  Id       anchor_linear_{}, anchor_polar_{};
  double   overhead_{};
  unsigned wait_{}, refresh_{};
  bool     active_{};

 public:
  struct Load {
    std::size_t workers;
    Id          linear, polar;
  };

  struct Sample {
    Id     linear, polar;
    double linear_ns, polar_ns;
  };

  auto               serial(Sample sample) noexcept -> void;
  [[nodiscard]] auto probe(Load load) noexcept -> bool;
  auto               parallel(Load load, double elapsed_ns) noexcept -> void;
};

class Motion {
  // Identical angle/turn bit patterns evolve in lockstep until an edit,
  // freeze, partial frame or structural change invalidates the grouping.
  struct Direction {
    double     degrees, turn;
    simd::Pair wave;
  };

  std::vector<Direction> directions_;
  std::vector<Id>        members_;
  unsigned               stable_{};
  auto                   share(simd::Plan const&, bool subset) -> bool;
  MotionFeedback         feedback_;
  std::size_t            measured_workers_{};
  simd::tier             measured_tier_{};

  struct Selection {
    bool                           rates_dirty{true}, constant_speed{}, constant_angle{};
    simd::Mask                     bits{}, outside{}, frozen{}, notify{};
    std::array<Id, simd::capacity> ranks{};
    Id                             count{}, held{};
  };

  template<class T>
  struct Pool {
    std::vector<std::unique_ptr<T>> chunks;
    std::vector<Selection>          meta;
    std::vector<Handle>             owners;
    std::vector<Id>                 active;
    Id                              selected{};

    [[nodiscard]] auto size() const noexcept -> std::size_t {
      return (owners.size() + simd::capacity - 1) / simd::capacity;
    }

    auto add(Handle h) -> T&;
  };

  struct Event {
    Id     rank;
    Handle handle;
    bool   notified;
  };

  // Reuse a dense selection only after checking every handle, generation and
  // rank. A barrier, flag or reorder materializes the verified prefix once.
  struct Entry {
    Handle handle;
    Id     rank;
  };

  std::vector<Entry> order_;
  Id                 matched_{};
  bool               reusable_{};
  bool               plain_{true};
  std::vector<Event> events_;
  Pool<simd::Linear> linear_;
  Pool<simd::Polar>  polar_;
  Registry           registry_;
  auto               step(simd::Plan const&, simd::Bounds, jobs::JobSystem*, MotionCost const*, bool) -> bool;

 public:
  [[nodiscard]] auto contains(Id id) const noexcept -> bool { return registry_.find(id) != nullptr; }

  auto append(Id id, Kind kind, Lane const& v) -> Handle;
  auto erase(Handle h) noexcept -> bool;

  [[nodiscard]] auto slot(Handle h) const noexcept -> HandleSlot const* { return registry_.resolve(h); }

  [[nodiscard]] auto field(HandleSlot const& s, Field f) noexcept -> double&;
  [[nodiscard]] auto result(HandleSlot const& s) const noexcept -> Result;

  [[nodiscard]] auto size() const noexcept -> std::size_t { return linear_.owners.size() + polar_.owners.size(); }

  // Dense frames use all resident slots. Ordered hosts can select a subset up to a script barrier.
  struct Flags {
    bool hold, notify;
  };

 private:
  auto mark(Handle h, Id rank, Flags flags) -> bool;
  auto expand_prefix() -> void;
  auto record(Handle h, Id rank, Flags flags) -> bool;

 public:
  auto select(Handle h, Id rank, Flags flags = {false, false}) -> bool {
    if (reusable_ && matched_ < order_.size() && !flags.hold && !flags.notify) {
      auto const& prev = order_[matched_];
      if (prev.handle == h && prev.rank == rank) {
        ++matched_;
        return true;
      }
    }
    return record(h, rank, flags);
  }

  [[nodiscard]] auto selected() const noexcept -> Id { return matched_ + linear_.selected + polar_.selected; }

  [[nodiscard]] auto
  run(simd::Plan const& plan, simd::Bounds bounds, jobs::JobSystem* jobs, MotionCost const* price = nullptr) -> bool {
    return step(plan, bounds, jobs, price, false);
  }

  [[nodiscard]] auto
  run_selected(simd::Plan const& plan, simd::Bounds bounds, jobs::JobSystem* jobs, MotionCost const* price = nullptr)
    -> bool {
    if (reusable_ && matched_ != order_.size()) expand_prefix();
    return step(plan, bounds, jobs, price, true);
  }

  [[nodiscard]] auto exceptions() const noexcept -> std::span<Event const> { return events_; }

  auto reset_selection() noexcept -> void;
};

class StableOrder {
  std::vector<Id> next_, rank_;

 public:
  // Return the destination of each source entry, preserving insertion order.
  [[nodiscard]] auto scatter(std::span<Id const> keys, Id levels) -> std::span<Id const>;
};

struct Box {
  double left, top, right, bottom;
};

class Grid {
  struct Link {
    Id id, next;
  };

  double                     left_{}, top_{}, pitch_{};
  std::size_t                width_{}, height_{};
  auto                       cells(Box b, auto visit) const -> void;
  std::vector<Id>            heads_;
  std::vector<Link>          links_;
  std::vector<std::uint64_t> bits_;
  std::vector<Box>           boxes_;
  std::vector<Id>            hits_;

 public:
  // A zero size rejects the layout before allocation. The caller sets a work budget.
  [[nodiscard]] auto configure(double pitch, Box domain, std::size_t max_cells) noexcept -> bool;

  [[nodiscard]] auto cell_count() const noexcept -> std::size_t { return width_ * height_; }

  auto               reset() -> void;
  [[nodiscard]] auto append(Box box, std::size_t link_budget) -> bool;
  [[nodiscard]] auto query(Box box) -> std::span<Id const>;
};
}  // namespace engine::ecs
