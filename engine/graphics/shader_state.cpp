module dnc.engine.graphics.shader_state;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.math;
import dnc.engine.graphics.shader;

namespace ranges = std::ranges;

namespace engine::shader {
namespace {
template<class map_type>
auto find_value(map_type const& map, std::string_view name) -> typename map_type::mapped_type const* {
  auto const it = map.find(name);
  return it == map.end() ? nullptr : &it->second;
}

template<class map_type>
auto erase_key(map_type& map, std::string_view name) -> void {
  if (auto const it = map.find(name); it != map.end()) map.erase(it);
}
}  // namespace

auto ShaderInstanceState::erase_parameter(std::string_view name) -> void {
  erase_key(integers_, name);
  erase_key(integer_arrays_, name);
  erase_key(scalars_, name);
  erase_key(vectors_, name);
  erase_key(matrices_, name);
  erase_key(scalar_arrays_, name);
  erase_key(matrix_arrays_, name);
  erase_key(textures_, name);
}

auto ShaderInstanceState::technique(std::string name) -> void { technique_ = std::move(name); }

auto ShaderInstanceState::clear_parameter(std::string_view name) -> void { erase_parameter(name); }

auto ShaderInstanceState::set(std::string name, std::int32_t value) -> void {
  erase_parameter(name);
  integers_.insert_or_assign(std::move(name), value);
}

auto ShaderInstanceState::set(std::string name, std::vector<std::int32_t> value) -> void {
  erase_parameter(name);
  integer_arrays_.insert_or_assign(std::move(name), std::move(value));
}

auto ShaderInstanceState::set(std::string name, float value) -> void {
  erase_parameter(name);
  scalars_.insert_or_assign(std::move(name), value);
}

auto ShaderInstanceState::set(std::string name, math::Vec4 value) -> void {
  erase_parameter(name);
  vectors_.insert_or_assign(std::move(name), value);
}

auto ShaderInstanceState::set(std::string name, math::Mat4 const& value) -> void {
  erase_parameter(name);
  matrices_.insert_or_assign(std::move(name), value);
}

auto ShaderInstanceState::set(std::string name, std::vector<float> value) -> void {
  erase_parameter(name);
  scalar_arrays_.insert_or_assign(std::move(name), std::move(value));
}

auto ShaderInstanceState::set(std::string name, std::vector<math::Mat4> value) -> void {
  erase_parameter(name);
  matrix_arrays_.insert_or_assign(std::move(name), std::move(value));
}

auto ShaderInstanceState::set(std::string name, TextureSlot slot) -> void {
  erase_parameter(name);
  textures_.insert_or_assign(std::move(name), slot);
}

auto ShaderInstanceState::integer(std::string_view name) const -> std::int32_t const* {
  return find_value(integers_, name);
}

auto ShaderInstanceState::integer_array(std::string_view name) const -> std::vector<std::int32_t> const* {
  return find_value(integer_arrays_, name);
}

auto ShaderInstanceState::scalar(std::string_view name) const -> float const* { return find_value(scalars_, name); }

auto ShaderInstanceState::vector(std::string_view name) const -> math::Vec4 const* {
  return find_value(vectors_, name);
}

auto ShaderInstanceState::matrix(std::string_view name) const -> math::Mat4 const* {
  return find_value(matrices_, name);
}

auto ShaderInstanceState::scalar_array(std::string_view name) const -> std::vector<float> const* {
  return find_value(scalar_arrays_, name);
}

auto ShaderInstanceState::matrix_array(std::string_view name) const -> std::vector<math::Mat4> const* {
  return find_value(matrix_arrays_, name);
}

auto ShaderInstanceState::texture(std::string_view name) const -> TextureSlot const* {
  return find_value(textures_, name);
}

auto ShaderInstanceState::select(Program const& program) const -> std::optional<unsigned> {
  auto const& list = program.techniques;
  auto        it   = technique_.empty() ? list.begin() : ranges::find(list, technique_, &Technique::name);
  if (it == list.end() || std::cmp_greater(it - list.begin(), std::numeric_limits<unsigned>::max())) return {};
  return static_cast<unsigned>(it - list.begin());
}

auto ShaderInstanceState::constants(Pass const& pass, bytecode& bytes, VertexConstants const* vertex) const -> void {
  bytes = pass.defaults;
  bytes.resize(pass.cbuffer_size);
  for (auto const& c: pass.constants) {
    auto put          = [&](std::size_t offset, float v) { c.set_float(offset, bytes, v); };
    auto write_matrix = [&](math::Mat4 const& m, std::size_t i) {
      if (c.rows > 4 || c.columns > 4 || i > bytes.size() / 16) return;
      for (std::size_t r = 0; r < c.rows; ++r)
        for (std::size_t k = 0; k < c.columns; ++k)
          put(c.row_major ? (i * c.rows + r) * 16 + k * 4 : (i * c.columns + k) * 16 + r * 4, m.m[r][k]);
    };
    auto inject = [&] {
      if (!vertex) return false;
      auto const& key{c.semantic};
      auto        color = [&](math::Color value) {
        put(0, value.r);
        put(4, value.g);
        put(8, value.b);
        put(12, value.a);
      };
      if (key == "WORLD" || (key.empty() && c.name == "matWorld")) write_matrix(vertex->world, 0);
      else if (key == "VIEW") write_matrix(vertex->view, 0);
      else if (key == "PROJECTION") write_matrix(vertex->projection, 0);
      else if (key == "VIEWPROJECTION") write_matrix(vertex->view_projection, 0);
      else if (key == "WORLDVIEWPROJ" || (key.empty() && c.name == "WORLDVIEWPROJ"))
        write_matrix(vertex->world_view_projection, 0);
      else if (key == "FOGENABLE") put(0, vertex->fog_enabled ? 1.f : 0.f);
      else if (key == "FOGCOLOR") color(vertex->fog_color);
      else if (key == "FOGDIST") {
        put(0, vertex->fog_distance.x);
        put(4, vertex->fog_distance.y);
      } else if (key == "ICOLOR") color(vertex->tint);
      else return false;
      return true;
    };
    if (inject()) continue;
    if (auto const* value = integer(c.name)) {
      c.set_int(0, bytes, *value);
    } else if (auto const* integers = integer_array(c.name)) {
      auto const columns = ranges::max(1u, c.columns);
      for (std::size_t i{}; i < integers->size() && i < bytes.size() / 4; ++i)
        c.set_int(c.elements ? (i / columns) * 16 + (i % columns) * 4 : i * 4, bytes, (*integers)[i]);
    } else if (auto const* v = scalar(c.name)) {
      put(0, *v);
    } else if (auto const* vec = vector(c.name)) {
      put(0, vec->x);
      put(4, vec->y);
      put(8, vec->z);
      put(12, vec->w);
    } else if (auto const* mat = matrix(c.name)) {
      write_matrix(*mat, 0);
    } else if (auto const* mats = matrix_array(c.name)) {
      for (std::size_t i = 0; i < mats->size() && i <= bytes.size() / 16; ++i) write_matrix((*mats)[i], i);
    } else if (auto const* arr = scalar_array(c.name)) {
      auto const columns = ranges::max(1u, c.columns);
      for (std::size_t i = 0; i < arr->size() && i < bytes.size() / 4; ++i)
        put(c.elements ? (i / columns) * 16 + (i % columns) * 4 : i * 4, (*arr)[i]);
    }
  }
}

auto ShaderRegistry::text_key(std::string_view source) -> std::string {
  // A NUL disjoint from filesystem paths, then hash and exact collision discriminator.
  std::string key(1, '\0');
  key += std::to_string(std::hash<std::string_view>{}(source));
  key.push_back(':');
  key.append(source);
  return key;
}

auto ShaderRegistry::load(std::string const& key, engine::FunctionRef<BuildResult()> build) -> Compiled {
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

auto ShaderRegistry::at(std::string_view key) const -> Compiled {
  std::scoped_lock lock(mutex_);
  auto             it = programs_.find(key);
  return it == programs_.end() ? Compiled{} : it->second;
}

auto ShaderRegistry::size() const -> std::size_t {
  std::scoped_lock lock(mutex_);
  return programs_.size();
}

auto ShaderRegistry::last_error() const -> std::string {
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
