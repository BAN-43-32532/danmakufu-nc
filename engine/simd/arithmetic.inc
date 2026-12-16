// The algorithm sees only D, its comparisons, select and sqrt.
// No conversion to the raw batch and no way to use ADL for transcendental functions.
namespace {
struct D {
 private:
  Native value;

 public:
  [[gnu::always_inline]] inline D(double x): value(x) {}

  [[gnu::always_inline]] explicit inline D(Native const& x): value(x) {}

  // Round to 26 significant bits. The remaining signed part has at most 26 bits.
  [[gnu::always_inline]] friend inline auto high(D a) -> D {
    auto const     bits = xsimd::bitwise_cast<std::uint64_t>(a.value);
    constexpr auto unit = std::uint64_t{1} << 27u;
    return D(xsimd::bitwise_cast<double>((bits + unit / 2) & ~(unit - 1)));
  }

  [[gnu::always_inline]] friend inline auto quadrant(D packed, D& sine, D& cosine) -> void {
    // Adding the rounding bias leaves the quadrant in the two low bits.
    auto const bits = xsimd::bitwise_cast<std::uint64_t>(packed.value);
    auto const odd  = (bits & std::uint64_t{1}) != std::uint64_t{0};
    auto const s    = xsimd::bitwise_cast<std::uint64_t>(sine.value);
    auto const c    = xsimd::bitwise_cast<std::uint64_t>(cosine.value);
    auto const sign = (bits >> 1) << 63;
    sine            = D(xsimd::bitwise_cast<double>(xsimd::select(odd, c, s) ^ sign));
    cosine          = D(xsimd::bitwise_cast<double>(xsimd::select(odd, s, c) ^ sign ^ (bits << 63)));
  }

  [[gnu::always_inline]] static inline auto read(double const* p) -> D { return D(Native::load_aligned(p)); }

  [[gnu::always_inline]] inline auto write(double* p) const -> void { value.store_aligned(p); }

  [[gnu::always_inline]] friend inline auto operator+(D a, D b) -> D { return D(a.value + b.value); }

  [[gnu::always_inline]] friend inline auto operator-(D a, D b) -> D { return D(a.value - b.value); }

  [[gnu::always_inline]] friend inline auto operator*(D a, D b) -> D { return D(a.value * b.value); }

  [[gnu::always_inline]] friend inline auto operator/(D a, D b) -> D { return D(a.value / b.value); }

  [[gnu::always_inline]] friend inline auto operator-(D a) -> D { return D(-a.value); }

  [[gnu::always_inline]] friend inline auto operator<(D a, D b) { return a.value < b.value; }

  [[gnu::always_inline]] friend inline auto operator>(D a, D b) { return a.value > b.value; }

  [[gnu::always_inline]] friend inline auto operator==(D a, D b) { return a.value == b.value; }

  [[gnu::always_inline]] friend inline auto operator<=(D a, D b) { return a.value <= b.value; }

  [[gnu::always_inline]] friend inline auto root(D a) -> D { return D(xsimd::sqrt(a.value)); }

  [[gnu::always_inline]] friend inline auto choose(Native::batch_bool_type const& m, D a, D b) -> D {
    return D(xsimd::select(m, a.value, b.value));
  }
};

[[gnu::always_inline]] inline auto mask_of(Native::batch_bool_type const& m) -> std::uint64_t { return m.mask(); }

[[gnu::always_inline]] inline auto preserve(std::uint64_t bits, D old, D updated) -> D {
  if (!bits) return updated;
  return choose(Native::batch_bool_type::from_mask(bits), old, updated);
}

constexpr auto width = Native::size;
}  // namespace
