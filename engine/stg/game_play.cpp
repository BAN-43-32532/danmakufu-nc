module dnc.engine.stg.game;
import std;
import dnc.engine.session.presentation;
import dnc.engine.core.type;
import dnc.engine.core.directory;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace engine::stg::game {
static constexpr auto half(int extent) noexcept -> int { return extent / 2; }

StgStageController::StgStageController(StgSystemController* system_controller): system_controller_{system_controller} {}

auto StgStageController::get_system_information() const noexcept -> StgSystemInformation* {
  return system_controller_ ? system_controller_->get_system_information() : nullptr;
}

StgStageController::~StgStageController() {
  intersection_manager_ = nullptr;
  item_manager_         = nullptr;
  shot_manager_         = nullptr;
  enemy_manager_        = nullptr;
  object_manager_main_  = nullptr;
  script_manager_       = nullptr;
}

auto StgStageController::initialize_combat(std::shared_ptr<StgStageInformation> const& info) -> void {
  info_stage_                  = info;
  object_manager_main_         = std::make_unique<StgStageScriptObjectManager>(this);
  script_manager_              = std::make_unique<StgStageScriptManager>(this);
  enemy_manager_               = std::make_unique<StgEnemyManager>(this);
  shot_manager_                = std::make_unique<StgShotManager>(this);
  item_manager_                = std::make_unique<StgItemManager>(this);
  intersection_manager_        = std::make_unique<StgIntersectionManager>();
  intersection_manager_->world = object_manager_main_.get();
}

auto StgStageController::initialize_state(std::shared_ptr<StgStageStartData> const& start_data) -> void {
  auto* info_system = get_system_information();
  if (!start_data || !info_system || !start_data->get_stage_information()) return;
  context().perform(Action::reset_fpu);
  EDirectInput* input = &context();
  input->clear_key_state();
  auto const& profile  = context().client.dialect;
  bool const  extended = profile && profile->semantics.typed_int64;
  if (!extended) {
    auto& camera = context().projection();
    camera.reset();
    camera.set_projection(384, 448, 10, 2000);
    context().reset_plane();
  }
  std::shared_ptr<StgStageInformation>          info_stage        = start_data->get_stage_information();
  std::shared_ptr<ReplayInformation::StageData> replay_stage_data = start_data->get_stage_replay_data();
  std::shared_ptr<StgStageInformation>          prev_stage_data   = start_data->get_prev_stage_information();
  std::shared_ptr<StgPlayerInformation>         prev_player_info  = start_data->get_prev_player_information();
  info_stage_                                                     = std::move(info_stage);
  if (!replay_stage_data && system_controller_->trace_replay) {
    auto        candidate = system_controller_->trace_replay->get_stage_data(info_stage_->get_stage_index());
    auto const& main      = info_stage_->get_main_script_information();
    if (
      candidate
      && main
      && candidate->get_main_script_id() == main->id_value()
      && candidate->get_main_script_name() == PathProperty::get_file_name(main->get_script_path())
    ) {
      replay_stage_data = std::move(candidate);
      info_system->set_active_replay_information(std::move(system_controller_->trace_replay));
    }
  }
  info_stage_->set_replay(replay_stage_data != nullptr);
  auto const info_main   = info_stage_->get_main_script_information();
  auto const info_parent = info_system->get_main_script_information();
  if (!info_main || (!info_stage_->is_replay() && !info_parent))
    return info_system->record_error("missing main script");
  auto const mode = profile
                    ? profile->semantics.rng
                    : script::resolve_dialect(system_controller_->game_mode, script::DetectedEngine::ph3).semantics.rng;
  info_stage_->get_mersenne_twister()->set_mode(
    engine::stg::stage_rng(mode, system_controller_->replay_rng, info_stage_->is_replay())
  );
  static_assert(
    engine::stg::replay_keys
    == std::array<int, 11>{
      EDirectInput::KEY_LEFT,
      EDirectInput::KEY_RIGHT,
      EDirectInput::KEY_UP,
      EDirectInput::KEY_DOWN,
      EDirectInput::KEY_SHOT,
      EDirectInput::KEY_BOMB,
      EDirectInput::KEY_SLOWMOVE,
      EDirectInput::KEY_USER1,
      EDirectInput::KEY_USER2,
      EDirectInput::KEY_OK,
      EDirectInput::KEY_CANCEL
    }
  );
  key_replay_manager_ = std::make_unique<KeyReplayManager>(&context());
  engine::stg::configure_keys(
    *key_replay_manager_, info_stage_->is_replay(), info_system->get_replay_target_key_list()
  );
  if (replay_stage_data == nullptr) replay_stage_data = std::make_unique<ReplayInformation::StageData>();
  info_stage_->set_replay_data(replay_stage_data);
  info_slow_ = std::make_unique<PseudoSlowInformation>(extended ? context().standard_fps : STANDARD_FPS);

  clock_active_ = true;
  if (prev_stage_data != nullptr) info_stage_->inherit(*prev_stage_data);
  if (!engine::stg::prepare_replay(
        *info_stage_, *replay_stage_data, *key_replay_manager_, system_controller_->live_stage_seed, [&] {
    std::string path_parent_script   = info_parent->get_script_path();
    std::string path_main_script     = info_main->get_script_path();
    std::string filename_main_script = PathProperty::get_file_name(path_main_script);
    std::string path_main_script_relative =
      PathProperty::get_relative_directory({.from = path_parent_script, .to = path_main_script});
    replay_stage_data->set_main_script_id(info_main->id_value());
    replay_stage_data->set_main_script_name(filename_main_script);
    replay_stage_data->set_main_script_relative_path(path_main_script_relative);
  }, [&](engine::stg::PlayerStats stats) {
    prev_player_info                                          = std::make_unique<StgPlayerInformation>();
    static_cast<engine::stg::PlayerStats&>(*prev_player_info) = stats;
  }
      ))
    return info_system->record_error("invalid replay key record");
  // A player may mount an archive during initialization. Loose files have priority over every
  // mount. Retain only units whose entire verified include tree came from loose files.
  auto const&                 cache    = system_controller_->get_script_engine_cache();
  auto*                       files    = context().client.files;
  auto const*                 original = cache ? cache->committing : nullptr;
  ScriptEngineCache::Prepared loose;
  if (original && files && files->catalog().valid(original->ticket)) {
    auto const physical = [&](std::wstring const& name) {
      return files->catalog().lookup(io::utf8_path(name), [](auto const& stamp) { return !stamp.archived; });
    };
    for (auto const& [name, unit]: original->units) {
      if (physical(name) && ranges::all_of(unit->dependencies.inputs, physical, &script::Include::path))
        loose.units.emplace(name, unit);
    }
  }

  struct Restore {
    ScriptEngineCache*                 cache;
    ScriptEngineCache::Prepared const* before;

    ~Restore() {
      if (before) cache->committing = before;
    }
  } restore{cache.get(), original};

  auto const refresh = [&] {
    if (loose.units.empty()) return;
    auto const next = files->catalog().ticket();
    if (next != original->ticket) {
      loose.ticket      = next;
      cache->committing = &loose;
    }
  };
  initialize_combat(info_stage_);
  pause_manager_                           = std::make_unique<StgPauseScene>(system_controller_);
  StgPackageController* package_controller = system_controller_->get_package_controller();
  if (package_controller != nullptr) {
    auto                           package_script_manager = package_controller->get_script_manager();
    std::shared_ptr<ScriptManager> stage_script_manager   = script_manager_;
    ScriptManager::add_relative_script_manager_mutual(package_script_manager, stage_script_manager);
  }
  std::shared_ptr<StgStageScriptObjectManager> object_manager = script_manager_->get_object_manager();
  std::string dir_info = PathProperty::get_file_directory(info_main->get_script_path());
  ELogger::write_top(
    std::format("Main script: [{}]", PathProperty::reduce_module_directory(info_main->get_script_path()).c_str())
  );
  std::string path_system_script = info_main->get_system_path();
  if (path_system_script == ScriptInformation::DEFAULT)
    path_system_script = EPathProperty::get_stg_default_script_directory() + "Default_System.txt";
  if (path_system_script.size() > 0) {
    path_system_script = EPathProperty::extend_relative_to_full(dir_info, path_system_script);
    ELogger::write_top(
      std::format("System script: [{}]", PathProperty::reduce_module_directory(path_system_script).c_str())
    );
    if (!engine::stg::launch(script_manager_, {path_system_script, StgStageScript::TYPE_SYSTEM})) return;
  }
  refresh();
  std::shared_ptr<StgPlayerObject>         obj_player  = nullptr;
  std::shared_ptr<ScriptInformation const> info_player = info_stage_->get_player_script_information();
  if (info_player == nullptr) return info_system->record_error("player not found");
  std::string path_player_script = info_player->get_script_path();
  if (path_player_script.size() > 0) {
    ELogger::write_top(
      std::format("Player script: [{}]", PathProperty::reduce_module_directory(path_player_script).c_str())
    );
    int id_player = object_manager->create_player_object();
    obj_player    = as_stg_shared<StgPlayerObject>(get_main_render_object(id_player));
    if (
      obj_player == nullptr
      || !engine::stg::launch(script_manager_, {path_player_script, StgStageScript::TYPE_PLAYER}, [&](auto id) {
      stage_setup_replay_target_common_data_area(id);
      auto base = script_manager_->get_script(id);
      if (base == nullptr || base->get_script_type() != StgStageScript::TYPE_PLAYER) return false;
      obj_player->set_script(std::static_pointer_cast<StgStagePlayerScript>(base));
      script_manager_->set_player_script_id(id);
      return true;
    })
    )
      return;
    if (prev_player_info != nullptr) obj_player->set_player_information(prev_player_info);
  }
  if (obj_player != nullptr) info_stage_->set_player_object_information(obj_player->get_player_information());
  refresh();
  auto main = engine::stg::stage_script(
    {engine::stg::ScriptType(info_main->type_code()),
     info_main->get_script_path(),
     EPathProperty::get_system_resource_directory()}
  );
  if (
    !main.path.empty() && !engine::stg::launch(script_manager_, {main.path, StgStageScript::TYPE_STAGE}, [&](auto id) {
    if (main.load_common) stage_setup_replay_target_common_data_area(id);
    return true;
  })
  )
    return;
  refresh();
  std::string path_back = info_main->get_background_path();
  if (path_back == ScriptInformation::DEFAULT) path_back = "";
  if (path_back.size() > 0) {
    path_back = EPathProperty::extend_relative_to_full(dir_info, path_back);
    ELogger::write_top(
      std::format("Background script: [{}]", PathProperty::reduce_module_directory(path_back).c_str())
    );
    if (!engine::stg::launch(script_manager_, {path_back, StgStageScript::TYPE_STAGE})) return;
  }
  std::string path_bgm = info_main->get_bgm_path();
  if (path_bgm == ScriptInformation::DEFAULT) path_bgm = "";
  if (!extended && !path_bgm.empty()) {
    path_bgm = EPathProperty::extend_relative_to_full(dir_info, path_bgm);
    ELogger::write_top(std::format("BGM: [{}]", PathProperty::reduce_module_directory(path_bgm).c_str()));
    std::shared_ptr<SoundPlayer> player = context().get_player(path_bgm);
    if (player != nullptr) {
      player->set_sound_division(0);
      SoundPlayer::PlayStyle style;
      style.set_loop_enable(true);
      player->start_voice_playback(style);
    }
  }
  if (!info_stage_->is_replay()) {
    obj_player = get_player_object();
    if (obj_player != nullptr) {
      replay_stage_data->set_player_life(obj_player->get_life());
      replay_stage_data->set_player_bomb_count(obj_player->get_spell());
      replay_stage_data->set_player_power(obj_player->get_power());
      replay_stage_data->set_player_rebirth_frame(obj_player->get_rebirth_frame());
    }
    path_player_script                 = info_player->get_script_path();
    std::string filename_player_script = PathProperty::get_file_name(path_player_script);
    replay_stage_data->set_player_script_file_name(filename_player_script);
    replay_stage_data->set_player_script_id(info_player->id_value());
    replay_stage_data->set_player_script_replay_name(info_player->get_replay_name());
  }
  info_stage_->set_stage_start_time(context().elapsed_clock());
}

auto StgStageController::close_scene() -> void {
  clock_active_ = false;
  if (!info_stage_->is_replay()) {
    auto  replay_stage_data = info_stage_->get_replay_data();
    auto* record            = replay_stage_data->get_replay_key_record();
    record->clear_contents();
    key_replay_manager_->write_record(*record);
    info_stage_->close(*replay_stage_data, static_cast<int>(context().ticks()));
  }
  if (
    system_controller_->get_system_information()->is_package_mode()
    && script_manager_
    && context().client.dialect
    && context().client.dialect->semantics.typed_int64
  )
    script_manager_->orphan_all_scripts();
}

auto StgStageController::stage_setup_replay_target_common_data_area(std::int64_t id_script) -> void {
  auto base = script_manager_->get_script(id_script);
  if (base == nullptr) return;
  auto* script = static_cast<StgStageScript*>(base.get());
  value res    = script->request_event(stage_event(StgStageScript::EV_REQUEST_REPLAY_TARGET_COMMON_AREA));
  auto  areas  = engine::stg::requested_areas(res);
  if (areas.empty()) return;
  auto record = info_stage_->get_replay_data();
  auto common = system_controller_->get_common_data_manager();
  if (record != nullptr && common != nullptr)
    engine::stg::synchronize_areas(*common, *record, info_stage_->is_replay(), areas);
}

auto StgStageController::run_frame_step() -> void {
  auto* info_system = get_system_information();
  if (!info_system) return;
  using P                         = engine::stg::Phase;
  auto*                   input   = &context();
  bool                    package = info_system->is_package_mode();
  engine::stg::FrameInput keys{
    package,
    !package && !input->is_target_key_code(DIK_BACK) && input->get_key_state(DIK_BACK) == KEY_PUSH,
    input->get_virtual_key_state(EDirectInput::KEY_PAUSE) == KEY_PUSH
  };
  auto phase = [](int n) {
    if (context().phase) context().phase(n);
  };
  std::shared_ptr<StgPlayerObject> frame_player;
  info_stage_->work(keys, [&](P op) {
    switch (op) {
    case P::retry: info_system->set_retry(); break;
    case P::observe:
      if (context().trace) {
        context().trace->mark(
          Trace::stage,
          static_cast<std::uint64_t>(info_stage_->get_stage_index()),
          static_cast<std::uint64_t>(info_stage_->get_current_frame())
        );
        context().trace->mark(Trace::pause, info_stage_->is_pause());
      }
      break;
    case P::pause     : pause_manager_->start_scene(); break;
    case P::resume    : pause_manager_->finish_sequence(); break;
    case P::pause_work: pause_manager_->run_frame_step(); break;
    case P::keys:
      key_replay_manager_->update_state_for_frame();
      if (input->client.dialect && input->client.dialect->semantics.typed_int64) object_manager_main_->cleanup_stage();
      if (context().trace)
        for (int key = EDirectInput::KEY_LEFT; key <= EDirectInput::KEY_USER2; ++key)
          context().trace->mark(
            Trace::replay,
            static_cast<std::uint64_t>(key),
            static_cast<std::uint64_t>(input->get_virtual_key_state(key))
          );
      break;
    case P::system: script_manager_->run_frame_step(StgStageScript::TYPE_SYSTEM); break;
    case P::stage : script_manager_->run_frame_step(StgStageScript::TYPE_STAGE); break;
    case P::shot  : script_manager_->run_frame_step(StgStageScript::TYPE_SHOT); break;
    case P::item  : script_manager_->run_frame_step(StgStageScript::TYPE_ITEM); break;
    case P::move_player:
      frame_player = get_player_object();
      if (frame_player) frame_player->apply_movement();
      break;
    case P::player: script_manager_->run_frame_step(StgStageScript::TYPE_PLAYER); break;
    case P::objects:
      phase(1);
      object_manager_main_->work_stage_objects(*intersection_manager_);
      break;
    case P::enemies: enemy_manager_->run_frame_step(); break;
    case P::shots  : shot_manager_->run_frame_step(); break;
    case P::items  : item_manager_->run_frame_step(); break;
    case P::enemy_hits:
      phase(2);
      enemy_manager_->regist_intersection_target();
      break;
    case P::shot_hits : shot_manager_->regist_intersection_target(); break;
    case P::collisions: intersection_manager_->run_frame_step(); break;
    case P::finish_hits:
      phase(0);
      if (input->client.dialect && input->client.dialect->semantics.typed_int64)
        if (frame_player) frame_player->send_graze_event();
      break;
    case P::sample: info_stage_->get_replay_data()->add_frame_per_second(context().get_current_fps()); break;
    default       : break;
    }
  });
}

namespace {
auto render_anchor(StgStageController& stage, auto&& submit) -> void {
  auto* host = context().services.graphics;
  if (!host || !host->preview.capture || !host->preview.valid) return submit();
  {
    auto& preview = host->preview;
    auto* enemies = stage.get_enemy_manager();
    auto  manager = stage.get_main_object_manager();
    if (enemies) {
      auto const* hits = stage.get_intersection_manager();
      for (auto const& enemy: enemies->get_enemy_list()) {
        if (!enemy || !enemy->is_visible()) continue;
        auto const id   = static_cast<unsigned>(enemy->get_object_id());
        auto       pose = enemy->preview_enemy(
          {
            .manager = reinterpret_cast<std::uintptr_t>(manager.get()),
            .epoch   = preview.epoch,
            .object  = {id, manager->slot_ticket(id).generation}
        },
          hits ? hits->collision_tick() : 0
        );
        if (preview.enemies.size() >= session::DrawSnapshot::capacity) {
          preview.reject(session::DrawSnapshot::Reason::enemy);
          break;
        }
        preview.enemies.push_back(pose);
      }
      ranges::sort(preview.enemies, {}, [](auto const& pose) { return pose.key.object.id; });
    }
    if (auto* player = stage.borrow_player()) {
      auto const id     = static_cast<unsigned>(manager->get_player_object_id());
      auto const radius = player->preview_radius();
      auto const origin = ecs::Point{player->x_value(), player->y_value()};
      preview.player    = ecs::MotionSnapshot{
        .key =
          {.manager = reinterpret_cast<std::uintptr_t>(manager.get()),
                .epoch   = preview.epoch,
                .object  = {id, manager->slot_ticket(id).generation}},
        .from   = origin,
        .to     = origin,
        .radius = radius,
        .role   = ecs::TrackRole::player,
        .lethal = radius > 0.
      };
    }
  }
  submit();
  if (!host->preview.valid) return;
  auto& snapshot = host->preview;
  auto* scripts  = stage.get_script_manager_p();
  if (!scripts) return;
  auto manager = stage.get_main_object_manager();
  if (snapshot.has_items && !snapshot.player)
    for (auto& track: snapshot.tracks)
      if (track.pose.role == ecs::TrackRole::item) track.pose.freeze();
  for (auto& track: snapshot.tracks) {
    auto&      pose = track.pose;
    auto const id   = pose.key.object.id;
    if (
      !pose.hold
      && pose.role == ecs::TrackRole::visual
      && pose.key.manager == reinterpret_cast<std::uintptr_t>(manager.get())
    ) {
      if (auto* body = manager->movement_at(static_cast<int>(id))) {
        pose.parent = body->parent_id;
        if (auto const next = body->preview({}, &pose)) pose.to = {next->x, next->y};
        else pose.freeze();
      }
    }
    if (
      pose.hold
      || pose.role == ecs::TrackRole::player
      || pose.key.manager != reinterpret_cast<std::uintptr_t>(manager.get())
      || !manager->script_written(id, pose.key.object.generation, pose.role != ecs::TrackRole::visual)
    )
      continue;
    // A closed-form script may replace a stationary motion endpoint only.
    if (!pose.key.primitive && pose.from.x == pose.to.x && pose.from.y == pose.to.y) {
      auto const program = scripts->preview_program({id, pose.from.x, pose.from.y});
      if (program) {
        auto const next = program->evaluate(1.);
        if (next && next->id == id) {
          pose.to     = {next->x, next->y};
          pose.smooth = false;
          pose.easing = 0;
          continue;
        }
      }
    }
    if (!snapshot.experience && pose.role != ecs::TrackRole::visual) pose.freeze();
  }
  // Resolve parent groups by ticket, never by a recycled target ID.
  for (auto i = 0uz; i < snapshot.tracks.size(); ++i) {
    auto& pose = snapshot.tracks[i].pose;
    if (pose.hold || pose.parent < 0) continue;
    auto* group = manager->find_parent(pose.parent);
    if (!group || (group->order != 1 && group->scale_x != group->scale_y)) {
      pose.freeze();
      continue;
    }
    auto const          origin = ecs::Point{group->position.x + group->offset.x, group->position.y + group->offset.y};
    ecs::MotionSnapshot parent{
      .key =
        {.manager = pose.key.manager,
              .epoch   = pose.key.epoch,
              .object  = {static_cast<unsigned>(group->owner.id), group->owner.ticket.generation}},
      .from = origin,
      .to   = origin
    };
    if (auto* target = manager->resolve_motion(group->target)) {
      parent.key.object = {static_cast<unsigned>(group->target.id), group->target.ticket.generation};
      if (snapshot.player && snapshot.player->key == parent.key) parent = *snapshot.player;
      else if (auto const* entry = snapshot.history.find(parent.key)) parent = snapshot.tracks[entry->track].pose;
      else if (auto const end = target->preview()) {
        parent.from = {target->get_position_x(), target->get_position_y()};
        parent.to   = {end->x, end->y};
      } else {
        pose.freeze();
        continue;
      }
    }
    auto rate = group->velocity + group->acceleration;
    if (group->acceleration > 0.) rate = ranges::min(rate, group->limit);
    if (group->acceleration < 0.) rate = ranges::max(rate, group->limit);
    snapshot.attach(i, parent, origin, rate * std::numbers::pi / 180., !group->move_child);
  }
  snapshot.prepare_motion();
}
}  // namespace

auto StgStageController::render_frame() -> void {
  info_stage_->render([&](engine::stg::Phase op) {
    if (op == engine::stg::Phase::render) {
      render_anchor(*this, [&] { object_manager_main_->render_object(); });
    } else pause_manager_->render_frame();
  });
}

auto StgStageController::render_to_transition_texture() -> void {
  if (!context().rendering()) return;
  DirectGraphics*          graphics        = &context();
  TextureManager*          texture_manager = &context();
  std::shared_ptr<Texture> texture         = texture_manager->get_texture(TextureManager::TARGET_TRANSITION);

  graphics->set_render_target(texture);
  graphics->begin_scene(true);
  system_controller_->render_script_object();
  graphics->end_scene();
  graphics->set_render_target(nullptr);
}

auto StgStageController::get_main_render_object(int id_object) -> std::shared_ptr<DxScriptObjectBase> {
  return object_manager_main_ ? object_manager_main_->get_object(id_object) : nullptr;
}

// Synchronous field access only. Keep get_player_object() across script callbacks.
auto StgStageController::borrow_player() const -> StgPlayerObject* {
  if (!object_manager_main_) return nullptr;
  int const id = object_manager_main_->get_player_object_id();
  if (id < 0) return nullptr;
  return as_stg<StgPlayerObject>(object_manager_main_->get_object_pointer(static_cast<unsigned>(id)));
}

auto StgStageController::get_player_object() -> std::shared_ptr<StgPlayerObject> {
  if (!object_manager_main_) return nullptr;
  int id_player = object_manager_main_->get_player_object_id();
  if (id_player == DxScript::ID_INVALID) return nullptr;
  return as_stg_shared<StgPlayerObject>(get_main_render_object(id_player));
}

StgStageInformation::StgStageInformation(): StageInformation(context().client) {
  set_stg_frame_rect(get_stg_frame_rect());
  auto const& profile = context().client.dialect;
  auto const  seed    = context().ticks(true);
  rand_->initialize_state(profile && profile->semantics.typed_int64 ? seed ^ 0xf5682aebu : seed);
}

auto StgStageInformation::set_stg_frame_rect(RECT value, bool reset) -> void {
  rect = {value.left, value.top, value.right, value.bottom};
  if (!reset) return;
  auto const& profile = context().client.dialect;
  if (profile && profile->semantics.typed_int64)
    context().focus = math::Vec2{
      number<float>(static_cast<double>(rect.right) - rect.left) / 2.f,
      number<float>(static_cast<double>(rect.bottom) - rect.top) / 2.f
    };
  else context().focus = math::Vec2{number<float>(rect.half_width()), number<float>(rect.half_height())};
  context().reset_plane();
}

auto StgStageController::frame_limit(int normal) const -> int {
  return clock_active_ && info_slow_ ? ranges::min(normal, info_slow_->get_fps()) : normal;
}

auto PseudoSlowInformation::get_fps() -> int { return slow_.fps(); }

auto PseudoSlowInformation::is_valid_frame(int target) -> bool { return slow_.valid(target); }

auto PseudoSlowInformation::advance_to_next() -> void { slow_.next(); }

auto PseudoSlowInformation::add_slow(int fps, int owner, int target) -> void {
  if (owner != OWNER_PLAYER && owner != OWNER_ENEMY) return;
  slow_.add(fps, static_cast<engine::stg::SlowOwner>(owner), target);
}

auto PseudoSlowInformation::remove_slow(int owner, int target) -> void {
  if (owner != OWNER_PLAYER && owner != OWNER_ENEMY) return;
  slow_.remove(static_cast<engine::stg::SlowOwner>(owner), target);
}

auto StgPackageController::initialize_state() -> void {
  initialize(StgPackageScript::TYPE_PACKAGE_MAIN, [](auto const& path) {
    ELogger::write_top(std::format("Package script: [{}]", PathProperty::reduce_module_directory(path).c_str()));
  }, [] { return context().elapsed_clock(); });
}

auto StgPackageController::render_to_transition_texture() -> void {
  auto manager = get_script_manager();
  if (!manager) return;
  DirectGraphics*          graphics        = &context();
  TextureManager*          texture_manager = &context();
  std::shared_ptr<Texture> texture         = texture_manager->get_texture(TextureManager::TARGET_TRANSITION);
  graphics->set_render_target(texture);
  graphics->begin_scene(true);
  manager->render_frame();
  graphics->end_scene();
  graphics->set_render_target(nullptr);
}

namespace {
using Extension = engine::stg::Extension;
using Choice    = engine::stg::Choice;
static_assert(
  static_cast<int>(Choice::cancel) == StgControlScript::RESULT_CANCEL
  && static_cast<int>(Choice::save) == StgControlScript::RESULT_SAVE_REPLAY
);
static_assert(StgUserExtendScene::pause_enter == StgStageScript::EV_PAUSE_ENTER);
static_assert(StgUserExtendScene::pause_leave == StgStageScript::EV_PAUSE_LEAVE);
}  // namespace

auto StgUserExtendScene::run_frame_step() -> void {
  tick([] {
    if (auto* input = &context()) input->reset_input_state();
  });
}

StgUserExtendSceneScriptManager::StgUserExtendSceneScriptManager(StgSystemController* controller) {
  system_controller_ = controller;
  make.emplace([this](int type) { return create_script(type); });
  object_manager_ = std::make_unique<DxScriptObjectManager>(&context());
  watch(*object_manager_);
}

StgUserExtendSceneScriptManager::~StgUserExtendSceneScriptManager() { group_.stop_loading(); }

auto StgUserExtendSceneScriptManager::run_frame_step() -> void {
  if (!is_error()) StgControlScriptManager::run_all();
  if (is_error()) return system_controller_->get_system_information()->record_error(io::utf8_path(load_error()));
  object_manager_->work_object();
}

auto StgUserExtendSceneScriptManager::render_frame() -> void { object_manager_->render_object(); }

auto StgUserExtendSceneScriptManager::create_script(int type) -> std::shared_ptr<ManagedScript> {
  std::shared_ptr<ManagedScript> res;
  switch (type) {
  case StgUserExtendSceneScript::TYPE_PAUSE_SCENE:
    res = std::make_unique<StgPauseSceneScript>(system_controller_);
    break;
  case StgUserExtendSceneScript::TYPE_END_SCENE: res = std::make_unique<StgEndSceneScript>(system_controller_); break;
  case StgUserExtendSceneScript::TYPE_REPLAY_SCENE:
    res = std::make_unique<StgReplaySaveScript>(system_controller_);
    break;
  default: break;
  }
  if (res != nullptr) {
    res->set_object_manager(object_manager_);
    res->set_script_manager(this);
  }
  return res;
}

auto StgUserExtendSceneScriptManager::call_script_finalize_all() -> void {
  auto report = [&](auto const& error) {
    system_controller_->get_system_information()->record_error(io::utf8_path(error));
  };
  engine::stg::finalize_scripts(group_.running(), report);
}

auto StgUserExtendSceneScriptManager::get_result_value() -> value {
  return engine::stg::first_result(group_.running());
}

auto StgUserExtendSceneScriptManager::is_real_value(value val) -> bool {
  auto const& scripts = group_.running();
  return !scripts.empty() && scripts.front() != nullptr && scripts.front()->is_real_value(val);
}

StgUserExtendSceneScript::StgUserExtendSceneScript(StgSystemController* system_controller):
  StgControlScript(system_controller) {
  auto* stage_controller = system_controller_ ? system_controller_->get_stage_controller() : nullptr;
  auto* script_manager   = stage_controller ? stage_controller->get_script_manager_p() : nullptr;
  if (script_manager) client_thread_id_ = script_manager->get_main_thread_id();
}

StgPauseScene::StgPauseScene(StgSystemController* controller): StgUserExtendScene(controller, Extension::pause) {}

StgPauseSceneScript::StgPauseSceneScript(StgSystemController* controller): StgUserExtendSceneScript(controller) {
  type_script_ = TYPE_PAUSE_SCENE;
  register_pause_marker(*this);
}

StgEndScene::StgEndScene(StgSystemController* controller): StgUserExtendScene(controller, Extension::end) {}

StgEndSceneScript::StgEndSceneScript(StgSystemController* controller): StgUserExtendSceneScript(controller) {
  type_script_ = TYPE_END_SCENE;
  register_end_marker(*this);
}

StgReplaySaveScene::StgReplaySaveScene(StgSystemController* controller):
  StgUserExtendScene(controller, Extension::save) {}

StgReplaySaveScript::StgReplaySaveScript(StgSystemController* controller): StgUserExtendSceneScript(controller) {
  type_script_ = TYPE_REPLAY_SCENE;
  register_save_marker(*this);
}

namespace flow = engine::stg;

auto StgSystemController::start_scene(
  std::shared_ptr<ScriptInformation const> info_player,
  ReplayInformation*                       info_replay
) -> void {
  DirectGraphics* graphics  = &context();
  auto*           camera_3d = &graphics->projection();

  camera_3d->set_projection(384, 448, 10, 2000);
  context().reset_plane();
  if (script_engine_cache_) script_engine_cache_->clear_contents();
  EDirectInput* input = &context();
  input->reset_virtual_key_map();
  launch_scene(std::move(info_player), info_replay, [](auto const& path) { context().add_archive_file(path); });
}

auto StgSystemController::run_frame_step() -> FrameAction {
  auto action{FrameAction::proceed};
  if (!info_system_) return action;
  commit_stage(false);
  // Advance before package and focus callbacks, not on display-only slots.
  if (stage_controller_) {
    if (auto manager = stage_controller_->get_main_object_manager()) manager->begin_writes();
  }
  if (package_controller_) {
    if (auto manager = package_controller_->get_main_object_manager()) manager->begin_writes();
  }
  if (auto event{context().control.focus_event()}) {
    if (auto* package{get_package_controller()}) {
      if (auto manager{package->get_script_manager()}) manager->request_event_all(event);
    } else if (auto* stage{get_stage_controller()}) {
      if (auto manager{stage->get_script_manager_r()}) manager->request_event_all(event);
    }
  }
  if (!info_system_->is_error()) control([](auto& player) { return player.get_state() == StgPlayerObject::STATE_END; });
  if (auto& fetch = context().error; fetch)
    if (auto error = fetch(); !error.empty()) {
      Logger::write_error(error);
      info_system_->record_error(error);
    }
  using Op = flow::SystemStep;
  info_system_->finish_work([&](Op op) {
    switch (op) {
    case Op::clear_sound: context().perform(Action::clear_sounds); break;
    case Op::retry      : {
      context().perform(Action::clear_shaders);
      if (info_system_->is_package_mode()) retry();
      else action = FrameAction::retry;
      break;
    }
    case Op::reset     : context().perform(Action::reset_archives); break;
    case Op::show_error: {
      auto error = info_system_->error_message_text();
      if (context().dialog) context().dialog(error);
      else Logger::write_error(error);
      break;
    }
    case Op::stop:
      context().set_fast_mode_key(DIK_LCONTROL);
      action = FrameAction::stop;
      break;
    default: break;
    }
  });
  return action;
}

auto StgSystemController::render_frame() -> void {
  if (!info_system_ || info_system_->is_error()) return;
  render_scenes([&] { render_script_object(); });
  if (auto& fetch = context().error; fetch)
    if (auto error = fetch(); !error.empty()) {
      DirectGraphics* graphics  = &context();
      auto*           camera_2d = &graphics->plane();
      camera_2d->b_enable_      = false;
      context().reset_plane();
      Logger::write_error(error);
      info_system_->record_error(error);
    }
}

auto StgSystemController::render_script_object() -> void {
  bool stage = info_system_->scene == flow::Scene::stage && stage_controller_ != nullptr;
  if (stage && stage_controller_->get_stage_information()->is_pause() && !info_system_->is_package_mode())
    return stage_controller_->get_pause_manager()->render_frame();
  int capacity = 0;
  if (stage)
    capacity =
      ranges::max(0, static_cast<int>(stage_controller_->get_main_object_manager()->get_render_bucket_capacity()) - 1);
  if (info_system_->is_package_mode())
    capacity = ranges::max(
      capacity, static_cast<int>(package_controller_->get_main_object_manager()->get_render_bucket_capacity()) - 1
    );
  auto draw = [&] {
    info_system_->ranges(capacity, [&](flow::PriorityRange r) { render_script_object(r.first, r.last, true); });
  };
  // Package playback interleaves priorities. Bind the whole group before the first bucket.
  if (stage) render_anchor(*stage_controller_, draw);
  else draw();
}

auto StgSystemController::render_script_object(int pri_min, int pri_max, bool main_pass) -> void {
  bool const extended = context().client.dialect && context().client.dialect->semantics.typed_int64;
  std::shared_ptr<StgStageScriptObjectManager> object_manager_stage   = nullptr;
  std::shared_ptr<DxScriptObjectManager>       object_manager_package = nullptr;
  int                                          scene                  = info_system_->get_scene();
  bool                                         paused                 = false;
  if (scene == StgSystemInformation::SCENE_STG) {
    std::shared_ptr<StgStageInformation> info_stage = stage_controller_->get_stage_information();
    paused                                          = info_stage->is_pause();
  }
  bool valid_stage = (scene == StgSystemInformation::SCENE_STG || !info_system_->is_package_mode())
                  && stage_controller_ != nullptr
                  && !paused;
  if (valid_stage) {
    object_manager_stage = stage_controller_->get_main_object_manager();
    object_manager_stage->prepare_render_object();
  }
  if (info_system_->is_package_mode()) {
    object_manager_package = package_controller_->get_main_object_manager();
    object_manager_package->prepare_render_object();
  }
  DirectGraphics*                      graphics      = &context();
  auto*                                camera_3d     = &graphics->projection();
  auto*                                camera_2d     = &graphics->plane();
  double                               focus_ratio_x = camera_2d->ratio_x_;
  double                               focus_ratio_y = camera_2d->ratio_y_;
  double                               focus_angle_z = camera_2d->angle_z_;
  auto                                 org_focus_pos = camera_2d->pos_;
  auto                                 focus_pos     = org_focus_pos;
  std::shared_ptr<StgStageInformation> stage_details = nullptr;
  if (valid_stage) {
    stage_details     = stage_controller_->get_stage_information();
    RECT rc_stg_frame = stage_details->get_stg_frame_rect();
    context().focus   = math::Vec2{
      static_cast<float>(half(rc_stg_frame.right - rc_stg_frame.left)),
      static_cast<float>(half(rc_stg_frame.bottom - rc_stg_frame.top))
    };
    org_focus_pos = camera_2d->pos_;
    focus_pos     = org_focus_pos;
  }
  RECT rc_stg_frame = stage_details ? stage_details->get_stg_frame_rect()
                                    : RECT{0, 0, graphics->get_screen_width(), graphics->get_screen_height()};
  flow::StageState const menu{};
  auto const&            layers          = stage_details ? static_cast<flow::StageState const&>(*stage_details) : menu;
  int                    stg_width       = rc_stg_frame.right - rc_stg_frame.left;
  int                    stg_height      = rc_stg_frame.bottom - rc_stg_frame.top;
  POINT                  stg_center      = {rc_stg_frame.left + stg_width / 2, rc_stg_frame.top + stg_height / 2};
  int                    invalid_pri_min = info_system_->get_invalid_render_priority_min();
  auto const             shots           = valid_stage ? stage_controller_->get_shot_manager() : nullptr;
  auto const             items           = valid_stage ? stage_controller_->get_item_manager() : nullptr;
  auto const             shot_layers     = shots ? shots->visible_priorities() : RenderPriorities{};
  auto const             item_layers     = items ? items->visible_priorities() : RenderPriorities{};
  focus_pos.x                           -= static_cast<float>(half(stg_width));
  focus_pos.y                           -= static_cast<float>(half(stg_height));
  bool     fog_enabled                   = false;
  D3DCOLOR fog_color                     = 0xffffffffu;
  float    fog_start                     = 0;
  float    fog_end                       = 0;
  if (object_manager_stage != nullptr) {
    fog_enabled = object_manager_stage->is_fog_enable();
    fog_color   = object_manager_stage->get_fog_color();
    fog_start   = object_manager_stage->get_fog_start();
    fog_end     = object_manager_stage->get_fog_end();
  } else if (object_manager_package != nullptr) {
    fog_enabled = object_manager_package->is_fog_enable();
    fog_color   = object_manager_package->get_fog_color();
    fog_start   = object_manager_package->get_fog_start();
    fog_end     = object_manager_package->get_fog_end();
  }
  graphics->set_vertex_fog(fog_enabled, fog_color, fog_start, fog_end);
  if (valid_stage) {
    camera_2d->b_enable_ = false;
    context().reset_plane();
    graphics->reset_view_port();
  }
  bool depth_cleared_2d = false;
  using Layer           = flow::Layer;
  flow::render_layers(layers, {pri_min, pri_max}, [&](Layer layer, int i_pri) {
    if (!valid_stage && layer != Layer::package) return;
    if (layer == Layer::enter) {
      // The early ph3 renderer clears on entry, including partial renders
      // and transition targets. Later players also test the priority cut.
      if (valid_stage && context().clear_at_entry(i_pri, invalid_pri_min)) graphics->clear_render_target(rc_stg_frame);
      double clip_near     = camera_3d->clip_near_;
      double clip_far      = camera_3d->clip_far_;
      camera_2d->b_enable_ = true;
      camera_2d->ratio_x_  = focus_ratio_x;
      camera_2d->ratio_y_  = focus_ratio_y;
      camera_2d->angle_z_  = focus_angle_z;
      camera_2d->clip      = {rc_stg_frame.left, rc_stg_frame.top, stg_width, stg_height};
      camera_2d->pos_      = {
        static_cast<float>(stg_center.x) + focus_pos.x, static_cast<float>(stg_center.y) + focus_pos.y
      };
      camera_3d->set_projection(
        static_cast<float>(stg_width), static_cast<float>(stg_height), number<float>(clip_near), number<float>(clip_far)
      );
      if (graphics->services.graphics) graphics->services.graphics->projection = camera_3d->mat_projection_;
      graphics->set_view_port(rc_stg_frame.left, rc_stg_frame.top, stg_width, stg_height);
      depth_cleared_2d = false;
    }
    if (layer == Layer::stage && object_manager_stage != nullptr && !paused) {
      std::shared_ptr<Shader> shader = object_manager_stage->get_shader(i_pri);
      if (shader != nullptr) { shader->begin_effect(); }
      if (extended && items && item_layers.contains(i_pri)) items->render_frame(i_pri);
      if (shots && shot_layers.contains(i_pri)) shots->render_frame(i_pri);
      if (!extended && items && item_layers.contains(i_pri)) items->render_frame(i_pri);
      object_manager_stage->draw_priority_bucket(i_pri, &depth_cleared_2d);
      if (shader != nullptr) { shader->end_effect(); }
      if (main_pass)
        if (auto* hits{stage_controller_->get_intersection_manager()}; hits && hits->visualization_priority == i_pri)
          hits->draw_visualization();
    }
    if (layer == Layer::package && object_manager_package != nullptr) {
      std::shared_ptr<Shader> shader = object_manager_package->get_shader(i_pri);
      if (shader != nullptr) { shader->begin_effect(); }
      if (object_manager_package != nullptr) object_manager_package->draw_priority_bucket(i_pri, &depth_cleared_2d);
      if (shader != nullptr) { shader->end_effect(); }
    }
    if (layer == Layer::center) {
      camera_2d->pos_     = {static_cast<float>(stg_center.x), static_cast<float>(stg_center.y)};
      camera_2d->ratio_x_ = camera_2d->ratio_y_ = 1;
      camera_2d->angle_z_                       = 0;
    }
    if (layer == Layer::exit) {
      camera_2d->b_enable_ = false;
      context().reset_plane();
      graphics->reset_view_port();
      depth_cleared_2d = false;
    }
  });
  camera_2d->pos_     = {org_focus_pos.x, org_focus_pos.y};
  camera_2d->ratio_x_ = focus_ratio_x;
  camera_2d->ratio_y_ = focus_ratio_y;
  camera_2d->angle_z_ = focus_angle_z;
  if (object_manager_stage != nullptr) object_manager_stage->clear_render_object();
  if (object_manager_package != nullptr) object_manager_package->clear_render_object();
}

struct StgSystemController::Preparation {
  chrono::steady_clock::duration        barriers{};
  ScriptEngineCache::Prepared           snapshot;
  std::shared_ptr<Preparation>          candidates;
  std::shared_ptr<StgStageStartData>    data;
  std::atomic<unsigned>                 pending{}, hits{};
  std::mutex                            mutex;
  std::set<std::string, std::less<>>    writes, dynamic_areas;
  std::set<std::pair<int, std::string>> scripts;
  bool                                  dynamic{};

  auto done() -> void {
    if (pending.fetch_sub(1) == 1) pending.notify_all();
  }

  auto record(std::shared_ptr<runtime::ScriptUnit> const& unit) -> void {
    auto const& assets = unit->assets;
    if (assets.hit) ++hits;
    std::scoped_lock lock{mutex};
    snapshot.units.emplace(unit->get_path(), unit);
    dynamic |= assets.dynamic_write;
    for (auto const& name: assets.dynamic_areas) dynamic_areas.insert(script::common_key(script::to_script_text(name)));
    for (auto const& key: assets.writes) writes.insert(script::common_key(script::to_script_text(key)));
  }
};

namespace {
auto prepare_script(
  std::shared_ptr<StgSystemController::Preparation> const& batch,
  std::shared_ptr<ScriptEngineCache> const&                cache,
  std::string                                              path,
  int                                                      kind,
  Services*                                                api   = &context(),
  unsigned                                                 depth = 0
) -> void {
  if (path.empty() || !api->jobs) return;
  path = PathProperty::get_unique(path);
  {
    std::scoped_lock lock{batch->mutex};
    if (batch->scripts.size() >= 32 || !batch->scripts.emplace(kind, path).second) return;
    if (batch->scripts.size() == 1 && api->client.files) batch->snapshot.ticket = api->client.files->catalog().ticket();
    ++batch->pending;
  }
  if (!api->jobs->post_compute([batch, cache, path = std::move(path), kind, api, depth] {
    // Never create a stage, attach a live object manager, run script code or advance the script id.
    Services worker;
    worker.client.files            = api->client.files;
    worker.client.hooks            = api->client.hooks;
    worker.client.dialect          = api->client.dialect;
    worker.client.parent_directory = api->client.parent_directory;
    SessionScope scope{worker};
    if (kind < 0) {
      // Speculative menu choices never participate in the selected stage's CommonData fence.
      auto const meta = ScriptInformation::create_script_information(worker.client, path, false);
      if (meta && meta->type_code() == ScriptInformation::TYPE_PLAYER)
        prepare_script(batch, cache, path, StgStageScript::TYPE_PLAYER, api, 1);
      else if (meta && meta->type_code() != ScriptInformation::TYPE_PACKAGE) {
        auto const main = engine::stg::stage_script(
          {static_cast<engine::stg::ScriptType>(meta->type_code()),
           path,
           EPathProperty::get_system_resource_directory()}
        );
        if (main.path != path) prepare_script(batch, cache, main.path, StgStageScript::TYPE_STAGE, api, 1);
        prepare_script(batch, cache, path, StgStageScript::TYPE_STAGE, api, 1);
        auto const dir         = PathProperty::get_file_directory(path);
        auto const system_path = meta->get_system_path();
        auto const back        = meta->get_background_path();
        if (!system_path.empty() && system_path != ScriptInformation::DEFAULT)
          prepare_script(
            batch, cache, EPathProperty::extend_relative_to_full(dir, system_path), StgStageScript::TYPE_SYSTEM, api, 2
          );
        if (!back.empty() && back != ScriptInformation::DEFAULT)
          prepare_script(
            batch, cache, EPathProperty::extend_relative_to_full(dir, back), StgStageScript::TYPE_STAGE, api, 2
          );
      }
      batch->done();
      return;
    }
    std::shared_ptr<StgStageScript> unit;
    if (kind == StgStageScript::TYPE_SYSTEM) unit = std::make_unique<StgStageSystemScript>(nullptr);
    else if (kind == StgStageScript::TYPE_ITEM) unit = std::make_unique<StgStageItemScript>(nullptr);
    else if (kind == StgStageScript::TYPE_SHOT) unit = std::make_unique<StgStageShotScript>(nullptr);
    else if (kind == StgStageScript::TYPE_PLAYER) unit = std::make_unique<StgStagePlayerScript>(nullptr);
    else unit = std::make_unique<StgStageScript>(nullptr);
    unit->set_script_engine_cache(cache);
    if (unit->set_source_from_file(io::wide_path(path)) && unit->compile_source_unit()) {
      auto const code = unit->compiled_engine();
      batch->record(code);
      for (auto const& [asset, role]: code->assets.paths) {
        using script::AssetRole;
        if (role == AssetRole::file) {
          if (api->prime_asset) api->prime_asset(asset);
        } else if (depth < 3 && role != AssetRole::candidate) {
          auto const child = role == AssetRole::item ? StgStageScript::TYPE_ITEM
                           : role == AssetRole::shot ? StgStageScript::TYPE_SHOT
                                                     : kind;
          prepare_script(batch, cache, asset, child, api, depth + 1);
        }
      }
    } else {
      std::scoped_lock lock{batch->mutex};
      batch->dynamic = true;
    }
    batch->done();
  }))
    batch->done();
}
}  // namespace

auto StgSystemController::prime_script(std::string const& path, int kind) -> void {
  if (!context().async_stage || path.empty()) return;
  if (!hints) hints = std::make_unique<Preparation>();
  if (kind < 0) {
    if (!hints->candidates) hints->candidates = std::make_unique<Preparation>();
    prepare_script(hints->candidates, script_engine_cache_, path, kind);
  } else prepare_script(hints, script_engine_cache_, path, kind);
}

auto StgSystemController::start_stg_scene(std::shared_ptr<StgStageStartData> const& start_data) -> void {
  commit_stage(true);
  auto&      api    = context();
  auto const stage  = start_data ? start_data->get_stage_information() : nullptr;
  auto const main   = stage ? stage->get_main_script_information() : nullptr;
  auto const player = stage ? stage->get_player_script_information() : nullptr;
  if (!api.async_stage || !api.jobs || !main || !player) {
    api.clear_key_state();
    enter(start_data);
    return;
  }
  preparing = std::move(hints);
  if (!preparing) preparing = std::make_unique<Preparation>();
  preparing->data  = start_data;
  auto const& path = main->get_script_path();
  auto const  dir  = PathProperty::get_file_directory(path);
  if (api.stage_manifest) api.stage_manifest(path, player->get_script_path(), stage->get_stage_index());
  auto system_path = main->get_system_path();
  if (system_path == ScriptInformation::DEFAULT)
    system_path = EPathProperty::get_stg_default_script_directory() + "Default_System.txt";
  if (!system_path.empty())
    prepare_script(
      preparing,
      script_engine_cache_,
      EPathProperty::extend_relative_to_full(dir, system_path),
      StgStageScript::TYPE_SYSTEM
    );
  prepare_script(preparing, script_engine_cache_, player->get_script_path(), StgStageScript::TYPE_PLAYER);
  auto const script_path = engine::stg::stage_script(
    {static_cast<engine::stg::ScriptType>(main->type_code()), path, EPathProperty::get_system_resource_directory()}
  );
  prepare_script(preparing, script_engine_cache_, script_path.path, StgStageScript::TYPE_STAGE);
  auto const back = main->get_background_path();
  if (!back.empty() && back != ScriptInformation::DEFAULT)
    prepare_script(
      preparing, script_engine_cache_, EPathProperty::extend_relative_to_full(dir, back), StgStageScript::TYPE_STAGE
    );
}

auto StgSystemController::commit_stage(bool wait, std::string_view key, std::optional<std::string_view> area) -> void {
  if (!preparing) return;
  auto& api   = context();
  auto& count = preparing->pending;
  if (wait) {
    auto const begin = chrono::steady_clock::now();
    while (auto n = count.load()) count.wait(n);
    preparing->barriers += chrono::steady_clock::now() - begin;
    if (
      !key.empty()
      && !preparing->dynamic
      && !preparing->writes.contains(key)
      && (preparing->dynamic_areas.empty() || (area && !preparing->dynamic_areas.contains(*area)))
    )
      return;
  } else if (count.load()) return;
  auto const ready = chrono::steady_clock::now();
  if (api.assets_ready && !api.assets_ready(wait)) return;
  auto const prepared = std::exchange(preparing, {});
  auto const started  = chrono::steady_clock::now();
  api.clear_key_state();
  if (script_engine_cache_) script_engine_cache_->committing = &prepared->snapshot;
  enter(prepared->data);
  if (script_engine_cache_) script_engine_cache_->committing = nullptr;
  io::diagnostic(
    std::format(
      "stage_commit_ms={} sidecar_hits={} forced={} prepared={} dynamic={} keyed={} wait_ms={}\n",
      chrono::duration<double, std::milli>{chrono::steady_clock::now() - started}.count(),
      prepared->hits.load(),
      wait,
      prepared->snapshot.units.size(),
      prepared->dynamic,
      !key.empty(),
      chrono::duration<double, std::milli>{prepared->barriers + (started - ready)}.count()
    )
  );
}

auto StgSystemController::create_replay_information() -> std::unique_ptr<ReplayInformation> {
  auto        recording = record_replay([] { return context().date ? context().date() : ReplayDate{}; });
  auto const& profile   = context().client.dialect;
  if (recording && profile && profile->semantics.typed_int64)
    recording->format = profile->active == script::Dialect::zlabel ? ReplayFormat::zlabel : ReplayFormat::ph3sx;
  return recording;
}
}  // namespace engine::stg::game
