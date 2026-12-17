namespace {
using Bits = std::uint64_t;

template<bool Tail>
struct Slice {
  std::size_t i, count;

  [[gnu::always_inline]] inline auto read(Column const& a) const -> D {
    if constexpr (!Tail) return D::read(a.data() + i);
    alignas(64) std::array<double, width> tmp{};
    std::copy_n(a.data() + i, count, tmp.data());
    return D::read(tmp.data());
  }

  [[gnu::always_inline]] inline auto write(Column& a, D x) const -> void {
    if constexpr (!Tail) x.write(a.data() + i);
    else {
      alignas(64) std::array<double, width> tmp{};
      x.write(tmp.data());
      std::copy_n(tmp.data(), count, a.data() + i);
    }
  }

  [[gnu::always_inline]] inline auto live() const -> Bits { return (Bits{1} << count) - 1; }
};

template<class Fn>
[[gnu::always_inline]] inline auto batches(std::size_t n, Fn fn) -> void {
  std::size_t i = 0;
  for (; i + width <= n; i += width) fn(Slice<false>{i, width});
  if constexpr (width > 1) {
    if (i < n) fn(Slice<true>{i, n - i});
  }
}

[[gnu::always_inline]] inline auto speed(D v, D a, D cap) -> D {
  auto t = v + a;
  return choose(a == 0., v, choose(a > 0., choose(t < cap, t, cap), choose(a < 0., choose(t > cap, t, cap), t)));
}

[[gnu::always_inline]] inline auto clip(D x, D y, Bounds const& r) -> Bits {
  return mask_of((x < r.left) | (x > r.right) | (y < r.top) | (y > r.bottom));
}

[[gnu::always_inline]] inline auto emit(Hits& out, Bits bits, std::size_t i) -> void {
  while (bits) {
    out.ids[out.count++] = static_cast<std::uint32_t>(i + static_cast<unsigned>(std::countr_zero(bits)));
    bits                &= bits - 1;
  }
}

// Select one compiled loop per block. The linear kernel has no angle column.
template<bool PolarMotion, class Fn>
[[gnu::always_inline]] inline auto select_mode(MotionMode mode, Fn fn) -> void {
  auto select_angle = [&]<bool Constant, bool Frozen> [[gnu::always_inline]] () {
    if constexpr (PolarMotion) {
      if (mode.constant_angle) return fn.template operator()<Constant, true, Frozen>();
    }
    fn.template operator()<Constant, false, Frozen>();
  };
  if (mode.frozen) {
    if (mode.constant_speed) return select_angle.template operator()<true, true>();
    return select_angle.template operator()<false, true>();
  }
  if (mode.constant_speed) return select_angle.template operator()<true, false>();
  select_angle.template operator()<false, false>();
}

template<bool Frozen>
[[gnu::always_inline]] inline auto held(Mask const* bits, std::size_t i) -> Bits {
  if constexpr (Frozen) return ((*bits)[i / 64] >> (i % 64)) & ((Bits{1} << width) - 1);
  return 0;
}

template<bool Frozen>
[[gnu::always_inline]] inline auto commit(Bits bits, D old, D updated) -> D {
  if constexpr (Frozen) return preserve(bits, old, updated);
  return updated;
}

struct Logic {
  [[gnu::always_inline]] static inline auto coast(Linear& b, Bounds const& r, Mask& m, std::size_t n) noexcept -> void {
    batches(n, [&] [[gnu::always_inline]] (auto batch) {
      auto const x = batch.read(b.x) + batch.read(b.vx);
      auto const y = batch.read(b.y) + batch.read(b.vy);
      batch.write(b.x, x);
      batch.write(b.y, y);
      m[batch.i / 64] |= (clip(x, y, r) & batch.live()) << (batch.i % 64);
    });
  }

  [[gnu::always_inline]] static inline auto
  linear(Linear& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) noexcept -> void {
    select_mode<false>(mode, [&]<bool Constant, bool, bool Frozen> [[gnu::always_inline]] () {
      batches(n, [&] [[gnu::always_inline]] (auto batch) {
        auto const frozen = held<Frozen>(mode.frozen, batch.i);
        auto       vx = batch.read(b.vx), vy = batch.read(b.vy);
        if constexpr (!Constant) {
          vx = commit<Frozen>(frozen, vx, speed(vx, batch.read(b.ax), batch.read(b.limit_x)));
          vy = commit<Frozen>(frozen, vy, speed(vy, batch.read(b.ay), batch.read(b.limit_y)));
          batch.write(b.vx, vx);
          batch.write(b.vy, vy);
        }
        auto const x0 = batch.read(b.x), y0 = batch.read(b.y);
        auto const x = commit<Frozen>(frozen, x0, x0 + vx), y = commit<Frozen>(frozen, y0, y0 + vy);
        batch.write(b.x, x);
        batch.write(b.y, y);
        m[batch.i / 64] |= (clip(x, y, r) & batch.live()) << (batch.i % 64);
      });
    });
  }

  [[gnu::always_inline]] static inline auto
  circles(Circles const& p, Circle const& q, Hits& out, std::size_t n) noexcept -> void {
    batches(n, [&] [[gnu::always_inline]] (auto batch) {
      D x = batch.read(p.x) - q.x, y = batch.read(p.y) - q.y, r = batch.read(p.r) + q.r;
      emit(out, mask_of(x * x + y * y <= r * r) & batch.live(), batch.i);
    });
  }

  [[gnu::always_inline]] static inline auto
  chain(Circles const& p, std::span<Segment const> lines, Hits& out, std::size_t n) noexcept -> void {
    Mask accepted{};
    for (auto const& s: lines) {
      D dx(s.dx), dy(s.dy), l(s.length), a(s.unit_x), b(s.unit_y);
      batches(n, [&] [[gnu::always_inline]] (auto batch) {
        D    px = batch.read(p.x), py = batch.read(p.y), r = batch.read(p.r);
        D    x = px - s.x, y = py - s.y, u = px - s.u, v = py - s.v;
        D    d = x * a + y * b, rx = x - d * a, ry = y - d * b;
        auto end                = (root(x * x + y * y) <= r) | (root(u * u + v * v) <= r);
        auto reject             = (dx * x + dy * y < 0.) | (dx * u + dy * v > 0.) | (l <= 0.);
        auto hits               = mask_of(end) | (mask_of(root(rx * rx + ry * ry) < r + s.width) & ~mask_of(reject));
        accepted[batch.i / 64] |= (hits & batch.live()) << (batch.i % 64);
      });
    }
    for (std::size_t i = 0; i < n; i += 64) emit(out, accepted[i / 64], i);
  }
};
}  // namespace
