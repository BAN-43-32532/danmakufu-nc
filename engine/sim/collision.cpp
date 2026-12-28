module dnc.engine.sim.ecs;
import std;

namespace engine::collision {
auto intersect(Circle const& a, Circle const& b) noexcept -> bool {
  auto const x = a.x - b.x, y = a.y - b.y, r = a.r + b.r;
  return x * x + y * y <= r * r;
}

namespace {
struct Distance {
  double along, across;
};

// Project to the nearest point of the rectangle. Outside both spans the nearest point is a corner.
auto separation(double x, double y, Segment const& s) noexcept -> Distance {
  auto const dx = x - s.x, dy = y - s.y;
  auto const u = s.length ? s.unit_x : 1., v = s.unit_y;
  auto const along = dx * u + dy * v;
  return {along - std::ranges::clamp(along, 0., s.length),
          std::ranges::max(0., std::abs(dy * u - dx * v) - s.width * .5)};
}
}  // namespace

auto intersect(Segment const& a, Segment const& b, Geometry mode) noexcept -> bool {
  if (mode == Geometry::classic_capsule) return false;
  auto const dx = (a.x - b.x) + (a.u - b.u), dy = (a.y - b.y) + (a.v - b.v);
  auto extent = [](Segment const& line, double x, double y) {
    auto const u = line.length ? line.unit_x : 1.;
    return std::abs(line.dx * x + line.dy * y) + line.width * std::abs(u * y - line.unit_y * x);
  };
  auto overlap = [&](double x, double y) {
    return std::abs(dx * x + dy * y) <= extent(a, x, y) + extent(b, x, y);
  };
  auto axes = [&](Segment const& line) {
    auto const u = line.length ? line.unit_x : 1., v = line.unit_y;
    return overlap(u, v) && overlap(-v, u);
  };
  return axes(a) && axes(b);
}

auto intersect(Circle const& c, Segment const& s, Geometry mode) noexcept -> bool {
  if (mode == Geometry::ph3sx_obb) {
    auto const [x, y] = separation(c.x, c.y, s);
    return x * x + y * y <= c.r * c.r;
  }
  auto const x = c.x - s.x, y = c.y - s.y, u = c.x - s.u, v = c.y - s.v;
  if (c.r >= std::sqrt(x * x + y * y) || c.r >= std::sqrt(u * u + v * v)) return true;
  if (s.dx * x + s.dy * y < 0. || (-s.dx) * u + (-s.dy) * v < 0. || s.length <= 0.) return false;
  auto const d  = x * s.unit_x + y * s.unit_y;
  auto const rx = x - d * s.unit_x, ry = y - d * s.unit_y;
  return std::sqrt(rx * rx + ry * ry) < s.width + c.r;
}

auto bounds(Circle const& c) noexcept -> Box { return {c.x - c.r, c.y - c.r, c.x + c.r, c.y + c.r}; }

auto bounds(Segment const& s) noexcept -> Box {
  return {
    std::ranges::min(s.x, s.u) - s.width,
    std::ranges::min(s.y, s.v) - s.width,
    std::ranges::max(s.x, s.u) + s.width,
    std::ranges::max(s.y, s.v) + s.width
  };
}

auto clipped(Box b, double width, double height) noexcept -> Box {
  if (height < 0) height = width;
  auto const pixel = [](double v, double limit) {
    auto const p = std::ranges::clamp(v, 0., limit);
    return p <= std::numeric_limits<int>::max() ? static_cast<double>(static_cast<int>(p)) : std::trunc(p);
  };
  return {pixel(b.left, width), pixel(b.top, height), pixel(b.right, width), pixel(b.bottom, height)};
}

auto accepts(Box b, Box domain) noexcept -> bool {
  return std::isfinite(b.left)
      && std::isfinite(b.top)
      && std::isfinite(b.right)
      && std::isfinite(b.bottom)
      && b.left <= b.right
      && b.top <= b.bottom
      && b.right >= domain.left
      && b.bottom >= domain.top
      && b.left <= domain.right
      && b.top <= domain.bottom;
}

namespace {
constexpr auto capacity = simd::capacity;
constexpr auto margin   = 100.;
constexpr auto invalid  = std::numeric_limits<Id>::max();

auto overlap(Box a, Box b) noexcept -> bool {
  return a.right >= b.left && a.left <= b.right && a.top <= b.bottom && a.bottom >= b.top;
}

// A pixel of slack protects tangencies at the truncated Woo registration boundary.
auto padded(Box b) noexcept -> Box { return {b.left - 1., b.top - 1., b.right + 1., b.bottom + 1.}; }
}  // namespace

Frame::Frame(Extent size, double pitch, Geometry geometry):
  scratch_(std::make_unique<Scratch>()),
  width_(size.width),
  height_(geometry == Geometry::ph3sx_obb ? size.height : size.width),
  pitch_(pitch),
  geometry_(geometry),
  field_{-margin, -margin, size.width + margin, size.height + margin} {}

auto Frame::Columns::clear() noexcept -> void {
  entries.clear();
  registration.clear();
  circle_ids.clear();
  line_ids.clear();
  lines.clear();
}

auto Frame::clear() noexcept -> void {
  for (auto& space: spaces_) {
    space.a.clear();
    space.b.clear();
  }
  ++changes_;
}

auto Frame::columns(Channel channel, Side side) noexcept -> Columns& {
  auto& space = spaces_[std::to_underlying(channel)];
  return side == Side::a ? space.a : space.b;
}

auto Frame::Columns::circle(Id i) const noexcept -> Circle {
  auto const& block = circles[i / capacity];
  return {block.x[i % capacity], block.y[i % capacity], block.r[i % capacity]};
}

auto Frame::Columns::write(Id i, Circle c) noexcept -> void {
  auto& block           = circles[i / capacity];
  block.x[i % capacity] = c.x;
  block.y[i % capacity] = c.y;
  block.r[i % capacity] = c.r;
}

auto Frame::Columns::box(Id i) const noexcept -> Box {
  auto const& e = entries[i];
  return padded(e.shape == ShapeKind::circle ? bounds(circle(e.index)) : bounds(lines[e.index]));
}

auto Frame::register_box(Channel channel, Side side, Box box, RectDomainCheck check) -> TargetIndex {
  auto&      lane   = columns(channel, side);
  auto const square = Box{-margin, -margin, width_ + margin, height_ + margin};
  if (!(height_ > 0.) || !std::isfinite(height_) || !(width_ > 0.) || !std::isfinite(width_) || lane.entries.size() >= invalid || !accepts(box, box))
    return {channel, side, invalid};
  // Finite ordered boxes clipped to the Woo square always fit its margin.
  // Keep raw registration bounds immutable and defer pixel conversion to hits.
  if (check == RectDomainCheck::raw) {
    if (!accepts(box, square)) return {channel, side, invalid};
  }
  lane.registration.push_back(box);
  ++changes_;
  return {channel, side, static_cast<Id>(lane.entries.size())};
}

auto Frame::push_circle(Channel channel, Side side, Circle c, OwnerRef owner, RectDomainCheck check) -> TargetIndex {
  auto const target = register_box(channel, side, bounds(c), check);
  if (!target.valid()) return target;
  auto&      lane = columns(channel, side);
  auto const i    = static_cast<Id>(lane.circle_ids.size());
  if (i / capacity == lane.circles.size()) lane.circles.emplace_back();
  lane.write(i, c);
  lane.circle_ids.push_back(target.order_index);
  lane.entries.push_back({owner, i, ShapeKind::circle});
  if (
    channel == Channel::player_shot_enemy
    && side == Side::b
    && owner.target_type == TargetType::enemy
    && owner.kind == OwnerKind::legacy_slot
  )
    next_.push_back({owner.id, c.x, c.y});
  return target;
}

auto Frame::push_line(Channel channel, Side side, Segment const& line, OwnerRef owner, RectDomainCheck check)
  -> TargetIndex {
  if (!std::isfinite(line.length) || !std::isfinite(line.u) || !std::isfinite(line.v) || line.width < 0.)
    return {channel, side, invalid};
  auto const target = register_box(channel, side, bounds(line), check);
  if (!target.valid()) return target;
  auto& lane = columns(channel, side);
  lane.entries.push_back({owner, static_cast<Id>(lane.lines.size()), ShapeKind::line});
  lane.line_ids.push_back(target.order_index);
  lane.lines.push_back(line);
  return target;
}

auto Frame::update(TargetIndex target, Circle c) -> std::expected<void, Error> {
  auto& lane = columns(target.channel, target.side);
  if (target.order_index >= lane.entries.size()) return std::unexpected(Error::invalid_target);
  auto const& e = lane.entries[target.order_index];
  if (e.shape != ShapeKind::circle || !accepts(bounds(c), bounds(c))) return std::unexpected(Error::invalid_shape);
  lane.write(e.index, c);
  ++changes_;
  return {};
}

auto Frame::update(TargetIndex target, Segment const& line) -> std::expected<void, Error> {
  auto& lane = columns(target.channel, target.side);
  if (target.order_index >= lane.entries.size()) return std::unexpected(Error::invalid_target);
  auto const& e = lane.entries[target.order_index];
  if (
    e.shape != ShapeKind::line || !std::isfinite(line.length) || line.width < 0. || !accepts(bounds(line), bounds(line))
  )
    return std::unexpected(Error::invalid_shape);
  // Segment has immutable derived fields. Replace the whole value together.
  auto const copy = line;
  auto*      dest = &lane.lines[e.index];
  std::destroy_at(dest);
  std::construct_at(dest, copy);
  ++changes_;
  return {};
}

auto Frame::build(Space const& space) -> bool {
  auto const rows = space.a.entries.size(), cols = space.b.entries.size();
  if (rows <= 4 || cols <= 4) return false;
  auto const pairs     = rows * cols;
  // Up to four links per typical footprint plus a 64-bit deduplication mask.
  auto const estimated = 4 * cols + rows * (4 + (cols + 63) / 64);
  // Contiguous circle tests need no gather. Budget two four-lane batches
  // per scattered grid operation. Mixed shapes also pay for projections.
  auto const batch     = space.a.lines.empty() && space.b.lines.empty() ? 8u : 1u;
  if (estimated >= pairs / batch) return false;
  auto&      grid  = scratch_->grid;
  auto const heads = cols * (sizeof(Box) / sizeof(Id));
  auto const links = std::ranges::min(pairs, 4 * (rows + cols));
  if (!grid.configure(pitch_, field_, std::ranges::min(heads, pairs - estimated))) {
    stats_.budget_exceeded = true;
    return false;
  }
  grid.reset();
  for (Id i = 0; i < cols; ++i) {
    if (!grid.append(space.b.box(i), links)) {
      stats_.budget_exceeded = true;
      return false;
    }
  }
  return true;
}

// Compute the old depth-first visit rank only for hits. At four levels
// the successive child subtrees contain 85, 21, 5 and 1 visits.
auto Frame::key(Space const& space, Id a, Id b) const noexcept -> Key {
  struct Rank {
    Id visit{}, depth{};
  };

  auto const rank = [&](Box box) {
    box              = clipped(box, width_, height_);
    auto const coord = [](double p, double extent) {
      auto const shifted = static_cast<float>(static_cast<float>(p) + margin);
      return static_cast<Id>(std::ranges::clamp(shifted / ((extent + 2 * margin) / 16.), 0., 15.));
    };
    auto const x = coord(box.left, width_), y = coord(box.top, height_);
    auto const diff = (x ^ coord(box.right, width_)) | (y ^ coord(box.bottom, height_));
    Rank       r;
    for (Id mask = 8, step = 85; mask > diff; mask >>= 1u, step >>= 2u) {
      auto const child = ((x & mask) ? 1u : 0u) + ((y & mask) ? 2u : 0u);
      r.visit         += 1 + child * step;
      ++r.depth;
    }
    return r;
  };
  auto const x = rank(space.a.registration[a]), y = rank(space.b.registration[b]);
  if (x.depth < y.depth) return {y.visit, 1, x.depth, a, b};
  if (y.depth < x.depth) return {x.visit, 2, y.depth, b, a};
  return {x.visit, 0, 0, a, b};
}

auto Frame::gather(Channel channel, simd::Plan const& plan, std::optional<Key> cursor) -> void {
  auto& s = *scratch_;
  s.pairs.clear();
  auto const& space = spaces_[std::to_underlying(channel)];
  auto const& a     = space.a;
  auto const& b     = space.b;
  if (a.entries.empty() || b.entries.empty()) return;
  auto const emit = [&](Id i, Id j) {
    auto const order = key(space, i, j);
    if (!cursor || order > *cursor) s.pairs.push_back({order, i, j});
  };
  auto const batch = [&](Columns const& rows, Id row, simd::Circles const& circles, std::size_t count, auto send) {
    auto const& e      = rows.entries[row];
    stats_.candidates += count;
    ++stats_.batches;
    if (e.shape == ShapeKind::circle) plan.circles(circles, rows.circle(e.index), s.hits, count);
    else if (geometry_ == Geometry::ph3sx_obb) {
      auto const& line = rows.lines[e.index];
      for (std::size_t i{}; i < count; ++i) {
        auto const [x, y] = separation(circles.x[i], circles.y[i], line);
        s.projected.x[i] = x;
        s.projected.y[i] = y;
        s.projected.r[i] = circles.r[i];
      }
      plan.circles(s.projected, {0., 0., 0.}, s.hits, count);
    } else plan.chain(circles, std::span(&rows.lines[e.index], 1), s.hits, count);
    for (std::size_t k = 0; k < s.hits.count; ++k) send(s.hits.ids[k]);
  };
  auto const direct = [&](bool reverse) {
    auto const& rows = reverse ? b : a;
    auto const& cols = reverse ? a : b;
    for (auto row: rows.line_ids) {
      auto const  query = rows.box(row);
      std::size_t n     = 0;
      auto const  flush = [&] {
        if (n)
          batch(rows, row, s.batch, n, [&](Id k) {
            auto const col = s.indices[k];
            if (reverse) emit(col, row);
            else emit(row, col);
          });
        n = 0;
      };
      for (Id j = 0; j < cols.circle_ids.size(); ++j) {
        auto const c = cols.circle(j);
        if (!overlap(query, padded(bounds(c)))) continue;
        s.indices[n] = cols.circle_ids[j];
        s.batch.x[n] = c.x;
        s.batch.y[n] = c.y;
        s.batch.r[n] = c.r;
        if (++n == capacity) flush();
      }
      flush();
    }
  };
  stats_.indexed = build(space);
  if (!stats_.indexed) {
    auto const  reverse = b.circle_ids.size() < a.circle_ids.size();
    auto const& rows    = reverse ? b : a;
    auto const& cols    = reverse ? a : b;
    for (auto row: rows.circle_ids) {
      for (std::size_t base = 0; base < cols.circle_ids.size(); base += capacity) {
        auto const count = std::ranges::min(capacity, cols.circle_ids.size() - base);
        batch(rows, row, cols.circles[base / capacity], count, [&](Id k) {
          auto const col = cols.circle_ids[base + k];
          if (reverse) emit(col, row);
          else emit(row, col);
        });
      }
    }
    direct(false);
    direct(true);
    if (geometry_ == Geometry::ph3sx_obb)
      for (auto i: a.line_ids)
        for (auto j: b.line_ids) {
          if (!overlap(a.box(i), b.box(j))) continue;
          ++stats_.candidates;
          if (intersect(a.lines[a.entries[i].index], b.lines[b.entries[j].index], geometry_)) emit(i, j);
        }
  } else {
    for (Id i = 0; i < a.entries.size(); ++i) {
      auto const& row        = a.entries[i];
      auto const  candidates = s.grid.query(a.box(i));
      std::size_t n          = 0;
      auto const  flush      = [&] {
        if (n) batch(a, i, s.batch, n, [&](Id k) { emit(i, s.indices[k]); });
        n = 0;
      };
      for (auto j: candidates) {
        auto const& e = b.entries[j];
        if (e.shape == ShapeKind::line) {
          ++stats_.candidates;
          if (row.shape == ShapeKind::circle ? intersect(a.circle(row.index), b.lines[e.index], geometry_)
                                             : intersect(a.lines[row.index], b.lines[e.index], geometry_)) emit(i, j);
          continue;
        }
        auto const c = b.circle(e.index);
        s.indices[n] = j;
        s.batch.x[n] = c.x;
        s.batch.y[n] = c.y;
        s.batch.r[n] = c.r;
        if (++n == capacity) flush();
      }
      flush();
    }
  }
  std::ranges::sort(s.pairs, {}, &Pair::key);
}
}  // namespace engine::collision
