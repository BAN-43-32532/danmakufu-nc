#pragma once
#include <unknwn.h>
#include <utility>

namespace engine::graphics::detail {
template<class object_type>
class Com {
 public:
  Com() = default;

  ~Com() { reset(); }

  Com(Com&& other) noexcept: ptr_(std::exchange(other.ptr_, nullptr)) {}

  auto operator=(Com&& other) noexcept -> Com& {
    if (this != &other) {
      reset();
      ptr_ = std::exchange(other.ptr_, nullptr);
    }
    return *this;
  }

  auto reset() -> void {
    if (ptr_) IUnknown_Release(reinterpret_cast<IUnknown*>(ptr_));
    ptr_ = nullptr;
  }

  explicit operator bool() const { return ptr_ != nullptr; }

  auto get() const -> object_type* { return ptr_; }

  auto put() -> object_type** {
    reset();
    return &ptr_;
  }

  auto address() -> void** { return reinterpret_cast<void**>(put()); }

 private:
  object_type* ptr_{};
};
}  // namespace engine::graphics::detail
