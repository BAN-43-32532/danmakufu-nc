module;
#include <algorithm>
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
  Id id, generation;
};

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

class Motion {
  MotionCost  measured_{};
  std::size_t measured_workers_{};
  simd::tier  measured_tier_{};

  template<class T>
  struct Pool {
    std::vector<std::unique_ptr<T>> chunks;
    std::vector<simd::Mask>         clips;
    Id                              used{};
    auto                            append() -> T&;

    [[nodiscard]] auto size() const noexcept -> std::size_t {
      return (std::size_t{used} + simd::capacity - 1) / simd::capacity;
    }
  };

  Pool<simd::Linear>  linear_;
  Pool<simd::Polar>   polar_;
  Registry            registry_;
  std::vector<Handle> order_;

 public:
  [[nodiscard]] auto contains(Id id) const noexcept -> bool { return registry_.find(id) != nullptr; }

  auto append(Id id, Kind kind, Lane const& input) -> void;
  [[nodiscard]] auto
  run(simd::Plan const& plan, simd::Bounds bounds, jobs::JobSystem* jobs, MotionCost const* override_cost = nullptr)
    -> bool;

  [[nodiscard]] auto order() const noexcept -> std::span<Handle const> { return order_; }

  [[nodiscard]] auto slot(Handle h) const noexcept -> HandleSlot const* { return registry_.resolve(h); }

  [[nodiscard]] auto result(HandleSlot const& s) const noexcept -> Result;
  auto               clear() noexcept -> void;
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
