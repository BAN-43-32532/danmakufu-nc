import std;
import dnc.vendor.sdl;
import dnc.app;
import dnc.engine.platform;

extern "C" auto SDL_AppInit(void** state, int argc, char** argv) -> SDL_AppResult {
  engine::platform::install_crash_guard();
  auto arguments = engine::platform::normalize_arguments(argc, argv);
  return executor::init(state, arguments);
}

extern "C" auto SDL_AppEvent(void* state, SDL_Event* event) -> SDL_AppResult { return executor::event(state, event); }

extern "C" auto SDL_AppIterate(void* state) -> SDL_AppResult { return executor::iterate(state); }

extern "C" auto SDL_AppQuit(void* state, SDL_AppResult) -> void { executor::quit(state); }
