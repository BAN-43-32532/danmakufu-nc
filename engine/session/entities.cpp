module dnc.engine.session.entities;
import std;
import dnc.engine.core.math;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;
import dnc.engine.assets.text;
import dnc.engine.session.render_types;

namespace engine::dx {
namespace {
float coordinate(double n) noexcept {
  constexpr auto limit = std::numeric_limits<float>::max();
  return n >= -limit && n <= limit ? static_cast<float>(n) : 0.f;
}

int pixel(float n) noexcept {
  return static_cast<double>(n) >= std::numeric_limits<int>::min()
          && static_cast<double>(n) <= std::numeric_limits<int>::max()
         ? static_cast<int>(n)
         : 0;
}

void stop_sound(Entry const& object, Objects& table) {
  if (!object || object->kind != Class::sound) return;
  auto& sound = static_cast<Sound&>(*object);
  table.cancel(sound.GetPlayer());
  sound.stop_binding();
}
}  // namespace

Object::Object(Class type): kind(type) {
  typeObject_     = type == Class::basic ? -1 : type == Class::plane ? 1 : static_cast<int>(type) + 1;
  render_part_    = type >= Class::plane && type <= Class::label;
  primitive_part_ = type >= Class::plane && type <= Class::trail;
  requiresTick_   = type == Class::basic || type == Class::trail;
}

Object::~Object() {
  if (manager_) manager_->recycle(this);
}

void Object::SetObjectManager(Objects* manager) {
  manager_ = manager;
  device   = manager ? manager->device : nullptr;
}

int Object::GetRenderPriorityI() const { return manager_ ? priority_index(manager_->GetRenderBucketCapacity()) : 0; }

Primitive* Object::PrimPart() noexcept { return primitive_part_ ? static_cast<Primitive*>(this) : nullptr; }

void Object::SetX(double v) {
  if (axis) (*axis)(false, v);
  position_.x = coordinate(v);
}

void Object::SetY(double v) {
  if (axis) (*axis)(true, v);
  position_.y = coordinate(v);
}

void Object::SetZ(double v) { position_.z = coordinate(v); }

void Object::SetAngleX(double v) { angle_.x = coordinate(v); }

void Object::SetAngleY(double v) { angle_.y = coordinate(v); }

void Object::SetAngleZ(double v) { angle_.z = coordinate(v); }

void Object::SetScaleX(double v) { scale_.x = coordinate(v); }

void Object::SetScaleY(double v) { scale_.y = coordinate(v); }

void Object::SetScaleZ(double v) { scale_.z = coordinate(v); }

void Object::SetShader(Effect effect) {
  if (kind == Class::mesh) {
    auto& mesh = static_cast<Model&>(*this).mesh_;
    if (mesh) mesh->shader_ = std::move(effect);
    return;
  }
  if (kind == Class::label) static_cast<Text&>(*this).bChange_ = true;
  shader = std::move(effect);
}

Effect Object::GetShader() const { return primitive_part_ || kind == Class::effect ? shader : nullptr; }

Primitive::Primitive(Class type): Object(type) {}

Plane::Plane(Shape shape): Primitive(shape == Shape::list ? Class::list : Class::plane), actor(shape == Shape::sprite) {
  if (actor) {
    requiresTick_ = true;
    topology      = session::Primitive::triangle_strip;
    buffer.set_vertex_count(4);
  }
}

Space::Space(Class type): Primitive(type) {
  if (type != Class::trail) {
    bZTest_     = true;
    bFogEnable_ = true;
  } else topology = session::Primitive::triangle_strip;
}

Billboard::Billboard(): Space(Class::billboard) {
  topology = session::Primitive::triangle_strip;
  buffer.set_vertex_count(4);
}

Trail::Trail(): Space(Class::trail) {}

Model::Model(): Object(Class::mesh) { bZWrite_ = bZTest_ = bFogEnable_ = true; }

Text::Text(): Object(Class::label) {}

EffectObject::EffectObject(): Object(Class::effect) {}

Sound::Sound(): Object(Class::sound) {}

Lines::Lines(): FileObject(Class::lines) {}

Binary::Binary(): FileObject(Class::binary) {}

bool FileObject::OpenR(std::wstring const& path) {
  return kind == Class::lines ? static_cast<Lines&>(*this).file_.open_read(path)
                              : static_cast<Binary&>(*this).file.open_read(path);
}

bool FileObject::OpenW(std::wstring const& path) {
  return kind == Class::lines
      && static_cast<Lines&>(*this).file_.open_write(path, utility::PathProperty::GetModuleDirectory());
}

bool FileObject::Store() { return kind == Class::lines && static_cast<Lines&>(*this).file_.store(); }

auto FileObject::size() const -> std::uint64_t {
  return kind == Class::lines ? static_cast<Lines const&>(*this).file_.size()
                              : static_cast<Binary const&>(*this).file.size();
}

bool Sound::Load(std::wstring path) {
  return load(std::move(path), [this](auto const& key) { return device ? device->GetPlayer(key) : nullptr; });
}

namespace {
auto vertices(Primitive& prim, auto apply) {
  if (prim.flat())
    return apply(script::DxVertices<session::TransformedVertex>{static_cast<Plane&>(prim).buffer.vertices()});
  return apply(script::DxVertices<session::LitVertex>{static_cast<Space&>(prim).buffer.vertices()});
}
}  // namespace

void Primitive::SetPrimitiveType(int type) {
  if (type >= 1 && type <= 6) topology = static_cast<session::Primitive>(type);
}

void Primitive::SetVertexCount(int n) {
  if (n < 0) return;
  if (flat()) static_cast<Plane&>(*this).buffer.set_vertex_count(n);
  else if (kind != Class::trail) static_cast<Space&>(*this).buffer.set_vertex_count(n);
}

int Primitive::GetVertexCount() const {
  if (kind == Class::trail) return 0;
  return flat() ? static_cast<Plane const&>(*this).buffer.vertex_count()
                : static_cast<Space const&>(*this).buffer.vertex_count();
}

void Primitive::SetVertexPosition(int index, float x, float y, float z) {
  vertices(*this, [&](auto v) { v.position(index, {x, y, z}); });
}

void Primitive::SetVertexUV(int index, float u, float v) {
  vertices(*this, [&](auto edit) { edit.uv(index, {u, v}); });
}

void Primitive::SetVertexColor(int index, int r, int g, int b) {
  vertices(*this, [&](auto v) { v.tint({r, g, b}, index); });
}

void Primitive::SetVertexAlpha(int index, int alpha) {
  vertices(*this, [&](auto v) { v.alpha(alpha, index); });
}

math::Vec3 Primitive::GetVertexPosition(int index) {
  return vertices(*this, [&](auto v) { return v.position(index); });
}

void Object::SetColor(int r, int g, int b) {
  if (kind == Class::label) return static_cast<Text&>(*this).tint({r, g, b});
  if (kind == Class::trail) {
    static_cast<Trail&>(*this).trail.color = session::pack_argb(255, r, g, b);
    return;
  }
  auto tint = [&](auto& color) {
    color = session::set_color_b(session::set_color_g(session::set_color_r(color, r), g), b);
  };
  if (kind == Class::list) tint(static_cast<List&>(*this).buffer.color);
  else if (kind == Class::mesh) tint(static_cast<Model&>(*this).color_);
  else if (auto* prim = PrimPart()) vertices(*prim, [&](auto v) { v.tint({r, g, b}); });
}

void Object::SetAlpha(int a) {
  auto alpha = [&](auto& color) { color = session::set_color_a(color, a); };
  if (kind == Class::list) alpha(static_cast<List&>(*this).buffer.color);
  else if (kind == Class::mesh) alpha(static_cast<Model&>(*this).color_);
  else if (kind == Class::label) {
    alpha(static_cast<Text&>(*this).text_.color);
  } else if (auto* prim = PrimPart(); prim && kind != Class::trail) vertices(*prim, [&](auto v) { v.alpha(a); });
}

void Primitive::SetSourceRect(session::Rect rect) {
  if (kind == Class::list) static_cast<List&>(*this).buffer.source = rect;
  else if (image) {
    if (flat()) static_cast<Plane&>(*this).buffer.set_source_rect(rect, extent());
    else static_cast<Space&>(*this).buffer.set_source_rect(rect, extent());
  }
}

void Primitive::SetDestinationRect(session::Rect rect) {
  if (kind == Class::list) static_cast<List&>(*this).buffer.destination = rect;
  else if (flat()) static_cast<Plane&>(*this).buffer.set_dest_rect(rect);
  else static_cast<Space&>(*this).buffer.set_dest_rect(rect);
}

void Plane::SetDestinationCenter() {
  if (!image) return;
  if (kind == Class::list) buffer.destination = session::centered(buffer.source);
  else buffer.set_dest_center(extent());
}

void List::AddVertex() {
  if (image) buffer.add_vertex(extent(), transform());
}

void List::CloseVertex() {
  buffer.close_vertex();
  position_ = {};
  angle_    = {};
  scale_    = {1, 1, 1};
}

void Text::measure() {
  if (!device || !device->layout || !device->services.graphics) return;
  auto& graphics = *device->services.graphics;
  if (!bChange_ && atlas_epoch == graphics.atlas.epoch() && raster_scale == graphics.raster_scale()) return;
  auto out     = (*device->layout)(text_.text, text_.options);
  textInfo_    = std::move(out.info);
  objRender_   = std::move(out.batch);
  atlas_epoch  = graphics.atlas.epoch();
  raster_scale = graphics.raster_scale();
  bChange_     = false;
}

std::vector<int> Text::GetTextCountCU() {
  measure();
  std::vector<int> result;
  result.reserve(textInfo_.lines.size());
  for (auto const& line: textInfo_.lines)
    result.push_back(static_cast<int>(std::min<std::size_t>(line.codes.size(), std::numeric_limits<int>::max())));
  return result;
}

auto Model::bone(std::wstring_view name) -> math::Mat4 {
  update_mesh(*this);
  return mesh_ ? mesh_->bone({anime_, static_cast<double>(time_)}, name) : math::identity();
}

void Object::Work() {
  if (tick) {
    auto invoke = *tick;
    invoke();
    return;
  }
  if (kind != Class::trail) return;
  auto& trail = static_cast<Trail&>(*this).trail;
  if (auto target = manager_ ? manager_->GetObject(idRelative_) : nullptr; target && target->kind == Class::mesh) {
    target->SetRenderState();
    auto& model = static_cast<Model&>(*target);
    if (model.mesh_) trail.add_point(model.bone(nameRelativeBone_));
  }
  trail.advance();
}

void Object::SetRenderState() {
  if (!device || !device->services.graphics || !render_part_ || kind == Class::effect) return;
  auto& graphics = *device->services.graphics;
  bool  flat     = kind == Class::label || kind == Class::plane || kind == Class::list;
  if (kind == Class::mesh) {
    auto& model = static_cast<Model&>(*this);
    if (!model.mesh_) return;
    model.update_mesh(*this);
    model.mesh_->screen = model.bCoordinate2D_;
  }
  graphics.lighting    = kind == Class::mesh;
  graphics.write_depth = !flat && bZWrite_;
  graphics.depth       = !flat && bZTest_;
  if (!flat && kind != Class::trail && graphics.fog.enabled) graphics.fog.enabled = bFogEnable_;
  graphics.set_blend(static_cast<unsigned>(typeBlend_));
  graphics.cull = flat ? 1u : static_cast<unsigned>(modeCulling_);
}

void Object::Render() {
  if (!device || !device->services.graphics || !render_part_ || kind == Class::effect) return;
  auto&      graphics = *device->services.graphics;
  auto const fog      = graphics.fog.enabled;
  if (kind == Class::plane || kind == Class::list || kind == Class::label) graphics.fog.enabled = false;
  SetRenderState();
  auto* camera = device->services.camera2d;
  auto  view   = camera && camera->bEnable_ ? camera->matrix() : math::identity();
  auto* matrix = camera && camera->bEnable_ ? &view : nullptr;
  if (auto* prim = PrimPart()) {
    auto* texture = prim->image ? prim->image->data.get() : nullptr;
    if (prim->flat()) {
      auto&               plane = static_cast<Plane&>(*this);
      runtime::RenderHost host{graphics, plane.camera ? matrix : nullptr};
      device->draw(
        host.expand(plane.buffer, transform(), {prim->topology, kind == Class::list, plane.item_quads}), texture, shader
      );
    } else {
      auto& space = static_cast<Space&>(*this);
      auto  pose  = transform();
      if (kind == Class::trail) {
        static_cast<Trail&>(*this).trail.generate(space.buffer, texture ? texture->GetWidth() : 1);
        pose = {};
      } else if (
        auto target = manager_ ? manager_->GetObject(idRelative_) : nullptr; target && target->kind == Class::mesh
      )
        pose.matRelative_ = static_cast<Model&>(*target).bone(nameRelativeBone_);
      graphics.world = kind == Class::billboard ? space.buffer.world(pose, space.billboard ? &graphics.view : nullptr)
                                                : pose.calculate_world_matrix();
      device->draw(space.buffer.stream(prim->topology, space.buffer.vertices()), texture, shader);
    }
  } else if (kind == Class::label) {
    auto& label = static_cast<Text&>(*this);
    label.measure();
    label.objRender_.draw(
      {graphics, label.text_.camera ? matrix : nullptr},
      {pixel(position_.x), pixel(position_.y), angle_, scale_, label.center_, label.text_.color, label.bAutoCenter_},
      [&](session::VertexStream stream, runtime::TextureEntry const* texture) { device->draw(stream, texture, shader); }
    );
  } else if (kind == Class::mesh) {
    auto& model = static_cast<Model&>(*this);
    if (auto mesh = model.mesh_) {
      auto effect = mesh->skinned ? mesh->skin : mesh->shader_;
      mesh->draw(
        {
          {    graphics,                           matrix},
          {model.anime_, static_cast<double>(model.time_)},
          effect.get()
      },
        [&](session::VertexStream stream, runtime::TextureEntry const* texture) {
        device->draw(stream, texture, effect);
      }
      );
    }
  }
  if (fog) graphics.fog.enabled = true;
}

bool Objects::Position(int id, math::Vec3& pos) {
  if (id < 0) return false;
  auto index = static_cast<unsigned>(id);
  if (Sprite(index)) pos = sprites_.position[Index(index)];
  else if (Body(index))
    pos = {coordinate(BodyAxis(id, false)), coordinate(BodyAxis(id, true)), DrawData(index).z[Index(index)]};
  else {
    auto* obj = RenderAt(id);
    if (!obj) return false;
    pos = obj->GetPosition();
  }
  return true;
}

int Objects::AddSprite(std::int64_t owner) {
  auto id = add_sprite(owner, 1, 5, [this](unsigned index) { detach(index); });
  return std::in_range<int>(id) ? static_cast<int>(id) : -1;
}

int Objects::AddObject(Entry const& obj, bool active) {
  auto id = insert(this, obj, active);
  if (id >= 0 && attached) (*attached)(obj);
  return id;
}

void Objects::AddObject(int id, Entry const& obj, bool active) {
  if (id >= 0) assign(*this, static_cast<unsigned>(id), obj, active);
}

void Objects::DeleteObject(int id) {
  if (id < 0) return;
  auto index = static_cast<unsigned>(id);
  if (!Exists(index)) return;
  auto handle = world_.current(index);
  if (deleted) (*deleted)(id);
  if (!world_.valid(index, handle)) return;
  erase_object(index, [&](Slot slot, Entry const& obj) {
    if (Shot(index)) ReleaseShot(index);
    else if (Item(index)) ReleaseItem(slot.row);
    else stop_sound(obj, *this);
  });
}

void Objects::DeleteObjectByScriptID(std::int64_t owner) {
  erase_owned(owner, [this](unsigned id) { DeleteObject(static_cast<int>(id)); });
}

void Objects::ClearObject() {
  release_all(*this, [this](Entry const& obj) { stop_sound(obj, *this); });
}

void Objects::WorkActive() {
  work_active(worked.has_value(), [this](unsigned id, world::Handle ticket, world::Kind type, Entry const& object) {
    if (worked) (*worked)(static_cast<int>(id), type == world::Kind::sprite ? 2 : object ? object->typeObject_ : -1);
    if (object && world_.valid(id, ticket)) object->Work();
  });
}

void Objects::WorkObject() {
  if (
    !update(
      *this,
      [this] {
    if (active_step) (*active_step)();
    else WorkActive();
  }
    )
    && device
    && device->client.warn
  )
    device->client.warn(L"Sound reservation could not be started.");
}

void Objects::PrepareRenderObject() {
  if (auto invalid = prepare_render(); invalid && device && device->failure)
    (*device->failure)(L"Render priority out of range [0,1]");
}

void Objects::DrawSprite(unsigned id) {
  if (!device || !device->services.graphics || !Sprite(id)) return;
  auto sprite = Row(id);
  auto row    = sprite.row;
  auto type   = sprites_.primitive[row];
  if (type < 1 || type > 6) return;
  auto&      graphics  = *device->services.graphics;
  auto const fog       = graphics.fog.enabled;
  graphics.fog.enabled = false;
  graphics.lighting = graphics.write_depth = graphics.depth = false;
  graphics.set_blend(static_cast<unsigned>(sprites_.blend[row]));
  graphics.cull                                             = 1;
  auto*                                              camera = device->services.camera2d;
  bool                                               permit = camera && camera->bEnable_ && sprites_.camera[row];
  auto                                               matrix = permit ? camera->matrix() : math::identity();
  session::VertexStorage<session::TransformedVertex> scratch;
  session::Transform3D pose{sprites_.position[row], sprites_.angle[row], sprites_.scale[row]};
  auto src      = session::Primitive2DBuffer::expand(sprite.vertices(), scratch, pose, permit ? &matrix : nullptr);
  auto effect   = sprites_.shader[row];
  auto topology = static_cast<session::Primitive>(type);
  device->draw(
    {topology, session::primitive_count(topology, sprite.GetVertexCount()), src.data(), {}, 0, !effect, false},
    sprites_.texture[row].get(),
    effect
  );
  if (fog) graphics.fog.enabled = true;
}

void Objects::DrawBucket(int index, bool* cleared) {
  if (index < 0 || static_cast<std::size_t>(index) >= buckets_.size() || !device || !device->services.graphics) return;
  auto& graphics = *device->services.graphics;
  graphics.break_sprites();
  draw_bucket(static_cast<std::size_t>(index), [&](unsigned id, world::Kind kind, Entry const& obj) {
    if (kind == world::Kind::sprite) return DrawSprite(id);
    graphics.break_sprites();
    if (!obj) return;
    if (cleared && !*cleared && obj->kind == Class::mesh) {
      auto mesh = static_cast<Model&>(*obj).mesh_;
      if (mesh && mesh->screen) {
        auto& p               = graphics.pass();
        p.clear_depth.enabled = true;
        p.clear_rect          = p.viewport;
        *cleared              = true;
      }
    }
    obj->Render();
  });
  graphics.break_sprites();
}

void Objects::RenderObject() {
  if (!device || !device->services.graphics) return;
  PrepareRenderObject();
  device->services.graphics->set_fog(
    buckets_.fog_enabled_, buckets_.fog_color_, {buckets_.fog_start_, buckets_.fog_end_}
  );
  draw_passes([this](int priority) { DrawBucket(priority); });
}
}  // namespace engine::dx
