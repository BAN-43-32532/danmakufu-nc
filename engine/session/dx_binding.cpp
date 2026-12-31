module dnc.engine.session.dx;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.utility;
import dnc.engine.asset.unicode;
import dnc.engine.core.math;
import dnc.engine.sim.world;
import dnc.engine.session.render_session;
import dnc.engine.session.render_type;
import dnc.engine.session.vfs_host;
import dnc.engine.session.input;
import dnc.engine.platform;
import dnc.engine.audio;
import dnc.engine.audio.sound;
import dnc.engine.script.file;
import dnc.engine.script.vm;

namespace ranges = std::ranges;

namespace engine::dx {
using script::number;
using script::to_mbcs;
using script::to_wide;
using script::TypeData;

namespace {
auto property_key(VirtualMachine& machine, dx::Objects& manager, ScriptValue const& name) {
  auto& store = manager.properties_;
  return machine.data_sites()[0].property(name, store.epoch, [&] {
    auto view = name.points();
    if (!view.empty()) return store.intern(view);
    return store.intern(engine::text::to_utf32(name.as_string()).value_or(U""));
  });
}

auto property(
  VirtualMachine&      vm,
  dx::Objects&         objects,
  int                  id,
  ScriptValue const&   name,
  DxScript::PropertyOp op,
  ScriptValue const*   data = nullptr
) -> ScriptValue {
  if (!objects.is_existing_object(static_cast<unsigned>(id))) {
    if (op == DxScript::PropertyOp::exists && vm.get_engine()->dialect_profile().semantics.typed_int64)
      return ScriptValue(vm.get_engine()->get_boolean_type(), false);
    return op == DxScript::PropertyOp::fallback && data ? *data : ScriptValue{};
  }
  auto& head  = objects.property_set_index(static_cast<unsigned>(id));
  auto& store = objects.properties_;
  auto  key   = property_key(vm, objects, name);
  if (op == DxScript::PropertyOp::erase) {
    store.erase({head, key});
    return {};
  }
  auto* found = store.locate(head, key, op == DxScript::PropertyOp::write);
  if (op == DxScript::PropertyOp::exists)
    return ScriptValue(vm.get_engine()->get_boolean_type(), static_cast<bool>(found));
  if (op == DxScript::PropertyOp::write && found && data) {
    *found = *data;
    return {};
  }
  return found ? *found : op == DxScript::PropertyOp::fallback && data ? *data : ScriptValue{};
}

auto edit_sprite(Ports const& ports, dx::Objects& manager, int id, auto apply) -> void {
  auto const slot = manager.resolve_slot(static_cast<unsigned>(id));
  if (slot.kind() == engine::world::Kind::sprite) {
    auto sprite = manager.sprite_row(slot);
    apply(sprite);
  } else if (
    auto* obj = dx_cast<Plane>(ports, manager.slot_object(static_cast<unsigned>(id), slot)); obj && obj->actor_sprite()
  ) {
    apply(*obj->actor_sprite());
  }
}
}  // namespace

auto DxScript::Func_ObjRender_GetX(int id) -> float {
  return render_component<Transform::position, &math::Vec3::x>(id);
}

auto DxScript::Func_ObjRender_GetY(int id) -> float {
  return render_component<Transform::position, &math::Vec3::y>(id);
}

auto DxScript::Func_ObjRender_GetZ(int id) -> float {
  return render_component<Transform::position, &math::Vec3::z>(id);
}

auto DxScript::Func_ObjRender_GetAngleX(int id) -> float {
  return render_component<Transform::angle, &math::Vec3::x>(id);
}

auto DxScript::Func_ObjRender_GetAngleY(int id) -> float {
  return render_component<Transform::angle, &math::Vec3::y>(id);
}

auto DxScript::Func_ObjRender_GetAngleZ(int id) -> float {
  return render_component<Transform::angle, &math::Vec3::z>(id);
}

auto DxScript::Func_ObjRender_GetScaleX(int id) -> float {
  return render_component<Transform::scale, &math::Vec3::x>(id);
}

auto DxScript::Func_ObjRender_GetScaleY(int id) -> float {
  return render_component<Transform::scale, &math::Vec3::y>(id);
}

auto DxScript::Func_ObjRender_GetScaleZ(int id) -> float {
  return render_component<Transform::scale, &math::Vec3::z>(id);
}

auto DxScript::clear_resources() -> void {
  map_texture_.clear();
  ++map_texture_version_;
  last_texture_path_ = nullptr;
  last_texture_key_  = {};
  texture_paths_.clear();
  map_mesh_.clear();

  for (auto& [path, player]: map_sound_player_) {
    if (get_object_manager() != nullptr) object_table().delete_reserved_sound(player);
    if (!player->mark_for_deletion()) ++sound_failures_;
  }
  map_sound_player_.clear();
  sound_sources_.clear();
}

auto DxScript::find_texture(std::string const& name) -> Image {
  auto it = map_texture_.find(name);
  if (it == map_texture_.end()) return {};
  auto const& data = it->second->data;
  if (data && (!data->loaded() || data->image)) return it->second;
  // A background request may have failed after the script cached its ticket.
  map_texture_.erase(it);
  ++map_texture_version_;
  return {};
}

auto DxScript::Func_InstallFont(std::string const& path) -> bool {
  if (path.empty() || !ports_.fonts) return false;
  return ports_.fonts->add_font_from_file(path);
}

auto DxScript::Func_LoadSound(std::string path) -> bool {
  if (path.empty()) return false;
  path = PathProperty::get_unique(std::move(path));
  if (typed_script()) {
    if (sound_sources_.contains(path)) return true;
    auto* catalog = ports_.services.sounds;
    auto* files   = client_ports().files;
    if (!catalog || !files) return false;
    auto source = catalog->pin(path, [&] { return files->open(path); });
    if (!source) return false;
    sound_sources_.emplace(std::move(path), std::move(*source));
    return true;
  }
  if (map_sound_player_.contains(path)) return true;
  if (!ports_.sounds) return false;
  auto player = ports_.sounds->get_player(path, true);
  if (player != nullptr) map_sound_player_[path] = player;
  return player != nullptr;
}

auto DxScript::Func_RemoveSound(std::string path) -> void {
  if (path.empty()) return;
  path = PathProperty::get_unique(std::move(path));
  if (typed_script()) {
    sound_sources_.erase(path);
    return;
  }
  auto it = map_sound_player_.find(path);
  if (it == map_sound_player_.end()) return;
  if (get_object_manager() != nullptr) object_table().delete_reserved_sound(it->second);
  if (!it->second->mark_for_deletion()) ++sound_failures_;
  map_sound_player_.erase(it);
}

auto DxScript::sound_player(std::string const& path, bool play) -> runtime::Player {
  if (!typed_script()) {
    auto const it = map_sound_player_.find(path);
    return it == map_sound_player_.end() ? nullptr : it->second;
  }
  if (!play) return ports_.services.sounds ? ports_.services.sounds->first_player(path) : nullptr;
  if (!ports_.sounds) return {};
  auto player = ports_.sounds->get_player(path);
  if (player && !player->set_automatic_deletion()) {
    ++sound_failures_;
    return {};
  }
  return player;
}

auto DxScript::Func_PlayBGM(PlayBGMArgs params) -> void {
  auto& [path, loop_begin_frame, loop_end_frame] = params;
  if (path.empty()) return;
  auto player = sound_player(PathProperty::get_unique(std::move(path)), true);
  if (!player) return;
  if (!player->set_sound_division(0)) ++sound_failures_;

  SoundPlayer::PlayStyle style;
  style.set_loop_enable(true);
  style.set_loop_start_time(loop_begin_frame);
  style.set_loop_end_time(loop_end_frame);
  object_table().reserve_sound(player, style);
}

auto DxScript::Func_PlaySE(std::string path) -> void {
  if (path.empty()) return;
  auto player = sound_player(PathProperty::get_unique(std::move(path)), true);
  if (!player) return;
  if (!player->set_sound_division(1)) ++sound_failures_;

  SoundPlayer::PlayStyle style;
  style.set_loop_enable(false);
  object_table().reserve_sound(player, style);
}

auto DxScript::Func_StopSound(std::string path) -> void {
  if (path.empty()) return;
  auto player = sound_player(PathProperty::get_unique(std::move(path)), false);
  if (!player) return;
  if (typed_script()) object_table().cancel_path(player);
  else object_table().delete_reserved_sound(player);
  if (!player->stop_voice_playback()) ++sound_failures_;
}

auto DxScript::Func_GetKeyState(int key) -> int {
  return ports_.services.input ? ports_.services.input->key(typed_script() ? static_cast<std::int16_t>(key) : key) : 0;
}

auto DxScript::Func_GetMouseX() -> double {
  auto* graphics = ports_.graphics;
  if (!graphics) return 0;
  double res = graphics->get_mouse_position().x;
  return res;
}

auto DxScript::Func_GetMouseY() -> double {
  auto* graphics = ports_.graphics;
  if (!graphics) return 0;
  double res = graphics->get_mouse_position().y;
  return res;
}

auto DxScript::Func_GetMouseMoveZ() -> double {
  auto* input = ports_.services.input;
  return input && input->state ? input->motion(static_cast<double>(input->state->mouse_motion().wheel)) : 0;
}

auto DxScript::Func_GetMouseState(double button) -> int {
  return ports_.services.input ? ports_.services.input->button(number<int>(button)) : 0;
}

auto DxScript::Func_GetVirtualKeyState(int key) -> int {
  if (!ports_.keys) return 0;
  return ports_.keys->get_virtual_key_state(typed_script() ? static_cast<std::int16_t>(key) : key);
}

auto DxScript::Func_SetVirtualKeyState(double key, double input_state) -> void {
  auto* input = ports_.keys;
  if (input != nullptr) {
    int  id    = number<int>(key);
    int  state = number<int>(input_state);
    auto vkey  = input->get_virtual_key(id);
    if (vkey != nullptr) { vkey->set_key_state(state); }
  }
}

auto DxScript::Func_GetScreenWidth() -> int {
  auto* graphics = ports_.graphics;
  if (!graphics) return 0;
  int res = graphics->get_screen_width();
  return res;
}

auto DxScript::Func_GetScreenHeight() -> int {
  auto* graphics = ports_.graphics;
  if (!graphics) return 0;
  int res = graphics->get_screen_height();
  return res;
}

auto DxScript::Func_LoadTexture(std::string path) -> bool {
  if (path.empty()) return false;
  path = PathProperty::get_unique(std::move(path));
  if (find_texture(path)) return true;
  Image texture = dx_texture(ports_, {});
  if (!texture->create_from_file(path)) return false;
  map_texture_[path] = texture;
  ++map_texture_version_;
  return true;
}

auto DxScript::Func_LoadTextureInLoadThread(std::string path) -> bool {
  if (path.empty()) return false;
  path = PathProperty::get_unique(std::move(path));
  if (find_texture(path)) return true;
  Image      texture = dx_texture(ports_, {});
  bool const loaded{texture->create_from_file_in_load_thread(path)};
  if (loaded) {
    map_texture_[path] = texture;
    ++map_texture_version_;
  }
  return loaded || !typed_script();
}

auto DxScript::Func_RemoveTexture(std::string path) -> void {
  if (path.empty()) return;
  if (auto* catalog = ports_.services.textures) {
    if (auto target = catalog->named(path); target && target->explicit_target) {
      catalog->release(path);
      return;
    }
  }
  if (!map_texture_.contains(path)) path = PathProperty::get_unique(std::move(path));
  if (map_texture_.erase(path)) ++map_texture_version_;
}

auto DxScript::Func_GetTextureWidth(std::string path) -> double {
  if (path.empty() || !ports_.textures) return 0;
  auto data = ports_.textures->get_texture_data(PathProperty::get_unique(std::move(path)));
  return data != nullptr ? data->get_image_info().width : 0;
}

auto DxScript::Func_GetTextureHeight(std::string path) -> double {
  if (path.empty() || !ports_.textures) return 0;
  auto data = ports_.textures->get_texture_data(PathProperty::get_unique(std::move(path)));
  return data != nullptr ? data->get_image_info().height : 0;
}

auto DxScript::Func_SetFogEnable(bool b_enable) -> void { object_table().set_fog_param(b_enable, 0, 0, 0); }

auto DxScript::Func_SetFogParam(double start, double end, int r, int g, int b) -> void {
  auto const color = typed_script() ? argb(0, r, g, b) : argb(255, r & 255, g & 255, b & 255);
  object_table().set_fog_param(true, color, number<float>(start), number<float>(end));
}

auto DxScript::Func_CreateRenderTarget(std::string const& name) -> bool {
  if (find_texture(name)) return !typed_script();
  auto texture = dx_texture(ports_, {});
  if (!texture->create_target_texture(name)) return !typed_script();
  map_texture_.emplace(name, std::move(texture));
  ++map_texture_version_;
  return true;
}

auto DxScript::Func_SetRenderTarget(std::string const& name) -> void {
  if (!ports_.graphics || !ports_.textures) return;
  auto* texture_manager = ports_.textures;

  Image texture = find_texture(name);
  if (texture == nullptr) texture = texture_manager->get_texture(name);
  if (texture == nullptr) return;

  auto* graphics = ports_.graphics;
  if (!graphics->rendering()) return;
  graphics->with_render_target(texture, [&] { graphics->clear_render_target(); });
}

auto DxScript::Func_GetTransitionRenderTargetName() -> std::string {
  std::string res = "__RENDERTARGET_TRANSITION__";
  return res;
}

auto DxScript::Func_SaveRenderedTextureA1(SaveRenderedTextureA1Args params) -> ScriptValue {
  auto*      device = ports_.graphics;
  auto const written =
    device
    && save_rendered_texture(
      params.name_texture, params.path, 0, 0, device->get_screen_width(), device->get_screen_height(), IFF_BMP
    );
  return typed_script() ? create_boolean_value(written) : ScriptValue{};
}

auto DxScript::Func_SaveRenderedTextureA2(SaveRenderedTextureA2Args params) -> ScriptValue {
  auto& [name, path, l, t, r, b] = params;
  auto const written             = save_rendered_texture(name, path, l, t, r, b, IFF_BMP);
  return typed_script() ? create_boolean_value(written) : ScriptValue{};
}

auto DxScript::Func_IsPixelShaderSupported(IsPixelShaderSupportedArgs params) -> bool {
  auto const bias  = typed_script() ? 0. : .5;
  auto const major = number<int>(params.major_version + bias);
  auto const minor = number<int>(params.minor_version + bias);
  return major >= 0 && minor >= 0 && ports_.graphics && ports_.graphics->is_pixel_shader_supported(major, minor);
}

auto DxScript::Func_SetShader(SetShaderArgs params) -> void {
  auto& [id, min, max] = params;
  if (!object_table().renderable(id)) return;

  ShaderRef shader = object_table().shader_slot_at(id);

  auto object_manager = get_object_manager();
  object_manager->buckets_.set_shader_range(shader, min, max, typed_script());
}

auto DxScript::Func_SetShaderI(int id, double first, double last) -> void {
  if (!object_table().renderable(id)) return;

  ShaderRef shader = object_table().shader_slot_at(id);

  if (!std::isfinite(first) || !std::isfinite(last) || first < 0 || last < first) return;
  if (typed_script()) return object_table().buckets_.set_shader_indices(shader, number<int>(first), number<int>(last));
  int size = object_table().get_render_bucket_capacity();
  int min  = number<int>(first + 0.5);
  int max  = number<int>(last + 0.5);

  double pri_min = static_cast<double>(min) / ranges::max(1, size - 1);
  double pri_max = static_cast<double>(max) / ranges::max(1, size - 1);

  auto object_manager = get_object_manager();
  object_manager->set_shader(shader, pri_min, pri_max);
}

auto DxScript::Func_ResetShader(double min, double max) -> void {
  ShaderRef shader = nullptr;

  auto object_manager = get_object_manager();
  object_manager->buckets_.set_shader_range(shader, min, max, typed_script());
}

auto DxScript::Func_ResetShaderI(double first, double last) -> void {
  ShaderRef shader = nullptr;

  if (!std::isfinite(first) || !std::isfinite(last) || first < 0 || last < first) return;
  if (typed_script()) return object_table().buckets_.set_shader_indices(shader, number<int>(first), number<int>(last));
  int size = object_table().get_render_bucket_capacity();
  int min  = number<int>(first + 0.5);
  int max  = number<int>(last + 0.5);

  double pri_min = static_cast<double>(min) / ranges::max(1, size - 1);
  double pri_max = static_cast<double>(max) / ranges::max(1, size - 1);

  auto object_manager = get_object_manager();
  object_manager->set_shader(shader, pri_min, pri_max);
}

auto DxScript::Func_SetCameraFocusX(double setting) -> void {
  if (!ports_.services.camera) return;
  float x                        = number<float>(setting);
  ports_.services.camera->pos_.x = x;
}

auto DxScript::Func_SetCameraFocusY(double setting) -> void {
  if (!ports_.services.camera) return;
  float y                        = number<float>(setting);
  ports_.services.camera->pos_.y = y;
}

auto DxScript::Func_SetCameraFocusZ(double setting) -> void {
  if (!ports_.services.camera) return;
  float z                        = number<float>(setting);
  ports_.services.camera->pos_.z = z;
}

auto DxScript::Func_SetCameraFocusXYZ(SetCameraFocusXYZArgs params) -> void {
  if (!ports_.services.camera) return;
  auto& [x, y, z]                = params;
  ports_.services.camera->pos_.x = x;
  ports_.services.camera->pos_.y = y;
  ports_.services.camera->pos_.z = z;
}

auto DxScript::SetCameraMode(int mode) -> void {
  if (auto* camera{ports_.services.camera}) camera->look_at_mode = mode == CAMERA_LOOKAT;
}

auto DxScript::SetCameraPosEye(double x, double y, double z) -> void {
  Func_SetCameraFocusXYZ({.x = number<float>(x), .y = number<float>(y), .z = number<float>(z)});
}

auto DxScript::SetCameraPosLookAt(double x, double y, double z) -> void {
  if (auto* camera{ports_.services.camera}) camera->look_at = {number<float>(x), number<float>(y), number<float>(z)};
}

auto DxScript::Func_SetCameraRadius(double setting) -> void {
  if (!ports_.services.camera) return;
  float r                         = number<float>(setting);
  ports_.services.camera->radius_ = r;
}

auto DxScript::Func_SetCameraAzimuthAngle(double setting) -> void {
  if (!ports_.services.camera) return;
  float angle                            = number<float>(setting);
  ports_.services.camera->angle_azimuth_ = angle;
}

auto DxScript::Func_SetCameraElevationAngle(double setting) -> void {
  if (!ports_.services.camera) return;
  float angle                              = number<float>(setting);
  ports_.services.camera->angle_elevation_ = angle;
}

auto DxScript::Func_SetCameraYaw(double setting) -> void {
  if (!ports_.services.camera) return;
  float angle                  = number<float>(setting);
  ports_.services.camera->yaw_ = angle;
}

auto DxScript::Func_SetCameraPitch(double setting) -> void {
  if (!ports_.services.camera) return;
  float angle                    = number<float>(setting);
  ports_.services.camera->pitch_ = angle;
}

auto DxScript::Func_SetCameraRoll(double setting) -> void {
  if (!ports_.services.camera) return;
  float angle                   = number<float>(setting);
  ports_.services.camera->roll_ = angle;
}

auto DxScript::Func_GetCameraX() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->position().x;
  return res;
}

auto DxScript::Func_GetCameraY() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->position().y;
  return res;
}

auto DxScript::Func_GetCameraZ() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->position().z;
  return res;
}

auto DxScript::Func_GetCameraFocusX() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->pos_.x;
  return res;
}

auto DxScript::Func_GetCameraFocusY() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->pos_.y;
  return res;
}

auto DxScript::Func_GetCameraFocusZ() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->pos_.z;
  return res;
}

auto DxScript::Func_GetCameraRadius() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->radius_;
  return res;
}

auto DxScript::Func_GetCameraAzimuthAngle() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->angle_azimuth_;
  return res;
}

auto DxScript::Func_GetCameraElevationAngle() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->angle_elevation_;
  return res;
}

auto DxScript::Func_GetCameraYaw() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->yaw_;
  return res;
}

auto DxScript::Func_GetCameraPitch() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->pitch_;
  return res;
}

auto DxScript::Func_GetCameraRoll() -> double {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->roll_;
  return res;
}

auto DxScript::Func_SetCameraPerspectiveClip(double clip_near, double clip_far) -> void {
  if (!ports_.services.camera || !ports_.services.graphics) return;
  auto& camera{*ports_.services.camera};
  auto& graphics{*ports_.services.graphics};
  if (clip_near == clip_far || !std::isfinite(clip_near) || !std::isfinite(clip_far)) return;
  auto size{camera.screen};
  if (size.width <= 0 || size.height <= 0) size = {graphics.viewport.width, graphics.viewport.height};
  if (size.width <= 0 || size.height <= 0) size = {graphics.width, graphics.height};
  if (size.width <= 0 || size.height <= 0) return;
  camera.set_projection(
    number<float>(size.width), number<float>(size.height), number<float>(clip_near), number<float>(clip_far)
  );
  graphics.projection = camera.mat_projection_;
}

auto DxScript::Func_Set2DCameraFocusX(double setting) -> void {
  if (!ports_.services.camera2d) return;
  float x                          = number<float>(setting);
  ports_.services.camera2d->pos_.x = x;
}

auto DxScript::Func_Set2DCameraFocusY(double setting) -> void {
  if (!ports_.services.camera2d) return;
  float y                          = number<float>(setting);
  ports_.services.camera2d->pos_.y = y;
}

auto DxScript::Func_Set2DCameraAngleZ(double setting) -> void {
  if (!ports_.services.camera2d) return;
  float angle                        = number<float>(setting);
  ports_.services.camera2d->angle_z_ = angle;
}

auto DxScript::Func_Set2DCameraRatio(double setting) -> void {
  if (!ports_.services.camera2d) return;
  float ratio                        = number<float>(setting);
  ports_.services.camera2d->ratio_x_ = ports_.services.camera2d->ratio_y_ = ratio;
}

auto DxScript::Func_Set2DCameraRatioX(double setting) -> void {
  if (!ports_.services.camera2d) return;
  float ratio                        = number<float>(setting);
  ports_.services.camera2d->ratio_x_ = ratio;
}

auto DxScript::Func_Set2DCameraRatioY(double setting) -> void {
  if (!ports_.services.camera2d) return;
  float ratio                        = number<float>(setting);
  ports_.services.camera2d->ratio_y_ = ratio;
}

auto DxScript::Func_Reset2DCamera() -> void {
  if (ports_.graphics) ports_.graphics->get_camera_2d()->reset();
}

auto DxScript::Func_Get2DCameraX() -> double {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->pos_.x;
  return res;
}

auto DxScript::Func_Get2DCameraY() -> double {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->pos_.y;
  return res;
}

auto DxScript::Func_Get2DCameraAngleZ() -> double {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->angle_z_;
  return res;
}

auto DxScript::Func_Get2DCameraRatio() -> double {
  if (!ports_.services.camera2d) return 0;
  double res = ranges::max(ports_.services.camera2d->ratio_x_, ports_.services.camera2d->ratio_y_);
  return res;
}

auto DxScript::Func_Get2DCameraRatioX() -> double {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->ratio_x_;
  return res;
}

auto DxScript::Func_Get2DCameraRatioY() -> double {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->ratio_y_;
  return res;
}

namespace {
[[nodiscard]] auto spatial(Object const* obj) noexcept -> bool {
  return obj
      && (obj->kind == Class::space
          || obj->kind == Class::billboard
          || obj->kind == Class::trail
          || obj->kind == Class::mesh);
}
}  // namespace

auto DxScript::GetObjectDistanceSq(int first, int second) -> double {
  math::Vec3 a{}, b{};
  if (!object_table().object_position(first, a) || !object_table().object_position(second, b)) return -1.;
  auto const dx = a.x - b.x;
  auto const dy = a.y - b.y;
  auto const dz = spatial(get_object_pointer(first)) || spatial(get_object_pointer(second)) ? a.z - b.z : 0.f;
  return dx * dx + dy * dy + dz * dz;
}

auto DxScript::Func_GetObjectDistance(int id1, int id2) -> double {
  if (typed_script()) {
    auto const distance{GetObjectDistanceSq(id1, id2)};
    return distance < 0 ? -1. : std::sqrt(static_cast<float>(distance));
  }
  math::Vec3 p1{};
  if (!object_table().object_position(id1, p1)) return -1.0;

  math::Vec3 p2{};
  if (!object_table().object_position(id2, p2)) return -1.0;

  int tx = number<int>(p1.x - p2.x);
  int ty = number<int>(p1.y - p2.y);
  int tz = number<int>(p1.z - p2.z);

  double res = std::sqrt(square(tx) + square(ty) + square(tz));
  return res;
}

auto DxScript::Func_GetObject2dPosition(int id) -> std::vector<double> {
  math::Vec3 pos{};
  if (!object_table().object_position(id, pos)) {
    if (typed_script()) {
      auto const xy{ports_.graphics ? ports_.graphics->invalid_position : std::array<double, 2>{}};
      return {xy[0], xy[1]};
    }
    report_script_error(L"error invalid object");
    return {};
  }

  auto* graphics = ports_.graphics;
  if (!graphics) return {};
  auto camera = graphics->get_camera();
  if (camera == nullptr) return {};

  math::Vec2          point = camera->transform_coordinate_to_2d(pos);
  std::vector<double> list_res;
  list_res.push_back(point.x);
  list_res.push_back(point.y);

  return list_res;
}

auto DxScript::Func_Get2dPosition(double px, double py, double pz) -> std::vector<double> {
  math::Vec3 pos{number<float>(px), number<float>(py), number<float>(pz)};

  auto* graphics = ports_.graphics;
  if (!graphics) return {};
  auto camera = graphics->get_camera();
  if (camera == nullptr) return {};
  math::Vec2          point = camera->transform_coordinate_to_2d(pos);
  std::vector<double> list_res;
  list_res.push_back(point.x);
  list_res.push_back(point.y);

  return list_res;
}

auto DxScript::Func_Obj_Delete(int id) -> void {
  if (!check_run_in_main_thread()) return;
  delete_object(id);
}

auto DxScript::Func_Obj_IsDeleted(int id) -> bool {
  auto& manager = object_table();
  return static_cast<bool>(!manager.is_existing_object(static_cast<unsigned>(id)));
}

auto DxScript::Func_Obj_SetVisible(int id, bool visible) -> void {
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.visible[manager.row_index(static_cast<unsigned>(id))] = visible;
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).flags[manager.row_index(static_cast<unsigned>(id))].visible =
      visible;
  else if (auto* obj = manager.get_object_pointer(static_cast<unsigned>(id))) obj->b_visible_ = visible;
}

auto DxScript::Func_Obj_IsVisible(int id) -> bool {
  auto& manager = object_table();
  return static_cast<bool>(
    manager.is_sprite_slot(static_cast<unsigned>(id))
      ? manager.sprites_.visible[manager.row_index(static_cast<unsigned>(id))]
    : manager.is_body_slot(static_cast<unsigned>(id))
      ? manager.body_columns(static_cast<unsigned>(id)).flags[manager.row_index(static_cast<unsigned>(id))].visible
      : manager.is_existing_object(static_cast<unsigned>(id))
          && manager.get_object_pointer(static_cast<unsigned>(id))->is_visible()
  );
}

auto DxScript::Func_Obj_SetRenderPriority(Obj_SetRenderPriorityArgs params) -> void {
  auto& [id, priority] = params;
  auto& manager        = object_table();
  auto  pri{std::isnan(priority) ? 0. : ranges::clamp(priority, 0., 1.)};
  if (typed_script()) {
    auto const last{ranges::max(1, manager.get_render_bucket_capacity() - 1)};
    pri = std::trunc(pri * last) / last;
  }
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.priority[manager.row_index(static_cast<unsigned>(id))] = pri;
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).priority[manager.row_index(static_cast<unsigned>(id))] = pri;
  else if (auto* obj = manager.get_object_pointer(static_cast<unsigned>(id))) obj->set_render_priority(pri);
}

auto DxScript::Func_Obj_SetRenderPriorityI(Obj_SetRenderPriorityIArgs params) -> void {
  auto& [id, priority] = params;
  auto&      manager   = object_table();
  auto const last{ranges::max(1, manager.get_render_bucket_capacity() - 1)};
  auto const value{std::isnan(priority) ? 0. : ranges::clamp(priority, 0., static_cast<double>(last))};
  auto const pri{std::trunc(value + (typed_script() ? 0. : .5)) / last};
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.priority[manager.row_index(static_cast<unsigned>(id))] = pri;
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).priority[manager.row_index(static_cast<unsigned>(id))] = pri;
  else if (auto* obj = manager.get_object_pointer(static_cast<unsigned>(id))) obj->set_render_priority(pri);
}

auto DxScript::Func_Obj_GetRenderPriority(int id) -> double {
  auto& manager = object_table();
  auto  pri     = manager.is_sprite_slot(static_cast<unsigned>(id))
                  ? manager.sprites_.priority[manager.row_index(static_cast<unsigned>(id))]
                : manager.is_body_slot(static_cast<unsigned>(id))
                  ? manager.body_columns(static_cast<unsigned>(id)).priority[manager.row_index(static_cast<unsigned>(id))]
                : manager.is_existing_object(static_cast<unsigned>(id))
                  ? manager.get_object_pointer(static_cast<unsigned>(id))->get_render_priority()
                  : 0.;
  return static_cast<double>(pri);
}

auto DxScript::Func_Obj_GetRenderPriorityI(int id) -> double {
  auto& manager = object_table();
  auto  pri     = manager.is_sprite_slot(static_cast<unsigned>(id))
                  ? manager.sprites_.priority[manager.row_index(static_cast<unsigned>(id))]
                : manager.is_body_slot(static_cast<unsigned>(id))
                  ? manager.body_columns(static_cast<unsigned>(id)).priority[manager.row_index(static_cast<unsigned>(id))]
                : manager.is_existing_object(static_cast<unsigned>(id))
                  ? manager.get_object_pointer(static_cast<unsigned>(id))->get_render_priority()
                  : 0.;
  return static_cast<double>(number<int>(pri * (manager.get_render_bucket_capacity() - 1) + .5));
}

auto DxScript::Func_Obj_GetValue(VirtualMachine& vm, int id, ScriptValue const& key) -> ScriptValue {
  return property(vm, object_table(), id, key, PropertyOp::read);
}

auto DxScript::Func_Obj_GetValueD(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data)
  -> ScriptValue {
  return property(vm, object_table(), id, key, PropertyOp::fallback, &data);
}

auto DxScript::Func_Obj_SetValue(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data) -> void {
  property(vm, object_table(), id, key, PropertyOp::write, &data);
}

auto DxScript::Func_Obj_DeleteValue(VirtualMachine& vm, int id, ScriptValue const& key) -> void {
  property(vm, object_table(), id, key, PropertyOp::erase);
}

auto DxScript::Func_Obj_IsValueExists(VirtualMachine& vm, int id, ScriptValue const& key) -> ScriptValue {
  return property(vm, object_table(), id, key, PropertyOp::exists);
}

auto DxScript::Func_Obj_GetType(int id) -> int {
  auto&      manager{object_table()};
  bool const zlabel{script::matches(profile_.enabled, script::Dialect::zlabel)};
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    return static_cast<int>(zlabel ? ZL_OBJ_SPRITE_2D : OBJ_SPRITE_2D);
  auto const script_type = [&](int code) { return typed_script() ? extended_stage_type(code) : code; };
  if (manager.is_shot_slot(static_cast<unsigned>(id))) return script_type(manager.shot_type(id));
  if (manager.is_body_slot(static_cast<unsigned>(id))) return script_type(manager.item_code);
  auto* obj{get_object_pointer(id)};
  if (!obj) return typed_script() ? 0xff : OBJ_INVALID;
  int const raw{script_type(obj->get_object_type())};
  // A live object without a specialized tag inherits TypeObject::Base.
  if (typed_script() && raw == OBJ_INVALID) return 0;
  if (obj->kind == Class::spline || obj->kind == Class::spring_mass_system) return raw;
  if (zlabel) {
    if (obj->prim_part() && obj->prim_part()->particles) return raw;
    if (obj->kind >= Class::plane && obj->kind <= Class::trail && raw >= OBJ_PRIMITIVE_2D && raw <= OBJ_TRAJECTORY_3D)
      return raw + 2;
    if (obj->kind >= Class::effect && obj->kind <= Class::binary && raw >= OBJ_SHADER && raw <= OBJ_FILE_BINARY)
      return raw + 4;
    return raw;
  }
  if (
    typed_script()
    && obj->kind >= Class::effect
    && obj->kind <= Class::binary
    && raw >= OBJ_SHADER
    && raw <= OBJ_FILE_BINARY
  )
    return raw + 2;
  return raw;
}

auto DxScript::Func_ObjRender_SetX(int id, double setting) -> void {
  object_table().mark_written(id);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.position[manager.row_index(static_cast<unsigned>(id))].x = number<float>(setting);
  else if (manager.is_body_slot(static_cast<unsigned>(id))) manager.body_axis_ref(id, false, setting);
  else if (auto* obj = manager.render_at(id)) { obj->set_x_value(setting); }
}

auto DxScript::Func_ObjRender_SetY(int id, double setting) -> void {
  object_table().mark_written(id);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.position[manager.row_index(static_cast<unsigned>(id))].y = number<float>(setting);
  else if (manager.is_body_slot(static_cast<unsigned>(id))) manager.body_axis_ref(id, true, setting);
  else if (auto* obj = manager.render_at(id)) { obj->set_y_value(setting); }
}

auto DxScript::Func_ObjRender_SetZ(int id, double setting) -> void {
  object_table().mark_written(id, false);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.position[manager.row_index(static_cast<unsigned>(id))].z = number<float>(setting);
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).z[manager.row_index(static_cast<unsigned>(id))] =
      number<float>(setting);
  else if (auto* obj = manager.render_at(id)) { obj->set_z(setting); }
}

auto DxScript::Func_ObjRender_SetPosition(int id, double x, double y, double z) -> void {
  object_table().mark_written(id);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.position[manager.row_index(static_cast<unsigned>(id))] =
      math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (manager.is_body_slot(static_cast<unsigned>(id))) {
    auto i = manager.row_index(static_cast<unsigned>(id));
    manager.body_axis_ref(id, false, x);
    manager.body_axis_ref(id, true, y);
    manager.body_columns(static_cast<unsigned>(id)).z[i] = number<float>(z);
  } else if (auto* obj = manager.render_at(id)) {
    obj->set_x_value(x);
    obj->set_y_value(y);
    obj->set_z(z);
  }
}

auto DxScript::Func_ObjRender_SetAngleX(int id, double setting) -> void {
  object_table().mark_written(id, false);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.angle[manager.row_index(static_cast<unsigned>(id))].x = number<float>(setting);
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).angle[manager.row_index(static_cast<unsigned>(id))].x =
      number<float>(setting);
  else if (auto* obj = manager.render_at(id)) { obj->set_angle_x(setting); }
}

auto DxScript::Func_ObjRender_SetAngleY(int id, double setting) -> void {
  object_table().mark_written(id, false);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.angle[manager.row_index(static_cast<unsigned>(id))].y = number<float>(setting);
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).angle[manager.row_index(static_cast<unsigned>(id))].y =
      number<float>(setting);
  else if (auto* obj = manager.render_at(id)) { obj->set_angle_y(setting); }
}

auto DxScript::Func_ObjRender_SetAngleZ(int id, double setting) -> void {
  object_table().mark_written(id, false);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.angle[manager.row_index(static_cast<unsigned>(id))].z = number<float>(setting);
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).angle[manager.row_index(static_cast<unsigned>(id))].z =
      number<float>(setting);
  else if (auto* obj = manager.render_at(id)) { obj->set_angle_z(setting); }
}

auto DxScript::Func_ObjRender_SetAngleXYZ(int id, double x, double y, double z) -> void {
  object_table().mark_written(id, false);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.angle[manager.row_index(static_cast<unsigned>(id))] =
      math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).angle[manager.row_index(static_cast<unsigned>(id))] =
      math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (auto* obj = manager.render_at(id)) {
    obj->set_angle_x(x);
    obj->set_angle_y(y);
    obj->set_angle_z(z);
  }
}

auto DxScript::Func_ObjRender_SetScaleX(int id, double setting) -> void {
  object_table().mark_written(id, false);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.scale[manager.row_index(static_cast<unsigned>(id))].x = number<float>(setting);
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).scale[manager.row_index(static_cast<unsigned>(id))].x =
      number<float>(setting);
  else if (auto* obj = manager.render_at(id)) { obj->set_scale_x(setting); }
}

auto DxScript::Func_ObjRender_SetScaleY(int id, double setting) -> void {
  object_table().mark_written(id, false);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.scale[manager.row_index(static_cast<unsigned>(id))].y = number<float>(setting);
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).scale[manager.row_index(static_cast<unsigned>(id))].y =
      number<float>(setting);
  else if (auto* obj = manager.render_at(id)) { obj->set_scale_y(setting); }
}

auto DxScript::Func_ObjRender_SetScaleZ(int id, double setting) -> void {
  object_table().mark_written(id, false);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.scale[manager.row_index(static_cast<unsigned>(id))].z = number<float>(setting);
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).scale[manager.row_index(static_cast<unsigned>(id))].z =
      number<float>(setting);
  else if (auto* obj = manager.render_at(id)) { obj->set_scale_z(setting); }
}

auto DxScript::Func_ObjRender_SetScaleXYZ(int id, double x, double y, double z) -> void {
  object_table().mark_written(id, false);
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.scale[manager.row_index(static_cast<unsigned>(id))] =
      math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).scale[manager.row_index(static_cast<unsigned>(id))] =
      math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (auto* obj = manager.render_at(id)) {
    obj->set_scale_x(x);
    obj->set_scale_y(y);
    obj->set_scale_z(z);
  }
}

auto DxScript::Func_ObjRender_SetColor(ObjRender_SetColorArgs params) -> void {
  auto& [id, red, green, blue] = params;
  auto&      manager           = object_table();
  auto const slot              = manager.resolve_slot(static_cast<unsigned>(id));
  if (slot.kind() == engine::world::Kind::sprite) manager.sprite_row(slot).set_rgb_components(red, green, blue);
  else if (slot.body()) {
    std::uint32_t v          = manager.body_color(slot);
    manager.body_color(slot) = session::set_color_b(session::set_color_g(session::set_color_r(v, red), green), blue);
  } else if (auto* render = manager.render_at(id)) render->set_rgb_components(red, green, blue);
}

auto DxScript::Func_ObjRender_SetColorHSV(ObjRender_SetColorHSVArgs params) -> void {
  auto& [id, hue, saturation, brightness] = params;
  std::uint32_t color                     = 0xffffffffu;
  if (typed_script()) hue = (hue % 360 + 360) % 360;
  color = session::hsv(color, {hue, saturation, brightness});
  Func_ObjRender_SetColor({id, session::get_color_r(color), session::get_color_g(color), session::get_color_b(color)});
}

auto DxScript::Func_ObjRender_SetAlpha(ObjRender_SetAlphaArgs params) -> void {
  auto& [id, alpha]  = params;
  auto&      manager = object_table();
  auto const slot    = manager.resolve_slot(static_cast<unsigned>(id));
  if (slot.kind() == engine::world::Kind::sprite) manager.sprite_row(slot).set_opacity(alpha);
  else if (slot.body()) manager.body_alpha(slot, alpha);
  else if (auto* render = manager.render_at(id)) render->set_opacity(alpha);
}

auto DxScript::Func_ObjRender_SetBlendType(ObjRender_SetBlendTypeArgs params) -> void {
  auto& [id, blend]  = params;
  auto&      manager = object_table();
  auto const slot    = manager.resolve_slot(static_cast<unsigned>(id));
  if (slot.kind() == engine::world::Kind::sprite) manager.sprites_.blend[slot.row] = blend;
  else if (slot.body()) manager.body_columns(slot).blend[slot.row] = blend;
  else if (auto* render = manager.render_at(id)) render->type_blend_ = blend;
}

auto DxScript::Func_ObjRender_SetZWrite(int id, bool setting) -> void {
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.flags[manager.row_index(static_cast<unsigned>(id))].z_write = setting;
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).flags[manager.row_index(static_cast<unsigned>(id))].z_write =
      setting;
  else if (auto* render = manager.render_at(id)) render->b_z_write_ = setting;
}

auto DxScript::Func_ObjRender_SetZTest(int id, bool setting) -> void {
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.flags[manager.row_index(static_cast<unsigned>(id))].z_test = setting;
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).flags[manager.row_index(static_cast<unsigned>(id))].z_test =
      setting;
  else if (auto* render = manager.render_at(id)) render->b_z_test_ = setting;
}

auto DxScript::Func_ObjRender_SetFogEnable(int id, bool setting) -> void {
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.flags[manager.row_index(static_cast<unsigned>(id))].fog = setting;
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).flags[manager.row_index(static_cast<unsigned>(id))].fog = setting;
  else if (auto* render = manager.render_at(id)) render->b_fog_enable_ = setting;
}

auto DxScript::Func_ObjRender_SetCullingMode(int id, int setting) -> void {
  auto& manager = object_table();
  if (manager.is_sprite_slot(static_cast<unsigned>(id)))
    manager.sprites_.flags[manager.row_index(static_cast<unsigned>(id))].cull = setting;
  else if (manager.is_body_slot(static_cast<unsigned>(id)))
    manager.body_columns(static_cast<unsigned>(id)).flags[manager.row_index(static_cast<unsigned>(id))].cull = setting;
  else if (auto* render = manager.render_at(id)) render->mode_culling_ = setting;
}

auto DxScript::Func_ObjRender_SetRalativeObject(ObjRender_SetRalativeObjectArgs const& params) -> void {
  auto& [id, id_relative, name_bone] = params;
  auto* obj                          = dx_cast<DxScriptRenderObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->set_relative_object(id_relative, name_bone);
}

auto DxScript::Func_ObjRender_SetPermitCamera(int id, bool b_enable) -> void {
  auto* obj_2d   = dx_cast<DxScriptPrimitiveObject2D>(ports_, get_object_pointer(id));
  auto* obj_text = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (object_table().is_sprite_slot(static_cast<unsigned>(id)))
    object_table().sprites_.camera[object_table().sprite_row(static_cast<unsigned>(id)).row] = b_enable;
  else if (obj_2d != nullptr) obj_2d->set_permit_camera(b_enable);
  else if (obj_text != nullptr) obj_text->set_permit_camera(b_enable);
}

auto DxScript::Func_ObjRender_GetBlendType(int id) -> int {
  auto& manager = object_table();
  auto* obj =
    manager.is_sprite_slot(static_cast<unsigned>(id)) ? nullptr : manager.get_object_pointer(static_cast<unsigned>(id));
  return static_cast<int>(
    manager.is_sprite_slot(static_cast<unsigned>(id))
      ? manager.sprites_.blend[manager.row_index(static_cast<unsigned>(id))]
    : manager.is_body_slot(static_cast<unsigned>(id))
      ? manager.body_columns(static_cast<unsigned>(id)).blend[manager.row_index(static_cast<unsigned>(id))]
    : obj && obj->render_part() ? obj->render_part()->get_blend_type()
                                : 0
  );
}

auto DxScript::Func_ObjShader_Create() -> int {
  if (!check_run_in_main_thread()) return ID_INVALID;
  std::shared_ptr<DxScriptShaderObject> obj = dx_create<DxScriptShaderObject>(ports_);

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->requires_tick_ = false;
    obj->initialize_state();
    obj->manager_ = std::addressof(object_table());
    id            = add_object(obj);
  }
  return id;
}

auto DxScript::Func_ObjShader_SetShaderF(int id, std::string path) -> bool {
  if (path.empty()) return false;
  if (!ports_.shaders || !object_table().renderable(id)) return false;

  bool res = false;
  path     = PathProperty::get_unique(path);
  {
    auto      cached = ports_.shaders->shaders.find(path);
    ShaderRef shader = dx_shader(ports_);
    if (shader == nullptr) return false;
    if (cached != ports_.shaders->shaders.end()) {
      if (!cached->second) return false;
      *shader = *cached->second;
      res     = true;
    } else res = shader->create_from_file(path);
    if (res) object_table().set_object_shader(id, shader);

    if (!res) {
      std::string error = ports_.shaders->shader_error();
      {
        report_script_error(script::to_script_text(error));
        return {};
      }
    }
  }
  return res;
}

auto DxScript::Func_ObjShader_SetShaderO(int id1, int id2) -> bool {
  if (!object_table().renderable(id1)) return false;

  ShaderRef shader = object_table().shader_slot_at(id2);
  if (shader == nullptr) return false;
  object_table().set_object_shader(id1, shader);
  return true;
}

auto DxScript::Func_ObjShader_ResetShader(int id) -> void {
  if (!object_table().renderable(id)) return;
  object_table().set_object_shader(id, nullptr);
}

auto DxScript::Func_ObjShader_SetTechnique(int id, std::string const& technique) -> void {
  ShaderRef shader = object_table().shader_slot_at(id);
  if (shader == nullptr) return;

  std::string a_path = technique;
  shader->set_technique(a_path);
}

auto DxScript::Func_ObjShader_SetMatrix(int id, std::string const& parameter, ScriptValue const& matrix_arg) -> void {
  ShaderRef shader = object_table().shader_slot_at(id);
  if (shader == nullptr) return;

  std::string         name     = parameter;
  auto const&         s_matrix = matrix_arg;
  TypeData::type_kind kind     = s_matrix.get_type() ? s_matrix.get_type()->get_kind() : TypeData::tk_real;
  if (kind != TypeData::tk_array) return;
  auto array_length = s_matrix.length_as_array();
  if (array_length != 16) return;

  math::Mat4 matrix{};
  for (int i_row = 0; i_row < 4; i_row++) {
    for (int i_col = 0; i_col < 4; i_col++) {
      int         index       = i_row * 4 + i_col;
      ScriptValue array_value = s_matrix.index_as_array(static_cast<unsigned>(index));
      float       f_value     = number<float>(array_value.as_real());
      matrix.m[static_cast<std::size_t>(i_row)][static_cast<std::size_t>(i_col)] = f_value;
    }
  }
  shader->set_matrix(name, matrix);
}

auto DxScript::Func_ObjShader_SetMatrixArray(int id, std::string const& parameter, ScriptValue const& matrices)
  -> void {
  ShaderRef shader = object_table().shader_slot_at(id);
  if (shader == nullptr) return;

  std::string         name  = parameter;
  auto const&         array = matrices;
  TypeData::type_kind kind  = array.get_type() ? array.get_type()->get_kind() : TypeData::tk_real;
  if (kind != TypeData::tk_array) return;

  auto                    data_length = array.length_as_array();
  std::vector<math::Mat4> list_matrix;
  list_matrix.reserve(data_length);
  for (unsigned i_array = 0; i_array < data_length; i_array++) {
    ScriptValue s_matrix = array.index_as_array(i_array);
    if (!s_matrix.get_type() || s_matrix.get_type()->get_kind() != TypeData::tk_array) return;
    auto array_length = s_matrix.length_as_array();
    if (array_length != 16) return;

    math::Mat4 matrix{};
    for (int i_row = 0; i_row < 4; i_row++) {
      for (int i_col = 0; i_col < 4; i_col++) {
        int         index       = i_row * 4 + i_col;
        ScriptValue array_value = s_matrix.index_as_array(static_cast<unsigned>(index));
        float       f_value     = number<float>(array_value.as_real());
        matrix.m[static_cast<std::size_t>(i_row)][static_cast<std::size_t>(i_col)] = f_value;
      }
    }
    list_matrix.push_back(matrix);
  }
  shader->set_matrix_array(std::move(name), std::move(list_matrix));
}

auto DxScript::Func_ObjShader_SetVector(ObjShader_SetVectorArgs const& params) -> void {
  auto& [id, parameter, x, y, z, w] = params;
  ShaderRef shader                  = object_table().shader_slot_at(id);
  if (shader == nullptr) return;

  std::string name = parameter;
  math::Vec4  vect4;
  vect4.x = number<float>(x);
  vect4.y = number<float>(y);
  vect4.z = number<float>(z);
  vect4.w = number<float>(w);
  shader->set_vector(name, vect4);
}

auto DxScript::ObjShader_SetInt(int id, std::string const& parameter, int value) -> void {
  if (auto effect = object_table().shader_slot_at(id)) effect->set(parameter, value);
}

auto DxScript::ObjShader_SetIntArray(int id, std::string const& parameter, ScriptValue const& values) -> void {
  auto effect = object_table().shader_slot_at(id);
  if (!effect || !values.get_type() || values.get_type()->get_kind() != TypeData::tk_array) return;
  std::vector<std::int32_t> integers;
  auto const                count = values.length_as_array();
  integers.reserve(count);
  for (unsigned i{}; i < count; ++i) integers.push_back(static_cast<std::int32_t>(values.index_as_array(i).as_int()));
  effect->set(parameter, std::move(integers));
}

auto DxScript::ObjRender_SetLightingEnable(int id, bool enable, bool specular) -> void {
  if (auto* obj = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id))) {
    obj->lighting.settings.emplace(enable, specular);
  }
}

auto DxScript::ObjRender_SetLightingDirection(int id, double x, double y, double z) -> void {
  if (auto* obj = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id)))
    obj->lighting.direction = math::Vec3{number<float>(x), number<float>(y), number<float>(z)};
}

auto DxScript::ObjRender_SetLightingDiffuseColor(int id, int r, int g, int b) -> void {
  ObjRender_SetLightingDiffuseColor(id, argb(255, r, g, b));
}

auto DxScript::ObjRender_SetLightingDiffuseColor(int id, std::int64_t packed) -> void {
  if (auto* obj = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id))) {
    auto const c          = math::Color::from_argb_u32(static_cast<std::uint32_t>(packed));
    obj->lighting.diffuse = session::ColorValue{c.r, c.g, c.b, 1.f};
  }
}

auto DxScript::ObjRender_SetLightingAmbientColor(int id, int r, int g, int b) -> void {
  ObjRender_SetLightingAmbientColor(id, argb(255, r, g, b));
}

auto DxScript::ObjRender_SetLightingAmbientColor(int id, std::int64_t packed) -> void {
  if (auto* obj = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id))) {
    auto const c          = math::Color::from_argb_u32(static_cast<std::uint32_t>(packed));
    obj->lighting.ambient = session::ColorValue{c.r, c.g, c.b, 1.f};
  }
}

auto DxScript::ObjRender_SetLightingSpecularColor(int id, int r, int g, int b) -> void {
  ObjRender_SetLightingSpecularColor(id, argb(255, r, g, b));
}

auto DxScript::ObjRender_SetLightingSpecularColor(int id, std::int64_t packed) -> void {
  if (auto* obj = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id))) {
    auto const c            = math::Color::from_argb_u32(static_cast<std::uint32_t>(packed));
    obj->lighting.highlight = session::ColorValue{c.r, c.g, c.b, 1.f};
  }
}

auto DxScript::Func_ObjShader_SetFloat(int id, std::string const& parameter, float v_value) -> void {
  ShaderRef shader = object_table().shader_slot_at(id);
  if (shader == nullptr) return;

  std::string name = parameter;
  shader->set_scalar_parameter(name, v_value);
}

auto DxScript::Func_ObjShader_SetFloatArray(int id, std::string const& parameter, ScriptValue const& values) -> void {
  ShaderRef shader = object_table().shader_slot_at(id);
  if (shader == nullptr) return;

  std::string         name  = parameter;
  auto const&         array = values;
  TypeData::type_kind kind  = array.get_type() ? array.get_type()->get_kind() : TypeData::tk_real;
  if (kind != TypeData::tk_array) return;

  auto               data_length = array.length_as_array();
  std::vector<float> list_float;
  list_float.reserve(data_length);
  for (unsigned i_array = 0; i_array < data_length; i_array++) {
    ScriptValue a_value = array.index_as_array(i_array);
    float       f_value = number<float>(a_value.as_real());
    list_float.push_back(f_value);
  }
  shader->set_float_array(std::move(name), std::move(list_float));
}

auto DxScript::Func_ObjShader_SetTexture(ObjShader_SetTextureArgs params) -> void {
  auto& [id, parameter, path] = params;
  ShaderRef shader            = object_table().shader_slot_at(id);
  if (shader == nullptr) return;

  std::string name = parameter;
  if (path.empty()) {
    shader->set_texture(name, {});
    return;
  }
  path = PathProperty::get_unique(path);

  if (auto cached = find_texture(path)) {
    shader->set_texture(name, cached);
  } else {
    Image texture = dx_texture(ports_, {});
    texture->create_from_file(path);
    shader->set_texture(name, texture);
  }
}

auto DxScript::Func_ObjPrimitive_Create(int type) -> int {
  if (!check_run_in_main_thread()) return ID_INVALID;
  if (script::matches(profile_.enabled, script::Dialect::zlabel)) {
    if (type < ZL_OBJ_PRIMITIVE_2D || type > ZL_OBJ_TRAJECTORY_3D) return ID_INVALID;
    type -= 2;
  }
  std::shared_ptr<DxScriptPrimitiveObject> obj;
  if (type == OBJ_PRIMITIVE_2D) {
    obj = dx_create<DxScriptPrimitiveObject2D>(ports_);
  } else if (type == OBJ_SPRITE_2D) {
    if (!profile_.semantics.typed_int64) return object_table().insert_sprite(get_script_id());
    auto sprite          = std::make_unique<Plane>(Plane::Shape::sprite);
    sprite->device       = ports_.graphics;
    sprite->type_object_ = OBJ_SPRITE_2D;
    obj                  = std::move(sprite);
  } else if (type == OBJ_SPRITE_LIST_2D) {
    obj = dx_create<DxScriptSpriteListObject2D>(ports_);
  } else if (type == OBJ_PRIMITIVE_3D) {
    obj = dx_create<DxScriptPrimitiveObject3D>(ports_);
  } else if (type == OBJ_SPRITE_3D) {
    obj = dx_create<DxScriptSpriteObject3D>(ports_);
  } else if (type == OBJ_TRAJECTORY_3D) {
    obj = dx_create<DxScriptTrajectoryObject3D>(ports_);
  }

  int id = ID_INVALID;
  if (obj != nullptr) {
    if (script::matches(profile_.enabled, script::Dialect::zlabel) && (type == OBJ_SPRITE_2D || type == OBJ_SPRITE_3D))
      obj->animation = std::make_unique<SpriteAnimation>();
    obj->requires_tick_ = type == OBJ_TRAJECTORY_3D || obj->animation != nullptr;
    obj->initialize_state();
    obj->manager_ = std::addressof(object_table());
    id            = add_object(obj);
  }
  return id;
}

auto DxScript::Func_ObjPrimitive_SetPrimitiveType(ObjPrimitive_SetPrimitiveTypeArgs params) -> void {
  auto& [id, primitive] = params;
  auto& manager         = object_table();
  manager.apply_primitive(id, [&](auto* obj) { obj->set_primitive_kind(primitive); });
}

auto DxScript::Func_ObjPrimitive_SetVertexCount(ObjPrimitive_SetVertexCountArgs params) -> void {
  auto& [id, count] = params;
  if (count < 0 || count > std::numeric_limits<int>::max() / static_cast<int>(sizeof(session::TransformedVertex)))
    return;
  auto& manager = object_table();
  manager.apply_primitive(id, [&](auto* obj) { obj->resize_vertices(count); });
}

auto DxScript::Func_ObjPrimitive_SetTexture(int id, ScriptValue const& path) -> void {
  auto&      manager = object_table();
  auto const slot    = manager.resolve_slot(static_cast<unsigned>(id));
  if (slot.kind() == world::Kind::vacant || !ports_.services.textures || !ports_.textures) return;
  auto const token  = manager.world_.current(static_cast<unsigned>(id));
  bool const sprite = slot.kind() == engine::world::Kind::sprite;
  auto*      base   = manager.slot_object(static_cast<unsigned>(id), slot);
  auto*      prim   = base ? base->prim_part() : nullptr;
  if (!sprite && !prim) return;
  auto assign = [&](std::shared_ptr<TextureData> data) {
    if (!manager.world_.valid(static_cast<unsigned>(id), token)) return;
    if (sprite) manager.sprite_row(manager.resolve_slot(static_cast<unsigned>(id))).set_texture_data(std::move(data));
    else prim->set_texture(dx_texture(ports_, std::move(data)));
  };
  auto const  text = path.points();
  std::string raw;
  if (text.empty()) {
    raw = io::utf8_path(path.as_string());
    if (raw.empty()) {
      assign(sprite ? ports_.services.textures->missing : std::shared_ptr<TextureData>{});
      return;
    }
  }
  auto&      mgr     = *ports_.textures;
  auto const version = mgr.version();
  auto       cached  = [&](TexturePathEntry const& entry) -> bool {
    if (entry.script_version != map_texture_version_ || entry.manager_version != version) return false;
    auto data = entry.cached.lock();
    if (!data || (data->loaded() && !data->image)) return false;
    assign(std::move(data));
    return true;
  };
  auto*& last = last_texture_path_;
  if (last && (last_texture_key_.shares(path) || last_texture_key_.points() == path.points()) && cached(*last)) return;

  auto& paths = texture_paths_;
  auto  it    = paths.find(text);

  if (text.empty() || it == paths.end()) {
    if (paths.size() >= k_max_texture_path_cache) {
      last = nullptr;
      paths.clear();
    }
    it = paths
           .insert_or_assign(
             std::u32string(text),
             TexturePathEntry{text.empty() ? std::move(raw) : io::utf8_path(path.as_string()), {}, {}, {}, {}}
           )
           .first;
  }
  auto& entry       = it->second;
  last              = text.empty() ? nullptr : &entry;
  last_texture_key_ = last ? path : ScriptValue{};
  if (cached(entry)) return;

  auto texture = find_texture(entry.raw);
  if (!texture) {
    if (entry.canonical.empty()) entry.canonical = PathProperty::get_unique(entry.raw);
    texture = find_texture(entry.canonical);
  }
  auto data            = texture ? texture->shared_data() : mgr.acquire_canonical(entry.canonical);
  entry.cached         = data;
  entry.script_version = map_texture_version_;

  entry.manager_version = version;
  if (sprite && !data) data = ports_.services.textures->missing;
  assign(std::move(data));
}

auto DxScript::Func_ObjPrimitive_GetVertexCount(int id) -> int {
  auto& manager = object_table();
  int   count{};
  manager.apply_primitive(id, [&](auto* obj) { count = obj->get_vertex_count(); });
  return count;
}

auto DxScript::Func_ObjPrimitive_SetVertexPosition(ObjPrimitive_SetVertexPositionArgs params) -> void {
  auto& [id, index, x, y, z] = params;
  object_table().mark_written(id);
  auto& manager = object_table();
  manager.apply_primitive(id, [&](auto* obj) {
    obj->set_vertex_coordinates(index, number<float>(x), number<float>(y), number<float>(z));
  });
}

auto DxScript::Func_ObjPrimitive_SetVertexUV(ObjPrimitive_SetVertexUVArgs params) -> void {
  auto& [id, index, u, v] = params;
  auto& manager           = object_table();
  manager.apply_primitive(id, [&](auto* obj) { obj->set_vertex_texcoord(index, number<float>(u), number<float>(v)); });
}

auto DxScript::Func_ObjPrimitive_SetVertexUVT(ObjPrimitive_SetVertexUVTArgs params) -> void {
  auto& [id, index, u, v] = params;
  auto& manager           = object_table();
  manager.apply_primitive(id, [&](auto* obj) {
    auto t = obj->get_texture();
    if (t != nullptr && t->get_width() > 0 && t->get_height() > 0)
      obj->set_vertex_texcoord(index, number<float>(u / t->get_width()), number<float>(v / t->get_height()));
  });
}

auto DxScript::Func_ObjPrimitive_SetVertexColor(ObjPrimitive_SetVertexColorArgs params) -> void {
  auto& [id, index, red, green, blue] = params;
  auto& manager                       = object_table();
  manager.apply_primitive(id, [&](auto* obj) { obj->set_vertex_tint(index, red, green, blue); });
}

auto DxScript::Func_ObjPrimitive_SetVertexAlpha(ObjPrimitive_SetVertexAlphaArgs params) -> void {
  auto& [id, index, alpha] = params;
  auto& manager            = object_table();
  manager.apply_primitive(id, [&](auto* obj) { obj->set_vertex_opacity(index, alpha); });
}

auto DxScript::Func_ObjPrimitive_GetVertexPosition(ObjPrimitive_GetVertexPositionArgs params) -> std::vector<double> {
  auto& [id, index]  = params;
  auto&      manager = object_table();
  math::Vec3 pos{0, 0, 0};
  manager.apply_primitive(id, [&](auto* obj) { pos = obj->get_vertex_position(index); });
  std::vector<double> result{pos.x, pos.y, pos.z};
  return result;
}

auto DxScript::Func_ObjSprite2D_SetSourceRect(ObjSprite2D_SetSourceRectArgs params) -> void {
  auto& [id, left, top, right, bottom] = params;
  edit_sprite(ports_, object_table(), id, [&](auto& sprite) {
    RECT_D rect{left, top, right, bottom};
    sprite.set_source_rectangle(rect);
  });
}

auto DxScript::Func_ObjSprite2D_SetDestRect(ObjSprite2D_SetDestRectArgs params) -> void {
  auto& [id, left, top, right, bottom] = params;
  edit_sprite(ports_, object_table(), id, [&](auto& sprite) {
    RECT_D rect{left, top, right, bottom};
    sprite.set_destination_rect(rect);
  });
}

auto DxScript::Func_ObjSprite2D_SetDestCenter(int id) -> void {
  auto* host = ports_.graphics ? ports_.graphics->services.graphics : nullptr;
  edit_sprite(ports_, object_table(), id, [host](auto& sprite) {
    sprite.set_destination_center(host ? &host->pivot_source : nullptr);
  });
}

auto DxScript::Func_ObjSpriteList2D_SetSourceRect(ObjSpriteList2D_SetSourceRectArgs params) -> void {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteListObject2D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  RECT_D rc_dest = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->get_sprite_pointer()->set_source_rectangle(rc_dest);
}

auto DxScript::Func_ObjSpriteList2D_SetDestRect(ObjSpriteList2D_SetDestRectArgs params) -> void {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteListObject2D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  RECT_D rc_dest = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->get_sprite_pointer()->set_destination_rect(rc_dest);
}

auto DxScript::Func_ObjSpriteList2D_SetDestCenter(int id) -> void {
  auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  auto* host = ports_.graphics ? ports_.graphics->services.graphics : nullptr;
  obj->get_sprite_pointer()->set_destination_center(host ? &host->pivot_source : nullptr);
}

auto DxScript::Func_ObjSpriteList2D_AddVertex(int id) -> void {
  auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->append_vertex();
}

auto DxScript::Func_ObjSpriteList2D_CloseVertex(int id) -> void {
  auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->freeze_vertices();
}

auto DxScript::Func_ObjSpriteList2D_ClearVertexCount(int id) -> void {
  auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->get_sprite_pointer()->reset_vertex_count();
}

auto DxScript::Func_ObjSprite3D_SetSourceRect(ObjSprite3D_SetSourceRectArgs params) -> void {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteObject3D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  RECT_D rc_src = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->get_sprite_pointer()->set_source_rectangle(rc_src);
}

auto DxScript::Func_ObjSprite3D_SetDestRect(ObjSprite3D_SetDestRectArgs params) -> void {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteObject3D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  RECT_D rc_dest = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->get_sprite_pointer()->set_destination_rect(rc_dest);
}

auto DxScript::Func_ObjSprite3D_SetSourceDestRect(ObjSprite3D_SetSourceDestRectArgs params) -> void {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteObject3D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  RECT_D rc_src = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->get_sprite_pointer()->set_source_dest_rect(rc_src, profile_.semantics.typed_int64);
}

auto DxScript::Func_ObjSprite3D_SetBillboard(int id, bool b_enable) -> void {
  auto* obj = dx_cast<DxScriptSpriteObject3D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->get_sprite_pointer()->set_billboard_enable(b_enable);
}

auto DxScript::Func_ObjTrajectory3D_SetInitialPoint(ObjTrajectory3D_SetInitialPointArgs params) -> void {
  auto& [id, x1, y1, z1, x2, y2, z2] = params;
  auto* obj                          = dx_cast<DxScriptTrajectoryObject3D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  math::Vec3 pos1{number<float>(x1), number<float>(y1), number<float>(z1)};
  math::Vec3 pos2{number<float>(x2), number<float>(y2), number<float>(z2)};
  obj->get_object_pointer()->set_first_line(pos1, pos2);
}

auto DxScript::Func_ObjTrajectory3D_SetAlphaVariation(ObjTrajectory3D_SetAlphaVariationArgs params) -> void {
  auto& [id, variation] = params;
  auto* obj             = dx_cast<DxScriptTrajectoryObject3D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->get_object_pointer()->set_alpha_variation(number<int>(variation));
}

auto DxScript::Func_ObjTrajectory3D_SetComplementCount(ObjTrajectory3D_SetComplementCountArgs params) -> void {
  auto& [id, count] = params;
  auto* obj         = dx_cast<DxScriptTrajectoryObject3D>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->get_object_pointer()->set_complement_count(number<int>(count));
}

auto DxScript::Func_ObjMesh_Create() -> int {
  std::shared_ptr<DxScriptMeshObject> obj = dx_create<DxScriptMeshObject>(ports_);
  int                                 id  = ID_INVALID;
  if (obj != nullptr) {
    obj->requires_tick_ = false;
    id                  = add_object(obj);
  }
  return id;
}

auto DxScript::Func_ObjMesh_Load(VirtualMachine& vm, int id, std::string path) -> ScriptValue {
  if (path.empty()) return ScriptValue(vm.get_engine()->get_boolean_type(), false);
  auto* obj = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id));
  if (!obj) return typed_script() ? create_boolean_value(false) : ScriptValue{};

  std::shared_ptr<Mesh> mesh;
  path = PathProperty::get_unique(path);
  auto const ext{utility::ascii_case(PathProperty::get_file_extension(path), false)};

  bool res = false;
  if (auto found{map_mesh_.find(path)}; found != map_mesh_.end()) {
    mesh = std::make_unique<Mesh>(*found->second);
    res  = true;
  } else if (ext == ".mqo") {
    mesh = dx_mesh(ports_, false);
    res  = mesh->create_from_file(path);
  } else if (ext == ".elem" || ext == ".glb" || ext == ".gltf") {
    mesh = dx_mesh(ports_, true);
    res  = mesh->create_from_file(path);
  }
  if (res) {
    mesh->shader_ = obj->get_shader();
    obj->mesh_    = std::move(mesh);
  }
  return ScriptValue(vm.get_engine()->get_boolean_type(), res);
}

auto DxScript::Func_ObjMesh_SetColor(ObjMesh_SetColorArgs params) -> void {
  auto& [id, red, green, blue] = params;
  auto* obj                    = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_rgb_components(number<int>(red), number<int>(green), number<int>(blue));
}

auto DxScript::Func_ObjMesh_SetAlpha(ObjMesh_SetAlphaArgs params) -> void {
  auto& [id, alpha] = params;
  auto* obj         = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_opacity(number<int>(alpha));
}

auto DxScript::Func_ObjMesh_SetAnimation(int id, std::string anime, double frame) -> void {
  auto* obj = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->anime_ = std::move(anime);
  obj->time_  = number<int>(frame);
}

auto DxScript::Func_ObjMesh_SetCoordinate2D(int id, bool b_enable) -> void {
  auto* obj = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->b_coordinate_2d_ = b_enable;
}

auto DxScript::Func_ObjMesh_GetPath(int id) -> std::string {
  std::string res;

  auto* obj = dx_cast<DxScriptMeshObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return res;
  DxMesh* mesh = dx_pointer(ports_, obj->mesh_);
  if (mesh == nullptr) return res;
  if (mesh->asset) res = mesh->path_;
  return res;
}

auto DxScript::Func_ObjText_Create() -> int {
  std::shared_ptr<DxScriptTextObject> obj = dx_create<DxScriptTextObject>(ports_);
  int                                 id  = ID_INVALID;
  if (obj != nullptr) {
    obj->requires_tick_ = false;
    id                  = add_object(obj);
  }
  return id;
}

auto DxScript::Func_ObjText_SetText(int id, std::string wstr) -> void {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_text(std::move(wstr));
}

auto DxScript::Func_ObjText_SetFontType(int id, std::string const& wstr) -> void {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_font_type(wstr);
}

auto DxScript::Func_ObjText_SetFontSize(ObjText_SetFontSizeArgs params) -> void {
  auto& [id, size] = params;
  auto* obj        = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_font_size(size);
}

auto DxScript::Func_ObjText_SetFontBold(int id, bool b_bold) -> void {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_font_bold(b_bold);
}

auto DxScript::Func_ObjText_SetFontColorTop(ObjText_SetFontColorTopArgs params) -> void {
  auto& [id, r, g, b] = params;
  auto* obj           = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_font_color_top(r, g, b);
}

auto DxScript::Func_ObjText_SetFontColorBottom(ObjText_SetFontColorBottomArgs params) -> void {
  auto& [id, r, g, b] = params;
  auto* obj           = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_font_color_bottom(r, g, b);
}

auto DxScript::Func_ObjText_SetFontBorderWidth(ObjText_SetFontBorderWidthArgs params) -> void {
  auto& [id, width] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_font_border_width(width);
}

auto DxScript::Func_ObjText_SetFontBorderType(ObjText_SetFontBorderTypeArgs params) -> void {
  auto& [id, type] = params;
  auto* obj        = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_font_border_type(type);
}

auto DxScript::Func_ObjText_SetFontBorderColor(ObjText_SetFontBorderColorArgs params) -> void {
  auto& [id, r, g, b] = params;
  auto* obj           = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_font_border_color(r, g, b);
}

auto DxScript::Func_ObjText_SetMaxWidth(ObjText_SetMaxWidthArgs params) -> void {
  auto& [id, width] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_max_width(width);
}

auto DxScript::Func_ObjText_SetMaxHeight(ObjText_SetMaxHeightArgs params) -> void {
  auto& [id, height] = params;
  auto* obj          = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_max_height(height);
}

auto DxScript::Func_ObjText_SetLinePitch(ObjText_SetLinePitchArgs params) -> void {
  auto& [id, pitch] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_line_pitch(pitch);
}

auto DxScript::Func_ObjText_SetSidePitch(ObjText_SetSidePitchArgs params) -> void {
  auto& [id, pitch] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_side_pitch(pitch);
}

auto DxScript::Func_ObjText_SetVertexColor(ObjText_SetVertexColorArgs params) -> void {
  auto& [id, a, r, g, b] = params;
  auto* obj              = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  obj->set_vertex_tint(argb(a, r, g, b));
}

auto DxScript::Func_ObjText_SetTransCenter(ObjText_SetTransCenterArgs params) -> void {
  auto& [id, center_x, center_y] = params;
  auto* obj                      = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->center_ = math::Vec2(number<float>(center_x), number<float>(center_y));
}

auto DxScript::Func_ObjText_SetAutoTransCenter(int id, bool b_auto_center) -> void {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->b_auto_center_ = b_auto_center;
}

auto DxScript::Func_ObjText_SetHorizontalAlignment(ObjText_SetHorizontalAlignmentArgs params) -> void {
  auto& [id, align] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->set_horizontal_alignment(typed_script() && align == SX_ALIGNMENT_CENTER ? ALIGNMENT_CENTER : align);
}

auto DxScript::Func_ObjText_SetSyntacticAnalysis(int id, bool b_enable) -> void {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->set_syntactic_analysis(b_enable);
}

auto DxScript::Func_ObjText_GetTextLength(VirtualMachine& vm, int id) -> ScriptValue {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (!obj && !typed_script()) return {};
  auto const count = obj ? dx_text_width(ports_, obj->text_.get_text()) : 0;
  return typed_script() ? ScriptValue::integer(count)
                        : ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(count));
}

auto DxScript::Func_ObjText_GetTextLengthCU(VirtualMachine& vm, int id) -> ScriptValue {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (!obj && !typed_script()) return {};
  std::int64_t count{};
  if (obj)
    for (auto size: obj->get_text_count_cu()) count += size;
  return typed_script() ? ScriptValue::integer(count)
                        : ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(count));
}

auto DxScript::Func_ObjText_GetTextLengthCUL(int id) -> ScriptValue {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (!obj && !typed_script()) return {};
  return create_integer_array(obj ? obj->get_text_count_cu() : std::vector<int>{});
}

auto DxScript::Func_ObjText_GetTotalWidth(VirtualMachine& vm, int id) -> ScriptValue {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (!obj) return typed_script() ? create_real_value(0.) : ScriptValue{};

  int res = obj->get_total_width();
  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
}

auto DxScript::Func_ObjText_GetTotalHeight(VirtualMachine& vm, int id) -> ScriptValue {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, get_object_pointer(id));
  if (!obj) return typed_script() ? create_real_value(0.) : ScriptValue{};

  int res = obj->get_total_height();
  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
}

auto DxScript::Func_ObjSound_Create() -> int { return add_object(dx_create<DxSoundObject>(ports_)); }

auto DxScript::Func_ObjSound_Load(VirtualMachine& vm, int id, std::string path) -> ScriptValue {
  auto* obj = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (!obj) return typed_script() ? create_boolean_value(false) : ScriptValue{};

  bool b_load = obj->load(std::move(path));

  return ScriptValue(vm.get_engine()->get_boolean_type(), b_load);
}

auto DxScript::Func_ObjSound_Play(int id) -> void {
  auto* obj = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->get_player();
  if (player == nullptr) return;

  object_table().reserve_sound(player, obj->play_style_ref());
  if (profile_.semantics.typed_int64) obj->play_style_ref().clear_start_time();
}

auto DxScript::Func_ObjSound_Stop(int id) -> void {
  auto* obj = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->get_player();
  if (player == nullptr) return;

  if (typed_script()) object_table().cancel_path(player);
  else object_table().delete_reserved_sound(player);
  if (!player->stop_voice_playback()) ++sound_failures_;
}

auto DxScript::Func_ObjSound_SetVolumeRate(ObjSound_SetVolumeRateArgs params) -> void {
  auto& [id, rate] = params;
  auto* obj        = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->get_player();
  if (player == nullptr) return;

  if (!player->set_volume_rate(rate)) ++sound_failures_;
}

auto DxScript::Func_ObjSound_SetPanRate(ObjSound_SetPanRateArgs params) -> void {
  auto& [id, rate] = params;
  auto* obj        = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->get_player();
  if (player == nullptr) return;

  if (!player->set_pan_rate(rate)) ++sound_failures_;
}

auto DxScript::Func_ObjSound_SetFade(ObjSound_SetFadeArgs params) -> void {
  auto& [id, fade] = params;
  auto* obj        = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->get_player();
  if (player == nullptr) return;

  if (!player->set_fade_state(fade)) ++sound_failures_;
}

auto DxScript::Func_ObjSound_SetLoopEnable(int id, bool b_loop) -> void {
  auto* obj = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->get_player();
  if (player == nullptr) return;

  SoundPlayer::PlayStyle& style = obj->play_style_ref();
  style.set_loop_enable(b_loop);
}

auto DxScript::Func_ObjSound_SetLoopTime(ObjSound_SetLoopTimeArgs params) -> void {
  auto& [id, starting_time, ending_time] = params;
  auto* obj                              = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->get_player();
  if (player == nullptr) return;

  SoundPlayer::PlayStyle& style = obj->play_style_ref();
  style.set_loop_start_time(starting_time);
  style.set_loop_end_time(ending_time);
}

auto DxScript::Func_ObjSound_SetLoopSampleCount(ObjSound_SetLoopSampleCountArgs params) -> void {
  auto& [id, start_sample, end_sample] = params;
  auto* obj                            = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->get_player();
  if (player == nullptr) return;

  auto rate = player->sample_rate();
  if (!rate) return;
  double                  starting_time = start_sample / static_cast<double>(rate);
  double                  ending_time   = end_sample / static_cast<double>(rate);
  SoundPlayer::PlayStyle& style         = obj->play_style_ref();
  style.set_loop_start_time(starting_time);
  style.set_loop_end_time(ending_time);
}

auto DxScript::Func_ObjSound_SetRestartEnable(int id, bool b_restart) -> void {
  auto* obj = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  SoundPlayer::PlayStyle& style = obj->play_style_ref();
  style.set_restart(b_restart);
}

auto DxScript::Func_ObjSound_SetSoundDivision(ObjSound_SetSoundDivisionArgs params) -> void {
  auto& [id, div] = params;
  auto* obj       = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->get_player();
  if (player == nullptr) return;

  if (!player->set_sound_division(div)) ++sound_failures_;
}

auto DxScript::Func_ObjSound_IsPlaying(VirtualMachine& vm, int id) -> ScriptValue {
  auto* obj = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (!obj) return typed_script() ? create_boolean_value(false) : ScriptValue{};
  runtime::Player player = obj->get_player();
  if (player == nullptr) return ScriptValue(vm.get_engine()->get_boolean_type(), false);

  bool b_play = (typed_script() && object_table().reserved(player)) || player->is_voice_playing();

  return ScriptValue(vm.get_engine()->get_boolean_type(), b_play);
}

auto DxScript::Func_ObjSound_GetVolumeRate(VirtualMachine& vm, int id) -> ScriptValue {
  auto* obj = dx_cast<DxSoundObject>(ports_, get_object_pointer(id));
  if (!obj) return typed_script() ? create_real_value(0.) : ScriptValue{};
  runtime::Player player = obj->get_player();
  if (player == nullptr) return ScriptValue(vm.get_engine()->get_real_type(), 0.0);

  double rate = player->get_volume_rate();

  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(rate));
}

auto DxScript::Func_ObjFile_Create(int type) -> int {
  bool const zlabel{script::matches(profile_.enabled, script::Dialect::zlabel)};
  int const  file_text{zlabel ? ZL_OBJ_FILE_TEXT : typed_script() ? SX_OBJ_FILE_TEXT : OBJ_FILE_TEXT};
  int const  file_binary{zlabel ? ZL_OBJ_FILE_BINARY : typed_script() ? SX_OBJ_FILE_BINARY : OBJ_FILE_BINARY};
  std::shared_ptr<DxFileObject> obj;
  if (type == file_text) {
    obj = dx_create<DxTextFileObject>(ports_);
  } else if (type == file_binary) {
    obj = dx_create<DxBinaryFileObject>(ports_);
  }

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->initialize_state();
    obj->manager_ = std::addressof(object_table());
    id            = add_object(obj);
  }
  return id;
}

auto DxScript::Func_ObjFile_Open(int id, std::string path) -> bool {
  if (path.empty()) return false;
  auto* obj = dx_cast<DxFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return false;

  path               = PathProperty::get_unique(std::move(path));
  auto const& client = client_ports();
  if (!typed_script() || !client.files) return obj->open_r(path, typed_script());
  auto reader = client.files->resolve(path);
  if (!reader) return obj->open_r(path, true);
  if (!reader->open() || reader->size() < 0) return false;
  std::vector<std::byte> bytes(static_cast<std::size_t>(reader->size()));
  if (!bytes.empty() && reader->read(bytes) != bytes.size()) return false;
  if (obj->kind == Class::lines)
    return static_cast<Lines&>(*obj).file_.open_bytes(bytes, script::line_format::extended);
  if (obj->kind != Class::binary) return false;
  static_cast<Binary&>(*obj).file.open_bytes(std::move(bytes));
  return true;
}

auto DxScript::Func_ObjFile_OpenNW(int id, std::string path) -> bool {
  if (path.empty()) return false;
  auto* obj = dx_cast<DxFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return false;

  if (!typed_script() && obj->kind == Class::binary) return false;
  path = PathProperty::get_unique(std::move(path));
  if (auto* files = client_ports().files; typed_script() && files) {
    auto const entry = files->resolve(path);
    if (entry && entry->archived()) return Func_ObjFile_Open(id, std::move(path));
  }
  return obj->open_w(path, typed_script());
}

auto DxScript::Func_ObjFile_Store(VirtualMachine& vm, int id) -> ScriptValue {
  auto* obj = dx_cast<DxFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return ScriptValue(vm.get_engine()->get_boolean_type(), false);

  bool res = obj->store();
  if (typed_script()) return ScriptValue(vm.get_engine()->get_boolean_type(), res);
  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
}

auto DxScript::Func_ObjFile_GetSize(int id) -> std::int64_t {
  auto* obj = dx_cast<DxFileObject>(ports_, get_object_pointer(id));
  if (!obj) return 0;
  if (typed_script()) {
    bool const writable = obj->kind == Class::lines ? static_cast<Lines&>(*obj).file_.writable()
                                                    : static_cast<Binary&>(*obj).file.writable();
    if (!writable) return 0;
  }
  return static_cast<std::int64_t>(obj->size());
}

auto DxScript::Func_ObjFileT_GetLineCount(int id) -> int {
  auto* obj = dx_cast<DxTextFileObject>(ports_, get_object_pointer(id));
  return obj ? obj->get_line_count() : 0;
}

auto DxScript::Func_ObjFileT_GetLineText(ObjFileT_GetLineTextArgs params) -> std::wstring {
  auto& [id, pos] = params;
  auto* obj       = dx_cast<DxTextFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return std::wstring();

  return obj->get_line(pos);
}

auto DxScript::ObjFileT_SetLineText(int id, int pos, std::wstring const& line) -> void {
  if (auto* obj = dx_cast<DxTextFileObject>(ports_, get_object_pointer(id))) obj->file_.set_line(pos, line);
}

auto DxScript::Func_ObjFileT_SplitLineText(ObjFileT_SplitLineTextArgs params) -> ScriptValue {
  auto& [vm, id, pos, delimiter] = params;
  auto* obj                      = dx_cast<DxTextFileObject>(ports_, get_object_pointer(id));
  if (!obj) {
    std::vector<std::wstring> empty;
    return create_string_array_value(empty);
  }

  auto const& semantics = vm.get_engine()->dialect_profile().semantics;
  auto        list      = semantics.typed_int64 ? utility::split_pattern(obj->file_.line(pos), delimiter)
                                                : utility::split(obj->file_.line(pos), delimiter);
  if (semantics.split_line_truncates_tail) {
    for (auto& token: list) {
      if (token.empty()) continue;
      auto const last = token.back();
      token.pop_back();
      if (last >= 0xdc00 && last <= 0xdfff && !token.empty()) token.pop_back();
    }
  }

  return create_string_array_value(list);
}

auto DxScript::Func_ObjFileT_AddLine(int id, std::wstring const& line) -> void {
  auto* obj = dx_cast<DxTextFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->append_text_line(line);
}

auto DxScript::Func_ObjFileT_ClearLine(int id) -> void {
  auto* obj = dx_cast<DxTextFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->clear_line();
}

auto DxScript::Func_ObjFileB_SetByteOrder(ObjFileB_SetByteOrderArgs params) -> void {
  auto& [id, order] = params;
  auto* obj         = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->file.set_byte_order(order == 1 ? engine::script::ByteOrder::big : engine::script::ByteOrder::little);
}

auto DxScript::Func_ObjFileB_SetCharacterCode(ObjFileB_SetCharacterCodeArgs params) -> void {
  auto& [id, encoding] = params;
  auto* obj            = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  unsigned int code = number<unsigned>(encoding);
  obj->code         = code;
}

auto DxScript::Func_ObjFileB_GetPointer(int id) -> int {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return typed_script() ? 0 : -1;

  return static_cast<int>(obj->file.position());
}

auto DxScript::Func_ObjFileB_Seek(ObjFileB_SeekArgs params) -> void {
  auto& [id, pos] = params;
  auto* obj       = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return;

  obj->file.seek(static_cast<std::size_t>(ranges::max(0, pos)));
}

auto DxScript::Func_ObjFileB_ReadBoolean(VirtualMachine& vm, int id) -> ScriptValue {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (!obj) return typed_script() ? create_boolean_value(false) : create_real_value(-1.);
  if (!typed_script() && !obj->is_readable_size(1)) {
    report_script_error(L"End of file error");
    return {};
  }

  return ScriptValue(vm.get_engine()->get_boolean_type(), obj->file.read_bool());
}

auto DxScript::Func_ObjFileB_ReadByte(int id) -> int {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return typed_script() ? 0 : -1;
  if (!typed_script() && !obj->is_readable_size(1)) {
    report_script_error(L"End of file error");
    return {};
  }

  return obj->file.read_i8();
}

auto DxScript::Func_ObjFileB_ReadShort(int id) -> int {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return 0;
  if (!typed_script() && !obj->is_readable_size(2)) {
    report_script_error(L"End of file error");
    return {};
  }

  return obj->file.read_i16();
}

auto DxScript::Func_ObjFileB_ReadInteger(int id) -> int {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return typed_script() ? 0 : -1;
  if (!typed_script() && !obj->is_readable_size(4)) {
    report_script_error(L"End of file error");
    return {};
  }

  return obj->file.read_i32();
}

auto DxScript::Func_ObjFileB_ReadLong(int id) -> std::int64_t {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return typed_script() ? 0 : -1;
  if (!typed_script() && !obj->is_readable_size(8)) {
    report_script_error(L"End of file error");
    return {};
  }

  return obj->file.read_i64();
}

auto DxScript::Func_ObjFileB_ReadFloat(int id) -> double {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return typed_script() ? 0 : -1;
  if (!typed_script() && !obj->is_readable_size(4)) {
    report_script_error(L"End of file error");
    return {};
  }

  return obj->file.read_f32();
}

auto DxScript::Func_ObjFileB_ReadDouble(int id) -> double {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return typed_script() ? 0 : -1;
  if (!typed_script() && !obj->is_readable_size(8)) {
    report_script_error(L"End of file error");
    return {};
  }

  return obj->file.read_f64();
}

auto DxScript::Func_ObjFileB_ReadString(ObjFileB_ReadStringArgs params) -> std::wstring {
  auto& [id, read_size] = params;
  auto* obj             = dx_cast<DxBinaryFileObject>(ports_, get_object_pointer(id));
  if (obj == nullptr) return std::wstring();

  if (!typed_script() && (read_size < 0 || !obj->is_readable_size(read_size))) {
    report_script_error(L"End of file error");
    return {};
  }
  // ScriptBinaryFile bounds the read to the remaining bytes and records the actual count.
  if (read_size < 0) read_size = 0;

  using Page = engine::text::CodePage;

  switch (obj->code) {
  case CODE_ACP    : return obj->file.read_string(static_cast<std::size_t>(read_size), Page::shift_jis);
  case CODE_UTF8   : return obj->file.read_string(static_cast<std::size_t>(read_size), Page::utf8);
  case CODE_UTF16LE: return obj->file.read_string(static_cast<std::size_t>(read_size), Page::utf16_le);
  case CODE_UTF16BE: return obj->file.read_string(static_cast<std::size_t>(read_size), Page::utf16_be);
  default:
    if (obj->file.read_bytes(static_cast<std::size_t>(read_size)).empty()) return {};
    return {};
  }
}

namespace {
auto vector3(double x, double y, double z) -> math::Vec3 {
  return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
}

auto channels(std::uint32_t color, unsigned control) -> std::vector<ScriptValue> {
  std::vector<ScriptValue> result;
  for (unsigned i{}; i <= ((control >> 8) & 3); ++i) {
    auto channel = (control >> (6 - 2 * i)) & 3;
    result.push_back(ScriptValue::integer((color >> (24 - 8 * channel)) & 255));
  }
  return result;
}

auto hsv_color(double hue, double saturation, double value) -> std::uint32_t {
  int   h = (number<int>(hue) % 360 + 360) % 360;
  float s = static_cast<float>(number<int>(saturation) & 255) / 255.f;
  int   v = number<int>(value) & 255;
  float f = static_cast<float>(h % 60) / 60.f;
  int   p = static_cast<int>(static_cast<float>(v) * (1 - s));
  int   q = static_cast<int>(static_cast<float>(v) * (1 - s * f));
  int   t = static_cast<int>(static_cast<float>(v) * (1 - s * (1 - f)));
  switch (h / 60) {
  case 0 : return session::pack_argb(0, v, t, p);
  case 1 : return session::pack_argb(0, q, v, p);
  case 2 : return session::pack_argb(0, p, v, t);
  case 3 : return session::pack_argb(0, p, q, v);
  case 4 : return session::pack_argb(0, t, p, v);
  default: return session::pack_argb(0, v, p, q);
  }
}
}  // namespace

auto DxScript::render_color(int id) -> std::uint32_t {
  auto& manager = object_table();
  auto  slot    = manager.resolve_slot(static_cast<unsigned>(id));
  if (slot.kind() == world::Kind::sprite) {
    auto vertices = manager.sprite_row(slot).vertices();
    return vertices.empty() ? 0xffffffffu : vertices.front().diffuse_color;
  }
  if (slot.body()) return manager.body_color(slot);
  if (auto* render = manager.render_at(id)) return render->render_tint;
  return 0;
}

auto DxScript::set_filter(int id, unsigned slot, int filter) -> void {
  if (!obj_manager_) return;
  filter        = ranges::clamp(filter, 0, 3);
  auto& objects = object_table();
  if (objects.is_sprite_slot(static_cast<unsigned>(id)) || objects.is_body_slot(static_cast<unsigned>(id)))
    objects.sprite_filters.try_emplace(id, std::array{-1, -1, -1}).first->second[slot] = filter;
  else if (auto* p = objects.render_at(id)) p->filters[slot] = filter;
}

auto DxScript::particle(int id) -> ParticleList* {
  auto* obj  = get_object_pointer(id);
  auto* prim = obj ? obj->prim_part() : nullptr;
  return prim ? prim->particles.get() : nullptr;
}

auto DxScript::Obj_Create() -> int {
  if (!check_run_in_main_thread()) return ID_INVALID;
  auto obj            = dx_create<Object>(ports_);
  obj->type_object_   = 0;
  obj->requires_tick_ = false;
  return add_object(obj);
}

auto DxScript::Obj_IsExists(int id) -> bool { return !Func_Obj_IsDeleted(id); }

auto DxScript::GetMonitorWidth() -> int {
  auto* host = ports_.services.graphics;
  return host ? host->current_monitor().width : Func_GetScreenWidth();
}

auto DxScript::GetMonitorHeight() -> int {
  auto* host = ports_.services.graphics;
  return host ? host->current_monitor().height : Func_GetScreenHeight();
}

auto DxScript::IsLoadThreadLoading() -> bool {
  auto* files = client_ports().files;
  return (files && !files->idle()) || (ports_.services.textures && ports_.services.textures->loading());
}

auto DxScript::ColorHSVtoRGB(double h, double s, double v) -> ScriptValue {
  auto values = channels(hsv_color(h, s, v), COLOR_PERMUTE_RGB);
  return create_value_array_value(values);
}

auto DxScript::ColorHSVtoHexRGB(double h, double s, double v) -> std::int64_t { return hsv_color(h, s, v); }

auto DxScript::ColorHexToARGB(std::int64_t color) -> ScriptValue {
  auto values = channels(static_cast<std::uint32_t>(color), 0x31b);
  return create_value_array_value(values);
}

auto DxScript::ColorHexToARGB(std::int64_t color, int permute) -> ScriptValue {
  auto values = channels(static_cast<std::uint32_t>(color), static_cast<unsigned>(permute));
  return create_value_array_value(values);
}

auto DxScript::ColorARGBToHex(ScriptValue const& values) -> std::int64_t {
  if (values.length_as_array() < 4) return 0xffffffffLL;
  auto at = [&](unsigned i) { return static_cast<int>(values.index_as_array(i).as_int()); };
  return ColorARGBToHex(at(0), at(1), at(2), at(3));
}

auto DxScript::ColorARGBToHex(int a, int r, int g, int b) -> std::int64_t {
  return session::pack_argb(a & 255, r & 255, g & 255, b & 255);
}

auto DxScript::CreateRenderTargetEx(std::string_view name, int width, int height) -> bool {
  auto*       catalog = ports_.services.textures;
  std::string key{name};
  if (
    !catalog || width <= 0 || height <= 0 || width > 4096 || height > 4096 || find_texture(key) || catalog->named(key)
  )
    return false;
  auto ticket = catalog->target(key, {width, height}, true);
  if (!ticket.entry || !ticket.entry->loaded() || !ticket.entry->explicit_target) return false;
  // The upstream resource cache outlives its creating script. Retain the target until
  // RemoveTexture or session teardown, including between the package and stage scripts.
  catalog->add(key, ticket.entry);
  return true;
}

auto DxScript::ClearRenderTargetA1(std::string_view name) -> bool { return ClearRenderTargetA2(name, 0, 0, 0, 0); }

auto DxScript::SetInvalidPositionReturn(double x, double y) -> void {
  if (ports_.graphics) ports_.graphics->invalid_position = {x, y};
}

auto DxScript::RemoveShader(std::string_view path) -> void {
  if (ports_.shaders) ports_.shaders->shaders.erase(PathProperty::get_unique(std::string{path}));
}

auto DxScript::LoadShader(std::string_view path) -> bool {
  if (!ports_.shaders || path.empty()) return false;
  auto key = PathProperty::get_unique(std::string(path));
  if (ports_.shaders->shaders.contains(key)) return true;
  // FX files can be libraries of helper functions with no drawable technique.
  // Check such a source in a temporary pixel pass, never expose the pass to scripts.
  if (auto* files = client_ports().files) {
    if (auto reader = files->resolve(key); reader && reader->open() && reader->size() > 0) {
      std::string source(static_cast<std::size_t>(reader->size()), '\0');
      if (reader->read(std::as_writable_bytes(std::span{source})) == source.size() && !source.empty()) {
        source += R"fx(
          float4 dnc_validate_library() : COLOR0 {return float4(0,0,0,1);}
          technique validate {pass validation {PixelShader = compile ps_3_0 dnc_validate_library();}}
        )fx";
        if (auto* graphics = ports_.services.graphics) {
          auto compiled = runtime::compile_shader(*graphics, files, {.key = key, .label = key, .text = &source});
          if (compiled && compiled->techniques.size() == 1 && compiled->techniques.front().name == "validate") {
            ports_.shaders->shaders.emplace(key, nullptr);
            return true;
          }
        }
      }
    }
  }
  auto shader = dx_shader(ports_);
  if (!shader || !shader->create_from_file(key)) return false;
  ports_.shaders->shaders.emplace(key, std::move(shader));
  return true;
}

auto DxScript::ObjRender_GetAlpha(int id) -> double { return session::get_color_a(render_color(id)); }

auto DxScript::ObjRender_GetColorHex(int id) -> std::int64_t {
  return object_table().renderable(id) ? render_color(id) & 0xffffffu : 0xffffffu;
}

auto DxScript::ObjRender_GetPosition(int id) -> std::vector<double> {
  return {Func_ObjRender_GetX(id), Func_ObjRender_GetY(id), Func_ObjRender_GetZ(id)};
}

auto DxScript::ObjRender_SetRenderTarget(int id, std::string_view name) -> void {
  auto& table{object_table()};
  if (!table.renderable(id)) return;
  std::string key{name};
  auto        image = name.empty() ? Image{} : find_texture(key);
  if (!image && !name.empty() && ports_.textures) image = ports_.textures->get_texture(key);
  if (!name.empty()) {
    auto asset = image && image->data ? image->data->asset() : nullptr;
    if (!asset || !asset->target) image.reset();
  }
  if (auto* obj{table.render_at(id)}) obj->render_target = std::move(image);
  else if (image) table.slot_targets[id] = std::move(image);
  else table.slot_targets.erase(id);
}

auto DxScript::ObjRender_SetTextureFilterMin(int id, int filter) -> void { set_filter(id, 0, filter); }

auto DxScript::ObjRender_SetTextureFilterMag(int id, int filter) -> void { set_filter(id, 1, filter); }

auto DxScript::ObjRender_SetTextureFilterMip(int id, int filter) -> void { set_filter(id, 2, filter); }

auto DxScript::ObjRender_SetVertexShaderRenderingMode(int id, bool enable) -> void {
  if (auto* p = object_table().render_at(id)) p->vertex_shader = enable;
}

auto DxScript::ObjPrim_SetVertexColorHSV(int id, int index, double h, double s, double v) -> void {
  auto c = hsv_color(h, s, v);
  Func_ObjPrimitive_SetVertexColor(
    {id, index, session::get_color_r(c), session::get_color_g(c), session::get_color_b(c)}
  );
}

auto DxScript::ObjPrim_SetVertexIndex(int id, ScriptValue const& values) -> void {
  auto* obj  = get_object_pointer(id);
  auto* prim = obj ? obj->prim_part() : nullptr;
  if (!prim || !values.owns_array()) return;
  std::vector<std::uint16_t> indices;
  for (unsigned i{}; i < values.length_as_array(); ++i) {
    auto index = values.index_as_array(i).as_int();
    if (!std::in_range<std::uint16_t>(index)) return;
    indices.push_back(static_cast<std::uint16_t>(index));
  }
  prim->indices = std::move(indices);
}

auto DxScript::ObjSpriteList2D_SetAutoClearVertexCount(int id, bool enable) -> void {
  if (auto* p = dx_cast<List>(ports_, get_object_pointer(id))) p->auto_clear = enable;
}

auto DxScript::ObjText_SetFontCharacterSet(int id, int charset) -> void {
  if (auto* p = dx_cast<Text>(ports_, get_object_pointer(id))) {
    p->charset                    = ranges::clamp(charset, 0, 255);
    p->text_.options.font.charset = static_cast<std::uint8_t>(p->charset);
    p->b_change_                  = true;
  }
}

auto DxScript::ObjText_SetFontWeight(int id, int weight) -> void {
  if (auto* obj = dx_cast<Text>(ports_, get_object_pointer(id))) {
    obj->text_.options.font.weight = ranges::clamp(weight, 1, 999);
    obj->b_change_                 = true;
  }
}

auto DxScript::ObjText_SetFontUnderLine(int id, bool enable) -> void {
  if (auto* obj = dx_cast<Text>(ports_, get_object_pointer(id))) obj->set_font_under_line(enable);
}

auto DxScript::ObjSound_GetInfo(int id, int info) -> ScriptValue {
  auto* obj = dx_cast<Sound>(ports_, get_object_pointer(id));
  if (!obj || !obj->player_) return info >= 0 && info <= 9 ? ScriptValue::integer(0) : ScriptValue{};
  auto voice = obj->player_->snapshot();
  if (!voice) return info >= 0 && info <= 9 ? ScriptValue::integer(0) : ScriptValue{};
  auto const& stream = voice->stream;
  auto        rate   = stream.sample_rate;
  auto const  block  = stream.block_align ? stream.block_align : stream.channels * (stream.bits_per_sample / 8u);
  switch (info) {
  case 0:
    return ScriptValue::integer(stream.codec == audio::codec::wav ? 1 : stream.codec == audio::codec::ogg ? 2 : 0);
  case 1 : return ScriptValue::integer(stream.channels);
  case 2 : return ScriptValue::integer(rate);
  case 3 : return ScriptValue::integer(rate * block);
  case 4 : return ScriptValue::integer(block);
  case 5 : return ScriptValue::integer(stream.bits_per_sample);
  case 6 : return ScriptValue::integer(static_cast<std::int64_t>(voice->position));
  case 7 : return ScriptValue::integer(std::llround(voice->position * rate));
  case 8 : return ScriptValue::integer(static_cast<std::int64_t>(stream.duration()));
  case 9 : return ScriptValue::integer(static_cast<std::int64_t>(stream.frames));
  default: return {};
  }
}

auto DxScript::ObjSound_Seek(int id, double seconds) -> void {
  auto* obj = dx_cast<Sound>(ports_, get_object_pointer(id));
  if (!obj || !obj->player_ || !std::isfinite(seconds)) return;
  auto voice = obj->player_->snapshot();
  if (!voice) return;
  seconds = ranges::clamp(seconds, 0.0, voice->stream.duration());
  if (obj->player_->seek_position(seconds) && !voice->playing) obj->style_.set_start_time(seconds);
}

auto DxScript::ObjSound_SeekSampleCount(int id, std::int64_t sample) -> void {
  auto* obj = dx_cast<Sound>(ports_, get_object_pointer(id));
  if (!obj || !obj->player_) return;
  if (auto rate = obj->player_->sample_rate()) ObjSound_Seek(id, static_cast<double>(sample) / rate);
}

auto DxScript::ObjSound_SetFrequency(int id, double frequency) -> void {
  auto* obj = dx_cast<Sound>(ports_, get_object_pointer(id));
  if (!obj || !obj->player_ || !std::isfinite(frequency) || frequency < 0) return;
  auto rate = obj->player_->sample_rate();
  if (rate) obj->player_->set_frequency_ratio(frequency != 0. ? static_cast<float>(frequency / rate) : 1.f);
}

auto DxScript::ObjSound_SetResumeEnable(int id, bool enable) -> void {
  if (auto* obj = dx_cast<Sound>(ports_, get_object_pointer(id))) obj->style_.set_restart(enable);
}

auto DxScript::ObjParticleList_Create(int type) -> int {
  bool const zlabel{script::matches(profile_.enabled, script::Dialect::zlabel)};
  int const  list_2d{zlabel ? ZL_OBJ_PARTICLE_LIST_2D : OBJ_PARTICLE_LIST_2D};
  int const  list_3d{zlabel ? ZL_OBJ_PARTICLE_LIST_3D : OBJ_PARTICLE_LIST_3D};
  if (!check_run_in_main_thread() || (type != list_2d && type != list_3d)) return ID_INVALID;
  std::shared_ptr<Primitive> obj;
  if (type == list_2d) {
    obj                 = std::make_unique<Plane>(Plane::Shape::sprite);
    obj->device         = ports_.graphics;
    obj->requires_tick_ = false;
  } else obj = dx_create<Billboard>(ports_);
  obj->type_object_ = type;
  obj->particles    = std::make_unique<ParticleList>();
  return add_object(obj);
}

auto DxScript::ObjParticleList_AddInstance(int id) -> void {
  if (auto* p = particle(id); p && p->instances.size() < 32768) p->instances.push_back(p->next);
}

auto DxScript::ObjParticleList_SetPosition(int id, double x, double y, double z) -> void {
  if (auto* p = particle(id)) p->next.pose.position_ = vector3(x, y, z);
}

auto DxScript::ObjParticleList_SetScale(int id, double s) -> void { ObjParticleList_SetScale(id, s, s, s); }

auto DxScript::ObjParticleList_SetScale(int id, double x, double y, double z) -> void {
  if (auto* p = particle(id)) p->next.pose.scale_ = vector3(x, y, z);
}

auto DxScript::ObjParticleList_SetAngle(int id, double x, double y, double z) -> void {
  if (auto* p = particle(id)) p->next.pose.angle_ = vector3(x, y, z);
}

auto DxScript::ObjParticleList_SetColor(int id, std::int64_t color) -> void {
  if (auto* p = particle(id))
    p->next.color = (p->next.color & 0xff000000u) | (static_cast<std::uint32_t>(color) & 0xffffffu);
}

auto DxScript::ObjParticleList_SetColor(int id, int r, int g, int b) -> void {
  ObjParticleList_SetColor(id, session::pack_argb(255, r, g, b));
}

auto DxScript::ObjParticleList_SetAlpha(int id, int alpha) -> void {
  if (auto* p = particle(id)) p->next.color = session::set_color_a(p->next.color, alpha);
}

auto DxScript::ObjParticleList_SetExtraData(int id, double x, double y, double z) -> void {
  if (auto* p = particle(id)) p->next.extra = vector3(x, y, z);
}

auto DxScript::IsIntersected_Point_Circle(double x, double y, double cx, double cy, double r) -> bool {
  return IsIntersected_Circle_Circle(x, y, 0, cx, cy, r);
}

auto DxScript::IsIntersected_Point_Ellipse(double x, double y, double cx, double cy, double rx, double ry) -> bool {
  auto const dx = static_cast<float>(x) - static_cast<float>(cx), dy = static_cast<float>(y) - static_cast<float>(cy);
  auto const a = static_cast<float>(rx), b = static_cast<float>(ry);
  return dx * dx / (a * a) + dy * dy / (b * b) <= 1;
}

auto DxScript::GetObjectDeltaAngle(int a, int b) -> double {
  math::Vec3 x{}, y{};
  if (!obj_manager_ || !object_table().object_position(a, x) || !object_table().object_position(b, y)) return 0.;
  if (spatial(get_object_pointer(a)) && spatial(get_object_pointer(b)) && std::abs(x.z - y.z) < .01f) {
    double const first  = std::sqrt(math::dot(x, x));
    double const second = std::sqrt(math::dot(y, y));
    return std::acos(math::dot(x, y) / (first * second)) * 180. / std::numbers::pi;
  }
  return std::atan2(y.y - x.y, y.x - x.x) * 180. / std::numbers::pi;
}

auto DxScript::Obj_GetValueI(int id, std::int64_t key) -> ScriptValue { return Obj_GetValueI(id, key, {}); }

auto DxScript::Obj_GetValueI(int id, std::int64_t key, ScriptValue const& fallback) -> ScriptValue {
  auto& table = object_table();
  if (!table.is_existing_object(static_cast<unsigned>(id))) return fallback;
  auto it = table.integer_properties.find(static_cast<unsigned>(id));
  if (it == table.integer_properties.end()) return fallback;
  auto found = it->second.find(key);
  return found == it->second.end() ? fallback : found->second;
}

auto DxScript::Obj_GetValueDI(int id, std::int64_t key, ScriptValue const& fallback) -> ScriptValue {
  return Obj_GetValueI(id, key, fallback);
}

auto DxScript::Obj_DeleteValueI(int id, std::int64_t key) -> void {
  auto& table = object_table();
  auto  it    = table.integer_properties.find(static_cast<unsigned>(id));
  if (it == table.integer_properties.end()) return;
  it->second.erase(key);
  if (it->second.empty()) table.integer_properties.erase(it);
}

auto DxScript::Obj_SetValueI(int id, std::int64_t key, ScriptValue const& data) -> void {
  auto& table = object_table();
  if (table.is_existing_object(static_cast<unsigned>(id)))
    table.integer_properties[static_cast<unsigned>(id)][key] = data;
}

auto DxScript::Obj_IsValueExistsI(int id, std::int64_t key) -> bool {
  auto& table = object_table();
  auto  it    = table.integer_properties.find(static_cast<unsigned>(id));
  return table.is_existing_object(static_cast<unsigned>(id))
      && it != table.integer_properties.end()
      && it->second.contains(key);
}

auto DxScript::ObjShader_GetFloatArray(int id, std::string_view name) -> std::vector<double> {
  if (auto shader = object_table().shader_slot_at(id)) {
    if (auto it = shader->float_arrays.find(name); it != shader->float_arrays.end())
      return {it->second.begin(), it->second.end()};
    if (shader->effect) {
      for (auto const& technique: shader->effect->program.techniques)
        for (auto const& pass: technique.passes)
          for (auto const& field: pass.constants) {
            if (field.name != name || field.type != engine::shader::scalar_type::float_type) continue;
            std::vector<double> result;
            for (unsigned i = 0; i < ranges::max(1u, field.elements); ++i)
              for (unsigned j = 0; j < field.columns; ++j) {
                auto offset = static_cast<std::size_t>(field.offset) + i * 16 + j * sizeof(float);
                if (offset + sizeof(float) > pass.defaults.size()) return {};
                std::array<std::byte, sizeof(float)> component{};
                ranges::copy_n(pass.defaults.data() + offset, component.size(), component.begin());
                result.push_back(std::bit_cast<float>(component));
              }
            return result;
          }
    }
  }
  return {};
}

auto
DxScript::SaveRenderedTextureA3(std::string_view name, std::string_view path, int l, int t, int r, int b, int format)
  -> bool {
  auto const index = ranges::min(format & 255, static_cast<int>(IFF_PPM));
  return save_rendered_texture(name, path, l, t, r, b, index);
}

auto
DxScript::save_rendered_texture(std::string_view name, std::string_view path, int l, int t, int r, int b, int format)
  -> bool {
  auto* host = ports_.services.graphics;
  if (
    !ports_.textures
    || !host
    || !host->active()
    || path.empty()
    || l >= r
    || t >= b
    || format < IFF_BMP
    || format > IFF_PPM
  )
    return false;
  std::string key{name};
  auto        texture = find_texture(key);
  if (!texture) texture = ports_.textures->get_texture(key);
  if (!texture) return false;
  auto* img   = dx_pointer(ports_, texture);
  auto  asset = img && img->data ? img->data->asset() : nullptr;
  if (!asset || !asset->target) return false;
  auto const width{static_cast<int>(asset->pixels.width)}, height{static_cast<int>(asset->pixels.height)};
  l = ranges::clamp(l, 0, width);
  r = ranges::clamp(r, 0, width);
  t = ranges::clamp(t, 0, height);
  b = ranges::clamp(b, 0, height);
  if (l >= r || t >= b) return false;
  auto dest = PathProperty::get_unique(std::string{path});
  if (!dx_directory(ports_, dest)) return false;
  host->resolve(asset);
  host->flush();
  image::Image pixels;
  if (!host->readback(asset->rt, pixels, graphics::Region{l, t, r, b})) return false;
  return session::RenderSession::save_image(dest, pixels, format);
}

auto DxScript::ObjParticleList_SetAngleX(int id, double value) -> void {
  if (auto* p = particle(id)) p->next.pose.angle_.x = static_cast<float>(value);
}

auto DxScript::ObjParticleList_SetAngleY(int id, double value) -> void {
  if (auto* p = particle(id)) p->next.pose.angle_.y = static_cast<float>(value);
}

auto DxScript::ObjParticleList_SetAngleZ(int id, double value) -> void {
  if (auto* p = particle(id)) p->next.pose.angle_.z = static_cast<float>(value);
}

auto DxScript::ObjParticleList_SetScaleX(int id, double value) -> void {
  if (auto* p = particle(id)) p->next.pose.scale_.x = static_cast<float>(value);
}

auto DxScript::ObjParticleList_SetScaleZ(int id, double value) -> void {
  if (auto* p = particle(id)) p->next.pose.scale_.z = static_cast<float>(value);
}

auto DxScript::ObjParticleList_SetScaleY(int id, double value) -> void {
  if (auto* p = particle(id)) p->next.pose.scale_.y = static_cast<float>(value);
}

auto DxScript::ObjRender_SetScaleXYZ(int id, double scale) -> void {
  Func_ObjRender_SetScaleXYZ(id, scale, scale, scale);
}

auto DxScript::ObjRender_SetColor(int id, std::int64_t color) -> void {
  auto c = static_cast<std::uint32_t>(color);
  Func_ObjRender_SetColor({id, session::get_color_r(c), session::get_color_g(c), session::get_color_b(c)});
}

auto DxScript::ObjPrim_SetVertexColor(int id, int index, std::int64_t color) -> void {
  auto c = static_cast<std::uint32_t>(color);
  Func_ObjPrimitive_SetVertexColor(
    {id, index, session::get_color_r(c), session::get_color_g(c), session::get_color_b(c)}
  );
}

auto DxScript::ObjText_SetFontColorTop(int id, std::int64_t color) -> void {
  auto c = static_cast<std::uint32_t>(color);
  Func_ObjText_SetFontColorTop({id, session::get_color_r(c), session::get_color_g(c), session::get_color_b(c)});
}

auto DxScript::ObjText_SetFontColorBottom(int id, std::int64_t color) -> void {
  auto c = static_cast<std::uint32_t>(color);
  Func_ObjText_SetFontColorBottom({id, session::get_color_r(c), session::get_color_g(c), session::get_color_b(c)});
}

auto DxScript::ObjText_SetFontBorderColor(int id, std::int64_t color) -> void {
  auto c = static_cast<std::uint32_t>(color);
  Func_ObjText_SetFontBorderColor({id, session::get_color_r(c), session::get_color_g(c), session::get_color_b(c)});
}

auto DxScript::SetFogParam(double start, double end, std::int64_t color) -> void {
  object_table().set_fog_param(true, static_cast<std::uint32_t>(color), number<float>(start), number<float>(end));
}

auto DxScript::ObjSprite2D_SetSourceRect(int id, ScriptValue const& rect) -> void {
  if (rect.length_as_array() != 4) return;
  auto at = [&](unsigned i) { return rect.index_as_array(i).as_real(); };
  Func_ObjSprite2D_SetSourceRect({id, at(0), at(1), at(2), at(3)});
}

auto DxScript::ObjSprite2D_SetDestRect(int id, ScriptValue const& rect) -> void {
  if (rect.length_as_array() != 4) return;
  auto at = [&](unsigned i) { return rect.index_as_array(i).as_real(); };
  Func_ObjSprite2D_SetDestRect({id, at(0), at(1), at(2), at(3)});
}

auto DxScript::ObjSpriteList2D_SetSourceRect(int id, ScriptValue const& rect) -> void {
  if (rect.length_as_array() != 4) return;
  auto at = [&](unsigned i) { return rect.index_as_array(i).as_real(); };
  Func_ObjSpriteList2D_SetSourceRect({id, at(0), at(1), at(2), at(3)});
}

auto DxScript::ObjSpriteList2D_SetDestRect(int id, ScriptValue const& rect) -> void {
  if (rect.length_as_array() != 4) return;
  auto at = [&](unsigned i) { return rect.index_as_array(i).as_real(); };
  Func_ObjSpriteList2D_SetDestRect({id, at(0), at(1), at(2), at(3)});
}

auto DxScript::ObjSprite3D_SetSourceRect(int id, ScriptValue const& rect) -> void {
  if (rect.length_as_array() != 4) return;
  auto at = [&](unsigned i) { return rect.index_as_array(i).as_real(); };
  Func_ObjSprite3D_SetSourceRect({id, at(0), at(1), at(2), at(3)});
}

auto DxScript::ObjSprite3D_SetDestRect(int id, ScriptValue const& rect) -> void {
  if (rect.length_as_array() != 4) return;
  auto at = [&](unsigned i) { return rect.index_as_array(i).as_real(); };
  Func_ObjSprite3D_SetDestRect({id, at(0), at(1), at(2), at(3)});
}

auto DxScript::ObjSprite3D_SetSourceDestRect(int id, ScriptValue const& rect) -> void {
  if (rect.length_as_array() != 4) return;
  auto at = [&](unsigned i) { return rect.index_as_array(i).as_real(); };
  Func_ObjSprite3D_SetSourceDestRect({id, at(0), at(1), at(2), at(3)});
}
}  // namespace engine::dx
