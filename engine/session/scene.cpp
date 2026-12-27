module dnc.engine.session.render_session;
import std;
import dnc.engine.session.render_type;

namespace engine::session {
auto white_vertex() noexcept -> TransformedVertex {
  return {
    {0, 0, 0, 0},
    0xffffffffu, {0, 0}
  };
}

void set_rgb(std::span<TransformedVertex> vertices, int r, int g, int b) {
  auto rgb = set_color_b(set_color_g(set_color_r(0, r), g), b);
  for (auto& v: vertices) v.diffuse_color = (v.diffuse_color & 0xff000000u) | rgb;
}

void set_uv_rect(std::span<TransformedVertex> vertices, double l, double t, double r, double b, float w, float h) {
  if (!(w > 0 && h > 0) || !std::isfinite(w) || !std::isfinite(h)) return;
  for (unsigned i = 0; i < 4 && i < vertices.size(); ++i)
    vertices[i].texcoord = {static_cast<float>((i & 1u) ? r : l) / w, static_cast<float>((i & 2u) ? b : t) / h};
}

void set_xy_rect(std::span<TransformedVertex> vertices, double l, double t, double r, double b) {
  for (unsigned i = 0; i < 4 && i < vertices.size(); ++i)
    vertices[i].position = {
      static_cast<float>((i & 1u) ? r : l) - .5f, static_cast<float>((i & 2u) ? b : t) - .5f, 1, 1
    };
}

auto closed_grid_mask(Rect src) noexcept -> std::uint8_t {
  auto const closed = [](double start, double end) {
    auto const s = std::trunc(start);
    auto const span = std::trunc(end - start);
    // Avoid out-of-range integer conversions for script-supplied coordinates.
    return std::isfinite(s) && std::isfinite(span) && span >= 7. && std::fmod(s, 2.) == 0. && std::fmod(span, 8.) == 7.;
  };
  return static_cast<std::uint8_t>(closed(src.left, src.right) | (closed(src.top, src.bottom) << 1));
}

auto center_rect(std::span<TransformedVertex> vertices, Extent size) -> std::uint8_t {
  if (vertices.size() < 4 || size.width <= 0 || size.height <= 0) return 0;
  auto const a = vertices.front().texcoord, b = vertices[3].texcoord;
  auto const w = static_cast<float>(size.width), h = static_cast<float>(size.height);
  auto const x = std::trunc(static_cast<double>(b.x * w - a.x * w)) / 2.;
  auto const y = std::trunc(static_cast<double>(b.y * h - a.y * h)) / 2.;
  if (!std::isfinite(x) || !std::isfinite(y)) return 0;
  set_xy_rect(vertices, -x, -y, x, y);
  return closed_grid_mask({a.x * w, a.y * h, b.x * w, b.y * h});
}
}  // namespace engine::session
