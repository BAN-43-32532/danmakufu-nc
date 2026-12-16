#pragma once
#include <array>
#include <coroutine>
#include <memory>
#include <span>
#include <vector>

#include "FrameProfile.hpp"
import dnh.engine.ecs;

namespace woo {
// Borrowed from the SDL session only on its main thread.
struct BatchContext {
  engine::simd::Plan                       plan;
  engine::jobs::JobSystem*                 jobs{};
  static inline thread_local BatchContext* active{};

  BatchContext(engine::simd::Plan selected, engine::jobs::JobSystem& pool): plan(selected), jobs(&pool) {
    active = this;
  }

  ~BatchContext() { active = nullptr; }
};
}  // namespace woo
