module dnc.engine.stg.shot;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.math;
import dnc.engine.simd;

namespace engine::stg {
namespace {
// Keep the two legacy truncations (offset, then endpoint) separate. Script
// coordinates outside the integer domain follow the binding's zero conversion.
constexpr auto legacy_pixel(double value) noexcept -> int {
  return value >= std::numeric_limits<int>::lowest() && value <= std::numeric_limits<int>::max()
         ? static_cast<int>(value)
         : 0;
}

constexpr auto radians(auto x) noexcept { return x * (std::numbers::pi_v<float> / 180.f); }

constexpr auto direction_vector(double angle) { return angle * std::numbers::pi / 180; }

constexpr auto alpha_blend(int mode) -> bool { return mode == 1 || mode == 3 || mode == 5; }

struct Offset {
  double x, y;
};

auto vertex(Offset src, TextureSize size, Offset dest, Color color, bool subpixel = false) -> TransformedVertex {
  return {
    {static_cast<float>(dest.x) - (subpixel ? 0.f : .5f), static_cast<float>(dest.y) - (subpixel ? 0.f : .5f), 1, 1},
    color,
    {static_cast<float>(src.x) / size.width, static_cast<float>(src.y) / size.height}
  };
}

auto corners(RectI src, TextureSize size, RectI dest, Color color) {
  std::array<TransformedVertex, 4> v;
  for (unsigned i = 0; i < 4; ++i)
    v[i] = vertex(
      {static_cast<double>(i % 2 ? src.right : src.left), static_cast<double>(i < 2 ? src.top : src.bottom)},
      size,
      {static_cast<double>(i % 2 ? dest.right : dest.left), static_cast<double>(i < 2 ? dest.top : dest.bottom)},
      color
    );
  return v;
}

auto corners(RectI src, TextureSize size, RectF dest, Color color) {
  std::array<TransformedVertex, 4> v;
  for (unsigned i = 0; i < 4; ++i)
    v[i] = vertex(
      {static_cast<double>(i % 2 ? src.right : src.left), static_cast<double>(i < 2 ? src.top : src.bottom)},
      size,
      {static_cast<double>(i % 2 ? dest.right : dest.left), static_cast<double>(i < 2 ? dest.top : dest.bottom)},
      color,
      true
    );
  return v;
}
}  // namespace

auto centered(RectI src) -> RectI {
  auto const w     = static_cast<std::int64_t>(src.right) - src.left;
  auto const h     = static_cast<std::int64_t>(src.bottom) - src.top;
  auto       upper = [](std::int64_t size) {
    return static_cast<int>(
      std::ranges::min(size / 2 + (size % 2 == 1), std::int64_t{std::numeric_limits<int>::max()})
    );
  };
  return {static_cast<int>(-w / 2), static_cast<int>(-h / 2), upper(w), upper(h)};
}

auto centered_f(RectI src) -> RectF {
  auto const w = static_cast<float>(static_cast<std::int64_t>(src.right) - src.left);
  auto const h = static_cast<float>(static_cast<std::int64_t>(src.bottom) - src.top);
  return {-w * .5f, -h * .5f, w * .5f, h * .5f};
}

auto scale_alpha(Color c, float rate) noexcept -> Color {
  auto const alpha = static_cast<float>(c >> 24u) * rate;
  auto const byte  = static_cast<Color>(alpha > 0.f ? std::ranges::min(255.f, alpha) : 0.f);
  return (c & 0xffffffu) | (byte << 24u);
}

auto modulate(Color c, double alpha, bool alpha_only) -> Color {
  if (alpha > 255.) alpha = 255.;
  auto channel = [&](unsigned shift) {
    return static_cast<Color>(
             std::ranges::clamp(static_cast<double>((c >> shift) & 255u) * (alpha > 0. ? alpha : 0.), 0., 255.)
           )
        << shift;
  };
  return channel(24) | (alpha_only ? c & 0xffffffu : channel(16) | channel(8) | channel(0));
}

auto sprite_rotation(math::Vec3 angles, double roll) -> math::Mat4 {
  return math::mul(
    math::mul(math::rotation_z(static_cast<float>(radians(roll))), math::rotation_x(radians(angles.x))),
    math::rotation_y(radians(angles.y))
  );
}

auto QuadBatchBuilder::append(std::array<TransformedVertex, 4> const& v) -> void {
  for (auto i: {0u, 2u, 1u, 1u, 2u, 3u}) {
    if (!extended && vertices.size() >= limit) return;
    vertices.push_back(v[i]);
  }
}

auto QuadBatchBuilder::quad(RectI src, RectI dest, TextureSize size, Color color, math::Mat4 const& matrix) -> void {
  if (!(size.width > 0 && size.height > 0)) return;
  auto v = corners(src, size, dest, color);
  for (auto& p: v) p.position = math::mul(p.position, matrix);
  append(v);
}

auto
QuadBatchBuilder::quad(RectI src, RectF dest, TextureSize size, Color color, math::Mat4 const& matrix, bool subpixel)
  -> void {
  if (!(size.width > 0 && size.height > 0)) return;
  if (parameters) {
    parameters->world = matrix;
    parameters->tint  = color;
    auto local        = corners(src, size, dest, 0xffffffffu);
    for (auto& v: local) {
      // pixel_edge restores local coordinates before the vertex effect.
      v.position.x -= .5f;
      v.position.y -= .5f;
      v.position.z  = 0.f;
    }
    append(local);
    return;
  }
  auto v = corners(src, size, dest, color);
  for (auto& p: v) {
    p.position = math::mul(p.position, matrix);
    if (subpixel) {
      p.position.x -= .5f;
      p.position.y -= .5f;
    }
  }
  append(v);
}

auto ShotDraw::render(
  ShotDataEntry const&                        def,
  TextureSize                                 size,
  math::Mat4 const&                           camera,
  engine::FunctionRef<QuadBatchBuilder*(int)> batch
) const -> void {
  if (!(size.width > 0 && size.height > 0)) return;
  bool const regular    = form == Beam::normal;
  bool const delayed    = delay > 0 && form != Beam::straight;
  int        mode       = delayed ? source_blend : blend;
  int        alpha_mode = 1;
  if (regular) {
    if (delayed && style && style->blend) mode = alpha_mode = style->blend;
    else if (delayed && delay_blend) mode = alpha_mode = delay_blend;
    else if (!mode) mode = alpha_mode = delayed ? def.delay_render_blend : def.render_blend;
  } else {
    if (delayed && style && style->blend) mode = style->blend;
    if (!mode) mode = 3;
    // Loose and curved beams use the original outer renderer index for alpha.
    alpha_mode = form == Beam::straight ? mode : 2;
  }
  auto* dest = batch(mode);
  if (!dest) return;
  auto src  = delayed && !custom_delay_graphic && (!style || style->graphic < 0) ? def.delay_rect : def.rect_at(age);
  auto rect = centered(src);
  double const alpha      = fade >= 0 ? static_cast<double>(fade) / fade_frames : def.alpha / 255.;
  auto const   alpha_rate = static_cast<float>(def.alpha)
                          / 255.f
                          * (fade >= 0 ? std::ranges::clamp(static_cast<float>(fade) / fade_frames, 0.f, 1.f) : 1.f);
  Color        tint       = delayed  ? def.delay_color
                          : extended ? scale_alpha(color, alpha_rate)
                                     : modulate(color, alpha, alpha_blend(alpha_mode));
  auto         expansion  = std::ranges::min(regular ? 2. : 3.5, .5 + static_cast<double>(delay) / 30.f * 2);
  if (style && delayed) {
    if (regular || style->custom_size || style->mode)
      expansion = style->size.evaluate({.remaining = delay, .mode = style->mode});
    if (style->tint) tint = style->tint;
    if (style->color_mix) {
      Color result{};
      for (unsigned shift = 0; shift < 32; shift += 8)
        result |= (((tint >> shift) & 255u) * ((color >> shift) & 255u) / 255u) << shift;
      tint = result;
    }
    tint = modulate(
      tint, std::ranges::clamp(style->alpha.evaluate({.remaining = delay, .mode = style->mode}), 0., 1.), true
    );
  }
  auto const shifted_rect = [&](RectI r) -> RectF {
    auto f    = centered_f(r);
    f.left   -= pivot_offset[0];
    f.right  -= pivot_offset[0];
    f.top    -= pivot_offset[1];
    f.bottom -= pivot_offset[1];
    return f;
  };
  if (form == Beam::curve) {
    if (delayed) {
      if (extended) {
        auto const roll        = style && style->custom_spin ? style->velocity * age : direction + 90.;
        auto const f           = static_cast<float>(expansion);
        auto const translation = math::translation(static_cast<float>(position.x), static_cast<float>(position.y), z);
        auto const transform   = math::mul(math::scale(f, f, 1.f), sprite_rotation({}, roll));
        dest->quad(src, shifted_rect(src), size, tint, math::mul(math::mul(transform, translation), camera), true);
        return;
      }
      auto v            = subpixel ? corners(src, size, shifted_rect(src), tint) : corners(src, size, rect, tint);
      auto const [s, c] = simd::sincos(
        style && style->custom_spin ? radians(static_cast<float>(style->velocity * age)) : direction + radians(270.f)
      );
      for (auto& p: v) {
        double x = p.position.x * expansion, y = p.position.y * expansion;
        p.position = math::mul(
          math::Vec4{
            static_cast<float>((x * c - y * s) + static_cast<float>(position.x)),
            static_cast<float>((x * s + y * c) + static_cast<float>(position.y)),
            z,
            1
          },
          camera
        );
        if (subpixel) {
          p.position.x -= .5f;
          p.position.y -= .5f;
        }
      }
      dest->append(v);
      return;
    }
    if (!curve || curve->size() < 2) return;
    if (dest->parameters) dest->parameters->tint = color;
    bool const connected{style && style->tip_connect};
    auto const count{curve->size() - (connected ? 0u : 1u)};
    auto       point = [&](std::size_t index) { return (*curve)[index % curve->size()]; };
    double rate = (static_cast<double>(src.bottom) - src.top) / static_cast<double>(extended ? count : curve->size());
    std::vector<double> caps;
    if (style && style->cap && beams.width[slot] > 0) {
      caps.resize(count);
      double height = static_cast<double>(src.bottom) - src.top;
      // Distribute half the texture at either end, falling back when the two caps overlap.
      for (bool reverse: {false, true}) {
        double left = height * .5;
        for (std::size_t j{}; left > 0 && j < count && j <= count / 2; ++j) {
          auto i = reverse ? count - 1 - j : j;
          if (caps[i] > 0) break;
          auto   p{point(i)}, q{point(i + 1)};
          double inc = std::hypot(q.x - p.x, q.y - p.y) * height / beams.width[slot];
          caps[i]    = std::ranges::min(inc, left);
          left      -= inc;
        }
        if (left > 0) {
          caps.clear();
          break;
        }
      }
    }
    double                           offset  = 0;
    double                           opacity = static_cast<double>(tint >> 24u);
    double                           decay   = opacity / static_cast<double>(count) * 2. * beams.tip[slot];
    std::array<TransformedVertex, 4> v;
    for (std::size_t i = 0; i < count; ++i) {
      auto   p{point(i)}, q{point(i + 1)};
      double dx = q.x - p.x, dy = q.y - p.y;
      double radius = std::sqrt(dx * dx + dy * dy);
      if (!std::isfinite(radius)) return;
      double c = radius > 0 ? dx / radius : 1., s = radius > 0 ? dy / radius : 0.;
      auto   increment = caps.empty() ? rate : caps[i];
      double top = src.top + offset, bottom = top + increment;
      offset += increment;
      if (i > count / 2) opacity -= decay;
      else if (i < count / 2) {
        auto ramp = i * 256 / (count / 2);
        opacity   = static_cast<double>(ramp) + (255 - beams.tip[slot] * 255.);
      }
      opacity      = std::ranges::max(0., opacity);
      auto segment = modulate(tint, opacity / 255., false);
      if (i) {
        v[0] = v[2];
        v[1] = v[3];
      }
      for (unsigned j = i ? 2u : 0u; j < 4; ++j) {
        auto const signed_width = static_cast<double>(beams.width[slot]) * (j % 2 ? 1. : -1.);
        auto const half         = signed_width * .5;
        double     half_width   = subpixel ? half : std::trunc(half);
        auto const ordinal{i + static_cast<unsigned>(j >= 2)};
        auto const node{ordinal % curve->size()};
        auto       color_at_node{segment};
        if (extended) {
          // sx interpolates alpha per node. Short strips have no interior ramp.
          auto const middle      = count / 2;
          auto const ratio       = !middle ? 0.
                                 : ordinal < middle
                                   ? (middle == 1 ? 1. : 1. - static_cast<double>(ordinal) / static_cast<double>(middle - 1))
                                 : ordinal > middle ? static_cast<double>(ordinal - middle + 1) / static_cast<double>(middle)
                                                    : 0.;
          auto const fade_factor = std::ranges::max(0., 1. - ratio * beams.tip[slot]);
          color_at_node =
            scale_alpha(dest->parameters ? 0xffffffffu : color, static_cast<float>(fade_factor) * alpha_rate);
        }
        auto cosine{c}, sine{s};
        if (style && node < style->nodes.size()) {
          auto const& data_node{style->nodes[node]};
          half_width = std::copysign(std::ranges::max(1., std::abs(half_width) * data_node.width), half_width);
          if (data_node.color != 0xffffffffu) {
            auto const base_color = color_at_node;
            color_at_node         = 0;
            for (unsigned shift{}; shift < 32; shift += 8)
              color_at_node |= (((base_color >> shift) & 255u) * ((data_node.color >> shift) & 255u) / 255u) << shift;
          }
          if (data_node.angle) {
            auto const dir{simd::sincos(radians(*data_node.angle))};
            cosine = -dir.cosine;
            sine   = -dir.sine;
          }
        }
        if (extended) {
          auto const multiplier     = style && node < style->nodes.size() ? style->nodes[node].width : 1.;
          auto const radius_at_node = std::ranges::max(1., beams.width[slot] * .5 * multiplier);
          half_width                = (j % 2 ? radius_at_node : -radius_at_node) * scale.x;
        }
        if (style && style->smooth > 0) {
          auto const span{std::ranges::min(static_cast<std::size_t>(style->smooth), curve->size() - 1)};
          auto const before{point(connected ? node + curve->size() - span : node - std::ranges::min(node, span))};
          auto const after{point(connected ? node + span : std::ranges::min(node + span, curve->size() - 1))};
          auto const norm{std::hypot(after.x - before.x, after.y - before.y)};
          if (norm > 0.) {
            // sx assigns the positive perpendicular to the left UV at smoothed nodes.
            auto const orientation = extended ? -1. : 1.;
            cosine                 = orientation * (after.x - before.x) / norm;
            sine                   = orientation * (after.y - before.y) / norm;
          }
        }
        auto vt = vertex(
          {static_cast<double>(j % 2 ? src.right : src.left), j < 2 ? top : bottom},
          size,
          {0., half_width},
          color_at_node,
          subpixel
        );
        auto const center{point(node)};
        auto const x{center.x + vt.position.x * cosine - vt.position.y * sine};
        auto const y{center.y + vt.position.x * sine + vt.position.y * cosine};
        vt.position = math::mul(math::Vec4{static_cast<float>(x), static_cast<float>(y), z, 1}, camera);
        if (subpixel) {
          vt.position.x -= .5f;
          vt.position.y -= .5f;
        }
        v[j] = vt;
      }
      dest->append(v);
    }
    return;
  }
  auto factors = delayed ? math::Vec3{static_cast<float>(expansion), static_cast<float>(expansion), 1} : scale;
  bool fixed   = style ? enabled(style->fixed, def.fixed_angle) : def.fixed_angle;
  auto roll    = fixed ? static_cast<double>(angle.z) : direction + 90 + angle.z;
  if (regular && style && style->angle_rounding > 0.)
    roll = std::round(roll / style->angle_rounding) * style->angle_rounding;
  if (style && delayed) {
    if (style->scale_mix) {
      factors.x *= scale.x;
      factors.y *= scale.y;
    }
    if (style->custom_spin) roll = style->velocity * age;
  }
  if (!regular) {
    if (!delayed || !style || !style->custom_spin) roll = direction + 90;
    if (!delayed && extended) {
      auto const straight = form == Beam::straight;
      auto const dx       = beams.tail_x[slot] - position.x;
      auto const dy       = beams.tail_y[slot] - position.y;
      auto const length   = straight ? static_cast<double>(beams.length[slot]) : std::hypot(dx, dy);
      auto const width    = static_cast<float>(beams.width[slot]);
      if (!straight && (!(length > 0.) || width == 0.f)) return;
      auto const axis = simd::sincos(direction_vector(beams.direction[slot]));
      auto const x    = straight ? axis.cosine : dx / length;
      auto const y    = straight ? axis.sine : dy / length;
      auto const span = length * scale.y;
      auto const extent =
        straight ? std::ranges::max(2.f, std::abs(width) * static_cast<float>(beams.growth[slot])) : width;
      auto const local = centered_f(src);
      auto const w = local.right - local.left, h = local.bottom - local.top;
      if (!source_only && w != 0.f && h != 0.f && std::isfinite(span) && std::isfinite(extent * scale.x)) {
        // Straight beams face local -Y, loose beams face +Y and scale about the midpoint.
        auto const sign   = straight ? -1.f : 1.f;
        auto const sx     = extent * scale.x / w * sign;
        auto const sy     = span / h * sign;
        auto const center = (straight ? span : length) * .5;
        auto const pixel  = [&](double value) {
          auto const v = static_cast<float>(value);
          return style && enabled(style->rounding, false) ? std::round(v) : v;
        };
        auto world    = math::identity();
        world.m[0][0] = static_cast<float>(sx * y);
        world.m[0][1] = static_cast<float>(-sx * x);
        world.m[1][0] = static_cast<float>(sy * x);
        world.m[1][1] = static_cast<float>(sy * y);
        world.m[3]    = {pixel(position.x + x * center), pixel(position.y + y * center), z, 1.f};
        dest->quad(src, local, size, tint, math::mul(world, camera), true);
      }
      if (!straight) return;
      roll = beams.direction[slot];
    } else if (!delayed) {
      auto w = beams.width[slot];
      if (form == Beam::straight) {
        factors = {static_cast<float>(beams.growth[slot]), 1, 1};
        roll    = beams.direction[slot] + 270;
        rect    = subpixel ? RectI{} : RectI{-(w / 2), beams.length[slot], w / 2, 0};
      } else {
        factors   = {1, 1, 1};
        double dx = beams.tail_x[slot] - position.x, dy = beams.tail_y[slot] - position.y;
        rect = {-(w / 2), 0, w / 2, legacy_pixel(std::sqrt(dx * dx + dy * dy))};
        if (!extended) tint = modulate(tint, alpha, false);
      }
    }
  }
  auto matrix = [&](math::Vec3 f) {
    auto scale_matrix = math::scale(f.x, f.y, f.z);
    auto rot          = sprite_rotation(regular && !extended ? angle : math::Vec3{}, roll);
    auto translation  = math::translation(static_cast<float>(position.x), static_cast<float>(position.y), z);
    return math::mul(math::mul(math::mul(scale_matrix, rot), translation), camera);
  };
  if (!source_only && (regular || delayed || !extended) && (subpixel || extended)) {
    auto const half_width = regular ? 0.f : static_cast<float>(beams.width[slot] * .5);
    RectF      float_rect =
      regular || delayed ? shifted_rect(src)
      : form == Beam::straight
        ? RectF{-half_width, static_cast<float>(beams.length[slot]), half_width, 0}
        : RectF{
            -half_width,
            0,
            half_width,
            static_cast<float>(std::hypot(beams.tail_x[slot] - position.x, beams.tail_y[slot] - position.y))
          };
    dest->quad(src, float_rect, size, tint, matrix(factors), true);
  } else if (!source_only && (regular || delayed || !extended)) dest->quad(src, rect, size, tint, matrix(factors));
  if (!body_only && form == Beam::straight && beams.source[slot] && fade < 0) {
    auto const source_rect = source_only ? def.rect_at(age) : def.delay_rect;
    if (style && style->custom_spin) roll = style->velocity * age;
    auto const factor       = style ? static_cast<float>(style->source_x) : 1.f;
    auto       source_color = extended && style && style->tint ? style->tint : def.delay_color;
    if (extended && style && style->color_mix) {
      auto const base = source_color;
      source_color    = 0;
      for (unsigned shift{}; shift < 32; shift += 8)
        source_color |= (((base >> shift) & 255u) * ((color >> shift) & 255u) / 255u) << shift;
    }
    if (auto* source = batch(style && style->blend ? style->blend : (source_blend ? source_blend : mode))) {
      if (subpixel || extended) {
        float const half_source = static_cast<float>(beams.width[slot]) * (2.f / 3.f);
        source->quad(
          source_rect,
          RectF{-half_source, -half_source, half_source, half_source},
          size,
          source_color,
          matrix({factor, factor, 1}),
          true
        );
      } else {
        auto width = static_cast<int>(static_cast<std::int64_t>(beams.width[slot]) * 2 / 3);
        source->quad(source_rect, {-width, -width, width, width}, size, def.delay_color, matrix({factor, factor, 1}));
      }
    }
  }
}

auto ShotDraw::render_end(
  ShotDataEntry const&                        def,
  TextureSize                                 size,
  math::Mat4 const&                           camera,
  engine::FunctionRef<QuadBatchBuilder*(int)> batch
) const -> void {
  if (!style || !style->end || form != Beam::straight || fade >= 0 || !(size.width > 0 && size.height > 0)) return;
  auto* dest = batch(source_blend ? source_blend : (blend ? blend : 3));
  if (!dest) return;
  auto const [sine, cosine] = simd::sincos(beams.direction[slot] * std::numbers::pi / 180.);
  auto length               = beams.length[slot];
  auto translation          = math::translation(
    static_cast<float>(position.x + length * cosine), static_cast<float>(position.y + length * sine), z
  );
  auto const src  = def.rect_at(age);
  auto       tint = style->tint ? style->tint : def.delay_color;
  if (style->color_mix) {
    Color mixed{};
    for (unsigned shift = 0; shift < 32; shift += 8)
      mixed |= (((tint >> shift) & 255u) * ((color >> shift) & 255u) / 255u) << shift;
    tint = mixed;
  }
  float factor = static_cast<float>(style->source_y);
  auto  m      = math::mul(
    math::mul(
      math::mul(
        math::scale(factor, factor, 1),
        sprite_rotation(
          {},
          extended ? (style->custom_spin ? style->velocity * age : beams.direction[slot]) : beams.direction[slot] + 270
        )
      ),
      translation
    ),
    camera
  );
  if (subpixel || extended) {
    float w = static_cast<float>(beams.width[slot]) * (2.f / 3.f);
    dest->quad(src, RectF{-w, -w, w, w}, size, tint, m, true);
  } else {
    auto const w = static_cast<int>(std::int64_t{beams.width[slot]} * 2 / 3);
    dest->quad(src, {-w, -w, w, w}, size, tint, m);
  }
}

auto removal_mode(int type) -> Removal {
  switch (type) {
  case 3 : return Removal::immediate;
  case 4 : return Removal::fade;
  case 5 : return Removal::to_item;
  default: return Removal::none;
  }
}

namespace {
auto square(double x) { return x * x; }
}  // namespace

auto ShotGeometry::outside(RectI rect) const -> bool {
  auto out     = [&](double x, double y) { return x < rect.left || x > rect.right || y < rect.top || y > rect.bottom; };
  auto const x = pos.x, y = pos.y;
  if (form == Beam::normal) return out(x, y);
  if (form == Beam::curve) {
    if (!curve) return false;
    auto const& points = *curve;
    for (std::size_t n = 0; n < points.size(); ++n)
      if (!out(points[n].x, points[n].y)) return false;
    return extended || points.size() != 0;
  }

  auto   i  = slot;
  double ex = beams.tail_x[i], ey = beams.tail_y[i];
  if (extended) {
    if (form == Beam::straight) {
      ex = x + static_cast<float>(beams.length[i]) * beams.axis_x[i];
      ey = y + static_cast<float>(beams.length[i]) * beams.axis_y[i];
    }
    return out(x, y) && out(ex, ey);
  }
  if (form == Beam::straight) {
    auto dir = engine::simd::sincos(direction_vector(beams.direction[i]));
    ex       = legacy_pixel(x + legacy_pixel(beams.length[i] * dir.cosine));
    ey       = legacy_pixel(y + legacy_pixel(beams.length[i] * dir.sine));
  }
  return (x < rect.left && ex < rect.left)
      || (x > rect.right && ex > rect.right)
      || (y < rect.top && ey < rect.top)
      || (y > rect.bottom && ey > rect.bottom);
}

auto ShotGeometry::targets(HitShapes& out, ShotDataEntry const& entry, double spin, bool player_owned) const -> void {
  float const sx = style ? static_cast<float>(style->scale_x) : 1.f;
  float const sy = style ? static_cast<float>(style->scale_y) : 1.f;
  if (extended && form == Beam::normal) {
    auto const scale = (sx + sy) * .5f;
    if (std::abs(scale) < .01f) return;
    auto const fixed    = style ? enabled(style->fixed, entry.fixed_angle) : entry.fixed_angle;
    auto       rotation = fixed ? spin : spin + angle + 90.;
    if (style && style->angle_rounding > 0.)
      rotation = std::round(rotation / style->angle_rounding) * style->angle_rounding;
    auto const theta  = direction_vector(rotation);
    auto const [v, u] = simd::sincos(theta);
    for (auto const& src: entry.collisions) {
      if (src.radius <= 0) continue;
      auto const dx = static_cast<float>(src.dx), dy = static_cast<float>(src.dy);
      out.circles.push_back(
        {static_cast<float>(pos.x + (dx * u + dy * v) * scale),
         static_cast<float>(pos.y + (dx * v - dy * u) * scale),
         static_cast<float>(src.radius) * scale}
      );
    }
    return;
  }
  if (form == Beam::normal) {
    for (auto const& src: entry.collisions) {
      double x = src.dx, y = src.dy;
      if (x != 0 || y != 0) {
        auto       rotation = entry.fixed_angle ? spin : angle + 90 + spin;
        auto const d        = simd::sincos(radians(rotation));
        x                   = src.dx * d.cosine - (-src.dy) * d.sine;
        y                   = src.dx * d.sine + (-src.dy) * d.cosine;
      }
      out.circles.push_back({static_cast<float>(x + pos.x), static_cast<float>(y + pos.y), src.radius});
    }
    return;
  }

  auto i    = slot;
  auto line = [&](double x, double y, double ex, double ey) {
    if (extended) {
      out.lines.emplace_back(
        HitLine::Point{static_cast<float>(x), static_cast<float>(y)},
        HitLine::Point{static_cast<float>(ex), static_cast<float>(ey)},
        static_cast<float>(beams.hit_width[i]) * sx
      );
    } else out.lines.emplace_back(HitLine::Point{x, y}, HitLine::Point{ex, ey}, beams.hit_width[i]);
  };
  auto       x = pos.x, y = pos.y;
  auto const trim  = form == Beam::curve ? .02f : .1f;
  auto const front = style && style->custom_trim ? static_cast<float>(style->trim_start) : trim;
  auto const back  = style && style->custom_trim ? static_cast<float>(style->trim_end) : trim;
  if (extended && std::abs(sx) < .01f) return;
  if (extended && form != Beam::curve) {
    auto ex = beams.tail_x[i], ey = beams.tail_y[i];
    auto start = (1.f - (1.f - front) * sy) * .5f, end = (1.f - (1.f - back) * sy) * .5f;
    if (form == Beam::straight) {
      auto const length = static_cast<float>(beams.length[i]) * sy;
      if ((beams.growth[i] < 1. && !player_owned) || std::abs(length) < .01f) return;
      ex    = x + length * beams.axis_x[i];
      ey    = y + length * beams.axis_y[i];
      start = front * .5f;
      end   = back * .5f;
    }
    line(x + (ex - x) * start, y + (ey - y) * start, ex + (x - ex) * end, ey + (y - ey) * end);
    return;
  }
  if (form == Beam::curve) {
    if (!curve) return;
    auto const& points = *curve;
    if (extended && std::abs(sy) < .01f) return;
    auto const start = std::trunc(static_cast<float>(points.size()) * (front * .5f));
    auto const end   = std::trunc(static_cast<float>(points.size()) * (.5f + (1.f - back) * .5f));
    for (std::size_t n = 1; n < points.size(); ++n) {
      auto const index = static_cast<float>(n - 1);
      if (extended && (index < start || index > end)) continue;
      line(points[n - 1].x, points[n - 1].y, points[n].x, points[n].y);
    }
    if (style && style->tip_connect && points.size() > 1) {
      auto const last{points[points.size() - 1]};
      line(last.x, last.y, points[0].x, points[0].y);
    }
  } else if (form == Beam::straight) {
    if (beams.growth[i] < 1. && !player_owned) return;
    auto       d      = engine::simd::sincos(direction_vector(beams.direction[i]));
    auto const length = std::ranges::max(static_cast<double>(beams.length[i]) - beams.trim_end[i], 0.);
    line(
      legacy_pixel(x + beams.trim_start[i] * d.cosine),
      legacy_pixel(y + beams.trim_start[i] * d.sine),
      legacy_pixel(x + legacy_pixel(length * d.cosine)),
      legacy_pixel(y + legacy_pixel(length * d.sine))
    );
  } else {
    auto ex = beams.tail_x[i], ey = beams.tail_y[i];
    int  length = legacy_pixel(std::sqrt(square(ex - x) + square(ey - y)));
    int  start = std::ranges::min(length, beams.trim_start[i]), end = std::ranges::min(length, beams.trim_end[i]);
    auto d = engine::simd::sincos(direction_vector(angle));
    line(
      legacy_pixel(x - start * d.cosine),
      legacy_pixel(y - start * d.sine),
      legacy_pixel(ex + end * d.cosine),
      legacy_pixel(ey + end * d.sine)
    );
  }
}

auto ShotGeometry::convert(
  bool                                      ready,
  engine::FunctionRef<void(double, double)> emit,
  engine::FunctionRef<void(double, double)> reward
) const -> void {
  if (form == Beam::normal) {
    auto const px = extended ? pos.x : static_cast<double>(legacy_pixel(pos.x));
    auto const py = extended ? pos.y : static_cast<double>(legacy_pixel(pos.y));
    emit(px, py);
    reward(px, py);
    return;
  }
  if (form == Beam::curve) {
    if (!curve) return;
    auto points = *curve;
    if (extended) {
      auto const spacing = static_cast<float>(beams.item_spacing[slot]);
      if (!(spacing > 0) || points.size() < 2) return;
      auto const count = points.size() - (style && style->tip_connect ? 0u : 1u);
      float      accumulated{};
      for (std::size_t n{}; n < count; ++n) {
        auto const a = points[n], b = points[(n + 1) % points.size()];
        auto const x = static_cast<float>(a.x), y = static_cast<float>(a.y);
        auto const dx = static_cast<float>(b.x) - x, dy = static_cast<float>(b.y) - y;
        auto const distance = std::hypot(dx, dy);
        accumulated        += distance;
        float offset{};
        while (accumulated >= spacing) {
          auto const next = accumulated - spacing;
          if (!(next < accumulated)) return;
          auto const t  = spacing >= distance ? 0.f : offset / distance;
          auto const px = x + dx * t, py = y + dy * t;
          emit(px, py);
          if (ready) reward(px, py);
          accumulated = next;
          offset     += spacing;
        }
      }
      return;
    }
    for (std::size_t n = 0; n < points.size(); ++n) {
      auto p = points[n];
      emit(p.x, p.y);
      if (ready) reward(p.x, p.y);
    }
    return;
  }

  auto i = slot;
  auto x = pos.x, y = pos.y;
  bool loose = form == Beam::loose;
  if (extended) {
    auto const distance = loose ? beams.distance[i] : static_cast<double>(beams.length[i]);
    auto const step     = beams.item_spacing[i];
    auto const dx = loose ? -beams.axis_x[i] : beams.axis_x[i], dy = loose ? -beams.axis_y[i] : beams.axis_y[i];
    if (!(step > 0) || !std::isfinite(distance)) return;
    double offset{};
    while (offset < distance && offset + step > offset) {
      auto const px = x + offset * dx, py = y + offset * dy;
      emit(px, py);
      if (ready) reward(px, py);
      offset += step;
    }
    return;
  }
  double distance =
    loose ? legacy_pixel(std::sqrt(square(beams.tail_x[i] - x) + square(beams.tail_y[i] - y))) : beams.length[i];
  auto d = engine::simd::sincos(direction_vector(loose ? angle : beams.direction[i]));
  engine::world::BeamConversion{
    legacy_pixel(x),
    legacy_pixel(y),
    distance,
    static_cast<double>(beams.item_spacing[i]),
    loose ? -d.cosine : d.cosine,
    loose ? -d.sine : d.sine,
    ready
  }
    .run(emit, reward);
}
}  // namespace engine::stg
