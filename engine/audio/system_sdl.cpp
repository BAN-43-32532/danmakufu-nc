module dnc.engine.audio.mixer;
import std;
import dnc.vendor.audio;
import dnc.vendor.sdl;
import dnc.engine.audio;

namespace ranges = std::ranges;

namespace engine::audio {
struct Mixer::Device {
  Mixer&                       owner;
  SDL_AudioStream*             stream{};
  PeakLimiterDsp               limiter;
  unsigned                     rate;
  static constexpr unsigned    block = 512;
  std::array<float, block * 2> stereo{};
  std::vector<float>           source;
  bool                         initialized{};

  explicit Device(Mixer& mixer, unsigned hz): owner{mixer}, limiter{hz}, rate{hz} {
    source.resize(block * max_decoder_channels);
    initialized = SDL_InitSubSystem(sdl::init_audio);
    if (!initialized) return;
    SDL_AudioSpec const spec{sdl::pcm_format, 2, static_cast<int>(hz)};
    stream = SDL_OpenAudioDeviceStream(sdl::playback, &spec, request, this);
  }

  ~Device() {
    if (stream) SDL_DestroyAudioStream(stream);
    if (initialized) SDL_QuitSubSystem(sdl::init_audio);
  }

  auto render(std::span<float> target) -> void {
    ranges::fill(target, 0.f);
    auto const      frames = target.size() / 2;
    std::lock_guard lock{owner.mutex};
    if (owner.closing || owner.suspended) return;
    auto& status = owner.output;
    for (auto& slot: owner.slots) {
      if (!slot.decoder) continue;
      auto const& state = slot.state;
      if (!state.playing) {
        slot.tick(static_cast<double>(frames) / rate);
        continue;
      }
      auto const channels = state.stream.channels;
      if (!channels || channels > max_decoder_channels) continue;
      if (!slot.pcm) {
        auto const start = pcm_frame(state.stream, slot.playback.seconds);
        if (!slot.decoder->seek(start)) {
          slot.state.playing = false;
          continue;
        }
        slot.pcm = std::make_unique<PcmStream>();
        slot.pcm->reset(state, start);
        ++status.source_starts;
      }
      auto const step  = static_cast<double>(state.stream.sample_rate) * state.frequency_ratio / rate;
      auto const count = slot.pcm->read(*slot.decoder, std::span{source}.first(frames * channels), step);
      if (!count) {
        slot.state.playing = false;
        continue;
      }
      auto const gain = static_cast<float>(owner.snapshot(slot).gain);
      for (std::size_t i{}; i < *count; ++i) {
        auto const offset  = i * channels;
        target[2 * i]     += source[offset] * gain * state.left;
        target[2 * i + 1] += source[offset + (channels > 1 ? 1u : 0u)] * gain * state.right;
      }
      slot.tick(static_cast<double>(*count) / rate, slot.pcm->done());
    }
    for (std::size_t i{}; i < owner.divisions.size(); ++i)
      status.division_gains[i] = static_cast<float>(woo_gain(owner.divisions[i] / 100.));
    limiter.process(target);
    if (owner.muted) ranges::fill(target, 0.f);
    status.frames_played += frames;
    ++status.buffers_submitted;
    ++status.commits;
  }

  static auto request(void* data, SDL_AudioStream* output, int additional, int) -> void {
    auto&          self   = *static_cast<Device*>(data);
    constexpr auto stride = 2 * static_cast<int>(sizeof(float));
    while (additional > 0) {
      auto const frames = ranges::min(static_cast<unsigned>((additional - 1) / stride + 1), block);
      auto const target = std::span{self.stereo}.first(frames * 2);
      self.render(target);
      auto const size = static_cast<int>(target.size_bytes());
      if (!SDL_PutAudioStreamData(output, target.data(), size)) break;
      additional -= size;
    }
  }
};

Mixer::Mixer(audio_output_mode mode, simd::Plan selected, bool mute, std::uint32_t rate, double speed):
  plan{selected},
  muted{mute},
  offline{mode == audio_output_mode::offline_pcm},
  realtime{mode == audio_output_mode::auto_xaudio2},
  requested_rate{rate >= 1000 && rate <= 200000 ? rate : 0},
  tempo{std::isfinite(speed) ? ranges::clamp(speed, .25, 5.) : 1.} {
  output.sample_rate = requested_rate;
  output.mode        = mode;
  if (!realtime) return;
  output.sample_rate    = requested_rate ? requested_rate : 48000;
  device                = std::make_unique<Device>(*this, output.sample_rate);
  output.limiter_active = true;
  if (!device->stream || !SDL_ResumeAudioStreamDevice(device->stream)) {
    io::diagnostic(std::format("SDL audio unavailable: {}\n", SDL_GetError()));
    device.reset();
    output.ready          = false;
    output.mode           = audio_output_mode::silent_virtual_clock;
    output.limiter_active = false;
  }
}

Mixer::~Mixer() { quiesce(); }

auto Mixer::quiesce() -> void {
  std::call_once(stopped, [this] {
    {
      std::lock_guard lock{mutex};
      closing = true;
    }
    device.reset();
  });
}
}  // namespace engine::audio
