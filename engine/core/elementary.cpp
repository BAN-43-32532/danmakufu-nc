module dnc.engine.core.math;
import std;
import dnc.engine.simd;

namespace engine::math {
extern "C" double cr_tan(double x);

auto tan(double x) noexcept -> double { return cr_tan(x); }

extern "C" double cr_atan(double x);

auto atan(double x) noexcept -> double { return cr_atan(x); }

extern "C" double cr_asin(double x);

auto asin(double x) noexcept -> double { return cr_asin(x); }

extern "C" double cr_acos(double x);

auto acos(double x) noexcept -> double { return cr_acos(x); }

extern "C" double cr_atan2(double x, double y);

auto atan2(double x, double y) noexcept -> double { return cr_atan2(x, y); }

extern "C" double cr_log(double x);

auto log(double x) noexcept -> double { return cr_log(x); }

extern "C" double cr_log10(double x);

auto log10(double x) noexcept -> double { return cr_log10(x); }

extern "C" double cr_pow(double x, double y);

auto pow(double x, double y) noexcept -> double {
  // Keep the reference sign and payload for NaNs, including signaling inputs.
  if (std::isnan(x)) return cr_pow(x, y);
  if (y == 2.) return x * x;
  if (y == 0.5) {
    if (x == 0.) return 0.;
    if (x > 0.) return std::sqrt(x);
  }
  if (y == 1.) return x;
  if (y == 0.) return 1.;
  if (y == -1.) return 1. / x;
  return cr_pow(x, y);
}

auto sin(double x) noexcept -> double { return simd::sincos(x).sine; }

auto cos(double x) noexcept -> double { return simd::sincos(x).cosine; }
}  // namespace engine::math
