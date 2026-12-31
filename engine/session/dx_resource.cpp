module dnc.engine.session.dx;
import std;
import dnc.engine.core.math;
import dnc.engine.core.utility;
import dnc.engine.platform;
import dnc.engine.audio;
import dnc.engine.audio.spectrum;
import dnc.engine.audio.sound;
import dnc.engine.script.vm;
import dnc.engine.session.render_session;
import dnc.engine.session.vfs_host;

namespace ranges = std::ranges;

namespace engine::dx {
namespace {
auto pack_matrix(math::Mat4 const& matrix) -> std::vector<double> {
  std::vector<double> result;
  result.reserve(16);
  for (auto const& row: matrix.m) result.append_range(row);
  return result;
}

auto configure(Image const& texture, bool mipmap, bool npot) -> bool {
  if (!texture || !texture->data) return false;
  auto&            entry{*texture->data};
  std::scoped_lock lock{entry.mutex};
  if (entry.loaded() && !entry.image) return false;
  entry.mipmap       = mipmap ? preload::MipmapMode::on : preload::MipmapMode::off;
  entry.pad_to_power = !npot;
  if (entry.loaded()) {
    entry.image->mipmap       = entry.mipmap;
    entry.image->pad_to_power = !npot;
  }
  return true;
}
}  // namespace

auto DxScript::ObjSound_GetSamplesFFT(int id, int duration, int resolution, bool logarithmic) -> std::vector<double> {
  if (resolution <= 0 || resolution > 1048576) return {};
  std::vector<double> result(static_cast<std::size_t>(resolution));
  auto*               obj{dx_cast<Sound>(ports_, get_object_pointer(id))};
  auto*               files{client_ports().files};
  if (!obj || !files || !obj->player_ || duration <= 0) return result;
  auto const voice{obj->player_->snapshot()};
  if (!voice || !voice->playing || !voice->stream.channels || voice->stream.sample_rate < 128) return result;
  auto source{files->open(obj->player_->get_path())};
  if (!source) return result;
  auto       decoder{audio::Decoder::open(std::move(*source), false)};
  auto const rate{voice->stream.sample_rate};
  if (!decoder || !decoder->seek(static_cast<std::uint64_t>(voice->position * rate))) return result;
  auto const frames{static_cast<std::size_t>(
    ranges::clamp(static_cast<std::uint64_t>(duration) * rate / 1000, std::uint64_t{32}, std::uint64_t{rate / 4})
  )};
  auto const channels = voice->stream.channels;
  if (channels > 2 || decoder->info().channels != channels) return result;
  audio::Spectrum const spectrum{
    .frames      = frames,
    .channels    = channels,
    .bits        = voice->stream.bits_per_sample,
    .zlabel      = profile_.active == script::Dialect::zlabel,
    .logarithmic = logarithmic
  };
  std::vector<float> samples((spectrum.zlabel ? frames : frames / channels) * channels);
  if (auto got = decoder->read(samples)) spectrum.analyze(std::span{samples}.first(*got * channels), result);
  return result;
}

auto DxScript::GetSoundDivisionVolumeRate(int group) -> double {
  auto* device{ports_.sounds};
  return device && group >= 0 && std::cmp_less(group, device->division_rates.size())
         ? device->division_rates[static_cast<std::size_t>(group)]
         : 0.;
}

auto DxScript::SetSoundDivisionVolumeRate(int group, double rate) -> void {
  auto* device{ports_.sounds};
  if (!device || group < 0 || std::cmp_greater_equal(group, device->division_rates.size()) || !std::isfinite(rate))
    return;
  rate = ranges::clamp(rate, 0., 100.);
  if (auto* sounds{ports_.services.sounds}; sounds && !sounds->volume(static_cast<audio::division>(group), rate)) {
    ++sound_failures_;
    return;
  }
  device->division_rates[static_cast<std::size_t>(group)] = rate;
}

auto DxScript::GetVirtualKeyMapping(int key) -> ScriptValue {
  auto*      mapping{ports_.keys ? ports_.keys->get_virtual_key(key) : nullptr};
  auto const code{mapping ? mapping->get_key_code() : -1};
  auto       button{mapping ? mapping->get_pad_button() : -1};
  if (button >= 4) button += 4;
  std::vector values{ScriptValue::integer(code), ScriptValue::integer(button)};
  return create_value_array_value(values);
}

auto DxScript::GetWindowedWidth() -> int {
  auto const* host{ports_.services.graphics};
  return host && host->device.width ? static_cast<int>(host->device.width) : Func_GetScreenWidth();
}

auto DxScript::GetWindowedHeight() -> int {
  auto const* host{ports_.services.graphics};
  return host && host->device.height ? static_cast<int>(host->device.height) : Func_GetScreenHeight();
}

auto DxScript::IsFullscreenMode() -> bool { return ports_.services.graphics && ports_.services.graphics->fullscreen(); }

auto DxScript::SetEnableAntiAliasing(bool enable) -> bool {
  auto* host{ports_.services.graphics};
  if (!host || !host->active()) return false;
  // Rebuild the multisampled canvas at the next frame boundary, after pending draws.
  host->antialias = enable;
  return true;
}

auto DxScript::IsVertexShaderSupported(int major, int minor) -> bool {
  return major >= 0 && minor >= 0 && ports_.graphics && ports_.graphics->is_pixel_shader_supported(major, minor);
}

auto DxScript::SetFullscreenDisplayShader(int id) -> bool {
  auto* host{ports_.services.graphics};
  if (!host) return false;
  auto shader{object_table().shader_slot_at(id)};
  host->display_shader = shader;
  host->display_effect = shader ? shader->effect : nullptr;
  return shader != nullptr;
}

auto DxScript::SetWindowedDisplayShader(int id) -> bool {
  auto* host{ports_.services.graphics};
  if (!host) return false;
  auto shader{object_table().shader_slot_at(id)};
  host->windowed_shader = shader;
  host->windowed_effect = shader ? shader->effect : nullptr;
  return shader != nullptr;
}

auto DxScript::LoadMesh(std::string path) -> bool {
  if (path.empty()) return false;
  path = PathProperty::get_unique(std::move(path));
  if (map_mesh_.contains(path)) return true;
  auto const ext = utility::ascii_case(PathProperty::get_file_extension(path), false);
  auto       mesh{dx_mesh(ports_, ext == ".elem" || ext == ".glb" || ext == ".gltf")};
  if (!mesh->create_from_file(path)) return false;
  add_mesh_resource(std::move(path), std::move(mesh));
  return true;
}

auto DxScript::RemoveMesh(std::string path) -> void { map_mesh_.erase(PathProperty::get_unique(std::move(path))); }

auto DxScript::LoadTextureEx(std::string path, bool mipmap, bool npot) -> bool {
  if (path.empty()) return false;
  path = PathProperty::get_unique(std::move(path));
  if (find_texture(path)) return true;
  if (!Func_LoadTexture(path)) return false;
  auto found{map_texture_.find(path)};
  return found != map_texture_.end() && configure(found->second, mipmap, npot);
}

auto DxScript::LoadTextureInLoadThreadEx(std::string path, bool mipmap, bool npot) -> bool {
  if (path.empty()) return false;
  path = PathProperty::get_unique(std::move(path));
  if (find_texture(path)) return true;
  if (!Func_LoadTextureInLoadThread(path)) return false;
  auto found{map_texture_.find(path)};
  return found != map_texture_.end() && configure(found->second, mipmap, npot);
}

auto DxScript::ClearRenderTargetA2(std::string_view name, int a, int r, int g, int b) -> bool {
  // The packed overload saturates ARGB. The rectangular overload takes RGBA bytes.
  auto const channel = [](int n) { return ranges::clamp(n, 0, 255); };
  return ClearRenderTargetA3(
    name,
    channel(r),
    channel(g),
    channel(b),
    channel(a),
    0,
    0,
    std::numeric_limits<int>::max(),
    std::numeric_limits<int>::max()
  );
}

auto DxScript::ClearRenderTargetA3(
  std::string_view name,
  int              r,
  int              g,
  int              b,
  int              a,
  int              left,
  int              top,
  int              right,
  int              bottom
) -> bool {
  std::string key{name};
  auto        target{find_texture(key)};
  if (!target && ports_.textures) target = ports_.textures->get_texture(key);
  auto  asset{target && target->data ? target->data->asset() : nullptr};
  auto* device{ports_.graphics};
  if (!device || !asset || !asset->target) return false;
  auto const width{static_cast<int>(asset->pixels.width)}, height{static_cast<int>(asset->pixels.height)};
  left   = ranges::clamp(left, 0, width);
  right  = ranges::clamp(right, 0, width);
  top    = ranges::clamp(top, 0, height);
  bottom = ranges::clamp(bottom, 0, height);
  if (left >= right || top >= bottom) return false;
  auto const             color{argb(a & 255, r & 255, g & 255, b & 255)};
  graphics::Region const rect{left, top, right, bottom};
  if (device->rendering())
    device->with_render_target(target, [&] {
      device->services.graphics->clear_area(rect, math::Color::from_argb_u32(color));
    });
  else {
    if (!left && !top && right == width && bottom == height) {
      asset->clears.clear();
      asset->pending_clear = true;
    }
    if (color || left || top || right != width || bottom != height) asset->clears.push_back({color, rect});
  }
  return true;
}

auto DxScript::ObjShader_SetShaderT(int id, std::string name, std::string source) -> bool {
  auto* host{ports_.services.graphics};
  if (!host || !ports_.shaders || !object_table().renderable(id) || source.empty()) return false;
  auto program{runtime::compile_shader(*host, client_ports().files, {.key = name, .label = name, .text = &source})};
  if (!program) {
    report_script_error(script::to_script_text(program.error()));
    return false;
  }
  auto shader{dx_shader(ports_)};
  shader->effect          = std::make_unique<preload::GpuEffect>();
  shader->effect->program = std::move(*program);
  shader->path            = name;
  if (!shader->effect->program.techniques.empty())
    shader->set_technique(shader->effect->program.techniques.front().name);
  ports_.shaders->shaders.insert_or_assign(name, shader);
  object_table().set_object_shader(id, shader);
  return true;
}

auto DxScript::ObjShader_ValidateTechnique(int id, std::string_view name) -> bool {
  auto shader{object_table().shader_slot_at(id)};
  return shader && shader->effect && ranges::any_of(shader->effect->program.techniques, [&](auto const& technique) {
    return technique.name == name && !technique.passes.empty();
  });
}

auto DxScript::ObjShader_GetTexture(int id, std::string_view name) -> std::string {
  auto shader{object_table().shader_slot_at(id)};
  auto texture{shader ? shader->texture_at(name) : nullptr};
  return texture ? texture->get_name() : std::string{};
}

auto DxScript::ObjShader_GetFloat(int id, std::string_view name) -> double {
  auto        shader{object_table().shader_slot_at(id)};
  auto const* value{shader ? shader->parameters().scalar(name) : nullptr};
  if (value) return *value;
  auto defaults{ObjShader_GetFloatArray(id, name)};
  return defaults.empty() ? 0. : defaults.front();
}

auto DxScript::ObjShader_GetInt(int id, std::string_view name) -> int {
  auto        shader{object_table().shader_slot_at(id)};
  auto const* value{shader ? shader->parameters().integer(name) : nullptr};
  return value ? *value : 0;
}

auto DxScript::ObjShader_GetVector(int id, std::string_view name) -> std::vector<double> {
  auto        shader{object_table().shader_slot_at(id)};
  auto const* value{shader ? shader->parameters().vector(name) : nullptr};
  if (!value) return {0, 0, 0, 0};
  return {value->x, value->y, value->z, value->w};
}

auto DxScript::ObjShader_GetMatrix(int id, std::string_view name) -> std::vector<double> {
  auto        shader{object_table().shader_slot_at(id)};
  auto const* value{shader ? shader->parameters().matrix(name) : nullptr};
  return pack_matrix(value ? *value : math::identity());
}

auto DxScript::ObjShader_GetMatrixArray(int id, std::string_view name) -> ScriptValue {
  auto                     shader{object_table().shader_slot_at(id)};
  auto const*              value{shader ? shader->parameters().matrix_array(name) : nullptr};
  std::vector<ScriptValue> result;
  if (value)
    for (auto const& m: *value) result.push_back(create_real_array_value(pack_matrix(m)));
  return create_value_array_value(result);
}

auto DxScript::ObjShader_GetIntArray(int id, std::string_view name) -> ScriptValue {
  auto        shader{object_table().shader_slot_at(id)};
  auto const* value{shader ? shader->parameters().integer_array(name) : nullptr};
  return create_integer_array(value ? std::span<std::int32_t const>{*value} : std::span<std::int32_t const>{});
}

auto DxScript::ColorHexRGBtoHSV(std::int64_t color) -> ScriptValue {
  auto const c{static_cast<std::uint32_t>(color)};
  return ColorRGBtoHSV(session::get_color_r(c), session::get_color_g(c), session::get_color_b(c));
}

auto DxScript::ColorRGBtoHSV(int r, int g, int b) -> ScriptValue {
  r &= 255;
  g &= 255;
  b &= 255;
  auto const high{ranges::max({r, g, b})}, delta{high - ranges::min({r, g, b})};
  double     hue{};
  if (delta) {
    if (high == r) hue = 60. * (g - b) / delta;
    else if (high == g) hue = 120. + 60. * (b - r) / delta;
    else hue = 240. + 60. * (r - g) / delta;
    if (hue < 0) hue += 360;
  }
  std::vector values{
    ScriptValue::integer(static_cast<int>(hue)),
    ScriptValue::integer(high ? 255 * delta / high : 0),
    ScriptValue::integer(high)
  };
  return create_value_array_value(values);
}
}  // namespace engine::dx
