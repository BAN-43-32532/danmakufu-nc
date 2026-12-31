#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_video.h>

extern "C" auto dnc_web_bind(char const* selector) -> int {
  return SDL_SetHint(SDL_HINT_EMSCRIPTEN_CANVAS_SELECTOR, selector)
      && SDL_SetHint(SDL_HINT_EMSCRIPTEN_KEYBOARD_ELEMENT, selector);
}

// Look up the sole SDL window once, then reuse its ID while the page resizes.
// Keyboard focus can be elsewhere when a container or a display changes size.
extern "C" auto dnc_web_resize(SDL_WindowID id, int width, int height) -> SDL_WindowID {
  if (!id) {
    int count{};
    auto** windows{SDL_GetWindows(&count)};
    if (count == 1) {
      id = SDL_GetWindowID(windows[0]);
      // SDL's browser driver cancels the DOM default only for posted keys.
      // Decline F11 in this instance without blocking page event propagation.
      SDL_SetEventFilter([](void*, SDL_Event* event) {
        return (event->type != SDL_EVENT_KEY_DOWN && event->type != SDL_EVENT_KEY_UP)
            || event->key.scancode != SDL_SCANCODE_F11;
      }, nullptr);
    }
    SDL_free(windows);
  }
  auto* window{id ? SDL_GetWindowFromID(id) : nullptr};
  return window && SDL_SetWindowSize(window, width, height) ? id : 0;
}

extern "C" auto dnc_web_stop() -> int {
  SDL_Event event{};
  event.type = SDL_EVENT_QUIT;
  return SDL_PushEvent(&event) ? 1 : 0;
}
