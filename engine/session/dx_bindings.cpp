module dnc.engine.session.dx;
import std;
import dnc.engine.core.utility;
import dnc.engine.assets.unicode;
import dnc.engine.core.math;
import dnc.engine.sim.world;
import dnc.engine.session.render_session;
import dnc.engine.session.render_types;
import dnc.engine.session.input;
import dnc.engine.platform;
import dnc.engine.audio.sound;
import dnc.engine.script.file;
import dnc.engine.script.vm;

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

ScriptValue property(
  VirtualMachine&      vm,
  dx::Objects&         objects,
  int                  id,
  ScriptValue const&   name,
  DxScript::PropertyOp op,
  ScriptValue const*   data = nullptr
) {
  if (!objects.Exists(id)) return op == DxScript::PropertyOp::fallback && data ? *data : ScriptValue{};
  auto& head  = objects.Props(id);
  auto& store = objects.properties_;
  auto  key   = property_key(vm, objects, name);
  if (op == DxScript::PropertyOp::erase) {
    store.erase({head, key});
    return {};
  }
  auto* found = store.locate(head, key, op == DxScript::PropertyOp::write);
  if (op == DxScript::PropertyOp::exists) return ScriptValue(vm.get_engine()->get_boolean_type(), bool(found));
  if (op == DxScript::PropertyOp::write && found && data) {
    *found = *data;
    return {};
  }
  return found ? *found : op == DxScript::PropertyOp::fallback && data ? *data : ScriptValue{};
}

void edit_sprite(Ports const& ports, dx::Objects& manager, int id, auto apply) {
  auto const slot = manager.Resolve(id);
  if (slot.kind() == engine::world::Kind::sprite) {
    auto sprite = manager.Row(slot);
    apply(sprite);
  } else if (auto* obj = dx_cast<Plane>(ports, manager.Legacy(id, slot)); obj && obj->ActorSprite()) {
    apply(*obj->ActorSprite());
  }
}
}  // namespace

float DxScript::Func_ObjRender_GetX(int id) { return render_component<Transform::position, &math::Vec3::x>(id); }

float DxScript::Func_ObjRender_GetY(int id) { return render_component<Transform::position, &math::Vec3::y>(id); }

float DxScript::Func_ObjRender_GetZ(int id) { return render_component<Transform::position, &math::Vec3::z>(id); }

float DxScript::Func_ObjRender_GetAngleX(int id) { return render_component<Transform::angle, &math::Vec3::x>(id); }

float DxScript::Func_ObjRender_GetAngleY(int id) { return render_component<Transform::angle, &math::Vec3::y>(id); }

float DxScript::Func_ObjRender_GetAngleZ(int id) { return render_component<Transform::angle, &math::Vec3::z>(id); }

float DxScript::Func_ObjRender_GetScaleX(int id) { return render_component<Transform::scale, &math::Vec3::x>(id); }

float DxScript::Func_ObjRender_GetScaleY(int id) { return render_component<Transform::scale, &math::Vec3::y>(id); }

float DxScript::Func_ObjRender_GetScaleZ(int id) { return render_component<Transform::scale, &math::Vec3::z>(id); }

void DxScript::clear_resources() {
  mapTexture_.clear();
  ++mapTextureVersion_;
  last_texture_path_ = nullptr;
  last_texture_key_  = {};
  texturePaths_.clear();
  mapMesh_.clear();

  for (auto& [path, player]: mapSoundPlayer_) {
    if (GetObjectManager() != nullptr) Objects().DeleteReservedSound(player);
    if (!player->Delete()) ++sound_failures_;
  }
  mapSoundPlayer_.clear();
}

Image DxScript::find_texture(std::wstring const& name) {
  Image res;
  if (auto it = mapTexture_.find(name); it != mapTexture_.end()) res = it->second;
  return res;
}

bool DxScript::Func_InstallFont(std::wstring const& path) {
  if (path.empty() || !ports_.fonts) return false;
  return ports_.fonts->AddFontFromFile(path);
}

bool DxScript::Func_LoadSound(std::wstring path) {
  if (path.empty()) return false;
  path = PathProperty::GetUnique(std::move(path));
  if (mapSoundPlayer_.contains(path)) return true;
  if (!ports_.sounds) return false;
  auto player = ports_.sounds->GetPlayer(path, true);
  if (player != nullptr) mapSoundPlayer_[path] = player;
  return player != nullptr;
}

void DxScript::Func_RemoveSound(std::wstring path) {
  if (path.empty()) return;
  auto it = mapSoundPlayer_.find(PathProperty::GetUnique(std::move(path)));
  if (it == mapSoundPlayer_.end()) return;
  if (GetObjectManager() != nullptr) Objects().DeleteReservedSound(it->second);
  if (!it->second->Delete()) ++sound_failures_;
  mapSoundPlayer_.erase(it);
}

void DxScript::Func_PlayBGM(PlayBGMArgs params) {
  auto& [path, loopStart, loopEnd] = params;
  if (path.empty()) return;
  auto it = mapSoundPlayer_.find(PathProperty::GetUnique(std::move(path)));
  if (it == mapSoundPlayer_.end()) return;
  auto player = it->second;
  if (!player->SetSoundDivision(0)) ++sound_failures_;

  SoundPlayer::PlayStyle style;
  style.SetLoopEnable(true);
  style.SetLoopStartTime(loopStart);
  style.SetLoopEndTime(loopEnd);
  Objects().ReserveSound(player, style);
}

void DxScript::Func_PlaySE(std::wstring path) {
  if (path.empty()) return;
  auto it = mapSoundPlayer_.find(PathProperty::GetUnique(std::move(path)));
  if (it == mapSoundPlayer_.end()) return;
  auto player = it->second;
  if (!player->SetSoundDivision(1)) ++sound_failures_;

  SoundPlayer::PlayStyle style;
  style.SetLoopEnable(false);
  Objects().ReserveSound(player, style);
}

void DxScript::Func_StopSound(std::wstring path) {
  if (path.empty()) return;
  auto it = mapSoundPlayer_.find(PathProperty::GetUnique(std::move(path)));
  if (it == mapSoundPlayer_.end()) return;
  auto player = it->second;
  Objects().DeleteReservedSound(player);
  if (!player->Stop()) ++sound_failures_;
}

double DxScript::Func_GetKeyState(int key) { return ports_.services.input ? ports_.services.input->key(key) : 0; }

double DxScript::Func_GetMouseX() {
  auto* graphics = ports_.graphics;
  if (!graphics) return 0;
  double res = graphics->GetMousePosition().x;
  return res;
}

double DxScript::Func_GetMouseY() {
  auto* graphics = ports_.graphics;
  if (!graphics) return 0;
  double res = graphics->GetMousePosition().y;
  return res;
}

double DxScript::Func_GetMouseMoveZ() {
  auto* input = ports_.services.input;
  return input && input->state ? input->motion(static_cast<double>(input->state->mouse_motion().wheel)) : 0;
}

double DxScript::Func_GetMouseState(double button) {
  return ports_.services.input ? ports_.services.input->button(number<int>(button)) : 0;
}

double DxScript::Func_GetVirtualKeyState(double key) {
  double res   = 0;
  auto*  input = ports_.keys;
  if (input != nullptr) {
    int id = number<int>(key);
    res    = input->GetVirtualKeyState(id);
  }
  return res;
}

void DxScript::Func_SetVirtualKeyState(double key, double input_state) {
  auto* input = ports_.keys;
  if (input != nullptr) {
    int  id    = number<int>(key);
    int  state = number<int>(input_state);
    auto vkey  = input->GetVirtualKey(id);
    if (vkey != nullptr) { vkey->SetKeyState(state); }
  }
}

int DxScript::Func_GetScreenWidth() {
  auto* graphics = ports_.graphics;
  if (!graphics) return 0;
  int res = graphics->GetScreenWidth();
  return res;
}

int DxScript::Func_GetScreenHeight() {
  auto* graphics = ports_.graphics;
  if (!graphics) return 0;
  int res = graphics->GetScreenHeight();
  return res;
}

bool DxScript::Func_LoadTexture(std::wstring path) {
  if (path.empty()) return false;
  path = PathProperty::GetUnique(std::move(path));
  if (mapTexture_.contains(path)) return true;
  Image texture = dx_texture(ports_, {});
  if (!texture->CreateFromFile(path)) return false;
  mapTexture_[path] = texture;
  ++mapTextureVersion_;
  return true;
}

bool DxScript::Func_LoadTextureInLoadThread(std::wstring path) {
  if (path.empty()) return false;
  path = PathProperty::GetUnique(std::move(path));
  if (mapTexture_.contains(path)) return true;
  Image texture = dx_texture(ports_, {});
  if (texture->CreateFromFileInLoadThread(path)) {
    mapTexture_[path] = texture;
    ++mapTextureVersion_;
  }
  return true;
}

void DxScript::Func_RemoveTexture(std::wstring path) {
  if (path.empty()) return;
  path = PathProperty::GetUnique(std::move(path));
  if (mapTexture_.erase(path)) ++mapTextureVersion_;
}

double DxScript::Func_GetTextureWidth(std::wstring path) {
  if (path.empty() || !ports_.textures) return 0;
  auto data = ports_.textures->GetTextureData(PathProperty::GetUnique(std::move(path)));
  return data != nullptr ? data->GetImageInfo().Width : 0;
}

double DxScript::Func_GetTextureHeight(std::wstring path) {
  if (path.empty() || !ports_.textures) return 0;
  auto data = ports_.textures->GetTextureData(PathProperty::GetUnique(std::move(path)));
  return data != nullptr ? data->GetImageInfo().Height : 0;
}

void DxScript::Func_SetFogEnable(bool bEnable) { Objects().SetFogParam(bEnable, 0, 0, 0); }

void DxScript::Func_SetFogParam(double start, double end, int r, int g, int b) {
  std::uint32_t color = argb(255, r, g, b);
  Objects().SetFogParam(true, color, number<float>(start), number<float>(end));
}

bool DxScript::Func_CreateRenderTarget(std::wstring const& name) {
  bool res = true;

  if (mapTexture_.find(name) == mapTexture_.end()) {
    Image texture = dx_texture(ports_, {});
    res           = texture->CreateRenderTarget(name);
    if (res) {
      mapTexture_[name] = texture;
      ++mapTextureVersion_;
    }
  }
  return res;
}

void DxScript::Func_SetRenderTarget(std::wstring const& name) {
  if (!ports_.graphics || !ports_.textures) return;
  auto* textureManager = ports_.textures;

  Image texture = find_texture(name);
  if (texture == nullptr) texture = textureManager->GetTexture(name);
  if (texture == nullptr) return;

  auto* graphics = ports_.graphics;
  Image current  = graphics->GetRenderTarget();
  if (!graphics->rendering()) return;
  graphics->SetRenderTarget(texture);
  graphics->ClearRenderTarget();
  graphics->SetRenderTarget(current);
}

std::wstring DxScript::Func_GetTransitionRenderTargetName() {
  std::wstring res = L"__RENDERTARGET_TRANSITION__";
  return res;
}

void DxScript::Func_SaveRenderedTextureA1(SaveRenderedTextureA1Args params) {
  auto& [nameTexture, path] = params;
  if (path.empty()) return;
  path = PathProperty::GetUnique(path);

  if (!ports_.graphics || !ports_.textures) return;
  auto* textureManager = ports_.textures;
  auto* graphics       = ports_.graphics;

  Image texture = find_texture(nameTexture);
  if (texture == nullptr) texture = textureManager->GetTexture(nameTexture);

  if (texture != nullptr) {
    std::wstring dir = PathProperty::GetFileDirectory(path);
    if (!dx_directory(ports_, dir)) return;

    RECT rect = {0, 0, graphics->GetScreenWidth(), graphics->GetScreenHeight()};
    ports_.graphics->save_surface(dx_pointer(ports_, texture), path, &rect);
  }
}

void DxScript::Func_SaveRenderedTextureA2(SaveRenderedTextureA2Args params) {
  auto& [nameTexture, path, rcLeft, rcTop, rcRight, rcBottom] = params;
  if (path.empty()) return;
  path = PathProperty::GetUnique(path);

  if (!ports_.graphics || !ports_.textures) return;
  auto* textureManager = ports_.textures;
  auto* graphics       = ports_.graphics;

  Image texture = find_texture(nameTexture);
  if (texture == nullptr) texture = textureManager->GetTexture(nameTexture);
  if (texture != nullptr) {
    std::wstring dir = PathProperty::GetFileDirectory(path);
    if (!dx_directory(ports_, dir)) return;

    RECT rect = {rcLeft, rcTop, rcRight, rcBottom};
    graphics->save_surface(dx_pointer(ports_, texture), path, &rect);
  }
}

bool DxScript::Func_IsPixelShaderSupported(IsPixelShaderSupportedArgs params) {
  auto& [major_version, minor_version] = params;
  int major                            = number<int>(major_version + 0.5);
  int minor                            = number<int>(minor_version + 0.5);

  auto* graphics = ports_.graphics;
  if (!graphics) return false;
  bool res = graphics->IsPixelShaderSupported(major, minor);
  return res;
}

void DxScript::Func_SetShader(SetShaderArgs params) {
  auto& [id, min, max] = params;
  if (!Objects().Renderable(id)) return;

  ShaderRef shader = Objects().ShaderAt(id);

  auto objectManager = GetObjectManager();
  objectManager->SetShader(shader, min, max);
}

void DxScript::Func_SetShaderI(int id, double first, double last) {
  if (!Objects().Renderable(id)) return;

  ShaderRef shader = Objects().ShaderAt(id);

  int size = Objects().GetRenderBucketCapacity();
  int min  = number<int>(first + 0.5);
  int max  = number<int>(last + 0.5);

  double priMin = static_cast<double>(min) / std::max(1, size - 1);
  double priMax = static_cast<double>(max) / std::max(1, size - 1);

  auto objectManager = GetObjectManager();
  objectManager->SetShader(shader, priMin, priMax);
}

void DxScript::Func_ResetShader(double min, double max) {
  ShaderRef shader = nullptr;

  auto objectManager = GetObjectManager();
  objectManager->SetShader(shader, min, max);
}

void DxScript::Func_ResetShaderI(double first, double last) {
  ShaderRef shader = nullptr;

  int size = Objects().GetRenderBucketCapacity();
  int min  = number<int>(first + 0.5);
  int max  = number<int>(last + 0.5);

  double priMin = static_cast<double>(min) / std::max(1, size - 1);
  double priMax = static_cast<double>(max) / std::max(1, size - 1);

  auto objectManager = GetObjectManager();
  objectManager->SetShader(shader, priMin, priMax);
}

void DxScript::Func_SetCameraFocusX(double setting) {
  if (!ports_.services.camera) return;
  float x                        = number<float>(setting);
  ports_.services.camera->pos_.x = x;
}

void DxScript::Func_SetCameraFocusY(double setting) {
  if (!ports_.services.camera) return;
  float y                        = number<float>(setting);
  ports_.services.camera->pos_.y = y;
}

void DxScript::Func_SetCameraFocusZ(double setting) {
  if (!ports_.services.camera) return;
  float z                        = number<float>(setting);
  ports_.services.camera->pos_.z = z;
}

void DxScript::Func_SetCameraFocusXYZ(SetCameraFocusXYZArgs params) {
  if (!ports_.services.camera) return;
  auto& [x, y, z]                = params;
  ports_.services.camera->pos_.x = x;
  ports_.services.camera->pos_.y = y;
  ports_.services.camera->pos_.z = z;
}

void DxScript::Func_SetCameraRadius(double setting) {
  if (!ports_.services.camera) return;
  float r                         = number<float>(setting);
  ports_.services.camera->radius_ = r;
}

void DxScript::Func_SetCameraAzimuthAngle(double setting) {
  if (!ports_.services.camera) return;
  float angle                           = number<float>(setting);
  ports_.services.camera->angleAzimuth_ = angle;
}

void DxScript::Func_SetCameraElevationAngle(double setting) {
  if (!ports_.services.camera) return;
  float angle                             = number<float>(setting);
  ports_.services.camera->angleElevation_ = angle;
}

void DxScript::Func_SetCameraYaw(double setting) {
  if (!ports_.services.camera) return;
  float angle                  = number<float>(setting);
  ports_.services.camera->yaw_ = angle;
}

void DxScript::Func_SetCameraPitch(double setting) {
  if (!ports_.services.camera) return;
  float angle                    = number<float>(setting);
  ports_.services.camera->pitch_ = angle;
}

void DxScript::Func_SetCameraRoll(double setting) {
  if (!ports_.services.camera) return;
  float angle                   = number<float>(setting);
  ports_.services.camera->roll_ = angle;
}

double DxScript::Func_GetCameraX() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->position().x;
  return res;
}

double DxScript::Func_GetCameraY() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->position().y;
  return res;
}

double DxScript::Func_GetCameraZ() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->position().z;
  return res;
}

double DxScript::Func_GetCameraFocusX() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->pos_.x;
  return res;
}

double DxScript::Func_GetCameraFocusY() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->pos_.y;
  return res;
}

double DxScript::Func_GetCameraFocusZ() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->pos_.z;
  return res;
}

double DxScript::Func_GetCameraRadius() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->radius_;
  return res;
}

double DxScript::Func_GetCameraAzimuthAngle() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->angleAzimuth_;
  return res;
}

double DxScript::Func_GetCameraElevationAngle() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->angleElevation_;
  return res;
}

double DxScript::Func_GetCameraYaw() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->yaw_;
  return res;
}

double DxScript::Func_GetCameraPitch() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->pitch_;
  return res;
}

double DxScript::Func_GetCameraRoll() {
  if (!ports_.services.camera) return 0;
  double res = ports_.services.camera->roll_;
  return res;
}

void DxScript::Func_SetCameraPerspectiveClip(double clipNear, double clipFar) {
  if (!ports_.services.camera || !ports_.services.graphics) return;
  int width  = ports_.services.graphics->width;
  int height = ports_.services.graphics->height;

  if (width <= 0 || height <= 0 || clipFar == clipNear) return;
  ports_.services.camera->set_projection(
    number<float>(width), number<float>(height), number<float>(clipNear), number<float>(clipFar)
  );
}

void DxScript::Func_Set2DCameraFocusX(double setting) {
  if (!ports_.services.camera2d) return;
  float x                          = number<float>(setting);
  ports_.services.camera2d->pos_.x = x;
}

void DxScript::Func_Set2DCameraFocusY(double setting) {
  if (!ports_.services.camera2d) return;
  float y                          = number<float>(setting);
  ports_.services.camera2d->pos_.y = y;
}

void DxScript::Func_Set2DCameraAngleZ(double setting) {
  if (!ports_.services.camera2d) return;
  float angle                       = number<float>(setting);
  ports_.services.camera2d->angleZ_ = angle;
}

void DxScript::Func_Set2DCameraRatio(double setting) {
  if (!ports_.services.camera2d) return;
  float ratio                       = number<float>(setting);
  ports_.services.camera2d->ratioX_ = ports_.services.camera2d->ratioY_ = ratio;
}

void DxScript::Func_Set2DCameraRatioX(double setting) {
  if (!ports_.services.camera2d) return;
  float ratio                       = number<float>(setting);
  ports_.services.camera2d->ratioX_ = ratio;
}

void DxScript::Func_Set2DCameraRatioY(double setting) {
  if (!ports_.services.camera2d) return;
  float ratio                       = number<float>(setting);
  ports_.services.camera2d->ratioY_ = ratio;
}

void DxScript::Func_Reset2DCamera() {
  if (ports_.graphics) ports_.graphics->GetCamera2D()->Reset();
}

double DxScript::Func_Get2DCameraX() {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->pos_.x;
  return res;
}

double DxScript::Func_Get2DCameraY() {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->pos_.y;
  return res;
}

double DxScript::Func_Get2DCameraAngleZ() {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->angleZ_;
  return res;
}

double DxScript::Func_Get2DCameraRatio() {
  if (!ports_.services.camera2d) return 0;
  double res = std::max(ports_.services.camera2d->ratioX_, ports_.services.camera2d->ratioY_);
  return res;
}

double DxScript::Func_Get2DCameraRatioX() {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->ratioX_;
  return res;
}

double DxScript::Func_Get2DCameraRatioY() {
  if (!ports_.services.camera2d) return 0;
  double res = ports_.services.camera2d->ratioY_;
  return res;
}

double DxScript::Func_GetObjectDistance(int id1, int id2) {
  math::Vec3 p1{};
  if (!Objects().Position(id1, p1)) return -1.0;

  math::Vec3 p2{};
  if (!Objects().Position(id2, p2)) return -1.0;

  int tx = number<int>(p1.x - p2.x);
  int ty = number<int>(p1.y - p2.y);
  int tz = number<int>(p1.z - p2.z);

  double res = std::sqrt(square(tx) + square(ty) + square(tz));
  return res;
}

std::vector<double> DxScript::Func_GetObject2dPosition(int id) {
  math::Vec3 pos{};
  if (!Objects().Position(id, pos)) {
    RaiseError(L"error invalid object");
    return {};
  }

  auto* graphics = ports_.graphics;
  if (!graphics) return {};
  auto camera = graphics->GetCamera();
  if (camera == nullptr) return {};

  math::Vec2          point = camera->TransformCoordinateTo2D(pos);
  std::vector<double> listRes;
  listRes.push_back(point.x);
  listRes.push_back(point.y);

  return listRes;
}

std::vector<double> DxScript::Func_Get2dPosition(double px, double py, double pz) {
  math::Vec3 pos(number<float>(px), number<float>(py), number<float>(pz));

  auto* graphics = ports_.graphics;
  if (!graphics) return {};
  auto camera = graphics->GetCamera();
  if (camera == nullptr) return {};
  math::Vec2          point = camera->TransformCoordinateTo2D(pos);
  std::vector<double> listRes;
  listRes.push_back(point.x);
  listRes.push_back(point.y);

  return listRes;
}

void DxScript::Func_Obj_Delete(int id) {
  if (!CheckRunInMainThread()) return;
  DeleteObject(id);
}

bool DxScript::Func_Obj_IsDeleted(int id) {
  auto& manager = Objects();
  return bool(!manager.Exists(id));
}

void DxScript::Func_Obj_SetVisible(int id, bool visible) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.visible[manager.Index(id)] = visible;
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].visible = visible;
  else if (auto* obj = manager.GetObjectPointer(id)) obj->bVisible_ = visible;
}

bool DxScript::Func_Obj_IsVisible(int id) {
  auto& manager = Objects();
  return bool(
    manager.Sprite(id) ? manager.sprites_.visible[manager.Index(id)]
    : manager.Body(id) ? manager.DrawData(id).flags[manager.Index(id)].visible
                       : manager.Exists(id) && manager.GetObjectPointer(id)->IsVisible()
  );
}

void DxScript::Func_Obj_SetRenderPriority(Obj_SetRenderPriorityArgs params) {
  auto& [id, priority] = params;
  auto& manager        = Objects();
  auto  pri            = std::clamp(priority, 0., 1.);
  if (manager.Sprite(id)) manager.sprites_.priority[manager.Index(id)] = pri;
  else if (manager.Body(id)) manager.DrawData(id).priority[manager.Index(id)] = pri;
  else if (auto* obj = manager.GetObjectPointer(id)) obj->SetRenderPriority(pri);
}

void DxScript::Func_Obj_SetRenderPriorityI(Obj_SetRenderPriorityIArgs params) {
  auto& [id, priority] = params;
  auto& manager        = Objects();
  auto  pri =
    std::clamp(double(number<int>(priority + .5)) / std::max(1, manager.GetRenderBucketCapacity() - 1), 0., 1.);
  if (manager.Sprite(id)) manager.sprites_.priority[manager.Index(id)] = pri;
  else if (manager.Body(id)) manager.DrawData(id).priority[manager.Index(id)] = pri;
  else if (auto* obj = manager.GetObjectPointer(id)) obj->SetRenderPriority(pri);
}

double DxScript::Func_Obj_GetRenderPriority(int id) {
  auto& manager = Objects();
  auto  pri     = manager.Sprite(id) ? manager.sprites_.priority[manager.Index(id)]
                : manager.Body(id)   ? manager.DrawData(id).priority[manager.Index(id)]
                : manager.Exists(id) ? manager.GetObjectPointer(id)->GetRenderPriority()
                                     : 0.;
  return double(pri);
}

double DxScript::Func_Obj_GetRenderPriorityI(int id) {
  auto& manager = Objects();
  auto  pri     = manager.Sprite(id) ? manager.sprites_.priority[manager.Index(id)]
                : manager.Body(id)   ? manager.DrawData(id).priority[manager.Index(id)]
                : manager.Exists(id) ? manager.GetObjectPointer(id)->GetRenderPriority()
                                     : 0.;
  return double(number<int>(pri * (manager.GetRenderBucketCapacity() - 1) + .5));
}

ScriptValue DxScript::Func_Obj_GetValue(VirtualMachine& vm, int id, ScriptValue const& key) {
  return property(vm, Objects(), id, key, PropertyOp::read);
}

ScriptValue DxScript::Func_Obj_GetValueD(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data) {
  return property(vm, Objects(), id, key, PropertyOp::fallback, &data);
}

void DxScript::Func_Obj_SetValue(VirtualMachine& vm, int id, ScriptValue const& key, ScriptValue const& data) {
  property(vm, Objects(), id, key, PropertyOp::write, &data);
}

void DxScript::Func_Obj_DeleteValue(VirtualMachine& vm, int id, ScriptValue const& key) {
  property(vm, Objects(), id, key, PropertyOp::erase);
}

ScriptValue DxScript::Func_Obj_IsValueExists(VirtualMachine& vm, int id, ScriptValue const& key) {
  return property(vm, Objects(), id, key, PropertyOp::exists);
}

double DxScript::Func_Obj_GetType(int id) {
  auto& manager = Objects();
  return double(
    manager.Sprite(id)   ? OBJ_SPRITE_2D
    : manager.Shot(id)   ? manager.shot_type(id)
    : manager.Body(id)   ? manager.item_code
    : manager.Exists(id) ? manager.GetObjectPointer(id)->GetObjectType()
                         : OBJ_INVALID
  );
}

void DxScript::Func_ObjRender_SetX(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)].x = number<float>(setting);
  else if (manager.Body(id)) manager.BodyAxis(id, false, setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetX(setting); }
}

void DxScript::Func_ObjRender_SetY(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)].y = number<float>(setting);
  else if (manager.Body(id)) manager.BodyAxis(id, true, setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetY(setting); }
}

void DxScript::Func_ObjRender_SetZ(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)].z = number<float>(setting);
  else if (manager.Body(id)) manager.DrawData(id).z[manager.Index(id)] = number<float>(setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetZ(setting); }
}

void DxScript::Func_ObjRender_SetPosition(int id, double x, double y, double z) {
  auto& manager = Objects();
  if (manager.Sprite(id))
    manager.sprites_.position[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (manager.Body(id)) {
    auto i = manager.Index(id);
    manager.BodyAxis(id, false, x);
    manager.BodyAxis(id, true, y);
    manager.DrawData(id).z[i] = number<float>(z);
  } else if (auto* obj = manager.RenderAt(id)) {
    obj->SetX(x);
    obj->SetY(y);
    obj->SetZ(z);
  }
}

void DxScript::Func_ObjRender_SetAngleX(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)].x = number<float>(setting);
  else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)].x = number<float>(setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetAngleX(setting); }
}

void DxScript::Func_ObjRender_SetAngleY(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)].y = number<float>(setting);
  else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)].y = number<float>(setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetAngleY(setting); }
}

void DxScript::Func_ObjRender_SetAngleZ(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)].z = number<float>(setting);
  else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)].z = number<float>(setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetAngleZ(setting); }
}

void DxScript::Func_ObjRender_SetAngleXYZ(int id, double x, double y, double z) {
  auto& manager = Objects();
  if (manager.Sprite(id))
    manager.sprites_.angle[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (manager.Body(id))
    manager.DrawData(id).angle[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (auto* obj = manager.RenderAt(id)) {
    obj->SetAngleX(x);
    obj->SetAngleY(y);
    obj->SetAngleZ(z);
  }
}

void DxScript::Func_ObjRender_SetScaleX(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)].x = number<float>(setting);
  else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)].x = number<float>(setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetScaleX(setting); }
}

void DxScript::Func_ObjRender_SetScaleY(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)].y = number<float>(setting);
  else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)].y = number<float>(setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetScaleY(setting); }
}

void DxScript::Func_ObjRender_SetScaleZ(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)].z = number<float>(setting);
  else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)].z = number<float>(setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetScaleZ(setting); }
}

void DxScript::Func_ObjRender_SetScaleXYZ(int id, double x, double y, double z) {
  auto& manager = Objects();
  if (manager.Sprite(id))
    manager.sprites_.scale[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (manager.Body(id))
    manager.DrawData(id).scale[manager.Index(id)] = math::Vec3(number<float>(x), number<float>(y), number<float>(z));
  else if (auto* obj = manager.RenderAt(id)) {
    obj->SetScaleX(x);
    obj->SetScaleY(y);
    obj->SetScaleZ(z);
  }
}

void DxScript::Func_ObjRender_SetColor(ObjRender_SetColorArgs params) {
  auto& [id, red, green, blue] = params;
  auto&      manager           = Objects();
  auto const slot              = manager.Resolve(id);
  if (slot.kind() == engine::world::Kind::sprite) manager.Row(slot).SetColor(red, green, blue);
  else if (slot.body()) {
    std::uint32_t v         = manager.BodyColor(slot);
    manager.BodyColor(slot) = session::set_color_b(session::set_color_g(session::set_color_r(v, red), green), blue);
  } else if (auto* render = manager.RenderAt(id)) render->SetColor(red, green, blue);
}

void DxScript::Func_ObjRender_SetColorHSV(ObjRender_SetColorHSVArgs params) {
  auto& [id, hue, saturation, brightness] = params;
  std::uint32_t color                     = 0xffffffffu;
  color                                   = session::hsv(color, {hue, saturation, brightness});
  Func_ObjRender_SetColor({id, session::get_color_r(color), session::get_color_g(color), session::get_color_b(color)});
}

void DxScript::Func_ObjRender_SetAlpha(ObjRender_SetAlphaArgs params) {
  auto& [id, alpha]  = params;
  auto&      manager = Objects();
  auto const slot    = manager.Resolve(id);
  if (slot.kind() == engine::world::Kind::sprite) manager.Row(slot).SetAlpha(alpha);
  else if (slot.body()) manager.BodyAlpha(slot, alpha);
  else if (auto* render = manager.RenderAt(id)) render->SetAlpha(alpha);
}

void DxScript::Func_ObjRender_SetBlendType(ObjRender_SetBlendTypeArgs params) {
  auto& [id, blend]  = params;
  auto&      manager = Objects();
  auto const slot    = manager.Resolve(id);
  if (slot.kind() == engine::world::Kind::sprite) manager.sprites_.blend[slot.row] = blend;
  else if (slot.body()) manager.DrawData(slot).blend[slot.row] = blend;
  else if (auto* render = manager.RenderAt(id)) render->typeBlend_ = blend;
}

void DxScript::Func_ObjRender_SetZWrite(int id, bool setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].z_write = setting;
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].z_write = setting;
  else if (auto* render = manager.RenderAt(id)) render->bZWrite_ = setting;
}

void DxScript::Func_ObjRender_SetZTest(int id, bool setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].z_test = setting;
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].z_test = setting;
  else if (auto* render = manager.RenderAt(id)) render->bZTest_ = setting;
}

void DxScript::Func_ObjRender_SetFogEnable(int id, bool setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].fog = setting;
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].fog = setting;
  else if (auto* render = manager.RenderAt(id)) render->bFogEnable_ = setting;
}

void DxScript::Func_ObjRender_SetCullingMode(int id, bool setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].cull = number<int>(setting);
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].cull = number<int>(setting);
  else if (auto* render = manager.RenderAt(id)) render->modeCulling_ = number<int>(setting);
}

void DxScript::Func_ObjRender_SetRalativeObject(ObjRender_SetRalativeObjectArgs const& params) {
  auto& [id, idRelative, nameBone] = params;
  auto* obj                        = dx_cast<DxScriptRenderObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->SetRelativeObject(idRelative, nameBone);
}

void DxScript::Func_ObjRender_SetPermitCamera(int id, bool bEnable) {
  auto* obj2D   = dx_cast<DxScriptPrimitiveObject2D>(ports_, GetObjectPointer(id));
  auto* objText = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (Objects().Sprite(id)) Objects().sprites_.camera[Objects().Row(id).row] = bEnable;
  else if (obj2D != nullptr) obj2D->SetPermitCamera(bEnable);
  else if (objText != nullptr) objText->SetPermitCamera(bEnable);
}

double DxScript::Func_ObjRender_GetBlendType(int id) {
  auto& manager = Objects();
  auto* obj     = manager.Sprite(id) ? nullptr : manager.GetObjectPointer(id);
  return double(
    manager.Sprite(id)         ? manager.sprites_.blend[manager.Index(id)]
    : manager.Body(id)         ? manager.DrawData(id).blend[manager.Index(id)]
    : obj && obj->RenderPart() ? obj->RenderPart()->GetBlendType()
                               : 0
  );
}

int DxScript::Func_ObjShader_Create() {
  if (!CheckRunInMainThread()) return ID_INVALID;
  std::shared_ptr<DxScriptShaderObject> obj = dx_create<DxScriptShaderObject>(ports_);

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->requiresTick_ = false;
    obj->Initialize();
    obj->manager_ = std::addressof(Objects());
    id            = AddObject(obj);
  }
  return id;
}

bool DxScript::Func_ObjShader_SetShaderF(int id, std::wstring path) {
  if (path.empty()) return false;
  if (!ports_.shaders || !Objects().Renderable(id)) return false;

  bool res = false;
  path     = PathProperty::GetUnique(path);
  {
    ShaderRef shader = dx_shader(ports_);
    if (shader == nullptr) return false;
    res = shader->CreateFromFile(path);
    Objects().SetObjectShader(id, shader);

    if (!res) {
      std::wstring error = ports_.shaders->GetLastError();
      {
        RaiseError(error);
        return {};
      }
    }
  }
  return res;
}

bool DxScript::Func_ObjShader_SetShaderO(int id1, int id2) {
  if (!Objects().Renderable(id1)) return false;

  ShaderRef shader = Objects().ShaderAt(id2);
  if (shader == nullptr) return false;
  Objects().SetObjectShader(id1, shader);
  return true;
}

void DxScript::Func_ObjShader_ResetShader(int id) {
  if (!Objects().Renderable(id)) return;
  Objects().SetObjectShader(id, nullptr);
}

void DxScript::Func_ObjShader_SetTechnique(int id, std::wstring const& technique) {
  ShaderRef shader = Objects().ShaderAt(id);
  if (shader == nullptr) return;

  std::string aPath = to_mbcs(technique);
  shader->SetTechnique(aPath);
}

void DxScript::Func_ObjShader_SetMatrix(int id, std::wstring const& parameter, ScriptValue const& matrix_arg) {
  ShaderRef shader = Objects().ShaderAt(id);
  if (shader == nullptr) return;

  std::string         name    = to_mbcs(parameter);
  auto const&         sMatrix = matrix_arg;
  TypeData::type_kind kind    = sMatrix.get_type() ? sMatrix.get_type()->get_kind() : TypeData::tk_real;
  if (kind != TypeData::tk_array) return;
  auto arrayLength = sMatrix.length_as_array();
  if (arrayLength != 16) return;

  math::Mat4 matrix{};
  for (int iRow = 0; iRow < 4; iRow++) {
    for (int iCol = 0; iCol < 4; iCol++) {
      int         index      = iRow * 4 + iCol;
      ScriptValue arrayValue = sMatrix.index_as_array(index);
      float       fValue     = number<float>(arrayValue.as_real());
      matrix.m[iRow][iCol]   = fValue;
    }
  }
  shader->SetMatrix(name, matrix);
}

void DxScript::Func_ObjShader_SetMatrixArray(int id, std::wstring const& parameter, ScriptValue const& matrices) {
  ShaderRef shader = Objects().ShaderAt(id);
  if (shader == nullptr) return;

  std::string         name  = to_mbcs(parameter);
  auto const&         array = matrices;
  TypeData::type_kind kind  = array.get_type() ? array.get_type()->get_kind() : TypeData::tk_real;
  if (kind != TypeData::tk_array) return;

  auto                    dataLength = array.length_as_array();
  std::vector<math::Mat4> listMatrix;
  listMatrix.reserve(dataLength);
  for (unsigned iArray = 0; iArray < dataLength; iArray++) {
    ScriptValue sMatrix = array.index_as_array(iArray);
    if (!sMatrix.get_type() || sMatrix.get_type()->get_kind() != TypeData::tk_array) return;
    auto arrayLength = sMatrix.length_as_array();
    if (arrayLength != 16) return;

    math::Mat4 matrix{};
    for (int iRow = 0; iRow < 4; iRow++) {
      for (int iCol = 0; iCol < 4; iCol++) {
        int         index      = iRow * 4 + iCol;
        ScriptValue arrayValue = sMatrix.index_as_array(index);
        float       fValue     = number<float>(arrayValue.as_real());
        matrix.m[iRow][iCol]   = fValue;
      }
    }
    listMatrix.push_back(matrix);
  }
  shader->SetMatrixArray(std::move(name), std::move(listMatrix));
}

void DxScript::Func_ObjShader_SetVector(ObjShader_SetVectorArgs const& params) {
  auto& [id, parameter, x, y, z, w] = params;
  ShaderRef shader                  = Objects().ShaderAt(id);
  if (shader == nullptr) return;

  std::string name = to_mbcs(parameter);
  math::Vec4  vect4;
  vect4.x = number<float>(x);
  vect4.y = number<float>(y);
  vect4.z = number<float>(z);
  vect4.w = number<float>(w);
  shader->SetVector(name, vect4);
}

void DxScript::Func_ObjShader_SetFloat(int id, std::wstring const& parameter, float vValue) {
  ShaderRef shader = Objects().ShaderAt(id);
  if (shader == nullptr) return;

  std::string name = to_mbcs(parameter);
  shader->SetFloat(name, vValue);
}

void DxScript::Func_ObjShader_SetFloatArray(int id, std::wstring const& parameter, ScriptValue const& values) {
  ShaderRef shader = Objects().ShaderAt(id);
  if (shader == nullptr) return;

  std::string         name  = to_mbcs(parameter);
  auto const&         array = values;
  TypeData::type_kind kind  = array.get_type() ? array.get_type()->get_kind() : TypeData::tk_real;
  if (kind != TypeData::tk_array) return;

  auto               dataLength = array.length_as_array();
  std::vector<float> listFloat;
  listFloat.reserve(dataLength);
  for (unsigned iArray = 0; iArray < dataLength; iArray++) {
    ScriptValue aValue = array.index_as_array(iArray);
    float       fValue = number<float>(aValue.as_real());
    listFloat.push_back(fValue);
  }
  shader->SetFloatArray(std::move(name), std::move(listFloat));
}

void DxScript::Func_ObjShader_SetTexture(ObjShader_SetTextureArgs params) {
  auto& [id, parameter, path] = params;
  ShaderRef shader            = Objects().ShaderAt(id);
  if (shader == nullptr) return;

  std::string name = to_mbcs(parameter);
  if (path.empty()) {
    shader->SetTexture(name, {});
    return;
  }
  path = PathProperty::GetUnique(path);

  if (auto it = mapTexture_.find(path); it != mapTexture_.end()) {
    shader->SetTexture(name, it->second);
  } else {
    Image texture = dx_texture(ports_, {});
    texture->CreateFromFile(path);
    shader->SetTexture(name, texture);
  }
}

int DxScript::Func_ObjPrimitive_Create(int type) {
  if (!CheckRunInMainThread()) return ID_INVALID;
  std::shared_ptr<DxScriptPrimitiveObject> obj;
  auto                                     create = [&]<class Object>() { obj = dx_create<Object>(ports_); };
  if (type == OBJ_PRIMITIVE_2D) {
    create.template operator()<DxScriptPrimitiveObject2D>();
  } else if (type == OBJ_SPRITE_2D) {
    return Objects().AddSprite(GetScriptID());
  } else if (type == OBJ_SPRITE_LIST_2D) {
    create.template operator()<DxScriptSpriteListObject2D>();
  } else if (type == OBJ_PRIMITIVE_3D) {
    obj = dx_create<DxScriptPrimitiveObject3D>(ports_);
  } else if (type == OBJ_SPRITE_3D) {
    obj = dx_create<DxScriptSpriteObject3D>(ports_);
  } else if (type == OBJ_TRAJECTORY_3D) {
    obj = dx_create<DxScriptTrajectoryObject3D>(ports_);
  }

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->requiresTick_ = type == OBJ_TRAJECTORY_3D;
    obj->Initialize();
    obj->manager_ = std::addressof(Objects());
    id            = AddObject(obj);
  }
  return id;
}

void DxScript::Func_ObjPrimitive_SetPrimitiveType(ObjPrimitive_SetPrimitiveTypeArgs params) {
  auto& [id, primitive] = params;
  auto& manager         = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetPrimitiveType(primitive); });
}

void DxScript::Func_ObjPrimitive_SetVertexCount(ObjPrimitive_SetVertexCountArgs params) {
  auto& [id, count] = params;
  if (count < 0 || count > std::numeric_limits<int>::max() / static_cast<int>(sizeof(session::TransformedVertex)))
    return;
  auto& manager = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetVertexCount(count); });
}

void DxScript::Func_ObjPrimitive_SetTexture(int id, ScriptValue const& path) {
  auto&      manager = Objects();
  auto const slot    = manager.Resolve(id);
  if (slot.kind() == world::Kind::vacant || !ports_.services.textures || !ports_.textures) return;
  auto const token  = manager.world_.current(id);
  bool const sprite = slot.kind() == engine::world::Kind::sprite;
  auto*      base   = manager.Legacy(id, slot);
  auto*      prim   = base ? base->PrimPart() : nullptr;
  if (!sprite && !prim) return;
  auto assign = [&](std::shared_ptr<TextureData> data) {
    if (!manager.world_.valid(id, token)) return;
    if (sprite) manager.Row(manager.Resolve(id)).SetTextureData(std::move(data));
    else prim->SetTexture(dx_texture(ports_, std::move(data)));
  };
  auto const   text = path.points();
  std::wstring raw;
  if (text.empty()) {
    raw = path.as_string();
    if (raw.empty()) {
      assign(sprite ? ports_.services.textures->missing : std::shared_ptr<TextureData>{});
      return;
    }
  }
  auto&      mgr     = *ports_.textures;
  auto const version = mgr.Version();
  auto       cached  = [&](TexturePathEntry const& entry) -> bool {
    if (entry.script_version != mapTextureVersion_ || entry.manager_version != version) return false;
    auto data = entry.cached.lock();
    if (!data) return false;
    assign(std::move(data));
    return true;
  };
  auto*& last = last_texture_path_;
  if (last && (last_texture_key_.shares(path) || last_texture_key_.points() == path.points()) && cached(*last)) return;

  auto& paths = texturePaths_;
  auto  it    = paths.find(text);

  if (text.empty() || it == paths.end()) {
    if (paths.size() >= kMaxTexturePathCache) {
      last = nullptr;
      paths.clear();
    }
    it = paths
           .insert_or_assign(
             std::u32string(text), TexturePathEntry{text.empty() ? std::move(raw) : path.as_string(), {}, {}, {}, {}}
           )
           .first;
  }
  auto& entry       = it->second;
  last              = text.empty() ? nullptr : &entry;
  last_texture_key_ = last ? path : ScriptValue{};
  if (cached(entry)) return;

  auto& textures = mapTexture_;
  auto  found    = textures.find(entry.raw);
  if (found == textures.end()) {
    if (entry.canonical.empty()) entry.canonical = PathProperty::GetUnique(entry.raw);
    found = textures.find(entry.canonical);
  }
  auto data            = found != textures.end() ? found->second->SharedData() : mgr.AcquireCanonical(entry.canonical);
  entry.cached         = data;
  entry.script_version = mapTextureVersion_;

  entry.manager_version = version;
  if (sprite && !data) data = ports_.services.textures->missing;
  assign(std::move(data));
}

int DxScript::Func_ObjPrimitive_GetVertexCount(int id) {
  auto& manager = Objects();
  int   count{};
  manager.Primitive(id, [&](auto* obj) { count = obj->GetVertexCount(); });
  return count;
}

void DxScript::Func_ObjPrimitive_SetVertexPosition(ObjPrimitive_SetVertexPositionArgs params) {
  auto& [id, index, x, y, z] = params;
  auto& manager              = Objects();
  manager.Primitive(id, [&](auto* obj) {
    obj->SetVertexPosition(index, number<float>(x), number<float>(y), number<float>(z));
  });
}

void DxScript::Func_ObjPrimitive_SetVertexUV(ObjPrimitive_SetVertexUVArgs params) {
  auto& [id, index, u, v] = params;
  auto& manager           = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetVertexUV(index, number<float>(u), number<float>(v)); });
}

void DxScript::Func_ObjPrimitive_SetVertexUVT(ObjPrimitive_SetVertexUVTArgs params) {
  auto& [id, index, u, v] = params;
  auto& manager           = Objects();
  manager.Primitive(id, [&](auto* obj) {
    auto t = obj->GetTexture();
    if (t != nullptr && t->GetWidth() > 0 && t->GetHeight() > 0)
      obj->SetVertexUV(index, number<float>(u / t->GetWidth()), number<float>(v / t->GetHeight()));
  });
}

void DxScript::Func_ObjPrimitive_SetVertexColor(ObjPrimitive_SetVertexColorArgs params) {
  auto& [id, index, red, green, blue] = params;
  auto& manager                       = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetVertexColor(index, red, green, blue); });
}

void DxScript::Func_ObjPrimitive_SetVertexAlpha(ObjPrimitive_SetVertexAlphaArgs params) {
  auto& [id, index, alpha] = params;
  auto& manager            = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetVertexAlpha(index, alpha); });
}

std::vector<double> DxScript::Func_ObjPrimitive_GetVertexPosition(ObjPrimitive_GetVertexPositionArgs params) {
  auto& [id, index]  = params;
  auto&      manager = Objects();
  math::Vec3 pos{0, 0, 0};
  manager.Primitive(id, [&](auto* obj) { pos = obj->GetVertexPosition(index); });
  std::vector<double> result{pos.x, pos.y, pos.z};
  return result;
}

void DxScript::Func_ObjSprite2D_SetSourceRect(ObjSprite2D_SetSourceRectArgs params) {
  auto& [id, left, top, right, bottom] = params;
  edit_sprite(ports_, Objects(), id, [&](auto& sprite) {
    RECT_D rect{left, top, right, bottom};
    sprite.SetSourceRect(rect);
  });
}

void DxScript::Func_ObjSprite2D_SetDestRect(ObjSprite2D_SetDestRectArgs params) {
  auto& [id, left, top, right, bottom] = params;
  edit_sprite(ports_, Objects(), id, [&](auto& sprite) {
    RECT_D rect{left, top, right, bottom};
    sprite.SetDestinationRect(rect);
  });
}

void DxScript::Func_ObjSprite2D_SetDestCenter(int id) {
  edit_sprite(ports_, Objects(), id, [](auto& sprite) { sprite.SetDestinationCenter(); });
}

void DxScript::Func_ObjSpriteList2D_SetSourceRect(ObjSpriteList2D_SetSourceRectArgs params) {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteListObject2D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  RECT_D rcDest = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->GetSpritePointer()->SetSourceRect(rcDest);
}

void DxScript::Func_ObjSpriteList2D_SetDestRect(ObjSpriteList2D_SetDestRectArgs params) {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteListObject2D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  RECT_D rcDest = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->GetSpritePointer()->SetDestinationRect(rcDest);
}

void DxScript::Func_ObjSpriteList2D_SetDestCenter(int id) {
  auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->GetSpritePointer()->SetDestinationCenter();
}

void DxScript::Func_ObjSpriteList2D_AddVertex(int id) {
  auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->AddVertex();
}

void DxScript::Func_ObjSpriteList2D_CloseVertex(int id) {
  auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->CloseVertex();
}

void DxScript::Func_ObjSpriteList2D_ClearVertexCount(int id) {
  auto* obj = dx_cast<DxScriptSpriteListObject2D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->GetSpritePointer()->ClearVertexCount();
}

void DxScript::Func_ObjSprite3D_SetSourceRect(ObjSprite3D_SetSourceRectArgs params) {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteObject3D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  RECT_D rcSrc = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->GetSpritePointer()->SetSourceRect(rcSrc);
}

void DxScript::Func_ObjSprite3D_SetDestRect(ObjSprite3D_SetDestRectArgs params) {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteObject3D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  RECT_D rcDest = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->GetSpritePointer()->SetDestinationRect(rcDest);
}

void DxScript::Func_ObjSprite3D_SetSourceDestRect(ObjSprite3D_SetSourceDestRectArgs params) {
  auto& [id, left, top, right, bottom] = params;
  auto* obj                            = dx_cast<DxScriptSpriteObject3D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  RECT_D rcSrc = {
    static_cast<double>(left), static_cast<double>(top), static_cast<double>(right), static_cast<double>(bottom)
  };
  obj->GetSpritePointer()->SetSourceDestRect(rcSrc);
}

void DxScript::Func_ObjSprite3D_SetBillboard(int id, bool bEnable) {
  auto* obj = dx_cast<DxScriptSpriteObject3D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->GetSpritePointer()->SetBillboardEnable(bEnable);
}

void DxScript::Func_ObjTrajectory3D_SetInitialPoint(ObjTrajectory3D_SetInitialPointArgs params) {
  auto& [id, x1, y1, z1, x2, y2, z2] = params;
  auto* obj                          = dx_cast<DxScriptTrajectoryObject3D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  math::Vec3 pos1(number<float>(x1), number<float>(y1), number<float>(z1));
  math::Vec3 pos2(number<float>(x2), number<float>(y2), number<float>(z2));
  obj->GetObjectPointer()->SetInitialLine(pos1, pos2);
}

void DxScript::Func_ObjTrajectory3D_SetAlphaVariation(ObjTrajectory3D_SetAlphaVariationArgs params) {
  auto& [id, variation] = params;
  auto* obj             = dx_cast<DxScriptTrajectoryObject3D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->GetObjectPointer()->SetAlphaVariation(number<int>(variation));
}

void DxScript::Func_ObjTrajectory3D_SetComplementCount(ObjTrajectory3D_SetComplementCountArgs params) {
  auto& [id, count] = params;
  auto* obj         = dx_cast<DxScriptTrajectoryObject3D>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->GetObjectPointer()->SetComplementCount(number<int>(count));
}

int DxScript::Func_ObjMesh_Create() {
  std::shared_ptr<DxScriptMeshObject> obj = dx_create<DxScriptMeshObject>(ports_);
  int                                 id  = ID_INVALID;
  if (obj != nullptr) {
    obj->requiresTick_ = false;
    id                 = AddObject(obj);
  }
  return id;
}

ScriptValue DxScript::Func_ObjMesh_Load(VirtualMachine& vm, int id, std::wstring path) {
  if (path.empty()) return ScriptValue(vm.get_engine()->get_boolean_type(), false);
  auto* obj = dx_cast<DxScriptMeshObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue();

  std::shared_ptr<Mesh> mesh;
  path             = PathProperty::GetUnique(path);
  std::wstring ext = PathProperty::GetFileExtension(path);

  bool res = false;
  if (ext == L".mqo") {
    mesh = dx_mesh(ports_, false);
    res  = mesh->CreateFromFile(path);
  } else if (ext == L".elem") {
    mesh = dx_mesh(ports_, true);
    res  = mesh->CreateFromFile(path);
  }
  if (res) { obj->mesh_ = std::move(mesh); }
  return ScriptValue(vm.get_engine()->get_boolean_type(), res);
}

void DxScript::Func_ObjMesh_SetColor(ObjMesh_SetColorArgs params) {
  auto& [id, red, green, blue] = params;
  auto* obj                    = dx_cast<DxScriptMeshObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetColor(number<int>(red), number<int>(green), number<int>(blue));
}

void DxScript::Func_ObjMesh_SetAlpha(ObjMesh_SetAlphaArgs params) {
  auto& [id, alpha] = params;
  auto* obj         = dx_cast<DxScriptMeshObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetAlpha(number<int>(alpha));
}

void DxScript::Func_ObjMesh_SetAnimation(int id, std::wstring anime, double frame) {
  auto* obj = dx_cast<DxScriptMeshObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->anime_ = std::move(anime);
  obj->time_  = number<int>(frame);
}

void DxScript::Func_ObjMesh_SetCoordinate2D(int id, bool bEnable) {
  auto* obj = dx_cast<DxScriptMeshObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->bCoordinate2D_ = bEnable;
}

std::wstring DxScript::Func_ObjMesh_GetPath(int id) {
  std::wstring res;

  auto* obj = dx_cast<DxScriptMeshObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return res;
  DxMesh* mesh = dx_pointer(ports_, obj->mesh_);
  if (mesh == nullptr) return res;
  if (mesh->asset) res = mesh->path_;
  return res;
}

int DxScript::Func_ObjText_Create() {
  std::shared_ptr<DxScriptTextObject> obj = dx_create<DxScriptTextObject>(ports_);
  int                                 id  = ID_INVALID;
  if (obj != nullptr) {
    obj->requiresTick_ = false;
    id                 = AddObject(obj);
  }
  return id;
}

void DxScript::Func_ObjText_SetText(int id, std::wstring wstr) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetText(std::move(wstr));
}

void DxScript::Func_ObjText_SetFontType(int id, std::wstring const& wstr) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetFontType(wstr);
}

void DxScript::Func_ObjText_SetFontSize(ObjText_SetFontSizeArgs params) {
  auto& [id, size] = params;
  auto* obj        = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetFontSize(size);
}

void DxScript::Func_ObjText_SetFontBold(int id, bool bBold) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetFontBold(bBold);
}

void DxScript::Func_ObjText_SetFontColorTop(ObjText_SetFontColorTopArgs params) {
  auto& [id, r, g, b] = params;
  auto* obj           = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetFontColorTop(r, g, b);
}

void DxScript::Func_ObjText_SetFontColorBottom(ObjText_SetFontColorBottomArgs params) {
  auto& [id, r, g, b] = params;
  auto* obj           = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetFontColorBottom(r, g, b);
}

void DxScript::Func_ObjText_SetFontBorderWidth(ObjText_SetFontBorderWidthArgs params) {
  auto& [id, width] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetFontBorderWidth(width);
}

void DxScript::Func_ObjText_SetFontBorderType(ObjText_SetFontBorderTypeArgs params) {
  auto& [id, type] = params;
  auto* obj        = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetFontBorderType(type);
}

void DxScript::Func_ObjText_SetFontBorderColor(ObjText_SetFontBorderColorArgs params) {
  auto& [id, r, g, b] = params;
  auto* obj           = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetFontBorderColor(r, g, b);
}

void DxScript::Func_ObjText_SetMaxWidth(ObjText_SetMaxWidthArgs params) {
  auto& [id, width] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetMaxWidth(width);
}

void DxScript::Func_ObjText_SetMaxHeight(ObjText_SetMaxHeightArgs params) {
  auto& [id, height] = params;
  auto* obj          = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetMaxHeight(height);
}

void DxScript::Func_ObjText_SetLinePitch(ObjText_SetLinePitchArgs params) {
  auto& [id, pitch] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetLinePitch(pitch);
}

void DxScript::Func_ObjText_SetSidePitch(ObjText_SetSidePitchArgs params) {
  auto& [id, pitch] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetSidePitch(pitch);
}

void DxScript::Func_ObjText_SetVertexColor(ObjText_SetVertexColorArgs params) {
  auto& [id, a, r, g, b] = params;
  auto* obj              = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  obj->SetVertexColor(argb(a, r, g, b));
}

void DxScript::Func_ObjText_SetTransCenter(ObjText_SetTransCenterArgs params) {
  auto& [id, centerX, centerY] = params;
  auto* obj                    = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->center_ = math::Vec2(number<float>(centerX), number<float>(centerY));
}

void DxScript::Func_ObjText_SetAutoTransCenter(int id, bool bAutoCenter) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->bAutoCenter_ = bAutoCenter;
}

void DxScript::Func_ObjText_SetHorizontalAlignment(ObjText_SetHorizontalAlignmentArgs params) {
  auto& [id, align] = params;
  auto* obj         = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->SetHorizontalAlignment(align);
}

void DxScript::Func_ObjText_SetSyntacticAnalysis(int id, bool bEnable) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->SetSyntacticAnalysis(bEnable);
}

ScriptValue DxScript::Func_ObjText_GetTextLength(VirtualMachine& vm, int id) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue();
  std::wstring text = obj->GetText();
  int          res  = dx_text_width(ports_, text);
  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
}

ScriptValue DxScript::Func_ObjText_GetTextLengthCU(VirtualMachine& vm, int id) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue();
  std::vector<int> listCount = obj->GetTextCountCU();
  std::int64_t     res{};
  for (std::size_t iLine = 0; iLine < listCount.size(); iLine++) {
    int count = listCount[iLine];
    res      += count;
  }
  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
}

ScriptValue DxScript::Func_ObjText_GetTextLengthCUL(int id) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue();
  std::vector<int>    listCount = obj->GetTextCountCU();
  std::vector<double> listCountD;
  for (std::size_t iLine = 0; iLine < listCount.size(); iLine++) {
    int count = listCount[iLine];
    listCountD.push_back(count);
  }

  ScriptValue res = CreateRealArrayValue(listCountD);
  return res;
}

ScriptValue DxScript::Func_ObjText_GetTotalWidth(VirtualMachine& vm, int id) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue();

  int res = obj->GetTotalWidth();
  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
}

ScriptValue DxScript::Func_ObjText_GetTotalHeight(VirtualMachine& vm, int id) {
  auto* obj = dx_cast<DxScriptTextObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue();

  int res = obj->GetTotalHeight();
  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
}

int DxScript::Func_ObjSound_Create() { return AddObject(dx_create<DxSoundObject>(ports_)); }

ScriptValue DxScript::Func_ObjSound_Load(VirtualMachine& vm, int id, std::wstring path) {
  auto* obj = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue();

  bool bLoad = obj->Load(std::move(path));

  return ScriptValue(vm.get_engine()->get_boolean_type(), bLoad);
}

void DxScript::Func_ObjSound_Play(int id) {
  auto* obj = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  Objects().ReserveSound(player, obj->GetStyle());
}

void DxScript::Func_ObjSound_Stop(int id) {
  auto* obj = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  Objects().DeleteReservedSound(player);
  if (!player->Stop()) ++sound_failures_;
}

void DxScript::Func_ObjSound_SetVolumeRate(ObjSound_SetVolumeRateArgs params) {
  auto& [id, rate] = params;
  auto* obj        = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  if (!player->SetVolumeRate(rate)) ++sound_failures_;
}

void DxScript::Func_ObjSound_SetPanRate(ObjSound_SetPanRateArgs params) {
  auto& [id, rate] = params;
  auto* obj        = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  if (!player->SetPanRate(rate)) ++sound_failures_;
}

void DxScript::Func_ObjSound_SetFade(ObjSound_SetFadeArgs params) {
  auto& [id, fade] = params;
  auto* obj        = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  if (!player->SetFade(fade)) ++sound_failures_;
}

void DxScript::Func_ObjSound_SetLoopEnable(int id, bool bLoop) {
  auto* obj = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  SoundPlayer::PlayStyle& style = obj->GetStyle();
  style.SetLoopEnable(bLoop);
}

void DxScript::Func_ObjSound_SetLoopTime(ObjSound_SetLoopTimeArgs params) {
  auto& [id, startTime, endTime] = params;
  auto* obj                      = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  SoundPlayer::PlayStyle& style = obj->GetStyle();
  style.SetLoopStartTime(startTime);
  style.SetLoopEndTime(endTime);
}

void DxScript::Func_ObjSound_SetLoopSampleCount(ObjSound_SetLoopSampleCountArgs params) {
  auto& [id, startSample, endSample] = params;
  auto* obj                          = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  auto rate = player->sample_rate();
  if (!rate) return;
  double                  startTime = startSample / static_cast<double>(rate);
  double                  endTime   = endSample / static_cast<double>(rate);
  SoundPlayer::PlayStyle& style     = obj->GetStyle();
  style.SetLoopStartTime(startTime);
  style.SetLoopEndTime(endTime);
}

void DxScript::Func_ObjSound_SetRestartEnable(int id, bool bRestart) {
  auto* obj = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  SoundPlayer::PlayStyle& style = obj->GetStyle();
  style.SetRestart(bRestart);
}

void DxScript::Func_ObjSound_SetSoundDivision(ObjSound_SetSoundDivisionArgs params) {
  auto& [id, div] = params;
  auto* obj       = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return;

  if (!player->SetSoundDivision(div)) ++sound_failures_;
}

ScriptValue DxScript::Func_ObjSound_IsPlaying(VirtualMachine& vm, int id) {
  auto* obj = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue();
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return ScriptValue(vm.get_engine()->get_boolean_type(), false);

  bool bPlay = player->IsPlaying();

  return ScriptValue(vm.get_engine()->get_boolean_type(), bPlay);
}

ScriptValue DxScript::Func_ObjSound_GetVolumeRate(VirtualMachine& vm, int id) {
  auto* obj = dx_cast<DxSoundObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue();
  runtime::Player player = obj->GetPlayer();
  if (player == nullptr) return ScriptValue(vm.get_engine()->get_real_type(), 0.0);

  double rate = player->GetVolumeRate();

  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(rate));
}

int DxScript::Func_ObjFile_Create(int type) {
  std::shared_ptr<DxFileObject> obj;
  if (type == OBJ_FILE_TEXT) {
    obj = dx_create<DxTextFileObject>(ports_);
  } else if (type == OBJ_FILE_BINARY) {
    obj = dx_create<DxBinaryFileObject>(ports_);
  }

  int id = ID_INVALID;
  if (obj != nullptr) {
    obj->Initialize();
    obj->manager_ = std::addressof(Objects());
    id            = AddObject(obj);
  }
  return id;
}

bool DxScript::Func_ObjFile_Open(int id, std::wstring path) {
  if (path.empty()) return false;
  auto* obj = dx_cast<DxFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return false;

  return obj->OpenR(PathProperty::GetUnique(std::move(path)));
}

bool DxScript::Func_ObjFile_OpenNW(int id, std::wstring path) {
  if (path.empty()) return false;
  auto* obj = dx_cast<DxFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return false;

  return obj->OpenW(PathProperty::GetUnique(std::move(path)));
}

ScriptValue DxScript::Func_ObjFile_Store(VirtualMachine& vm, int id) {
  auto* obj = dx_cast<DxFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue(vm.get_engine()->get_boolean_type(), false);

  bool res = obj->Store();
  return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(res));
}

double DxScript::Func_ObjFile_GetSize(int id) {
  auto* obj = dx_cast<DxFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return 0.0;

  return static_cast<double>(obj->size());
}

double DxScript::Func_ObjFileT_GetLineCount(int id) {
  auto* obj = dx_cast<DxTextFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return 0.0;

  int res = obj->GetLineCount();
  return static_cast<double>(res);
}

std::wstring DxScript::Func_ObjFileT_GetLineText(ObjFileT_GetLineTextArgs params) {
  auto& [id, pos] = params;
  auto* obj       = dx_cast<DxTextFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return std::wstring();

  std::string  line = obj->GetLine(pos);
  std::wstring res  = to_wide(line);
  return res;
}

ScriptValue DxScript::Func_ObjFileT_SplitLineText(ObjFileT_SplitLineTextArgs params) {
  auto& [vm, id, pos, delimiter] = params;
  auto* obj                      = dx_cast<DxTextFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue(vm.get_engine()->get_string_type(), std::wstring());

  std::string              delim = to_mbcs(delimiter);
  std::string              line  = obj->GetLine(pos);
  std::vector<std::string> list  = utility::split(line, delim);

  ScriptValue res = CreateStringArrayValue(list);
  return res;
}

void DxScript::Func_ObjFileT_AddLine(int id, std::wstring const& line) {
  auto* obj = dx_cast<DxTextFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  std::string str = to_mbcs(line);
  obj->AddLine(str);
}

void DxScript::Func_ObjFileT_ClearLine(int id) {
  auto* obj = dx_cast<DxTextFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->ClearLine();
}

void DxScript::Func_ObjFileB_SetByteOrder(ObjFileB_SetByteOrderArgs params) {
  auto& [id, order] = params;
  auto* obj         = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->file.set_byte_order(order == 1 ? engine::script::ByteOrder::big : engine::script::ByteOrder::little);
}

void DxScript::Func_ObjFileB_SetCharacterCode(ObjFileB_SetCharacterCodeArgs params) {
  auto& [id, encoding] = params;
  auto* obj            = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  unsigned int code = number<unsigned>(encoding);
  obj->code         = code;
}

double DxScript::Func_ObjFileB_GetPointer(int id) {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return -1.0;

  return static_cast<double>(obj->file.position());
}

void DxScript::Func_ObjFileB_Seek(ObjFileB_SeekArgs params) {
  auto& [id, pos] = params;
  auto* obj       = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return;

  obj->file.seek(static_cast<std::size_t>(std::max(0, pos)));
}

ScriptValue DxScript::Func_ObjFileB_ReadBoolean(VirtualMachine& vm, int id) {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return ScriptValue(vm.get_engine()->get_real_type(), -1.0);
  if (!obj->IsReadableSize(1)) {
    RaiseError(L"End of file error");
    return {};
  }

  return ScriptValue(vm.get_engine()->get_boolean_type(), obj->file.read_bool());
}

double DxScript::Func_ObjFileB_ReadByte(int id) {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return -1.0;
  if (!obj->IsReadableSize(1)) {
    RaiseError(L"End of file error");
    return {};
  }

  return static_cast<double>(obj->file.read_i8());
}

double DxScript::Func_ObjFileB_ReadShort(int id) {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return 0.0;
  if (!obj->IsReadableSize(2)) {
    RaiseError(L"End of file error");
    return {};
  }

  return static_cast<double>(obj->file.read_i16());
}

double DxScript::Func_ObjFileB_ReadInteger(int id) {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return -1.0;
  if (!obj->IsReadableSize(4)) {
    RaiseError(L"End of file error");
    return {};
  }

  return static_cast<double>(obj->file.read_i32());
}

double DxScript::Func_ObjFileB_ReadLong(int id) {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return -1.0;
  if (!obj->IsReadableSize(8)) {
    RaiseError(L"End of file error");
    return {};
  }

  return static_cast<double>(obj->file.read_i64());
}

double DxScript::Func_ObjFileB_ReadFloat(int id) {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return -1.0;
  if (!obj->IsReadableSize(4)) {
    RaiseError(L"End of file error");
    return {};
  }

  return static_cast<double>(obj->file.read_f32());
}

double DxScript::Func_ObjFileB_ReadDouble(int id) {
  auto* obj = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return -1.0;
  if (!obj->IsReadableSize(8)) {
    RaiseError(L"End of file error");
    return {};
  }

  return static_cast<double>(obj->file.read_f64());
}

std::wstring DxScript::Func_ObjFileB_ReadString(ObjFileB_ReadStringArgs params) {
  auto& [id, readSize] = params;
  auto* obj            = dx_cast<DxBinaryFileObject>(ports_, GetObjectPointer(id));
  if (obj == nullptr) return std::wstring();

  if (readSize < 0 || !obj->IsReadableSize(readSize)) {
    RaiseError(L"End of file error");
    return {};
  }

  using Page = engine::text::CodePage;

  switch (obj->code) {
  case CODE_ACP    : return obj->file.read_string(readSize, Page::shift_jis);
  case CODE_UTF8   : return to_wide(engine::text::to_codepage(obj->file.read_string(readSize, Page::utf8), 0));
  case CODE_UTF16LE:
  case CODE_UTF16BE:
    return to_wide(
      to_mbcs(obj->file.read_string(readSize, obj->code == CODE_UTF16LE ? Page::utf16_le : Page::utf16_be))
    );
  default:
    if (obj->file.read_bytes(readSize).empty()) return {};
    return {};
  }
}
}  // namespace engine::dx
