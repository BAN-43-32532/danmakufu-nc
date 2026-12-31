import std;
import dnc.engine.platform;
import dnc.engine.script;
import dnc.engine.script.vm;
import dnc.engine.sim.world;
import dnc.engine.stg.actor;
import dnc.engine.core.runtime;
import dnc.engine.session.render_session;

namespace chrono = std::chrono;

namespace {
using namespace engine;

auto check(bool ok, std::source_location loc = std::source_location::current()) -> void {
  if (ok) return;
  std::println(std::cerr, "preview failed at {}", loc.line());
  std::terminate();
}

auto layered_preview() -> void {
  using namespace engine::script;
  world::SlotTable objects;
  objects.grow(2);
  auto const id         = objects.insert();
  auto const clean      = objects.insert();
  auto const generation = objects.current(id).generation;
  objects.mark_written(id, false);
  check(objects.script_written(id, generation) && !objects.script_written(id, generation, true));
  objects.mark_written(id);
  objects.mark_written(id, false);
  check(objects.script_written(id, generation, true));
  check(objects.script_written(id, generation) && !objects.script_written(clean, objects.current(clean).generation));
  objects.begin_writes();
  check(!objects.script_written(id, generation));
  objects.mark_written(id);
  objects.assign(id);
  check(!objects.script_written(id, objects.current(id).generation));
  Runtime                      runtime;
  CompiledScript::Installation install(runtime);
  TypeRegistry                 types;
  CompiledScript               code;
  auto const                   bindings = std::array{
    NativeFunction{"ObjMove_SetPosition", [](VirtualMachine*, int, ScriptValue const*) -> ScriptValue { return {}; }, 3}
  };
  constexpr std::string_view source = R"(
    task One(){ascent(i in 1..9){ObjMove_SetPosition(1,i*2,3);yield;}}
    task Other(){ascent(i in 1..9){ObjMove_SetPosition(2,i*3,4);yield;}}
    task Idle(){ascent(i in 1..9){yield;}}
    @Initialize{One();Other();Idle();Idle();Idle();}
    @MainLoop{let n=1;n=n+1;yield;}
  )";
  check(code.compile(types, source, bindings, {}));
  VirtualMachine machine{&code};
  machine.run();
  machine.call("Initialize");
  check(!machine.get_error() && machine.get_thread_count() >= 5);
  auto const unique = machine.preview_program(PreviewProgram::Write{1, 2, 3});
  check(unique && unique->evaluate(1.) == PreviewProgram::Write{1, 4, 3});
  check(!machine.preview_program(PreviewProgram::Write{3, 0, 0}));
  PreviewQuery query{
    .target = PreviewProgram::Write{1, 2, 3}
  };
  machine.collect_preview(query);
  check(query.unique().has_value());
  machine.collect_preview(query);
  check(!query.unique());
}

auto verify(std::string_view backend) -> void {
  presentation::Output  owner;
  runtime::GraphicsHost display{{}};
  display.bind(owner);
  display.request.name              = backend;
  display.request.strict            = true;
  display.request.offscreen         = true;
  display.device.prefer_warp        = backend.starts_with("d3d");
  display.device.prewarm            = false;
  display.device.enable_debug_layer = true;
  display.present.filter            = graphics::present_filter::compat_bilinear;
  check(display.open(nullptr, {32, 24}, {64, 48}));
  display.reset_state(math::identity());
  auto& snap = display.preview;
  auto  quad = [&](float x, std::uint32_t color, bool moving) {
    auto verts = std::array{
      session::TransformedVertex{     {x, 4, 0, 1}, color, {0, 0}},
      session::TransformedVertex{ {x + 8, 4, 0, 1}, color, {1, 0}},
      session::TransformedVertex{    {x, 12, 0, 1}, color, {0, 1}},
      session::TransformedVertex{{x + 8, 12, 0, 1}, color, {1, 1}}
    };
    ecs::MotionSnapshot const pose{
      .key = {.epoch = 2},
        .from = {x, 4},
        .to = {x + 8, 4}
    };
    // A gradient ribbon takes the raw vertex path. Its neighbours remain instanced.
    if (color == 0x800000ff) verts[3].diffuse_color = 0x400000ff;
    if (moving) snap.pending = std::span{&pose, 1};
    display.submit_vertices({session::Primitive::triangle_strip, 2, verts.data(), {}, 0, true, false}, {});
    snap.pending = {};
  };
  auto draw = [&](float dx) {
    display.clear_area({0, 0, 32, 24}, math::Color{0, 0, 0, 1});
    quad(2 + dx, 0xffff0000, true);
    quad(5, 0x8000ff00, false);
    quad(9 + dx, 0x800000ff, true);
    auto& tail    = display.pass(false).draws.emplace_back();
    tail.glyph    = true;
    tail.vertices = {
      {1, 1, 0, 0, 0, 0xffffffff},
      {5, 1, 0, 0, 0, 0xffffffff},
      {1, 5, 0, 0, 0, 0xffffffff}
    };
    check(display.finish(true));
  };
  auto pixels = [&](graphics::RenderTargetHandle target) {
    image::Image out;
    check(display.readback(target, out, {}));
    return std::move(out.rgba);
  };
  snap.begin(1, 2);
  draw(0);
  check(snap.valid && snap.with_text && snap.tracks.size() == 2 && snap.meshes.size() == 1);
  auto const base = pixels(display.output), canvas = pixels(display.canvas);
  auto       extra = [&](double u) { return display.try_present_extra(1, 2, u, chrono::seconds{1}, {}); };
  check(!display.try_present_extra(1, 3, .25, chrono::seconds{1}, {}));
  check(!display.try_present_extra(1, 2, .25, chrono::milliseconds{1}, {.gpu = chrono::milliseconds{1}}));
  check(extra(0.) && pixels(display.output) == base);
  check(extra(.5));
  auto const half = pixels(display.output);
  check(half != base && pixels(display.canvas) == canvas);
  check(!extra(.25) && !extra(1.) && snap.submitted == 2 && display.frames == 1);
  draw(4);
  check(pixels(display.output) == half);
  // Start with a persistent green history, composite one translucent moving subject,
  // then sample the result through a translated fullscreen display matrix.
  std::shared_ptr<session::GpuImage> history{std::make_unique<session::GpuImage>()};
  history->target        = true;
  history->pixels.width  = 32;
  history->pixels.height = 24;
  check(display.select_target(history));
  display.pass().clear = {
    {0, 1, 0, 1},
    true
  };
  display.reset_targets();
  check(display.finish(false));
  auto const prior = pixels(history->rt);
  snap.begin(2, 2);
  check(display.select_target(history));
  quad(2, 0x80ff0000, true);
  display.reset_targets();
  display.pass().clear = {
    {0, 0, 0, 1},
    true
  };
  auto& plane     = display.pass(false).draws.emplace_back();
  plane.texture   = history->handle;
  plane.primitive = graphics::topology::triangle_strip;
  plane.vertices.assign_range(session::RenderSession::display_quad(math::identity(), {32, 24}));
  display.display_transform          = math::identity();
  display.display_transform->m[3][0] = 2;
  check(display.finish(true) && snap.valid && snap.tracks.size() == 1);
  auto const saved = pixels(history->rt), original = pixels(display.output);
  check(saved != prior);
  auto const replay = [&](double phase) {
    check(display.try_present_extra(2, 2, phase, chrono::seconds{1}, {}));
    auto out = pixels(display.output);
    check(pixels(history->rt) == saved);
    return out;
  };
  check(replay(0.) == original);
  check(display.try_present_extra(2, 2, .25, chrono::seconds{1}, {}, true));
  auto const residual = pixels(display.output);
  check(residual != original && pixels(history->rt) == saved && snap.last_phase == .25);
  auto const slice = replay(.5);
  check(slice != residual);
  check(slice != original && replay(.5) == slice);
  auto const stats = owner.visit([](auto& gpu) { return gpu.telemetry(); });
  std::println(
    "{} adapter={} debug={} errors={} zero=identical half=identical history=isolated skipped={}",
    backend,
    stats.adapter_name,
    stats.debug_layer_active,
    stats.debug_error_count,
    snap.skipped
  );
  check(stats.debug_error_count == 0);
}
}  // namespace

auto main(int argc, char** argv) -> int {
  auto const args = engine::platform::normalize_arguments(argc, argv);
  check(args.size() == 2);
  if (args[1] == "d3d11") layered_preview();
  verify(args[1]);
}
