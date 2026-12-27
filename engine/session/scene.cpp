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

auto pivot_offset(preload::GpuImage const* image, Rect src) -> std::array<float, 2> {
  constexpr std::array<float, 2> zero{};
  if (!image || image->target || image->glyph) return zero;
  if (!std::isfinite(src.left) || !std::isfinite(src.top) || !std::isfinite(src.right) || !std::isfinite(src.bottom))
    return zero;
  auto const to_int = [](double v) -> std::optional<int> {
    double const r = std::round(v);
    if (r < -1e6 || r > 1e6) return std::nullopt;
    return static_cast<int>(r);
  };
  auto ox0 = to_int(src.left), oy0 = to_int(src.top), ox1 = to_int(src.right), oy1 = to_int(src.bottom);
  if (!ox0 || !oy0 || !ox1 || !oy1) return zero;
  int x0 = *ox0, y0 = *oy0, x1 = *ox1, y1 = *oy1;
  if (x0 > x1) std::swap(x0, x1);
  if (y0 > y1) std::swap(y0, y1);
  std::array<int, 4> const key{x0, y0, x1, y1};
  if (auto const it = image->pivot_cache.find(key); it != image->pivot_cache.end()) return it->second;

  auto const cache_return = [&](std::array<float, 2> value) {
    image->pivot_cache.emplace(key, value);
    return value;
  };
  image::Image const* img = nullptr;
  image::Image        decoded_tmp;
  if (!image->pixels.rgba.empty() && image->pixels.width > 0 && image->pixels.height > 0) {
    img = &image->pixels;
  } else if (!image->encoded.empty()) {
    auto decoded = image::decode(image->encoded);
    if (!decoded) return cache_return(zero);
    image::apply_color_key(*decoded, image->keyed);
    decoded_tmp = std::move(*decoded);
    img         = &decoded_tmp;
  } else {
    return cache_return(zero);
  }
  int const tw = static_cast<int>(img->width);
  int const th = static_cast<int>(img->height);
  x0 = std::clamp(x0, 0, tw);
  x1 = std::clamp(x1, 0, tw);
  y0 = std::clamp(y0, 0, th);
  y1 = std::clamp(y1, 0, th);
  int const w = x1 - x0;
  int const h = y1 - y0;
  if (w < 3 || h < 3 || w > 512 || h > 512 || img->rgba.size() < std::size_t(tw) * th * 4uz) return cache_return(zero);

  std::vector<std::array<float, 4>> premul(std::size_t(w) * h);
  double                            energy = 0.0;
  for (int j = 0; j < h; ++j) {
    for (int i = 0; i < w; ++i) {
      std::size_t const src_idx = (std::size_t(y0 + j) * tw + std::size_t(x0 + i)) * 4uz;
      float const       a       = static_cast<float>(img->rgba[src_idx + 3]);
      float const       s       = a / 255.0f;
      std::array<float, 4> const p{
        static_cast<float>(img->rgba[src_idx + 0]) * s,
        static_cast<float>(img->rgba[src_idx + 1]) * s,
        static_cast<float>(img->rgba[src_idx + 2]) * s,
        a
      };
      premul[std::size_t(j) * w + std::size_t(i)] = p;
      energy += double(p[0]) + double(p[1]) + double(p[2]) + double(p[3]);
    }
  }
  if (energy <= 1e-6) return cache_return(zero);

  auto const at = [&](int i, int j) -> std::array<float, 4> {
    if (i < 0 || i >= w || j < 0 || j >= h) return {};
    return premul[std::size_t(j) * w + std::size_t(i)];
  };
  auto const l1 = [](std::array<float, 4> const& a, std::array<float, 4> const& b) -> double {
    return double(std::abs(a[0] - b[0])) + double(std::abs(a[1] - b[1]))
         + double(std::abs(a[2] - b[2])) + double(std::abs(a[3] - b[3]));
  };
  auto const inv_norm = 1.0 / (2.0 * energy);

  double s0     = 0.0;
  double s_best = std::numeric_limits<double>::infinity();
  int    best_dx = 0, best_dy = 0;
  for (int dy_half: {-1, 0, 1}) {
    for (int dx_half: {-1, 0, 1}) {
      int const twice_cx = w + dx_half;
      int const twice_cy = h + dy_half;
      double    diff     = 0.0;
      for (int j = 0; j < h; ++j) {
        int const mj = twice_cy - 1 - j;
        for (int i = 0; i < w; ++i) {
          int const mi = twice_cx - 1 - i;
          diff += l1(premul[std::size_t(j) * w + std::size_t(i)], at(mi, mj));
        }
      }
      double const score = diff * inv_norm;
      if (dx_half == 0 && dy_half == 0) s0 = score;
      if (score < s_best) {
        s_best  = score;
        best_dx = dx_half;
        best_dy = dy_half;
      }
    }
  }
  if ((best_dx != 0 || best_dy != 0) && s_best < 0.40 && s_best <= 0.85 * s0 && (s0 - s_best) >= 0.02)
    return cache_return({best_dx * 0.5f, best_dy * 0.5f});

  // Fallback for single-axis symmetric sprites (e.g. directional arrows/bullets).
  std::array<float, 2> res{};
  {
    double m0 = 0.0, m_best = std::numeric_limits<double>::infinity();
    int    best = 0;
    for (int dx_half: {-1, 0, 1}) {
      int const twice_cx = w + dx_half;
      double    diff     = 0.0;
      for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
          diff += l1(premul[std::size_t(j) * w + std::size_t(i)], at(twice_cx - 1 - i, j));
      double const score = diff * inv_norm;
      if (dx_half == 0) m0 = score;
      if (score < m_best) {
        m_best = score;
        best   = dx_half;
      }
    }
    if (best != 0 && m_best < 0.25 && m_best <= 0.80 * m0 && (m0 - m_best) >= 0.02) res[0] = best * 0.5f;
  }
  {
    double m0 = 0.0, m_best = std::numeric_limits<double>::infinity();
    int    best = 0;
    for (int dy_half: {-1, 0, 1}) {
      int const twice_cy = h + dy_half;
      double    diff     = 0.0;
      for (int j = 0; j < h; ++j) {
        int const mj = twice_cy - 1 - j;
        for (int i = 0; i < w; ++i)
          diff += l1(premul[std::size_t(j) * w + std::size_t(i)], at(i, mj));
      }
      double const score = diff * inv_norm;
      if (dy_half == 0) m0 = score;
      if (score < m_best) {
        m_best = score;
        best   = dy_half;
      }
    }
    if (best != 0 && m_best < 0.25 && m_best <= 0.80 * m0 && (m0 - m_best) >= 0.02) res[1] = best * 0.5f;
  }
  return cache_return(res);
}

auto center_rect(
  std::span<TransformedVertex> vertices, Extent size, preload::GpuImage const* image
) -> std::array<float, 2> {
  if (vertices.size() < 4 || size.width <= 0 || size.height <= 0) return {};
  auto const a = vertices.front().texcoord, b = vertices[3].texcoord;
  auto const w = static_cast<float>(size.width), h = static_cast<float>(size.height);
  auto const x = std::trunc(static_cast<double>(b.x * w - a.x * w)) / 2.;
  auto const y = std::trunc(static_cast<double>(b.y * h - a.y * h)) / 2.;
  if (!std::isfinite(x) || !std::isfinite(y)) return {};
  set_xy_rect(vertices, -x, -y, x, y);
  return pivot_offset(image, {a.x * w, a.y * h, b.x * w, b.y * h});
}
}  // namespace engine::session
