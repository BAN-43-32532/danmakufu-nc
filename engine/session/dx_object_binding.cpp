module dnc.engine.session.dx;
import std;
import dnc.engine.core.math;
import dnc.engine.sim.world;
import dnc.engine.session.render_session;
import dnc.engine.script.vm;
import dnc.engine.script.file;
import dnc.engine.audio.sound;

namespace engine::dx {
namespace {
auto vertex_color(Objects& table, int id, int index) -> std::uint32_t {
  auto read = [index](auto vertices) {
    return index >= 0 && std::cmp_less(index, vertices.size()) ? vertices[index].diffuse_color : 0xffffffffu;
  };
  if (table.is_sprite_slot(id)) return read(table.sprite_row(id).vertices());
  auto* obj{table.get_object_pointer(id)};
  auto* primitive{obj ? obj->prim_part() : nullptr};
  if (!primitive) return 0xffffffffu;
  if (primitive->flat()) return read(static_cast<Plane&>(*primitive).buffer.vertices());
  return read(static_cast<Space&>(*primitive).buffer.vertices());
}

auto copy_object(Ports const& ports, Object& source) -> Entry {
  Entry result;
  switch (source.kind) {
  case Class::basic    : result = dx_create<Object>(ports); break;
  case Class::plane    : result = dx_create<Plane>(ports); break;
  case Class::space    : result = dx_create<Space>(ports); break;
  case Class::billboard: result = dx_create<Billboard>(ports); break;
  case Class::effect   : result = dx_create<EffectObject>(ports); break;
  case Class::list     : {
    auto  list{dx_create<List>(ports)};
    auto& old{static_cast<List&>(source)};
    list->previous   = old.previous;
    list->auto_clear = old.auto_clear;
    result           = list;
    break;
  }
  case Class::trail: {
    auto trail{dx_create<Trail>(ports)};
    trail->trail = static_cast<Trail&>(source).trail;
    result       = trail;
    break;
  }
  case Class::mesh: {
    auto  mesh{dx_create<Model>(ports)};
    auto& old{static_cast<Model&>(source)};
    mesh->lighting         = old.lighting;
    mesh->anime_           = old.anime_;
    mesh->time_            = old.time_;
    mesh->color_           = old.color_;
    mesh->b_coordinate_2d_ = old.b_coordinate_2d_;
    if (old.mesh_) mesh->mesh_ = std::make_unique<Mesh>(*old.mesh_);
    result = mesh;
    break;
  }
  case Class::label: {
    auto  text{dx_create<Text>(ports)};
    auto& old{static_cast<Text&>(source)};
    text->text_          = old.text_;
    text->center_        = old.center_;
    text->b_auto_center_ = old.b_auto_center_;
    text->charset        = old.charset;
    result               = text;
    break;
  }
  case Class::sound: {
    auto  sound{dx_create<Sound>(ports)};
    auto& old{static_cast<Sound&>(source)};
    if (old.player_ && !sound->load(old.player_->get_path())) return {};
    sound->style_ = old.style_;
    result        = sound;
    break;
  }
  case Class::lines: {
    auto lines{dx_create<Lines>(ports)};
    lines->file_ = static_cast<Lines&>(source).file_;
    result       = lines;
    break;
  }
  case Class::binary: {
    auto file{dx_create<Binary>(ports)};
    file->file = static_cast<Binary&>(source).file;
    file->code = static_cast<Binary&>(source).code;
    result     = file;
    break;
  }
  }
  auto& dest{*result};
  dest.type_object_                         = source.type_object_;
  dest.requires_tick_                       = source.requires_tick_;
  dest.b_visible_                           = source.b_visible_;
  dest.pri_render_                          = source.pri_render_;
  static_cast<script::DxRenderState&>(dest) = static_cast<script::DxRenderState const&>(source);
  dest.render_target                        = source.render_target;
  dest.filters                              = source.filters;
  dest.vertex_shader                        = source.vertex_shader;
  dest.default_transform                    = source.default_transform;
  dest.render_tint                          = source.render_tint;
  if (source.shader) dest.set_shader(std::make_unique<Shader>(*source.shader));
  if (auto* from{source.prim_part()}) {
    auto& to{*dest.prim_part()};
    to.image    = from->image;
    to.topology = from->topology;
    to.indices  = from->indices;
    if (from->particles) to.particles = std::make_unique<ParticleList>(*from->particles);
    if (from->flat()) {
      auto& a{static_cast<Plane&>(*from)};
      auto& b{static_cast<Plane&>(to)};
      b.buffer     = a.buffer;
      b.camera     = a.camera;
      b.actor      = a.actor;
      b.item_quads = a.item_quads;
    } else {
      static_cast<Space&>(to).buffer    = static_cast<Space&>(*from).buffer;
      static_cast<Space&>(to).billboard = static_cast<Space&>(*from).billboard;
    }
  }
  return result;
}
}  // namespace

auto DxScript::Obj_Clone(int id) -> int {
  if (!check_run_in_main_thread()) return ID_INVALID;
  auto source{get_object(id)};
  if (!source || source->stg_tag != Object::StgTag::none) return ID_INVALID;
  auto copy{copy_object(ports_, *source)};
  if (!copy) return ID_INVALID;
  auto const result{add_object(copy, source->b_active_)};
  if (result == ID_INVALID) return result;
  copy->id_script_ = source->id_script_;
  auto&      frames{object_table().exist_frames};
  auto const age{Obj_GetExistFrame(id)};
  if (std::cmp_greater_equal(result, frames.size())) frames.resize(static_cast<std::size_t>(result) + 1);
  frames[result] = age;
  Obj_CopyValueTable(result, id, 0);
  Obj_CopyValueTableI(result, id, 0);
  return result;
}

auto DxScript::Obj_CopyValueTable(int dest, int source, int mode) -> std::int64_t {
  auto& table{object_table()};
  if (!table.is_existing_object(dest) || !table.is_existing_object(source)) return 0;
  auto& from{table.property_set_index(source)};
  auto& to{table.property_set_index(dest)};
  auto& store{table.properties_};
  if (mode == 0 && dest != source) store.release(to);
  std::int64_t count{};
  // Interned keys are dense. Copy before allocating a destination block can relocate the pool.
  for (unsigned key{1}; key <= table.last_property_key; ++key) {
    auto* value{store.locate(from, key, false)};
    if (!value) continue;
    ++count;
    if (dest == source || mode < 0 || mode > 2 || (mode == 2 && store.locate(to, key, false))) continue;
    auto saved{*value};
    *store.locate(to, key, true) = std::move(saved);
  }
  return count;
}

auto DxScript::Obj_CopyValueTableI(int dest, int source, int mode) -> std::int64_t {
  auto& table{object_table()};
  if (!table.is_existing_object(dest) || !table.is_existing_object(source)) return 0;
  auto& maps{table.integer_properties};
  if (mode == 0 && dest != source) maps.erase(dest);
  auto it{maps.find(source)};
  if (it == maps.end()) return 0;
  auto const& from{it->second};
  if (dest != source && mode >= 0 && mode <= 2) {
    auto& to{maps[dest]};
    for (auto const& [key, value]: from) {
      if (mode == 2) to.try_emplace(key, value);
      else to.insert_or_assign(key, value);
    }
  }
  return static_cast<std::int64_t>(from.size());
}

auto DxScript::Obj_GetExistFrame(int id) -> std::int64_t {
  auto& table{object_table()};
  return table.is_existing_object(id) && std::cmp_less(id, table.exist_frames.size()) ? table.exist_frames[id] : 0;
}

auto DxScript::Obj_SetParentScriptID(int id) -> void { Obj_SetParentScriptID(id, get_script_id()); }

auto DxScript::Obj_SetParentScriptID(int id, std::int64_t owner) -> void {
  auto&      table{object_table()};
  auto const slot{table.resolve_slot(id)};
  if (slot.body()) table.body_columns(slot).owner[slot.row] = owner;
  else if (slot.kind() == world::Kind::sprite) table.sprites_.owner[slot.row] = owner;
  else if (auto* obj{get_object_pointer(id)}) obj->id_script_ = owner;
}

auto DxScript::Obj_GetParentScriptID(int id) -> std::int64_t {
  auto&      table{object_table()};
  auto const slot{table.resolve_slot(id)};
  if (slot.body()) return table.body_columns(slot).owner[slot.row];
  if (slot.kind() == world::Kind::sprite) return table.sprites_.owner[slot.row];
  auto* obj{get_object_pointer(id)};
  return obj ? obj->id_script_ : ID_SCRIPT_FREE;
}

auto DxScript::ObjParticleList_ClearInstance(int id) -> void {
  if (auto* list{particle(id)}) {
    list->instances.clear();
    list->previous.clear();
  }
}

auto DxScript::ObjParticleList_SetAutoClearInstance(int id, bool enable) -> void {
  if (auto* list{particle(id)}) list->auto_clear = enable;
}

auto DxScript::ObjPrim_GetPrimitiveType(int id) -> int {
  auto& table{object_table()};
  if (table.is_sprite_slot(id)) return table.sprites_.primitive[table.row_index(id)];
  auto* obj{get_object_pointer(id)};
  auto* prim{obj ? obj->prim_part() : nullptr};
  return prim ? static_cast<int>(prim->topology) : 0;
}

auto DxScript::ObjPrim_GetTexture(int id) -> std::string {
  auto&               table{object_table()};
  runtime::TextureRef texture;
  if (table.is_sprite_slot(id)) texture = table.sprites_.texture[table.row_index(id)];
  else if (auto* obj{get_object_pointer(id)}) {
    if (auto* prim{obj->prim_part()}; prim && prim->image) texture = prim->image->data;
  }
  return texture ? texture->get_name() : std::string{};
}

auto DxScript::ObjPrim_GetVertexAlpha(int id, int index) -> int {
  auto const color{vertex_color(object_table(), id, index)};
  return session::get_color_a(color);
}

auto DxScript::ObjPrim_GetVertexColorHex(int id, int index) -> int {
  auto const color{vertex_color(object_table(), id, index)};
  return static_cast<int>(color & 0xffffffu);
}

auto DxScript::ObjPrim_GetVertexColor(int id, int index) -> ScriptValue {
  auto const color{vertex_color(object_table(), id, index)};
  return ColorHexToARGB(color, COLOR_PERMUTE_RGB);
}

auto DxScript::ObjRender_GetColor(int id) -> ScriptValue {
  return ColorHexToARGB(object_table().renderable(id) ? render_color(id) : 0xffffffffu, COLOR_PERMUTE_RGB);
}

auto DxScript::ObjRender_Render(int id) -> void {
  auto& table{object_table()};
  if (!check_run_in_main_thread()) return;
  if (table.is_sprite_slot(id)) return table.draw_slot(id, [&] { table.draw_sprite(id); });
  if (auto* obj{table.render_at(id)}) obj->render_frame();
}

auto DxScript::ObjRender_SetEnableDefaultTransformMatrix(int id, bool enable) -> void {
  auto& table{object_table()};
  if (auto* obj{table.render_at(id)}) obj->default_transform = enable;
  else if (enable) table.untransformed.erase(id);
  else if (table.renderable(id)) table.untransformed.insert(id);
}

auto DxScript::ObjRender_SetRelativeObject(int id, int parent) -> void {
  if (auto* obj{object_table().render_at(id)}; obj && parent != id && object_table().renderable(parent))
    obj->set_relative_object(parent, {});
}

auto DxScript::ObjRender_SetTextureFilter(int id, int min, int mag, int mip) -> void {
  set_filter(id, 0, min);
  set_filter(id, 1, mag);
  set_filter(id, 2, mip);
}

auto DxScript::ObjText_GetText(int id) -> std::string {
  auto* obj{dx_cast<Text>(ports_, get_object_pointer(id))};
  return obj ? obj->text_.get_text() : std::string{};
}

auto DxScript::ObjText_SetFixedWidth(int id, int width) -> void {
  if (auto* obj{dx_cast<Text>(ports_, get_object_pointer(id))}) obj->set_fixed_width(width);
}

auto DxScript::ObjText_SetVerticalAlignment(int id, int alignment) -> void {
  if (auto* obj{dx_cast<Text>(ports_, get_object_pointer(id))}) {
    if (alignment == SX_ALIGNMENT_CENTER) obj->set_vertical_alignment(ALIGNMENT_CENTER);
    else if (alignment == ALIGNMENT_TOP || alignment == ALIGNMENT_BOTTOM) obj->set_vertical_alignment(alignment - 1);
  }
}

auto DxScript::ObjText_SetVertexColor(int id, std::int64_t color) -> void {
  if (auto* obj{dx_cast<Text>(ports_, get_object_pointer(id))}) obj->set_vertex_tint(static_cast<std::uint32_t>(color));
}

auto DxScript::ObjMesh_SetColor(int id, std::int64_t color) -> void {
  auto const c{static_cast<std::uint32_t>(color)};
  if (auto* obj{dx_cast<Model>(ports_, get_object_pointer(id))})
    obj->set_rgb_components(session::get_color_r(c), session::get_color_g(c), session::get_color_b(c));
}

auto DxScript::ObjFileB_GetLastRead(int id) -> std::int64_t {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj ? static_cast<std::int64_t>(obj->file.last_read_size()) : 0;
}

auto DxScript::ObjFileB_WriteBoolean(int id, bool value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_bool(value) ? 1 : 0;
}

auto DxScript::ObjFileB_WriteByte(int id, int value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_u8(static_cast<std::uint8_t>(value)) ? 1 : 0;
}

auto DxScript::ObjFileB_WriteShort(int id, int value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_i16(static_cast<std::int16_t>(value)) ? 2 : 0;
}

auto DxScript::ObjFileB_WriteInteger(int id, int value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_i32(value) ? 4 : 0;
}

auto DxScript::ObjFileB_WriteLong(int id, std::int64_t value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_i64(value) ? 8 : 0;
}

auto DxScript::ObjFileB_WriteFloat(int id, double value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_f32(static_cast<float>(value)) ? 4 : 0;
}

auto DxScript::ObjFileB_WriteDouble(int id, double value) -> int {
  auto* obj{dx_cast<Binary>(ports_, get_object_pointer(id))};
  return obj && obj->file.write_f64(value) ? 8 : 0;
}
}  // namespace engine::dx
