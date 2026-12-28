module dnc.engine.session.dx;
import std;
import dnc.engine.core.math;
import dnc.engine.script.vm;
import dnc.engine.session.render_session;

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
      std::ranges::swap(a[k], a[pivot]);
      std::ranges::swap(b[k], b[pivot]);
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

struct Point {
  double x{}, y{};
};

using Polygon = std::vector<Point>;

auto polygon(ScriptValue const& points) -> Polygon {
  Polygon    result;
  auto const count{points.length_as_array()};
  for (unsigned i{}; i < count; ++i) {
    auto point{points.index_as_array(i)};
    if (point.length_as_array() != 2) return {};
    result.push_back({point.index_as_array(0).as_real(), point.index_as_array(1).as_real()});
  }
  return result;
}

auto regular(double x, double y, double radius, int sides, double angle) -> Polygon {
  if (sides < 3 || sides > 65536) return {};
  Polygon result;
  result.reserve(sides);
  for (int i{}; i < sides; ++i) {
    auto const theta{math::to_radians(angle + 360. * i / sides)};
    result.push_back({x + radius * std::cos(theta), y + radius * std::sin(theta)});
  }
  return result;
}

auto line(Point a, Point b, double width) -> Polygon {
  auto const dx{b.x - a.x}, dy{b.y - a.y}, length{std::hypot(dx, dy)};
  if (!length || std::abs(width) <= 1) return {a, b};
  auto const x{dy * width / (2 * length)}, y{-dx * width / (2 * length)};
  return {
    {a.x + x, a.y + y},
    {b.x + x, b.y + y},
    {b.x - x, b.y - y},
    {a.x - x, a.y - y}
  };
}

auto side(Point a, Point b, Point p) -> double { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x); }

auto distance_sq(Point a, Point b, Point p) -> double {
  auto const dx{b.x - a.x}, dy{b.y - a.y};
  auto const length{dx * dx + dy * dy};
  auto const t{length ? std::ranges::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0., 1.) : 0.};
  auto const x{p.x - a.x - t * dx}, y{p.y - a.y - t * dy};
  return x * x + y * y;
}

auto edges(Polygon const& vertices, auto test) -> bool {
  if (vertices.size() < 2) return false;
  auto a{vertices.back()};
  for (auto b: vertices) {
    if (test(a, b)) return true;
    a = b;
  }
  return false;
}

auto contains_point(Polygon const& vertices, Point p) -> bool {
  bool       inside{};
  auto const boundary{edges(vertices, [&](Point a, Point b) {
    if (distance_sq(a, b, p) <= 1e-18) return true;
    if ((a.y > p.y) != (b.y > p.y) && (side(a, b, p) > 0) == (b.y > a.y)) inside = !inside;
    return false;
  })};
  return boundary || inside;
}

auto intersects(Polygon const& first, Polygon const& second) -> bool {
  if (first.empty() || second.empty()) return false;
  if (contains_point(first, second.front()) || contains_point(second, first.front())) return true;
  return edges(first, [&](Point a, Point b) {
    return edges(second, [&](Point c, Point d) {
      if (side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0) return true;
      return distance_sq(a, b, c) <= 1e-18 || distance_sq(c, d, a) <= 1e-18;
    });
  });
}

auto disk(Polygon const& vertices, Point p, double radius) -> bool {
  return contains_point(vertices, p)
      || edges(vertices, [&](Point a, Point b) { return distance_sq(a, b, p) <= radius * radius; });
}

auto ellipse(Polygon vertices, Point center, double rx, double ry) -> bool {
  if (!rx || !ry) return false;
  for (auto& p: vertices) p = {(p.x - center.x) / rx, (p.y - center.y) / ry};
  return disk(vertices, {}, 1);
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
  return flatten(result.determinant ? result.inverse : *m);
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
  return std::hypot(a_x - b_x, a_y - b_y) <= a_r + b_r;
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
  if (!b_rx || !b_ry) return false;
  auto const x{std::abs(a_x - b_x)}, y{std::abs(a_y - b_y)};
  auto const u{b_rx * b_rx}, v{b_ry * b_ry};
  if (x * x / u + y * y / v <= 1) return true;
  // The closest point on the ellipse satisfies a monotone scalar equation.
  double lo{}, hi{std::hypot(x * b_rx, y * b_ry)};
  for (int i{}; i < 56; ++i) {
    auto const t{std::midpoint(lo, hi)};
    if (std::hypot(x * b_rx / (u + t), y * b_ry / (v + t)) > 1) lo = t;
    else hi = t;
  }
  return std::hypot(x * hi / (u + hi), y * hi / (v + hi)) <= a_r + 1e-12;
}

auto DxScript::IsIntersected_Circle_Polygon(double a_x, double a_y, double a_r, ScriptValue const& b_points) -> bool {
  return disk(polygon(b_points), {a_x, a_y}, a_r);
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
  return disk(regular(b_x, b_y, b_r, b_sides, b_angle), {a_x, a_y}, a_r);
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
  // This overload uses the center line, as in DxIntersect::Line_Circle.
  return distance_sq({a_x1, a_y1}, {a_x2, a_y2}, {b_x, b_y}) <= b_r * b_r;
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
  return ellipse(
    Polygon{
      {a_x1, a_y1},
      {a_x2, a_y2}
  },
    {b_x, b_y},
    b_rx,
    b_ry
  );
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
  return intersects(line({a_x1, a_y1}, {a_x2, a_y2}, a_w), line({b_x1, b_y1}, {b_x2, b_y2}, b_w));
}

auto DxScript::IsIntersected_Line_Polygon(
  double             a_x1,
  double             a_y1,
  double             a_x2,
  double             a_y2,
  double             a_w,
  ScriptValue const& b_points
) -> bool {
  return intersects(line({a_x1, a_y1}, {a_x2, a_y2}, a_w), polygon(b_points));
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
  return intersects(line({a_x1, a_y1}, {a_x2, a_y2}, a_w), regular(b_x, b_y, b_r, b_sides, b_angle));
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
  return contains_point(line({b_x1, b_y1}, {b_x2, b_y2}, b_w), {a_x, a_y});
}

auto DxScript::IsIntersected_Point_Polygon(double a_x, double a_y, ScriptValue const& b_points) -> bool {
  return contains_point(polygon(b_points), {a_x, a_y});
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
  return contains_point(regular(b_x, b_y, b_r, b_sides, b_angle), {a_x, a_y});
}

auto
DxScript::IsIntersected_Polygon_Ellipse(ScriptValue const& a_points, double b_x, double b_y, double b_rx, double b_ry)
  -> bool {
  return ellipse(polygon(a_points), {b_x, b_y}, b_rx, b_ry);
}

auto DxScript::IsIntersected_Polygon_Polygon(ScriptValue const& a_points, ScriptValue const& b_points) -> bool {
  return intersects(polygon(a_points), polygon(b_points));
}

auto DxScript::IsIntersected_Polygon_RegularPolygon(
  ScriptValue const& a_points,
  double             b_x,
  double             b_y,
  double             b_r,
  int                b_sides,
  double             b_angle
) -> bool {
  return intersects(polygon(a_points), regular(b_x, b_y, b_r, b_sides, b_angle));
}
}  // namespace engine::dx
