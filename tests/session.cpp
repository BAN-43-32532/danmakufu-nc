#include <cstdio>
#include <cstdlib>
#define SDL_MAIN_HANDLED
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL_main.h>
#undef main
import std;
import dnc.vendor.sdl;
import dnc.app;
import dnc.engine.session;
import dnc.engine.core.config;
import dnc.engine.session.render_session;

namespace {
unsigned fault{}, depth{};

void check(bool ok) {
  if (!ok) {
    std::print(stderr, "lifecycle failure at fault={:d} depth={:d}\n", fault, depth);
    std::abort();
  }
}

void start(unsigned failure) {
  fault = failure;
  void* state{};
  char  name[] = "session.exe", headless[] = "--headless", limit[] = "--frames", count[] = "4";
  char  pause[] = "--pause-on-blur=1";
  char* args[]{name, headless, limit, count, pause, nullptr};
  auto  result = SDL_AppInit(&state, 5, args);
  check(state && depth == (fault ? fault : static_cast<unsigned>(engine::session::Step::system)));
  if (fault) check(result == SDL_APP_FAILURE);
  else {
    check(!journal.dialog_log_path().empty());
    for (int i = 0; i != 4; ++i) {
      check(result == SDL_APP_CONTINUE);
      result = SDL_AppIterate(state);
    }
    check(result == SDL_APP_SUCCESS);
  }
  SDL_AppQuit(state, result);
  check(depth == 0 && journal.active_log_path.empty() && journal.dialog_log_path().empty());
}
}  // namespace

bool session_checkpoint(unsigned step) {
  check(++depth == step);
  return step != fault;
}

void session_release(unsigned step) { check(depth && depth-- == step); }

int main(int argc, char**) {
  if (argc == 2) {
    std::set_terminate([] { std::_Exit(42); });
    engine::presentation::Output empty;
    empty.visit([](auto&) { std::_Exit(43); });
    return 44;
  }
  SDL_SetMainReady();
  using namespace engine;
  session::Config cfg{};
  cfg.headless = true;
  session::EngineCore core(cfg, {});
  check(!core.output.present());
  {
    config::Configuration settings(L"");
    auto                  app = std::make_unique<Application>(core, settings);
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
  check(catalog.resolve(core.context.files, L"session.dnh", {}, ticket).has_value());
  check(catalog.publish(ticket, L"path", {}));
  catalog.change([] { return false; });
  check(catalog.lookup(L"path", [](auto const&) { return true; }));
  catalog.change([] { return true; });
  check(!catalog.lookup(L"path", [](auto const&) { return true; }));
  check(!catalog.publish(ticket, L"path", {}));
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
  check(drained && !core.content.resolve(core.context.files, L"session.dnh", {}, ticket));
  for (unsigned i = 1; i <= static_cast<unsigned>(session::Step::system); ++i) start(i);
  start(0);
  start(0);
  std::puts("reverse unwind, stale reads and two fresh SDL sessions passed");
}
