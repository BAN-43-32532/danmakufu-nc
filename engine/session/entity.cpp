module dnc.engine.session.entity;
import std;
import dnc.engine.sim.ecs;
import dnc.engine.core.callback;
import dnc.engine.script.dialect;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;
import dnc.engine.asset.text;
import dnc.engine.session.render_type;

namespace engine::dx {
namespace {
auto coordinate(double n) noexcept -> float {
  constexpr auto limit = std::numeric_limits<float>::max();
  return n >= -limit && n <= limit ? static_cast<float>(n) : 0.f;
}

auto pixel(float n) noexcept -> int {
  return static_cast<double>(n) >= std::numeric_limits<int>::min()
          && static_cast<double>(n) <= std::numeric_limits<int>::max()
         ? static_cast<int>(n)
         : 0;
}

auto stop_sound(Entry const& object, Objects& table) -> void {
  if (!object || object->kind != Class::sound) return;
  auto& sound = static_cast<Sound&>(*object);
  table.cancel(sound.get_player());
  sound.stop_binding();
}
}  // namespace

Object::Object(Class type): kind(type) {
  type_object_    = type == Class::basic ? -1 : type == Class::plane ? 1 : static_cast<int>(type) + 1;
  render_part_    = type >= Class::plane && type <= Class::label;
  primitive_part_ = type >= Class::plane && type <= Class::trail;
  requires_tick_  = type == Class::basic || type == Class::trail;
}

Object::~Object() {
  if (manager_) manager_->recycle(this);
}

auto Object::set_object_manager(Objects* manager) -> void {
  manager_ = manager;
  device   = manager ? manager->device : nullptr;
}

auto Object::get_render_priority_i() const -> int {
  return manager_ ? priority_index(static_cast<std::size_t>(manager_->get_render_bucket_capacity())) : 0;
}

auto Object::prim_part() noexcept -> Primitive* { return primitive_part_ ? static_cast<Primitive*>(this) : nullptr; }

auto Object::set_x_value(double v) -> void {
  if (axis) axis(false, v);
  position_.x = coordinate(v);
}

auto Object::set_y_value(double v) -> void {
  if (axis) axis(true, v);
  position_.y = coordinate(v);
}

auto Object::set_z(double v) -> void { position_.z = coordinate(v); }

auto Object::set_angle_x(double v) -> void { angle_.x = coordinate(v); }

auto Object::set_angle_y(double v) -> void { angle_.y = coordinate(v); }

auto Object::set_angle_z(double v) -> void { angle_.z = coordinate(v); }

auto Object::set_scale_x(double v) -> void { scale_.x = coordinate(v); }

auto Object::set_scale_y(double v) -> void { scale_.y = coordinate(v); }

auto Object::set_scale_z(double v) -> void { scale_.z = coordinate(v); }

auto Object::set_shader(Effect effect) -> void {
  if (kind == Class::mesh) {
    auto& mesh = static_cast<Model&>(*this).mesh_;
    if (mesh) mesh->shader_ = effect;
  }
  if (kind == Class::label) static_cast<Text&>(*this).b_change_ = true;
  shader = std::move(effect);
}

auto Object::get_shader() const -> Effect {
  return primitive_part_ || kind == Class::effect || kind == Class::label || kind == Class::mesh ? shader : nullptr;
}

Primitive::Primitive(Class type): Object(type) {}

Plane::Plane(Shape shape): Primitive(shape == Shape::list ? Class::list : Class::plane), actor(shape == Shape::sprite) {
  if (actor) {
    requires_tick_ = true;
    topology       = session::Primitive::triangle_strip;
    buffer.set_vertex_count(4);
  }
}

Space::Space(Class type): Primitive(type) {
  if (type != Class::trail) {
    b_z_test_     = true;
    b_fog_enable_ = true;
  } else topology = session::Primitive::triangle_strip;
}

Billboard::Billboard(): Space(Class::billboard) {
  topology = session::Primitive::triangle_strip;
  buffer.set_vertex_count(4);
}

Trail::Trail(): Space(Class::trail) {}

Model::Model(): Object(Class::mesh) { b_z_write_ = b_z_test_ = b_fog_enable_ = true; }

Text::Text(): Object(Class::label) {}

EffectObject::EffectObject(): Object(Class::effect) {}

Sound::Sound(): Object(Class::sound) {}

Lines::Lines(): FileObject(Class::lines) {}

Binary::Binary(): FileObject(Class::binary) {}

auto FileObject::open_r(std::string const& path, bool extended) -> bool {
  auto const native = io::wide_path(path);
  auto const format = extended ? script::line_format::extended : script::line_format::classic;
  return kind == Class::lines ? static_cast<Lines&>(*this).file_.open_read(native, format)
                              : static_cast<Binary&>(*this).file.open_read(native);
}

auto FileObject::open_w(std::string const& path, bool extended) -> bool {
  auto const                native = io::wide_path(path);
  auto const                root   = utility::PathProperty::get_module_directory();
  script::WriteTarget const target{.path = native, .allowed_root = root};
  if (kind == Class::binary) return static_cast<Binary&>(*this).file.open_rw(target);
  auto& text = static_cast<Lines&>(*this).file_;
  return extended ? text.open_rw(target) : text.open_write(target);
}

auto FileObject::store() -> bool {
  return kind == Class::lines ? static_cast<Lines&>(*this).file_.store() : static_cast<Binary&>(*this).file.store();
}

auto FileObject::size() const -> std::uint64_t {
  return kind == Class::lines ? static_cast<Lines const&>(*this).file_.size()
                              : static_cast<Binary const&>(*this).file.size();
}

auto Sound::load(std::string path) -> bool {
  return script::DxSoundState::load(std::move(path), [this](auto const& key) {
    return device ? device->get_player(key) : nullptr;
  });
}

namespace {
auto vertices(Primitive& prim, auto apply) {
  if (prim.flat())
    return apply(script::DxVertices<session::TransformedVertex>{static_cast<Plane&>(prim).buffer.vertices()});
  return apply(script::DxVertices<session::LitVertex>{static_cast<Space&>(prim).buffer.vertices()});
}
}  // namespace

auto Primitive::set_primitive_kind(int type) -> void {
  if (type >= 1 && type <= 6) topology = static_cast<session::Primitive>(type);
}

auto Primitive::resize_vertices(int n) -> void {
  if (n < 0) return;
  if (flat()) static_cast<Plane&>(*this).buffer.set_vertex_count(n);
  else if (kind != Class::trail) static_cast<Space&>(*this).buffer.set_vertex_count(n);
}

auto Primitive::get_vertex_count() const -> int {
  if (kind == Class::trail) return 0;
  return flat() ? static_cast<Plane const&>(*this).buffer.vertex_count()
                : static_cast<Space const&>(*this).buffer.vertex_count();
}

auto Primitive::set_vertex_coordinates(int index, float x, float y, float z) -> void {
  if (flat()) return static_cast<Plane&>(*this).buffer.set_vertex_position(index, {x, y, z, 1});
  vertices(*this, [&](auto v) { v.position(index, {x, y, z}); });
}

auto Primitive::set_vertex_texcoord(int index, float u, float v) -> void {
  vertices(*this, [&](auto edit) { edit.uv(index, {u, v}); });
}

auto Primitive::set_vertex_tint(int index, int r, int g, int b) -> void {
  vertices(*this, [&](auto v) { v.tint({r, g, b}, index); });
}

auto Primitive::set_vertex_opacity(int index, int alpha) -> void {
  vertices(*this, [&](auto v) { v.alpha(alpha, index); });
}

auto Primitive::get_vertex_position(int index) -> math::Vec3 {
  return vertices(*this, [&](auto v) { return v.position(index); });
}

auto Object::set_rgb_components(int r, int g, int b) -> void {
  render_tint = session::pack_argb(session::get_color_a(render_tint), r, g, b);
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
  else if (auto* prim = prim_part()) vertices(*prim, [&](auto v) { v.tint({r, g, b}); });
}

auto Object::set_opacity(int a) -> void {
  render_tint = session::set_color_a(render_tint, a);
  auto alpha  = [&](auto& color) { color = session::set_color_a(color, a); };
  if (kind == Class::list) alpha(static_cast<List&>(*this).buffer.color);
  else if (kind == Class::mesh) alpha(static_cast<Model&>(*this).color_);
  else if (kind == Class::label) {
    alpha(static_cast<Text&>(*this).text_.color);
  } else if (auto* prim = prim_part(); prim && kind != Class::trail) vertices(*prim, [&](auto v) { v.alpha(a); });
}

auto Primitive::set_source_rectangle(session::Rect rect) -> void {
  if (kind == Class::list) static_cast<List&>(*this).buffer.source = rect;
  else if (image) {
    if (flat()) static_cast<Plane&>(*this).buffer.set_source_rect(rect, extent());
    else static_cast<Space&>(*this).buffer.set_source_rect(rect, extent());
  }
}

auto Primitive::set_destination_rect(session::Rect rect) -> void {
  if (kind == Class::list) static_cast<List&>(*this).buffer.set_list_rect(rect);
  else if (flat()) static_cast<Plane&>(*this).buffer.set_dest_rect(rect);
  else static_cast<Space&>(*this).buffer.set_dest_rect(rect);
}

auto Plane::set_destination_center(session::PivotSource* scratch) -> void {
  if (!image) return;
  auto const gpu = image->data ? image->data->asset() : nullptr;
  if (kind == Class::list) buffer.center_list(gpu.get(), scratch);
  else buffer.set_dest_center(extent(), gpu.get(), scratch);
}

auto List::append_vertex() -> void {
  buffer.sx = device && device->client.dialect && device->client.dialect->semantics.typed_int64;
  if (image)
    buffer.add_vertex(
      extent(), transform(), device && device->services.graphics && device->services.graphics->subpixel_rendering()
    );
}

auto List::freeze_vertices() -> void {
  buffer.sx = device && device->client.dialect && device->client.dialect->semantics.typed_int64;
  buffer.close_vertex();
  if (buffer.sx) render_tint = buffer.color;
  position_ = {};
  angle_    = {};
  scale_    = {1, 1, 1};
}

auto Text::measure() -> void {
  if (!device || !device->layout || !device->services.graphics) return;
  auto& graphics = *device->services.graphics;
  if (!b_change_ && atlas_epoch == graphics.atlas.epoch() && raster_scale == graphics.raster_scale()) return;
  auto out     = device->layout(text_.text, text_.options);
  text_info_   = std::move(out.info);
  obj_render_  = std::move(out.batch);
  atlas_epoch  = graphics.atlas.epoch();
  raster_scale = graphics.raster_scale();
  b_change_    = false;
}

auto Text::get_text_count_cu() -> std::vector<int> {
  measure();
  std::vector<int> result;
  result.reserve(text_info_.lines.size());
  for (auto const& line: text_info_.lines)
    result.push_back(
      static_cast<int>(std::ranges::min(line.codes.size(), static_cast<std::size_t>(std::numeric_limits<int>::max())))
    );
  return result;
}

auto Model::bone(std::string_view name) -> math::Mat4 {
  update_mesh(*this);
  return mesh_ ? mesh_->bone({io::wide_path(anime_), static_cast<double>(time_)}, name) : math::identity();
}

auto SpriteAnimation::advance() -> session::Rect {
  auto const& sequence{sequences.at(play.id)};
  auto const  index{play.reversed ? sequence.size() - 1 - play.index : play.index};
  auto const& frame{sequence[index]};
  if (++play.elapsed >= frame.length) {
    play.elapsed = 0;
    if (++play.index == sequence.size()) {
      play.index = 0;
      ++play.loops;
      if (play.limit > 0 && std::cmp_greater_equal(play.loops, play.limit)) play.active = false;
    }
  }
  return frame.source;
}

auto Object::run_frame_step() -> void {
  if (auto* sprite{prim_part()}; sprite && sprite->animation && sprite->animation->play.active)
    sprite->set_source_rectangle(sprite->animation->advance());
  if (tick) {
    auto invoke = tick;
    invoke();
    return;
  }
  if (kind != Class::trail) return;
  auto& trail = static_cast<Trail&>(*this).trail;
  if (auto target = manager_ ? manager_->get_object(id_relative_) : nullptr; target && target->kind == Class::mesh) {
    target->set_render_state();
    auto& model = static_cast<Model&>(*target);
    if (model.mesh_) trail.add_point(model.bone(name_relative_bone_));
  }
  trail.advance();
}

auto Object::set_render_state() -> void {
  if (!device || !device->services.graphics || !render_part_ || kind == Class::effect) return;
  auto& graphics = *device->services.graphics;
  bool  flat     = kind == Class::label || kind == Class::plane || kind == Class::list;
  if (kind == Class::mesh) {
    auto& model = static_cast<Model&>(*this);
    if (!model.mesh_) return;
    model.update_mesh(*this);
    model.mesh_->screen = model.b_coordinate_2d_;
  }
  graphics.lighting    = kind == Class::mesh;
  graphics.write_depth = !flat && b_z_write_;
  graphics.depth       = !flat && b_z_test_;
  if (!flat && kind != Class::trail && graphics.fog.enabled) graphics.fog.enabled = b_fog_enable_;
  graphics.set_blend(static_cast<unsigned>(type_blend_));
  graphics.cull = static_cast<unsigned>(mode_culling_);
}

auto Object::render_frame() -> void {
  if (!device || !device->services.graphics || !render_part_ || kind == Class::effect) return;
  if (render_target) device->with_render_target(render_target, [&] { draw_object(); });
  else draw_object();
}

auto Object::draw_object() -> void {
  auto&      graphics      = *device->services.graphics;
  auto const saved_filters = std::exchange(graphics.object_filters, filters);
  auto const fog           = graphics.fog.enabled;
  auto       modulate      = [](auto dst, auto src, std::uint32_t tint) {
    for (std::size_t i = 0; i < dst.size(); ++i) {
      std::uint32_t color{};
      for (unsigned shift = 0; shift < 32; shift += 8)
        color |= (((src[i].diffuse_color >> shift) & 255u) * ((tint >> shift) & 255u) / 255u) << shift;
      dst[i].diffuse_color = color;
    }
  };
  auto bind_instance = [&](ParticleInstance const& instance) {
    if (!shader || !shader->effect) return false;
    auto const& techniques = shader->effect->program.techniques;
    bool const  instanced  = std::ranges::any_of(techniques, [](auto const& technique) {
      return std::ranges::any_of(technique.passes, [](auto const& pass) {
        return std::ranges::any_of(pass.constants, [](auto const& field) { return field.name == "i_xyz_pos_x_scale"; });
      });
    });
    auto const& pose       = instance.pose;
    auto        radians    = [](float angle) { return static_cast<float>(math::to_radians(angle)); };
    shader->set(
      "i_z_ang_extra", math::Vec4{-radians(pose.angle_.z), instance.extra.x, instance.extra.y, instance.extra.z}
    );
    if (!instanced) return false;
    auto channel = [&](unsigned shift) { return static_cast<float>((instance.color >> shift) & 255u) / 255.f; };
    shader->set("i_color", math::Vec4{channel(16), channel(8), channel(0), channel(24)});
    shader->set("i_xyz_pos_x_scale", math::Vec4{pose.position_.x, pose.position_.y, pose.position_.z, pose.scale_.x});
    shader->set(
      "i_yz_scale_xy_ang", math::Vec4{pose.scale_.y, pose.scale_.z, -radians(pose.angle_.x), -radians(pose.angle_.y)}
    );
    return true;
  };
  if (kind == Class::plane || kind == Class::list || kind == Class::label) graphics.fog.enabled = false;
  set_render_state();
  auto*      camera   = device->services.camera2d;
  auto const subpixel = graphics.subpixel_rendering();
  auto       view     = camera && camera->b_enable_ ? camera->matrix(subpixel) : math::identity();
  auto*      matrix   = default_transform && camera && camera->b_enable_ ? &view : nullptr;
  if (auto* prim = prim_part()) {
    auto* texture = prim->image ? prim->image->data.get() : nullptr;
    auto  draw    = [&](session::VertexStream stream, runtime::VertexContext context = {}) {
      if (!prim->indices.empty()) {
        if (std::ranges::any_of(prim->indices, [&](std::uint16_t i) {
          return std::cmp_greater_equal(i, prim->get_vertex_count());
        }))
          return;
        stream.indices = prim->indices;
        stream.count   = session::primitive_count(stream.primitive, static_cast<int>(stream.indices.size()));
      }
      context.tint = render_tint;
      device->draw(stream, texture, shader, context);
    };
    if (prim->flat()) {
      auto&               plane = static_cast<Plane&>(*this);
      runtime::RenderHost host{graphics, plane.camera ? matrix : nullptr};
      auto& active = kind == Class::list && !plane.buffer.count && graphics.target ? static_cast<List&>(*this).previous
                                                                                   : plane.buffer;
      auto  emit   = [&](auto& buffer, session::Transform3D const& pose) {
        if (vertex_shader && shader) {
          auto world{kind == Class::list && !buffer.closed ? math::identity() : pose.calculate_world_matrix()};
          if (host.camera) world = math::mul(world, *host.camera);
          draw(
            buffer.stream(prim->topology, buffer.vertices(), plane.item_quads), {.world = &world, .camera = host.camera}
          );
        } else draw(host.expand(buffer, pose, {prim->topology, kind == Class::list, plane.item_quads}));
      };
      if (auto* list = prim->particles.get()) {
        auto buffer = active;
        for (auto const& instance: list->instances.empty() && graphics.target ? list->previous : list->instances) {
          if (bind_instance(instance)) {
            draw(active.stream(prim->topology, active.vertices(), plane.item_quads), {.camera = host.camera});
            continue;
          }
          modulate(buffer.vertices(), active.vertices(), instance.color);
          emit(buffer, instance.pose);
        }
      } else {
        auto const pose{default_transform ? transform() : session::Transform3D{}};
        if (kind == Class::list && active.sx && active.closed && session::get_color_a(active.color) < 255) {
          auto tinted{active};
          modulate(tinted.vertices(), active.vertices(), active.color | 0xffffffu);
          emit(tinted, pose);
        } else emit(active, pose);
      }
    } else {
      auto& space = static_cast<Space&>(*this);
      auto  pose  = transform();
      if (kind == Class::trail) {
        static_cast<Trail&>(*this).trail.generate(space.buffer, texture ? texture->get_width() : 1);
        pose = {};
      } else if (
        auto target = manager_ ? manager_->get_object(id_relative_) : nullptr; target && target->kind == Class::mesh
      )
        pose.mat_relative_ = static_cast<Model&>(*target).bone(name_relative_bone_);
      auto const* facing{space.billboard ? &graphics.view : nullptr};
      auto        emit = [&](auto& buffer) {
        draw(buffer.stream(prim->topology, buffer.vertices()), {.world = &graphics.world, .spatial = true});
      };
      if (auto* list = prim->particles.get()) {
        auto       buffer{space.buffer};
        auto const previous{graphics.world};
        auto const rotation{space.buffer.world({}, facing)};
        for (auto const& instance: list->instances.empty() && graphics.target ? list->previous : list->instances) {
          if (bind_instance(instance)) {
            graphics.world = rotation;
            emit(space.buffer);
            continue;
          }
          // The row-vector CPU rotations already match the negated angles in the instance shader.
          graphics.world = instance.pose.local(&rotation);
          modulate(buffer.vertices(), space.buffer.vertices(), instance.color);
          emit(buffer);
        }
        graphics.world = previous;
      } else {
        graphics.world = default_transform ? space.buffer.world(pose, facing) : math::identity();
        emit(space.buffer);
      }
    }
  } else if (kind == Class::label) {
    auto& label = static_cast<Text&>(*this);
    label.measure();
    label.obj_render_.draw(
      {graphics, label.text_.camera ? matrix : nullptr},
      {subpixel ? position_.x : static_cast<float>(pixel(position_.x)),
       subpixel ? position_.y : static_cast<float>(pixel(position_.y)),
       angle_,
       scale_,
       label.center_,
       label.text_.color,
       label.b_auto_center_},
      [&](session::VertexStream stream, runtime::TextureEntry const* texture) {
      device->draw(stream, texture, shader, {.tint = render_tint});
    }
    );
  } else if (kind == Class::mesh) {
    auto& model = static_cast<Model&>(*this);
    if (auto mesh = model.mesh_) {
      auto effect = shader ? shader : mesh->skin;
      if (!shader && effect) effect->technique("BasicTec");
      auto const  previous = graphics.light;
      auto const  enabled = graphics.lighting, specular_enabled = graphics.specular;
      auto const& lighting = model.lighting;
      if (lighting.settings) {
        graphics.lighting = lighting.settings->enabled;
        graphics.specular = lighting.settings->specular;
      }
      graphics.light.diffuse   = lighting.diffuse.value_or(previous.diffuse);
      graphics.light.ambient   = lighting.ambient.value_or(previous.ambient);
      graphics.light.specular  = lighting.highlight.value_or(previous.specular);
      graphics.light.direction = lighting.direction.value_or(previous.direction);
      mesh->draw(
        {
          {                   graphics,                           matrix},
          {io::wide_path(model.anime_), static_cast<double>(model.time_)},
          effect.get()
      },
        [&](session::VertexStream stream, runtime::TextureEntry const* texture) {
        device->draw(stream, texture, effect, {.world = &graphics.world, .tint = render_tint, .spatial = true});
      }
      );
      graphics.light    = previous;
      graphics.lighting = enabled;
      graphics.specular = specular_enabled;
    }
  }
  graphics.object_filters = saved_filters;
  if (fog) graphics.fog.enabled = true;
}

auto Objects::object_position(int id, math::Vec3& pos) -> bool {
  if (id < 0) return false;
  auto index = static_cast<unsigned>(id);
  if (is_sprite_slot(index)) pos = sprites_.position[row_index(index)];
  else if (is_body_slot(index))
    pos = {
      coordinate(body_axis_ref(id, false)), coordinate(body_axis_ref(id, true)), body_columns(index).z[row_index(index)]
    };
  else {
    auto* obj = render_at(id);
    if (!obj) return false;
    pos = obj->get_position();
  }
  return true;
}

auto Objects::insert_sprite(std::int64_t owner) -> int {
  auto id = add_sprite(owner, 1, 5, [this](unsigned index) { detach(index); });
  return std::in_range<int>(id) ? static_cast<int>(id) : -1;
}

auto Objects::add_object(Entry const& obj, bool active) -> int {
  auto id = insert(this, obj, active);
  if (id >= 0 && attached) attached(obj);
  return id;
}

auto Objects::add_object(int id, Entry const& obj, bool active) -> void {
  if (id >= 0) assign(*this, static_cast<unsigned>(id), obj, active);
}

auto Objects::delete_object(int id) -> void {
  sprite_filters.erase(id);
  slot_targets.erase(id);
  untransformed.erase(id);
  if (id >= 0 && std::cmp_less(id, exist_frames.size())) exist_frames[static_cast<unsigned>(id)] = 0;
  if (id < 0) return;
  auto index = static_cast<unsigned>(id);
  if (!is_existing_object(index)) return;
  auto handle = world_.current(index);
  if (deleted) deleted(id);
  if (!world_.valid(index, handle)) return;
  erase_object(index, [&](Slot slot, Entry const& obj) {
    if (is_shot_slot(index)) release_shot(index);
    else if (is_item_slot(index)) release_item(slot.row);
    else stop_sound(obj, *this);
  });
}

auto Objects::delete_object_by_script_id(std::int64_t owner) -> void {
  erase_owned(owner, [this](unsigned id) { delete_object(static_cast<int>(id)); });
}

auto Objects::clear_object() -> void {
  sprite_filters.clear();
  slot_targets.clear();
  untransformed.clear();
  exist_frames.clear();
  release_all(*this, [this](Entry const& obj) { stop_sound(obj, *this); });
}

auto Objects::advance_active() -> void {
  bool const extended = device && device->client.dialect && device->client.dialect->semantics.typed_int64;
  work_active(
    extended || worked, [this, extended](unsigned id, world::Handle ticket, world::Kind type, Entry const& object) {
    if (worked) worked(static_cast<int>(id), type == world::Kind::sprite ? 2 : object ? object->type_object_ : -1);
    if (object && world_.valid(id, ticket)) object->run_frame_step();
    if (extended) advance_frame(id, ticket);
  }
  );
}

auto Objects::work_object() -> void {
  bool const extended = device && device->client.dialect && device->client.dialect->semantics.typed_int64;
  if (
    !update(
      *this,
      [this] {
    if (active_step) active_step();
    else advance_active();
  },
      extended
    )
    && device
    && device->client.warn
  )
    device->client.warn(L"Sound reservation could not be started.");
  if (device && !device->rendering()) drain_transient();
}

auto Objects::drain_transient() -> void {
  if (!device || !device->client.dialect || !device->client.dialect->semantics.typed_int64) return;
  work_active(true, [](unsigned, world::Handle, world::Kind, Entry const& obj) {
    if (!obj) return;
    auto* prim = obj->prim_part();
    if (!prim) return;
    if (auto* list = prim->particles.get(); list && list->auto_clear) {
      list->previous.swap(list->instances);
      list->instances.clear();
    }
    if (obj->kind == Class::list) {
      auto& list = static_cast<List&>(*obj);
      if (list.auto_clear) {
        std::ranges::swap(list.previous, list.buffer);
        list.reset_vertex_count();
      }
    }
  });
}

auto Objects::prepare_render_object() -> void {
  if (auto invalid = prepare_render(); invalid && device && device->failure)
    device->failure("Render priority out of range [0,1]");
}

auto Objects::draw_slot(int id, engine::FunctionRef<void()> draw) -> void {
  if (!device || !device->services.graphics) return;
  auto&      filters{device->services.graphics->object_filters};
  auto const saved{filters};
  if (auto it{sprite_filters.find(id)}; it != sprite_filters.end()) filters = it->second;
  if (auto it{slot_targets.find(id)}; it != slot_targets.end()) device->with_render_target(it->second, draw);
  else draw();
  filters = saved;
}

namespace {
auto visual_pose(ecs::PoseKey key, session::Transform3D const& t, math::Mat4 camera) -> ecs::MotionSnapshot {
  auto const          position = ecs::Point{t.position_.x, t.position_.y};
  ecs::MotionSnapshot result{.key = key, .from = position, .to = position};
  result.pivot   = position + ecs::Point{camera.m[3][0], camera.m[3][1]};
  camera.m[3][0] = camera.m[3][1] = 0;
  result.angle                    = t.angle_.z * std::numbers::pi / 180.;
  result.scale_x                  = t.scale_.x;
  result.scale_y                  = t.scale_.y;
  if (t.angle_.x != 0 || t.angle_.y != 0 || camera.m != math::identity().m) result.freeze();
  return result;
}
}  // namespace

auto Objects::draw_sprite(unsigned id) -> void {
  if (!device || !device->services.graphics || !is_sprite_slot(id)) return;
  auto sprite = sprite_row(id);
  auto row    = sprite.row;
  auto type   = sprites_.primitive[row];
  if (type < 1 || type > 6) return;
  auto&      graphics  = *device->services.graphics;
  auto const fog       = graphics.fog.enabled;
  graphics.fog.enabled = false;
  graphics.lighting = graphics.write_depth = graphics.depth = false;
  graphics.set_blend(static_cast<unsigned>(sprites_.blend[row]));
  graphics.cull = static_cast<unsigned>(std::ranges::max(1, sprites_.flags[row].cull));
  auto* camera  = device->services.camera2d;
  bool  permit  = camera && camera->b_enable_ && sprites_.camera[row];
  if (untransformed.contains(static_cast<int>(id))) permit = false;
  auto const                                         subpixel = graphics.subpixel_rendering();
  auto                                               matrix   = permit ? camera->matrix(subpixel) : math::identity();
  session::VertexStorage<session::TransformedVertex> scratch;
  session::Transform3D                               pose{
    graphics.display_position(sprites_.position[row]), sprites_.angle[row], sprites_.scale[row]
  };
  if (untransformed.contains(static_cast<int>(id))) pose = {};
  auto src = session::Primitive2DBuffer::expand(
    sprite.vertices(), scratch, pose, permit ? &matrix : nullptr, true, subpixel, sprites_.flags[row].pivot_offset
  );
  auto& preview = graphics.preview;
  if (preview.capture && preview.valid) {
    preview.drawing = visual_pose(
      {
        .manager = reinterpret_cast<std::uintptr_t>(this),
        .epoch   = preview.epoch,
        .object  = {id, world_.current(id).generation}
    },
      pose,
      matrix
    );
  }
  auto effect        = sprites_.shader[row];
  auto topology      = static_cast<session::Primitive>(type);
  auto saved_filters = graphics.object_filters;
  if (auto it = sprite_filters.find(static_cast<int>(id)); it != sprite_filters.end())
    graphics.object_filters = it->second;
  device->draw(
    {topology, session::primitive_count(topology, sprite.get_vertex_count()), src.data(), {}, 0, !effect, false},
    sprites_.texture[row].get(),
    effect
  );
  preview.drawing.reset();
  graphics.object_filters = saved_filters;
  if (fog) graphics.fog.enabled = true;
}

auto Objects::draw_priority_bucket(int index, bool* cleared) -> void {
  if (index < 0 || static_cast<std::size_t>(index) >= buckets_.size() || !device || !device->services.graphics) return;
  auto& graphics = *device->services.graphics;
  graphics.break_sprites();
  draw_bucket(static_cast<std::size_t>(index), [&](unsigned id, world::Kind kind, Entry const& obj) {
    if (kind == world::Kind::sprite) return draw_slot(static_cast<int>(id), [&] { draw_sprite(id); });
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
    auto& preview = graphics.preview;
    if (
      preview.capture
      && preview.valid
      && (obj->stg_tag == Object::StgTag::player || obj->stg_tag == Object::StgTag::enemy || obj->kind == Class::plane)
    ) {
      if (obj->stg_tag == Object::StgTag::player) preview.drawing = preview.player;
      else if (obj->stg_tag != Object::StgTag::enemy) {
        auto*      camera    = device->services.camera2d;
        auto*      primitive = obj->prim_part();
        auto const matrix    = camera && camera->b_enable_ && primitive && static_cast<Plane*>(primitive)->camera
                               ? camera->matrix(graphics.subpixel_rendering())
                               : math::identity();
        preview.drawing      = visual_pose(
          {
            .manager = reinterpret_cast<std::uintptr_t>(this),
            .epoch   = preview.epoch,
            .object  = {id, world_.current(id).generation}
        },
          obj->transform(),
          matrix
        );
      } else {
        auto const it =
          std::ranges::lower_bound(preview.enemies, id, {}, [](auto const& pose) { return pose.key.object.id; });
        if (it != preview.enemies.end()) preview.drawing = *it;
      }
      if (
        !preview.drawing
        || preview.drawing->key.object.id != id
        || preview.drawing->key.object.generation != world_.current(id).generation
      )
        preview.drawing = ecs::MotionSnapshot{
          .key =
            {.manager = reinterpret_cast<std::uintptr_t>(this),
                  .epoch   = preview.epoch,
                  .object  = {id, world_.current(id).generation}},
          .hold = true
        };
      obj->render_frame();
      preview.drawing.reset();
    } else obj->render_frame();
  });
  graphics.break_sprites();
}

auto Objects::render_object() -> void {
  if (!device || !device->services.graphics) return;
  prepare_render_object();
  device->services.graphics->set_fog(
    buckets_.fog_enabled_, buckets_.fog_color_, {buckets_.fog_start_, buckets_.fog_end_}
  );
  draw_passes([this](int priority) { draw_priority_bucket(priority); });
}
}  // namespace engine::dx
