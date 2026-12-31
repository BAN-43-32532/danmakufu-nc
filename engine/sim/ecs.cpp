module dnc.engine.sim.ecs;
import std;

namespace chrono = std::chrono;
namespace ranges = std::ranges;
namespace views = std::views;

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

namespace {
decltype(auto) lane(auto& linear, auto& polar, HandleSlot const& s, Field f) noexcept {
  auto const i = s.location / simd::capacity, j = s.location % simd::capacity;
  if (s.kind() == Kind::linear || s.kind() == Kind::delay) {
    auto& p = std::forward_like<decltype(linear)>(*linear.chunks[i]);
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
  auto& p = std::forward_like<decltype(polar)>(*polar.chunks[i]);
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
}  // namespace

auto Motion::field(HandleSlot const& s, Field f) noexcept -> double& {
  bool const linear = s.kind() == Kind::linear || s.kind() == Kind::delay;
  if (f == Field::accel || f == Field::turn) {
    auto const i = s.location / simd::capacity;
    if (linear) linear_.meta[i].rates_dirty = true;
    else polar_.meta[i].rates_dirty = true;
  }
  return lane(linear_, polar_, s, f);
}

auto Motion::read(HandleSlot const& s, Field f) const noexcept -> double const& { return lane(linear_, polar_, s, f); }

auto Motion::erase(Handle h) noexcept -> bool {
  auto const* s = slot(h);
  if (!s) return false;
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

auto Motion::select(Handle h, Id rank, Flags flags) -> bool {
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
  double const longest = ranges::max(
    static_cast<double>(ranges::min(simd::capacity, static_cast<std::size_t>(linear))) * linear_ns,
    static_cast<double>(ranges::min(simd::capacity, static_cast<std::size_t>(polar))) * polar_ns
  );
  double const helpers = static_cast<double>(workers);
  return dispatch_ns >= 0 && (work - longest) * helpers / (helpers + 1.) > dispatch_ns;
}

auto MotionFeedback::Window::push(double value) noexcept -> void { data[count++ % data.size()] = value; }

auto MotionFeedback::Window::median() const noexcept -> double {
  auto sorted = data;
  ranges::sort(sorted);
  return sorted[sorted.size() / 2];
}

auto MotionFeedback::serial(Sample sample) noexcept -> void {
  auto const [linear, polar, linear_ns, polar_ns] = sample;
  if (linear && linear_ns > 0.) linear_.push(linear_ns / linear);
  if (polar && polar_ns > 0.) polar_.push(polar_ns / polar);
}

// One nominal second between serial refreshes or one-frame retrials.
// A factor-of-two load change starts a new regime without waiting for a timer.
namespace { constexpr unsigned observation_period = 60; }  // namespace

auto MotionFeedback::probe(Load load) noexcept -> bool {
  auto const [workers, linear, polar] = load;
  if (workers < 2 || (linear && !linear_.ready()) || (polar && !polar_.ready())) return false;
  MotionCost cost{overhead_, linear_.median(), polar_.median()};
  auto const work = linear * cost.linear_ns + polar * cost.polar_ns;
  if (!(work > 0.)) return false;
  // Price both populations with the SAME observations: migration between
  // core classes must not look like a structural load change during cooldown.
  auto const previous = anchor_linear_ * cost.linear_ns + anchor_polar_ * cost.polar_ns;
  if (previous == 0. || work >= 2. * previous || work * 2. <= previous) {
    anchor_linear_ = linear;
    anchor_polar_  = polar;
    ratio_ = excess_ = {};
    active_          = false;
    wait_ = refresh_ = 0;
    overhead_        = 0.;
  }
  if (active_) {
    if (++refresh_ >= observation_period) {
      refresh_ = 0;
      return false;
    }
    if (cost.profitable(workers, linear, polar)) return true;
    active_ = false;
    wait_   = observation_period;
  }
  if (wait_) {
    --wait_;
    return false;
  }
  return true;
}

auto MotionFeedback::parallel(Load load, double elapsed_ns) noexcept -> void {
  auto const [workers, linear, polar] = load;
  auto const l = linear_.median(), p = polar_.median();
  auto const work = linear * l + polar * p;
  if (!(work > 0.)) return;
  auto const longest = ranges::max(
    static_cast<double>(ranges::min(simd::capacity, static_cast<std::size_t>(linear))) * l,
    static_cast<double>(ranges::min(simd::capacity, static_cast<std::size_t>(polar))) * p
  );
  // Charge everything above the greedy compute bound to dispatch, including
  // cache movement, contention and wake-up latency. Normalize for changing load.
  auto const ideal = longest + (work - longest) / (static_cast<double>(workers) + 1.);
  ratio_.push(elapsed_ns / work);
  excess_.push(ranges::max(0., elapsed_ns - ideal));
  if (!ratio_.ready()) return;
  overhead_           = excess_.median();
  auto const relative = ratio_.median();
  // Reserve one extra compute wave on entry. Once active, exit at
  // break-even. The measured overhead includes slow wakeups and migration.
  active_             = relative < 1. && (active_ || relative * work + ideal < work);
  if (!active_) wait_ = observation_period;
}

auto Motion::step(
  simd::Plan const& plan,
  simd::Bounds      bounds,
  jobs::JobSystem*  jobs,
  MotionCost const* override_cost,
  bool              subset
) -> bool {
  events_.clear();
  bool const ordered      = subset;
  auto const first        = subset ? linear_.active.size() : linear_.size();
  auto const count        = first + (subset ? polar_.active.size() : polar_.size());
  auto const linear_count = subset ? linear_.selected : static_cast<Id>(linear_.owners.size());
  auto const polar_count  = subset ? polar_.selected : static_cast<Id>(polar_.owners.size());
  auto const visit        = [&](auto& pool, std::size_t k, auto batch) {
    auto const i = subset ? pool.active[k] : k;
    auto&      m = pool.meta[i];
    auto&      p = *pool.chunks[i];
    auto const n = ranges::min(simd::capacity, pool.owners.size() - i * simd::capacity);
    if (!subset || n == m.count) {
      // Writable rate access invalidates the summary. Recheck once after
      // edits, never scan acceleration columns on an unchanged coast frame.
      if (m.rates_dirty) {
        auto zero = [n](auto const& col) {
          return ranges::all_of(col | views::take(n), [](double v) { return v == 0.; });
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
        feedback_         = {};
      }
      if (override_cost) {
        if (override_cost->profitable(workers, linear_count, polar_count)) {
          jobs->parallel_for(count, 1, step);
          return true;
        }
      } else {
        using Clock         = chrono::steady_clock;
        auto const elapsed  = [](auto a, auto b) { return chrono::duration<double, std::nano>(b - a).count(); };
        auto const use_pool = feedback_.probe({workers, linear_count, polar_count});
        auto const start    = Clock::now();
        if (use_pool) {
          jobs->parallel_for(count, 1, step);
          feedback_.parallel({workers, linear_count, polar_count}, elapsed(start, Clock::now()));
          return true;
        }
        for (std::size_t i = 0; i < first; ++i) step(i);
        auto const mid = Clock::now();
        for (std::size_t i = first; i < count; ++i) step(i);
        feedback_.serial({linear_count, polar_count, elapsed(start, mid), elapsed(mid, Clock::now())});
        return false;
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
  ranges::sort(events_, {}, &Event::rank);
  if (ordered) { reset_selection(); }
  return parallel;
}

auto Motion::result(HandleSlot const& s) const noexcept -> Result {
  auto const i = s.location / simd::capacity, j = s.location % simd::capacity;
  if (s.kind() == Kind::linear || s.kind() == Kind::delay) {
    auto const& p = *linear_.chunks[i];
    return {
      p.x[j],
      p.y[j],
      p.vx[j],
      p.vy[j],
      static_cast<bool>((linear_.meta[i].outside[j / mask_bits] >> (j % mask_bits)) & 1u)
    };
  }
  auto const& p = *polar_.chunks[i];
  return {
    p.x[j],
    p.y[j],
    p.speed[j],
    p.degrees[j],
    static_cast<bool>((polar_.meta[i].outside[j / mask_bits] >> (j % mask_bits)) & 1u)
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
  auto const w = std::ceil((domain.right - domain.left) / pitch);
  auto const h = std::ceil((domain.bottom - domain.top) / pitch);
  // Cell IDs and link heads must fit their index types, independent of pixel resolution.
  auto const bound =
    static_cast<double>(ranges::min(max_cells, static_cast<std::size_t>(std::numeric_limits<Id>::max())));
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
    return static_cast<std::size_t>(ranges::clamp((x - origin) / pitch_, 0., static_cast<double>(n - 1)));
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
  link_budget  = ranges::min(link_budget, static_cast<std::size_t>(std::numeric_limits<Id>::max()));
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
