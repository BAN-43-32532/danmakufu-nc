export module dnc.engine.graphics.shader_state;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.math;
import dnc.engine.graphics.shader;

export namespace engine::shader {
struct VertexConstants {
  math::Mat4  world, view, projection, view_projection, world_view_projection;
  math::Color tint, fog_color;
  math::Vec2  fog_distance;
  bool        fog_enabled{};
};

struct TextureSlot {
  std::size_t index{};
  auto        operator==(TextureSlot const&) const -> bool = default;
};

// Numeric constants and texture slots are stored in separate typed tables so
// small scalars never carry matrix or vector-array storage overhead.
class ShaderInstanceState {
  std::string                                                   technique_;
  std::map<std::string, std::int32_t, std::less<>>              integers_;
  std::map<std::string, std::vector<std::int32_t>, std::less<>> integer_arrays_;
  std::map<std::string, float, std::less<>>                     scalars_;
  std::map<std::string, math::Vec4, std::less<>>                vectors_;
  std::map<std::string, math::Mat4, std::less<>>                matrices_;
  std::map<std::string, std::vector<float>, std::less<>>        scalar_arrays_;
  std::map<std::string, std::vector<math::Mat4>, std::less<>>   matrix_arrays_;
  std::map<std::string, TextureSlot, std::less<>>               textures_;

  auto erase_parameter(std::string_view name) -> void;

 public:
  auto               technique(std::string name) -> void;
  auto               clear_parameter(std::string_view name) -> void;
  auto               set(std::string name, std::int32_t value) -> void;
  auto               set(std::string name, std::vector<std::int32_t> value) -> void;
  auto               set(std::string name, float value) -> void;
  auto               set(std::string name, math::Vec4 value) -> void;
  auto               set(std::string name, math::Mat4 const& value) -> void;
  auto               set(std::string name, std::vector<float> value) -> void;
  auto               set(std::string name, std::vector<math::Mat4> value) -> void;
  auto               set(std::string name, TextureSlot slot) -> void;
  [[nodiscard]] auto integer(std::string_view name) const -> std::int32_t const*;
  [[nodiscard]] auto integer_array(std::string_view name) const -> std::vector<std::int32_t> const*;
  [[nodiscard]] auto scalar(std::string_view name) const -> float const*;
  [[nodiscard]] auto vector(std::string_view name) const -> math::Vec4 const*;
  [[nodiscard]] auto matrix(std::string_view name) const -> math::Mat4 const*;
  [[nodiscard]] auto scalar_array(std::string_view name) const -> std::vector<float> const*;
  [[nodiscard]] auto matrix_array(std::string_view name) const -> std::vector<math::Mat4> const*;
  [[nodiscard]] auto texture(std::string_view name) const -> TextureSlot const*;
  [[nodiscard]] auto select(Program const& program) const -> std::optional<unsigned>;
  auto constants(Pass const& pass, bytecode& bytes, VertexConstants const* vertex = nullptr) const -> void;
};

template<class id_type>
class PassStack {
  struct Frame {
    id_type id{};
    int     pass{};
  };

  std::vector<Frame> stack_;

 public:
  [[nodiscard]] auto empty() const noexcept -> bool { return stack_.empty(); }

  auto begin(
    id_type                                 shader,
    int                                     pass,
    engine::FunctionRef<void(id_type)>      stop,
    engine::FunctionRef<void(id_type, int)> activate
  ) -> void {
    id_type previous = empty() ? id_type{} : stack_.back().id;
    if (previous != shader || (!empty() && stack_.back().pass != pass)) {
      if (previous != id_type{}) stop(previous);
      if (shader != id_type{}) activate(shader, pass);
    }
    stack_.push_back({shader, pass});
  }

  [[nodiscard]] auto
  end(id_type shader, engine::FunctionRef<void(id_type)> stop, engine::FunctionRef<void(id_type, int)> activate)
    -> bool {
    if (empty() || stack_.back().id != shader) return false;
    auto const pass = stack_.back().pass;
    stack_.pop_back();
    auto previous = empty() ? Frame{} : stack_.back();
    if (previous.id != shader || previous.pass != pass) {
      if (shader != id_type{}) stop(shader);
      if (previous.id != id_type{}) activate(previous.id, previous.pass);
    }
    return true;
  }
};

// Release removed handles after unlocking. Their destructors may re-enter the registry.
template<class handle_type>
class NamedShaders {
  mutable std::mutex                              mutex_;
  std::map<std::string, handle_type, std::less<>> named_;

 public:
  [[nodiscard]] auto get(std::string_view name) const -> handle_type {
    std::scoped_lock lock(mutex_);
    auto             it = named_.find(name);
    return it == named_.end() ? handle_type{} : it->second;
  }

  [[nodiscard]] auto publish(std::string const& name, handle_type const& value) -> handle_type {
    std::scoped_lock lock(mutex_);
    return named_.try_emplace(name, value).first->second;
  }

  auto set(std::string const& name, handle_type value) -> void {
    std::scoped_lock lock(mutex_);
    std::swap(value, named_[name]);
  }

  auto erase(std::string const& name) -> void {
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
using BuildResult = std::expected<Program, std::string>;

class ShaderRegistry {
  static constexpr std::size_t                 capacity = 128;
  mutable std::mutex                           mutex_;
  std::map<std::string, Compiled, std::less<>> programs_;
  std::string                                  error_;
  std::uint64_t                                generation_{};

 public:
  [[nodiscard]] static auto text_key(std::string_view source) -> std::string;
  [[nodiscard]] auto        load(std::string const& key, engine::FunctionRef<BuildResult()> build) -> Compiled;
  [[nodiscard]] auto        at(std::string_view key) const -> Compiled;
  [[nodiscard]] auto        size() const -> std::size_t;

  [[nodiscard]] auto empty() const -> bool { return size() == 0; }

  [[nodiscard]] auto last_error() const -> std::string;
  auto               clear() -> void;
};
}  // namespace engine::shader
