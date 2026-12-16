template<tier Level>
auto Kernel<Level>::linear(Linear& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) noexcept -> void {
  Implementation<Level>::linear(b, r, m, n, mode);
}

template<tier Level>
auto Kernel<Level>::coast(Linear& b, Bounds const& r, Mask& m, std::size_t n) noexcept -> void {
  Implementation<Level>::coast(b, r, m, n);
}

template<tier Level>
auto Kernel<Level>::polar(Polar& b, Bounds const& r, Mask& m, std::size_t n, MotionMode mode) noexcept -> Statistics {
  Mask pending{};
  auto update = [&] [[gnu::always_inline]] (auto batch) {
    auto       a      = batch.read(b.degrees);
    auto const frozen = batch.frozen(mode);
    if (!mode.constant_angle) {
      auto const turn = batch.read(b.turn);
      a               = preserve(frozen, a, choose(turn == 0., a, a + turn));
      batch.write(b.degrees, a);
    }
    D const    radians = a * 0x1.921fb54442d18p1 / 180.;
    Result     wave{0., 0.};
    auto const uncertain   = evaluate(radians, wave) & batch.live();
    // Leave the original position of uncertain lanes intact. Only the cold exit
    // recomputes their angles and final clip bits after the last vector batch.
    auto const repair      = uncertain & ~frozen;
    pending[batch.i / 64] |= repair << (batch.i % 64);
    auto v                 = batch.read(b.speed);
    if (!mode.constant_speed) {
      v = preserve(frozen, v, speed(v, batch.read(b.accel), batch.read(b.limit)));
      batch.write(b.speed, v);
    }
    auto const x0 = batch.read(b.x), y0 = batch.read(b.y);
    auto const x = preserve(frozen | repair, x0, x0 + v * wave.cosine);
    auto const y = preserve(frozen | repair, y0, y0 + v * wave.sine);
    batch.write(b.x, x);
    batch.write(b.y, y);
    m[batch.i / 64] |= (clip(x, y, r) & batch.live()) << (batch.i % 64);
  };
  batches(n, update);
  if ((pending[0] | pending[1] | pending[2] | pending[3]) != 0) [[unlikely]]
    return detail::finish(b, r, m, pending);
  return {};
}

template<tier Level>
auto Kernel<Level>::candidate(Column const& a, Waves& w, Mask& m, std::size_t n) noexcept -> void {
  Implementation<Level>::candidate(a, w, m, n);
}

template<tier Level>
auto Kernel<Level>::circles(Circles const& p, Circle const& c, Hits& out, std::size_t n) noexcept -> void {
  Implementation<Level>::circles(p, c, out, n);
}

template<tier Level>
auto Kernel<Level>::chain(Circles const& p, std::span<Segment const> lines, Hits& out, std::size_t n) noexcept -> void {
  Implementation<Level>::chain(p, lines, out, n);
}
