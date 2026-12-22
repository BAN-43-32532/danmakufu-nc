export module dnc.engine.graphics.shader_state;
import std;
import dnc.engine.core.math;
import dnc.engine.graphics.shader;

export namespace engine::shader {
struct TextureSlot {
  std::size_t index{};
  auto        operator==(TextureSlot const&) const -> bool = default;
};

using ShaderParameterValue =
  std::variant<std::monostate, float, math::Vec4, math::Mat4, std::vector<float>, std::vector<math::Mat4>, TextureSlot>;

class ShaderInstanceState {
  std::string                                              technique_;
  std::map<std::string, ShaderParameterValue, std::less<>> params_;

 public:
  auto parameter(std::string const& name) -> ShaderParameterValue& { return params_[name]; }

  auto               technique(std::string name) -> void;
  auto               set(std::string name, ShaderParameterValue value) -> void;
  [[nodiscard]] auto get(std::string_view name) const -> ShaderParameterValue const*;
  [[nodiscard]] auto select(Program const& program) const -> std::optional<unsigned>;
  auto               constants(Pass const& pass, bytecode& bytes) const -> void;
};

template<class Id>
class PassStack {
  struct Frame {
    Id  id{};
    int pass{};
  };

  std::vector<Frame> stack_;

 public:
  [[nodiscard]] auto empty() const noexcept -> bool { return stack_.empty(); }

  auto begin(Id shader, int pass, std::function_ref<void(Id)> stop, std::function_ref<void(Id, int)> activate) -> void {
    Id previous = empty() ? Id{} : stack_.back().id;
    if (previous != shader) {
      if (previous != Id{}) stop(previous);
      if (shader != Id{}) activate(shader, pass);
    }
    stack_.push_back({shader, pass});
  }

  [[nodiscard]] auto end(Id shader, std::function_ref<void(Id)> stop, std::function_ref<void(Id, int)> activate)
    -> bool {
    if (empty() || stack_.back().id != shader) return false;
    stack_.pop_back();
    auto previous = empty() ? Frame{} : stack_.back();
    if (previous.id != shader) {
      if (shader != Id{}) stop(shader);
      if (previous.id != Id{}) activate(previous.id, previous.pass);
    }
    return true;
  }
};

// Release removed handles after unlocking. Their destructors may re-enter the registry.
template<class Handle>
class NamedShaders {
  mutable std::mutex                          mutex_;
  std::map<std::wstring, Handle, std::less<>> named_;

 public:
  [[nodiscard]] auto get(std::wstring_view name) const -> Handle {
    std::scoped_lock lock(mutex_);
    auto             it = named_.find(name);
    return it == named_.end() ? Handle{} : it->second;
  }

  [[nodiscard]] auto publish(std::wstring const& name, Handle const& value) -> Handle {
    std::scoped_lock lock(mutex_);
    return named_.try_emplace(name, value).first->second;
  }

  auto set(std::wstring const& name, Handle value) -> void {
    std::scoped_lock lock(mutex_);
    std::swap(value, named_[name]);
  }

  auto erase(std::wstring const& name) -> void {
    typename decltype(named_)::node_type old;
    {
      std::scoped_lock lock(mutex_);
      old = named_.extract(name);
    }
  }

  auto clear() -> void {
    decltype(named_) old;
    std::scoped_lock lock(mutex_);
    named_.swap(old);
  }
};

using Compiled    = std::shared_ptr<Program const>;
using BuildResult = std::expected<Program, std::wstring>;

class ShaderRegistry {
  static constexpr std::size_t                  capacity = 128;
  mutable std::mutex                            mutex_;
  std::map<std::wstring, Compiled, std::less<>> programs_;
  std::wstring                                  error_;
  std::uint64_t                                 generation_{};

 public:
  [[nodiscard]] static auto text_key(std::string_view source) -> std::wstring;
  [[nodiscard]] auto        load(std::wstring const& key, std::function_ref<BuildResult()> build) -> Compiled;
  [[nodiscard]] auto        at(std::wstring_view key) const -> Compiled;
  [[nodiscard]] auto        size() const -> std::size_t;

  [[nodiscard]] auto empty() const -> bool { return size() == 0; }

  [[nodiscard]] auto last_error() const -> std::wstring;
  auto               clear() -> void;
};
}  // namespace engine::shader
