export module dnc.engine.graphics.com;
import std;

export namespace engine::graphics::detail {
template<class object_type>
class Com {
 public:
  Com() noexcept = default;

  ~Com() noexcept { reset(); }

  Com(Com&& other) noexcept: ptr_(std::exchange(other.ptr_, nullptr)) {}

  auto operator=(Com&& other) noexcept -> Com& {
    if (this != &other) {
      reset();
      ptr_ = std::exchange(other.ptr_, nullptr);
    }
    return *this;
  }

  auto reset() noexcept -> void {
    if (ptr_) ptr_->lpVtbl->Release(ptr_);
    ptr_ = nullptr;
  }

  [[nodiscard]] explicit operator bool() const noexcept { return ptr_ != nullptr; }

  [[nodiscard]] auto get() const noexcept -> object_type* { return ptr_; }

  [[nodiscard]] auto put() noexcept -> object_type** {
    reset();
    return &ptr_;
  }

  [[nodiscard]] auto address() noexcept -> void** { return reinterpret_cast<void**>(put()); }

 private:
  object_type* ptr_{};
};
}  // namespace engine::graphics::detail
