module dnc.engine.stg.game;
import std;

namespace ranges = std::ranges;

namespace engine::stg::game {
namespace {
struct BlendMapping {
  int mode, render;
};

// Clip-origin translation cancels in screen-space deltas. Rotation or zoom
// needs the same proof for every member of the contact group.
auto translation_only(math::Mat4 transform) -> bool {
  if (!std::isfinite(transform.m[3][0]) || !std::isfinite(transform.m[3][1])) return false;
  transform.m[3][0] = transform.m[3][1] = 0;
  return transform.m == math::identity().m;
}

auto extended_shots() -> bool {
  auto const& dialect = context().client.dialect;
  return dialect && dialect->semantics.typed_int64;
}
}  // namespace

auto OrderedSprites::select(int mode, Texture const& texture, dx::Image const& target, dx::Effect const& effect)
  -> QuadBatchBuilder* {
  if (mode <= DirectGraphics::MODE_BLEND_NONE || std::cmp_greater_equal(mode, layers_.size())) return nullptr;
  auto&       layer      = layers_[static_cast<std::size_t>(mode)];
  auto&       runs       = layer.runs;
  auto&       materials  = layer.materials;
  auto const* last       = runs.empty() ? nullptr : &runs.back();
  auto const* prior      = last && last->material ? &materials[last->material - 1] : nullptr;
  layer.batch.parameters = nullptr;
  if (!target && !effect) {
    if (!last || prior || last->texture != &texture)
      runs.push_back({.texture = &texture, .first = layer.batch.vertices.size()});
  } else {
    auto vertex = false;
    if (effect && effect->effect) {
      auto const& program = effect->effect->program;
      if (auto tech = effect->parameters().select(program); tech && *tech < program.techniques.size()) {
        auto const& passes = program.techniques[*tech].passes;
        // Pixel-only passes can use object semantics too. A multi-pass
        // technique must finish one object before starting the next.
        vertex             = passes.size() > 1
                          || (!passes.empty()
                              && (!passes.front().vertex.empty() || ranges::any_of(passes.front().constants, [](auto const& field) {
          return field.semantic == "ICOLOR" || field.semantic == "WORLD" || field.semantic == "VIEWPROJECTION";
        })));
      }
    }
    // Keep per-object constants distinct even for adjacent shots using one effect.
    if (vertex || !prior || last->texture != &texture || prior->target != target || prior->effect != effect) {
      auto& material = materials.emplace_back(Material{.target = target, .effect = effect, .vertex = vertex});
      runs.push_back({.texture = &texture, .first = layer.batch.vertices.size(), .material = materials.size()});
      if (vertex) layer.batch.parameters = &material.parameters;
    }
  }
  return &layer.batch;
}

auto OrderedSprites::submit(bool item) -> void {
  constexpr std::array order{
    DirectGraphics::MODE_BLEND_ADD_ARGB,
    DirectGraphics::MODE_BLEND_ADD_RGB,
    DirectGraphics::MODE_BLEND_SHADOW,
    DirectGraphics::MODE_BLEND_MULTIPLY,
    DirectGraphics::MODE_BLEND_SUBTRACT,
    DirectGraphics::MODE_BLEND_INV_DESTRGB,
    DirectGraphics::MODE_BLEND_ALPHA,
    DirectGraphics::MODE_BLEND_ALPHA_INV
  };
  static_assert(order.size() == DirectGraphics::MODE_BLEND_ALPHA_INV);
  for (auto mode: order) {
    auto& layer = layers_[mode];
    auto& runs  = layer.runs;
    if (runs.empty()) continue;
    auto& vertices = layer.batch.vertices;
    context().set_blend_mode(mode);
    for (std::size_t i{}; i < runs.size(); ++i) {
      auto const [texture, first, material] = runs[i];
      auto const last                       = i + 1 == runs.size() ? vertices.size() : runs[i + 1].first;
      if (last <= first) continue;
      auto const* state = material ? &layer.materials[material - 1] : nullptr;
      auto        emit  = [&] {
        session::VertexStream stream{
          session::Primitive::triangles,
          static_cast<int>((last - first) / 3),
          vertices.data() + first,
          {},
          0,
          item,
          false
        };
        auto* host = context().services.graphics;
        if (!state || !state->vertex || !host) {
          if (host && host->preview.capture && !layer.batch.motion.empty()) {
            auto& preview = host->preview;
            if (first % 6 || last % 6 || layer.batch.motion.size() < last / 6) preview.valid = false;
            else preview.pending = std::span{layer.batch.motion}.subspan(first / 6, (last - first) / 6);
          }
          context().draw(stream, texture->data.get(), state ? state->effect : dx::Effect{});
          if (host) host->preview.pending = {};
          return;
        }
        auto const& fx      = *state->effect;
        auto const& program = fx.effect->program;
        auto const  tech    = fx.parameters().select(program);
        if (!tech || *tech >= program.techniques.size()) return;
        auto const&            passes = program.techniques[*tech].passes;
        runtime::VertexContext constants{.world = &state->parameters.world, .tint = state->parameters.tint};
        auto                   previous = std::move(host->binding);
        for (std::size_t pass{}; pass < passes.size(); ++pass) {
          auto const& code = passes[pass];
          if (!fx.bind(*host, fx.effect, static_cast<int>(pass), constants)) continue;
          if (!code.vertex.empty()) {
            context().draw(stream, texture->data.get(), {});
            continue;
          }
          auto const values = constants.constants(*host);
          fx.parameters().constants(code, host->binding.cbuffer_bytes, &values);
          auto                                      draw = stream;
          // Without a vertex program, transform a local quad exactly once.
          // Long ribbons already carry screen-space nodes and identity WORLD.
          std::array<session::TransformedVertex, 6> quad;
          if (last - first == quad.size()) {
            for (auto k = 0uz; k < quad.size(); ++k) {
              auto& v       = quad[k];
              v             = vertices[first + k];
              v.position.x += .5f;
              v.position.y += .5f;
              v.position    = math::mul(v.position, state->parameters.world);
              v.position.x -= .5f;
              v.position.y -= .5f;
            }
            draw.vertices = quad.data();
          }
          context().draw(draw, texture->data.get(), {});
        }
        host->binding = std::move(previous);
      };
      if (state && state->target && context().is_allow_render_target_change())
        context().with_render_target(state->target, emit);
      else emit();
    }
    layer.batch.parameters = nullptr;
    layer.materials.clear();
    layer.batch.clear();
    runs.clear();
  }
}

StgShotManager::StgShotManager(StgStageController* stage_controller) {
  if (extended_shots()) {
    list_delete_event_enable_.set();
    auto const& client{context().client};
    early_sx = client.dialect && client.dialect->semantics.early_ph3sx_delete_event;
  }
  stage_controller_      = stage_controller;
  list_player_shot_data_ = std::make_unique<StgShotDataList>();
  list_enemy_shot_data_  = std::make_unique<StgShotDataList>();
}

auto StgShotManager::add_shot(ShotView obj) -> void {
  if (std::exchange(obj.data.rules[obj.row].registered, true)) return;
  list_obj_.push_back({obj.object_id, obj.objects->retain_item(obj.object_id)});
}

auto StgShotManager::run_frame_step() -> void {
  auto& world = *stage_controller_->get_main_object_manager();
  engine::stg::sweep_shots(list_obj_, world);
}

auto StgShotManager::render_frame(int target_priority) -> void {
  bool const      extended = extended_shots();
  DirectGraphics* graphics = &context();
  if (filter && graphics->control.texture_filter) graphics->control.texture_filter(*filter);
  graphics->set_z_buffer_enable(false);
  graphics->set_z_write_enable(false);
  graphics->set_culling_mode(D3DCULL_NONE);
  graphics->set_lighting_enable(false);
  bool fog_enabled{};
  fog_enabled = graphics->is_fog_enable();
  if (fog_enabled) graphics->set_fog_enable(false);
  auto*              camera     = &graphics->plane();
  auto*              session    = graphics->services.graphics;
  bool const         subpixel   = session && session->subpixel_rendering();
  bool const         snap       = session && session->snap_centers();
  engine::math::Mat4 mat_camera = camera->matrix(subpixel);
  auto&              world      = *stage_controller_->get_main_object_manager();
  for (std::size_t i = 0; i < list_obj_.size(); ++i) {
    auto& entry = list_obj_[i];
    if (!world.matches_generation(static_cast<unsigned>(entry.id), entry.ticket)) continue;
    ShotView obj(world, entry.id);
    if (obj->is_deleted()) continue;
    if (!obj->is_active()) continue;
    if (obj->get_render_priority_i() != target_priority) continue;
    obj->render_on_shot_manager(
      mat_camera,
      subpixel,
      snap,
      extended ? &queues_[obj->get_owner_type() == ShotView::OWNER_PLAYER ? 0u : 1u] : nullptr
    );
  }
  if (extended) {
    for (auto& queue: queues_) queue.submit(false);
  } else {
    int                  count_blend_type = StgShotDataList::RENDER_TYPE_COUNT;
    constexpr std::array blend_setting{
      DirectGraphics::MODE_BLEND_ADD_ARGB,
      DirectGraphics::MODE_BLEND_ADD_RGB,
      DirectGraphics::MODE_BLEND_MULTIPLY,
      DirectGraphics::MODE_BLEND_SUBTRACT,
      DirectGraphics::MODE_BLEND_INV_DESTRGB,
      DirectGraphics::MODE_BLEND_SHADOW,
      DirectGraphics::MODE_BLEND_ALPHA_INV,
      DirectGraphics::MODE_BLEND_ALPHA
    };
    constexpr std::array type_render{
      StgShotDataList::RENDER_ADD_ARGB,
      StgShotDataList::RENDER_ADD_RGB,
      StgShotDataList::RENDER_MULTIPLY,
      StgShotDataList::RENDER_SUBTRACT,
      StgShotDataList::RENDER_INV_DESTRGB,
      StgShotDataList::RENDER_SHADOW,
      StgShotDataList::RENDER_ALPHA_INV,
      StgShotDataList::RENDER_ALPHA
    };
    static_assert(blend_setting.size() == StgShotDataList::RENDER_TYPE_COUNT);
    static_assert(type_render.size() == StgShotDataList::RENDER_TYPE_COUNT);
    for (int i_blend = 0; i_blend < count_blend_type; i_blend++) {
      graphics->set_blend_mode(blend_setting[static_cast<std::size_t>(i_blend)]);
      auto* list_player = list_player_shot_data_->get_renderer_list(type_render[static_cast<std::size_t>(i_blend)]);
      int   i_render    = 0;
      for (i_render = 0; std::cmp_less(i_render, list_player->size()); i_render++)
        (list_player->at(static_cast<std::size_t>(i_render)))->render_frame();
      auto* list_enemy = list_enemy_shot_data_->get_renderer_list(type_render[static_cast<std::size_t>(i_blend)]);
      for (i_render = 0; std::cmp_less(i_render, list_enemy->size()); i_render++)
        (list_enemy->at(static_cast<std::size_t>(i_render)))->render_frame();
    }
  }
  if (fog_enabled) graphics->set_fog_enable(true);
  if (filter && graphics->control.texture_filter) graphics->control.texture_filter(std::nullopt);
}

auto StgShotManager::regist_intersection_target() -> void {
  auto&      world    = *stage_controller_->get_main_object_manager();
  auto&      extras   = world.shot_extras();
  bool const extended = extended_shots();
  for (auto const& entry: list_obj_) {
    if (!world.matches_generation(static_cast<unsigned>(entry.id), entry.ticket)) continue;
    ShotView obj{world, entry.id};
    if (!obj.valid() || !obj.is_active()) continue;
    // Registration has no script callbacks. Contacts own the record once materialized.
    if (auto* hit = extras.contacts.find(static_cast<unsigned>(entry.id))) (*hit)->clear_intersected();
    else if (auto* record = extras.records.find(static_cast<unsigned>(entry.id))) record->clear_intersected();
    obj.regist_intersection_target(extended);
  }
}

auto StgShotManager::load_player_shot_data(std::string const& path, bool reload) -> bool {
  return list_player_shot_data_->add_shot_data_list(path, reload);
}

auto StgShotManager::load_enemy_shot_data(std::string const& path, bool reload) -> bool {
  return list_enemy_shot_data_->add_shot_data_list(path, reload);
}

auto StgShotManager::get_shot_auto_delete_clip_rect() -> RECT {
  std::shared_ptr<StgStageInformation> stage_details = stage_controller_->get_stage_information();
  RECT                                 rc_stg_frame  = stage_details->get_stg_frame_rect();
  RECT                                 rc_clip       = stage_details->get_shot_auto_delete_clip();
  int                                  width         = rc_stg_frame.right - rc_stg_frame.left;
  int                                  height        = rc_stg_frame.bottom - rc_stg_frame.top;
  rc_clip.right                                     += width;
  rc_clip.bottom                                    += height;
  return rc_clip;
}

namespace {
auto locations(StgStageScriptObjectManager& world) {
  return [&world](auto e) -> std::optional<engine::stg::ShotLocation> {
    if (!world.matches_generation(static_cast<unsigned>(e.id), e.ticket)) return {};
    ShotView shot(world, e.id);
    if (shot.is_deleted()) return {};
    return engine::stg::ShotLocation{
      {extended_shots() ? std::trunc(shot.get_position_x()) : shot.get_position_x(),
       extended_shots() ? std::trunc(shot.get_position_y()) : shot.get_position_y()},
      shot.get_life(),
      shot.get_owner_type(),
      shot.resistant()
    };
  };
}
}  // namespace

auto ShotView::removal_weight() const -> std::int64_t {
  if (form() == Beam::normal) return 1;
  auto const i        = slot();
  auto const distance = static_cast<float>(data.lasers.item_spacing[i]);
  if (!(distance > 0.f)) return 0;
  return number<std::int64_t>(std::floor(static_cast<float>(data.lasers.length[i]) / distance));
}

auto StgShotManager::delete_in_circle(AreaRequest request) -> std::int64_t {
  auto const   manager = stage_controller_->get_main_object_manager();
  auto&        world   = *manager;
  auto const   mode    = engine::stg::removal_mode(request.action);
  std::int64_t count{};
  engine::stg::ShotArea{
    .owner     = request.owner,
    .center    = {static_cast<double>(request.cx), static_cast<double>(request.cy)},
    .radius    = request.radius,
    .protect   = request.type == DEL_TYPE_SHOT,
    .extended  = extended_shots(),
    .unbounded = request.unbounded
  }
    .visit(list_obj_, locations(world), [&](int id) {
    ShotView shot{world, id};
    if (request.count) count += shot.removal_weight();
    using enum engine::stg::Removal;
    switch (mode) {
    case immediate: shot.delete_immediate(); break;
    case fade     : shot.start_fade_delete(); break;
    case to_item  : shot.convert_to_item(); break;
    default       : break;
    }
  });
  return count;
}

auto StgShotManager::get_shot_id_in_circle(int owner, int cx, int cy, int radius) -> std::vector<int> {
  std::vector<int> ids;
  engine::stg::ShotArea{
    owner, {static_cast<double>(cx), static_cast<double>(cy)},
     static_cast<double>(radius), false, extended_shots()
  }
    .visit(list_obj_, locations(*stage_controller_->get_main_object_manager()), [&](int id) { ids.push_back(id); });
  return ids;
}

auto StgShotManager::shot_ids(int owner, bool lasers) -> std::vector<int> {
  std::vector<int> ids;
  auto&            world = *stage_controller_->get_main_object_manager();
  for (auto const& entry: list_obj_) {
    if (!world.matches_generation(static_cast<unsigned>(entry.id), entry.ticket)) continue;
    ShotView shot{world, entry.id};
    if (shot.valid() && !shot.is_deleted() && (owner == ShotView::OWNER_NULL || owner == shot.get_owner_type()))
      if (!lasers || shot.form() != ShotView::Beam::normal) ids.push_back(entry.id);
  }
  return ids;
}

auto StgShotManager::get_shot_count(int owner_filter) -> int {
  int   res   = 0;
  auto& world = *stage_controller_->get_main_object_manager();
  for (std::size_t i = 0; i < list_obj_.size(); ++i) {
    auto& entry = list_obj_[i];
    if (!world.matches_generation(static_cast<unsigned>(entry.id), entry.ticket)) continue;
    ShotView obj(world, entry.id);
    if (obj->is_deleted()) continue;
    if (owner_filter != ShotView::OWNER_NULL && obj->get_owner_type() != owner_filter) continue;
    res++;
  }
  return res;
}

auto StgShotManager::visible_priorities() const -> RenderPriorities {
  auto const world = stage_controller_ ? stage_controller_->get_main_object_manager() : nullptr;
  if (!world) return {};
  RenderPriorities result(world->get_render_bucket_capacity());
  for (auto const& entry: list_obj_) {
    if (!world->matches_generation(static_cast<unsigned>(entry.id), entry.ticket)) continue;
    ShotView shot(*world, entry.id);
    if (shot.valid() && !shot.is_deleted()) result.mark(shot.get_render_priority_i());
  }
  return result;
}

auto StgShotManager::set_delete_event_enable_by_type(int type, bool enabled) -> void {
  int bit = 0;
  if (stage_event(18) == 20) type -= 2;
  switch (type) {
  case StgStageShotScript::EV_DELETE_SHOT_IMMEDIATE: bit = StgShotManager::BIT_EV_DELETE_IMMEDIATE; break;
  case StgStageShotScript::EV_DELETE_SHOT_TO_ITEM  : bit = StgShotManager::BIT_EV_DELETE_TO_ITEM; break;
  case StgStageShotScript::EV_DELETE_SHOT_FADE     : bit = StgShotManager::BIT_EV_DELETE_FADE; break;
  default                                          : return;
  }
  if (enabled) {
    list_delete_event_enable_.set(static_cast<std::size_t>(bit));
  } else {
    list_delete_event_enable_.reset(static_cast<std::size_t>(bit));
  }
}

auto StgShotManager::is_delete_event_enable(int bit) -> bool {
  return bit >= 0 && bit < BIT_EV_DELETE_COUNT && list_delete_event_enable_[static_cast<std::size_t>(bit)];
}

auto StgShotDataList::add_shot_data_list(std::string const& path, bool reload) -> bool {
  if (!reload && list_read_path_.find(path) != list_read_path_.end()) return true;
  auto source = context().stage_text ? context().stage_text(path, reload) : std::string{};
  if (source.empty()) {
    auto reader = context().get_file_reader(path);
    if (!reader || !reader->open_stream()) {
      fail(ErrorUtility::get_file_not_found_error_message(path));
      return false;
    }
    source = reader->read_all_string();
  }
  auto loaded = engine::stg::parse_shot_data(source, path, table_, [&](std::string const& path_image) {
    std::shared_ptr<Texture> texture = std::make_unique<Texture>();
    texture->device                  = &context();
    bool texture_loaded              = texture->create_from_file(path_image);
    if (!texture_loaded) return -1;
    int texture_slot_index = -1;
    for (int i_texture = 0; std::cmp_less(i_texture, list_texture_.size()); i_texture++) {
      std::shared_ptr<Texture> t_search = list_texture_[static_cast<std::size_t>(i_texture)];
      if (t_search->data && texture->data && t_search->data->name == texture->data->name) {
        texture_slot_index = i_texture;
        break;
      }
    }
    if (texture_slot_index < 0) {
      texture_slot_index = static_cast<int>(list_texture_.size());
      list_texture_.push_back(texture);
      for (int i_render = 0; std::cmp_less(i_render, list_renderer_.size()); i_render++) {
        auto render = std::make_unique<StgShotRenderer>();
        render->set_texture(texture);
        list_renderer_[static_cast<std::size_t>(i_render)].push_back(std::move(render));
      }
    }
    return texture_slot_index;
  }, extended_shots());
  if (!loaded) {
    Logger::write_error(
      std::format(
        "Failed to load shot data: {}\r\n\t[Line={}] ({})",
        PathProperty::reduce_module_directory(path).c_str(),
        table_.error_line,
        loaded.error().c_str()
      )
    );
    return false;
  }
  for (auto id: table_.updated) list_data_.put(id, std::make_unique<StgShotData>(this, table_.entries[id]));
  list_read_path_.insert(path);
  Logger::write_top(std::format("Loaded shot data: {}", PathProperty::reduce_module_directory(path).c_str()));
  return true;
}

auto StgShotData::get_texture() -> std::shared_ptr<Texture> const& {
  return list_shot_data_->get_texture(entry_->texture_index);
}

auto StgShotData::get_renderer() -> StgShotRenderer* {
  StgShotRenderer* res = get_renderer_from_graphics_blend_type(entry_->render_blend);
  return res;
}

auto StgShotData::get_renderer(int type) -> StgShotRenderer* {
  return list_shot_data_->get_renderer({.texture = entry_->texture_index, .blend = type});
}

auto StgShotData::get_renderer_from_graphics_blend_type(int blend_type) -> StgShotRenderer* {
  constexpr std::array<BlendMapping, 8> mapping{
    {
     {DirectGraphics::MODE_BLEND_ALPHA, StgShotDataList::RENDER_ALPHA},
     {DirectGraphics::MODE_BLEND_SHADOW, StgShotDataList::RENDER_SHADOW},
     {DirectGraphics::MODE_BLEND_ALPHA_INV, StgShotDataList::RENDER_ALPHA_INV},
     {DirectGraphics::MODE_BLEND_ADD_RGB, StgShotDataList::RENDER_ADD_RGB},
     {DirectGraphics::MODE_BLEND_ADD_ARGB, StgShotDataList::RENDER_ADD_ARGB},
     {DirectGraphics::MODE_BLEND_MULTIPLY, StgShotDataList::RENDER_MULTIPLY},
     {DirectGraphics::MODE_BLEND_SUBTRACT, StgShotDataList::RENDER_SUBTRACT},
     {DirectGraphics::MODE_BLEND_INV_DESTRGB, StgShotDataList::RENDER_INV_DESTRGB},
     }
  };
  for (auto [mode, render]: mapping)
    if (mode == blend_type) return list_shot_data_->get_renderer({.texture = entry_->texture_index, .blend = render});
  return nullptr;
}

auto StgShotRenderer::render_frame() -> void {
  if (batch.vertices.empty()) return;
  auto* host = context().services.graphics;
  if (host && host->preview.capture && !batch.motion.empty()) {
    if (batch.motion.size() * 6 != batch.vertices.size()) host->preview.valid = false;
    else host->preview.pending = batch.motion;
  }
  context().draw(
    {session::Primitive::triangles,
     static_cast<int>(batch.vertices.size() / 3),
     batch.vertices.data(),
     {},
     0,
     false,
     false},
    textures[0] ? textures[0]->data.get() : nullptr,
    {}
  );
  if (host) host->preview.pending = {};
  batch.clear();
}

ShotView::ShotView(StgStageScriptObjectManager& manager, int id):
  objects(&manager),
  stage_controller(manager.stage_owner()),
  object_id(id),
  row(manager.is_shot_slot(static_cast<unsigned>(id)) ? manager.row_index(static_cast<unsigned>(id)) : ~0u),
  data(manager.shots_) {}

auto ShotView::valid() const -> bool { return row != ~0u; }

auto ShotView::is_deleted() const -> bool {
  return !objects->is_shot_slot(static_cast<unsigned>(object_id))
      || objects->row_index(static_cast<unsigned>(object_id)) != row;
}

auto ShotView::is_active() const -> bool { return data.flags[row].active; }

auto ShotView::motion() -> MotionState* { return objects->movement_at(object_id); }

auto ShotView::get_render_priority_i() -> int {
  return number<int>(data.priority[row] * (objects->get_render_bucket_capacity() - 1) + .5);
}

auto ShotView::register_target() -> collision::OwnerRef {
  using enum collision::TargetType;
  stage_controller->get_intersection_manager()->world = objects;
  return {
    motion()->valid_motion() ? static_cast<unsigned>(object_id) : ~0u,
    objects->slot_ticket(static_cast<unsigned>(object_id)).generation,
    collision::OwnerKind::world_shot,
    data.side[row] == OWNER_PLAYER ? player_shot : enemy_shot,
    static_cast<unsigned char>(data.rules[row].erase ? collision::erase_shot : 0)
  };
}

ShotContact::ShotContact(StgStageScriptObjectManager& owner, int key):
  StgIntersectionObject(Kind::shot), world(&owner), id(key), ticket(owner.slot_ticket(static_cast<unsigned>(key))) {}

auto ShotContact::live() const -> bool { return world && world->matches_generation(static_cast<unsigned>(id), ticket); }

auto ShotContact::accept_hit(std::uint64_t enemy, bool commit) -> bool {
  // Retired contacts carry their original damage. Never consult a recycled slot.
  if (!live()) return true;
  auto* style = world->shot_extras().styles.find(static_cast<unsigned>(id));
  if (!style || style->hit_interval <= 0) return true;
  if (!commit) return !style->cooldown.contains(enemy);
  return style->cooldown.try_emplace(enemy, style->hit_interval).second;
}

auto ShotContact::retire(bool preserve_graze) -> void {
  if (live()) {
    graze_valid           = preserve_graze && is_valid_graze();
    x                     = get_position_x();
    y                     = get_position_y();
    damage                = get_damage();
    damage_reduction_rate = get_damage_reduction_rate();
    shot_data_id          = get_shot_data_id();
    spell                 = is_spell_factor();
    erase                 = is_erase_shot();
  }
  world = nullptr;
}

auto ShotContact::get_object_id() -> int { return id; }

auto ShotContact::is_valid_graze() -> bool {
  return live() ? world->shots_.graze[world->row_index(static_cast<unsigned>(id))] <= 0 : graze_valid;
}

auto ShotContact::get_position_x() -> double { return live() ? world->movement_at(id)->get_position_x() : x; }

auto ShotContact::get_position_y() -> double { return live() ? world->movement_at(id)->get_position_y() : y; }

auto ShotContact::get_damage() -> double {
  return live() ? world->shots_.damage[world->row_index(static_cast<unsigned>(id))] : damage;
}

auto ShotContact::get_damage_reduction_rate() const -> double {
  if (!live()) return damage_reduction_rate;
  auto const* style = world->shot_extras().styles.find(static_cast<unsigned>(id));
  return style ? style->damage_reduction_rate : 0.;
}

auto ShotContact::get_shot_data_id() const -> int {
  return live() ? world->shots_.image[world->row_index(static_cast<unsigned>(id))] : shot_data_id;
}

auto ShotContact::is_spell_factor() -> bool {
  return live() ? world->shots_.rules[world->row_index(static_cast<unsigned>(id))].spell : spell;
}

auto ShotContact::is_erase_shot() -> bool {
  return live() ? world->shots_.rules[world->row_index(static_cast<unsigned>(id))].erase : erase;
}

auto ShotContact::handle_intersection(StgIntersectionTarget* own, StgIntersectionTarget* other) -> void {
  if (live()) ShotView(*world, id).handle_intersection(own, other);
}

auto StgStageScriptObjectManager::hit_target(int id, bool create) -> std::shared_ptr<StgIntersectionObject> {
  if (!is_shot_slot(static_cast<unsigned>(id))) return {};
  auto& hits    = shot_extras().contacts;
  auto* contact = hits.find(static_cast<unsigned>(id));
  if (!contact) {
    if (!create) return {};
    contact  = &hits.get(static_cast<unsigned>(id));
    *contact = std::make_unique<ShotContact>(*this, id);
    if (auto* record = shot_extras().records.find(static_cast<unsigned>(id))) {
      static_cast<IntersectionState&>(**contact) = std::move(*record);
      shot_extras().records.erase(static_cast<unsigned>(id));
    }
  }
  return *contact;
}

auto ShotView::add_shot(int frame, int id, int radius, int angle) -> void {
  if (!objects->is_shot_slot(static_cast<unsigned>(id))) return;
  objects->set_object_active(id, false);
  auto& queue = objects->shot_extras().pending.get(static_cast<unsigned>(object_id));
  queue.add(
    {static_cast<unsigned>(frame),
     static_cast<unsigned>(id),
     static_cast<double>(radius),
     static_cast<double>(angle),
     objects->slot_ticket(static_cast<unsigned>(id))}
  );
}

auto ShotView::stage_add_reserved_shot_work() -> void {
  auto* q = objects->shot_extras().pending.find(static_cast<unsigned>(object_id));
  if (!q) return;
  q->step([&](auto const& entry) {
    if (!objects->matches_generation(entry.id, entry.ticket)) return;
    ShotView child(*objects, static_cast<int>(entry.id));
    if (!child.valid() || child.is_deleted()) return;
    bool straight  = form() == Beam::straight;
    auto angle     = (straight ? data.lasers.direction[slot()] : get_direction_angle()) + entry.angle;
    auto direction = engine::simd::sincos(angle * std::numbers::pi / 180);
    auto x         = get_position_x() + child.get_position_x() + entry.radius * direction.cosine;
    auto y         = get_position_y() + child.get_position_y() + entry.radius * direction.sine;
    if (straight) {
      auto* moving   = child.motion();
      auto  original = child.get_direction_angle();
      child.set_x_value(x);
      child.set_y_value(y);
      moving->set_direction_angle(angle + original);
    } else {
      child.set_x_value(x);
      child.set_y_value(y);
    }
    stage_controller->get_shot_manager()->add_shot(child);
    objects->set_object_active(static_cast<int>(entry.id), true);
  });
}

auto ShotView::check_end(bool clock) -> void {
  auto const ticket = objects->slot_ticket(static_cast<unsigned>(object_id));
  auto       core   = engine::stg::ShotCore{
    data, row, extended_shots(), objects->shot_extras().styles.find(static_cast<unsigned>(object_id))
  };
  auto const result = core.finish(clock, [&] {
    auto r = stage_controller->get_shot_manager()->get_shot_auto_delete_clip_rect();
    return core.geometry(*motion(), form() == Beam::curve ? &history() : nullptr)
      .outside(
        {static_cast<int>(r.left), static_cast<int>(r.top), static_cast<int>(r.right), static_cast<int>(r.bottom)}
      );
  });
  using enum engine::stg::Removal;
  switch (result) {
  case to_item: convert_to_item(); break;
  case immediate:
    if (core.extended && data.life[row] <= 0) player_delete_event(-1);
    if (objects->matches_generation(static_cast<unsigned>(object_id), ticket)) delete_immediate();
    break;
  case fade: start_fade_delete(); break;
  case faded:
    if (std::exchange(data.rules[row].deleting, true)) return;
    stage_send_delete_event(StgShotManager::BIT_EV_DELETE_FADE);
    [[fallthrough]];
  case clip:
    if (objects->matches_generation(static_cast<unsigned>(object_id), ticket)) objects->delete_object(object_id);
    break;
  default: break;
  }
}

namespace {
auto transform_shot(ShotView& shot, ShotStyle& style) -> void {
  if (style.wait > 0 && --style.wait > 0) return;
  auto*          body    = shot.motion();
  constexpr auto keep    = StgMovePattern::NO_CHANGE;
  auto           angular = [&](
                             int    frame,
                             double speed,
                             double angle,
                             double accel,
                             double limit,
                             double turn,
                             int    graphic        = StgMovePattern::NO_CHANGE,
                             int    relative       = -1,
                             bool   relative_limit = false
                           ) {
    StgMovePattern next{body, StgMovePattern::TYPE_ANGLE};
    next.extended();
    next.set_speed_value(speed);
    next.set_direction_angle(angle);
    next.set_acceleration(accel);
    next.set_max_speed(limit);
    next.set_angular_velocity(turn);
    next.set_angular_ramp({.acceleration = keep, .limit = keep});
    next.set_shot_data_id(graphic);
    if (relative >= 0 && shot.objects->movement_at(relative)) {
      next.set_relative_object_id(relative);
      next.set_relative_generation(shot.objects->slot_ticket(static_cast<unsigned>(relative)).generation);
    }
    if (relative_limit) next.set_relative_limit();
    body->add_pattern(frame, next, true);
  };
  auto aimed = [&] {
    auto player = shot.stage_controller->borrow_player();
    if (!player) return body->get_direction_angle();
    return std::atan2(player->y_value() - body->get_position_y(), player->x_value() - body->get_position_x())
         * 180.
         / std::numbers::pi;
  };
  while (style.next_transform < style.transforms.size() && style.wait == 0) {
    auto const& [act, v] = style.transforms[style.next_transform++];
    int const  time      = number<int>(v[0]);
    auto const speed = body->speed_value(), angle = body->get_direction_angle();
    switch (act) {
    case 0: style.wait = ranges::max(time, 0); break;
    case 1: {
      auto delay = number<int>(v[1]);
      angular(delay, keep, keep, v[2], v[2] * time, v[3], keep, -1, true);
      angular(number<int>(v[1] + time), keep, keep, 0., keep, 0.);
      break;
    }
    case 2:
      if (shot.form() == ShotView::Beam::normal) shot.data.spin[shot.row] = v[2];
      angular(0, keep, keep, keep, keep, v[1]);
      angular(time, keep, keep, keep, keep, 0.);
      break;
    case 3: {
      if (time <= 0) break;
      auto count = ranges::clamp(
        number<int>(v[1]), 0, ranges::min(StgShotManager::shot_max, std::numeric_limits<int>::max() / time)
      );
      for (int n{}; n < count; ++n) {
        auto  change   = v[4];
        int   relative = -1;
        auto* stage    = shot.stage_controller;
        auto* player   = stage ? stage->borrow_player() : nullptr;
        auto  info     = stage ? stage->get_stage_information() : nullptr;
        auto  rng      = info ? info->get_mersenne_twister() : nullptr;
        switch (number<int>(v[2])) {
        case 0: break;
        case 1: change = angle + change * (n + 1); break;
        case 2:
          if (rng) change = rng->get_real(-change, change);
          [[fallthrough]];
        case 3:
          if (player) relative = player->get_object_id();
          break;
        case 4:
          if (rng) change = rng->get_real(0., 360.);
          break;
        default: change = keep; break;
        }
        angular(n * time, speed, keep, -speed / time, 0., keep);
        angular((n + 1) * time, v[3], change, 0., 0., keep, keep, relative);
      }
      style.wait = time * count;
      break;
    }
    case 4: shot.set_shot_data_id(number<int>(v[0])); break;
    case 5: shot.data.blend[shot.row] = number<int>(v[0]); break;
    case 6: {
      auto target = v[2] == keep ? angle : v[2] == 16777216. ? aimed() : v[2];
      auto end    = v[1] == keep ? speed : v[1];
      if (time <= 0) angular(0, end, target, 0., end, 0.);
      else {
        angular(0, keep, keep, (end - speed) / time, end, std::remainder(target - angle, 360.) / time);
        angular(time, keep, keep, 0., keep, 0.);
      }
      break;
    }
    case 7: angular(time, v[1], v[2], 0., 0., 0.); break;
    case 8: {
      auto const& client{context().client};
      auto const  early = client.dialect && client.dialect->semantics.early_ph3sx_pattern_args;
      angular(time, v[1], v[2], v[3], early ? v[5] : v[4], early ? v[4] : v[5], number<int>(v[6]), number<int>(v[7]));
      break;
    }
    case 9 :
    case 10:
    case 11:
    case 12: {
      StgMovePattern next{body, StgMovePattern::TYPE_XY};
      next.extended();
      next.set_speed_x(v[1]);
      next.set_speed_y(v[2]);
      bool const full = act == 10 || act == 12;
      next.set_acceleration_x(full ? v[3] : 0.);
      next.set_acceleration_y(full ? v[4] : 0.);
      next.set_max_speed_x(full ? v[5] : 0.);
      next.set_max_speed_y(full ? v[6] : 0.);
      if (act == 10) next.set_shot_data_id(number<int>(v[7]));
      if (act >= 11) next.set_rotation({.angle = full ? v[7] : v[3]});
      body->add_pattern(time, next, true);
      break;
    }
    default: break;
    }
  }
}
}  // namespace

auto ShotView::run_frame_step() -> void {
  auto* const style        = objects->shot_extras().styles.find(static_cast<unsigned>(object_id));
  bool const  extended     = extended_shots();
  bool const  enabled      = !extended || motion()->process_movement;
  bool const  delay_motion = extended ? style && style->move : form() == Beam::curve;
  bool const  advancing    = data.delay[row] <= 0 || delay_motion;
  if (style) {
    for (auto it = style->cooldown.begin(); it != style->cooldown.end();) {
      if (--it->second <= 0) it = style->cooldown.erase(it);
      else ++it;
    }
  }
  if (extended && form() == Beam::straight && !data.age[row] && data.delay[row] == 0) data.lasers.growth[slot()] = 1.;
  if (!enabled) {
    if (data.graze[row] > 0) --data.graze[row];
    return;
  }
  if (style) {
    if (form() == Beam::straight) data.lasers.direction[slot()] += style->laser_turn;
    if (data.delay[row] <= 0 && style->next_transform < style->transforms.size()) transform_shot(*this, *style);
    if ((form() == Beam::straight || advancing) && form() != Beam::normal && style->extension != 0) {
      auto& laser = data.lasers;
      if (style->length < 0) style->length = static_cast<float>(laser.length[slot()]);
      style->length += style->extension;
      if (!std::isfinite(style->length)) style->length = 0.;
      else {
        auto const limit = static_cast<float>(style->limit);
        style->length    = style->extension > 0 ? ranges::min(style->length, limit) : ranges::max(style->length, limit);
      }
      laser.set_length(slot(), static_cast<int>(ranges::clamp(static_cast<double>(style->length), 0., 2147483647.)));
    }
  }
  bool       fixed  = form() == Beam::straight && objects->fixed_laser.contains(object_id);
  double     growth = fixed ? data.lasers.growth[slot()] : 0;
  auto const ticket = objects->slot_ticket(static_cast<unsigned>(object_id));
  engine::stg::ShotCore{data, row, extended_shots(), style}.advance(
    *motion(),
    form() == Beam::curve ? &history() : nullptr,
    {[&] { motion()->stage_move(); },
     [&](int id) { set_shot_data_id(id); },
     [&] { stage_add_reserved_shot_work(); },
     [&] { check_end(true); },
     [&] { return is_deleted(); }},
    delay_motion
  );
  if (is_deleted() || !objects->matches_generation(static_cast<unsigned>(object_id), ticket)) return;
  if ((extended || advancing) && form() == Beam::curve) {
    // Advancement may run callbacks that change the style table.
    if (
      auto* current = objects->shot_extras().styles.find(static_cast<unsigned>(object_id));
      current && current->track_nodes && !current->uniform_motion
    ) {
      current->nodes.push_front({.handle = ++objects->node_serial, .angle = motion()->get_direction_angle()});
      current->nodes.resize(history().size());
    }
  }
  if (fixed && form() == Beam::straight)
    data.lasers.growth[slot()] =
      extended ? ranges::max(.05f, static_cast<float>(growth) - .1f) : ranges::max(.05, growth - .1);
}

auto ShotView::stage_send_delete_event(int bit, std::optional<POINT> snapshot) -> void {
  if (!snapshot && data.side[row] != OWNER_ENEMY) return;
  bool const typed   = context().client.dialect && context().client.dialect->semantics.typed_int64;
  auto*      manager = stage_controller->get_script_manager_p();
  if (typed) return convert_beam(bit);
  auto script_shot = manager->get_shot_script();
  if (script_shot == nullptr || !stage_controller->get_shot_manager()->is_delete_event_enable(bit)) return;
  POINT      point      = snapshot ? *snapshot : POINT{number<int>(get_position_x()), number<int>(get_position_y())};
  auto const list_pos   = std::to_array<double>({static_cast<double>(point.x), static_cast<double>(point.y)});
  int        type_event = bit == StgShotManager::BIT_EV_DELETE_IMMEDIATE ? StgStageShotScript::EV_DELETE_SHOT_IMMEDIATE
                        : bit == StgShotManager::BIT_EV_DELETE_TO_ITEM   ? StgStageShotScript::EV_DELETE_SHOT_TO_ITEM
                                                                         : StgStageShotScript::EV_DELETE_SHOT_FADE;
  script_shot->request_event_lazy(stage_event(type_event), [&] {
    return std::array{script_shot->create_real_value(object_id), script_shot->create_real_array_value(list_pos)};
  }, 2);
}

auto ShotView::stage_get_shot_data() -> StgShotData* {
  auto* manager = stage_controller->get_shot_manager();
  auto* list =
    data.side[row] == OWNER_PLAYER ? manager->get_player_shot_data_list() : manager->get_enemy_shot_data_list();
  return list ? list->get_data(data.image[row]) : nullptr;
}

auto ShotView::convert_to_item() -> void {
  if (is_deleted() || std::exchange(data.rules[row].deleting, true)) return;
  auto       ticket   = objects->slot_ticket(static_cast<unsigned>(object_id));
  bool const enemy    = data.side[row] == OWNER_ENEMY;
  bool const extended = extended_shots();
  if (data.rules[row].convert) {
    int x = number<int>(get_position_x()), y = number<int>(get_position_y());
    convert_beam(StgShotManager::BIT_EV_DELETE_TO_ITEM);
    if (!extended && enemy) stage_send_delete_event(StgShotManager::BIT_EV_DELETE_TO_ITEM, POINT{x, y});
  } else if (extended && enemy) {
    stage_send_delete_event(StgShotManager::BIT_EV_DELETE_IMMEDIATE);
  }
  if (objects->matches_generation(static_cast<unsigned>(object_id), ticket)) objects->delete_object(object_id);
}

auto ShotView::player_delete_event(int other) -> void {
  if (!extended_shots() || get_owner_type() != OWNER_PLAYER || !stage_controller) return;
  auto player{stage_controller->get_player_object()};
  auto script{player ? player->get_player_script() : nullptr};
  if (!script) return;
  auto& style{objects->shot_extras().styles.get(static_cast<unsigned>(object_id))};
  if (std::exchange(style.player_notified, true)) return;
  script->request_event_lazy(std::to_underlying(StgStagePlayerConstant::EV_DELETE_SHOT_PLAYER), [&] {
    auto const pos{
      std::array<double, 2>{static_cast<float>(get_position_x()), static_cast<float>(get_position_y())}
    };
    return std::array{
      value::integer(object_id),
      script->create_real_array_value(pos),
      value::integer(get_shot_data_id()),
      value::integer(other)
    };
  }, 4);
}

auto ShotView::delete_immediate(bool player_hit) -> void {
  if (is_deleted() || std::exchange(data.rules[row].deleting, true)) return;
  auto const ticket{objects->slot_ticket(static_cast<unsigned>(object_id))};
  if (player_hit) convert_beam(StgShotManager::BIT_EV_DELETE_IMMEDIATE, true);
  else stage_send_delete_event(StgShotManager::BIT_EV_DELETE_IMMEDIATE);
  if (objects->matches_generation(static_cast<unsigned>(object_id), ticket)) objects->delete_object(object_id);
}

auto ShotView::regist_intersection_target(bool extended) -> void {
  auto* manager = stage_controller->get_intersection_manager();
  auto& shapes  = manager->scratch;
  get_intersection_target_list(shapes, extended);
  if (shapes.circles.empty() && shapes.lines.empty()) return;
  if (!extended && form() == Beam::normal && data.side[row] != OWNER_PLAYER) {
    bool invalid = true;
    for (auto c: shapes.circles)
      if (manager->visible(c)) {
        invalid = false;
        break;
      }
    if (invalid) {
      auto player = stage_controller->get_player_object();
      if (player == nullptr) return;
      auto clip = player->get_clip();
      if (clip.left >= 0 && clip.top >= 0) return;
    }
  }
  auto owner = register_target();
  for (auto c: shapes.circles) manager->add_target(c, owner);
  for (auto const& l: shapes.lines) manager->add_target(l, owner);
}

auto ShotView::get_intersection_target_list(StgShapes& out, bool extended) -> void {
  out.clear();
  if (
    !motion()->valid_motion()
    || data.delay[row] > 0
    || data.fade[row] >= 0
    || is_deleted()
    || data.rules[row].custom
    || !data.rules[row].collision
  )
    return;
  auto* shot_data = stage_get_shot_data();
  if (!shot_data) return;
  auto const* style = objects->shot_extras().styles.find(static_cast<unsigned>(object_id));
  auto const& entry = shot_data->entry();
  auto&       body  = *motion();
  // Classic centered circles never use the angle. Preserve the float position rounding
  // and keep extended XY queries on the full path, which updates the last direction.
  if (!extended && form() == Beam::normal && !style && entry.collisions.size() == 1) {
    auto const& c = entry.collisions.front();
    if (c.dx == 0. && c.dy == 0.) {
      out.circles.push_back(
        {static_cast<float>(c.dx + body.get_position_x()), static_cast<float>(c.dy + body.get_position_y()), c.radius}
      );
      return;
    }
  }
  engine::stg::ShotCore{data, row, extended, style}
    .geometry(body, form() == Beam::curve ? &history() : nullptr)
    .targets(out, entry, data.angle[row].z, get_owner_type() == OWNER_PLAYER);
  if (extended) return;
  if (style) {
    auto const sx = style->scale_x, sy = style->scale_y;
    if (sx < .01 || sy < .01) return out.clear();
    if (sx == 1 && sy == 1) return;
    for (auto& c: out.circles) {
      c.x  = get_position_x() + (c.x - get_position_x()) * sx;
      c.y  = get_position_y() + (c.y - get_position_y()) * sy;
      c.r *= (sx + sy) * .5;
    }
    for (auto& line: out.lines) {
      auto scaled = collision::Segment{
        {                         line.x,                          line.y},
        {line.x + (line.u - line.x) * sy, line.y + (line.v - line.y) * sy},
        line.width * sx
      };
      std::destroy_at(&line);
      std::construct_at(&line, scaled);
    }
  }
}

auto ShotView::render_on_shot_manager(engine::math::Mat4& camera, bool subpixel, bool snap, OrderedSprites* queue)
  -> void {
  if (!data.flags[row].visible) return;
  auto*     shot          = stage_get_shot_data();
  auto*     style         = objects->shot_extras().styles.find(static_cast<unsigned>(object_id));
  auto*     body          = shot;
  int const delay_graphic = (style && style->graphic >= 0) ? style->graphic
                          : (shot && data.delay[row] > 0)  ? shot->entry().delay_id
                                                           : -1;
  if (delay_graphic >= 0 && (data.delay[row] > 0 || form() == Beam::straight)) {
    auto* manager = stage_controller->get_shot_manager();
    auto* list =
      get_owner_type() == OWNER_PLAYER ? manager->get_player_shot_data_list() : manager->get_enemy_shot_data_list();
    if (auto override_data = list->get_data(delay_graphic)) shot = override_data;
  }
  if (!shot) return;
  auto const& texture = shot->get_texture();
  if (!texture) return;
  engine::stg::ShotDraw draw{
    .position             = {get_position_x(), get_position_y()},
    .direction            = get_direction_angle(),
    .z                    = data.z[row],
    .angle                = data.angle[row],
    .scale                = data.scale[row],
    .color                = data.color[row],
    .age                  = data.age[row],
    .delay                = data.delay[row],
    .fade                 = data.fade[row],
    .blend                = data.blend[row],
    .source_blend         = data.source_blend[row],
    .delay_blend          = stage_controller->get_shot_manager()->delay_blend,
    .form                 = form(),
    .beams                = data.lasers,
    .slot                 = slot(),
    .curve                = form() == Beam::curve ? &history() : nullptr,
    .style                = style,
    .subpixel             = subpixel || queue != nullptr,
    .custom_delay_graphic = delay_graphic >= 0,
    .extended             = queue != nullptr
  };
  bool const snap_pos = (draw.style ? stg::enabled(draw.style->rounding, snap) : snap) && draw.form == Beam::normal;
  if (snap_pos) {
    auto const round = [queue](double x) -> double {
      return queue ? std::round(static_cast<float>(x)) : std::trunc(x);
    };
    draw.position.x = round(draw.position.x);
    draw.position.y = round(draw.position.y);
  }
  dx::Image target;
  if (queue && !objects->slot_targets.empty() && context().is_allow_render_target_change()) {
    if (auto it = objects->slot_targets.find(object_id); it != objects->slot_targets.end()) target = it->second;
  }
  std::optional<ecs::MotionSnapshot> end_pose;
  auto                               submit = [&](auto* image) {
    auto const& tex = image->get_texture();
    if (!tex) return;
    if (subpixel && (draw.form == Beam::normal || draw.delay > 0)) {
      auto const src =
        (draw.delay > 0 && !draw.custom_delay_graphic) ? image->entry().delay_rect : image->entry().rect_at(draw.age);
      draw.pivot_offset = session::pivot_offset(
        tex->data ? tex->data->asset().get() : nullptr,
        session::Rect{
          .left   = static_cast<double>(src.left),
          .top    = static_cast<double>(src.top),
          .right  = static_cast<double>(src.right),
          .bottom = static_cast<double>(src.bottom)
        }
      );
    } else {
      draw.pivot_offset = {};
    }
    auto*               host     = context().services.graphics;
    auto*               capture  = host && host->preview.capture && host->preview.valid ? &host->preview : nullptr;
    auto const          id       = static_cast<unsigned>(object_id);
    auto const          origin   = ecs::Point{draw.position.x, draw.position.y};
    auto const          friendly = data.side[row] == OWNER_PLAYER;
    ecs::MotionSnapshot pose{
      .from   = origin,
      .to     = origin,
      .role   = friendly ? ecs::TrackRole::player_shot : ecs::TrackRole::enemy_shot,
      .lethal = !friendly && data.rules[row].collision && data.delay[row] <= 0 && draw.fade < 0
    };
    if (capture) {
      pose.key = {
        .manager = reinterpret_cast<std::uintptr_t>(objects),
        .epoch   = capture->epoch,
        .object  = {id, objects->slot_ticket(id).generation}
      };
      for (auto const& circle: image->entry().collisions) {
        auto const offset = std::hypot(static_cast<double>(circle.dx), static_cast<double>(circle.dy));
        pose.radius       = ranges::max(pose.radius, offset + circle.radius);
      }
    }
    QuadBatchBuilder* selected{};
    auto const        hold = [&] {
      if (!selected || !capture) return;
      auto const size = selected->vertices.size();
      if (size % 6 || size / 6 < selected->motion.size() || size / 6 > session::DrawSnapshot::capacity)
        return capture->reject(session::DrawSnapshot::Reason::geometry);
      auto frozen = pose;
      frozen.freeze();
      selected->motion.resize(size / 6, frozen);
    };
    std::size_t begin{};
    bool        split{};
    draw.render(
      image->entry(),
      {static_cast<float>(tex->get_width()), static_cast<float>(tex->get_height())},
      camera,
      [&](int mode) {
      if (selected && capture) {
        hold();
        split = true;
      }
      if (queue) selected = queue->select(mode, *tex, target, data.shader[row]);
      else if (auto* renderer = image->get_renderer_from_graphics_blend_type(mode)) selected = &renderer->batch;
      if (selected) begin = selected->vertices.size();
      return selected;
    }
    );
    if (!capture || !capture->valid) return;
    auto& snapshot = *capture;
    if (split) return hold();
    if (!selected || selected->vertices.size() == begin) return;
    constexpr auto deg_to_rad               = std::numbers::pi / 180.;
    constexpr auto max_beam_turn            = std::numbers::pi / 4.;  // 45 deg/tick avoids 180-deg flip ambiguity.
    constexpr auto endpoint_rounding_margin = 2.;                     // Legacy integer endpoint rounding margin.
    constexpr auto direction_epsilon        = 1e-6;                   // Tolerance for zero classic heading delta.
    constexpr auto collinear_epsilon        = 1e-4;                   // Tolerance for classic collinear tail motion.
    constexpr auto alignment_epsilon        = 1e-2;                   // Tolerance for classic head-tail alignment.
    constexpr auto angle_snap_epsilon       = 1e-9;                   // Ignore sub-nanoradian rotation noise.
    constexpr auto scale_snap_epsilon       = 1e-9;                   // Ignore sub-nanoscale length ratio noise.
    bool const     straight                 = draw.form == Beam::straight;
    bool const     loose                    = draw.form == Beam::loose;
    bool const     uniform =
      draw.form == Beam::curve && style && style->uniform_motion && draw.curve && draw.curve->size() > 1;
    bool const beam          = straight || loose || uniform;
    auto const parts         = (selected->vertices.size() - begin) / 6;
    auto*      mover         = motion();
    auto const style_blocked = [&] {
      if (!style) return false;
      if (style->next_transform < style->transforms.size()) return true;
      if (draw.form == Beam::normal) return false;
      if (style->custom_trim && (style->trim_start < 0. || style->trim_end < 0.)) return true;
      if (uniform)
        return style->extension != 0.f || style->laser_turn != 0. || style->tip_connect || !style->nodes.empty();
      if (loose) return style->extension != 0.f || style->scale_x != 1. || style->scale_y != 1.;
      // straight: allow graphic >= 0 (split into body_only/source_only), custom_trim >= 0, laser_turn, extension.
      if (
        style->extension != 0.f && (draw.source_only || (draw.beams.source[draw.slot] && !draw.body_only) || parts != 1)
      )
        return true;
      if (style->laser_turn != 0.) {
        if (std::abs(style->laser_turn * deg_to_rad) > max_beam_turn) return true;
        if (parts > 1 && style->custom_spin && style->velocity != style->laser_turn) return true;
      }
      return false;
    }();
    if (
      !mover
      || !mover->process_movement
      || (draw.form != Beam::normal && !beam)
      || draw.delay > 0
      || draw.fade >= 0
      || style_blocked
      || (beam && mover->parent_id >= 0)
      || (loose && draw.age <= 0)
      || (straight && draw.beams.growth[draw.slot] != 1.)
      || target
      || begin != selected->motion.size() * 6
      || selected->vertices.size() != begin + parts * 6
      || (!straight && !uniform && parts != 1)
      || (uniform && parts + 1 != draw.curve->size())
      || !parts
      || selected->motion.size() + parts > session::DrawSnapshot::capacity
      || !translation_only(camera)
    ) {
      return hold();
    }
    if (!beam) {
      bool const fixed_angle =
        style ? stg::enabled(style->fixed, image->entry().fixed_angle) : image->entry().fixed_angle;
      pose.parent      = mover->parent_id;
      pose.cohort      = static_cast<unsigned>(data.age[row]) + 1u;
      pose.pivot       = origin + ecs::Point{camera.m[3][0], camera.m[3][1]};
      pose.omega       = data.spin[row] * deg_to_rad;
      pose.native_spin = !fixed_angle;
    } else if (loose) {
      pose.native_spin = !draw.extended;
    }
    auto const next = mover->preview({}, &pose);
    if (!next) return hold();
    pose.to = {next->x, next->y};
    if (loose) {
      if (
        pose.easing
        || (pose.lethal && data.rules[row].custom)
        || draw.scale.x != 1.f
        || draw.scale.y != 1.f
        || snapshot.beams.size() + 1 > session::DrawSnapshot::capacity
      )
        return hold();
      auto const& columns = draw.beams;
      auto const  tail    = ecs::Point{columns.tail_x[draw.slot], columns.tail_y[draw.slot]};
      auto const  v0      = origin - tail;
      auto const  d_now   = std::hypot(v0.x, v0.y);
      if (!(d_now > 0.) || !tail.finite() || !pose.to.finite()) return hold();
      auto const limit     = static_cast<double>(columns.length[draw.slot]);
      auto const dist_next = std::hypot(tail.x - pose.to.x, tail.y - pose.to.y);
      ecs::Point next_tail{tail};
      if (draw.extended) {
        if (dist_next >= limit) {
          next_tail = {
            pose.to.x - static_cast<float>(columns.length[draw.slot]) * columns.axis_x[draw.slot],
            pose.to.y - static_cast<float>(columns.length[draw.slot]) * columns.axis_y[draw.slot]
          };
        }
      } else if (dist_next > limit) {
        // On the final frame of TYPE_LINE, classic speed zeroes before tail reads it.
        if (mover->get_pattern() && mover->get_pattern()->type_code() == MovePattern::TYPE_LINE) return hold();
        next_tail = tail + (pose.to - origin);
      }
      auto const v1     = pose.to - next_tail;
      auto const d_next = std::hypot(v1.x, v1.y);
      if (!(d_next > 0.) || !v1.finite()) return hold();
      auto const theta0 = std::atan2(v0.y, v0.x);
      auto const theta1 = std::atan2(v1.y, v1.x);
      auto const dtheta = ecs::arc(theta1 - theta0);
      if (!draw.extended) {
        if (
          std::abs(pose.omega) > direction_epsilon
          || std::abs(dtheta) > collinear_epsilon
          || std::abs(ecs::arc(theta0 - draw.direction * deg_to_rad)) > alignment_epsilon
        )
          return hold();
      } else if (std::abs(dtheta) > max_beam_turn) {
        return hold();
      }
      auto const bound = ranges::max(
                           std::abs(static_cast<double>(columns.width[draw.slot])) * .5,
                           std::abs(static_cast<double>(columns.hit_width[draw.slot]))
                         )
                       + endpoint_rounding_margin
                       + ranges::max(d_now, d_next) * dtheta * dtheta / 8.;
      if (pose.lethal) {
        auto key0      = pose.key;
        key0.primitive = 1u;
        auto key1      = pose.key;
        key1.primitive = 2u;
        snapshot.beams.push_back({
          {ecs::MotionSnapshot{.key = key0, .from = origin, .to = pose.to},
           ecs::MotionSnapshot{.key = key1, .from = tail, .to = next_tail}      },
          {                                                           key0, key1},
          bound
        });
      }
      pose.key.primitive = 1u;
      pose.lethal        = false;
      pose.from          = tail;
      pose.to            = next_tail;
      pose.pivot         = tail + ecs::Point{camera.m[3][0], camera.m[3][1]};
      pose.angle         = theta0;
      pose.omega         = std::abs(dtheta) > angle_snap_epsilon ? dtheta : 0.;
      auto const ratio   = d_next / d_now;
      pose.ratio_x       = std::abs(ratio - 1.) > scale_snap_epsilon ? ratio : 1.;
      pose.ratio_y       = 1.;
      pose.linear_scale  = pose.ratio_x != 1.;
      pose.smooth        = false;
      pose.easing        = 0;
      pose.native_spin   = false;
      selected->motion.push_back(pose);
      return;
    }
    if (straight || uniform) {
      // Only uniform curves retain every logical node. A push/pop or changing width
      // must wait for the next base. A source flare shares the straight beam's pose.
      if (
        (pose.lethal && data.rules[row].custom)
        || draw.scale.x != 1.f
        || draw.scale.y != 1.f
        || (style && (style->scale_x != 1. || style->scale_y != 1.))
        || snapshot.beams.size() + parts > session::DrawSnapshot::capacity
      )
        return hold();
      auto const& columns  = draw.beams;
      auto const  cur_len  = static_cast<double>(columns.length[draw.slot]);
      auto        next_len = cur_len;
      if (straight && style && style->extension != 0.f) {
        auto length = style->length < 0.f ? static_cast<float>(columns.length[draw.slot]) : style->length;
        length     += style->extension;
        if (!std::isfinite(length)) {
          length = 0.f;
        } else {
          auto const limit = static_cast<float>(style->limit);
          length           = style->extension > 0.f ? ranges::min(length, limit) : ranges::max(length, limit);
        }
        next_len = static_cast<double>(static_cast<int>(ranges::clamp(static_cast<double>(length), 0., 2147483647.)));
        if (!(cur_len > 0.) || !(next_len > 0.)) return hold();
      }
      auto const dtheta = straight && style ? style->laser_turn * deg_to_rad : 0.;
      auto const theta0 = straight ? columns.direction[draw.slot] * deg_to_rad : 0.;
      auto const theta1 = theta0 + dtheta;
      auto const axis0  = simd::sincos(theta0);
      auto const axis1  = simd::sincos(theta1);
      // Include the entire visible ribbon, legacy integer endpoint rounding, and turn sagitta.
      auto const bound  = ranges::max(
                            std::abs(static_cast<double>(columns.width[draw.slot])) * .5,
                            std::abs(static_cast<double>(columns.hit_width[draw.slot]))
                          )
                        + endpoint_rounding_margin
                        + (straight ? ranges::max(cur_len, next_len) * dtheta * dtheta / 8. : 0.);
      auto const delta  = pose.to - pose.from;
      auto       node   = [&](std::size_t j) {
        auto from = pose.from;
        auto to   = pose.to;
        if (uniform) {
          auto const& v = (*draw.curve)[j];
          from          = {v.x, v.y};
          to            = from + delta;
        } else if (j) {
          from = pose.from + ecs::Point{axis0.cosine, axis0.sine} * cur_len;
          to   = pose.to + ecs::Point{axis1.cosine, axis1.sine} * next_len;
        }
        auto key      = pose.key;
        key.primitive = static_cast<unsigned>(j + 1);
        return ecs::MotionSnapshot{.key = key, .from = from, .to = to};
      };
      auto const segments = straight ? 1uz : parts;
      for (auto j = 0uz; pose.lethal && !draw.source_only && j < segments; ++j) {
        auto const a = node(j), b = node(j + 1);
        if (!a.from.finite() || !b.from.finite() || !a.to.finite() || !b.to.finite()) return hold();
        snapshot.beams.push_back({
          {    a,     b},
          {a.key, b.key},
          bound
        });
      }
      if (straight && style && style->end && !draw.source_only) {
        auto const tip_from = origin + ecs::Point{axis0.cosine, axis0.sine} * cur_len;
        auto const tip_to   = pose.to + ecs::Point{axis1.cosine, axis1.sine} * next_len;
        auto       tip      = pose;
        tip.key.primitive   = 2u;
        tip.lethal          = false;
        tip.from            = tip_from;
        tip.to              = tip_to;
        tip.pivot           = tip_from + ecs::Point{camera.m[3][0], camera.m[3][1]};
        tip.angle           = theta0;
        tip.omega           = style->custom_spin ? style->velocity * deg_to_rad : dtheta;
        tip.ratio_x         = 1.;
        tip.ratio_y         = 1.;
        tip.linear_scale    = false;
        tip.smooth          = false;
        tip.easing          = 0;
        end_pose            = tip;
      }
      if (straight) {
        auto const ratio = cur_len > 0. ? next_len / cur_len : 1.;
        auto const spin  = draw.source_only && style && style->custom_spin ? style->velocity * deg_to_rad : dtheta;
        if (std::abs(spin) > angle_snap_epsilon || std::abs(ratio - 1.) > scale_snap_epsilon) {
          pose.pivot        = origin + ecs::Point{camera.m[3][0], camera.m[3][1]};
          pose.angle        = theta0;
          pose.omega        = std::abs(spin) > angle_snap_epsilon ? spin : 0.;
          pose.ratio_x      = std::abs(ratio - 1.) > scale_snap_epsilon ? ratio : 1.;
          pose.ratio_y      = 1.;
          pose.linear_scale = pose.ratio_x != 1.;
          pose.smooth       = false;
          pose.easing       = 0;
        }
      }
      for (auto j = 0uz; j < parts; ++j) {
        pose.key.primitive = static_cast<unsigned>(j + 1);
        pose.lethal        = false;  // The capsule above covers the entire ribbon.
        selected->motion.push_back(pose);
      }
      return;
    }
    if (style && style->angle_rounding > 0. && pose.omega != 0.) return hold();
    if (snap_pos) {
      pose.to.x = queue ? std::round(static_cast<float>(pose.to.x)) : std::trunc(pose.to.x);
      pose.to.y = queue ? std::round(static_cast<float>(pose.to.y)) : std::trunc(pose.to.y);
    }
    if (pose.lethal && data.rules[row].custom) return hold();
    if (pose.lethal && style) {
      auto const hit_scale = ranges::max(std::abs(style->scale_x), std::abs(style->scale_y));
      if (draw.extended) {
        if (std::abs((style->scale_x + style->scale_y) * .5) < .01) pose.lethal = false;
        else pose.radius *= hit_scale;
      } else {
        if (style->scale_x < .01 || style->scale_y < .01) pose.lethal = false;
        else pose.radius *= hit_scale;
      }
    }
    if (image->entry().collisions.empty()) pose.lethal = false;
    selected->motion.push_back(pose);
  };
  if (body && form() == Beam::loose && draw.delay > 0 && style && style->move) {
    auto saved = std::exchange(draw.delay, 0);
    submit(body);
    draw.delay = saved;
  }
  if (body && form() == Beam::straight && style && style->graphic >= 0) {
    draw.body_only = true;
    submit(body);
    draw.body_only   = false;
    draw.source_only = true;
    submit(shot);
    shot = body;
  } else submit(shot);
  if (style && style->end && form() == Beam::straight) {
    auto* manager = stage_controller->get_shot_manager();
    auto* list =
      get_owner_type() == OWNER_PLAYER ? manager->get_player_shot_data_list() : manager->get_enemy_shot_data_list();
    auto  alternate = style->end_graphic >= 0 ? list->get_data(style->end_graphic) : nullptr;
    auto* image     = alternate ? alternate : shot;
    if (auto const& tex = image->get_texture()) {
      QuadBatchBuilder* end_batch{};
      std::size_t       end_begin{};
      draw.render_end(
        image->entry(),
        {static_cast<float>(tex->get_width()), static_cast<float>(tex->get_height())},
        camera,
        [&](int mode) {
        if (queue) end_batch = queue->select(mode, *tex, target, data.shader[row]);
        else if (auto* renderer = image->get_renderer_from_graphics_blend_type(mode)) end_batch = &renderer->batch;
        if (end_batch) end_begin = end_batch->vertices.size();
        return end_batch;
      }
      );
      auto* host = context().services.graphics;
      if (host && host->preview.capture && host->preview.valid && end_batch && end_batch->vertices.size() > end_begin) {
        auto const size = end_batch->vertices.size();
        if (size % 6 || end_begin != end_batch->motion.size() * 6 || size / 6 > session::DrawSnapshot::capacity) {
          host->preview.reject(session::DrawSnapshot::Reason::geometry);
        } else {
          auto const count = (size - end_begin) / 6;
          if (count == 1 && end_pose) {
            end_batch->motion.push_back(*end_pose);
          } else {
            auto const [sine, cosine] = simd::sincos(data.lasers.direction[slot()] * std::numbers::pi / 180.);
            auto const tip            = ecs::Point{
              draw.position.x + data.lasers.length[slot()] * cosine, draw.position.y + data.lasers.length[slot()] * sine
            };
            ecs::MotionSnapshot frozen{
              .key =
                {.manager = reinterpret_cast<std::uintptr_t>(objects),
                      .epoch   = host->preview.epoch,
                      .object =
                   {static_cast<unsigned>(object_id),
                    objects->slot_ticket(static_cast<unsigned>(object_id)).generation},
                      .primitive = 2u},
              .from = tip,
              .to   = tip,
              .role = data.side[row] == OWNER_PLAYER ? ecs::TrackRole::player_shot : ecs::TrackRole::enemy_shot
            };
            frozen.freeze();
            end_batch->motion.resize(size / 6, frozen);
          }
        }
      }
    }
  }
}

auto ShotView::handle_intersection(StgIntersectionTarget*, StgIntersectionTarget* other) -> void {
  auto type  = static_cast<collision::TargetType>(other->get_target_type());
  bool erase = false;
  if (type == collision::TargetType::player_shot) {
    auto target = other->get_object();
    if (auto* shot = target ? target->as_shot_contact() : nullptr) erase = shot->is_erase_shot();
  } else if (type == collision::TargetType::player_spell) {
    auto target = other->get_object();
    if (auto* spell = target ? target->as_player_spell() : nullptr) erase = spell->is_erase_shot();
  }
  auto const ticket{objects->slot_ticket(static_cast<unsigned>(object_id))};
  auto live = [&] { return objects->matches_generation(static_cast<unsigned>(object_id), ticket) && !is_deleted(); };
  engine::stg::ShotCore{
    data, row, extended_shots(), objects->shot_extras().styles.find(static_cast<unsigned>(object_id))
  }
    .hit(type, erase, [&] { convert_to_item(); }, [&] { return !live(); });
  if (live() && get_life() == 0. && get_owner_type() == OWNER_PLAYER) {
    auto target{other->get_object()};
    player_delete_event(target ? target->get_dx_script_object_id() : -1);
  }
}

auto ShotView::set_shot_data_id(int id) -> void {
  auto const previous = data.image[row];
  engine::stg::ShotCore{data, row, extended_shots()}.set_image(id, [&] {
    auto* shot = stage_get_shot_data();
    return shot ? &shot->entry() : nullptr;
  }, [&](double low, double high) {
    return stage_controller->get_stage_information()->get_mersenne_twister()->get_real(low, high);
  });
  if (extended_shots() && previous != data.image[row] && form() == Beam::normal)
    if (
      auto* style = objects->shot_extras().styles.find(static_cast<unsigned>(object_id)); style && stage_get_shot_data()
    )
      style->fixed = stg::Switch::inherit;
}

auto ShotView::history() -> engine::world::CurveHistory& {
  return objects->shot_extras().curves.get(static_cast<unsigned>(object_id));
}

auto ShotView::convert_beam(int bit, bool player_hit) -> void {
  bool const extended = extended_shots();
  if (extended) {
    if (data.side[row] != OWNER_ENEMY) return;
    auto* shots = stage_controller->get_shot_manager();
    if (!shots || !shots->is_delete_event_enable(bit)) return;
  }
  auto*       items  = stage_controller->get_item_manager();
  auto        script = stage_controller->get_script_manager_p()->get_item_script();
  auto const  image  = get_shot_data_id();
  auto const* style  = objects->shot_extras().styles.find(static_cast<unsigned>(object_id));
  bool const  ready  = !data.delay[row] || (extended && form() != Beam::straight && style && style->move);
  int const   event  = stage_event(
    bit == StgShotManager::BIT_EV_DELETE_IMMEDIATE ? StgStageShotScript::EV_DELETE_SHOT_IMMEDIATE
    : bit == StgShotManager::BIT_EV_DELETE_FADE    ? StgStageShotScript::EV_DELETE_SHOT_FADE
                                                   : StgStageShotScript::EV_DELETE_SHOT_TO_ITEM
  );
  auto emit = [&](double x, double y) {
    if (script == nullptr) return;
    auto const pos = std::to_array<double>({x, y});
    if (extended && stage_controller->get_shot_manager()->early_sx) {
      // The 1.30 item handler receives a player contact flag before the graphic ID.
      script->request_event_lazy(event, [&] {
        return std::array{
          value::integer(object_id),
          script->create_real_array_value(pos),
          script->create_boolean_value(player_hit),
          value::integer(image)
        };
      }, 4);
    } else if (extended) {
      script->request_event_lazy(event, [&] {
        return std::array{value::integer(object_id), script->create_real_array_value(pos), value::integer(image)};
      }, 3);
    } else {
      script->request_event_lazy(event, [&] {
        return std::array{script->create_real_value(object_id), script->create_real_array_value(pos)};
      }, 2);
    }
  };
  auto reward = [&](double x, double y) {
    if (bit == StgShotManager::BIT_EV_DELETE_TO_ITEM && items && items->is_default_bonus_item_enable())
      items->grant_bonus({x, y});
  };
  engine::stg::ShotCore{data, row, extended, style}
    .geometry(*motion(), form() == Beam::curve ? &history() : nullptr)
    .convert(ready, emit, reward);
}

StgItemManager::StgItemManager(StgStageController* stage_controller) {
  stage_controller_                     = stage_controller;
  objects_                              = stage_controller->get_main_object_manager().get();
  list_item_data_                       = std::make_unique<StgItemDataList>();
  std::string dir                       = EPathProperty::get_system_image_directory();
  list_sprite_item_                     = std::make_unique<SpriteList2D>();
  list_sprite_item_->device             = &context();
  std::string              path_item    = dir + "System_Stg_Item.png";
  std::shared_ptr<Texture> texture_item = std::make_unique<Texture>();
  texture_item->device                  = &context();
  texture_item->create_from_file(path_item);
  list_sprite_item_->set_texture(texture_item);
  list_sprite_digit_              = std::make_unique<SpriteList2D>();
  list_sprite_digit_->device      = &context();
  // A native list reapplies its own blend when drawn, including the score pass.
  list_sprite_digit_->type_blend_ = DirectGraphics::MODE_BLEND_ADD_ARGB;
  list_sprite_item_->type_blend_  = DirectGraphics::MODE_BLEND_ALPHA;
  list_sprite_item_->item_quads = list_sprite_digit_->item_quads = true;
  std::string              path_digit                            = dir + "System_Stg_Digit.png";
  std::shared_ptr<Texture> texture_digit                         = std::make_unique<Texture>();
  texture_digit->device                                          = &context();
  texture_digit->create_from_file(path_digit);
  list_sprite_digit_->set_texture(texture_digit);
  default_bonus_item_enabled_ = true;
  collection_.all             = false;
}

auto StgItemManager::spawn_item(int type, std::int64_t owner, bool active) -> int {
  if ((type < ITEM_1UP || type > ITEM_BONUS) && type != ITEM_USER) return DxScript::ID_INVALID;
  if (active && extended_shots() && get_item_count() >= item_max) return DxScript::ID_INVALID;
  int id = object_table().add_item(type, owner);
  if (active) add_item(id);
  return id;
}

auto StgItemManager::add_item(int id) -> void {
  auto& objects = object_table();
  if (!objects.is_item_slot(static_cast<unsigned>(id))) return;
  list_obj_.push_back({id, objects.retain_item(id)});
  objects.set_object_active(id, true);
}

auto StgItemManager::active_ids() -> std::vector<int> {
  std::vector<int> ids;
  for (auto [id, ticket]: list_obj_)
    if (object_table().current_item(id, ticket)) ids.push_back(id);
  return ids;
}

auto StgItemManager::notify_move(int id, bool enable, int reason, double argument) -> void {
  auto* manager = stage_controller_->get_script_manager_p();
  if (!manager) return;
  auto script_item = manager->get_item_script();
  if (!script_item || !object_table().is_item_slot(static_cast<unsigned>(id))) return;
  int type = object_table().items_.type[object_table().row_index(static_cast<unsigned>(id))];
  if (enable) {
    script_item->request_event_lazy(std::to_underlying(StgStageItemConstant::EV_COLLECT_ITEM), [&] {
      // Upstream transports eventParam as uint64_t before creating the float.
      auto const param =
        argument >= -0x1p63 && argument < 0x1p63 ? static_cast<std::uint64_t>(static_cast<std::int64_t>(argument)) : 0;
      return std::array{
        value::integer(id),
        value::integer(type),
        value::integer(reason),
        value(&real_descriptor, static_cast<double>(param))
      };
    }, 4);
  } else {
    script_item->request_event_lazy(std::to_underlying(StgStageItemConstant::EV_CANCEL_ITEM), [&] {
      return std::array{value::integer(id), value::integer(type), value::integer(reason)};
    }, 3);
  }
}

auto StgItemManager::grant_bonus(Position point) -> void {
  auto [x, y] = point;
  auto* move  = object_table().movement_at(spawn_item(ITEM_BONUS));
  if (!move) return;
  move->set_position_x(x);
  move->set_position_y(y);
}

auto StgItemManager::run_frame_step() -> void {
  auto player = stage_controller_->get_player_object();
  if (player && context().client.dialect && context().client.dialect->semantics.typed_int64) {
    auto& objects = object_table();
    std::erase_if(list_obj_, [&](auto entry) {
      if (objects.current_item(entry.id, entry.ticket)) return false;
      objects.drop_item(entry.id, entry.ticket);
      return true;
    });
    auto const px = number<float>(player->x_value()), py = number<float>(player->y_value());
    auto const scope = player->get_item_intersection_radius();
    auto const reach = number<int>(ranges::min(scope * scope, static_cast<double>(std::numeric_limits<int>::max())));
    auto const line  = player->get_auto_item_collect_y();
    // Appends during events are visible in the same frame. Keep no vector
    // iterators across callbacks and revalidate every generation.
    for (std::size_t i{}; i < list_obj_.size(); ++i) {
      auto [id, ticket] = list_obj_[i];
      if (!objects.current_item(id, ticket)) continue;
      auto* m = objects.movement_at(id);
      if (!m) continue;
      auto       row    = objects.row_index(static_cast<unsigned>(id));
      auto&      flags  = objects.items_.flags[row];
      auto       option = collection_.options.find(id);
      auto       rule   = option == collection_.options.end() ? Collection::ItemOptions{} : option->second;
      bool       alive  = player->get_state() == StgPlayerObject::STATE_NORMAL;
      auto const x = number<float>(m->get_position_x()), y = number<float>(m->get_position_y());
      auto const dx = px - x, dy = py - y;
      auto const squared  = dx * dx + dy * dy;
      auto const distance = squared < 0x1p31f ? static_cast<int>(squared) : std::numeric_limits<int>::max();
      auto const radius   = number<std::uint32_t>(rule.radius.value_or(16.));
      if (alive && rule.intersection && std::cmp_less_equal(distance, radius * radius)) {
        collect_pickup(id);
        continue;
      }
      if (flags.attract) {
        if (!alive || collection_.cancel) {
          flags.attract = false;
          m->refresh();
          notify_move(id, false, alive ? 1 : 0);
        }
        continue;
      }
      if (!alive || !flags.permit) continue;
      int    reason{-1};
      double argument{};
      if ((rule.mask & 1) && distance <= reach) {
        reason   = 0;
        argument = player->get_item_intersection_radius();
      } else if ((rule.mask & 2) && (collection_.all || collection_.types.contains(objects.items_.type[row]))) {
        reason = 3;
      } else if ((rule.mask & 4) && line >= 0 && py <= static_cast<float>(line)) {
        reason   = 1;
        argument = line;
      } else if (rule.mask & 8) {
        for (auto const& circle: collection_.circles) {
          auto const cx = x - number<float>(circle.center.x), cy = y - number<float>(circle.center.y);
          auto const r = number<float>(circle.radius);
          if (cx * cx + cy * cy <= r * r) {
            reason   = 2;
            argument = r;
            break;
          }
        }
      }
      if (reason >= 0) {
        flags.attract = true;
        notify_move(id, true, reason, argument);
      }
    }
    collection_.circles.clear();
    collection_.types.clear();
    collection_.all = collection_.cancel = false;
    return;
  }
  if (player != nullptr)
    engine::stg::update_items(
      collection_, list_obj_, *player, object_table(), StgPlayerObject::STATE_NORMAL, [&](int id) {
      collect_pickup(id);
    }
    );
}

auto StgItemManager::render_frame(int target_priority) -> void {
  DirectGraphics* graphics = &context();
  if (filter && graphics->control.texture_filter) graphics->control.texture_filter(*filter);
  graphics->set_z_buffer_enable(false);
  graphics->set_z_write_enable(false);
  graphics->set_culling_mode(D3DCULL_NONE);
  graphics->set_lighting_enable(false);
  bool fog_enabled{};
  fog_enabled = graphics->is_fog_enable();
  if (fog_enabled) graphics->set_fog_enable(false);
  auto*              camera     = &graphics->plane();
  auto*              session    = graphics->services.graphics;
  bool const         subpixel   = session && session->subpixel_rendering();
  bool const         snap       = session && session->snap_centers();
  engine::math::Mat4 mat_camera = camera->matrix(subpixel);
  auto&              objects    = object_table();
  for (auto [id, ticket]: list_obj_) {
    if (!objects.current_item(id, ticket)) continue;
    auto row      = objects.row_index(static_cast<unsigned>(id));
    int  priority = number<int>(objects.items_.priority[row] * (objects.get_render_bucket_capacity() - 1) + .5);
    if (priority == target_priority) draw_item(id, mat_camera, subpixel, snap);
  }
  auto const submit_builtin = [&](auto& list, auto& poses) {
    if (session && session->preview.capture && session->preview.valid) session->preview.pending = poses;
    list->render_frame();
    if (session) session->preview.pending = {};
    list->reset_vertex_count();
    poses.clear();
  };
  if (extended_shots()) {
    graphics->set_blend_mode(DirectGraphics::MODE_BLEND_ADD_ARGB);
    submit_builtin(list_sprite_digit_, digit_motion_);
    graphics->set_blend_mode(DirectGraphics::MODE_BLEND_ALPHA);
    submit_builtin(list_sprite_item_, icon_motion_);
    queue_.submit(true);
  } else {
    int  count_blend_type = StgItemDataList::RENDER_TYPE_COUNT;
    auto blend_setting    = std::to_array<int>(
      {DirectGraphics::MODE_BLEND_ADD_ARGB,
       DirectGraphics::MODE_BLEND_ADD_RGB,
       DirectGraphics::MODE_BLEND_ALPHA,
       DirectGraphics::MODE_BLEND_SHADOW,
       DirectGraphics::MODE_BLEND_ALPHA_INV}
    );
    auto type_render = std::to_array<int>(
      {StgItemDataList::RENDER_ADD_ARGB,
       StgItemDataList::RENDER_ADD_RGB,
       StgItemDataList::RENDER_ALPHA,
       StgItemDataList::RENDER_SHADOW,
       StgItemDataList::RENDER_ALPHA_INV}
    );

    for (int i_blend = 0; i_blend < count_blend_type; i_blend++) {
      graphics->set_blend_mode(static_cast<unsigned>(blend_setting[static_cast<std::size_t>(i_blend)]));
      if (blend_setting[static_cast<std::size_t>(i_blend)] == DirectGraphics::MODE_BLEND_ADD_ARGB) {
        submit_builtin(list_sprite_digit_, digit_motion_);
      } else if (blend_setting[static_cast<std::size_t>(i_blend)] == DirectGraphics::MODE_BLEND_ALPHA) {
        submit_builtin(list_sprite_item_, icon_motion_);
      }
      auto* list_renderer = list_item_data_->get_renderer_list(type_render[static_cast<std::size_t>(i_blend)]);
      int   i_render      = 0;
      for (i_render = 0; std::cmp_less(i_render, list_renderer->size()); i_render++)
        (list_renderer->at(static_cast<std::size_t>(i_render)))->render_frame();
    }
  }
  if (fog_enabled) graphics->set_fog_enable(true);
  if (filter && graphics->control.texture_filter) graphics->control.texture_filter(std::nullopt);
}

auto StgItemManager::visible_priorities() const -> RenderPriorities {
  auto const world = stage_controller_ ? stage_controller_->get_main_object_manager() : nullptr;
  auto const count = world ? world->get_render_bucket_capacity() : 0;
  if (count <= 0) return {};
  RenderPriorities result(count);
  for (auto const& [id, ticket]: list_obj_) {
    if (!world->current_item(id, ticket)) continue;
    result.mark(
      number<int>(
        world->items_.priority[world->row_index(static_cast<unsigned>(id))] * static_cast<double>(count - 1) + .5
      )
    );
  }
  return result;
}

auto StgItemManager::load_item_data(std::string const& path, bool reload) -> bool {
  return list_item_data_->add_item_data_list(path, reload);
}

auto StgItemManager::collect_items_all() -> void { collection_.all = true; }

auto StgItemManager::collect_items_by_type(int type) -> void { collection_.types.insert(type); }

auto StgItemManager::collect_items_in_circle(DxCircle circle) -> void {
  collection_.circles.push_back({
    {circle.x_value(), circle.y_value()},
    circle.get_r()
  });
}

auto StgItemManager::cancel_collect_items() -> void { collection_.cancel = true; }

auto StgItemDataList::add_item_data_list(std::string const& path, bool reload) -> bool {
  if (!reload && list_read_path_.find(path) != list_read_path_.end()) return true;
  auto source = context().stage_text ? context().stage_text(path, reload) : std::string{};
  if (source.empty()) {
    auto reader = context().get_file_reader(path);
    if (!reader || !reader->open_stream()) {
      fail(ErrorUtility::get_file_not_found_error_message(path));
      return false;
    }
    source = reader->read_all_string();
  }
  auto loaded = engine::stg::parse_item_data(source, path, table_, [&](std::string const& path_image) {
    std::shared_ptr<Texture> texture = std::make_unique<Texture>();
    texture->device                  = &context();
    bool texture_loaded              = texture->create_from_file(path_image);
    if (!texture_loaded) return -1;
    int texture_slot_index = -1;
    for (int i_texture = 0; std::cmp_less(i_texture, list_texture_.size()); i_texture++) {
      std::shared_ptr<Texture> t_search = list_texture_[static_cast<std::size_t>(i_texture)];
      if (t_search->data && texture->data && t_search->data->name == texture->data->name) {
        texture_slot_index = i_texture;
        break;
      }
    }
    if (texture_slot_index < 0) {
      texture_slot_index = static_cast<int>(list_texture_.size());
      list_texture_.push_back(texture);
      for (int i_render = 0; std::cmp_less(i_render, list_renderer_.size()); i_render++) {
        auto render = std::make_unique<StgItemRenderer>();
        render->set_texture(texture);
        list_renderer_[static_cast<std::size_t>(i_render)].push_back(std::move(render));
      }
    }
    return texture_slot_index;
  }, extended_shots());
  if (!loaded) {
    Logger::write_error(
      std::format(
        "Failed to load item data: {}\r\n\t[Line={}] ({})",
        PathProperty::reduce_module_directory(path).c_str(),
        table_.error_line,
        loaded.error().c_str()
      )
    );
    return false;
  }
  for (auto id: table_.updated) list_data_.put(id, std::make_unique<StgItemData>(this, table_.entries[id]));
  list_read_path_.insert(path);
  Logger::write_top(std::format("Loaded item data: {}", PathProperty::reduce_module_directory(path).c_str()));
  return true;
}

auto StgItemData::get_texture() -> std::shared_ptr<Texture> const& {
  return list_item_data_->get_texture(entry_->texture_index);
}

auto StgItemData::get_renderer() -> StgItemRenderer* {
  constexpr std::array<BlendMapping, 5> mapping{
    {
     {DirectGraphics::MODE_BLEND_ALPHA, StgItemDataList::RENDER_ALPHA},
     {DirectGraphics::MODE_BLEND_SHADOW, StgItemDataList::RENDER_SHADOW},
     {DirectGraphics::MODE_BLEND_ALPHA_INV, StgItemDataList::RENDER_ALPHA_INV},
     {DirectGraphics::MODE_BLEND_ADD_RGB, StgItemDataList::RENDER_ADD_RGB},
     {DirectGraphics::MODE_BLEND_ADD_ARGB, StgItemDataList::RENDER_ADD_ARGB},
     }
  };
  for (auto [mode, render]: mapping)
    if (mode == entry_->render_blend)
      return list_item_data_->get_renderer({.texture = entry_->texture_index, .blend = render});
  return nullptr;
}

auto StgItemData::get_renderer(int type) -> StgItemRenderer* {
  return list_item_data_->get_renderer({.texture = entry_->texture_index, .blend = type});
}

auto StgItemRenderer::render_frame() -> void {
  if (batch.vertices.empty()) return;
  auto* host = context().services.graphics;
  if (host && host->preview.capture && !batch.motion.empty()) {
    if (batch.motion.size() * 6 != batch.vertices.size()) host->preview.valid = false;
    else host->preview.pending = batch.motion;
  }
  context().draw(
    {session::Primitive::triangles,
     static_cast<int>(batch.vertices.size() / 3),
     batch.vertices.data(),
     {},
     0,
     true,
     false},
    textures[0] ? textures[0]->data.get() : nullptr,
    {}
  );
  if (host) host->preview.pending = {};
  batch.clear();
}

auto StgItemManager::resolve_preview(ecs::Point player) -> bool {
  auto& objects = object_table();
  auto* host    = context().services.graphics;
  if (!host) return false;
  for (auto& track: host->preview.tracks) {
    auto& pose = track.pose;
    if (pose.role != ecs::TrackRole::item || pose.hold) continue;
    auto const id = pose.key.object.id;
    if (
      pose.key.manager != reinterpret_cast<std::uintptr_t>(&objects)
      || objects.slot_ticket(id).generation != pose.key.object.generation
    ) {
      pose.freeze();
      continue;
    }
    auto*      body    = objects.movement_at(static_cast<int>(id));
    auto const attract = objects.items_.flags[objects.row_index(id)].attract;
    if (attract && host->preview.input_pending) {
      pose.to = pose.from;
      continue;
    }
    if (
      !body
      || !body->process_movement
      || (attract && (!body->get_pattern() || body->get_pattern()->type_code() != MovePattern::TYPE_OTHER))
    ) {
      pose.freeze();
      continue;
    }
    auto const next = body->preview(
      {
        .player = Position{player.x, player.y},
          .attracted = attract, .item_known = true
    },
      &pose
    );
    if (!next) {
      pose.freeze();
      continue;
    }
    pose.to = pose.snap ? ecs::Point{std::trunc(next->x), std::trunc(next->y)} : ecs::Point{next->x, next->y};
  }
  return true;
}

auto StgItemManager::clip_bounds() -> engine::simd::Bounds {
  double width = context().get_screen_width(), height = context().get_screen_height();
  double left = -64., right = 64., bottom = 64.;
  if (extended_shots()) {
    auto frame = stage_controller_->get_stage_information()->get_stg_frame_rect();
    width      = frame.right - frame.left;
    height     = frame.bottom - frame.top;
    if (auto* enemies = stage_controller_->get_enemy_manager()) {
      left   = enemies->delete_clip[0];
      right  = enemies->delete_clip[2];
      bottom = enemies->delete_clip[3];
    }
  }
  if (clip) {
    left   = -clip->left;
    right  = clip->right;
    bottom = clip->bottom;
  }
  return {left, -std::numeric_limits<double>::infinity(), width + right, height + bottom};
}

auto StgItemManager::apply_clip(int id) -> void {
  auto* m = object_table().movement_at(id);
  if (!m) return;
  auto entry = collection_.options.find(id);
  if (entry != collection_.options.end() && !entry->second.auto_delete) return;
  auto const [left, top, right, bottom] = clip_bounds();
  if (m->get_position_x() < left || m->get_position_x() > right || m->get_position_y() > bottom)
    object_table().delete_object(id);
}

auto StgItemManager::advance_single_item(int id) -> void {
  auto& objects = object_table();
  auto* m       = objects.movement_at(id);
  if (!m || !stage_controller_) return;
  engine::stg::tick_item(objects.items_, objects.row_index(static_cast<unsigned>(id)), *m, [&] {
    auto p = stage_controller_->get_player_object();
    if (!p) return engine::stg::Position{};
    return engine::stg::Position{p->x_value(), p->y_value()};
  }, [&] { m->stage_move(); }, [&] {
    auto player = stage_controller_->get_player_object();
    return player && player->get_state() == StgPlayerObject::STATE_NORMAL;
  }, [&] { collect_pickup(id); }, [&] { objects.delete_object(id); }, [&] { apply_clip(id); }, default_motion(id));
}

auto StgItemManager::set_image_ref(ImageSelection selection) -> void {
  auto [id, image] = selection;
  auto& objects    = object_table();
  auto  row        = objects.row_index(static_cast<unsigned>(id));
  if (!objects.items_.flags[row].user) return;
  objects.items_.image[row] = image;
  auto data                 = list_item_data_->get_data(image);
  if (data != nullptr) objects.items_.type[row] = data->get_item_type();
}

auto StgItemManager::collect_pickup(int id) -> void {
  auto&      objects = object_table();
  auto&      items   = objects.items_;
  auto       row     = objects.row_index(static_cast<unsigned>(id));
  auto       flags   = items.flags[row];
  auto const ticket  = objects.slot_ticket(static_cast<unsigned>(id));
  engine::stg::Pickup{items.type[row], flags.user, flags.show_score, items.score[row]}.collect({[&](auto value) {
    auto* source = objects.movement_at(id);
    if (!source) return;
    auto x = source->get_position_x(), y = source->get_position_y();
    auto popup = spawn_item(ITEM_SCORE);
    if (popup < 0) return;
    auto* m = objects.movement_at(popup);
    if (!m) return;
    m->set_position_x(x);
    m->set_position_y(y);
    items.score[objects.row_index(static_cast<unsigned>(popup))] = value;
  }, [&](auto value) { stage_controller_->get_stage_information()->add_score(value); }, [&](int type, bool user) {
    bool const typed = context().client.dialect && context().client.dialect->semantics.typed_int64;
    auto       args  = [&] {
      if (typed) return std::array{value::integer(type), value::integer(id)};
      return std::array{
        value(&real_descriptor, static_cast<double>(type)), value(&real_descriptor, static_cast<double>(id))
      };
    };
    if (typed || !user)
      if (auto player = stage_controller_->get_player_object())
        if (auto script = player->get_player_script())
          script->request_event_lazy(StgStageItemScript::EV_GET_ITEM, args, 2);
    if (auto* manager = stage_controller_->get_script_manager_p())
      if (auto script = manager->get_item_script())
        script->request_event_lazy(StgStageItemScript::EV_GET_ITEM, args, 2);
  }, [&] {
    if (objects.current_item(id, ticket)) objects.delete_object(id);
  }});
}

auto StgItemManager::draw_item(int id, engine::math::Mat4 mat, bool subpixel, bool snap) -> void {
  auto& objects = object_table();
  auto& items   = objects.items_;
  auto  row     = objects.row_index(static_cast<unsigned>(id));
  if (auto it{collection_.options.find(id)}; it != collection_.options.end())
    snap = stg::enabled(it->second.rounding, snap);
  if (items.flags[row].user) {
    draw_user(id, mat, subpixel, snap);
    return;
  }
  auto*                 m = objects.movement_at(id);
  engine::stg::Position pos{m->get_position_x(), m->get_position_y()};
  if (snap) pos = {std::trunc(pos.x), std::trunc(pos.y)};
  auto const record = [&](auto& poses, bool fixed, unsigned primitive = 0u) {
    auto* host = context().services.graphics;
    if (!host || !host->preview.capture || !host->preview.valid) return;
    auto const index    = static_cast<unsigned>(id);
    auto&      snapshot = host->preview;
    if (poses.size() >= session::DrawSnapshot::capacity)
      return snapshot.reject(session::DrawSnapshot::Reason::resource);
    snapshot.has_items = true;
    poses.push_back(
      ecs::MotionSnapshot{
        .key =
          {.manager   = reinterpret_cast<std::uintptr_t>(&objects),
                .epoch     = snapshot.epoch,
                .object    = {index, objects.slot_ticket(index).generation},
                .primitive = primitive},
        .from = {pos.x, pos.y},
        .to   = {pos.x, pos.y},
        .role = ecs::TrackRole::item,
        .hold = fixed,
        .snap = snap
    }
    );
  };
  if (items.type[row] != ITEM_SCORE) {
    auto   icon     = engine::stg::item_icon(items.type[row], pos);
    auto*  renderer = get_item_renderer();
    auto   r        = icon.src;
    RECT_D src{
      static_cast<double>(r.left),
      static_cast<double>(r.top),
      static_cast<double>(r.right),
      static_cast<double>(r.bottom)
    };
    renderer->buffer.color = icon.color;
    renderer->set_position({number<float>(pos.x), number<float>(icon.y), 0});
    renderer->scale_ = {number<float>(icon.scale), number<float>(icon.scale), number<float>(icon.scale)};
    renderer->set_source_rectangle(src);
    renderer->set_destination_center();
    renderer->append_vertex();
    record(icon_motion_, !translation_only(mat) || icon.y != pos.y);
    return;
  }
  auto* renderer         = get_digit_renderer();
  renderer->scale_       = {1, 1, 1};
  renderer->buffer.color = items.color[row];
  renderer->set_position({});
  unsigned digit_index{};
  auto     emit = [&](auto digit) {
    RECT_D src{static_cast<double>(digit.src.left), 0., static_cast<double>(digit.src.right), 31.};
    RECT_D dest{digit.left, digit.top, digit.right, digit.bottom};
    renderer->set_source_rectangle(src);
    renderer->set_destination_rect(dest);
    renderer->append_vertex();
    record(digit_motion_, !translation_only(mat), ++digit_index);
  };
  engine::stg::digits(items.score[row], pos, emit);
}

auto StgItemManager::draw_user(int id, engine::math::Mat4 mat, bool subpixel, bool snap) -> void {
  auto& items = object_table().items_;
  auto  r     = object_table().row_index(static_cast<unsigned>(id));
  if (!items.flags[r].visible) return;
  auto def = list_item_data_->get_data(items.image[r]);
  if (def == nullptr) return;

  auto*       m       = object_table().movement_at(id);
  auto const& texture = def->get_texture();
  if (!texture || !m) return;
  auto const        mode = items.blend[r] ? items.blend[r] : def->get_render_type();
  QuadBatchBuilder* batch{};
  if (extended_shots()) {
    auto&      targets = object_table().slot_targets;
    auto const it      = targets.find(id);
    batch              = queue_.select(mode, *texture, it == targets.end() ? dx::Image{} : it->second, items.shader[r]);
  } else if (auto* renderer = def->get_renderer()) batch = &renderer->batch;
  if (!batch) return;
  auto const begin = batch->vertices.size();
  engine::stg::ItemDraw{
    .position = {m->get_position_x(), m->get_position_y()},
    .angle    = items.angle[r],
    .scale    = items.scale[r],
    .z        = items.z[r],
    .color    = items.color[r],
    .age      = items.age[r],
    .blend    = items.blend[r],
    .subpixel = subpixel,
    .snap     = snap
  }
    .render(
      def->entry(), {static_cast<float>(texture->get_width()), static_cast<float>(texture->get_height())}, mat, *batch
    );
  auto* host = context().services.graphics;
  if (!host || !host->preview.capture || !host->preview.valid || begin == batch->vertices.size()) return;
  auto&      snapshot = host->preview;
  auto const count    = batch->vertices.size() / 6;
  if (batch->vertices.size() % 6 || count > session::DrawSnapshot::capacity || begin != batch->motion.size() * 6)
    return snapshot.reject(session::DrawSnapshot::Reason::geometry);
  auto const index = static_cast<unsigned>(id);
  auto const x = m->get_position_x(), y = m->get_position_y();
  auto const p       = ecs::Point{snap ? std::trunc(x) : x, snap ? std::trunc(y) : y};
  snapshot.has_items = true;
  batch->motion.resize(
    count,
    ecs::MotionSnapshot{
      .key =
        {.manager = reinterpret_cast<std::uintptr_t>(&object_table()),
              .epoch   = snapshot.epoch,
              .object  = {index, object_table().slot_ticket(index).generation}},
      .from = p,
      .to   = p,
      .role = ecs::TrackRole::item,
      .hold = object_table().slot_targets.contains(id) || !translation_only(mat) || batch->vertices.size() != begin + 6,
      .snap = snap
  }
  );
}
}  // namespace engine::stg::game
