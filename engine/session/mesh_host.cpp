module dnc.engine.session.render_session;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.math;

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

auto parse_mesh(MeshSource source, engine::FunctionRef<TextureRef(std::string const&)> texture) -> MeshResult {
  auto invalid = std::unexpected(mesh::ParseError{0, L"Invalid mesh data"});
  if (source.bytes.empty()) return invalid;
  std::shared_ptr<MeshAsset> asset = std::make_unique<MeshAsset>();
  if (source.kind == MeshKind::plain) {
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
  auto parsed = mesh::parse_elfreina(source.bytes);
  if (!parsed) return std::unexpected(parsed.error());
  for (auto const& mat: parsed->materials) {
    auto& surface    = asset->surfaces.emplace_back();
    surface.material = {rgba(mat.diffuse), rgba(mat.ambient), rgba(mat.specular), rgba(mat.emissive), mat.sharpness};
    if (!mat.texture.empty()) surface.texture = texture(std::string(source.directory) + io::utf8_path(mat.texture));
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
    for (auto const& v: part.vertices) {
      vertices.position(i, v.position);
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
    return asset->model->bone_matrix(pose, io::native_path(name), {scale_, angle_, position_})
      .value_or(math::identity());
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
    if (!draw.shader) return;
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
      if (skin) {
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
