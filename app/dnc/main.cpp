import std;
import dnc.vendor.sdl;
import dnc.app;
import dnc.engine.platform;

extern "C" SDL_AppResult SDL_AppInit(void** state, int argc, char** argv) {
  engine::platform::install_crash_guard();
  auto arguments = engine::platform::normalize_arguments(argc, argv);
  return executor::init(state, arguments);
}

extern "C" SDL_AppResult SDL_AppEvent(void* state, SDL_Event* event) { return executor::event(state, event); }

extern "C" SDL_AppResult SDL_AppIterate(void* state) { return executor::iterate(state); }

extern "C" void SDL_AppQuit(void* state, SDL_AppResult) { executor::quit(state); }
