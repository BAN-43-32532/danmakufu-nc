module dnc.app;
import std;
import dnc.engine.platform.desktop;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
constexpr int KEY_FREE = 0, KEY_PUSH = 1, KEY_PULL = 2, KEY_HOLD = 3, DIK_LCONTROL = 29, DIK_LSHIFT = 42, DIK_R = 19;
}  // namespace

auto Application::dump_projected_layers(std::string const& path) -> void {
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

auto Application::resume_timing() -> void {
  timing.resume();
  sample_time         = chrono::nanoseconds::max();
  input_frozen        = false;
  graphics.present_ns = 0;
}

// Script update and draw durations use 100 ns units, matching the desktop timer ABI.
using ScriptTime = chrono::duration<std::int64_t, std::ratio<1, 10'000'000>>;

auto Application::show_extra(engine::platform::DisplaySlot const& schedule) -> bool {
  auto& snapshot = graphics.preview;
  auto* stage    = system ? system->get_stage_controller() : nullptr;
  if (stage && snapshot.valid && !snapshot.tracks.empty()) {
    auto const& data = stage->get_stage_information();
    if (!data || data->is_pause() || data->is_end()) snapshot.valid = false;
    if (auto* player = stage->borrow_player(); player && snapshot.valid) {
      auto const predict = experience && !input_frozen && !data->is_replay();
      auto const peek    = [&](int id, bool resolve) {
        auto it = bindings.find(id);
        if (it == bindings.end()) return 0;
        auto const& binding = it->second;
        return input.peek(binding.get_key_code(), {binding.get_pad_index(), binding.get_pad_button()}, resolve);
      };
      engine::input::SocdResolver::Directions predicted{};
      if (predict) {
        auto resolver = socd_resolver;
        for (auto i = 0uz; i < predicted.size(); ++i) predicted[i] = peek(static_cast<int>(i), socd_last_input);
        predicted = resolver.step(socd_last_input, predicted);
      }
      auto const read = [&](int id) -> std::optional<int> {
        if (data->is_replay()) {
          auto* replay = stage->get_key_replay_manager();
          return replay ? replay->peek(id) : std::nullopt;
        }
        if (motion_probe != MotionProbe::off) {
          auto state = KEY_FREE;
          auto step  = [&](auto const& timeline, int tick) {
            if (auto it = timeline.find(tick); it != timeline.end() && it->second == id) state = KEY_PULL;
            if (auto it = timeline.find(tick + 1); it != timeline.end() && it->second == id) state = KEY_PUSH;
          };
          step(keys, frames + 1);
          if (sampled_frame >= 0) step(stage_keys, sampled_frame);
          return state;
        }
        if (input_frozen) return key(id);
        if (predict) return id == game::Services::KEY_SLOWMOVE ? peek(id, false) : predicted[static_cast<unsigned>(id)];
        return {};
      };
      bool       known = true;
      auto const down  = [&](int id) {
        auto const state = read(id);
        known           &= state.has_value();
        return state == KEY_HOLD || state == KEY_PUSH;
      };
      engine::stg::PlayerInput keys_next{
        down(game::Services::KEY_LEFT),
        down(game::Services::KEY_RIGHT),
        down(game::Services::KEY_UP),
        down(game::Services::KEY_DOWN),
        down(game::Services::KEY_SLOWMOVE)
      };
      if (snapshot.player) {
        auto target = snapshot.player->from;
        if (known) {
          auto const next = player->preview_player(keys_next);
          if (next) target = {next->x, next->y};
          else known = false;
        }
        if (!snapshot.resolve_player(target, known)) return false;
        if (snapshot.has_items) {
          auto* items = stage->get_item_manager();
          if (!items || !items->resolve_preview(snapshot.player->to))
            for (auto& track: snapshot.tracks)
              if (track.pose.role == engine::ecs::TrackRole::item) track.guarded = true;
        }
      }
    }
  }
  // Initial estimates are the 10k preview CPU and GPU targets from the motion study.
  constexpr auto cpu = chrono::microseconds{500}, gpu = chrono::microseconds{2000};
  auto const     remaining =
    headless ? schedule.remaining : schedule.remaining - (chrono::nanoseconds{core.pacer.now_ns()} - schedule.time);
  return graphics.try_present_extra(
    schedule.tick,
    schedule.epoch,
    schedule.alpha,
    remaining,
    {.cpu = cpu, .gpu = gpu, .present = cpu, .safety = cpu},
    schedule.kind == engine::platform::SlotKind::base
  );
}

auto Application::probe_motion() -> void {
  using Reason        = engine::session::DrawSnapshot::Reason;
  auto&      snapshot = graphics.preview;
  auto const before   = snapshot.submitted;
  auto const shown    = show_extra(
    {.kind        = engine::platform::SlotKind::extra,
     .tier        = engine::platform::PhaseTier::fixed,
     .tick        = snapshot.tick,
     .epoch       = snapshot.epoch,
     .remaining   = chrono::seconds{1},
     .logic_steps = 0,
     .alpha       = .5}
  );
  ++coverage.anchors;
  auto const moved = snapshot.submitted != before;
  // Offscreen audit only. The denominator must include shots whose group was
  // rejected before any draw was recorded. Keep sampling outside the Extra timer.
  if (auto* stage = system ? system->get_stage_controller() : nullptr) {
    auto  manager = stage->get_main_object_manager();
    auto* shots   = stage->get_shot_manager();
    if (manager && shots) {
      std::string row =
        std::format("shot_sample {} {} {}", snapshot.tick, moved, static_cast<unsigned>(snapshot.reason));
      using Identity = std::pair<unsigned, unsigned>;
      std::vector<Identity> identities;
      identities.reserve(snapshot.tracks.size());
      for (auto const& track: snapshot.tracks) {
        auto const& key = track.pose.key;
        if (key.manager == reinterpret_cast<std::uintptr_t>(manager.get()))
          identities.emplace_back(key.object.id, key.object.generation);
      }
      ranges::sort(identities);
      for (auto id: shots->shot_ids(game::ShotView::OWNER_NULL)) {
        auto* body = manager->movement_at(id);
        if (!body) continue;
        auto const index      = static_cast<unsigned>(id);
        auto const generation = manager->slot_ticket(index).generation;
        auto const mapped     = ranges::binary_search(identities, Identity{index, generation});
        std::format_to(
          std::back_inserter(row),
          " {},{},{},{},{}",
          id,
          generation,
          body->get_position_x(),
          body->get_position_y(),
          mapped
        );
      }
      row += '\n';
      output(row);
    }
  }
  if (headless && telemetry::Order::active() && telemetry::enabled("DNC_ORDER_MOTION")) {
    // Track the actual immutable and projected vertex streams outside the timed replay.
    // Keep held geometry in the trace so a rejected primitive cannot raise coverage.
    using Point = engine::ecs::Point;
    auto row    = std::format("geometry {} {}", snapshot.tick, moved);
    for (auto const& track: snapshot.tracks) {
      auto const& p   = track.pose;
      auto const& key = p.key;
      Point       a{}, b{};
      auto        low    = Point{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
      auto        high   = low * (-1.);
      auto const  corner = [&](Point src, Point dst) {
        a    = a + src;
        b    = b + dst;
        low  = {ranges::min(low.x, src.x), ranges::min(low.y, src.y)};
        high = {ranges::max(high.x, src.x), ranges::max(high.y, src.y)};
      };
      auto count = track.count;
      if (count) {
        if (track.index + count > snapshot.vertices.size() || snapshot.slice.size() != snapshot.vertices.size())
          continue;
        for (auto i = track.index; i < track.index + count; ++i) {
          auto const& v = snapshot.vertices[i];
          auto const& w = snapshot.slice[i];
          corner({v.x, v.y}, {w.x, w.y});
        }
      } else {
        if (track.index >= snapshot.original.size() || snapshot.original.size() != snapshot.projected.size()) continue;
        auto const& v = snapshot.original[track.index];
        auto const& w = snapshot.projected[track.index];
        corner({v.x, v.y}, {w.x, w.y});
        count = 1;
        if (v.mode == gfx::sprite_mode::transformed_quad) {
          corner({v.z, v.w}, {w.z, w.w});
          corner({v.h, v.origin_x}, {w.h, w.origin_x});
          corner({v.origin_y, v.angle_rad}, {w.origin_y, w.angle_rad});
          count = 4;
        }
      }
      a = a * (1. / static_cast<double>(count));
      b = b * (1. / static_cast<double>(count));
      auto const visible =
        high.x >= 0 && high.y >= 0 && low.x < graphics.device.width && low.y < graphics.device.height;
      std::format_to(
        std::back_inserter(row),
        " {},{},{},{},{},{},{},{},{},{},{},{}",
        key.manager,
        key.object.id,
        key.object.generation,
        key.primitive,
        key.sequence,
        static_cast<unsigned>(p.role),
        a.x,
        a.y,
        b.x,
        b.y,
        visible,
        moved && !track.guarded && !p.hold
      );
    }
    output(row + "\n");
  }
  if (moved) ++coverage.accepted;
  auto reason = snapshot.reason;
  if (!moved && reason == Reason::none) reason = shown ? Reason::geometry : Reason::budget;
  ++coverage.reasons[static_cast<std::size_t>(reason)];
  for (auto const& track: snapshot.tracks) {
    ++coverage.tracks;
    // An unresolved player/item has no authoritative endpoint yet.
    if (
      (track.pose.role == engine::ecs::TrackRole::player || track.pose.role == engine::ecs::TrackRole::item)
      && !snapshot.resolved
    )
      continue;
    if (track.guarded || track.pose.hold) continue;
    auto const d       = track.pose.to - track.pose.from;
    auto const length  = std::hypot(d.x, d.y);
    coverage.distance += length;
    if (moved) coverage.projected += length;
  }
}

auto Application::iterate() -> bool {
  if (!running) return false;
  engine::platform::DisplaySlot schedule;
  if (!headless) {
    auto*      stage  = system ? system->get_stage_controller() : nullptr;
    auto const data   = stage ? stage->get_stage_information() : nullptr;
    bool const paused = data && data->is_pause();
    if (std::exchange(stage_paused, paused) != paused) resume_timing();
    // Only the current stage participates. A closed stage can still be retained by a replay.
    auto const limit = stage ? stage->frame_limit(timing.fps) : timing.fps;
    if (!timing.begin({.limit = limit, .display_hz = core.metrics.rate.hz})) return false;
    schedule = core.pacer.schedule();
  }
  graphics.extra_slot          = schedule.kind == engine::platform::SlotKind::extra;
  graphics.interpolation_alpha = graphics.extra_slot ? schedule.alpha : 0.;
  if (graphics.extra_slot) {
    auto const shown = show_extra(schedule);
    if (graphics.failed) {
      recover();
      resume_timing();
      return running;
    }
    timing.end({}, backend_request.vsync, shown, false, [] {}, 0);
    return running;
  }
  if (core.pacer.split() && !headless && !stage_paused) {
    graphics.preview.begin(schedule.tick, schedule.epoch);
    graphics.preview.experience = experience;
  } else graphics.preview.capture = graphics.preview.committed = false;
  sample_time = chrono::nanoseconds::max();
  for (unsigned i = 0; i < schedule.logic_steps; ++i) {
    bool const paused = stage_paused;
    auto const start  = chrono::nanoseconds{headless ? 0 : core.pacer.now_ns()};
    if (!logic_step(i + 1 == schedule.logic_steps, schedule)) return false;
    if (!headless && core.pacer.recover_heavy_step((chrono::nanoseconds{core.pacer.now_ns()} - start).count())) {
      // Intermediate logic steps already advanced skip state but have not closed the timing slot.
      if (i + 1 < schedule.logic_steps && !(paused && !stage_paused)) timing.end({}, false, false, false, [] {}, i + 1);
      break;
    }
    if (paused && !stage_paused) break;  // Discard catch-up steps from the paused clock.
  }
  if (
    schedule.tier != engine::platform::PhaseTier::direct
    && timing.dynamic_frame_delay
    && schedule.epoch == core.pacer.epoch()
    && !stage_paused
  ) {
    if (auto const cost = std::exchange(graphics.preview.samples.base.ready, {}); cost.count() > 0)
      core.pacer.record_base_gpu(cost);
    auto const quota = chrono::nanoseconds{core.pacer.work_p99_ns() + core.pacer.gpu_p99_ns()};
    sample_time      = schedule.time + schedule.remaining - quota;
  }
  return running;
}

auto Application::logic_step(bool final_step, engine::platform::DisplaySlot const& schedule) -> bool {
  auto const steps = schedule.logic_steps;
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
  // An offline order trace may pin file readiness at the next logical boundary.
  // Never park the display loop on the loader or alter normal replay scheduling.
  if (headless && telemetry::Order::active() && telemetry::enabled("DNC_ORDER_JOIN_LOADS")) files.wait();
  // In sparse offscreen runs scripts can enqueue RT commands for hundreds of
  // undisplayed ticks. Retire that prefix before the first measured logic step.
  if (
    headless
    && warp
    && warp_from > 0
    && sampled_frame + 1 == warp_from
    && telemetry::Order::active()
    && telemetry::enabled("DNC_ORDER_MOTION")
  ) {
    graphics.flush();
    graphics.collect();
    if (!graphics.finish_retirements()) {
      exit_code = 1;
      return false;
    }
  }
  freeze_input();
  input_frozen = false;
  if (headless || sampling) {
    clear_keys();
    auto inject = [this](int id, int state) {
      if (auto key_it = bindings.find(id); key_it != bindings.end()) key_it->second.set_key_state(state);
    };
    if (pulse && sampled_frame + 1 == pulse) inject(game::Services::KEY_USER1, KEY_PUSH);
    if (pulse && sampled_frame == pulse) inject(game::Services::KEY_USER1, KEY_PULL);
    if (hold_shot && sampled_frame > 0) inject(game::Services::KEY_SHOT, sampled_frame == 1 ? KEY_PUSH : KEY_HOLD);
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
      telemetry::Order::mark(
        telemetry::Order::input, static_cast<std::uint64_t>(key), static_cast<std::uint64_t>(this->key(key))
      );
  }
  using engine::session::Phase;
  // A package can replace the stage controller within the same work step.
  std::shared_ptr<game::StgStageInformation> previous_stage;
  double                                     previous_life{};
  if (through_stages && sampled_frame && !stage_reported && system) {
    if (auto* stage{system->get_stage_controller()}) {
      previous_stage = stage->get_stage_information();
      if (auto player{stage->get_player_object()}) previous_life = player->get_life();
    }
  }
  if (invincible && headless && system) {
    if (auto* stage = system->get_stage_controller()) {
      auto const data = stage->get_stage_information();
      if (data && !data->is_replay())
        if (auto player = stage->get_player_object(); player && player->get_invincibility_frame() < 2)
          player->set_invincibility_frame(2);
    }
  }
  if (!core.advance(Phase::work)) return false;
  auto const work_start = chrono::steady_clock::now();
  work();
  last_update_time = chrono::duration_cast<ScriptTime>(chrono::steady_clock::now() - work_start).count();
  if (!core.advance(Phase::draw)) return false;

  if (graphics.active()) {
    warm_shaders();
    auto* info = system ? system->get_system_information() : nullptr;
    if (info != nullptr && info->get_scene() == game::StgSystemInformation::SCENE_STG) initial_screen = false;
    auto& session = graphics;
    session.scene(info != nullptr ? info->get_scene() : -1);
    auto* stage      = system ? system->get_stage_controller() : nullptr;
    auto* collisions = stage ? stage->get_intersection_manager() : nullptr;
    if (collisions) collisions->observing = core.overlay.wants_info();
    if (core.overlay.wants_info()) {
      auto& view       = core.overlay.snapshot;
      view             = {timing.stats.render_fps, session.atlas.rasterizations(), task_count()};
      view.logic_fps   = timing.stats.work_fps;
      view.present_fps = timing.stats.present_fps;
      view.retirements(session.retirement.pending, session.pacer.telemetry());
      if (auto* package = system ? system->get_package_controller() : nullptr)
        if (auto objects = package->get_main_object_manager())
          view.objects = static_cast<std::uint64_t>(objects->get_alive_object_count());
      if (stage && collisions) {
        if (auto objects = stage->get_main_object_manager())
          view.objects += static_cast<std::uint64_t>(objects->get_alive_object_count());
        if (auto shots = stage->get_shot_manager())
          view.shots = static_cast<std::uint64_t>(shots->get_shot_count_all());
        if (auto enemies = stage->get_enemy_manager())
          view.enemies = static_cast<std::uint64_t>(enemies->get_enemy_count());
        if (auto items = stage->get_item_manager()) view.items = static_cast<std::uint64_t>(items->get_item_count());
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
    render               = warp
                        && (capture_frame
                            || capture_stage
                            || (sample_only ? (stage_limit ? stage_tick == stage_limit : frames + 1 == frame_limit) : stage_tick >= warp_from));
  bool const want_render = screenshot || !skip() || (timing.fast && sync_display_hz > 0);
  bool const display     = headless || (final_step && timing.present_due(sync_display_hz, want_render));
  bool const draw        = render || (!headless && final_step && (screenshot || display));
  if (draw) {
    telemetry::Measure timer(telemetry::Profile::rendering);
    telemetry::Part    submit(telemetry::Profile::submit);
    auto&              meter      = graphics.times;
    auto const         start_draw = graphics.drill ? chrono::steady_clock::now() : chrono::steady_clock::time_point{};
    meter                         = {};
    if (motion_probe != MotionProbe::off) {
      graphics.preview.begin(static_cast<std::uint64_t>(frames + 1), core.pacer.epoch());
      graphics.preview.experience = experience;
      graphics.preview.valid      = motion_probe == MotionProbe::smooth;
    }
    begin();
    auto const render_start = chrono::steady_clock::now();
    this->render();
    last_render_time = chrono::duration_cast<ScriptTime>(chrono::steady_clock::now() - render_start).count();
    if (graphics.drill)
      meter.build = chrono::duration<double, std::milli>(chrono::steady_clock::now() - start_draw).count();
    if (dump_layers && sampled_frame + 1 == stage_limit) dump_projected_layers(dump);
    end(
      screenshot,
      display,
      display && final_step && graphics.preview.capture && schedule.residual > 0. ? &schedule : nullptr
    );
    if (motion_probe != MotionProbe::off) probe_motion();
    auto save = [&](char const* suffix, int n) {
      return capture(graphics.output, dump + suffix + std::to_string(n) + ".bmp", {});
    };
    if ((capture_frame && !save(".f", frames + 1)) || (capture_stage && !save(".s", stage_tick))) {
      exit_code = 1;
      return false;
    }
    screenshot = false;
  }
  bool resumed{};
  if (!headless && stage_paused) {
    auto*      stage = system ? system->get_stage_controller() : nullptr;
    auto const data  = stage ? stage->get_stage_information() : nullptr;
    resumed          = !data || !data->is_pause();
  }
  if (resumed) {
    stage_paused = false;
    resume_timing();
  } else if (!final_step) {
    if (automatic && !timing.fast) timing.advance_auto({}, {});
    else timing.advance_fixed();
  } else if (!headless)
    timing.end(
      chrono::nanoseconds{std::exchange(graphics.present_ns, 0)}, backend_request.vsync, display, draw, [this] {
      if (automatic && !timing.fast) timing.advance_auto();
      else timing.advance_fixed();
    }, steps
    );

  if (!core.advance(Phase::audio)) return false;
  telemetry::Order::mark(telemetry::Order::tick);
  update_audio();
  if (!core.advance(Phase::idle)) return false;
  if (headless || sampling) {
    ++frames;
    auto* stg = system.get();
    if (!stage_limit && frames < frame_limit && running && (!stg || !stg->get_system_information()->is_error()))
      return true;
    auto* package = stg ? stg->get_package_controller() : nullptr;
    auto* info    = stg ? stg->get_system_information() : nullptr;
    auto* stage   = stg ? stg->get_stage_controller() : nullptr;
    auto* data    = stage ? stage->get_stage_information().get() : nullptr;
    bool  replay  = data != nullptr && data->is_replay();
    if (telemetry::Order::active() && info != nullptr)
      telemetry::Order::mark(
        telemetry::Order::scene,
        static_cast<std::uint64_t>(info->get_scene()),
        static_cast<std::uint64_t>(data ? data->get_current_frame() : 0)
      );
    if (loading_bench) {
      auto const now{chrono::steady_clock::now()};
      if (last_loading.time_since_epoch().count())
        engine::io::diagnostic(
          std::format(
            "loading {} interval={} work={} stage={}\n",
            frames,
            chrono::duration<double, std::milli>{now - last_loading}.count(),
            chrono::duration<double, std::milli>{ScriptTime{last_update_time}}.count(),
            data != nullptr
          )
        );
      last_loading = now;
    }
    if (loading_bench && data && !sampled_frame) {
      auto const& stats = core.output.visit([](auto& gpu) { return gpu.telemetry(); });
      engine::io::diagnostic(
        std::format(
          "preload hits={} pso_hits={} pso_bytes={} adapter={}\n",
          graphics.preload_hits.load(),
          stats.pipeline_hits,
          stats.pipeline_cache_bytes,
          stats.adapter_name
        )
      );
    }
    bool const tracking     = live_stage ? data != nullptr && !replay : replay;
    int        stage_frames = tracking ? data->get_current_frame() : 0;
    // Package scripts may start temporary stages before activating a replay.
    if (tracking && (!through_stages || replay)) keys.clear();
    auto const report_stage{[&](game::StgStageInformation* finished, double lives) {
      engine::io::diagnostic(
        std::format(
          "stage end frame={} stage={} result={} stage_frames={} score={} graze={} life={} input_hash={:016x}\n",
          frames,
          finished->get_stage_index(),
          finished->get_result(),
          finished->get_current_frame(),
          finished->get_score(),
          finished->get_graze(),
          lives,
          input_hash
        )
      );
      stage_reported = true;
    }};
    if (previous_stage && previous_stage.get() != data && previous_stage->is_end())
      report_stage(previous_stage.get(), previous_life);
    if (
      through_stages
      && sampled_frame
      && (!tracking || stage_frames < sampled_frame || (stage_reported && !data->is_end()))
    ) {
      journal.write(std::format("headless stage boundary frame={} stage_frames={}", frames, sampled_frame));
      sampled_frame  = 0;
      stage_reported = false;
      input_hash     = 14695981039346656037ULL;
    }
    auto*      shots      = stage ? stage->get_shot_manager() : nullptr;
    auto const shot_count = shots ? shots->get_shot_count_all() : 0;
    if (tracking && info && !info->is_error() && stage_frames > sampled_frame) {
      if (through_stages && !sampled_frame)
        engine::io::diagnostic(
          std::format("stage begin frame={} stage={} replay={}\n", frames, data->get_stage_index(), replay)
        );
      sampled_frame = stage_frames;
      max_shots     = ranges::max(max_shots, shot_count);
      // FNV-1a over the live virtual keys (left through user2), once per stage frame.
      for (int key = game::Services::KEY_LEFT; key <= game::Services::KEY_USER2; ++key)
        input_hash = (input_hash ^ static_cast<std::uint64_t>(this->key(key))) * 1099511628211ULL;
    }
    if (through_stages && tracking && data->is_end() && !stage_reported && sampled_frame > 0) {
      auto const player{stage->get_player_object()};
      report_stage(data, player ? player->get_life() : 0.);
    }
    bool ended  = !running || (tracking && data->is_end());
    bool failed = info ? info->is_error() : !(menu && stage_limit && frames < frame_limit && running);
    if (failed && info != nullptr) {
      auto problem = info->error_message_text();
      journal.write(problem, Level::error);
      engine::io::diagnostic(std::format("script failure: {}\n", problem));
    }
    if (probe && tracking && !failed) {
      probe->enter(telemetry::Profile::other);
      auto end = probe->last;
      auto dt  = [&](int i) {
        return static_cast<double>(probe->ticks[static_cast<std::size_t>(i)] - before[static_cast<std::size_t>(i)])
             * probe->tick_ms;
      };
      auto const audio_status = core.context.audio.output_status();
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
          audio_status.voices_created,
          audio_status.voices_played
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
      through_stages
        ? !failed && running && frames < frame_limit
        : stage_limit && !failed && !ended && stage_frames < stage_limit && frames - stage_frames < frame_limit;
    if (more) {
      if (!headless || warp || checkpoints.empty()) return true;
      auto where = ranges::find(checkpoints, stage_frames);
      if (where == checkpoints.end()) return true;
      checkpoints.erase(where);
    }
    exit_code =
      !more
      && (failed || (!through_stages && stage_limit && (!tracking || !stage_frames || (!ended && stage_frames < stage_limit))));
    if (warp && (!through_stages || draw) && !capture(graphics.output, dump, {}, true)) exit_code = 1;
    double life = 0;
    if (stage && !failed) {
      auto player = stage->get_player_object();
      if (player != nullptr) life = player->get_life();
    }
    if (auto const* profiler{telemetry::Profile::get()}; profiler && headless)
      engine::io::diagnostic(
        std::format(
          "pivot decodes={} bytes={} clock={}\n",
          graphics.pivot_source.decodes,
          graphics.pivot_source.bytes,
          profiler->tsc      ? "tsc"
          : profiler->legacy ? "steady"
                             : "qpc"
        )
      );
    auto const audio_status    = core.context.audio.output_status();
    auto       objects         = package ? package->get_main_object_manager() : nullptr;
    auto*      stage_scripts   = stage && !failed ? stage->get_script_manager_p() : nullptr;
    auto       package_scripts = package ? package->get_script_manager() : nullptr;
    auto       summary         = std::format(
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
      audio_status.voices_created,
      audio_status.voices_played,
      engine::platform::desktop::ticks() - started
    );
    if (replay && package) {
      auto pack      = package->get_package_information();
      auto recording = pack ? pack->get_replay_information() : nullptr;
      if (recording != nullptr) summary += " replay_file=" + PathProperty::get_file_name(recording->get_path());
    }
    if (tracking && data) {
      auto rng = data->get_mersenne_twister();
      summary +=
        std::format(" seed={} input_hash={:016x} paused={:d}", rng ? rng->get_seed() : 0, input_hash, data->is_pause());
    }
    if (motion_probe != MotionProbe::off) {
      auto const& c = coverage;
      output(
        std::format(
          "motion anchors={} accepted={} tracks={} distance={} projected={} reasons={}\n",
          c.anchors,
          c.accepted,
          c.tracks,
          c.distance,
          c.projected,
          c.reasons
        )
      );
    }
    if (
      !more
      && !exit_code
      && headless
      && data
      && !replay
      && telemetry::Order::active()
      && telemetry::enabled("DNC_ORDER_RECORD")
    ) {
      // Snapshot the terminal key stream after the final logical step. Avoid close_scene(),
      // which also dispatches package callbacks and mutates the stage's wall clock.
      auto  recording = stg->create_replay_information();
      auto  source    = data->get_replay_data();
      auto* stream    = stage->get_key_replay_manager();
      if (!recording || !source || !stream) exit_code = 1;
      else {
        auto* record = source->get_replay_key_record();
        record->clear_contents();
        stream->write_record(*record);
        source->end_frame  = static_cast<std::uint32_t>(stage_frames);
        source->last_score = data->get_score();
        recording->set_stage_data(data->get_stage_index(), source);
        recording->set_total_score(data->get_score());
        if (!recording->save_to_file("trace.dnh", 1)) exit_code = 1;
      }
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
