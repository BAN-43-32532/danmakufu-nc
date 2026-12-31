module dnc.engine.session.dx;
import std;
import dnc.engine.core.math;
import dnc.engine.core.type;
import dnc.engine.sim.ecs;
import dnc.engine.script.vm;
import dnc.engine.session.render_session;

namespace ranges = std::ranges;

namespace engine::dx {
namespace {
auto unpack(ScriptValue const& input) -> std::optional<math::Mat4> {
  math::Mat4 matrix{};
  auto       length = input.length_as_array();
  if (length != 16 && length != 4) return {};
  for (unsigned i{}; i < 4; ++i) {
    auto row = length == 4 ? input.index_as_array(i) : input;
    if (row.length_as_array() != length) return {};
    for (unsigned j{}; j < 4; ++j)
      matrix.m[i][j] = static_cast<float>(row.index_as_array(length == 4 ? j : i * 4 + j).as_real());
  }
  return matrix;
}

auto flatten(math::Mat4 const& matrix) -> std::vector<double> {
  std::vector<double> values;
  values.reserve(16);
  for (auto const& row: matrix.m) values.append_range(row);
  return values;
}

auto triplet(ScriptValue const& value) -> std::optional<math::Vec3> {
  if (value.length_as_array() != 3) return {};
  auto get = [&](unsigned i) { return static_cast<float>(value.index_as_array(i).as_real()); };
  return math::Vec3{get(0), get(1), get(2)};
}

struct Reduction {
  math::Mat4 inverse{math::identity()};
  double     determinant{1};
};

// Partial pivoting gives both the determinant and inverse in a single elimination.
auto reduce(math::Mat4 matrix) -> Reduction {
  Reduction out{};
  auto&     a{matrix.m};
  auto&     b{out.inverse.m};
  for (unsigned k{}; k < 4; ++k) {
    auto pivot{k};
    for (auto i{k + 1}; i < 4; ++i)
      if (std::abs(a[i][k]) > std::abs(a[pivot][k])) pivot = i;
    if (a[pivot][k] == 0) return {.determinant = 0};
    if (pivot != k) {
      ranges::swap(a[k], a[pivot]);
      ranges::swap(b[k], b[pivot]);
      out.determinant = -out.determinant;
    }
    auto const factor{a[k][k]};
    out.determinant *= factor;
    for (unsigned j{}; j < 4; ++j) {
      a[k][j] /= factor;
      b[k][j] /= factor;
    }
    for (unsigned i{}; i < 4; ++i) {
      if (i == k) continue;
      auto const scale{a[i][k]};
      for (unsigned j{}; j < 4; ++j) {
        a[i][j] -= scale * a[k][j];
        b[i][j] -= scale * b[k][j];
      }
    }
  }
  return out;
}

using collision::Point;
using polygon_points = std::vector<Point>;

constexpr auto coord(double x) -> float { return static_cast<float>(x); }

constexpr auto xy(double x, double y) -> Point { return {coord(x), coord(y)}; }

constexpr auto norm_sq(float x, float y) -> float { return x * x + y * y; }

auto polygon(DxScript& host, ScriptValue const& points) -> polygon_points {
  polygon_points result;
  auto const     invalid = [&] {
    host.report_script_error(L"Expected an array of two-coordinate points");
    return polygon_points{};
  };
  auto const* type = points.get_type();
  if (!type || !type->get_element()) return invalid();
  auto const count{points.length_as_array()};
  result.reserve(count);
  for (unsigned i{}; i < count; ++i) {
    auto p{points.index_as_array(i)};
    if (!type->get_element()->get_element() || p.length_as_array() != 2) return invalid();
    result.push_back(xy(p.index_as_array(0).as_real(), p.index_as_array(1).as_real()));
  }
  return result;
}

struct Regular {
  Point center;
  float radius;
  int   sides;
  float angle;

  auto valid() const -> bool { return sides >= 3 && sides <= limit::max_polygon_sides; }

  auto contains(Point p) const -> bool {
    if (!valid()) return false;
    auto const c = std::cos(static_cast<double>(angle)), s = std::sin(static_cast<double>(angle));
    auto const x = static_cast<double>(p.x) - center.x, y = static_cast<double>(p.y) - center.y;
    auto const dx = coord(x * c + y * s), dy = coord(y * c - x * s), dist = std::hypot(dy, dx);
    if (dist > radius) return false;
    auto const half    = coord(std::numbers::pi / sides);
    auto const apothem = static_cast<double>(radius * std::cos(half));
    if (dist <= apothem) return true;
    auto theta = static_cast<double>(std::atan2(dy, dx));
    if (theta < 0) theta += 2 * std::numbers::pi;
    return dist <= apothem / std::cos(std::fmod(theta, 2 * half) - half);
  }

  auto each(auto&& test) const -> bool {
    if (!valid()) return false;
    auto       theta = angle;
    auto const step  = coord(2 * std::numbers::pi / sides);
    for (int i{}; i < sides; ++i, theta += step)
      if (test(Point{center.x + radius * std::cos(theta), center.y + radius * std::sin(theta)})) return true;
    return false;
  }

  auto vertices() const -> polygon_points {
    polygon_points result;
    if (valid()) result.reserve(static_cast<std::size_t>(sides));
    each([&](Point p) {
      result.push_back(p);
      return false;
    });
    return result;
  }
};

auto regular(double x, double y, double r, int sides, double degrees) -> Regular {
  return {xy(x, y), coord(r), sides, coord(degrees * std::numbers::pi / 180.)};
}

auto line_polygon(collision::Segment const& line, collision::polygon_view other) -> bool {
  if (std::abs(coord(line.width)) > 1) return collision::intersect(collision::corners(line), other);
  return collision::intersect(std::array{xy(line.x, line.y), xy(line.u, line.v)}, other);
}

auto crosses(Point a, Point b, Point p, float r) -> bool {
  auto const x = b.x - a.x, y = b.y - a.y, len = norm_sq(x, y);
  if (len == 0) return false;
  auto const t = ranges::clamp((x * (p.x - a.x) + y * (p.y - a.y)) / len, 0.f, 1.f);
  return norm_sq(a.x + x * t - p.x, a.y + y * t - p.y) <= r * r;
}

auto edges(collision::polygon_view vertices, auto test) -> bool {
  if (vertices.size() < 2) return false;
  auto a{vertices.back()};
  for (auto b: vertices) {
    if (test(a, b)) return true;
    a = b;
  }
  return false;
}

auto ellipse(Point a, Point b, Point center, float rx, float ry) -> bool {
  auto const x = a.x - center.x, y = a.y - center.y, dx = (b.x - center.x) - x, dy = (b.y - center.y) - y;
  auto const ix = 1.f / (rx * rx), iy = 1.f / (ry * ry);
  auto const u = dx * dx * ix + dy * dy * iy, v = 2 * x * dx * ix + 2 * y * dy * iy, w = x * x * ix + y * y * iy - 1;
  auto const det   = v * v - 4 * u * w;
  auto const valid = [](float t) { return t >= 0 && t <= 1; };
  if (det == 0) return valid(-v / (2 * u));
  if (!(det > 0)) return false;
  auto const inv = 1.f / (2 * u), root = std::sqrt(det);
  return valid((-v + root) * inv) || valid((-v - root) * inv);
}
}  // namespace

auto DxScript::SetFullscreenDisplayMatrix(ScriptValue const& mat) -> void {
  auto matrix = unpack(mat);
  if (!matrix) return report_script_error(script::to_script_text("Expected a 4x4 matrix"));
  if (auto* host = ports_.services.graphics) host->display_transform = *matrix;
}

auto DxScript::SetWindowedDisplayMatrix(ScriptValue const& mat) -> void {
  auto matrix = unpack(mat);
  if (!matrix) return report_script_error(script::to_script_text("Expected a 4x4 matrix"));
  if (auto* host = ports_.services.graphics) host->windowed_transform = *matrix;
}

auto DxScript::MatrixAdd(ScriptValue const& left, ScriptValue const& right) -> std::vector<double> {
  auto a{unpack(left)}, b{unpack(right)};
  if (!a || !b) {
    report_script_error(script::to_script_text("Expected a 4x4 matrix"));
    return {};
  }
  for (unsigned i{}; i < 4; ++i)
    for (unsigned j{}; j < 4; ++j) a->m[i][j] += b->m[i][j];
  return flatten(*a);
}

auto DxScript::MatrixSubtract(ScriptValue const& left, ScriptValue const& right) -> std::vector<double> {
  auto a{unpack(left)}, b{unpack(right)};
  if (!a || !b) {
    report_script_error(script::to_script_text("Expected a 4x4 matrix"));
    return {};
  }
  for (unsigned i{}; i < 4; ++i)
    for (unsigned j{}; j < 4; ++j) a->m[i][j] -= b->m[i][j];
  return flatten(*a);
}

auto DxScript::MatrixMultiply(ScriptValue const& left, ScriptValue const& right) -> std::vector<double> {
  auto a{unpack(left)}, b{unpack(right)};
  if (!a || !b) {
    report_script_error(script::to_script_text("Expected a 4x4 matrix"));
    return {};
  }
  return flatten(math::mul(*a, *b));
}

auto DxScript::MatrixDivide(ScriptValue const& left, ScriptValue const& right) -> std::vector<double> {
  auto a{unpack(left)}, b{unpack(right)};
  if (!a || !b) {
    report_script_error(script::to_script_text("Expected a 4x4 matrix"));
    return {};
  }
  auto const result{reduce(*b)};
  if (result.determinant != 0) b = result.inverse;
  return flatten(math::mul(*a, *b));
}

auto DxScript::MatrixIdentity() -> std::vector<double> { return flatten(math::identity()); }

auto DxScript::MatrixInverse(ScriptValue const& matrix) -> std::vector<double> {
  auto const m{unpack(matrix)};
  if (!m) {
    report_script_error(script::to_script_text("Expected a 4x4 matrix"));
    return {};
  }
  auto const result{reduce(*m)};
  return flatten(result.determinant != 0. ? result.inverse : *m);
}

auto DxScript::MatrixDeterminant(ScriptValue const& matrix) -> double {
  auto const m{unpack(matrix)};
  if (!m) {
    report_script_error(script::to_script_text("Expected a 4x4 matrix"));
    return {};
  }
  return reduce(*m).determinant;
}

auto DxScript::MatrixTranspose(ScriptValue const& matrix) -> std::vector<double> {
  auto const m{unpack(matrix)};
  if (!m) {
    report_script_error(script::to_script_text("Expected a 4x4 matrix"));
    return {};
  }
  return flatten(math::transpose(*m));
}

auto DxScript::MatrixRotate(ScriptValue const& matrix, double x, double y, double z) -> std::vector<double> {
  auto const m{unpack(matrix)};
  if (!m) {
    report_script_error(script::to_script_text("Expected a 4x4 matrix"));
    return {};
  }
  auto const rotation{math::mul(
    math::mul(math::rotation_z(math::to_radians(z)), math::rotation_x(math::to_radians(x))),
    math::rotation_y(math::to_radians(y))
  )};
  return flatten(math::mul(*m, rotation));
}

auto DxScript::MatrixTransformVector(ScriptValue const& vector, ScriptValue const& matrix) -> std::vector<double> {
  auto const m{unpack(matrix)};
  if (!m) {
    report_script_error(script::to_script_text("Expected a 4x4 matrix"));
    return {};
  }
  auto const point{triplet(vector)};
  if (!point) return {};
  auto const v{math::mul(math::Vec4{point->x, point->y, point->z, 1}, *m)};
  return {v.x, v.y, v.z, v.w};
}

auto DxScript::MatrixLookAtLH(ScriptValue const& eye, ScriptValue const& target, ScriptValue const& up)
  -> std::vector<double> {
  auto const a{triplet(eye)}, b{triplet(target)}, c{triplet(up)};
  if (!a || !b || !c) return {};
  return flatten(math::look_at_lh(*a, *b, *c));
}

auto DxScript::MatrixLookAtRH(ScriptValue const& eye, ScriptValue const& target, ScriptValue const& up)
  -> std::vector<double> {
  auto const a{triplet(eye)}, b{triplet(target)}, c{triplet(up)};
  if (!a || !b || !c) return {};
  return flatten(math::look_at_lh(*a, *a + (*a - *b), *c));
}

auto DxScript::GetCameraViewMatrix() -> std::vector<double> {
  auto const* camera{ports_.services.camera};
  return flatten(camera ? camera->view() : math::identity());
}

auto DxScript::GetCameraProjectionMatrix() -> std::vector<double> {
  auto const* camera{ports_.services.camera};
  return flatten(camera ? camera->mat_projection_ : math::identity());
}

auto DxScript::GetCameraViewProjectionMatrix() -> std::vector<double> {
  auto const* camera{ports_.services.camera};
  return flatten(camera ? math::mul(camera->view(), camera->mat_projection_) : math::identity());
}

auto DxScript::IsIntersected_Circle_Circle(double a_x, double a_y, double a_r, double b_x, double b_y, double b_r)
  -> bool {
  return collision::intersect(
    collision::Circle{a_x, a_y, a_r}, collision::Circle{b_x, b_y, b_r}, collision::Geometry::ph3sx_obb
  );
}

auto DxScript::IsIntersected_Circle_Ellipse(
  double a_x,
  double a_y,
  double a_r,
  double b_x,
  double b_y,
  double b_rx,
  double b_ry
) -> bool {
  auto const a = xy(a_x, a_y), b = xy(b_x, b_y);
  auto const r = coord(a_r), rx = coord(b_rx), ry = coord(b_ry), ix = 1.f / (rx * rx), iy = 1.f / (ry * ry);
  auto const dx = b.x - a.x, dy = b.y - a.y, dd = norm_sq(dx, dy);
  auto const inside = [&](float x, float y) { return x * x * ix + y * y * iy <= 1; };
  if (dd <= r * r || inside(dx, dy)) return true;
  auto const d = std::sqrt(dd);
  if (std::abs(rx - ry) < .1) return d <= r + rx;
  auto const u = dx / d, v = dy / d;
  return norm_sq(b.x - rx * u - a.x, b.y - ry * v - a.y) <= r * r || inside(a.x + r * u - b.x, a.y + r * v - b.y);
}

auto DxScript::IsIntersected_Circle_Polygon(double a_x, double a_y, double a_r, ScriptValue const& b_points) -> bool {
  auto const vertices = polygon(*this, b_points);
  auto const p        = xy(a_x, a_y);
  return collision::contains(vertices, p)
      || edges(vertices, [&](Point a, Point b) { return crosses(a, b, p, coord(a_r)); });
}

auto DxScript::IsIntersected_Circle_RegularPolygon(
  double a_x,
  double a_y,
  double a_r,
  double b_x,
  double b_y,
  double b_r,
  int    b_sides,
  double b_angle
) -> bool {
  auto const shape  = regular(b_x, b_y, b_r, b_sides, b_angle);
  auto const center = xy(a_x, a_y);
  auto const r      = coord(a_r);
  if (r <= 1) return shape.contains(center);
  return shape.each([&](Point p) {
    auto const dx = p.x - center.x, dy = p.y - center.y, d = std::hypot(dx, dy);
    return d <= r || shape.contains({center.x + r * (dx / d), center.y + r * (dy / d)});
  });
}

auto DxScript::IsIntersected_Line_Circle(
  double a_x1,
  double a_y1,
  double a_x2,
  double a_y2,
  double,
  double b_x,
  double b_y,
  double b_r
) -> bool {
  return crosses(xy(a_x1, a_y1), xy(a_x2, a_y2), xy(b_x, b_y), coord(b_r));
}

auto DxScript::IsIntersected_Line_Ellipse(
  double a_x1,
  double a_y1,
  double a_x2,
  double a_y2,
  double,
  double b_x,
  double b_y,
  double b_rx,
  double b_ry
) -> bool {
  return ellipse(xy(a_x1, a_y1), xy(a_x2, a_y2), xy(b_x, b_y), coord(b_rx), coord(b_ry));
}

auto DxScript::IsIntersected_Line_Line(
  double a_x1,
  double a_y1,
  double a_x2,
  double a_y2,
  double a_w,
  double b_x1,
  double b_y1,
  double b_x2,
  double b_y2,
  double b_w
) -> bool {
  return collision::intersect(
    collision::Segment{
      {a_x1, a_y1},
      {a_x2, a_y2},
      a_w
  },
    collision::Segment{{b_x1, b_y1}, {b_x2, b_y2}, b_w},
    collision::Geometry::ph3sx_obb
  );
}

auto DxScript::IsIntersected_Line_Polygon(
  double             a_x1,
  double             a_y1,
  double             a_x2,
  double             a_y2,
  double             a_w,
  ScriptValue const& b_points
) -> bool {
  return line_polygon(
    collision::Segment{
      {a_x1, a_y1},
      {a_x2, a_y2},
      a_w
  },
    polygon(*this, b_points)
  );
}

auto DxScript::IsIntersected_Line_RegularPolygon(
  double a_x1,
  double a_y1,
  double a_x2,
  double a_y2,
  double a_w,
  double b_x,
  double b_y,
  double b_r,
  int    b_sides,
  double b_angle
) -> bool {
  return line_polygon(
    collision::Segment{
      {a_x1, a_y1},
      {a_x2, a_y2},
      a_w
  },
    regular(b_x, b_y, b_r, b_sides, b_angle).vertices()
  );
}

auto DxScript::IsIntersected_Point_Line(
  double a_x,
  double a_y,
  double b_x1,
  double b_y1,
  double b_x2,
  double b_y2,
  double b_w
) -> bool {
  auto const p = xy(a_x, a_y);
  if (std::abs(coord(b_w)) > 1)
    return collision::contains(
      collision::corners(
        collision::Segment{
          {b_x1, b_y1},
          {b_x2, b_y2},
          b_w
    }
      ),
      p
    );
  auto const start = xy(b_x1, b_y1), end = xy(b_x2, b_y2);
  auto const x = end.x - start.x, y = end.y - start.y, u = p.x - start.x, v = p.y - start.y;
  auto const len = std::hypot(x, y), inv = 1.f / len, along = (x * u + y * v) * inv;
  return along >= 0 && along <= len && std::abs((x * v - y * u) * inv) <= 2;
}

auto DxScript::IsIntersected_Point_Polygon(double a_x, double a_y, ScriptValue const& b_points) -> bool {
  return collision::contains(polygon(*this, b_points), xy(a_x, a_y));
}

auto DxScript::IsIntersected_Point_RegularPolygon(
  double a_x,
  double a_y,
  double b_x,
  double b_y,
  double b_r,
  int    b_sides,
  double b_angle
) -> bool {
  return regular(b_x, b_y, b_r, b_sides, b_angle).contains(xy(a_x, a_y));
}

auto
DxScript::IsIntersected_Polygon_Ellipse(ScriptValue const& a_points, double b_x, double b_y, double b_rx, double b_ry)
  -> bool {
  auto const vertices = polygon(*this, a_points);
  auto const p        = xy(b_x, b_y);
  return collision::contains(vertices, p)
      || edges(vertices, [&](Point a, Point b) { return ellipse(a, b, p, coord(b_rx), coord(b_ry)); });
}

auto DxScript::IsIntersected_Polygon_Polygon(ScriptValue const& a_points, ScriptValue const& b_points) -> bool {
  auto const first = polygon(*this, a_points);
  return collision::intersect(first, polygon(*this, b_points));
}

auto DxScript::IsIntersected_Polygon_RegularPolygon(
  ScriptValue const& a_points,
  double             b_x,
  double             b_y,
  double             b_r,
  int                b_sides,
  double             b_angle
) -> bool {
  return collision::intersect(polygon(*this, a_points), regular(b_x, b_y, b_r, b_sides, b_angle).vertices());
}
}  // namespace engine::dx
