export module dnc.engine.core.callback;
import std;

export namespace engine {
// Job and client copies share only the immutable closure. The final queued
// job or owning client releases it. Synchronous borrows use function_ref.
template<class Signature>
class Callback;

template<class R, class... Args>
class Callback<R(Args...)> {
  std::shared_ptr<void const> owner_;
  R                           (*invoke_)(void const*, Args...){};

 public:
  Callback() noexcept                                   = default;
  Callback(Callback const&) noexcept                    = default;
  auto operator=(Callback const&) noexcept -> Callback& = default;

  Callback(Callback&& other) noexcept:
    owner_{std::move(other.owner_)}, invoke_{std::exchange(other.invoke_, nullptr)} {}

  auto operator=(Callback&& other) noexcept -> Callback& {
    if (this != &other) {
      owner_  = std::move(other.owner_);
      invoke_ = std::exchange(other.invoke_, nullptr);
    }
    return *this;
  }

  [[nodiscard]] explicit operator bool() const noexcept { return invoke_ != nullptr; }

  template<class F>
  auto emplace(F fn) -> void {
    *this = Callback{std::move(fn)};
  }

  auto reset() noexcept -> void { *this = Callback{}; }

  template<class F>
  requires std::is_invocable_r_v<R, F const&, Args...> && (!std::same_as<F, Callback>) explicit Callback(F fn) {
    if constexpr (
      std::is_empty_v<F>
      && std::is_trivially_default_constructible_v<F>
      && std::is_trivially_copyable_v<F>
      && std::is_convertible_v<F, R (*)(Args...)>
    ) {
      // Captureless lambdas need neither heap storage nor a reference count.
      invoke_ = [](void const*, Args... args) -> R { return std::invoke_r<R>(F{}, std::forward<Args>(args)...); };
    } else {
      owner_  = std::make_unique<F>(std::move(fn));
      invoke_ = [](void const* data, Args... args) -> R {
        return std::invoke_r<R>(*static_cast<F const*>(data), std::forward<Args>(args)...);
      };
    }
  }

  auto operator()(Args... args) const -> R { return invoke_(owner_.get(), std::forward<Args>(args)...); }
};

#if defined(__clang__)
// The P2996 libc++ snapshot predates function_ref. Keep a non-owning pair:
// function pointers are copied by value, objects must outlive the invocation.
template<class Signature>
class FunctionRef;

template<class R, class... Args>
class FunctionRef<R(Args...)> {
  using Function = R (*)(Args...);

  using Target = std::array<std::byte, sizeof(void*)>;
  static_assert(sizeof(Function) == sizeof(Target));
  Target target_;
  R      (*invoke_)(Target, Args&&...);

 public:
  constexpr FunctionRef(Function fn) noexcept:
    target_{std::bit_cast<Target>(fn)}, invoke_{[](Target target, Args&&... args) -> R {
      return std::bit_cast<Function>(target)(std::forward<Args>(args)...);
    }} {}

  template<class F>
  requires(!std::same_as<std::remove_cvref_t<F>, FunctionRef>
           && !std::is_pointer_v<std::remove_reference_t<F>>
           && std::is_object_v<std::remove_reference_t<F>>
           && std::is_invocable_r_v<R, F&, Args...>) constexpr FunctionRef(F&& fn) noexcept:
    target_{std::bit_cast<Target>(std::addressof(fn))}, invoke_{[](Target target, Args&&... args) -> R {
      return std::invoke_r<R>(*std::bit_cast<std::remove_reference_t<F>*>(target), std::forward<Args>(args)...);
    }} {}

  constexpr auto operator()(Args... args) const -> R { return invoke_(target_, std::forward<Args>(args)...); }
};

static_assert(std::is_trivially_copyable_v<FunctionRef<void()>>);
#else
template<class Signature>
using FunctionRef = std::function_ref<Signature>;
#endif
}  // namespace engine
