module dnc.engine.session.render_session;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.asset.mesh;

namespace engine::session {
void Matrices::set_size(int size) { bones_.assign(size > 0 ? static_cast<std::size_t>(size) : 0, math::identity()); }

void Matrices::set_matrix(int index, math::Mat4 const& value) noexcept {
  if (index >= 0 && index < get_size()) bones_[index] = value;
}

math::Mat4 Matrices::get_matrix(int index) const noexcept {
  return index >= 0 && index < get_size() ? bones_[index] : math::identity();
}

auto Matrices::palette(math::Mat4 const& world) const -> std::vector<math::Mat4> {
  return bones_
       | std::views::transform([&](auto const& bone) { return math::mul(bone, world); })
       | std::ranges::to<std::vector>();
}

bool SkinBatch::valid() const noexcept {
  return !vertices.empty()
      && indices.size() <= std::numeric_limits<int>::max()
      && std::ranges::all_of(indices, [&](std::uint16_t index) {
    return static_cast<unsigned short>(index) < vertices.size();
  });
}

void Fade::start(int frames, FadeDirection direction) noexcept {
  bool out = direction == FadeDirection::out;
  alpha_   = out ? 255 : 0;
  delta_   = (out ? -255.0 : 255.0) / std::max(frames, 1);
  if (frames <= 0) alpha_ = out ? 0 : 255;
}

int Fade::step() noexcept {
  alpha_ = std::clamp(alpha_ + delta_, 0., 255.);
  return alpha();
}

PackedColor hsv(PackedColor color, Hsv input) noexcept {
  float h = static_cast<float>(input.hue) / 60.f, s = static_cast<float>(input.saturation) / 255.f,
        v       = static_cast<float>(input.value);
  auto  sector  = std::floor(h);
  auto  f       = h - sector;
  auto  rounded = [](float n) {
    return static_cast<int>(std::clamp(std::floor(static_cast<double>(n) + 0.5), 0., 255.));
  };
  int p = rounded(v * (1 - s)), q = rounded(v * (1 - s * f)), t = rounded(v * (1 - s * (1 - f)));
  int a = input.value;

  struct Rgb {
    int r{}, g{}, b{};
  };

  std::array<Rgb, 6> values{
    {{a, t, p}, {q, a, p}, {p, a, t}, {p, q, a}, {t, p, a}, {a, p, q}}
  };
  auto index     = static_cast<int>(std::fmod(sector, 6.f));
  auto [r, g, b] = index < 0 ? Rgb{} : values[index];
  return set_color_b(set_color_g(set_color_r(color, r), g), b);
}

PackedColor fade_color(PackedColor color, Opacity opacity) noexcept {
  double scale = opacity.scale;
  if (!std::isfinite(scale)) return 0;
  auto channel = [&](int value) { return static_cast<int>(std::clamp(value * scale, 0., 255.)); };
  auto result  = set_color_a(color, channel(get_color_a(color)));
  result       = set_color_r(result, channel(get_color_r(color)));
  result       = set_color_g(result, channel(get_color_g(color)));
  return set_color_b(result, channel(get_color_b(color)));
}

ColorValue tint(ColorValue base, PackedColor color) noexcept {
  return {
    base.r * (static_cast<float>(get_color_r(color)) / 255.f),
    base.g * (static_cast<float>(get_color_g(color)) / 255.f),
    base.b * (static_cast<float>(get_color_b(color)) / 255.f),
    base.a * (static_cast<float>(get_color_a(color)) / 255.f)
  };
}

Material tint(Material base, PackedColor color) noexcept {
  return {
    tint(base.Diffuse, color),
    tint(base.Ambient, color),
    tint(base.Specular, color),
    tint(base.Emissive, color),
    base.Power
  };
}

ColorValue lit_color(ColorValue base, ColorValue light, PackedColor color) noexcept {
  base.r = std::min(base.r + light.r, 1.f);
  base.g = std::min(base.g + light.g, 1.f);
  base.b = std::min(base.b + light.b, 1.f);
  return tint(base, color);
}

math::Vec4 transform_point(math::Vec4 p, math::Mat4 const& transform) noexcept {
  auto at = [&](int i) {
    auto const& m = transform.m;
    return p.x * m[0][i] + p.y * m[1][i] + p.z * m[2][i] + m[3][i];
  };
  return {at(0), at(1), at(2), at(3)};
}

bool inside(math::Vec2 point, std::span<math::Vec2 const> polygon) noexcept {
  if (polygon.size() < 3) return false;
  auto prev = polygon.back();
  for (auto curr: polygon) {
    double x = (double{curr.x} - prev.x) * (double{point.y} - prev.y);
    double y = (double{curr.y} - prev.y) * (double{point.x} - prev.x);
    if (x - y < 0) return false;
    prev = curr;
  }
  return true;
}

std::optional<math::Vec3> crossing(Ray line, Triangle const& vertices) noexcept {
  auto [a, b, c] = vertices;
  auto axis      = math::cross(b - a, c - a);
  if (!(math::dot(axis, axis) > 0)) return {};
  auto n         = math::normalize(axis);
  auto direction = line.end - line.start;
  auto d         = math::dot(n, direction);
  if (d == 0 || !std::isfinite(d)) return {};
  auto hit = line.start - direction * ((math::dot(n, line.start) - math::dot(n, a)) / d);
  if (!std::isfinite(hit.x) || !std::isfinite(hit.y) || !std::isfinite(hit.z)) return {};
  auto first = math::cross(a - hit, c - hit);
  if (math::dot(first, math::cross(b - hit, a - hit)) < 0 || math::dot(first, math::cross(c - hit, b - hit)) < 0)
    return {};
  return hit;
}

std::optional<MeshObjects> metasequoia(std::span<std::byte const> bytes, std::string_view directory) {
  auto model = mesh::parse_mqo(bytes);
  if (!model) return {};
  MeshObjects result;
  for (auto& src: model->materials) {
    auto& dst = result.materials.emplace_back();
    dst.name  = io::utf8_path(src.name);
    if (!src.texture.empty()) dst.path = std::string(directory) + io::utf8_path(src.texture);
    dst.material = std::bit_cast<Material>(src.surface);
  }
  for (auto const& batch: model->batches) {
    if (
      batch.material < -1
      || std::cmp_greater_equal(batch.material, result.materials.size())
      || batch.vertices.size() > std::numeric_limits<int>::max() / sizeof(NormalVertex)
    )
      return {};
    auto& dst    = result.parts.emplace_back();
    dst.material = batch.material;
    dst.vertices.reserve(batch.vertices.size());
    for (auto const& v: batch.vertices) dst.vertices.emplace_back(v.position, v.normal, v.uv);
  }
  return result;
}

void
triangles(int count, std::function_ref<NormalVertex const*(int)> vertex, std::function_ref<void(Triangle const&)> add) {
  for (int i = 0; i < count / 3; ++i) {
    auto* a = vertex(i * 3);
    auto* b = vertex(i * 3 + 1);
    auto* c = vertex(i * 3 + 2);
    if (a && b && c) add({a->position, b->position, c->position});
  }
}
}  // namespace engine::session
