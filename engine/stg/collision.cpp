module dnc.engine.stg.actor;
import std;

namespace engine::stg {
auto IntersectionSpace::flip_points() -> void {
  frame_.flip_points();
  points_.clear();
  auto const pixel = [](double value) {
    if (!std::isfinite(value) || value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max())
      return std::numeric_limits<int>::min();
    return static_cast<int>(value);
  };
  for (auto p: frame_.enemy_points()) {
    if (p.id != ~0u) points_.push_back({static_cast<int>(p.id), pixel(p.x), pixel(p.y), p.generation});
  }
}

auto IntersectionSpace::visible(HitCircle c) const -> bool {
  auto const box = collision::clipped(collision::bounds(c), width_, height_);
  return box.left != box.right && box.top != box.bottom;
}

auto IntersectionSpace::is_intersected(HitShapes const& a, HitShapes const& b, collision::Geometry mode) -> bool {
  for (auto c: a.circles) {
    for (auto d: b.circles)
      if (collision::intersect(c, d, mode)) return true;
    for (auto const& l: b.lines)
      if (collision::intersect(c, l, mode)) return true;
  }
  for (auto const& l: a.lines)
    for (auto c: b.circles)
      if (collision::intersect(c, l, mode)) return true;
  if (mode == collision::Geometry::ph3sx_obb)
    for (auto const& l: a.lines)
      for (auto const& r: b.lines)
        if (collision::intersect(l, r, mode)) return true;
  return false;
}
}  // namespace engine::stg
