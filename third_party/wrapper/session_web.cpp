#include <SDL3/SDL_events.h>

extern "C" auto dnc_web_stop() -> int {
  SDL_Event event{};
  event.type = SDL_EVENT_QUIT;
  return SDL_PushEvent(&event) ? 1 : 0;
}
