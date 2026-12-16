module;
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <span>
#include <utility>
#include <vector>
module dnh.engine.ecs;

namespace engine::ecs {
constexpr unsigned mask_bits = std::numeric_limits<std::uint64_t>::digits;

template<class T>
auto Motion::Pool<T>::add(Handle h) -> T& {
  auto const i = owners.size() / simd::capacity;
  owners.push_back(h);
  if (i == chunks.size()) {
    chunks.push_back(std::make_unique<T>());
    meta.emplace_back();
  }
  meta[i].rates_dirty = true;
  return *chunks[i];
}

auto Motion::append(Id id, Kind kind, Lane const& v) -> Handle {
  if (auto const* old = registry_.find(id)) erase({id, old->generation});
  reusable_     = false;
  bool const xy = kind == Kind::linear || kind == Kind::delay;
  auto const at = xy ? linear_.owners.size() : polar_.owners.size();
  auto const j  = at % simd::capacity;
  auto       h  = registry_.assign(id, kind, static_cast<Id>(at));
  if (xy) {
    auto& p      = linear_.add(h);
    p.x[j]       = v.x;
    p.y[j]       = v.y;
    p.vx[j]      = v.a;
    p.vy[j]      = v.b;
    p.ax[j]      = v.c;
    p.ay[j]      = v.d;
    p.limit_x[j] = v.e;
    p.limit_y[j] = v.f;
  } else {
    auto& p       = polar_.add(h);
    p.x[j]        = v.x;
    p.y[j]        = v.y;
    p.speed[j]    = v.a;
    p.degrees[j]  = v.b;
    p.accel[j]    = v.c;
    p.turn[j]     = v.d;
    p.limit[j]    = v.e;
    p.reserved[j] = 0.;
  }
  return h;
}

auto Motion::field(HandleSlot const& s, Field f) noexcept -> double& {
  auto const i = s.location / simd::capacity, j = s.location % simd::capacity;
  if (s.kind() == Kind::linear || s.kind() == Kind::delay) {
    if (f == Field::accel || f == Field::turn) linear_.meta[i].rates_dirty = true;
    auto& p = *linear_.chunks[i];
    switch (f) {
    case Field::x      : return p.x[j];
    case Field::y      : return p.y[j];
    case Field::speed  : return p.vx[j];
    case Field::angle  : return p.vy[j];
    case Field::accel  : return p.ax[j];
    case Field::turn   : return p.ay[j];
    case Field::limit  : return p.limit_x[j];
    case Field::limit_y: return p.limit_y[j];
    }
  }
  if (f == Field::accel || f == Field::turn) polar_.meta[i].rates_dirty = true;
  auto& p = *polar_.chunks[i];
  switch (f) {
  case Field::x      : return p.x[j];
  case Field::y      : return p.y[j];
  case Field::speed  : return p.speed[j];
  case Field::angle  : return p.degrees[j];
  case Field::accel  : return p.accel[j];
  case Field::turn   : return p.turn[j];
  case Field::limit  : return p.limit[j];
  case Field::limit_y: return p.reserved[j];
  }
  std::unreachable();
}

auto Motion::erase(Handle h) noexcept -> bool {
  auto const* s = slot(h);
  if (!s) return false;
  reusable_    = false;
  auto& owners = (s->kind() == Kind::linear || s->kind() == Kind::delay) ? linear_.owners : polar_.owners;
  auto  last   = owners.back();
  if (last.id != h.id) {
    auto const& src = *slot(last);
    for (auto f:
         {Field::x, Field::y, Field::speed, Field::angle, Field::accel, Field::turn, Field::limit, Field::limit_y})
      field(*s, f) = field(src, f);
    owners[s->location] = last;
    registry_.relocate(last, s->location);
  }
  auto& meta = s->kind() == Kind::linear || s->kind() == Kind::delay ? linear_.meta : polar_.meta;
  meta[(owners.size() - 1) / simd::capacity].rates_dirty = true;
  owners.pop_back();
  return registry_.erase(h);
}

auto Motion::expand_prefix() -> void {
  reusable_ = false;
  for (Id i = 0; i < matched_; ++i) mark(order_[i].handle, order_[i].rank, {});
  matched_ = 0;
}

auto Motion::record(Handle h, Id rank, Flags flags) -> bool {
  if (reusable_) expand_prefix();
  if (!mark(h, rank, flags)) return false;
  plain_ = plain_ && !flags.hold && !flags.notify;
  if (plain_) {
    auto const i = selected() - 1;
    if (i == order_.size()) order_.push_back({h, rank});
    else order_[i] = {h, rank};
  }
  return true;
}

auto Motion::mark(Handle h, Id rank, Flags flags) -> bool {
  auto const* s = slot(h);
  if (!s) return false;
  auto mark = [&](auto& pool) {
    auto const i = s->location / simd::capacity, j = s->location % simd::capacity;
    auto&      m    = pool.meta[i];
    auto&      word = m.bits[j / mask_bits];
    auto const bit  = std::uint64_t{1} << (j % mask_bits);
    if (word & bit) return false;
    if (!m.count) pool.active.push_back(static_cast<Id>(i));
    word |= bit;
    if (flags.hold) {
      m.frozen[j / mask_bits] |= bit;
      ++m.held;
    }
    if (flags.notify) m.notify[j / mask_bits] |= bit;
    ++m.count;
    ++pool.selected;
    m.ranks[j] = rank;
    return true;
  };
  return s->kind() == Kind::linear || s->kind() == Kind::delay ? mark(linear_) : mark(polar_);
}

auto Motion::reset_selection() noexcept -> void {
  matched_   = 0;
  plain_     = true;
  auto reset = [](auto& pool) {
    for (auto i: pool.active) {
      pool.meta[i].bits   = {};
      pool.meta[i].count  = 0;
      pool.meta[i].held   = 0;
      pool.meta[i].frozen = {};
      pool.meta[i].notify = {};
    }
    pool.active.clear();
    pool.selected = 0;
  };
  reset(linear_);
  reset(polar_);
}

namespace {
auto each_bit(simd::Mask const& mask, auto fn) -> void {
  for (std::size_t i = 0; i < mask.size(); ++i) {
    auto w = mask[i];
    while (w) {
      fn(i * mask_bits + static_cast<unsigned>(std::countr_zero(w)));
      w &= w - 1;
    }
  }
}

// A script barrier can bisect a chunk after swap-remove. Never advance the
// other lanes, even speculatively. Match the SIMD compare/select order.
struct Acceleration {
  double delta, limit;
};

auto advance(double& v, Acceleration rate) noexcept -> void {
  auto const [a, cap] = rate;
  if (a == 0.) return;
  v += a;
  if (a > 0.) v = v < cap ? v : cap;
  if (a < 0.) v = v > cap ? v : cap;
}

auto single(simd::Linear& p, std::size_t j) noexcept -> void {
  advance(p.vx[j], {p.ax[j], p.limit_x[j]});
  advance(p.vy[j], {p.ay[j], p.limit_y[j]});
  p.x[j] += p.vx[j];
  p.y[j] += p.vy[j];
}

auto single(simd::Polar& p, std::size_t j) noexcept -> void {
  advance(p.speed[j], {p.accel[j], p.limit[j]});
  if (p.turn[j] != 0.) p.degrees[j] += p.turn[j];
  auto const wave = simd::reference(p.degrees[j] * std::numbers::pi / 180.);
  p.x[j]         += p.speed[j] * wave.cosine;
  p.y[j]         += p.speed[j] * wave.sine;
}
}  // namespace

auto MotionCost::profitable(std::size_t workers, Id linear, Id polar) const noexcept -> bool {
  if (workers < 2 || (linear && !(linear_ns > 0)) || (polar && !(polar_ns > 0))) return false;
  // Greedy scheduling on p workers including the caller: W/p + (1-1/p)*longest.
  // Only the remaining divisible work can amortize a measured fork and join.
  double const work    = linear * linear_ns + polar * polar_ns;
  double const longest = std::max(
    double(std::min<std::size_t>(simd::capacity, linear)) * linear_ns,
    double(std::min<std::size_t>(simd::capacity, polar)) * polar_ns
  );
  double const helpers = double(workers);
  return dispatch_ns >= 0 && (work - longest) * helpers / (helpers + 1.) > dispatch_ns;
}

auto Motion::step(
  simd::Plan const& plan,
  simd::Bounds      bounds,
  jobs::JobSystem*  jobs,
  MotionCost const* override_cost,
  bool              subset
) -> bool {
  events_.clear();
  bool const ordered = subset;
  if (ordered && reusable_) subset = false;
  auto const first        = subset ? linear_.active.size() : linear_.size();
  auto const count        = first + (subset ? polar_.active.size() : polar_.size());
  auto const linear_count = subset ? linear_.selected : static_cast<Id>(linear_.owners.size());
  auto const polar_count  = subset ? polar_.selected : static_cast<Id>(polar_.owners.size());
  auto const visit        = [&](auto& pool, std::size_t k, auto batch) {
    auto const i = subset ? pool.active[k] : k;
    auto&      m = pool.meta[i];
    auto&      p = *pool.chunks[i];
    auto const n = std::min(simd::capacity, pool.owners.size() - i * simd::capacity);
    if (!subset || n == m.count) {
      // Writable rate access invalidates the summary. Recheck once after
      // edits, never scan acceleration columns on an unchanged coast frame.
      if (m.rates_dirty) {
        auto zero = [n](auto const& col) {
          return std::all_of(col.begin(), col.begin() + static_cast<std::ptrdiff_t>(n), [](double v) {
            return v == 0.;
          });
        };
        if constexpr (requires { p.ax; }) m.constant_speed = zero(p.ax) && zero(p.ay);
        else {
          m.constant_speed = zero(p.accel);
          m.constant_angle = zero(p.turn);
        }
        m.rates_dirty = false;
      }
      batch(
        p, m.outside, n, simd::MotionMode{subset && m.held ? &m.frozen : nullptr, m.constant_speed, m.constant_angle}
      );
      return;
    }
    m.outside = {};
    each_bit(m.bits, [&](std::size_t j) {
      if (!(m.frozen[j / mask_bits] & (std::uint64_t{1} << (j % mask_bits)))) single(p, j);
      if (p.x[j] < bounds.left || p.x[j] > bounds.right || p.y[j] < bounds.top || p.y[j] > bounds.bottom)
        m.outside[j / mask_bits] |= std::uint64_t{1} << (j % mask_bits);
    });
  };
  auto const step = [&](std::size_t i) {
    if (i < first) visit(linear_, i, [&](auto& b, auto& m, auto n, auto mode) { plan.linear(b, bounds, m, n, mode); });
    else visit(polar_, i - first, [&](auto& b, auto& m, auto n, auto mode) { plan.polar(b, bounds, m, n, mode); });
  };
  auto compute = [&] {
    auto const workers = jobs && count > 1 ? jobs->compute_workers() : 0;
    if (workers >= 2 && count > workers) {
      if (workers != measured_workers_ || measured_tier_ != plan.level()) {
        measured_workers_ = workers;
        measured_tier_    = plan.level();
        measured_         = {};
        sample_ = until_probe_ = 0;
      }
      auto const& cost = override_cost ? *override_cost : measured_;
      if (
        !override_cost && (!until_probe_ || (first && cost.linear_ns == 0.) || (polar_count && cost.polar_ns == 0.))
      ) {
        // Calibrate lazily on real independent work. No speculative double-stepping.
        using Clock        = std::chrono::steady_clock;
        auto const elapsed = [](Clock::time_point begin) {
          return std::chrono::duration<double, std::nano>(Clock::now() - begin).count();
        };
        auto start = Clock::now();
        jobs->parallel_for(workers + 1, 1, [](std::size_t) {});
        auto const latency = elapsed(start);
        if (!sample_) dispatch_.fill(latency);
        dispatch_[sample_++ % dispatch_.size()] = latency;
        auto sorted                             = dispatch_;
        std::sort(sorted.begin(), sorted.end());
        measured_.dispatch_ns = sorted[sorted.size() / 2];
        // One fresh observation per nominal second of eligible work.
        until_probe_          = sample_ < dispatch_.size() ? 0 : 60;
        start                 = Clock::now();
        for (std::size_t i = 0; i < first; ++i) step(i);
        if (linear_count) measured_.linear_ns = elapsed(start) / linear_count;
        start = Clock::now();
        for (std::size_t i = first; i < count; ++i) step(i);
        if (polar_count) measured_.polar_ns = elapsed(start) / polar_count;
        return false;
      }
      if (!override_cost) --until_probe_;
      if (cost.profitable(workers, linear_count, polar_count)) {
        jobs->parallel_for(count, 1, step);
        return true;
      }
    }
    for (std::size_t i = 0; i < count; ++i) step(i);
    return false;
  };
  auto const parallel = compute();
  auto       collect  = [&](auto const& pool) {
    auto const n = subset ? pool.active.size() : pool.size();
    for (std::size_t k = 0; k < n; ++k) {
      auto const  i       = subset ? pool.active[k] : k;
      auto const& m       = pool.meta[i];
      auto        pending = m.outside;
      if (subset)
        for (std::size_t j = 0; j < pending.size(); ++j) pending[j] |= m.notify[j];
      each_bit(pending, [&](std::size_t j) {
        auto const h = pool.owners[i * simd::capacity + j];
        events_.push_back(
          {ordered ? m.ranks[j] : h.id, h, subset && ((m.notify[j / mask_bits] >> (j % mask_bits)) & 1u) != 0}
        );
      });
    }
  };
  collect(linear_);
  collect(polar_);
  std::sort(events_.begin(), events_.end(), [](auto a, auto b) { return a.rank < b.rank; });
  if (ordered) {
    reusable_ = plain_ && selected() == size() && size() != 0;
    if (reusable_) order_.resize(size());
    reset_selection();
  }
  return parallel;
}

auto Motion::result(HandleSlot const& s) const noexcept -> Result {
  auto const i = s.location / simd::capacity, j = s.location % simd::capacity;
  if (s.kind() == Kind::linear || s.kind() == Kind::delay) {
    auto const& p = *linear_.chunks[i];
    return {p.x[j], p.y[j], p.vx[j], p.vy[j], bool((linear_.meta[i].outside[j / mask_bits] >> (j % mask_bits)) & 1u)};
  }
  auto const& p = *polar_.chunks[i];
  return {
    p.x[j], p.y[j], p.speed[j], p.degrees[j], bool((polar_.meta[i].outside[j / mask_bits] >> (j % mask_bits)) & 1u)
  };
}

auto StableOrder::scatter(std::span<Id const> keys, Id levels) -> std::span<Id const> {
  next_.assign(levels, 0);
  for (auto k: keys) {
    if (k >= levels) return {};
    ++next_[k];
  }
  Id offset = 0;
  for (auto& x: next_) {
    auto const n = x;
    x            = offset;
    offset      += n;
  }
  rank_.resize(keys.size());
  for (std::size_t i = 0; i < keys.size(); ++i) rank_[i] = next_[keys[i]]++;
  return rank_;
}

auto Grid::configure(double pitch, Box domain, std::size_t max_cells) noexcept -> bool {
  boxes_.clear();
  width_ = height_ = 0;
  if (!(pitch > 0) || !std::isfinite(pitch)) return false;
  auto const w     = std::ceil((domain.right - domain.left) / pitch);
  auto const h     = std::ceil((domain.bottom - domain.top) / pitch);
  // Cell IDs and link heads must fit their index types, independent of pixel resolution.
  auto const bound = static_cast<double>(std::min<std::size_t>(max_cells, std::numeric_limits<Id>::max()));
  if (!(w >= 1 && h >= 1 && w * h <= bound)) return false;
  width_  = static_cast<std::size_t>(w);
  height_ = static_cast<std::size_t>(h);
  left_   = domain.left;
  top_    = domain.top;
  pitch_  = pitch;
  return true;
}

auto Grid::cells(Box b, auto visit) const -> void {
  auto const cell = [&](double x, double origin, std::size_t n) {
    return static_cast<std::size_t>(std::clamp((x - origin) / pitch_, 0., double(n - 1)));
  };
  auto const right = cell(b.right, left_, width_), bottom = cell(b.bottom, top_, height_);
  auto const left = cell(b.left, left_, width_);
  for (auto y = cell(b.top, top_, height_); y <= bottom; ++y)
    for (auto x = left; x <= right; ++x)
      if (!visit(y * width_ + x)) return;
}

namespace {
auto conservative(Box b) -> Box {
  if (
    !std::isfinite(b.left)
    || !std::isfinite(b.right)
    || !std::isfinite(b.top)
    || !std::isfinite(b.bottom)
    || b.left > b.right
    || b.top > b.bottom
  ) {
    constexpr auto extent = std::numeric_limits<double>::max();
    return {-extent, -extent, extent, extent};
  }
  return b;
}
}  // namespace

auto Grid::reset() -> void {
  heads_.assign(cell_count(), 0);
  links_.clear();
  boxes_.clear();
}

auto Grid::append(Box input, std::size_t link_budget) -> bool {
  if (!width_) return false;
  link_budget  = std::min<std::size_t>(link_budget, std::numeric_limits<Id>::max());
  auto const b = conservative(input);
  if (boxes_.empty() && (!links_.empty() || heads_.size() != cell_count())) reset();
  auto const id = static_cast<Id>(boxes_.size());
  boxes_.push_back(b);
  bool ok = true;
  cells(b, [&](std::size_t i) {
    if (links_.size() >= link_budget) {
      ok = false;
      return false;
    }
    links_.push_back({id, heads_[i]});
    heads_[i] = static_cast<Id>(links_.size());
    return true;
  });
  if (!ok) reset();
  return ok;
}

auto Grid::query(Box input) -> std::span<Id const> {
  hits_.clear();
  if (boxes_.empty()) return {};
  auto const b = conservative(input);
  bits_.assign((boxes_.size() + mask_bits - 1) / mask_bits, 0);
  cells(b, [&](std::size_t i) {
    for (auto k = heads_[i]; k; k = links_[k - 1].next) {
      auto const  id = links_[k - 1].id;
      auto const& a  = boxes_[id];
      if (a.right >= b.left && a.left <= b.right && a.top <= b.bottom && a.bottom >= b.top)
        bits_[id / mask_bits] |= std::uint64_t{1} << (id % mask_bits);
    }
    return true;
  });
  Id base = 0;
  for (auto word: bits_) {
    while (word) {
      hits_.push_back(base + static_cast<Id>(std::countr_zero(word)));
      word &= word - 1;
    }
    base += mask_bits;
  }
  return hits_;
}
}  // namespace engine::ecs
