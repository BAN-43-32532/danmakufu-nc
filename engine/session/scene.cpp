module dnc.engine.session.render_session;
import std;
import dnc.engine.session.render_types;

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
  for (unsigned i = 0; i < 4 && i < vertices.size(); ++i)
    vertices[i].texcoord = {static_cast<float>((i & 1u) ? r : l) / w, static_cast<float>((i & 2u) ? b : t) / h};
}

void set_xy_rect(std::span<TransformedVertex> vertices, double l, double t, double r, double b) {
  for (unsigned i = 0; i < 4 && i < vertices.size(); ++i)
    vertices[i].position = {
      static_cast<float>((i & 1u) ? r : l) - .5f, static_cast<float>((i & 2u) ? b : t) - .5f, 1, 1
    };
}

// Width precedes height throughout the rendering API.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void center_rect(std::span<TransformedVertex> vertices, int width, int height) {
  if (vertices.size() < 4) return;
  auto   a = vertices[0].texcoord, b = vertices[3].texcoord;
  double x = static_cast<int>(b.x * static_cast<float>(width) - a.x * static_cast<float>(width)) / 2.,
         y = static_cast<int>(b.y * static_cast<float>(height) - a.y * static_cast<float>(height)) / 2.;
  set_xy_rect(vertices, -x, -y, x, y);
}
}  // namespace engine::session
