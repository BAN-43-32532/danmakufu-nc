module dnc.engine.script.dx_bindings;
import std;

namespace engine::script {
auto argb(int alpha, int red, int green, int blue) noexcept -> std::uint32_t {
  return (static_cast<unsigned>(alpha) << 24U)
       | ((static_cast<unsigned>(red) & 255U) << 16U)
       | ((static_cast<unsigned>(green) & 255U) << 8U)
       | (static_cast<unsigned>(blue) & 255U);
}

auto square(int n) noexcept -> double { return static_cast<double>(n) * n; }
}  // namespace engine::script
