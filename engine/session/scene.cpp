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

auto set_rgb(std::span<TransformedVertex> vertices, int r, int g, int b) -> void {
  auto rgb = set_color_b(set_color_g(set_color_r(0, r), g), b);
  for (auto& v: vertices) v.diffuse_color = (v.diffuse_color & 0xff000000u) | rgb;
}

auto set_uv_rect(std::span<TransformedVertex> vertices, double l, double t, double r, double b, float w, float h)
  -> void {
  if (!(w > 0 && h > 0) || !std::isfinite(w) || !std::isfinite(h)) return;
  for (unsigned i = 0; i < 4 && i < vertices.size(); ++i)
    vertices[i].texcoord = {static_cast<float>((i & 1u) ? r : l) / w, static_cast<float>((i & 2u) ? b : t) / h};
}

auto set_xy_rect(std::span<TransformedVertex> vertices, double l, double t, double r, double b) -> void {
  for (unsigned i = 0; i < 4 && i < vertices.size(); ++i)
    vertices[i].position = {
      static_cast<float>((i & 1u) ? r : l) - .5f, static_cast<float>((i & 2u) ? b : t) - .5f, 1, 1
    };
}

namespace {
// Empirically derived from premultiplied L1 error: anti-aliased radial sprites (e.g. 64x64 hitbox)
// score ~0.33 shifted vs ~0.44 unshifted, while asymmetric shapes exceed ~0.90.
constexpr auto max_point_error{0.40};
constexpr auto point_ratio{0.85};
// Single-axis mirror fallback uses stricter thresholds to avoid shifting non-symmetric UI icons.
constexpr auto max_axis_error{0.25};
constexpr auto axis_ratio{0.80};
constexpr auto min_symmetry_gain{0.02};

[[nodiscard]] auto to_pixel_coord(double value) noexcept -> std::optional<int> {
  auto const rounded{std::round(value)};
  if (rounded < -1e6 || rounded > 1e6) return std::nullopt;
  return static_cast<int>(rounded);
}

[[nodiscard]] auto decode_pivot_source(preload::GpuImage const& image, image::Image& storage, PivotSource* scratch)
  -> image::Image const* {
  if (!image.pixels.rgba.empty() && image.pixels.width && image.pixels.height) return &image.pixels;
  if (image.encoded.empty()) return nullptr;
  if (scratch) {
    for (auto& slot: scratch->slots) {
      if (slot.image_id != image.image_id || slot.keyed != image.keyed) continue;
      slot.used = ++scratch->clock;
      return &slot.pixels;
    }
    ++scratch->decodes;
  }
  auto decoded{image::decode(image.encoded)};
  if (!decoded) return nullptr;
  image::apply_color_key(*decoded, image.keyed);
  auto const bytes{decoded->rgba.capacity()};
  if (scratch && bytes <= limit::max_pivot_bytes) {
    auto oldest{[&]() -> PivotSource::Slot& {
      return *std::ranges::min_element(scratch->slots, {}, [](auto const& slot) {
        return slot.image_id ? slot.used : std::numeric_limits<std::uint64_t>::max();
      });
    }};
    while (scratch->bytes > limit::max_pivot_bytes - bytes) {
      auto& victim{oldest()};
      scratch->bytes -= victim.pixels.rgba.capacity();
      victim          = {};
    }
    auto& slot{*std::ranges::min_element(scratch->slots, {}, &PivotSource::Slot::used)};
    scratch->bytes -= slot.pixels.rgba.capacity();
    slot = {.image_id = image.image_id, .used = ++scratch->clock, .keyed = image.keyed, .pixels = std::move(*decoded)};
    scratch->bytes += bytes;
    return &slot.pixels;
  }
  storage = std::move(*decoded);
  return &storage;
}

[[nodiscard]] constexpr auto pivot_extent(int size) noexcept -> bool {
  return size >= 3 && size <= limit::max_pivot_extent;
}

[[nodiscard]] constexpr auto clipped_extent(int start, int end, std::uint32_t size) noexcept -> int {
  auto const bound = static_cast<int>(
    std::ranges::min(size, static_cast<std::remove_cv_t<decltype(size)>>(std::numeric_limits<int>::max()))
  );
  return std::ranges::clamp(end, 0, bound) - std::ranges::clamp(start, 0, bound);
}

[[nodiscard]] auto
build_premul_rect(image::Image const& img, std::array<int, 4> bounds, std::vector<std::array<float, 4>>& premul)
  -> double {
  auto const [x0, y0, x1, y1]{bounds};
  auto const tw{static_cast<int>(img.width)};
  auto const w{x1 - x0};
  auto const h{y1 - y0};
  premul.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  auto energy{0.0};
  for (auto j{0}; j < h; ++j) {
    for (auto i{0}; i < w; ++i) {
      auto const src_idx{
        (static_cast<std::size_t>(y0 + j) * static_cast<std::size_t>(tw) + static_cast<std::size_t>(x0 + i)) * 4uz
      };
      auto const a{static_cast<float>(img.rgba[src_idx + 3])};
      auto const s{a / 255.0f};
      auto const p{
        std::array<float, 4>{
                             static_cast<float>(img.rgba[src_idx + 0]) * s,
                             static_cast<float>(img.rgba[src_idx + 1]) * s,
                             static_cast<float>(img.rgba[src_idx + 2]) * s,
                             a
        }
      };
      premul[static_cast<std::size_t>(j) * static_cast<std::size_t>(w) + static_cast<std::size_t>(i)] = p;
      energy +=
        static_cast<double>(p[0]) + static_cast<double>(p[1]) + static_cast<double>(p[2]) + static_cast<double>(p[3]);
    }
  }
  return energy;
}

[[nodiscard]] auto sample_premul(std::span<std::array<float, 4> const> premul, int w, int h, int i, int j) noexcept
  -> std::array<float, 4> {
  if (i < 0 || i >= w || j < 0 || j >= h) return {};
  return premul[static_cast<std::size_t>(j) * static_cast<std::size_t>(w) + static_cast<std::size_t>(i)];
}

[[nodiscard]] auto premul_l1(std::array<float, 4> const& a, std::array<float, 4> const& b) noexcept -> double {
  return static_cast<double>(std::abs(a[0] - b[0]))
       + static_cast<double>(std::abs(a[1] - b[1]))
       + static_cast<double>(std::abs(a[2] - b[2]))
       + static_cast<double>(std::abs(a[3] - b[3]));
}

[[nodiscard]] auto point_symmetry_offset(
  std::span<std::array<float, 4> const> premul,
  std::array<int, 2>                    dimensions,
  double                                inv_norm
) noexcept -> std::array<float, 2> {
  auto const [w, h] = dimensions;
  auto s0{0.0};
  auto s_best{std::numeric_limits<double>::infinity()};
  auto best_dx{0};
  auto best_dy{0};
  for (auto const dy_half: std::array{-1, 0, 1}) {
    for (auto const dx_half: std::array{-1, 0, 1}) {
      auto const twice_cx{w + dx_half};
      auto const twice_cy{h + dy_half};
      auto       diff{0.0};
      for (auto j{0}; j < h; ++j) {
        auto const mj{twice_cy - 1 - j};
        for (auto i{0}; i < w; ++i)
          diff += premul_l1(sample_premul(premul, w, h, i, j), sample_premul(premul, w, h, twice_cx - 1 - i, mj));
        // Every remaining L1 term is nonnegative. The unshifted score is needed in full.
        if ((dx_half || dy_half) && diff * inv_norm >= std::ranges::min(s_best, max_point_error)) break;
      }
      auto const score{diff * inv_norm};
      if (dx_half == 0 && dy_half == 0) s0 = score;
      if (score < s_best) {
        s_best  = score;
        best_dx = dx_half;
        best_dy = dy_half;
      }
    }
  }
  if (
    (best_dx != 0 || best_dy != 0)
    && s_best < max_point_error
    && s_best <= point_ratio * s0
    && (s0 - s_best) >= min_symmetry_gain
  )
    return std::array<float, 2>{static_cast<float>(best_dx) * 0.5f, static_cast<float>(best_dy) * 0.5f};
  return {};
}

[[nodiscard]] auto axis_symmetry_offset(
  std::span<std::array<float, 4> const> premul,
  std::array<int, 2>                    dimensions,
  double                                inv_norm
) noexcept -> std::array<float, 2> {
  auto const [w, h] = dimensions;
  auto res{std::array<float, 2>{}};
  auto scan_axis{[&](bool horizontal) -> float {
    auto m0{0.0};
    auto m_best{std::numeric_limits<double>::infinity()};
    auto best{0};
    for (auto const half: std::array{-1, 0, 1}) {
      auto const twice{horizontal ? w + half : h + half};
      auto       diff{0.0};
      for (auto j{0}; j < h; ++j) {
        for (auto i{0}; i < w; ++i) {
          auto const mi{horizontal ? twice - 1 - i : i};
          auto const mj{horizontal ? j : twice - 1 - j};
          diff += premul_l1(sample_premul(premul, w, h, i, j), sample_premul(premul, w, h, mi, mj));
        }
        if (half && diff * inv_norm >= std::ranges::min(m_best, max_axis_error)) break;
      }
      auto const score{diff * inv_norm};
      if (half == 0) m0 = score;
      if (score < m_best) {
        m_best = score;
        best   = half;
      }
    }
    if (best != 0 && m_best < max_axis_error && m_best <= axis_ratio * m0 && (m0 - m_best) >= min_symmetry_gain)
      return static_cast<float>(best) * 0.5f;
    return 0.0f;
  }};
  res[0] = scan_axis(true);
  res[1] = scan_axis(false);
  return res;
}
}  // namespace

auto pivot_offset(preload::GpuImage const* image, Rect src, PivotSource* scratch) -> std::array<float, 2> {
  constexpr auto zero{std::array<float, 2>{}};
  if (!image || image->target || image->glyph) return zero;
  if (!std::isfinite(src.left) || !std::isfinite(src.top) || !std::isfinite(src.right) || !std::isfinite(src.bottom))
    return zero;
  auto const ox0{to_pixel_coord(src.left)};
  auto const oy0{to_pixel_coord(src.top)};
  auto const ox1{to_pixel_coord(src.right)};
  auto const oy1{to_pixel_coord(src.bottom)};
  if (!ox0 || !oy0 || !ox1 || !oy1) return zero;
  auto x0{*ox0}, y0{*oy0}, x1{*ox1}, y1{*oy1};
  if (x0 > x1) std::ranges::swap(x0, x1);
  if (y0 > y1) std::ranges::swap(y0, y1);
  if (x1 - x0 < 3 || y1 - y0 < 3) return zero;
  auto const key{
    preload::GpuImage::PivotKey{x0, y0, x1, y1, image->keyed}
  };
  if (auto const it{image->pivot_cache.find(key)}; it != image->pivot_cache.end()) return it->second;
  auto const cache_return{[&](std::array<float, 2> value) {
    if (image->pivot_keys.size() == limit::max_pivot_cache_entries) {
      auto& victim{image->pivot_keys[image->pivot_next]};
      image->pivot_cache.erase(victim);
      victim            = key;
      image->pivot_next = (image->pivot_next + 1) % limit::max_pivot_cache_entries;
    } else image->pivot_keys.push_back(key);
    image->pivot_cache.emplace(key, value);
    return value;
  }};
  // Eviction discards RGBA, but preserves the dimensions before any GPU padding.
  // Clip before applying the scan limit: an oversized source may cover a small sprite.
  if (
    image->pixels.rgba.empty()
    && image->src_width
    && image->src_height
    && (!pivot_extent(clipped_extent(x0, x1, image->src_width)) || !pivot_extent(clipped_extent(y0, y1, image->src_height)))
  )
    return cache_return(zero);
  image::Image decoded_tmp;
  auto const   img{decode_pivot_source(*image, decoded_tmp, scratch)};
  if (!img) return cache_return(zero);
  auto const tw{static_cast<int>(img->width)};
  auto const th{static_cast<int>(img->height)};
  x0 = std::ranges::clamp(x0, 0, tw);
  x1 = std::ranges::clamp(x1, 0, tw);
  y0 = std::ranges::clamp(y0, 0, th);
  y1 = std::ranges::clamp(y1, 0, th);
  auto const w{x1 - x0};
  auto const h{y1 - y0};
  auto const min_bytes{static_cast<std::size_t>(tw) * static_cast<std::size_t>(th) * 4uz};
  if (!pivot_extent(w) || !pivot_extent(h) || img->rgba.size() < min_bytes) return cache_return(zero);

  std::vector<std::array<float, 4>> local;
  auto&                             premul{scratch ? scratch->premul : local};
  auto const                        energy{build_premul_rect(*img, {x0, y0, x1, y1}, premul)};
  if (energy <= 1e-6) return cache_return(zero);
  auto const inv_norm{1.0 / (2.0 * energy)};
  auto const point = point_symmetry_offset(premul, {w, h}, inv_norm);
  if (point[0] != 0 || point[1] != 0) return cache_return(point);
  return cache_return(axis_symmetry_offset(premul, {w, h}, inv_norm));
}

auto
center_rect(std::span<TransformedVertex> vertices, Extent size, preload::GpuImage const* image, PivotSource* scratch)
  -> std::array<float, 2> {
  if (vertices.size() < 4 || size.width <= 0 || size.height <= 0) return {};
  auto const a = vertices.front().texcoord, b = vertices[3].texcoord;
  auto const w = static_cast<float>(size.width), h = static_cast<float>(size.height);
  auto const x = std::trunc(static_cast<double>(b.x * w - a.x * w)) / 2.;
  auto const y = std::trunc(static_cast<double>(b.y * h - a.y * h)) / 2.;
  if (!std::isfinite(x) || !std::isfinite(y)) return {};
  set_xy_rect(vertices, -x, -y, x, y);
  return pivot_offset(image, {a.x * w, a.y * h, b.x * w, b.y * h}, scratch);
}
}  // namespace engine::session
