module dnc.engine.asset.gltf;
import std;
import dnc.vendor.cgltf;
import dnc.engine.asset.unicode;
import dnc.engine.core.math;
import dnc.engine.core.type;

namespace engine::mesh {
namespace ranges = std::ranges;

namespace {
using Bytes = std::vector<std::byte>;
using math::Mat4;
using math::Vec4;
// Match SkinBuffer's byte joint indices and the texture preloader's per-file budget.
constexpr auto max_nodes = 256uz;
constexpr auto budget    = 128uz << 20;
constexpr auto fps       = 60;  // Script animation time is measured in logic frames.

auto matrix(float const* input) -> Mat4 {
  // glTF column vectors become row vectors. Reflect Z on both sides.
  Mat4 m{};
  for (auto i = 0uz; i < 4; ++i)
    for (auto j = 0uz; j < 4; ++j) m.m[i][j] = input[i * 4 + j] * ((i == 2) != (j == 2) ? -1.f : 1.f);
  return m;
}

auto path_of(std::string_view uri) -> std::string {
  std::string path{uri};
  auto const  size = cgltf_decode_uri(path.data());
  path.resize(size);
  if (path.empty() || path.front() == '/' || path.find_first_of(":\\") != std::string::npos || path.contains('\0'))
    return {};
  return path;
}

auto embedded(std::string_view uri) -> Bytes {
  constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  auto const                 comma    = uri.find(',');
  if (comma == uri.npos || !uri.substr(0, comma).ends_with(";base64")) return {};
  auto text = uri.substr(comma + 1);
  if (text.empty() || text.size() % 4 || text.size() / 4 > budget / 3) return {};
  auto const pad = text.ends_with("==") ? 2uz : text.ends_with('=') ? 1uz : 0uz;
  text.remove_suffix(pad);
  Bytes out;
  out.reserve(text.size() / 4 * 3 + 2);
  unsigned carry{}, bits{};
  for (auto ch: text) {
    auto const digit = alphabet.find(ch);
    if (digit == alphabet.npos) return {};
    carry = (carry << 6) | static_cast<unsigned>(digit);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<std::byte>((carry >> bits) & 255));
    }
  }
  if (carry & ((1u << bits) - 1)) return {};
  return out;
}

auto name_of(char const* name, std::size_t index) -> std::wstring {
  auto const text = name && *name ? std::string{name} : std::to_string(index);
  return engine::text::from_utf8(text).value_or(std::wstring{});
}

auto attribute(cgltf_primitive const& p, cgltf_attribute_type type) -> cgltf_accessor const* {
  for (auto const& a: std::span{p.attributes, p.attributes_count})
    if (a.type == type && !a.index) return a.data;
  return nullptr;
}

auto floats(cgltf_accessor const& a, std::size_t i, std::span<float> values) -> bool {
  return i < a.count
      && cgltf_accessor_read_float(&a, i, values.data(), values.size())
      && ranges::all_of(values, [](float v) { return std::isfinite(v); });
}

struct Loader {
  cgltf_data&        doc;
  BufferRead         read;
  Elfreina           out{};
  std::vector<Bytes> storage{};
  std::size_t        remaining{budget};

  auto index(cgltf_node const* node) const -> std::size_t { return static_cast<std::size_t>(node - doc.nodes); }

  auto take(std::size_t count, std::size_t size) -> bool {
    if (!size || count > remaining / size) return false;
    remaining -= count * size;
    return true;
  }

  auto buffers() -> bool {
    storage.resize(doc.buffers_count);
    for (auto i = 0uz; i < doc.buffers_count; ++i) {
      auto& buffer = doc.buffers[i];
      if (!buffer.size || !take(buffer.size, 1)) return false;
      if (!buffer.uri) {
        if (i || !doc.bin || doc.bin_size < buffer.size) return false;
        // cgltf owns neither the GLB span nor VFS memory. Bind views directly.
        continue;
      }
      auto&            bytes = storage[i];
      std::string_view uri{buffer.uri};
      if (uri.starts_with("data:")) bytes = embedded(uri);
      else {
        auto const path = path_of(uri);
        if (path.empty()) return false;
        auto file = read(path);
        if (!file) return false;
        bytes = std::move(*file);
      }
      if (bytes.size() < buffer.size) return false;
      buffer.data = bytes.data();
    }
    cgltf_options options{};
    options.file = doc.file;
    if (cgltf_load_buffers(&options, &doc, nullptr) != cgltf_result_success) return false;
    for (auto& view: std::span{doc.buffer_views, doc.buffer_views_count}) {
      if (
        !view.buffer
        || view.offset > view.buffer->size
        || view.size > view.buffer->size - view.offset
        || view.has_meshopt_compression
      )
        return false;
      if (!view.buffer->data) return false;
    }
    for (auto const& a: std::span{doc.accessors, doc.accessors_count}) {
      auto const* view = a.buffer_view;
      auto const  size = cgltf_calc_size(a.type, a.component_type);
      auto const  unit = cgltf_component_size(a.component_type);
      if (
        !view
        || !a.count
        || a.is_sparse
        || !unit
        || !size
        || a.stride < size
        || a.offset > view->size
        || size > view->size - a.offset
        || (view->offset + a.offset) % unit
        || a.stride % unit
        || a.count - 1 > (view->size - a.offset - size) / a.stride
      )
        return false;
    }
    return cgltf_validate(&doc) == cgltf_result_success;
  }

  auto materials() -> bool {
    for (auto const& source: std::span{doc.materials, doc.materials_count}) {
      auto&       m    = out.materials.emplace_back();
      auto const& base = source.pbr_metallic_roughness;
      auto const* c    = base.base_color_factor;
      auto const* e    = source.emissive_factor;
      m.ambient = m.diffuse = {c[0], c[1], c[2], c[3]};
      m.emissive            = {e[0], e[1], e[2], 1};
      m.double_sided        = source.double_sided != 0;
      m.alpha               = source.alpha_mode == cgltf_alpha_mode_mask  ? AlphaMode::mask
                            : source.alpha_mode == cgltf_alpha_mode_blend ? AlphaMode::blend
                                                                          : AlphaMode::opaque;
      m.cutoff              = source.alpha_cutoff;
      auto const* texture   = base.base_color_texture.texture;
      if (!texture) continue;
      auto const* img = texture->has_webp ? texture->webp_image : texture->image;
      if (!img) return false;
      if (auto const* view = img->buffer_view) {
        if (!view->size || !take(view->size, 1)) return false;
        auto const* first = static_cast<std::byte const*>(view->buffer->data) + view->offset;
        m.embedded.assign(first, first + view->size);
      } else if (img->uri) {
        std::string_view uri{img->uri};
        if (uri.starts_with("data:")) {
          m.embedded = embedded(uri);
          if (m.embedded.empty() || !take(m.embedded.size(), 1)) return false;
        } else {
          m.texture = engine::text::from_utf8(path_of(uri)).value_or(std::wstring{});
          if (m.texture.empty()) return false;
        }
      } else return false;
    }
    auto& fallback   = out.materials.emplace_back();
    fallback.diffuse = fallback.ambient = {1, 1, 1, 1};
    return true;
  }

  auto primitive(cgltf_primitive const& p, cgltf_node const& node) -> bool {
    auto const* pos     = attribute(p, cgltf_attribute_type_position);
    auto const* uv      = attribute(p, cgltf_attribute_type_texcoord);
    auto const* normal  = attribute(p, cgltf_attribute_type_normal);
    auto const* color   = attribute(p, cgltf_attribute_type_color);
    auto const* joints  = attribute(p, cgltf_attribute_type_joints);
    auto const* weights = attribute(p, cgltf_attribute_type_weights);
    if (!pos || pos->type != cgltf_type_vec3 || pos->component_type != cgltf_component_type_r_32f) return false;
    if (p.type != cgltf_primitive_type_triangles) return false;
    if (uv && uv->type != cgltf_type_vec2) return false;
    if (normal && normal->type != cgltf_type_vec3) return false;
    if (color && color->type != cgltf_type_vec3 && color->type != cgltf_type_vec4) return false;
    if (node.skin) {
      if (!weights || !joints || weights->type != cgltf_type_vec4 || joints->type != cgltf_type_vec4) return false;
      auto const type = joints->component_type;
      if (type != cgltf_component_type_r_8u && type != cgltf_component_type_r_16u) return false;
    }
    auto const count = p.indices ? p.indices->count : pos->count;
    if (!count || count % 3 || !take(count, sizeof(ElfreinaVertex))) return false;
    auto& part    = out.parts.emplace_back();
    part.material = p.material ? static_cast<std::size_t>(p.material - doc.materials) : doc.materials_count;
    // Expand once, preserving 32-bit indices even though legacy batches use uint16_t.
    part.vertices.reserve(count);
    constexpr auto winding = std::to_array<std::size_t>({0, 2, 1});
    for (auto i = 0uz; i < count; ++i) {
      auto const           at = i - i % 3 + winding[i % 3];
      auto const           k  = p.indices ? cgltf_accessor_read_index(p.indices, at) : at;
      auto&                v  = part.vertices.emplace_back();
      std::array<float, 4> a{};
      if (!floats(*pos, k, a)) return false;
      v.position = {a[0], a[1], -a[2]};
      if (normal) {
        if (!floats(*normal, k, a)) return false;
        v.normal = {a[0], a[1], -a[2]};
      }
      if (uv) {
        if (!floats(*uv, k, a)) return false;
        v.uv = {a[0], a[1]};
      }
      if (color) {
        if (!floats(*color, k, a)) return false;
        v.color = {a[0], a[1], a[2], color->type == cgltf_type_vec4 ? a[3] : 1.f};
      }
      if (!node.skin) v.weights[0] = {static_cast<std::uint8_t>(index(&node)), 1};
      else {
        std::array<unsigned, 4> ids{};
        if (!cgltf_accessor_read_uint(joints, k, ids.data(), ids.size()) || !floats(*weights, k, a)) return false;
        auto const sum = a[0] + a[1] + a[2] + a[3];
        if (!(sum > 0) || !std::isfinite(sum)) return false;
        for (auto j = 0uz; j < 4; ++j) {
          if (ids[j] >= node.skin->joints_count || a[j] < 0) return false;
          v.weights[j] = {static_cast<std::uint8_t>(index(node.skin->joints[ids[j]])), a[j] / sum};
        }
      }
      if (!normal && i % 3 == 2) {
        auto& first  = part.vertices[i - 2];
        auto& second = part.vertices[i - 1];
        first.normal = second.normal = v.normal =
          math::normalize(math::cross(second.position - first.position, v.position - first.position));
      }
    }
    return true;
  }

  auto animation(Animation& anim, auto const& source) -> bool {
    for (auto const& channel: std::span{source.channels, source.channels_count}) {
      if (!channel.target_node || !channel.sampler || channel.target_node->has_matrix) return false;
      auto&      track     = anim.nodes[index(channel.target_node)];
      auto const path      = channel.target_path;
      auto const rotation  = path == cgltf_animation_path_type_rotation;
      auto const translate = path == cgltf_animation_path_type_translation;
      if (!rotation && !translate && path != cgltf_animation_path_type_scale) return false;
      auto&       curve   = rotation ? track.rotation : translate ? track.translation : track.scale;
      auto const& sampler = *channel.sampler;
      auto const* input   = sampler.input;
      auto const* output  = sampler.output;
      if (
        !input
        || !output
        || !curve.times.empty()
        || input->type != cgltf_type_scalar
        || input->component_type != cgltf_component_type_r_32f
        || output->type != (rotation ? cgltf_type_vec4 : cgltf_type_vec3)
        || output->component_type != cgltf_component_type_r_32f
      )
        return false;
      auto const cubic = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
      if (output->count != input->count * (cubic ? 3 : 1) || !take(output->count, sizeof(Vec4) + sizeof(float)))
        return false;
      curve.interpolation = cubic                                                  ? Interpolation::cubic
                          : sampler.interpolation == cgltf_interpolation_type_step ? Interpolation::step
                                                                                   : Interpolation::linear;
      for (auto i = 0uz; i < input->count; ++i) {
        float time{};
        if (!floats(*input, i, {&time, 1}) || time < 0 || (!curve.times.empty() && time <= curve.times.back()))
          return false;
        curve.times.push_back(time);
      }
      auto const ms = std::ceil(static_cast<double>(curve.times.back()) * 1000);
      if (ms > std::numeric_limits<int>::max()) return false;
      anim.duration = ranges::max(anim.duration, static_cast<int>(ms));
      for (auto i = 0uz; i < output->count; ++i) {
        std::array<float, 4> a{};
        if (!floats(*output, i, a)) return false;
        if (translate) a[2] = -a[2];
        if (rotation) {
          a[0] = -a[0];
          a[1] = -a[1];
        }
        curve.values.push_back({a[0], a[1], a[2], a[3]});
      }
    }
    return true;
  }

  auto build() -> bool {
    if (
      !doc.asset.version
      || std::string_view{doc.asset.version} != "2.0"
      || !doc.nodes_count
      || doc.nodes_count > max_nodes
      || !doc.meshes_count
      || !buffers()
      || !materials()
    )
      return false;
    out.bones.resize(doc.nodes_count);
    auto& rest = out.animations[L""];
    rest.fps   = fps;
    rest.nodes.resize(doc.nodes_count);
    for (auto const& node: std::span{doc.nodes, doc.nodes_count}) {
      auto const i    = index(&node);
      auto&      bone = out.bones[i];
      bone.name       = name_of(node.name, i);
      if (node.parent) bone.parent = static_cast<int>(index(node.parent));
      auto& track = rest.nodes[i];
      if (node.has_matrix) bone.rest = matrix(node.matrix);
      else {
        if (node.has_translation) track.position = {node.translation[0], node.translation[1], -node.translation[2], 0};
        if (node.has_rotation)
          track.orientation = {-node.rotation[0], -node.rotation[1], node.rotation[2], node.rotation[3]};
        if (node.has_scale) track.size = {node.scale[0], node.scale[1], node.scale[2], 0};
      }
      if (!node.mesh) continue;
      if (doc.scene) {
        auto const* root = &node;
        while (root->parent) root = root->parent;
        if (!ranges::contains(std::span{doc.scene->nodes, doc.scene->nodes_count}, root)) continue;
      }
      if (auto const* skin = node.skin) {
        auto const* inverse = skin->inverse_bind_matrices;
        if (inverse) {
          if (inverse->type != cgltf_type_mat4 || inverse->component_type != cgltf_component_type_r_32f) return false;
          if (inverse->count != skin->joints_count) return false;
        }
        for (auto j = 0uz; j < skin->joints_count; ++j) {
          if (!skin->joints[j]) return false;
          if (!inverse) continue;
          std::array<float, 16> values{};
          if (!floats(*inverse, j, values)) return false;
          auto&      previous = out.bones[index(skin->joints[j])].offset;
          auto const offset   = matrix(values.data());
          if (previous != math::identity() && previous != offset) return false;
          previous = offset;
        }
      }
      for (auto const& p: std::span{node.mesh->primitives, node.mesh->primitives_count})
        if (!primitive(p, node)) return false;
    }
    for (auto i = 0uz; i < doc.animations_count; ++i) {
      auto const& source = doc.animations[i];
      auto        name   = name_of(source.name, i);
      if (!take(doc.nodes_count, sizeof(NodeTrack)) || name.empty()) return false;
      auto [it, inserted] = out.animations.try_emplace(std::move(name), rest);
      if (!inserted || !animation(it->second, source)) return false;
    }
    return !out.parts.empty();
  }
};
}  // namespace

auto is_gltf(std::span<std::byte const> data) noexcept -> bool {
  if (data.size() < 4) return false;
  auto const text  = std::string_view{reinterpret_cast<char const*>(data.data()), data.size()};
  auto const first = text.find_first_not_of(" \t\n\r");
  return text.starts_with("glTF")
      || (first != text.npos && text[first] == '{' && text.contains("\"asset\"") && text.contains("\"meshes\""));
}

auto parse_gltf(std::span<std::byte const> data, BufferRead read) -> std::expected<Elfreina, ParseError> {
  auto const invalid = std::unexpected(ParseError{0, L"Invalid or unsupported glTF 2.0 mesh"});
  if (data.empty() || data.size() > budget) return invalid;
  cgltf_options options{};
  // Even a malformed URI must never reach the library's default filesystem.
  options.file.read = [](
                        cgltf_memory_options const*, cgltf_file_options const*, char const*, std::size_t*, void**
                      ) -> cgltf_result { return cgltf_result_io_error; };
  cgltf_data* raw{};
  if (cgltf_parse(&options, data.data(), data.size(), &raw) != cgltf_result_success || !raw) return invalid;
  std::unique_ptr<cgltf_data, decltype(&cgltf_free)> owner{raw, cgltf_free};
  Loader                                             loader{*raw, read};
  if (!loader.build()) return invalid;
  return std::move(loader.out);
}
}  // namespace engine::mesh
