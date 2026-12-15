#pragma once

import dnh.engine.math;

namespace woo {
// Preserve D3DX's single-precision conversion factor even for double angles.
constexpr auto radians(auto degrees) noexcept -> decltype(degrees * 1.f) {
  return degrees * (3.141592654f / 180.f);
}

constexpr auto rotation(float yaw, float pitch, float roll) noexcept -> engine::math::Mat4 {
  namespace m = engine::math;
  return m::mul(m::mul(m::rotation_z(roll), m::rotation_x(pitch)), m::rotation_y(yaw));
}

constexpr auto matrix(auto const& camera) noexcept -> engine::math::Mat4 {
  engine::math::Mat4 result;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) result.m[i][j] = camera.m[i][j];
  return result;
}

template<class position_type>
constexpr auto transform(position_type position, engine::math::Mat4 const& mat) -> position_type {
  auto const p = engine::math::mul(engine::math::Vec4{position.x, position.y, position.z, 1}, mat);
  return {p.x, p.y, p.z, p.w};
}

constexpr auto focus(auto const& position) -> engine::math::Vec2 { return {position.x, position.y}; }
}  // namespace woo
