export module dnc.engine.callback;
import std;

export namespace engine {
// Snapshots keep a sink alive until the consumer finishes dispatching.
// The callable never moves after registration, so the view remains valid.
template<class Signature>
class Callback {
  std::shared_ptr<void>        owner_;
  std::function_ref<Signature> call_;

 public:
  template<class F>
  requires std::constructible_from<std::function_ref<Signature>, F&>
  explicit Callback(F fn): owner_(std::make_unique<F>(std::move(fn))), call_(*static_cast<F*>(owner_.get())) {}

  template<class... Args>
  auto operator()(Args&&... args) const -> decltype(auto) {
    return call_(std::forward<Args>(args)...);
  }
};
}  // namespace engine
