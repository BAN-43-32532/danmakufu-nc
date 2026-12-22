#include "app.hpp"

namespace {
constexpr int KEY_FREE = 0, KEY_PUSH = 1, KEY_PULL = 2, KEY_HOLD = 3, DIK_LCONTROL = 29, DIK_LSHIFT = 42, DIK_R = 19;
}  // namespace

void Application::dump_projected_layers(std::wstring const& path) {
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
      if (!capture(session.canvas, path + L".layer-" + std::to_wstring(index++) + L".bmp", {}))
        return journal.report(L"Layer readback failed");
    }
  }
}

bool Application::iterate() {
  if (frames == INT_MAX || sampled_frame == INT_MAX) return false;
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
  if (!headless) {
    if (!sampling) update_input();
    auto limit = clocks.limit(timing.fps, [](auto& s) -> std::optional<int> {
      if (auto slow = s.lock()) return slow->GetFps();
      return {};
    });
    if (!timing.begin(limit)) warn(L"Failed to configure frame pacing");
  }
  if (headless || sampling) {
    clear_keys();
    auto inject = [this](int id, int state) {
      if (auto key_it = bindings.find(id); key_it != bindings.end()) key_it->second.SetKeyState(state);
    };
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
  if (!core.advance(Phase::work)) return false;
  work();
  if (!core.advance(Phase::draw)) return false;

  if (graphics.active()) {
    auto info = system ? system->GetSystemInformation() : std::shared_ptr<game::StgSystemInformation>();
    if (info != nullptr && info->GetScene() == game::StgSystemInformation::SCENE_STG) initial_screen = false;
    auto& session = graphics;
    session.scene(info != nullptr ? info->GetScene() : -1);
    auto* stage      = system ? system->GetStageController() : nullptr;
    auto* collisions = stage ? stage->GetIntersectionManager() : nullptr;
    if (collisions) collisions->observing = core.overlay.wants_info();
    if (core.overlay.wants_info()) {
      auto& view = core.overlay.snapshot;
      view       = {fps(), session.atlas.rasterizations(), task_count()};
      view.retirements(session.retirement.pending, session.pacer.telemetry());
      if (auto* package = system ? system->GetPackageController() : nullptr)
        if (auto objects = package->GetMainObjectManager()) view.objects = objects->GetAliveObjectCount();
      if (stage && collisions) {
        if (auto objects = stage->GetMainObjectManager()) view.objects += objects->GetAliveObjectCount();
        if (auto shots = stage->GetShotManager()) view.shots = shots->GetShotCountAll();
        if (auto enemies = stage->GetEnemyManager()) view.enemies = enemies->GetEnemyCount();
        if (auto items = stage->GetItemManager()) view.items = items->GetItemCount();
        view.intersections = collisions->registrations;
        if (auto data = stage->GetStageInformation())
          if (auto rng = data->GetMersenneTwister()) view.seed = rng->GetSeed();
      }
    }
  }
  int stage_tick = sampled_frame + 1;
  if (warp && (sample_only || !stage_captures.empty())) {
    auto* stage = system ? system->GetStageController() : nullptr;
    auto  data  = stage ? stage->GetStageInformation() : std::shared_ptr<game::StgStageInformation>();
    stage_tick  = data != nullptr && data->IsReplay() != live_stage ? data->GetCurrentFrame() : 0;
  }
  bool const capture_frame = warp && captures.contains(frames + 1);
  bool const capture_stage = warp && stage_captures.contains(stage_tick);
  bool const
    render           = warp
                    && (capture_frame
                        || capture_stage
                        || (sample_only ? (stage_limit ? stage_tick == stage_limit : frames + 1 == frame_limit) : stage_tick >= warp_from));
  bool const draw    = render || (!headless && (screenshot || !skip()));
  bool const display = headless || timing.present_due(sync_display_hz, draw);
  if (draw) {
    telemetry::Measure timer(telemetry::Profile::rendering);
    telemetry::Part    submit(telemetry::Profile::submit);
    auto&              meter = graphics.times;
    auto const startDraw = graphics.drill ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    meter                = {};
    begin();
    this->render();
    if (graphics.drill)
      meter.build = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - startDraw).count();
    if (dump_layers && sampled_frame + 1 == stage_limit) dump_projected_layers(dump);
    end(screenshot, display);
    auto save = [&](wchar_t const* suffix, int n) {
      return capture(graphics.output, dump + suffix + std::to_wstring(n) + L".bmp", {});
    };
    if ((capture_frame && !save(L".f", frames + 1)) || (capture_stage && !save(L".s", stage_tick))) {
      exit_code = 1;
      return false;
    }
    screenshot = false;
  }
  if (!headless)
    timing.end(std::exchange(graphics.present_ns, 0), backend_request.vsync, display, skip(), [this] {
      if (automatic) timing.advance_auto();
      else timing.advance_fixed();
    });

  if (!core.advance(Phase::audio)) return false;
  telemetry::Order::mark(telemetry::Order::tick);
  update_audio();
  if (!core.advance(Phase::idle)) return false;
  if (headless || sampling) {
    ++frames;
    if (!stage_limit && frames < frame_limit && running) return true;
    auto* stg     = package_only ? system.get() : nullptr;
    auto* package = stg ? stg->GetPackageController() : nullptr;
    auto  info    = stg ? stg->GetSystemInformation() : std::shared_ptr<game::StgSystemInformation>();
    auto* stage   = stg ? stg->GetStageController() : nullptr;
    auto  data    = stage ? stage->GetStageInformation() : std::shared_ptr<game::StgStageInformation>();
    bool  replay  = data != nullptr && data->IsReplay();
    if (telemetry::Order::active() && info != nullptr)
      telemetry::Order::mark(telemetry::Order::scene, info->GetScene(), data != nullptr ? data->GetCurrentFrame() : 0);
    bool const tracking     = live_stage ? data != nullptr && !replay : replay;
    int        stage_frames = tracking ? data->GetCurrentFrame() : 0;
    // Package scripts may start temporary stages before activating a replay.
    if (stage) keys.clear();
    auto*      shots      = stage ? stage->GetShotManager() : nullptr;
    auto const shot_count = shots ? shots->GetShotCountAll() : 0;
    if (tracking && info && !info->IsError() && stage_frames > sampled_frame) {
      sampled_frame = stage_frames;
      max_shots     = std::max(max_shots, shot_count);
      // FNV-1a over the live virtual keys (left through user2), once per stage frame.
      for (int key = game::Services::KEY_LEFT; key <= game::Services::KEY_USER2; ++key)
        input_hash = (input_hash ^ this->key(key)) * 1099511628211ULL;
    }
    bool ended  = !running || (tracking && data->IsEnd());
    bool failed = info == nullptr || info->IsError();
    if (failed && info != nullptr) {
      auto problem = info->GetErrorMessage();
      journal.write(problem, Level::error);
      engine::io::diagnostic(
        std::format("script failure: {}\n", engine::text::to_utf8(problem).value_or("Script failure").c_str())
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
    bool const more =
      stage_limit && !failed && !ended && stage_frames < stage_limit && frames - stage_frames < frame_limit;
    if (more) {
      if (!headless || warp || checkpoints.empty()) return true;
      auto where = std::ranges::find(checkpoints, stage_frames);
      if (where == checkpoints.end()) return true;
      checkpoints.erase(where);
    }
    exit_code =
      !more && (failed || (stage_limit && (!tracking || !stage_frames || (!ended && stage_frames < stage_limit))));
    if (warp && !capture(graphics.output, dump, {}, true)) exit_code = 1;
    double life = 0;
    if (stage && !failed) {
      auto player = stage->GetPlayerObject();
      if (player != nullptr) life = player->GetLife();
    }
    auto [created, played] = voices();
    auto  objects          = package ? package->GetMainObjectManager() : nullptr;
    auto* stage_scripts    = stage && !failed ? stage->GetScriptManagerP() : nullptr;
    auto  package_scripts  = package ? package->GetScriptManager() : nullptr;
    auto  summary          = std::format(
      L"{} frames={} scene={} package_objects={} script_threads={} state={} replay={:d} stage={} stage_frames={} "
      L"score={} graze={} life={:.6g} max_shots={} audio_voices_created={} audio_voices_played={} elapsed_ms={}",
      headless ? L"headless" : L"window",
      frames,
      info != nullptr ? info->GetScene() : -1,
      objects ? objects->GetAliveObjectCount() : 0,
      stage_scripts     ? stage_scripts->GetAllScriptThreadCount()
      : package_scripts ? package_scripts->GetAllScriptThreadCount()
                        : 0,
      exit_code ? L"error"
      : ended   ? L"ended"
                : L"running",
      replay,
      data != nullptr ? data->GetStageIndex() : -1,
      stage_frames,
      data != nullptr ? data->GetScore() : 0,
      data != nullptr ? data->GetGraze() : 0,
      life,
      max_shots,
      created,
      played,
      timeGetTime() - started
    );
    if (replay && package) {
      auto pack      = package->GetPackageInformation();
      auto recording = pack ? pack->GetReplayInformation() : nullptr;
      if (recording != nullptr) summary += L" replay_file=" + PathProperty::GetFileName(recording->GetPath());
    }
    if (tracking && data) {
      auto rng = data->GetMersenneTwister();
      summary +=
        std::format(L" seed={} input_hash={:016x} paused={:d}", rng ? rng->GetSeed() : 0, input_hash, data->IsPause());
    }
    journal.write(summary);
    output(engine::text::to_utf8(summary).value_or("") + "\n");
    return more && running;
  }
  auto state = input.key(fast_key);
  if (state == KEY_HOLD) timing.fast = true;
  if (state == KEY_PULL || state == KEY_FREE) timing.fast = false;
  return running;
}
