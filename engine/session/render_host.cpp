module dnc.engine.session.render_session;
import std;
import dnc.engine.asset.unicode;

namespace engine::runtime {
auto skin_source() noexcept -> std::string_view {
  return ""
         "\t\tfloat4 lightDirection;  \r\n"
         "\t\tfloat4 materialAmbient : MATERIALAMBIENT;\r\n"
         "\t\tfloat4 materialDiffuse : MATERIALDIFFUSE;\r\n"
         "\t\tfloat fogNear;\r\n"
         "\t\tfloat fogFar;\r\n"
         "\t\tstatic const int MAX_MATRICES = 80;\r\n"
         "\t\tfloat4x3 mWorldMatrixArray[MAX_MATRICES] : WORLDMATRIXARRAY;\r\n"
         "\t\tfloat4x4 mViewProj : VIEWPROJECTION;\r\n"
         "\t\t\r\n"
         "\t\tstruct VS_INPUT\r\n"
         "\t\t{\r\n"
         "\t\t\tfloat4  pos          : POSITION;\r\n"
         "\t\t\tfloat4  blendWeights : BLENDWEIGHT;\r\n"
         "\t\t\tfloat4  blendIndices : BLENDINDICES;\r\n"
         "\t\t\tfloat3  normal       : NORMAL;\r\n"
         "\t\t\tfloat2  tex0         : TEXCOORD0;\r\n"
         "\t\t};\r\n"
         "\t\t\t \r\n"
         "\t\tstruct VS_OUTPUT\r\n"
         "\t\t{\r\n"
         "\t\t\tfloat4  pos     : POSITION;\r\n"
         "\t\t\tfloat4  diffuse : COLOR;\r\n"
         "\t\t\tfloat2  tex0    : TEXCOORD0;\r\n"
         "\t\t\tfloat   fog     : FOG;\r\n"
         "\t\t};\r\n"
         "\t\t\r\n"
         "\t\tfloat3 CalcDiffuse(float3 normal)\r\n"
         "\t\t{\r\n"
         "\t\t\tfloat res;\r\n"
         "\t\t\tres = max(0.0f, dot(normal, lightDirection.xyz));   \r\n"
         "\t\t\treturn (res);\r\n"
         "\t\t}\r\n"
         "\t\t\r\n"
         "\t\tVS_OUTPUT DefaultTransform(VS_INPUT i, uniform int numBones)\r\n"
         "\t\t{\r\n"
         "\t\t\tVS_OUTPUT o;\r\n"
         "\t\t\tfloat3 pos = 0.0f;\r\n"
         "\t\t\tfloat3 normal = 0.0f;    \r\n"
         "\t\t\tfloat lastWeight = 0.0f;\r\n"
         "\t\t\r\n"
         "\t\t\tfloat blendWeights[4] = (float[4])i.blendWeights;\r\n"
         "\t\t\tint idxAry[4] = (int[4])i.blendIndices;\r\n"
         "\t\t\r\n"
         "\t\t\tfor (int iBone = 0; iBone < numBones-1; iBone++)\r\n"
         "\t\t\t{\r\n"
         "\t\t\t\tlastWeight = lastWeight + blendWeights[iBone];\r\n"
         "\t\t\t\tpos += mul(i.pos, mWorldMatrixArray[idxAry[iBone]]) * blendWeights[iBone];\r\n"
         "\t\t\t\tnormal += mul(i.normal, mWorldMatrixArray[idxAry[iBone]]) * blendWeights[iBone];\r\n"
         "\t\t\t}\r\n"
         "\t\t\tlastWeight = 1.0f - lastWeight; \r\n"
         "\t\t\r\n"
         "\t\t\tpos += (mul(i.pos, mWorldMatrixArray[idxAry[numBones-1]]) * lastWeight);\r\n"
         "\t\t\tnormal += (mul(i.normal, mWorldMatrixArray[idxAry[numBones-1]]) * lastWeight); \r\n"
         "\t\t\to.pos = mul(float4(pos.xyz, 1.0f), mViewProj);\r\n"
         "\t\t\r\n"
         "\t\t\r\n"
         "\t\t\tnormal = normalize(normal);\r\n"
         "\t\t\to.diffuse.xyz = materialAmbient.xyz + CalcDiffuse(normal) * materialDiffuse.xyz;\r\n"
         "\t\t\to.diffuse.w = materialAmbient.w * materialDiffuse.w;\r\n"
         "\t\t\r\n"
         "\t\t\to.tex0 = i.tex0;\r\n"
         "\t\t\to.fog = fogFar <= fogNear ? (o.pos.z < fogFar ? 1.0f : 0.0f) : 1.0f - (o.pos.z - fogNear) / (fogFar - fogNear);\r\n"
         "\t\t\r\n"
         "\t\t\treturn o;\r\n"
         "\t\t}\r\n"
         "\t\t\r\n"
         "\t\ttechnique BasicTec\r\n"
         "\t\t{\r\n"
         "\t\t\tpass P0\r\n"
         "\t\t\t{\r\n"
         "\t\t\t\tVertexShader = compile vs_2_0 DefaultTransform(4);\r\n"
         "\t\t\t}\r\n"
         "\t\t}\r\n"
         "\t\t\r\n"
         "\t";
}

namespace {
auto shader_text(VfsHost& files, std::string const& key) -> std::expected<std::string, std::string> {
  auto reader = files.resolve(key);
  if (!reader || !reader->open()) return std::unexpected("ShaderManager: Failed to load shader [" + key + "]");
  if (reader->size() < 0 || reader->size() > 16 * 1024 * 1024) return std::unexpected("Invalid shader size: " + key);
  std::vector<std::byte> bytes(static_cast<std::size_t>(reader->size()));
  if (reader->read(bytes) != bytes.size()) return std::unexpected("Cannot read shader: " + key);
  auto decoded = text::decode_text(bytes, text::script_codepage());
  if (!decoded) return std::unexpected("Invalid shader encoding: " + key);
  auto utf = text::to_utf8(decoded->text);
  if (!utf) return std::unexpected("Invalid shader encoding: " + key);
  return std::move(*utf);
}

// Expand includes through the same mounts as the effect. Hash the expanded
// source so that a change to a helper also invalidates its consumers.
auto expand_shader(VfsHost& files, std::string const& key, std::string_view text, std::string& output, unsigned depth)
  -> bool {
  if (depth > 32) return false;
  auto trim = [](std::string_view s) {
    return s.substr(std::min(s.find_first_not_of(" \t"), s.size()));
  };
  while (!text.empty()) {
    auto line = text.substr(0, text.find('\n'));
    text.remove_prefix(std::min(line.size() + 1, text.size()));
    auto part = trim(line);
    if (part.starts_with('#')) {
      part = trim(part.substr(1));
      if (part.starts_with("include")) {
        part = trim(part.substr(7));
        if (part.empty() || (part.front() != '"' && part.front() != '<')) return false;
        auto end = part.find(part.front() == '"' ? '"' : '>', 1);
        if (end == std::string_view::npos) return false;
        auto child = key.substr(0, key.find_last_of("/\\") + 1);
        child += part.substr(1, end - 1);
        auto source = shader_text(files, child);
        if (!source || !expand_shader(files, child, *source, output, depth + 1)) return false;
        continue;
      }
    }
    output.append(line).push_back('\n');
    if (output.size() > 16 * 1024 * 1024) return false;
  }
  return true;
}
}  // namespace

auto compile_shader(GraphicsHost& host, VfsHost* files, ShaderSource input) -> shader::BuildResult {
  auto const& label = input.label;
  std::string source, expanded;
  if (!input.text) {
    if (!files) return std::unexpected("ShaderManager: Failed to load shader [" + label + "]");
    auto decoded = shader_text(*files, input.key);
    if (!decoded) return std::unexpected(decoded.error());
    source = std::move(*decoded);
  }
  auto const* program = input.text ? input.text : &source;
  if (files && program->contains('#')) {
    if (!expand_shader(*files, input.key, *program, expanded, 0))
      return std::unexpected("Invalid shader include: " + label);
    program = &expanded;
  }
  auto result = host.shader_cache.compile(*program);
  if (!result)
    return std::unexpected(
      "ShaderManager: Shader compile failed ["
      + label
      + "]\r\n\t"
      + result.error()
    );
  return std::move(*result);
}

void ShaderHost::release_texture_slot(std::string_view name) {
  if (auto slot = state_.texture(name); slot && slot->index < textures_.size()) {
    textures_[slot->index].reset();
    available_.push_back(slot->index);
  }
}

void ShaderHost::set(std::string name, float value) {
  release_texture_slot(name);
  state_.set(std::move(name), value);
}

void ShaderHost::set(std::string name, math::Vec4 value) {
  release_texture_slot(name);
  state_.set(std::move(name), value);
}

void ShaderHost::set(std::string name, math::Mat4 const& value) {
  release_texture_slot(name);
  state_.set(std::move(name), value);
}

void ShaderHost::set(std::string name, std::vector<float> value) {
  release_texture_slot(name);
  state_.set(std::move(name), std::move(value));
}

void ShaderHost::set(std::string name, std::vector<math::Mat4> value) {
  release_texture_slot(name);
  state_.set(std::move(name), std::move(value));
}

void ShaderHost::texture(std::string name, TextureRef value) {
  if (auto slot = state_.texture(name); slot && slot->index < textures_.size()) {
    textures_[slot->index] = std::move(value);
    return;
  }
  auto index = textures_.size();
  if (available_.empty()) textures_.emplace_back(std::move(value));
  else {
    index = available_.back();
    available_.pop_back();
    textures_[index] = std::move(value);
  }
  state_.set(std::move(name), shader::TextureSlot{index});
}

auto ShaderHost::texture_at(std::string_view name) const -> TextureRef {
  auto slot = state_.texture(name);
  return slot && slot->index < textures_.size() ? textures_[slot->index] : nullptr;
}

auto VertexContext::constants(GraphicsHost const& host) const -> shader::VertexConstants {
  auto const& vp{host.viewport};
  auto const left{static_cast<float>(vp.X)}, top{static_cast<float>(vp.Y)};
  auto const ortho{math::ortho_off_center_lh(
    left, left + static_cast<float>(std::max(1, vp.Width)), top + static_cast<float>(std::max(1, vp.Height)), top, 0, 1
  )};
  auto const transform{world ? *world : math::identity()};
  auto const view_projection{spatial ? math::mul(host.view, host.projection) : ortho};
  return {
    .world = transform,
    .view = spatial ? host.view : math::identity(),
    .projection = spatial ? host.projection : ortho,
    .view_projection = view_projection,
    .world_view_projection = spatial ? math::mul(transform, view_projection)
                                     : camera ? math::mul(*camera, ortho) : ortho,
    .tint = math::Color::from_argb_u32(tint),
    .fog_color = host.fog.color,
    .fog_distance = {host.fog.start, host.fog.end},
    .fog_enabled = spatial && host.fog.enabled
  };
}

auto ShaderHost::bind(
  GraphicsHost& host, std::shared_ptr<preload::GpuEffect> const& effect, int pass, VertexContext context
) const -> bool {
  if (!effect || pass < 0) return false;
  auto        selected = state_.select(effect->program);
  auto const& list     = effect->program.techniques;
  if (!selected || *selected >= list.size() || std::cmp_greater_equal(pass, list[*selected].passes.size()))
    return false;
  auto const& code   = list[*selected].passes[static_cast<unsigned>(pass)];
  auto const  handle = host.resolve(effect);
  if (!handle.generation) return false;
  auto& b     = host.binding;
  b.shader    = handle;
  b.technique = *selected;
  b.pass      = static_cast<unsigned>(pass);
  b.textures  = {};
  b.vertex    = !code.vertex.empty();
  if (b.vertex) {
    auto const vertex{context.constants(host)};
    state_.constants(code, b.cbuffer_bytes, &vertex);
  } else state_.constants(code, b.cbuffer_bytes);
  for (auto const& t: code.textures) {
    if (auto entry = texture_at(t.name); entry && t.slot < b.textures.size())
      b.textures[t.slot] = host.resolve(entry->asset());
  }
  return true;
}

void ShaderHost::unbind(GraphicsHost& host) {
  auto& b     = host.binding;
  b.shader    = {};
  b.vertex    = false;
  b.technique = b.pass = 0;
  b.cbuffer_bytes.clear();
  b.textures = {};
}

auto RenderHost::world(session::Transform3D const& transform, bool screen) const -> math::Mat4 {
  return screen ? transform.screen_matrix(graphics, camera) : transform.calculate_world_matrix();
}

auto
RenderHost::expand(session::SpriteList2DBuffer& buffer, session::Transform3D const& transform, ObjectDraw draw) const
  -> session::VertexStream {
  auto data = draw.list ? buffer.expanded_list(transform, camera, graphics.subpixel_rendering())
                        : buffer.expand(transform, camera, graphics.subpixel_rendering());
  return buffer.stream(draw.primitive, data, draw.sprite, linear);
}
}  // namespace engine::runtime
