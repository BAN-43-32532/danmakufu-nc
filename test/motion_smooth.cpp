import std;
import dnc.engine.platform;
import dnc.engine.core.runtime;
import dnc.engine.session.render_session;
import dnc.engine.script;
import dnc.engine.script.vm;
import dnc.engine.stg.actor;
import dnc.engine.stg.replay;
import dnc.engine.platform.input_map;
import dnc.engine.core.record;

namespace chrono = std::chrono;

namespace {
using namespace engine::stg;

auto check(bool value, std::source_location at = std::source_location::current()) -> void {
  if (value) return;
  std::println(std::cerr, "motion failure at {}", at.line());
  std::terminate();
}

auto compare(MotionBody& body) -> void {
  auto const x = body.get_position_x(), y = body.get_position_y();
  auto const frame = body.move_frame();
  auto const next  = body.preview();
  check(next && body.move_frame() == frame && body.get_position_x() == x && body.get_position_y() == y);
  body.step();
  check(next->x == body.get_position_x() && next->y == body.get_position_y());
}

auto native() -> void {
  for (auto extended: {false, true}) {
    MotionWorld world;
    MotionBody  body{extended};
    body.bind(world, 1, true);
    body.set_speed_value(3.8);
    body.set_acceleration(.5);
    body.set_max_speed(4.);
    check(body.preview()->x == 4.);
    body.set_turn(10.);
    body.angle_pattern()->set_angular_ramp({.acceleration = 1., .limit = 12.});
    compare(body);
    MovePattern xy{&body, MoveKind::xy};
    xy.set_speed_x(2.);
    xy.set_speed_y(-1.);
    xy.set_acceleration_x(1.);
    xy.set_max_speed_x(2.5);
    xy.set_acceleration_y(-.25);
    xy.set_max_speed_y(-2.);
    body.add_pattern(1, xy);
    compare(body);
    check(world.plans.size() == 1 && body.preview() && world.plans.size() == 1);
    compare(body);
    check(world.plans.size() == 0);
    for (auto easing: {0, 1, 2, 3, 4}) {
      MovePattern line{&body, MoveKind::line};
      line.set_at_frame({.x = 72. + easing, .y = 19. - easing}, {.frames = 5, .easing = easing});
      body.set_pattern(line);
      for (auto i = 0; i < 6; ++i) compare(body);
    }
    MovePattern approach{&body, MoveKind::line};
    approach.set_at_wait({.x = 93., .y = 53.}, {.weight = 3., .max_speed = 5.});
    body.set_pattern(approach);
    for (auto i = 0; i < 30; ++i) compare(body);
    if (extended) {
      xy.set_shot_data_id(12);
      body.add_pattern(0, xy, true);
      check(body.preview().error() == PreviewError::image && world.plans.size() == 1);
    }
    MotionBody  item{extended};
    MovePattern follow{&item, MoveKind::other};
    follow.set_item_move_type(ItemMoveKind::to_player);
    item.set_pattern(follow);
    auto const target = Position{50., 90.};
    auto const p      = item.preview({.player = target, .item_known = true});
    item.step({.player_position = [&]() -> MotionContext::Point { return target; }, .extended = extended});
    check(p && p->x == item.get_position_x() && p->y == item.get_position_y());
  }
}

auto poses() -> void {
  using namespace engine::ecs;
  auto const key = PoseKey{
    .manager = 1, .epoch = 2, .object = {3, 4}
  };
  auto nodes = std::array{
    PoseNode{.key = key, .first = {{10, 10}}, .last = {{20, 10}, std::numbers::pi}},
    PoseNode{.key = key, .parent_key = key, .first = {{1, 0}}, .last = {{3, 0}}, .parent = 0}
  };
  std::array<Pose, 2> out{};
  check(compose(nodes, out, .5) && out[1].center.x == 15 && out[1].center.y == 12);
  ++nodes[0].key.object.generation;
  check(!compose(nodes, out, .5));
  auto const a =
               std::array{
                 Point{-1, 0},
                 Point{ 1, 0}
  },
             b   = std::array{Point{0, -1}, Point{0, 1}};
  auto const fit = Similarity::fit(a, b);
  check(fit.has_value());
  auto const middle = fit->at(a.front(), b.front(), .5);
  check(std::abs(middle.dot(middle) - 1.) < 1e-12);
  constexpr auto quarter = std::numbers::pi / 2.;
  constexpr auto degree  = std::numbers::pi / 180.;
  auto const     orbit   = Similarity{
    {2., 0.},
    {0., 2.},
    quarter, 1.
  };
  auto const point = Point{3., 0.};
  auto const half  = orbit.at(point, {0., 3.}, .5);
  check(std::abs(half.x - 3. / std::sqrt(2.)) < 1e-12 && std::abs(half.y - half.x) < 1e-12);
  auto const first   = orbit.at(point, {0., 3.}, .3);
  auto const chained = orbit.at(first, {-first.y, first.x}, .4);
  auto const direct  = orbit.at(point, {0., 3.}, .7);
  check(std::hypot(chained.x - direct.x, chained.y - direct.y) < 1e-12);
  auto mirror = std::array{
    PoseNode{.first = {{}, 359. * degree, -1., 2.}, .last = {{}, degree, 1., 8.}}
  };
  check(
    compose(mirror, out, .5) && std::abs(arc(out[0].angle)) < 1e-12 && out[0].scale_x == -1. && out[0].scale_y == 4.
  );
  mirror.front().omega = 3. * quarter;
  check(compose(mirror, out, .5) && std::abs(out[0].angle - 359. * degree - 1.5 * quarter) < 1e-12);
  MotionSnapshot accelerated{
    .to = {4., 2.}
  };
  accelerated.tangents({2., 0.});
  check(accelerated.smooth && accelerated.at(0.).x == 0. && accelerated.at(1.).x == 4.);
  for (auto j = 0; j <= 100; ++j) {
    auto const u     = j / 100.;
    auto const error = accelerated.at(u) - accelerated.to * u;
    check(std::hypot(error.x, error.y) <= accelerated.deviation());
  }
  accelerated.easing   = 3;
  accelerated.duration = 1;
  check(accelerated.at(.5).x == 1.);
  MotionHistory  history;
  MotionSnapshot sample{.key = key, .radius = 4};
  for (auto i = 1u; i <= 3; ++i) {
    sample.from.x = i;
    check(!history.push(sample, i));
  }
  sample.from.x     = 4;
  auto const linear = history.push(sample, 4);
  check(linear && linear->x == 5);
  sample.from.x = 3;
  check(!history.push(sample, 5));
  ++sample.key.object.generation;
  check(!history.push(sample, 6));
  MotionSnapshot player{},shot{.from={-6,0},.to={6,0}};
  check(!safe(player, shot, 2));
  shot.from.y = shot.to.y = 3;
  check(safe(player, shot, 2));
  auto beam = std::array{
    MotionSnapshot{key, {-6, 3}, {-6, 3}},
    MotionSnapshot{key,  {6, 3},  {6, 3}}
  };
  auto ids = std::array{key, key};
  check(safe_beam(player, beam, ids, 2));
  engine::session::DrawSnapshot group;
  group.begin(1, key.epoch);
  player.role   = TrackRole::player;
  player.lethal = true;
  group.player  = player;
  group.beams.push_back({beam, ids, 2});
  check(group.resolve_player({0, 6}) && group.player->to.y == 0.);
  check(group.resolve_player({0, 0}));
  group.begin(2, key.epoch);
  group.player  = player;
  auto friendly = MotionSnapshot{
    .key = key, .from = {-6, 0},
         .to = { 6, 0},
         .role = TrackRole::player_shot
  };
  auto pending = friendly;
  pending.role = TrackRole::enemy_shot;
  pending.freeze();
  auto moving   = friendly;
  moving.from.y = moving.to.y = 10;
  moving.role                 = TrackRole::enemy_shot;
  moving.lethal               = true;
  group.mark(0, friendly);
  group.mark(1, pending);
  group.mark(2, moving);
  check(group.resolve_player({0, 0}) && group.valid && !group.tracks.front().pose.hold);
  check(group.tracks[1].pose.hold && group.tracks[2].pose.at(.5).x == 0.);
  group.original.resize(3);
  group.projected = group.original;
  check(group.resolve_player({2, 0}, false) && group.input_pending && group.player->to.x == 0.);
  check(group.project(.25) && group.projected[2].x == 3.f && group.projected[1].x == 0.f);
  check(group.resolve_player({2, 0}) && !group.input_pending && group.player->to.x == 2.);
  check(group.resolve_player({-2, 0}) && group.player->to.x == -2.);
  check(group.reason == engine::session::DrawSnapshot::Reason::none && group.project(.75));
  check(group.projected[2].x == 9.f);
  group.experience = true;
  for (auto tick = 3u; tick <= 6; ++tick) {
    group.begin(tick, key.epoch);
    auto changing           = friendly;
    changing.key.object.id += tick;
    if (tick % 2) group.mark(0, changing);
    moving.from.x = moving.to.x = tick;
    moving.radius               = 4;
    group.mark(group.tracks.size(), moving);
  }
  check(group.tracks.back().pose.to.x == 7.);
  auto child = key;
  ++child.object.id;
  for (auto tick = 7u; tick <= 9; ++tick) {
    group.begin(tick, key.epoch);
    auto const x = static_cast<double>(tick);
    group.player = MotionSnapshot{
      .key = key, .from = {x, 0},
           .to = {x, 0},
           .role = TrackRole::player
    };
    group.mark(
      0,
      {
        .key     = child,
        .from    = {x, 1},
        .to      = {x, 1},
        .pivot   = {x, 1},
        .angle   = (x - 9.) * 2. * quarter,
        .scale_x = std::pow(4., x - 9.)
    }
    );
    group.prepare_motion();
  }
  group.original[0].x = 10.f;
  group.original[0].y = 1.f;
  check(group.resolve_player({13., 0.}) && group.project(.5));
  check(group.projected[0].x == 11.f && group.projected[0].y == 3.f);
  ++ids[1].primitive;
  check(!safe_beam(player, beam, ids, 2));
}

auto scripts() -> void {
  using namespace engine::script;
  using enum Op;
  Program p;
  p.blocks.resize(3);
  p.blocks[0] = {.length = 8, .level = 2, .arguments = 1, .kind = Routine::loop, .name = {}};
  p.blocks[1] = {.kind = Routine::binding, .name = "ObjMove_SetPosition"};
  p.blocks[2] = {.kind = Routine::builtin, .primitive = Primitive::mul, .name = {}};
  p.literals.resize(3);
  for (auto i = 0uz; i < 3; ++i) {
    p.literals[i].kind   = Kind::real;
    p.literals[i].number = static_cast<double>(i + 1);
  }
  p.code = {
    {.command = pc_assign, .operand = 2},
    {.command = pc_push_value},
    {.command = pc_push_variable, .operand = 2},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_call_and_push_result, .primitive = Primitive::mul, .operand = 2, .arg = 2},
    {.command = pc_push_value, .operand = 2},
    {.command = pc_call, .operand = 1, .arg = 3},
    {.command = pc_yield, .operand = 8}
  };
  auto caller = std::array{
    Instruction{.command = pc_dup2},
    Instruction{.command = pc_call_and_push_result, .primitive = Primitive::compare, .arg = 2},
    Instruction{.command = pc_loop_ascent},
    Instruction{.command = pc_dup},
    Instruction{.command = pc_call, .arg = 1},
    Instruction{.command = pc_call_and_push_result, .primitive = Primitive::successor, .arg = 1},
    Instruction{.command = pc_loop_back}
  };
  auto const next = PreviewProgram::induction(p, 0, 8, caller, 5, 48, 50);
  check(next && next->evaluate(0.) == PreviewProgram::Write{1, 96, 3});
  check(next->evaluate(.5) == PreviewProgram::Write{1, 97, 3} && next->evaluate(1.) == PreviewProgram::Write{1, 98, 3});
  check(!PreviewProgram::induction(p, 0, 8, caller, 5, 49, 50));
  p.code[2].operand = 1;
  check(!next->evaluate(.5));
  p.code[2].operand       = 2;
  p.blocks[2].return_kind = Kind::integer;
  check(!next->evaluate(.5));
  p.blocks[2].return_kind = Kind::real;
  p.blocks[2].kind        = Routine::binding;
  p.blocks[2].name        = "rand";
  check(!next->evaluate(.5));
  p.blocks[2].kind  = Routine::builtin;
  caller[2].command = pc_loop_descent;
  caller[3]         = {.command = pc_call_and_push_result, .primitive = Primitive::predecessor, .arg = 1};
  caller[4]         = {.command = pc_dup};
  caller[5]         = {.command = pc_call, .arg = 1};
  auto const down   = PreviewProgram::induction(p, 0, 8, caller, 6, 1, 0);
  check(down && down->evaluate(.5) == PreviewProgram::Write{1, 1, 3});
  check(!PreviewProgram::induction(p, 0, 8, caller, 6, 0, 0));
  p.code.back().command = pc_call;
  check(!PreviewProgram::induction(p, 0, 8, caller, 6, 1, 0));
}

auto suspended_loop() -> void {
  using namespace engine::script;

  struct Cursor {
    double   x{};
    unsigned writes{}, events{};
  };

  NativeFunction const set_position{
    "ObjMove_SetPosition", [](VirtualMachine* machine, int, ScriptValue const* args) -> ScriptValue {
    auto& cursor = *static_cast<Cursor*>(machine->data);
    cursor.x     = args[1].as_real();
    ++cursor.writes;
    check(!machine->preview_program());
    ScriptValue out;
    check(machine->notify_event(4, out));
    return {};
  }, 3
  };
  NativeFunction const nested{"Nested", [](VirtualMachine* machine, int, ScriptValue const*) -> ScriptValue {
    check(!machine->preview_program());
    ++static_cast<Cursor*>(machine->data)->events;
    return {};
  }, 0};
  auto                 bindings = std::array{set_position, nested};
  for (auto mode: {Jit::off, Jit::sync, Jit::eager}) {
    Runtime runtime;
    runtime.options.mode = mode;
    CompiledScript::Installation install(runtime);
    TypeRegistry                 types;
    CompiledScript               code;
    constexpr std::string_view   source = R"(
    task Motion(){
      ascent(i in 47..50){ObjMove_SetPosition(1,i*2,3);yield;}
      ObjMove_SetPosition(1,0,3);
    }
    @Event{Nested();}
    @Initialize{Motion();}
    @MainLoop{yield;}
    )";
    check(code.compile(types, source, bindings, {}));
    Cursor         cursor;
    VirtualMachine vm{&code};
    vm.data = &cursor;
    vm.run();
    vm.call("Initialize");
    check(!vm.get_error());
    for (auto i = 47u; i < 50; ++i) {
      check(cursor.x == 2. * i && cursor.writes == i - 46 && cursor.events == cursor.writes);
      auto const p = vm.preview_program();
      check(p.has_value() == (i < 49));
      if (p) {
        check(p->evaluate(0.) == PreviewProgram::Write{1, cursor.x, 3});
        check(p->evaluate(.5) == PreviewProgram::Write{1, cursor.x + 1., 3});
        check(p->evaluate(1.) == PreviewProgram::Write{1, cursor.x + 2., 3});
        check(cursor.writes == i - 46 && cursor.events == cursor.writes);
      }
      vm.call("MainLoop");
    }
    check(!vm.get_error() && cursor.x == 0. && cursor.writes == 4 && cursor.events == 4);
    std::println("suspended VM mode={} writes={} reentries={}", std::to_underlying(mode), cursor.writes, cursor.events);
  }
}

auto frozen_edges() -> void {
  using namespace engine;
  platform::InputState physical;
  constexpr auto       left = platform::dik_to_scancode(203);
  physical.on_key_down(left);
  physical.on_key_up(left);
  check(physical.peek_key(left) && physical.peek_key(left));
  physical.commit_frame();
  check(physical.key(left) == platform::key_state::push && !physical.peek_key(left));
  physical.commit_frame();
  check(physical.key(left) == platform::key_state::pull);
  physical.on_key_down(left);
  physical.reset_live_state();
  check(!physical.peek_key(left));
  input::SocdResolver resolver;
  check(resolver.step(true, {1, 0, 0, 0})[0] == 1);
  auto       shadow  = resolver;
  auto const reverse = shadow.step(true, {3, 1, 0, 0});
  check(reverse[0] == 2 && reverse[1] == 1 && resolver.step(true, {3, 1, 0, 0}) == reverse);
  check(resolver.step(true, {3, 2, 0, 0})[0] == 1);
  resolver.reset();
  check(resolver.step(true, {1, 1, 0, 0}) == input::SocdResolver::Directions{});
}

auto determinism() -> void {
  using namespace engine;
  enum class Mode { base, repeat, smooth };

  struct Trace {
    std::vector<std::uint64_t> state;
    ReplayBytes                tape;
  };

  auto run = [](Mode mode, bool delay) {
    Trace                   out;
    runtime::Random         rng{123};
    input::KeyReplayManager recorder;
    recorder.add(1);
    platform::FramePacer pacer;
    check(pacer.configure({.frame_delay = delay, .high_refresh = mode != Mode::base, .display_hz = 240}).has_value());
    MotionWorld world;
    MotionBody  shot{true};
    shot.bind(world, 1, true);
    shot.set_speed_value(1.);
    shot.set_turn(2.);
    PlayerCore player{
      .clip = {0, 0, 640, 480}
    };
    Position              pos{100, 100};
    session::DrawSnapshot snapshot;
    auto const            rate    = mode == Mode::base ? 60 : 240;
    constexpr auto        seconds = 4;
    for (int i = 0; i < seconds * rate; ++i) {
      auto const now = chrono::nanoseconds{std::llround(i * 1e9 / rate)};
      pacer.begin_at(now);
      auto const slot = pacer.schedule();
      if (slot.kind == platform::SlotKind::extra) {
        if (mode == Mode::smooth) check(snapshot.project(slot.alpha));
        else check(mode == Mode::repeat);
        pacer.finish_at(now, {}, {}, false);
        continue;
      }
      check(slot.logic_steps == 1);
      auto const state = rng.integer(0, 3);
      recorder.update(false, [&](int) { return state; }, [](int, int) {});
      pos = player.move(pos, {state == 1, state == 3, false, false, false});
      if (slot.tick % 17 == 0) {
        MovePattern plan{&shot, MoveKind::xy};
        plan.set_speed_x(rng.real(-2., 2.));
        plan.set_speed_y(rng.real(-2., 2.));
        shot.add_pattern(3, plan);
      }
      shot.step();
      if (mode == Mode::smooth) {
        auto const next = shot.preview();
        check(next.has_value());
        snapshot.begin(slot.tick, slot.epoch);
        snapshot.original.resize(1);
        snapshot.projected = snapshot.original;
        snapshot.mark(
          0,
          {
            .key  = {.epoch = slot.epoch},
            .from = {shot.get_position_x(), shot.get_position_y()},
            .to   = {next->x, next->y}
        }
        );
      }
      for (auto v: {pos.x, pos.y, shot.get_position_x(), shot.get_position_y()})
        out.state.push_back(std::bit_cast<std::uint64_t>(v));
      out.state.push_back(world.plans.size());
      out.state.push_back(static_cast<std::uint64_t>(shot.move_frame()));
      out.state.push_back(shot.address().generation);
      out.state.push_back(static_cast<std::uint64_t>(rng.integer()));
      pacer.finish_at(now, {}, {}, true);
    }
    record::RecordBuffer buffer;
    check(recorder.write(buffer));
    ReplayData replay;
    replay.average_fps  = 60.;
    replay.player_id    = "preview";
    auto& recording     = replay.stages[1];
    recording.rand_seed = 123;
    recording.end_frame = seconds * 60;
    recording.fps.assign(seconds, 60.f);
    recording.key_record.resize(static_cast<std::size_t>(buffer.get_record_as_integer("count")));
    check(buffer.get_record("data", recording.key_record.data(), std::span{recording.key_record}.size_bytes()));
    auto encoded = encode_replay(replay);
    check(encoded.has_value());
    check(decode_replay(*encoded).has_value());
    out.tape = std::move(*encoded);
    return out;
  };
  auto const base = run(Mode::base, false);
  for (auto delay: {false, true}) {
    for (auto mode: {Mode::repeat, Mode::smooth}) {
      auto const test = run(mode, delay);
      check(test.state == base.state && test.tape == base.tape);
    }
    std::println("native A/B/C delay={} words={} dat_bytes={} identical", delay, base.state.size(), base.tape.size());
  }
}

auto inputs() -> void {
  engine::input::KeyReplayManager source, tape;
  source.add(1);
  tape.add(1);
  for (auto state: {1, 3, 2, 0}) source.update(false, [&](int) { return state; }, [](int, int) {});
  engine::record::RecordBuffer data;
  check(source.write(data) && tape.read(data));
  PlayerCore player{
    .clip = {0, 0, 100, 100}
  };
  for (auto state: {1, 3, 2, 0}) {
    check(!tape.peek(9) && tape.peek(1) == state && tape.peek(1) == state);
    int applied = -1;
    tape.update(true, [](int) { return 0; }, [&](int, int v) { applied = v; });
    check(applied == state);
    auto const next =
      player.preview({50, 50}, PlayerInput{false, applied == 1 || applied == 3, false, false, false}, true);
    check(next && next->x == (state == 1 || state == 3 ? 54. : 50.));
  }
  check(!player.preview({}, std::nullopt, true));
  player.state = PlayerState::hit;
  check(!player.preview({}, PlayerInput{}, true));
}
}  // namespace

auto loose_and_linear_beams() -> void {
  using namespace engine;
  constexpr auto approx = [](double a, double b, double eps = 1e-4) { return std::abs(a - b) <= eps; };
  auto const     key    = ecs::PoseKey{
    .manager = 7, .epoch = 3, .object = {11, 2},
            .primitive = 1
  };
  auto const make_quad = [](ecs::Point tail, ecs::Point head, float half_w) {
    auto const dx  = head.x - tail.x;
    auto const dy  = head.y - tail.y;
    auto const len = std::hypot(dx, dy);
    auto const nx  = static_cast<float>(-dy / len) * half_w;
    auto const ny  = static_cast<float>(dx / len) * half_w;
    auto const tx  = static_cast<float>(tail.x);
    auto const ty  = static_cast<float>(tail.y);
    auto const hx  = static_cast<float>(head.x);
    auto const hy  = static_cast<float>(head.y);
    return std::vector<graphics::Vertex2d>{
      {.x = tx + nx, .y = ty + ny, .z = 0.f, .u = 0.f, .v = 0.f, .color = 0u},
      {.x = tx - nx, .y = ty - ny, .z = 0.f, .u = 0.f, .v = 0.f, .color = 0u},
      {.x = hx + nx, .y = hy + ny, .z = 0.f, .u = 0.f, .v = 0.f, .color = 0u},
      {.x = hx + nx, .y = hy + ny, .z = 0.f, .u = 0.f, .v = 0.f, .color = 0u},
      {.x = tx - nx, .y = ty - ny, .z = 0.f, .u = 0.f, .v = 0.f, .color = 0u},
      {.x = hx - nx, .y = hy - ny, .z = 0.f, .u = 0.f, .v = 0.f, .color = 0u}
    };
  };
  auto const run_case = [&](ecs::MotionSnapshot pose, std::vector<graphics::Vertex2d> verts, double u) {
    session::DrawSnapshot snapshot;
    snapshot.begin(1, key.epoch);
    snapshot.vertices = std::move(verts);
    snapshot.slice.resize(snapshot.vertices.size());
    snapshot.mark(0, pose, snapshot.vertices.size());
    check(snapshot.project(u));
    return snapshot.slice;
  };
  // 1. Growing phase: tail pinned at (100,100), head (110,100) -> (130,100), ratio_x = 3.0.
  {
    auto const pose = ecs::MotionSnapshot{
      .key          = key,
      .from         = {100., 100.},
      .to           = {100., 100.},
      .role         = ecs::TrackRole::enemy_shot,
      .pivot        = {100., 100.},
      .ratio_x      = 3.,
      .linear_scale = true
    };
    auto const quad = make_quad({100., 100.}, {110., 100.}, 4.f);
    for (auto const u: {0.25, 0.5, 0.75}) {
      auto const out    = run_case(pose, quad, u);
      auto const head_x = 110. + 20. * u;
      check(approx(out[0].x, 100.) && approx(out[0].y, 104.));
      check(approx(out[1].x, 100.) && approx(out[1].y, 96.));
      check(approx(out[2].x, head_x) && approx(out[2].y, 104.));
      check(approx(out[5].x, head_x) && approx(out[5].y, 96.));
    }
  }
  // 2. Transition tick: tail (100,100) -> (105,100), head (110,100) -> (130,100).
  {
    auto const pose = ecs::MotionSnapshot{
      .key          = key,
      .from         = {100., 100.},
      .to           = {105., 100.},
      .role         = ecs::TrackRole::enemy_shot,
      .pivot        = {100., 100.},
      .ratio_x      = 2.5,
      .linear_scale = true
    };
    auto const quad = make_quad({100., 100.}, {110., 100.}, 4.f);
    auto const out  = run_case(pose, quad, 0.5);
    check(approx(out[0].x, 102.5) && approx(out[0].y, 104.));
    check(approx(out[2].x, 120.) && approx(out[2].y, 104.));
    check(approx(out[5].x, 120.) && approx(out[5].y, 96.));
  }
  // 3. Rigid flight phase: ratio_x = 1, both endpoints translate rigidly.
  {
    auto const pose = ecs::MotionSnapshot{
      .key = key, .from = {100., 100.},
           .to = {108.,  96.},
           .role = ecs::TrackRole::enemy_shot, .pivot = {100., 100.}
    };
    auto const quad = make_quad({100., 100.}, {140., 100.}, 4.f);
    auto const out  = run_case(pose, quad, 0.5);
    check(approx(out[0].x, 104.) && approx(out[0].y, 102.));
    check(approx(out[2].x, 144.) && approx(out[2].y, 102.));
    check(approx(out[5].x, 144.) && approx(out[5].y, 94.));
  }
  // 4. Turning + growing extended loose laser.
  {
    constexpr auto deg_to_rad = std::numbers::pi / 180.;
    constexpr auto dtheta     = 15. * deg_to_rad;
    auto const     tail0      = ecs::Point{100., 100.};
    auto const     tail1      = ecs::Point{102., 101.};
    auto const     head0      = ecs::Point{120., 100.};
    auto const     head1      = tail1 + ecs::Point{std::cos(dtheta) * 30., std::sin(dtheta) * 30.};
    auto const     pose       = ecs::MotionSnapshot{
      .key          = key,
      .from         = tail0,
      .to           = tail1,
      .role         = ecs::TrackRole::enemy_shot,
      .pivot        = tail0,
      .omega        = dtheta,
      .ratio_x      = 1.5,
      .linear_scale = true
    };
    auto const quad  = make_quad(tail0, head0, 4.f);
    auto const out   = run_case(pose, quad, 0.9999);
    auto const mid_x = (out[2].x + out[5].x) * 0.5;
    auto const mid_y = (out[2].y + out[5].y) * 0.5;
    auto const width = std::hypot(out[2].x - out[5].x, out[2].y - out[5].y);
    check(approx(mid_x, head1.x, 0.02) && approx(mid_y, head1.y, 0.02));
    check(approx(width, 8., 1e-3));
  }
  // 5. Swept beam collision guard blocks when player crosses the capsule and clears when away.
  {
    session::DrawSnapshot snapshot;
    snapshot.begin(2, key.epoch);
    auto key_tail      = key;
    key_tail.primitive = 2u;
    snapshot.player    = ecs::MotionSnapshot{
      .key    = {.manager = key.manager, .epoch = key.epoch, .object = {99, 1}},
      .from   = {120., 100.},
      .to     = {120., 100.},
      .radius = 2.,
      .role   = ecs::TrackRole::player,
      .lethal = true
    };
    snapshot.beams.push_back({
      {ecs::MotionSnapshot{.key = key, .from = {110., 100.}, .to = {130., 100.}},
       ecs::MotionSnapshot{.key = key_tail, .from = {100., 100.}, .to = {100., 100.}}     },
      {                                                                      key, key_tail},
      6.
    });
    snapshot.mark(
      0,
      ecs::MotionSnapshot{
        .key          = key,
        .from         = {100., 100.},
        .to           = {100., 100.},
        .role         = ecs::TrackRole::enemy_shot,
        .pivot        = {100., 100.},
        .ratio_x      = 3.,
        .linear_scale = true
    }
    );
    check(snapshot.resolve_player({120., 100.}) && snapshot.tracks[0].guarded);
    snapshot.player->from = {120., 200.};
    check(snapshot.resolve_player({120., 200.}) && !snapshot.tracks[0].guarded);
  }
}

auto strict_visual_extrapolation() -> void {
  using engine::ecs::MotionSnapshot;
  using engine::ecs::PoseKey;
  using engine::ecs::TrackRole;
  PoseKey const                       key{.manager = 7, .epoch = 1, .object = {.id = 11, .generation = 1}};
  engine::session::DrawSnapshot       strict{};
  strict.experience = false;
  for (auto tick = 1u; tick <= 3u; ++tick) {
    strict.begin(tick, key.epoch);
    auto const step = static_cast<double>(tick);
    strict.mark(
      0,
      MotionSnapshot{
        .key     = key,
        .from    = {100., 100.},
        .to      = {100., 100.},
        .role    = TrackRole::visual,
        .pivot   = {100., 100.},
        .angle   = step * 0.25,
        .scale_x = std::pow(1.2, step),
        .scale_y = std::pow(1.1, step)
      }
    );
  }
  check(strict.tracks.size() == 1);
  check(strict.tracks[0].pose.omega == 0.);
  check(strict.tracks[0].pose.ratio_x == 1. && strict.tracks[0].pose.ratio_y == 1.);

  engine::session::DrawSnapshot exp{};
  exp.experience = true;
  for (auto tick = 1u; tick <= 3u; ++tick) {
    exp.begin(tick, key.epoch);
    auto const step = static_cast<double>(tick);
    exp.mark(
      0,
      MotionSnapshot{
        .key     = key,
        .from    = {100., 100.},
        .to      = {100., 100.},
        .role    = TrackRole::visual,
        .pivot   = {100., 100.},
        .angle   = step * 0.25,
        .scale_x = std::pow(1.2, step),
        .scale_y = std::pow(1.1, step)
      }
    );
  }
  check(exp.tracks.size() == 1);
  check(std::abs(exp.tracks[0].pose.omega - 0.25) < 1e-6);
  check(std::abs(exp.tracks[0].pose.ratio_x - 1.2) < 1e-6);
  check(std::abs(exp.tracks[0].pose.ratio_y - 1.1) < 1e-6);
}

auto motion_smooth() -> void {
  native();
  poses();
  loose_and_linear_beams();
  strict_visual_extrapolation();
  inputs();
  scripts();
  suspended_loop();
  frozen_edges();
  determinism();
}
