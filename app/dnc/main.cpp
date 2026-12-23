#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL_main.h>

import dnc.vendor.sdl;
import dnc.app;

extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement                  = 1;
__declspec(dllexport) unsigned long AmdPowerXpressRequestHighPerformance = 1;
}

SDL_AppResult SDLCALL SDL_AppInit(void** state, int argc, char** argv) { return executor::init(state, argc, argv); }

SDL_AppResult SDLCALL SDL_AppEvent(void* state, SDL_Event* event) { return executor::event(state, event); }

SDL_AppResult SDLCALL SDL_AppIterate(void* state) { return executor::iterate(state); }

void SDLCALL SDL_AppQuit(void* state, SDL_AppResult) { executor::quit(state); }
