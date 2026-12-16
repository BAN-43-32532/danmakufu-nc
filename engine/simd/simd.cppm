module;
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
export module dnh.engine.simd;

export namespace engine::simd {
enum class tier : std::uint8_t { scalar, sse2, sse41, avx2, avx512 };

struct Capabilities {
  bool sse2{}, sse41{}, avx2{}, avx512{}, fma{};
};

[[nodiscard]] auto           capabilities() noexcept -> Capabilities;
[[nodiscard]] auto           name(tier value) noexcept -> std::string_view;
inline constexpr std::size_t capacity = 256;

struct alignas(64) Column: std::array<double, capacity> {};

using Mask = std::array<std::uint64_t, 4>;

struct Bounds {
  double left{}, top{}, right{}, bottom{};
};

struct alignas(64) Linear {
  Column x, y, vx, vy, ax, ay, limit_x, limit_y;
};

struct alignas(64) Polar {
  Column x, y, degrees, turn, speed, accel, limit, radians;
};

static_assert(sizeof(Linear) == 16384 && sizeof(Polar) == 16384);

struct alignas(64) Circles {
  Column x, y, r;
};

struct Circle {
  double x, y, r;
};

struct Segment {
  struct Point {
    double x, y;
  };

  double const x, y, u, v, width, dx, dy, length, unit_x, unit_y;
  Segment(Point start, Point end, double thickness) noexcept;
};

struct Hits {
  std::array<std::uint32_t, capacity> ids;
  std::size_t                         count{};
};

struct alignas(64) Waves {
  Column sine, cosine;
};

struct Statistics {
  std::size_t fallback{};
};

struct Pair {
  double sine, cosine;
};

[[nodiscard]] auto reference(double x) noexcept -> Pair;
[[nodiscard]] auto sincos(double x) noexcept -> Pair;

struct Mix {
  std::span<float const> source, gains;
  std::span<float>       output;
};

struct Visual {
  std::span<float const> x, y, z;
  std::span<float>       u, v, w;
  std::array<float, 12>  matrix;
};

[[nodiscard]] constexpr auto media_tier(tier logic, Capabilities caps) noexcept -> tier {
  if ((logic == tier::avx2 || logic == tier::avx512) && !caps.fma) {
    if (caps.sse41) return tier::sse41;
    return caps.sse2 ? tier::sse2 : tier::scalar;
  }
  return logic;
}

// Four columns of direct-mapped entries cost 24 KiB, below a 32 KiB L1D.
// Exact binary64 keys only. Each cache belongs to a single serial consumer.
class WaveCache {
  friend class Plan;

  struct Entry {
    std::uint64_t key{};
    Pair          wave{0., 1.};  // key zero is +0
  };

  std::array<Entry, capacity * 4> entries_;
};

class Plan {
  tier level_;
  tier media_{tier::scalar};

 public:
  Plan() noexcept;
  [[nodiscard]] auto select(std::string_view requested) noexcept -> bool;

  [[nodiscard]] auto level() const noexcept -> tier { return level_; }

  auto linear(Linear& block, Bounds const& bounds, Mask& outside, std::size_t count = capacity) const noexcept -> void;
  auto polar(
    Polar&        block,
    Bounds const& bounds,
    Mask&         outside,
    std::size_t   count = capacity,
    WaveCache*    cache = nullptr
  ) const noexcept -> Statistics;
  auto sincos(Column const& angles, Waves& result, std::size_t count = capacity) const noexcept -> Statistics;
  auto circles(Circles const& input, Circle const& target, Hits& hits, std::size_t count = capacity) const noexcept
    -> void;
  auto chain(
    Circles const&           input,
    std::span<Segment const> segments,
    Hits&                    hits,
    std::size_t              count = capacity
  ) const noexcept -> void;
  auto               gain(std::span<float> rates) const noexcept -> void;
  [[nodiscard]] auto mix(Mix const& samples) const noexcept -> bool;
  [[nodiscard]] auto transform(Visual const& points) const noexcept -> bool;
  [[nodiscard]] auto
  interpolate(std::span<float const> a, std::span<float const> b, float t, std::span<float> out) const noexcept -> bool;
};
}  // namespace engine::simd

namespace engine::simd::detail {
template<tier Level>
struct Implementation;

template<tier Level>
struct Kernel {
  static auto linear(Linear&, Bounds const&, Mask&, std::size_t) noexcept -> void;
  static auto angles(Polar&, std::size_t) noexcept -> void;
  static auto integrate(Polar&, Waves const&, Bounds const&, Mask&, std::size_t) noexcept -> void;
  static auto candidate(Column const&, Waves&, Mask&, std::size_t) noexcept -> void;
  static auto circles(Circles const&, Circle const&, Hits&, std::size_t) noexcept -> void;
  static auto chain(Circles const&, std::span<Segment const>, Hits&, std::size_t) noexcept -> void;
};
template<tier Level>
struct MediaImplementation;

template<tier Level>
struct MediaKernel {
  static auto gain(std::span<float>) noexcept -> void;
  static auto mix(Mix const&) noexcept -> void;
  static auto transform(Visual const&) noexcept -> void;
  static auto interpolate(std::span<float const>, std::span<float const>, float, std::span<float>) noexcept -> void;
};
// Each specialization is instantiated only in its own target-specific TU.
extern template struct Kernel<tier::scalar>;
extern template struct Kernel<tier::sse2>;
extern template struct Kernel<tier::sse41>;
extern template struct Kernel<tier::avx2>;
extern template struct Kernel<tier::avx512>;
extern template struct MediaKernel<tier::scalar>;
extern template struct MediaKernel<tier::sse2>;
extern template struct MediaKernel<tier::sse41>;
extern template struct MediaKernel<tier::avx2>;
extern template struct MediaKernel<tier::avx512>;
auto finish(Column const&, Waves&, Mask const&, std::size_t) noexcept -> Statistics;
}  // namespace engine::simd::detail
