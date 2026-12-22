export module dnc.engine.core.callback;
import std;

export namespace engine {
// Copies share the callable. The dispatch function never captures a borrowed reference.
template<class Signature>
class Callback;

template<class R, class... Args>
class Callback<R(Args...)> {
  std::shared_ptr<void> owner_;
  R                     (*invoke_)(void*, Args...);

 public:
  template<class F>
  requires std::is_invocable_r_v<R, F&, Args...> && (!std::same_as<F, Callback>) explicit Callback(F fn):
    owner_(std::make_unique<F>(std::move(fn))), invoke_([](void* data, Args... args) -> R {
      return std::invoke_r<R>(*static_cast<F*>(data), std::forward<Args>(args)...);
    }) {}

  auto operator()(Args... args) const -> R { return invoke_(owner_.get(), std::forward<Args>(args)...); }
};
}  // namespace engine
