module;
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>
export module dnc.vendor.audio;
export {
  using ::SDL_AudioSpec;
  using ::SDL_AudioStream;
  using ::SDL_DestroyAudioStream;
  using ::SDL_OpenAudioDeviceStream;
  using ::SDL_PutAudioStreamData;
  using ::SDL_ResumeAudioStreamDevice;
}

export namespace sdl {
inline constexpr auto init_audio = SDL_INIT_AUDIO;
inline constexpr auto pcm_format = SDL_AUDIO_F32;
inline constexpr auto playback   = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
}  // namespace sdl
