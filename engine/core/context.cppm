export module dnh.engine.core;
import std;
export import dnh.engine.audio;
export import dnh.engine.jobs;
export import dnh.engine.vfs;
export import dnh.engine.log;

export namespace engine {
struct EngineContext {
  log::FileLog       log;
  vfs::FileSystem    files;
  jobs::JobSystem    jobs;
  audio::AudioSystem audio;

  explicit EngineContext(
    audio::audio_output_mode mode = audio::audio_output_mode::silent_virtual_clock,
    simd::Plan               plan = {},
    bool                     mute = false
  ):
    audio(mode, plan, mute) {}

  // Drain while callbacks can still use audio. Members then unwind in reverse order.
  ~EngineContext() { jobs.stop(); }
};
}  // namespace engine
