module;
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <vector>
module dnh.engine.ecs;

namespace engine::ecs {
constexpr unsigned mask_bits = std::numeric_limits<std::uint64_t>::digits;

template<class T>
auto Motion::Pool<T>::append() -> T& {
  auto const i = used++ / simd::capacity;
  if (i == chunks.size()) {
    chunks.push_back(std::make_unique<T>());
    clips.emplace_back();
  }
  return *chunks[i];
}

auto Motion::append(Id id, Kind kind, Lane const& v) -> void {
  bool const xy = kind == Kind::linear || kind == Kind::delay;
  auto const at = xy ? linear_.used : polar_.used;
  auto const j  = at % simd::capacity;
  order_.push_back(registry_.assign(id, kind, at));
  if (xy) {
    auto& p      = linear_.append();
    p.x[j]       = v.x;
    p.y[j]       = v.y;
    p.vx[j]      = v.a;
    p.vy[j]      = v.b;
    p.ax[j]      = v.c;
    p.ay[j]      = v.d;
    p.limit_x[j] = v.e;
    p.limit_y[j] = v.f;
  } else {
    auto& p      = polar_.append();
    p.x[j]       = v.x;
    p.y[j]       = v.y;
    p.speed[j]   = v.a;
    p.degrees[j] = v.b;
    p.accel[j]   = v.c;
    p.turn[j]    = v.d;
    p.limit[j]   = v.e;
  }
}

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

auto Motion::run(simd::Plan const& plan, simd::Bounds bounds, jobs::JobSystem* jobs, MotionCost const* override_cost)
  -> bool {
  auto const first = linear_.size(), count = first + polar_.size();
  auto const step = [&](std::size_t i) {
    if (i < first) {
      linear_.clips[i] = {};
      plan.linear(
        *linear_.chunks[i],
        bounds,
        linear_.clips[i],
        std::min<std::size_t>(simd::capacity, linear_.used - i * simd::capacity)
      );
    } else {
      i -= first;
      plan.polar(
        *polar_.chunks[i],
        bounds,
        polar_.clips[i],
        std::min<std::size_t>(simd::capacity, polar_.used - i * simd::capacity)
      );
    }
  };
  auto const workers = jobs && count > 1 ? jobs->compute_workers() : 0;
  if (workers >= 2 && count > workers) {
    if (workers != measured_workers_ || measured_tier_ != plan.level()) {
      measured_workers_ = workers;
      measured_tier_    = plan.level();
      measured_         = {};
    }
    auto const& cost = override_cost ? *override_cost : measured_;
    if (!override_cost && ((first && cost.linear_ns == 0.) || (polar_.used && cost.polar_ns == 0.))) {
      // Calibrate lazily on real independent work. No speculative double-stepping.
      using Clock        = std::chrono::steady_clock;
      auto const elapsed = [](Clock::time_point begin) {
        return std::chrono::duration<double, std::nano>(Clock::now() - begin).count();
      };
      auto start = Clock::now();
      jobs->parallel_for(workers + 1, 1, [](std::size_t) {});
      measured_.dispatch_ns = elapsed(start);
      start                 = Clock::now();
      for (std::size_t i = 0; i < first; ++i) step(i);
      if (linear_.used) measured_.linear_ns = elapsed(start) / linear_.used;
      start = Clock::now();
      for (std::size_t i = first; i < count; ++i) step(i);
      if (polar_.used) measured_.polar_ns = elapsed(start) / polar_.used;
      return false;
    }
    if (cost.profitable(workers, linear_.used, polar_.used)) {
      jobs->parallel_for(count, 1, step);
      return true;
    }
  }
  for (std::size_t i = 0; i < count; ++i) step(i);
  return false;
}

auto Motion::result(HandleSlot const& s) const noexcept -> Result {
  auto const i = s.location / simd::capacity, j = s.location % simd::capacity;
  if (s.kind() == Kind::linear || s.kind() == Kind::delay) {
    auto const& p = *linear_.chunks[i];
    return {p.x[j], p.y[j], p.vx[j], p.vy[j], bool((linear_.clips[i][j / mask_bits] >> (j % mask_bits)) & 1u)};
  }
  auto const& p = *polar_.chunks[i];
  return {p.x[j], p.y[j], p.speed[j], p.degrees[j], bool((polar_.clips[i][j / mask_bits] >> (j % mask_bits)) & 1u)};
}

auto Motion::clear() noexcept -> void {
  for (auto h: order_) registry_.erase(h);
  order_.clear();
  linear_.used = polar_.used = 0;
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
