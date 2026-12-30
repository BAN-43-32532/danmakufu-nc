module dnc.engine.stg.shot;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.math;

namespace engine::stg {
auto Pickup::collect(ItemCallbacks cb) const -> void {
  if (!user && type == score_popup) return;
  bool const automatic = !user && type == bonus;
  if (user || (type >= power && type <= point_small) || automatic) {
    if (show_score || automatic) cb.popup(value);
    cb.score(value);
  }
  if (!automatic) cb.notify(type, user);
  cb.erase();
}

auto Collection::attracts(Collector const& c, Position p, int type, ItemOptions const& rule) const -> bool {
  auto const flags = static_cast<unsigned>(rule.mask);
  if ((flags & 2u) && (all || types.contains(type))) return true;
  if ((flags & 4u) && c.auto_collect_line >= 0 && c.player.y <= c.auto_collect_line) return true;
  if (!(flags & 8u)) return false;
  for (auto circle: circles) {
    auto x = p.x - circle.center.x, y = p.y - circle.center.y;
    if (std::sqrt(x * x + y * y) <= circle.radius) return true;
  }
  return false;
}

auto ItemFrame::outside(TextureSize screen) const -> bool {
  return position.x < -64 || position.x > screen.width + 64 || position.y > screen.height + 64;
}

auto item_icon(int type, Position position) -> ItemIcon {
  double                         y = position.y;
  constexpr std::array<RectI, 5> images{
    {{1, 1, 16, 16}, {20, 1, 35, 16}, {40, 1, 55, 16}, {1, 20, 16, 35}, {20, 20, 35, 35}}
  };
  constexpr std::array<Color, 4> colors{0xffec00ecu, 0xff00a000u, 0xffd10000u, 0xff0000a0u};
  auto   index = type >= extra_life && type <= point_small ? static_cast<unsigned>(type - extra_life) / 2u : 4u;
  double scale = type == bonus || (type >= extra_life && type <= point_small && type % 2 != 0) ? .75 : 1.;
  if (y <= 0 && index < 4)
    return {
      {113, 1, 126, 10},
      scale, 6, colors[index]
    };
  return {images[index], scale, y, 0xffffffffu};
}

auto digits(std::int64_t score, Position pos, engine::FunctionRef<void(Digit)> emit) -> void {
  if (score < 0) score = 0;
  std::array<int, 20> numbers{};
  unsigned            count{};
  do {
    numbers[count++] = static_cast<int>(score % 10);
    score           /= 10;
  } while (score != 0);
  for (unsigned i = 0; i < count; ++i) {
    int n = numbers[count - i - 1] * 36;
    emit({
      {n, 0, n + 35, 31},
      pos.x + i * 7, pos.y, pos.x + (i + 1) * 7, pos.y + 14
    });
  }
}

auto
ItemDraw::render(ItemDataEntry const& entry, TextureSize size, math::Mat4 const& camera, QuadBatchBuilder& batch) const
  -> void {
  auto       src         = entry.rect_at(age);
  auto const half_height = [](RectI rectangle) {
    // Both sprite formats place the indicator at an integral half height.
    auto const pixels = (static_cast<std::int64_t>(rectangle.bottom) - rectangle.top) / 2;
    return static_cast<float>(pixels);
  };
  float const half  = half_height(src);
  bool const  above = static_cast<float>(position.y) + half <= 0;
  if (above) {
    if (batch.extended && !entry.has_out) return;
    src = entry.out_rect;
  }
  auto const  scaling    = above ? math::identity() : math::scale(scale.x, scale.y, scale.z);
  auto const  rotation   = above ? math::identity() : sprite_rotation(batch.extended ? math::Vec3{} : angle, angle.z);
  float const center     = batch.extended ? half : half_height(src);
  auto        coordinate = [this, &batch](double v) {
    auto const value = static_cast<float>(v);
    if (!snap) return value;
    return batch.extended ? std::round(value) : static_cast<float>(std::trunc(v));
  };
  auto       translation = math::translation(coordinate(position.x), above ? center : coordinate(position.y), z);
  auto       matrix      = math::mul(math::mul(math::mul(scaling, rotation), translation), camera);
  auto const tint        = batch.extended ? scale_alpha(color, static_cast<float>(entry.alpha) / 255.f)
                                          : modulate(color, entry.alpha / 255., blend != 2);
  if (subpixel || batch.extended) batch.quad(src, centered_f(src), size, tint, matrix, true);
  else batch.quad(src, centered(src), size, tint, matrix);
}
}  // namespace engine::stg
