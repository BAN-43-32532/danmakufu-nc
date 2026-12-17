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
  return Implementation<Level>::polar(b, r, m, n, mode);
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
