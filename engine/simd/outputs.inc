template<tier Level>
auto MediaKernel<Level>::gain(std::span<float> a) noexcept -> void {
  MediaImplementation<Level>::gain(a);
}

template<tier Level>
auto MediaKernel<Level>::mix(Mix const& m) noexcept -> void {
  MediaImplementation<Level>::mix(m);
}

template<tier Level>
auto MediaKernel<Level>::transform(Visual const& v) noexcept -> void {
  MediaImplementation<Level>::transform(v);
}

template<tier Level>
auto MediaKernel<Level>::interpolate(
  std::span<float const> a,
  std::span<float const> b,
  float                  t,
  std::span<float>       out
) noexcept -> void {
  MediaImplementation<Level>::interpolate(a, b, t, out);
}
