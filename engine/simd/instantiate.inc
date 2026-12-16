template<tier Level>
auto Kernel<Level>::linear(Linear& b, Bounds const& r, Mask& m, std::size_t n) noexcept -> void {
  Implementation<Level>::linear(b, r, m, n);
}

template<tier Level>
auto Kernel<Level>::angles(Polar& b, std::size_t n) noexcept -> void {
  Implementation<Level>::angles(b, n);
}

template<tier Level>
auto Kernel<Level>::integrate(Polar& b, Waves const& waves, Bounds const& r, Mask& m, std::size_t n) noexcept -> void {
  Implementation<Level>::integrate(b, waves, r, m, n);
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
