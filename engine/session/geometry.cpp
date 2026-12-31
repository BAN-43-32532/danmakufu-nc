module dnc.engine.session.render_session;
import std;
import dnc.engine.core.math;
import dnc.engine.session.render_type;

namespace ranges = std::ranges;

namespace engine::session {
namespace {
using math::Mat4;
using math::mul;
using math::Vec2;
using math::Vec3;
using math::Vec4;

// Odd viewports use integer centers before any floating point operations.
constexpr auto half(int extent) noexcept -> int { return extent / 2; }

auto radians(double degrees) noexcept -> float {
  return static_cast<float>(degrees * (std::numbers::pi_v<float> / 180.f));
}

auto camera_angle(double degrees) -> float { return static_cast<float>(degrees * std::numbers::pi / 180); }

auto rotate(Vec3 angle) -> Mat4 {
  return mul(
    mul(math::rotation_z(radians(angle.z)), math::rotation_x(radians(angle.x))), math::rotation_y(radians(angle.y))
  );
}

auto perspective(float angle, float aspect, float near_z, float far_z) -> Mat4 {
  return math::perspective_from_scale_lh(1.f / std::tan(angle * .5f), aspect, near_z, far_z);
}

auto project_point(Vec3 p, Mat4 const& matrix) -> Vec3 {
  auto v = mul(Vec4{p.x, p.y, p.z, 1}, matrix);
  if (v.w == 0 || !std::isfinite(v.w)) return {};
  return {v.x / v.w, v.y / v.w, v.z / v.w};
}

auto orientation(Vec3 angles) -> Mat4 {
  auto [yaw, pitch, roll] = angles;
  float cy = std::cos(yaw / 2), sy = std::sin(yaw / 2), cx = std::cos(pitch / 2), sx = std::sin(pitch / 2),
        cz = std::cos(roll / 2), sz = std::sin(roll / 2);
  Vec4  q = {
    cy * sx * cz + sy * cx * sz, sy * cx * cz - cy * sx * sz, cy * cx * sz - sy * sx * cz, cy * cx * cz + sy * sx * sz
  };

  auto [x, y, z, w] = q;
  return {
    {{{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0},
      {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0},
      {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0},
      {0, 0, 0, 1}}}
  };
}

auto hermite(Vec3 p, Vec3 v, Vec3 q, Vec3 w, float t) -> Vec3 {
  float b = t * t, c = b * t;
  return p * (2 * c - 3 * b + 1) + v * (c - 2 * b + t) + q * (3 * b - 2 * c) + w * (c - b);
}
}  // namespace

auto Camera3D::reset() noexcept -> void {
  auto       projection = mat_projection_;
  auto       dimensions = screen;
  auto const profile{sx};
  *this           = {};
  mat_projection_ = projection;
  screen          = dimensions;
  sx              = profile;
}

auto Camera3D::position() const -> Vec3 {
  if (look_at_mode) return pos_;
  auto azimuth = radians(angle_azimuth_), elevation = radians(angle_elevation_);
  return {
    pos_.x + radius_ * std::cos(elevation) * std::cos(azimuth),
    pos_.y + radius_ * std::sin(elevation),
    pos_.z + radius_ * std::cos(elevation) * std::sin(azimuth)
  };
}

auto Camera3D::view() const -> Mat4 {
  auto eye = position();
  auto yaw = camera_angle(yaw_), pitch = camera_angle(pitch_);
  auto up = project_point({0, 1, 0}, orientation({yaw, pitch, camera_angle(roll_)}));
  auto direction{look_at_mode ? look_at - eye : pos_ - eye};
  if (direction == Vec3{}) {
    // Preserve the orbit direction even when the eye reaches the focus.
    auto unit{*this};
    unit.pos_    = {};
    unit.radius_ = 1;
    direction    = look_at_mode ? Vec3{0, 0, 1} : Vec3{} - unit.position();
  }
  if (!look_at_mode) direction = project_point(direction, orientation({yaw, pitch, 0}));
  if (math::cross(up, direction) == Vec3{}) up = direction.x == 0 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
  return math::look_at_lh(eye, eye + direction, up);
}

auto Camera3D::set_projection(float width, float height, float near_z, float far_z) -> void {
  auto valid = [](float n) { return n > 0 && static_cast<double>(n) <= std::numeric_limits<int>::max(); };
  if (!valid(width) || !valid(height) || near_z == far_z || !std::isfinite(near_z) || !std::isfinite(far_z)) return;
  screen          = {static_cast<int>(width), static_cast<int>(height)};
  mat_projection_ = perspective(radians(45), width / height, near_z, far_z);
  clip_near_      = near_z;
  clip_far_       = far_z;
}

auto Camera3D::project(Vec3 pos) const -> Vec2 { return world_to_screen(pos, screen, view(), mat_projection_, sx); }

auto Camera3D::world_to_screen(Vec3 pos, Extent screen, Mat4 const& view, Mat4 const& projection, bool sx) -> Vec2 {
  auto v = mul(Vec4{pos.x, pos.y, pos.z, 1}, mul(view, projection));
  if (!sx && v.w > 0) {
    v.x = static_cast<float>(half(screen.width)) + (v.x / v.w) * static_cast<float>(screen.width) / 2;
    v.y = static_cast<float>(half(screen.height)) - (v.y / v.w) * static_cast<float>(screen.height) / 2;
  }
  return {v.x, v.y};
}

auto Camera2D::reset(Extent size, std::optional<Vec2> focus) -> void {
  pos_     = focus.value_or(Vec2{static_cast<float>(half(size.width)), static_cast<float>(half(size.height))});
  ratio_x_ = ratio_y_ = 1;
  angle_z_            = 0;
  clip                = {0, 0, size.width, size.height};
}

auto Camera2D::left_top(Vec2 focus, double ratio_x, double ratio_y, Viewport clip, bool subpixel) -> Vec2 {
  auto axis = [subpixel](float point, std::array<int, 2> bounds, double ratio) {
    auto [start, extent] = bounds;
    auto const center    = static_cast<double>(start) + half(extent);
    auto const delta     = subpixel ? static_cast<double>(point - static_cast<float>(center))
                                    : std::trunc(static_cast<double>(point - static_cast<float>(center)));
    if (!std::isfinite(delta) || !std::isfinite(ratio)) return 0.f;
    auto result = static_cast<float>(center - delta * ratio);
    return static_cast<float>(result - (half(extent)) * ratio);
  };
  return {axis(focus.x, {clip.x, clip.width}, ratio_x), axis(focus.y, {clip.y, clip.height}, ratio_y)};
}

auto Camera2D::matrix(bool subpixel) const -> Mat4 {
  auto p = origin(subpixel);
  if (sx) {
    auto const x = pos_.x - p.x, y = pos_.y - p.y;
    auto const c = std::cos(radians(angle_z_)), sine = std::sin(radians(angle_z_));
    auto       result = math::identity();
    result.m[0][0]    = c * static_cast<float>(ratio_x_);
    result.m[0][1]    = -sine;
    result.m[1][0]    = sine;
    result.m[1][1]    = c * static_cast<float>(ratio_y_);
    result.m[3][0]    = -c * x - sine * y + x + p.x;
    result.m[3][1]    = sine * x - c * y + y + p.y;
    return result;
  }
  auto scale = math::scale(static_cast<float>(ratio_x_), static_cast<float>(ratio_y_), 1);
  auto angle = math::identity();
  if (angle_z_ != 0) {
    auto first  = math::translation(-pos_.x + p.x, -pos_.y + p.y, 0);
    auto second = math::translation(pos_.x - p.x, pos_.y - p.y, 0);
    auto rot    = mul(mul(math::rotation_z(radians(angle_z_)), math::rotation_x(0)), math::rotation_y(0));
    angle       = mul(mul(first, rot), second);
  }
  return mul(mul(mul(math::identity(), scale), angle), math::translation(p.x, p.y, 0));
}

auto Transform3D::changed() const noexcept -> bool {
  return position_ != Vec3{} || angle_ != Vec3{} || scale_ != Vec3{1, 1, 1};
}

auto Transform3D::local(Mat4 const* billboard) const -> Mat4 {
  auto mat = math::identity();
  if (scale_ != Vec3{1, 1, 1}) mat = mul(mat, math::scale(scale_.x, scale_.y, scale_.z));
  if (angle_ != Vec3{}) mat = mul(mat, rotate(angle_));
  if (billboard) mat = mul(mat, *billboard);
  if (position_ != Vec3{}) mat = mul(mat, math::translation(position_.x, position_.y, position_.z));
  return mat;
}

auto Transform3D::calculate_world_matrix(Vec2 camera_origin, bool permit_camera) const -> Mat4 {
  auto mat = mul(local(), mat_relative_);
  if (permit_camera) mat = mul(mat, math::translation(camera_origin.x, camera_origin.y, 0));
  return mat;
}

auto Transform3D::screen_matrix(RenderSession const& session, Mat4 const* camera) const -> Mat4 {
  auto mat = calculate_world_matrix();
  if (camera) mat = mul(mat, *camera);
  float w = static_cast<float>(session.viewport.width), h = static_cast<float>(session.viewport.height);
  auto  viewport   = math::identity();
  viewport.m[0][0] = viewport.m[3][0] = w / 2.f;
  viewport.m[1][1]                    = -h / 2.f;
  viewport.m[3][1]                    = h / 2.f;
  Mat4 iv = math::identity(), ip = math::identity(), iw = math::identity();
  if (
    w <= 0
    || h <= 0
    || !inverse(&iv, nullptr, &session.view)
    || !inverse(&ip, nullptr, &session.projection)
    || !inverse(&iw, nullptr, &viewport)
  )
    return mat;
  mat          = mul(mat, math::translation(-w / 2.f, -h / 2.f, 0));
  mat          = mul(mat, math::scale(200, 200, -.002f));
  mat          = mul(mul(mul(mat, iw), ip), iv);
  mat.m[3][2] *= -1;
  return mat;
}

auto Transform3D::coordinate_matrices(RenderSession& session) -> void {
  if (session.viewport.width <= 0 || session.viewport.height <= 0) return;
  session.view       = math::look_at_lh({0, 0, -100}, {0, 0, 0}, {0, 1, 0});
  session.projection = perspective(
    radians(180), static_cast<float>(session.viewport.width) / static_cast<float>(session.viewport.height), 1, 2000
  );
}

auto primitive_count(Primitive type, int vertices) noexcept -> int {
  switch (type) {
  case Primitive::points        : return vertices;
  case Primitive::lines         : return vertices / 2;
  case Primitive::line_strip    : return vertices - 1;
  case Primitive::triangles     : return vertices / 3;
  case Primitive::triangle_fan  :
  case Primitive::triangle_strip: return vertices - 2;
  }
  return 0;
}

auto submit(RenderSession& session, VertexStream stream, std::shared_ptr<GpuImage> const& image) -> void {
  if (stream.count > 0 && session.active()) session.submit_vertices(stream, image);
}

auto pack_argb(int a, int r, int g, int b) noexcept -> PackedColor {
  return (static_cast<PackedColor>(a) << 24u)
       | ((static_cast<PackedColor>(r) & 255u) << 16u)
       | ((static_cast<PackedColor>(g) & 255u) << 8u)
       | (static_cast<PackedColor>(b) & 255u);
}

auto replace_rgb(PackedColor color, int r, int g, int b) noexcept -> PackedColor {
  return pack_argb(
    static_cast<int>(color >> 24u),
    ranges::clamp(r, 0, 255),
    ranges::clamp(g, 0, 255),
    ranges::clamp(b, 0, 255)
  );
}

auto replace_alpha(PackedColor color, int alpha) noexcept -> PackedColor {
  return (color & 0xffffffu) | (static_cast<PackedColor>(ranges::clamp(alpha, 0, 255)) << 24u);
}

auto centered(Rect src) noexcept -> Rect {
  auto const x = std::trunc(src.right - src.left) / 2., y = std::trunc(src.bottom - src.top) / 2.;
  if (!std::isfinite(x) || !std::isfinite(y)) return {};
  return {-x, -y, x, y};
}

auto Primitive2DBuffer::set_dest_center(Extent size, preload::GpuImage const* image, PivotSource* scratch) -> void {
  pivot_offset = center_rect(vertices(), size, image, scratch);
}

auto Primitive2DBuffer::dest_rect() -> Rect {
  if (count < 4) return {};
  auto lt = vertex(0)->position, rb = vertex(3)->position;
  return {lt.x + .5f, lt.y + .5f, rb.x + .5f, rb.y + .5f};
}

auto Primitive2DBuffer::expand(
  std::span<TransformedVertex const> input,
  VertexStorage<TransformedVertex>&  scratch,
  Transform3D const&                 transform,
  Mat4 const*                        camera,
  bool                               apply_local,
  bool                               subpixel,
  std::array<float, 2>               pivot
) -> std::span<TransformedVertex const> {
  if (!camera && !transform.changed() && !(subpixel && (pivot[0] != 0.f || pivot[1] != 0.f))) return input;
  auto const dx  = subpixel ? (.5f - pivot[0]) : 0.f;
  auto const dy  = subpixel ? (.5f - pivot[1]) : 0.f;
  auto       mat = apply_local ? transform.local() : math::identity();
  if (camera) mat = mul(mat, *camera);
  auto dest = scratch.resize(input.size());
  for (std::size_t i = 0; i < input.size(); ++i) {
    auto& v = dest[i] = input[i];
    auto  p           = project_point({v.position.x + dx, v.position.y + dy, v.position.z}, mat);
    v.position.x      = p.x;
    v.position.y      = p.y;
    v.position.z      = p.z;
    if (subpixel) {
      v.position.x -= .5f;
      v.position.y -= .5f;
    }
  }
  return dest;
}

auto SpriteList2DBuffer::add_vertex(Extent size, Transform3D const& transform, bool subpixel) -> void {
  if (closed || size.width <= 0 || size.height <= 0 || count > std::numeric_limits<int>::max() - 6u) return;
  for (auto coordinate: {destination.left, destination.right, destination.top, destination.bottom}) {
    if (!(coordinate >= std::numeric_limits<int>::min() && coordinate <= std::numeric_limits<int>::max())) return;
  }
  auto                             mat = transform.local();
  std::array<TransformedVertex, 4> corners;
  for (unsigned i = 0; i < 4; ++i) {
    bool       right = (i & 1u) != 0, bottom = (i & 2u) != 0;
    auto const coordinate_x = right ? destination.right : destination.left;
    auto const coordinate_y = bottom ? destination.bottom : destination.top;
    auto       x            = subpixel ? static_cast<float>(coordinate_x) - pivot_offset[0]
                                       : static_cast<float>(sx ? coordinate_x : std::trunc(coordinate_x)) - .5f;
    auto       y            = subpixel ? static_cast<float>(coordinate_y) - pivot_offset[1]
                                       : static_cast<float>(sx ? coordinate_y : std::trunc(coordinate_y)) - .5f;
    float      u            = static_cast<float>(right ? source.right : source.left) / static_cast<float>(size.width);
    float      v            = static_cast<float>(bottom ? source.bottom : source.top) / static_cast<float>(size.height);
    auto       p            = mul(Vec4{x, y, 1, 1}, mat);
    if (subpixel) {
      p.x -= .5f;
      p.y -= .5f;
    }
    corners[i] = {
      p, color, {u, v}
    };
  }
  auto start = count;
  auto out   = resize(count + 6);
  if (start <= 4) ranges::copy_n(quad.begin(), static_cast<std::ptrdiff_t>(start), out.begin());
  for (auto i: {0u, 2u, 1u, 1u, 2u, 3u}) out[start++] = corners[i];
}

auto SpriteList2DBuffer::close_vertex(Transform3D& transform) -> void {
  close_vertex();
  transform.position_ = {};
  transform.angle_    = {};
  transform.scale_    = {1, 1, 1};
}

auto Sprite3DBuffer::world(Transform3D const& transform, Mat4 const* view) -> Mat4 {
  if (!view) return transform.calculate_world_matrix();
  auto inv = math::identity();
  for (unsigned i = 0; i < 3; ++i)
    for (unsigned j = 0; j < 3; ++j) inv.m[i][j] = view->m[j][i];
  auto mat = transform.local(&inv);
  auto p   = project_point({}, transform.mat_relative_);
  return mul(mat, math::translation(p.x, p.y, p.z));
}

namespace {
constexpr auto max_segments = static_cast<std::size_t>(std::numeric_limits<int>::max()) / 2;

constexpr auto trajectory_alpha(double value) noexcept -> int {
  // Only the integer envelope can overflow. Keep the original byte wrapping in pack_argb.
  return static_cast<int>(ranges::clamp(
    value, static_cast<double>(std::numeric_limits<int>::min()), static_cast<double>(std::numeric_limits<int>::max())
  ));
}
}  // namespace

auto Trajectory3DBuffer::advance() -> void {
  for (auto& s: segments) s.alpha = trajectory_alpha(static_cast<double>(s.alpha) - decay);
  std::erase_if(segments, [](auto const& s) { return s.alpha < 0; });
}

auto Trajectory3DBuffer::add_point(Mat4 const& matrix) -> void {
  Segment data{255, project_point(initial.first, matrix), project_point(initial.second, matrix)};
  if (segments.size() <= 1) segments.push_back(data);
  else if (subdivisions > 1 && static_cast<std::size_t>(subdivisions - 1) <= max_segments - segments.size()) {
    float     step       = static_cast<float>(1. / subdivisions);
    int const alpha_step = decay / subdivisions;  // Truncate before interpolation.
    float     drop       = static_cast<float>(alpha_step);
    // The original appends intermediate samples only, excluding the end point.
    for (int i = 1; i < subdivisions; ++i) {
      auto interpolate = [&](Vec3 a, Vec3 b, Vec3 c) {
        auto v = b - a;
        return hermite(b, v, c, a - c + v, step * static_cast<float>(i));
      };
      int alpha = trajectory_alpha(255 - drop * static_cast<float>(subdivisions - i));
      segments.push_back(
        {alpha,
         interpolate(previous.first, last.first, data.first),
         interpolate(previous.second, last.second, data.second)}
      );
    }
  }
  previous = last;
  last     = data;
}

auto Trajectory3DBuffer::generate(LitPrimitive3D& out, int texture_width) const -> void {
  if (texture_width <= 0 || segments.empty() || segments.size() > max_segments) {
    out.set_vertex_count(0);
    return;
  }
  out.set_vertex_count(static_cast<int>(segments.size() * 2));
  float step = static_cast<float>(1. / texture_width / static_cast<double>(segments.size()));
  for (std::size_t i = 0; i < segments.size(); ++i) {
    auto const& s       = segments[i];
    auto        channel = [&](unsigned shift) {
      return static_cast<int>(static_cast<std::int64_t>((color >> shift) & 255u) * s.alpha / 255);
    };
    auto rgba = pack_argb(s.alpha, channel(16), channel(8), channel(0));
    for (int j = 0; j < 2; ++j) {
      int  index = static_cast<int>(i * 2) + j;
      auto p     = j ? s.second : s.first;
      out.set_vertex_position(index, {p.x, p.y, p.z, 1.f});
      out.set_vertex_uv(index, {step * static_cast<float>(i), static_cast<float>(j)});
      out.set_vertex_color({.index = index, .color = rgba});
    }
  }
}
}  // namespace engine::session
