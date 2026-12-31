module dnc.engine.session.render_session;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.math;

namespace ranges = std::ranges;

namespace engine::runtime {
namespace {
auto rgba(math::Vec4 v) -> session::ColorValue { return {v.x, v.y, v.z, v.w}; }

auto skin_parameters(
  ShaderHost&              shader,
  GraphicsHost const&      device,
  session::Matrices const& matrices,
  session::PackedColor     color
) -> void {
  shader.set("mViewProj", math::mul(device.view, device.projection));
  auto       vector = [](session::ColorValue c) { return math::Vec4{c.r, c.g, c.b, c.a}; };
  auto const dir    = math::normalize(device.light.direction);
  shader.set("lightDirection", math::Vec4{-dir.x, -dir.y, -dir.z, 0});
  shader.set("lightDiffuse", vector(device.light.diffuse));
  auto const diffuse = session::lit_color(device.material.diffuse, device.light.diffuse, color);
  auto const ambient = session::lit_color(device.material.ambient, device.light.ambient, color);
  shader.set("materialDiffuse", device.lighting ? vector(diffuse) : math::Vec4{0, 0, 0, 1});
  shader.set("materialAmbient", device.lighting ? vector(ambient) : math::Vec4{1, 1, 1, 1});
  shader.set("fogNear", device.fog.start);
  shader.set("fogFar", device.fog.end);
  shader.set("mWorldMatrixArray", matrices.palette(device.world));
}
}  // namespace

auto parse_mesh(MeshSource source, engine::FunctionRef<TextureRef(std::string const&)> texture, mesh::BufferRead read)
  -> MeshResult {
  auto invalid = std::unexpected(mesh::ParseError{0, L"Invalid mesh data"});
  if (source.bytes.empty()) return invalid;
  std::shared_ptr<MeshAsset> asset = std::make_unique<MeshAsset>();
  asset->gltf                      = source.kind == MeshKind::gltf || mesh::is_gltf(source.bytes);
  if (!asset->gltf && source.kind == MeshKind::plain) {
    auto data = session::metasequoia(source.bytes, source.directory);
    if (!data) return invalid;
    for (auto const& mat: data->materials)
      asset->surfaces.emplace_back(mat.material, mat.path.empty() ? TextureRef{} : texture(mat.path));
    for (auto& part: data->parts) {
      if (std::cmp_greater_equal(part.material, asset->surfaces.size()) || !std::in_range<int>(part.vertices.size()))
        return invalid;
      auto& out    = asset->parts.emplace_back();
      out.material = part.material;
      out.vertices = std::move(part.vertices);
    }
    return asset;
  }
  auto parsed = asset->gltf ? mesh::parse_gltf(source.bytes, read) : mesh::parse_elfreina(source.bytes);
  if (!parsed) return std::unexpected(parsed.error());
  for (auto& mat: parsed->materials) {
    auto& surface    = asset->surfaces.emplace_back();
    surface.material = {rgba(mat.diffuse), rgba(mat.ambient), rgba(mat.specular), rgba(mat.emissive), mat.sharpness};
    surface.alpha    = mat.alpha;
    surface.cutoff   = mat.cutoff;
    surface.double_sided = mat.double_sided;
    if (!mat.embedded.empty()) {
      auto ready = image::prepare_texture(mat.embedded, false);
      if (!ready) return invalid;
      surface.texture      = std::make_unique<TextureEntry>();
      auto& entry          = *surface.texture;
      entry.info           = {ready->width, ready->height};
      entry.image->encoded = std::move(mat.embedded);
      entry.image->pixels  = std::move(*ready);
      entry.image->remember_alpha();
    } else if (!mat.texture.empty()) {
      surface.texture = texture(std::string(source.directory) + io::utf8_path(mat.texture));
      if (asset->gltf && !surface.texture) return invalid;
    }
  }
  for (auto& part: parsed->parts) {
    if (
      part.material >= asset->surfaces.size()
      || !std::in_range<int>(part.material)
      || !std::in_range<int>(part.vertices.size())
      || !std::in_range<int>(part.indices.size())
    )
      return invalid;
    auto& out    = asset->parts.emplace_back();
    out.material = static_cast<int>(part.material);
    session::SkinBuffer<4> vertices;
    vertices.resize(static_cast<int>(part.vertices.size()));
    int i{};
    if (asset->gltf) out.colors.reserve(part.vertices.size());
    for (auto const& v: part.vertices) {
      if (asset->gltf) {
        // glTF uses model coordinates without Elfreina's D3D9 half-pixel bias.
        vertices.vertex(i)->position = v.position;
        out.colors.push_back(v.color);
      } else vertices.position(i, v.position);
      vertices.normal(i, v.normal);
      vertices.uv(i, v.uv);
      int slot{};
      for (auto w: v.weights) vertices.blend(i, {slot++, w.bone, w.weight});
      ++i;
    }
    vertices.expand(out.skin);
    out.skin.indices = std::move(part.indices);
    if (!out.skin.valid()) return invalid;
  }
  parsed->materials.clear();
  parsed->parts.clear();
  asset->model = std::move(*parsed);
  return asset;
}

auto parse_mesh(MeshSource source, engine::FunctionRef<TextureRef(std::string const&)> texture) -> MeshResult {
  return parse_mesh(source, texture, [](std::string const&) -> ImageBytes { return std::unexpected("Missing VFS"); });
}

auto MeshCatalog::acquire(std::string const& path, engine::FunctionRef<MeshResult()> load) -> MeshResult {
  {
    std::scoped_lock lock(mutex_);
    auto             it = assets_.find(path);
    if (it != assets_.end())
      if (auto live = it->second.lock()) return live;
  }
  auto result = load();
  if (!result || !*result) return result;
  std::scoped_lock lock(mutex_);
  std::erase_if(assets_, [](auto const& item) { return item.second.expired(); });
  auto& slot = assets_[path];
  if (auto live = slot.lock()) return live;
  slot = *result;
  return result;
}

auto MeshInstance::bone(mesh::Pose pose, std::string_view name) const -> math::Mat4 {
  if (asset && asset->model)
    return asset->model->bone_matrix(pose, io::wide_path(name), {scale_, angle_, position_}).value_or(math::identity());
  return math::identity();
}

auto MeshInstance::draw(
  MeshDraw                                                              draw,
  engine::FunctionRef<void(session::VertexStream, TextureEntry const*)> submit
) const -> void {
  auto snapshot = asset;
  if (!snapshot) return;
  session::Matrices matrices;
  bool const        skin = snapshot->model.has_value();
  if (skin) {
    if (!snapshot->gltf && !draw.shader) return;
    auto values = snapshot->model->matrices(draw.pose);
    if (!values || !std::in_range<int>(values->size())) return;
    matrices.set_size(static_cast<int>(values->size()));
    int index{};
    for (auto const& value: *values) matrices.set_matrix(index++, value);
  }
  auto& device = draw.host.graphics;
  for (auto const& part: snapshot->parts) {
    TextureEntry const* texture{};
    if (part.material >= 0) {
      if (std::cmp_greater_equal(part.material, snapshot->surfaces.size())) continue;
      auto const& surface = snapshot->surfaces[static_cast<unsigned>(part.material)];
      device.material     = skin ? surface.material : session::tint(surface.material, color);
      texture             = surface.texture.get();
    }
    draw.host.normal(*this, screen, [&] {
      constexpr auto primitive = session::Primitive::triangles;
      if (snapshot->gltf) {
        auto const&    surface  = snapshot->surfaces[static_cast<unsigned>(part.material)];
        auto const     old_cull = device.cull, old_blend = device.blend;
        auto const     old_threshold = device.threshold;
        auto const     old_test      = device.comparison;
        auto const     write         = device.write_depth;
        constexpr auto no_cull = 1u, ccw = 3u;  // D3DCULL_NONE and D3DCULL_CCW
        device.cull        = surface.double_sided ? no_cull : ccw;
        auto const blend   = surface.alpha == mesh::AlphaMode::blend;
        device.blend       = static_cast<unsigned>(blend ? graphics::blend_mode::alpha : graphics::blend_mode::opaque);
        device.write_depth = write && !blend;
        device.threshold   = surface.alpha == mesh::AlphaMode::mask ? surface.cutoff : -1.f;
        device.comparison  = graphics::alpha_compare::greater_equal;
        // The legacy GPU skin declaration has no COLOR_0. Evaluate its four
        // influences into reusable storage so vertex tints survive the lit stream.
        auto        output = device.mesh_vertices(part.skin.vertices.size());
        auto const  tint   = math::Color::from_argb_u32(color);
        auto const& m      = surface.material;
        for (auto i = 0uz; i < output.size(); ++i) {
          auto const& v       = part.skin.vertices[i];
          auto const  weights = std::bit_cast<std::array<float, 4>>(v.weights);
          auto const  indices = std::bit_cast<std::array<float, 4>>(v.indices);
          math::Vec4  position{}, normal{};
          for (auto j = 0uz; j < 4; ++j) {
            if (weights[j] == 0.f) continue;
            auto const matrix = matrices.get_matrix(static_cast<int>(indices[j]));
            position =
              position + math::mul(math::Vec4{v.position.x, v.position.y, v.position.z, 1}, matrix) * weights[j];
            normal = normal + math::mul(math::Vec4{v.normal.x, v.normal.y, v.normal.z, 0}, matrix) * weights[j];
          }
          auto const c         = part.colors[i];
          auto const n         = math::normalize(math::Vec3{normal.x, normal.y, normal.z});
          auto const intensity = ranges::max(0.f, -math::dot(n, math::normalize(device.light.direction)));
          auto const channel   = [&](float session::ColorValue::* component, float vertex) {
            auto const lighting =
              device.lighting ? device.light.ambient.*component + intensity * (device.light.diffuse.*component) : 1.f;
            return (m.diffuse.*component) * vertex * lighting + m.emissive.*component;
          };
          math::Color const shaded{
            channel(&session::ColorValue::r, c.x) * tint.r,
            channel(&session::ColorValue::g, c.y) * tint.g,
            channel(&session::ColorValue::b, c.z) * tint.b,
            surface.alpha == mesh::AlphaMode::opaque ? 1.f : m.diffuse.a * c.w * tint.a
          };
          output[i] = {
            {position.x, position.y, position.z},
            shaded.to_argb_u32(), v.uv
          };
        }
        submit({primitive, static_cast<int>(output.size() / 3), output.data(), {}, 1, false, false}, texture);
        device.cull        = old_cull;
        device.blend       = old_blend;
        device.write_depth = write;
        device.threshold   = old_threshold;
        device.comparison  = old_test;
      } else if (skin) {
        if (!part.skin.valid()) return;
        auto count = part.skin.indices.empty() ? part.skin.vertices.size() : part.skin.indices.size();
        if (!std::in_range<int>(count)) return;
        skin_parameters(*draw.shader, device, matrices, color);
        submit(
          {primitive, static_cast<int>(count) / 3, part.skin.vertices.data(), part.skin.indices, 3, false, false},
          texture
        );
      } else if (!part.vertices.empty() && std::in_range<int>(part.vertices.size())) {
        submit(
          {primitive, static_cast<int>(part.vertices.size()) / 3, part.vertices.data(), {}, 2, false, false}, texture
        );
      }
    });
  }
}
}  // namespace engine::runtime
