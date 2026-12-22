export module dnc.engine.graphics.shader_state;
import std;
import dnc.engine.core.math;
import dnc.engine.graphics.shader;

export namespace engine::shader {
struct TextureSlot {
  std::size_t index{};
  auto        operator==(TextureSlot const&) const -> bool = default;
};

// Numeric constants fit in one matrix. Arrays own their typed storage and
// texture slots refer to the host's separate, recyclable handle table.
class ShaderParameterValue {
  friend class ShaderInstanceState;
  enum class Kind : std::uint8_t { empty, scalar, vector, matrix, scalars, matrices, texture };
  Kind                    kind_{};
  math::Mat4              numeric_{};
  std::vector<float>      scalars_;
  std::vector<math::Mat4> matrices_;
  TextureSlot             slot_{};

 public:
  ShaderParameterValue() = default;

  ShaderParameterValue(float scalar): kind_(Kind::scalar) { numeric_.m[0][0] = scalar; }

  ShaderParameterValue(math::Vec4 vector): kind_(Kind::vector), numeric_{{{vector.x, vector.y, vector.z, vector.w}}} {}

  ShaderParameterValue(math::Mat4 const& matrix): kind_(Kind::matrix), numeric_(matrix) {}

  ShaderParameterValue(std::vector<float> values): kind_(Kind::scalars), scalars_(std::move(values)) {}

  ShaderParameterValue(std::vector<math::Mat4> values): kind_(Kind::matrices), matrices_(std::move(values)) {}

  ShaderParameterValue(TextureSlot slot): kind_(Kind::texture), slot_(slot) {}

  [[nodiscard]] auto texture() const noexcept -> TextureSlot const* {
    return kind_ == Kind::texture ? &slot_ : nullptr;
  }

  auto operator==(ShaderParameterValue const&) const -> bool = default;
};

class ShaderInstanceState {
  std::string                                              technique_;
  std::map<std::string, ShaderParameterValue, std::less<>> params_;

 public:
  [[nodiscard]] auto texture(std::string_view name) const -> TextureSlot const* {
    auto const* value = get(name);
    return value ? value->texture() : nullptr;
  }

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
