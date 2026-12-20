export module dnc.vendor.sdl;

// The event is passed by reference. Leave its ABI and definitions to SDL3.
export extern "C" {
union SDL_Event;
}
