import std;
import dnc.engine.audio;
import dnc.engine.audio.limiter;
import dnc.engine.core.type;
import dnc.test.fixture;

namespace chrono = std::chrono;
namespace fs = std::filesystem;
namespace ranges = std::ranges;

auto main() -> int {
  using namespace engine;
  using namespace engine::audio;
  auto const  bytes = test_files::read(fs::path{__FILE__}.parent_path() / "tone.ogg");
  auto        data  = std::as_bytes(std::span{bytes});
  AudioSystem offline{audio_output_mode::offline_pcm, {}, true, 48000};
  auto        voice = offline.create_voice(ByteSource::memory(data));
  if (!voice || !offline.play(*voice)) return 1;
  std::array<float, 8192> samples{};
  auto                    count = offline.render_offline(*voice, samples);
  if (!count || !*count || !ranges::any_of(samples, [](float v) { return std::abs(v) > .001f; })) return 2;
  PeakLimiterDsp limiter{48000};
  std::array     signal{2.f, -.5f, 0.f, 0.f};
  limiter.process(signal);
  if (signal[0] != 1.f || signal[1] != -.25f) return 3;
  AudioSystem clock{audio_output_mode::silent_virtual_clock, {}, true};
  auto        silent = clock.create_voice(ByteSource::memory(data));
  if (!silent || !clock.play(*silent) || !clock.advance(.01) || clock.voice_snapshot(*silent)->position <= 0) return 4;
  AudioSystem device{audio_output_mode::auto_xaudio2, {}, true, 48000};
  // The device can submit silence while the decoder is being opened. Exercise that ordering explicitly.
  for (unsigned n{}; n < 200 && !device.output_status().frames_played; ++n)
    std::this_thread::sleep_for(chrono::milliseconds{5});
  auto const before = device.output_status();
  if (!before.frames_played || before.source_starts) return 7;
  auto stream = device.create_voice(ByteSource::memory(data));
  if (!stream || !device.play(*stream) || !device.output_status().limiter_active) return 5;
  for (unsigned n{}; n < 200 && !device.output_status().source_starts; ++n)
    std::this_thread::sleep_for(chrono::milliseconds{5});
  auto result = device.output_status();
  device.quiesce();
  return result.frames_played <= before.frames_played || result.source_starts != 1 ? 6 : 0;
}
