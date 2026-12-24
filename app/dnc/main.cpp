import std;
import dnc.vendor.sdl;
import dnc.app;

extern "C" SDL_AppResult SDL_AppInit(void** state, int argc, char** argv) { return executor::init(state, argc, argv); }

extern "C" SDL_AppResult SDL_AppEvent(void* state, SDL_Event* event) { return executor::event(state, event); }

extern "C" SDL_AppResult SDL_AppIterate(void* state) { return executor::iterate(state); }

extern "C" void SDL_AppQuit(void* state, SDL_AppResult) { executor::quit(state); }
