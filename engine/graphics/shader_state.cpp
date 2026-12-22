module dnc.engine.graphics.shader_state;
import std;
import dnc.engine.core.math;
import dnc.engine.graphics.shader;

namespace engine::shader {
auto ShaderInstanceState::technique(std::string name) -> void { technique_ = std::move(name); }

auto ShaderInstanceState::set(std::string name, ShaderParameterValue value) -> void {
  params_.insert_or_assign(std::move(name), std::move(value));
}

auto ShaderInstanceState::get(std::string_view name) const -> ShaderParameterValue const* {
  auto it = params_.find(name);
  return it == params_.end() ? nullptr : &it->second;
}

auto ShaderInstanceState::select(Program const& program) const -> std::optional<unsigned> {
  auto const& list = program.techniques;
  auto        it   = technique_.empty() ? list.begin() : std::ranges::find(list, technique_, &Technique::name);
  if (it == list.end() || std::cmp_greater(it - list.begin(), std::numeric_limits<unsigned>::max())) return {};
  return static_cast<unsigned>(it - list.begin());
}

auto ShaderInstanceState::constants(Pass const& pass, bytecode& bytes) const -> void {
  bytes = pass.defaults;
  bytes.resize(pass.cbuffer_size);
  for (auto const& c: pass.constants) {
    auto value = get(c.name);
    if (!value) continue;
    auto put    = [&](std::size_t offset, float v) { c.set_float(offset, bytes, v); };
    auto matrix = [&](math::Mat4 const& m, std::size_t i) {
      if (c.rows > 4 || c.columns > 4 || i > bytes.size() / 16) return;
      for (std::size_t r = 0; r < c.rows; ++r)
        for (std::size_t k = 0; k < c.columns; ++k)
          put(c.row_major ? (i * c.rows + r) * 16 + k * 4 : (i * c.columns + k) * 16 + r * 4, m.m[r][k]);
    };
    std::visit([&]<class T>(T const& p) {
      if constexpr (std::same_as<T, float>) put(0, p);
      else if constexpr (std::same_as<T, math::Vec4>) {
        put(0, p.x);
        put(4, p.y);
        put(8, p.z);
        put(12, p.w);
      } else if constexpr (std::same_as<T, math::Mat4>) matrix(p, 0);
      else if constexpr (std::same_as<T, std::vector<math::Mat4>>) {
        for (std::size_t i = 0; i < p.size(); ++i) matrix(p[i], i);
      } else if constexpr (std::same_as<T, std::vector<float>>) {
        auto columns = std::max(1u, c.columns);
        for (std::size_t i = 0; i < p.size() && i < bytes.size() / 4; ++i)
          put(c.elements ? (i / columns) * 16 + (i % columns) * 4 : i * 4, p[i]);
      }
    }, *value);
  }
}

auto ShaderRegistry::text_key(std::string_view source) -> std::wstring {
  // A NUL disjoint from filesystem paths, then hash and exact collision discriminator.
  std::wstring key(1, L'\0');
  key += std::to_wstring(std::hash<std::string_view>{}(source));
  key.push_back(L':');
  for (unsigned char ch: source) key.push_back(ch);
  return key;
}

auto ShaderRegistry::load(std::wstring const& key, std::function_ref<BuildResult()> build) -> Compiled {
  std::uint64_t ticket{};
  {
    std::scoped_lock lock(mutex_);
    error_.clear();
    auto it = programs_.find(key);
    if (it != programs_.end()) return it->second;
    ticket = generation_;
  }
  auto     result = build();
  Compiled ready;
  if (result) ready = std::make_unique<Program>(std::move(*result));
  std::scoped_lock lock(mutex_);
  if (ticket != generation_) return {};
  if (auto it = programs_.find(key); it != programs_.end()) return it->second;
  if (!result) {
    error_ = std::move(result.error());
    return {};
  }
  if (programs_.size() >= capacity) programs_.erase(programs_.begin());
  return programs_.try_emplace(key, ready).first->second;
}

auto ShaderRegistry::at(std::wstring_view key) const -> Compiled {
  std::scoped_lock lock(mutex_);
  auto             it = programs_.find(key);
  return it == programs_.end() ? Compiled{} : it->second;
}

auto ShaderRegistry::size() const -> std::size_t {
  std::scoped_lock lock(mutex_);
  return programs_.size();
}

auto ShaderRegistry::last_error() const -> std::wstring {
  std::scoped_lock lock(mutex_);
  return error_;
}

auto ShaderRegistry::clear() -> void {
  std::scoped_lock lock(mutex_);
  ++generation_;
  programs_.clear();
  error_.clear();
}
}  // namespace engine::shader
