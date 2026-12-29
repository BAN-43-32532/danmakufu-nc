#include <cstdio>
import std;
import dnc.engine.platform;
import dnc.engine.asset.image;
import dnc.engine.graphics;
import dnc.engine.core.runtime;
import dnc.vendor.sdl;
import dnc.app;
import dnc.engine.session;
import dnc.engine.core.config;
import dnc.engine.session.render_session;

namespace {
unsigned fault{}, depth{};

void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::println(stderr, "lifecycle failure at line={} fault={:d} depth={:d}", loc.line(), fault, depth);
    std::terminate();
  }
}

void start(unsigned failure) {
  fault = failure;
  void* state{};
  std::array<std::string_view, 11> args{
    "session.exe",
    "--headless",
    "--frames",
    "4",
    "--pause-on-blur=1",
    "--socd-last-input=1",
    "--logic-fps=97",
    "--game-fps=75",
    "--audio-rate=96000",
    "--high-refresh=1",
    "--audio-speed=follow"
  };
  auto result = executor::init(&state, args);
  check(state && depth == (fault ? fault : static_cast<unsigned>(engine::session::Step::system)));
  if (fault) check(result == SDL_APP_FAILURE);
  else {
    check(!journal.dialog_log_path().empty());
    for (int i = 0; i != 4; ++i) {
      check(result == SDL_APP_CONTINUE);
      result = executor::iterate(state);
    }
    check(result == SDL_APP_SUCCESS);
  }
  executor::quit(state);
  check(depth == 0 && journal.active_log_path.empty() && journal.dialog_log_path().empty());
}
}  // namespace

bool session_checkpoint(unsigned step) {
  check(++depth == step);
  return step != fault;
}

void session_release(unsigned step) { check(depth && depth-- == step); }

auto main(int argc, char** argv) -> int {
  auto const arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.size() == 2) {
    std::set_terminate([] { std::_Exit(42); });
    engine::presentation::Output empty;
    empty.visit([](auto&) { std::_Exit(43); });
    return 44;
  }
  {
    void*                                     state{};
    constexpr std::array<std::string_view, 2> sample{"session.exe", "--frame-samples"};
    check(executor::init(&state, sample) == SDL_APP_FAILURE);
    check(!state && journal.suppress_dialog && !journal.dialog("sampling"));
    constexpr std::array<std::string_view, 2> invalid{"session.exe", "--unknown-option"};
    check(executor::init(&state, invalid) == SDL_APP_FAILURE);
    check(!state && !journal.suppress_dialog);
  }
  using namespace engine;
  runtime::FrameControl timing;
  timing.base_fps = 75;
  timing.target_fps = 75;
  timing.skip_rate = 7;
  check(timing.effective_logic_hz() == 93.75 && timing.fast_hz() == 656.25);
  runtime::FrameStats rates;
  for (int i = 1; i <= 144; ++i)
    rates.sample(std::llround(i * 1e9 / 144), true, static_cast<unsigned>(i * 60 / 144 - (i - 1) * 60 / 144));
  check(rates.work_fps == 60 && rates.render_fps == 144);
  session::Config cfg{};
  cfg.output_sample_rate = 96000;
  cfg.headless = true;
  session::EngineCore core(cfg, {});
  check(!core.output.present());
  check(core.context.audio.output_status().sample_rate == 96000);
  {
    presentation::Output owner;
    runtime::GraphicsHost display{{}};
    display.bind(owner);
    display.request.name = "d3d11";
    display.device.prefer_warp = true;
    display.device.prewarm = false;
    check(display.open(nullptr, {32, 24}, {64, 48}));
    check(!display.repeat_present());
    display.viewport = {0, 0, 32, 24};
    auto& clear = display.pass().clear;
    clear.enabled = true;
    clear.color = {1, 0, 0, 1};
    check(display.finish(true));
    image::Image first, repeated;
    check(display.readback(display.output, first, {}) && first.width == 64 && first.height == 48);
    check(first.rgba.front() > 200);
    auto const passes = display.passes;
    for (float alpha: {.25f, .5f, .75f}) {
      display.interpolation_alpha = alpha;
      check(display.interpolation_active() && display.repeat_present());
      check(display.readback(display.output, repeated, {}) && repeated.rgba == first.rgba);
    }
    check(display.frames == 4 && display.passes == passes);
    display.resize(96, 72);
    check(!display.repeat_present());
  }
  platform::InputState input;
  check(static_cast<bool>(core.pacer.configure({.display_hz = 240})));
  for (int i = 0; i <= 8; ++i) {
    core.pacer.begin_at(1'000'000'000 + std::llround(i * 1e9 / 240));
    if (i == 1) input.on_key_down(4);
    if (i == 2) input.on_key_up(4);
    auto const slot = core.pacer.schedule();
    if (slot.logic_steps) input.commit_frame();
    check(input.key(4) == (i < 4 ? platform::key_state::free
                              : i < 8 ? platform::key_state::push : platform::key_state::pull));
  }
  {
    config::Configuration settings("");
    auto                  app = std::make_unique<Application>(core, settings);
    text::LayoutOptions   spec{
      .font = {.family = L"DNC Missing Family 8C", .height = 24, .charset = 1}
    };
    auto const first = app->layout("ABC", spec);
    check(first.info.width > 0 && app->layout_faces.size() == 1);
    auto& mapped = app->layout_faces.at(spec.font);
    check(!mapped.empty() && mapped != spec.font.family);
    spec.font.top    = 0;
    auto const again = app->layout("ABC", spec);
    check(again.info.width == first.info.width && app->layout_faces.size() == 1);
    // A distinct cached value proves the hit bypasses the platform query.
    mapped    = L"Courier New";
    auto font = spec.font;
    app->resolve_layout_font(font);
    check(font.family == mapped);
    for (int weight = 401; weight <= 465; ++weight) {
      font        = spec.font;
      font.weight = weight;
      app->resolve_layout_font(font);
      check(app->layout_faces.size() <= 64);
    }
    check(!app->layout_faces.contains(spec.font));

    app->graphics.interpolation_alpha = .25f;
    check(app->graphics.interpolation_active());
    app->graphics.present.high_refresh = false;
    check(!app->graphics.interpolation_active());
    app->resize(0, 0, 1.5f, true);
    app->resize(0, 720, 0.f, true);
    app->resize(1280, 0, -1.f, true);
    check(app->graphics.dpi == 1.5f && !app->graphics.failed && !app->graphics.recoveries);
    // A previously latched failure must not trigger device recovery while minimized.
    app->graphics.failed = true;
    app->resize(0, 0, 2.f, true);
    check(app->graphics.dpi == 2.f && !app->graphics.recoveries);
  }
  auto&         catalog = core.content;
  std::uint64_t ticket{};
  check(catalog.resolve(core.context.files, "session.dnh", {}, ticket).has_value());
  check(catalog.publish(ticket, "path", {}));
  catalog.change([] { return false; });
  check(catalog.lookup("path", [](auto const&) { return true; }));
  catalog.change([] { return true; });
  check(!catalog.lookup("path", [](auto const&) { return true; }));
  check(!catalog.publish(ticket, "path", {}));
  check(!core.begin_frame());
  using session::Phase;
  using session::Step;
  for (unsigned i = 1; i <= static_cast<unsigned>(Step::system); ++i) check(core.acquired(static_cast<Step>(i)));
  check(core.begin_frame() && !core.begin_frame());
  check(!core.advance(Phase::audio) && core.advance(Phase::work));
  check(!core.advance(Phase::work) && core.advance(Phase::draw));
  check(core.advance(Phase::audio) && core.advance(Phase::idle) && core.frame() == 1);
  check(core.context.jobs.start({1}).has_value());
  bool drained{};
  check(core.context.jobs.post_loading([&] { drained = true; }));
  core.quiesce();
  bool updated{};
  catalog.change([&] {
    updated = true;
    return true;
  });
  check(!updated);
  check(drained && !core.content.resolve(core.context.files, "session.dnh", {}, ticket));
  for (unsigned i = 1; i <= static_cast<unsigned>(session::Step::system); ++i) start(i);
  start(0);
  start(0);
  std::println("reverse unwind, stale reads and two fresh SDL sessions passed");
}
