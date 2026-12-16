// The algorithm sees only D, its comparisons, select and sqrt.
// No conversion to the raw batch and no way to use ADL for transcendental functions.
namespace {
struct D {
 private:
  Native value;

 public:
  [[gnu::always_inline]] inline D(double x): value(x) {}

  [[gnu::always_inline]] explicit inline D(Native const& x): value(x) {}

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

constexpr auto width = Native::size;
}  // namespace
