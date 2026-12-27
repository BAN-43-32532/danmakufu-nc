module dnc.app;
import std;
import dnc.engine.platform.desktop;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;

namespace {
constexpr int KEY_FREE = 0, KEY_PUSH = 1, KEY_PULL = 2, KEY_HOLD = 3, DIK_LCONTROL = 29, DIK_LSHIFT = 42, DIK_R = 19;
}  // namespace

void Application::dump_projected_layers(std::string const& path) {
  auto& session = graphics;
  session.prepare_frame();
  auto passes = std::move(session.frame.passes);
  session.frame.passes.clear();
  unsigned index = 0;
  for (auto& pass: passes) {
    auto draws = std::move(pass.draws);
    pass.draws.clear();
    session.frame.passes.push_back(pass);
    pass.clear.enabled       = false;
    pass.clear_depth.enabled = false;
    for (auto& item: draws) {
      if (session.frame.passes.empty()) session.frame.passes.push_back(pass);
      auto&       p    = session.frame.passes.back();
      auto const& draw = p.draws.emplace_back(std::move(item));
      if (p.target != session.canvas || !draw.projected || index >= 64 || draw.stream().empty()) continue;
      auto const& v      = draw.stream().front();
      auto const& matrix = draw.camera.projection;
      output(
        std::format(
          "layer={} texture={} vertices={} color={:08x} fog={:d} near={:g} far={:g} depth={:d} write={:d}\n",
          index,
          draw.texture.index,
          draw.stream().size(),
          v.color,
          draw.fog.enabled,
          draw.fog.start,
          draw.fog.end,
          draw.depth_test,
          draw.depth_write
        )
      );
      if (draw.stream().size() == 6)
        for (auto const& point: draw.stream()) {
          auto pos  = engine::math::Vec4{point.x, point.y, point.z, 1};
          auto clip = engine::math::mul(pos, matrix);
          if (clip.w == 0) continue;
          auto eye = engine::math::mul(pos, draw.camera.view);
          output(
            std::format(
              "  {:.3f} {:.3f} z={:.2f} uv={:.3f},{:.3f} argb={:08x}\n",
              static_cast<float>(p.viewport.left) + p.logical_width * (1 + clip.x / clip.w) / 2,
              static_cast<float>(p.viewport.top) + p.logical_height * (1 - clip.y / clip.w) / 2,
              eye.z,
              point.u,
              point.v,
              point.color
            )
          );
        }
      if (!capture(session.canvas, path + ".layer-" + std::to_string(index++) + ".bmp", {}))
        return journal.report("Layer readback failed");
    }
  }
}

void Application::resume_timing() {
  timing.reset();
  timing.reset_skip();
  timing.automatic = 0;
  timing.critical = true;
  timing.stats = {.epoch = core.pacer.now_ns()};
  graphics.present_ns = 0;
}

bool Application::iterate() {
  if (!running) return false;
  engine::platform::FrameSchedule schedule;
  if (!headless) {
    auto* stage = system ? system->get_stage_controller() : nullptr;
    auto const data = stage ? stage->get_stage_information() : nullptr;
    bool const paused = data && data->is_pause();
    if (std::exchange(stage_paused, paused) != paused) resume_timing();
    auto limit = clocks.limit(timing.fps, [](auto& s) -> std::optional<int> {
      if (auto slow = s.lock()) return slow->get_fps();
      return {};
    });
    if (!timing.begin(limit, core.metrics.rate.hz)) return false;
    schedule = core.pacer.schedule();
  }
  graphics.interpolation_alpha = static_cast<float>(schedule.alpha);
  if (!schedule.logic_steps) {
    bool const shown = graphics.repeat_present();
    if (!shown) {
      recover();
      resume_timing();
      return running;
    }
    timing.end(std::exchange(graphics.present_ns, 0), backend_request.vsync, true, false, [] {}, 0);
    return running;
  }
  for (unsigned i = 0; i < schedule.logic_steps; ++i)
    if (!logic_step(i + 1 == schedule.logic_steps, schedule.logic_steps)) return false;
  return running;
}

bool Application::logic_step(bool final_step, unsigned steps) {
  if (frames == std::numeric_limits<int>::max() || sampled_frame == std::numeric_limits<int>::max()) return false;
  if (!running || !core.begin_frame()) return false;
  auto*                                               probe = sampling ? telemetry::Profile::get() : nullptr;
  std::int64_t                                        start{};
  std::array<std::int64_t, telemetry::Profile::count> before{};
  if (probe) {
    probe->enter(telemetry::Profile::other);
    if (probe->pulse_only && pulse && sampled_frame + 1 == pulse) probe->op_detail = probe->detail = true;
    start  = probe->last;
    before = probe->ticks;
  }
  if (!headless && !sampling) update_input();
  if (headless || sampling) {
    clear_keys();
    auto inject = [this](int id, int state) {
      if (auto key_it = bindings.find(id); key_it != bindings.end()) key_it->second.set_key_state(state);
    };
    if (fuzz_seed && system) {
      using Key = game::Services;
      auto* stage = system->get_stage_controller();
      auto data = stage ? stage->get_stage_information() : nullptr;
      auto player = stage ? stage->get_player_object() : nullptr;
      bool const live = data && !data->is_replay() && !data->is_end() && player && sampled_frame > 0;
      unsigned next{};
      auto press = [&](int id, bool active) {
        if (active) next |= 1u << id;
      };
      if (live) {
        bool const paused = data->is_pause();
        if (paused != (fuzz_pause_ticks != 0))
          journal.write(std::format("fuzz frame={} paused={}", frames, paused));
        if (paused) {
          ++fuzz_pause_ticks;
          press(Key::KEY_OK, fuzz_pause_ticks % 90 == 60);
          press(Key::KEY_PAUSE, fuzz_pause_ticks % 180 == 120);
        } else {
          fuzz_pause_ticks = 0;
          auto const t = static_cast<unsigned>(sampled_frame);
          auto const phase = t + fuzz_seed;
          auto const area = data->get_stg_frame_rect();
          double const width = area.right - area.left;
          double const height = area.bottom - area.top;
          auto const x = player->get_position_x(), y = player->get_position_y();
          double target = width * (.1 + .8 * std::abs(static_cast<int>(phase % 400) - 200) / 200.);
          double best{};
          if (auto* manager = stage->get_enemy_manager()) {
            for (auto const& enemy: manager->get_enemy_list()) {
              if (!enemy || enemy->is_deleted() || enemy->get_life() <= best) continue;
              double const ex = enemy->get_position_x();
              if (ex < 0 || ex > width || enemy->get_position_y() > y) continue;
              best = enemy->get_life();
              target = ex + static_cast<int>(phase / 21 % 7) - 3;
            }
          }
          // Keep the test stream independent of the game's RNG and replay input.
          auto const sweep = phase % 1531;
          bool const collect = sweep >= 1140 && sweep < 1250;
          bool const fire = t % 31 != 0;
          if (!fuzz_paused && t >= 1200) {
            fuzz_paused = true;
            press(Key::KEY_PAUSE, true);
          }
          press(Key::KEY_LEFT, x > target + 2);
          press(Key::KEY_RIGHT, x < target - 2);
          press(Key::KEY_UP, collect && y > height * .16);
          press(Key::KEY_DOWN, !collect && y < height * .84);
          press(Key::KEY_SLOWMOVE, !collect && std::abs(x - target) < 35 && phase % 211 < 138);
          press(Key::KEY_USER1, phase % 557 == 0);
          press(Key::KEY_BOMB, phase % 1823 == 0);
          press(Key::KEY_SHOT, fire);
          press(Key::KEY_OK, t % 31 == 1);
          if (t % 3000 == 0)
            journal.write(std::format("fuzz frame={} stage={} x={:.1f} y={:.1f} keys={:x}", frames, t, x, y, next));
        }
      } else if (through_stages && fuzz_paused && (!data || !data->is_replay())) {
        press(Key::KEY_OK, frames % 30 == 0);
        press(Key::KEY_SHOT, frames % 30 == 0);
      }
      for (int id = Key::KEY_LEFT; id <= Key::KEY_PAUSE; ++id) {
        unsigned const bit = 1u << id;
        if ((next | fuzz_keys) & bit)
          inject(id, next & bit ? (fuzz_keys & bit ? KEY_HOLD : KEY_PUSH) : KEY_PULL);
      }
      fuzz_keys = next;
    }
    if (pulse && sampled_frame + 1 == pulse) inject(game::Services::KEY_USER1, KEY_PUSH);
    if (pulse && sampled_frame == pulse) inject(game::Services::KEY_USER1, KEY_PULL);
    if (hold_shot && sampled_frame) inject(game::Services::KEY_SHOT, sampled_frame == 1 ? KEY_PUSH : KEY_HOLD);
    if (auto it = keys.find(frames); it != keys.end()) inject(it->second, KEY_PULL);
    if (auto it = keys.find(frames + 1); it != keys.end()) inject(it->second, KEY_PUSH);
    // Menu routes end when the stage opens. Only a live stage may consume
    // the second timeline, indexed by the stage's own logical frame.
    if (!stage_keys.empty() && sampled_frame > 0) {
      if (auto it = stage_keys.find(sampled_frame - 1); it != stage_keys.end()) inject(it->second, KEY_PULL);
      if (auto it = stage_keys.find(sampled_frame); it != stage_keys.end()) inject(it->second, KEY_PUSH);
    }
  }
  if (input.key(DIK_LCONTROL) == KEY_HOLD && input.key(DIK_LSHIFT) == KEY_HOLD && input.key(DIK_R) == KEY_PUSH) {
    // リセット
    reset();
  }

  if (telemetry::Order::active()) {
    telemetry::Order::active()->flush();
    telemetry::Order::mark(telemetry::Order::frame);
    for (int key = game::Services::KEY_LEFT; key <= game::Services::KEY_USER2; ++key)
      telemetry::Order::mark(telemetry::Order::input, key, this->key(key));
  }
  using engine::session::Phase;
  if (invincible && headless && system) {
    if (auto* stage = system->get_stage_controller()) {
      auto const data = stage->get_stage_information();
      if (data && !data->is_replay())
        if (auto player = stage->get_player_object(); player && player->get_invincibility_frame() < 2)
          player->set_invincibility_frame(2);
    }
  }
  if (!core.advance(Phase::work)) return false;
  work();
  if (!core.advance(Phase::draw)) return false;

  if (graphics.active()) {
    warm_shaders();
    auto* info = system ? system->get_system_information().get() : nullptr;
    if (info != nullptr && info->get_scene() == game::StgSystemInformation::SCENE_STG) initial_screen = false;
    auto& session = graphics;
    session.scene(info != nullptr ? info->get_scene() : -1);
    auto* stage      = system ? system->get_stage_controller() : nullptr;
    auto* collisions = stage ? stage->get_intersection_manager() : nullptr;
    if (collisions) collisions->observing = core.overlay.wants_info();
    if (core.overlay.wants_info()) {
      auto& view = core.overlay.snapshot;
      view       = {timing.stats.render_fps, session.atlas.rasterizations(), task_count()};
      view.logic_fps = timing.stats.work_fps;
      view.retirements(session.retirement.pending, session.pacer.telemetry());
      if (auto* package = system ? system->get_package_controller() : nullptr)
        if (auto objects = package->get_main_object_manager()) view.objects = objects->get_alive_object_count();
      if (stage && collisions) {
        if (auto objects = stage->get_main_object_manager()) view.objects += objects->get_alive_object_count();
        if (auto shots = stage->get_shot_manager()) view.shots = shots->get_shot_count_all();
        if (auto enemies = stage->get_enemy_manager()) view.enemies = enemies->get_enemy_count();
        if (auto items = stage->get_item_manager()) view.items = items->get_item_count();
        view.intersections = collisions->registrations;
        if (auto const& data = stage->get_stage_information())
          if (auto rng = data->get_mersenne_twister()) view.seed = rng->get_seed();
      }
    }
  }
  int stage_tick = sampled_frame + 1;
  if (warp && (sample_only || !stage_captures.empty())) {
    auto* stage = system ? system->get_stage_controller() : nullptr;
    auto* data  = stage ? stage->get_stage_information().get() : nullptr;
    stage_tick  = data != nullptr && data->is_replay() != live_stage ? data->get_current_frame() : 0;
  }
  bool const capture_frame = warp && captures.contains(frames + 1);
  bool const capture_stage = warp && stage_captures.contains(stage_tick);
  bool const
    render           = warp
                    && (capture_frame
                        || capture_stage
                        || (sample_only ? (stage_limit ? stage_tick == stage_limit : frames + 1 == frame_limit) : stage_tick >= warp_from));
  bool const display = headless || (final_step && timing.present_due(sync_display_hz, screenshot || !skip()));
  bool const draw    = render || (!headless && final_step && (screenshot || display));
  if (draw) {
    telemetry::Measure timer(telemetry::Profile::rendering);
    telemetry::Part    submit(telemetry::Profile::submit);
    auto&              meter = graphics.times;
    auto const start_draw = graphics.drill ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    meter                 = {};
    begin();
    this->render();
    if (graphics.drill)
      meter.build = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_draw).count();
    if (dump_layers && sampled_frame + 1 == stage_limit) dump_projected_layers(dump);
    end(screenshot, display);
    auto save = [&](char const* suffix, int n) {
      return capture(graphics.output, dump + suffix + std::to_string(n) + ".bmp", {});
    };
    if ((capture_frame && !save(".f", frames + 1)) || (capture_stage && !save(".s", stage_tick))) {
      exit_code = 1;
      return false;
    }
    screenshot = false;
  }
  if (!final_step) {
    if (automatic) timing.advance_auto(0, 0);
    else timing.advance_fixed();
  } else if (!headless)
    timing.end(std::exchange(graphics.present_ns, 0), backend_request.vsync, display, skip(), [this] {
      if (automatic) timing.advance_auto();
      else timing.advance_fixed();
    }, steps);

  if (!core.advance(Phase::audio)) return false;
  telemetry::Order::mark(telemetry::Order::tick);
  update_audio();
  if (!core.advance(Phase::idle)) return false;
  if (headless || sampling) {
    ++frames;
    if (!stage_limit && frames < frame_limit && running) return true;
    auto* stg     = package_only ? system.get() : nullptr;
    auto* package = stg ? stg->get_package_controller() : nullptr;
    auto* info    = stg ? stg->get_system_information().get() : nullptr;
    auto* stage   = stg ? stg->get_stage_controller() : nullptr;
    auto* data    = stage ? stage->get_stage_information().get() : nullptr;
    bool  replay  = data != nullptr && data->is_replay();
    if (telemetry::Order::active() && info != nullptr)
      telemetry::Order::mark(
        telemetry::Order::scene, info->get_scene(), data != nullptr ? data->get_current_frame() : 0
      );
    bool const tracking     = live_stage ? data != nullptr && !replay : replay;
    int        stage_frames = tracking ? data->get_current_frame() : 0;
    // Package scripts may start temporary stages before activating a replay.
    if (stage && !through_stages) keys.clear();
    if (through_stages && sampled_frame && (!tracking || stage_frames < sampled_frame)) {
      journal.write(std::format("headless stage boundary frame={} stage_frames={}", frames, sampled_frame));
      sampled_frame = 0;
    }
    auto*      shots      = stage ? stage->get_shot_manager() : nullptr;
    auto const shot_count = shots ? shots->get_shot_count_all() : 0;
    if (tracking && info && !info->is_error() && stage_frames > sampled_frame) {
      sampled_frame = stage_frames;
      max_shots     = std::max(max_shots, shot_count);
      // FNV-1a over the live virtual keys (left through user2), once per stage frame.
      for (int key = game::Services::KEY_LEFT; key <= game::Services::KEY_USER2; ++key)
        input_hash = (input_hash ^ this->key(key)) * 1099511628211ULL;
    }
    bool ended  = !running || (tracking && data->is_end());
    bool failed = info == nullptr || info->is_error();
    if (failed && info != nullptr) {
      auto problem = info->error_message_text();
      journal.write(problem, Level::error);
      engine::io::diagnostic(
        std::format("script failure: {}\n", problem)
      );
    }
    if (probe && tracking && !failed) {
      probe->enter(telemetry::Profile::other);
      auto end               = probe->last;
      auto dt                = [&](int i) { return static_cast<double>(probe->ticks[i] - before[i]) * probe->tick_ms; };
      auto [created, played] = voices();
      engine::io::diagnostic(
        std::format(
          "frame {} shots={} work={:.5f} interval={:.5f} vm={:.5f} bindings={:.5f} objects={:.5f} collision={:.5f} "
          "render={:.5f} other={:.5f} present={} created={} played={}\n",
          stage_frames,
          shot_count,
          static_cast<double>(end - start) * probe->tick_ms,
          last_sample ? static_cast<double>(end - last_sample) * probe->tick_ms : 0.,
          dt(telemetry::Profile::vm_bytecode),
          dt(telemetry::Profile::binding_frame) + dt(telemetry::Profile::binding_startup),
          dt(telemetry::Profile::objects),
          dt(telemetry::Profile::collisions),
          dt(telemetry::Profile::rendering),
          dt(telemetry::Profile::other),
          static_cast<int>(display && draw),
          static_cast<unsigned long long>(created),
          static_cast<unsigned long long>(played)
        )
      );
      if (last_sample)
        engine::io::diagnostic(
          std::format(
            "pacing {} slot={:.5f} wait={:.5f} drain={:.5f} residual={:.5f}\n",
            stage_frames,
            static_cast<double>(probe->slot_ticks) * probe->tick_ms,
            static_cast<double>(probe->wait_ticks) * probe->tick_ms,
            static_cast<double>(probe->drain_ticks) * probe->tick_ms,
            static_cast<double>(start - last_sample - probe->slot_ticks - probe->wait_ticks - probe->drain_ticks)
              * probe->tick_ms
          )
        );
      if (graphics.drill && draw) {
        auto const& m = graphics.times;
        engine::io::diagnostic(
          std::format(
            "render_detail {} build={:.5f} resolve={:.5f} validate={:.5f} fence={:.5f} prepare={:.5f} record={:.5f} "
            "execute={:.5f} slot={:.5f} present={:.5f} cleanup={:.5f} draws={} submits={} bytes={} growth={}\n",
            stage_frames,
            m.build,
            m.resolve,
            m.validate,
            m.fence,
            m.prepare,
            m.record,
            m.execute,
            m.slot,
            m.present,
            m.cleanup,
            m.draws,
            m.submits,
            m.bytes,
            m.growth
          )
        );
      }
      if (probe->pulse_only && probe->op_detail) probe->report_pulse();
      last_sample = end;
    }
    bool const more = through_stages ? !failed && running && frames < frame_limit :
      stage_limit && !failed && !ended && stage_frames < stage_limit && frames - stage_frames < frame_limit;
    if (more) {
      if (!headless || warp || checkpoints.empty()) return true;
      auto where = std::ranges::find(checkpoints, stage_frames);
      if (where == checkpoints.end()) return true;
      checkpoints.erase(where);
    }
    exit_code =
      !more && (failed || (!through_stages && stage_limit && (!tracking || !stage_frames || (!ended && stage_frames < stage_limit))));
    if (warp && (!through_stages || draw) && !capture(graphics.output, dump, {}, true)) exit_code = 1;
    double life = 0;
    if (stage && !failed) {
      auto player = stage->get_player_object();
      if (player != nullptr) life = player->get_life();
    }
    auto [created, played] = voices();
    auto  objects          = package ? package->get_main_object_manager() : nullptr;
    auto* stage_scripts    = stage && !failed ? stage->get_script_manager_p() : nullptr;
    auto  package_scripts  = package ? package->get_script_manager() : nullptr;
    auto  summary          = std::format(
      "{} frames={} scene={} package_objects={} script_threads={} state={} replay={:d} stage={} stage_frames={} "
      "score={} graze={} life={:.6g} max_shots={} audio_voices_created={} audio_voices_played={} elapsed_ms={}",
      headless ? "headless" : "window",
      frames,
      info != nullptr ? info->get_scene() : -1,
      objects ? objects->get_alive_object_count() : 0,
      stage_scripts     ? stage_scripts->get_all_script_thread_count()
      : package_scripts ? package_scripts->get_all_script_thread_count()
                        : 0,
      exit_code ? "error"
      : ended   ? "ended"
                : "running",
      replay,
      data != nullptr ? data->get_stage_index() : -1,
      stage_frames,
      data != nullptr ? data->get_score() : 0,
      data != nullptr ? data->get_graze() : 0,
      life,
      max_shots,
      created,
      played,
      engine::platform::desktop::ticks() - started
    );
    if (replay && package) {
      auto pack      = package->get_package_information();
      auto recording = pack ? pack->get_replay_information() : nullptr;
      if (recording != nullptr) summary += " replay_file=" + PathProperty::get_file_name(recording->get_path());
    }
    if (tracking && data) {
      auto rng = data->get_mersenne_twister();
      summary += std::format(
        " seed={} input_hash={:016x} paused={:d}", rng ? rng->get_seed() : 0, input_hash, data->is_pause()
      );
    }
    journal.write(summary);
    output(summary + "\n");
    return more && running;
  }
  if (!skip_key_enabled) timing.fast = false;
  else {
    auto state = input.key(fast_key);
    if (state == KEY_HOLD) timing.fast = true;
    if (state == KEY_PULL || state == KEY_FREE) timing.fast = false;
  }
  return running;
}
