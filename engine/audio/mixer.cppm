export module dnc.engine.audio.mixer;
import std;
export import dnc.engine.audio;

export namespace engine::audio {
// DirectSound takes integer hundredths of a dB, truncated after combining the
// player and division levels. Express this step in rate units so the scalar
// and SIMD paths can both apply their existing 33.2 dB curve.
[[nodiscard]] auto direct_sound_rate(double combined) noexcept -> double {
  auto const rate = static_cast<float>(combined);
  if (!(rate > 0.F)) return 0.;
  if (rate >= 1.F) return 1.;
  auto const hundredths = static_cast<int>(33.2F * std::log10(rate) * 100.F);
  if (hundredths <= -10000) return 0.;
  return std::pow(10., static_cast<double>(hundredths) / 3320.);
}

[[nodiscard]] auto pcm_frame(StreamInfo const& stream, double time) noexcept -> std::uint64_t {
  if (!(time > 0.0) || stream.sample_rate == 0) return 0;
  auto const max_frame = static_cast<double>(
    std::ranges::min(stream.frames, static_cast<std::uint64_t>(std::numeric_limits<long long>::max()))
  );
  auto const scaled = time * static_cast<double>(stream.sample_rate);
  if (!(scaled < max_frame)) return stream.frames;
  return std::ranges::min(stream.frames, static_cast<std::uint64_t>(std::llround(scaled)));
}

[[nodiscard]] auto pcm_loop(StreamInfo const& stream, double loop_start, double loop_end) noexcept -> Loop {
  return {pcm_frame(stream, loop_start), pcm_frame(stream, loop_end)};
}

[[nodiscard]] auto pcm_loop(VoiceSnapshot const& state) noexcept -> Loop {
  if (!state.play.loop_enable) return {};
  return pcm_loop(state.stream, state.play.loop_start, state.play.loop_end);
}

// Decoder lookahead is independent of the audible cursor. Keep the analysis grid
// fixed even when the best waveform match lies to either side of its nominal hop.
class PcmStream {
  std::vector<float> input_, tail_, ready_;
  std::size_t        channels_{}, hop_{}, radius_{};
  std::uint64_t      base_{}, synthesized_{}, length_{};
  double             cursor_{}, tempo_{1};
  Loop               loop_{};

  auto append(Decoder& decoder) -> status {
    auto const center = static_cast<std::uint64_t>(std::llround(static_cast<double>(synthesized_) * tempo_));
    auto const first =
      std::ranges::min(center > radius_ ? center - radius_ : 0, length_ > 2 * hop_ ? length_ - 2 * hop_ : 0);
    auto const end  = std::ranges::min(length_, center + radius_ + 2 * hop_);
    auto const drop = std::ranges::min(first - base_, static_cast<std::uint64_t>(input_.size() / channels_));
    input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>(drop * channels_));
    base_         += drop;
    auto const old = input_.size();
    input_.resize(static_cast<std::size_t>(end - base_) * channels_);
    if (input_.size() > old) {
      auto samples = std::span(input_).subspan(old);
      auto count   = decoder.read(samples, loop_);
      if (!count) return std::unexpected(count.error());
      if (*count != samples.size() / channels_) return std::unexpected(error::read_failed);
    }
    auto const available = input_.size() / channels_;
    if (!available) return std::unexpected(error::read_failed);
    auto const  limit = available > 2 * hop_ ? available - 2 * hop_ : 0;
    std::size_t best  = std::ranges::min(static_cast<std::size_t>(center - base_), limit);
    if (!tail_.empty()) {
      // Shared channel alignment preserves the stereo image. Coarse search then
      // refine in single samples, bounding the cost even on high-rate sources.
      double score    = -std::numeric_limits<double>::infinity();
      auto   consider = [&](std::size_t pos) {
        double     dot{}, power{};
        auto const stride = std::ranges::max(std::size_t{1}, hop_ / 64) * channels_;
        for (std::size_t i = 0; i < tail_.size(); i += stride) {
          for (std::size_t c = 0; c < channels_; ++c) {
            auto const x = input_[pos * channels_ + i + c];
            dot         += x * tail_[i + c];
            power       += x * x;
          }
        }
        auto const similarity = dot / std::sqrt(power + 1e-16);
        if (similarity > score) {
          best  = pos;
          score = similarity;
        }
      };
      consider(best);
      auto const step = std::ranges::max(std::size_t{1}, radius_ / 32);
      for (std::size_t i = 0; i <= limit; i += step) consider(i);
      auto const hi = std::ranges::min(limit, best + step);
      for (auto i = best > step ? best - step : 0; i <= hi; ++i) consider(i);
    }
    auto const offset = ready_.size();
    ready_.resize(offset + hop_ * channels_);
    for (std::size_t i = 0; i < hop_ * channels_; ++i) {
      auto const sample  = input_[best * channels_ + i];
      ready_[offset + i] = tail_.empty()
                           ? sample
                           : std::lerp(tail_[i], sample, static_cast<float>(i / channels_) / static_cast<float>(hop_));
    }
    tail_.resize(hop_ * channels_);
    for (std::size_t i = 0; i < tail_.size(); ++i) {
      auto const index = (best + hop_) * channels_ + i;
      tail_[i]         = index < input_.size() ? input_[index] : 0.f;
    }
    synthesized_ += hop_;
    return {};
  }

 public:
  auto reset(VoiceSnapshot const& s, std::uint64_t start) -> void {
    input_.clear();
    tail_.clear();
    ready_.clear();
    base_ = synthesized_ = 0;
    cursor_              = 0;
    channels_            = s.stream.channels;
    loop_                = pcm_loop(s);
    tempo_               = s.tempo;
    length_              = loop_.end ? std::numeric_limits<std::uint64_t>::max() : s.stream.frames - start;
    hop_                 = std::ranges::max(
      std::size_t{1},
      static_cast<std::size_t>(std::ranges::min(static_cast<std::uint64_t>(s.stream.sample_rate / 100), length_ / 4))
    );
    radius_ = hop_ / 2;
  }

  [[nodiscard]] auto done() const noexcept -> bool {
    return !loop_.end && cursor_ * tempo_ >= static_cast<double>(length_) - 1e-7;
  }

  auto read(Decoder& decoder, std::span<float> dest, double step = 1.) -> result<std::size_t> {
    if (tempo_ == 1. && step == 1. && ready_.empty()) {
      auto count = decoder.read(dest, loop_);
      if (count) {
        synthesized_ += *count;
        cursor_      += static_cast<double>(*count);
      }
      return count;
    }
    std::size_t n{};
    while (n < dest.size() / channels_ && !done()) {
      auto const frame = static_cast<std::uint64_t>(cursor_);
      while (synthesized_ <= frame + 1 && static_cast<double>(synthesized_) * tempo_ < static_cast<double>(length_)) {
        std::uint64_t const buffered = ready_.size() / channels_;
        auto const          drop     = std::ranges::min(frame - (synthesized_ - buffered), buffered);
        ready_.erase(ready_.begin(), ready_.begin() + static_cast<std::ptrdiff_t>(drop * channels_));
        if (tempo_ == 1.) {
          auto old = ready_.size();
          ready_.resize(old + hop_ * channels_);
          auto count = decoder.read(std::span(ready_).subspan(old), loop_);
          if (!count) return std::unexpected(count.error());
          if (!*count) return std::unexpected(error::read_failed);
          ready_.resize(old + *count * channels_);
          synthesized_ += *count;
        } else if (auto ok = append(decoder); !ok) return std::unexpected(ok.error());
      }
      auto const i        = ready_.size() - static_cast<std::size_t>(synthesized_ - frame) * channels_;
      auto const next     = i + channels_ < ready_.size() ? i + channels_ : i;
      auto const fraction = static_cast<float>(cursor_ - static_cast<double>(frame));
      for (std::size_t c = 0; c < channels_; ++c)
        dest[n * channels_ + c] = std::lerp(ready_[i + c], ready_[next + c], fraction);
      cursor_ += step;
      ++n;
    }
    return n;
  }
};

struct Mixer {
  // Kahan summation keeps split ticks aligned with end, loop and fade boundaries.
  struct Clock {
    double seconds{};
    double error{};

    auto tick(double dt) -> void {
      auto const delta = dt - error;
      auto const next  = seconds + delta;
      error            = (next - seconds) - delta;
      seconds          = next;
    }
  };

  struct Decode {
    VoiceHandle              handle;
    std::unique_ptr<Decoder> decoder;
  };

  struct Slot {
    std::shared_ptr<Decode>  decoding;
    StaticPcm                resident;
    std::uint32_t            generation{1};
    std::unique_ptr<Decoder> decoder;
    bool                     paused{}, mixing{};

    [[nodiscard]] auto occupied() const noexcept -> bool { return mixing || decoding || decoder != nullptr; }

    std::uint64_t              revision{};
    VoiceSnapshot              state;
    Clock                      playback, fade;
    std::unique_ptr<PcmStream> pcm;
    double                     initial_volume{};

    auto reset_fade() -> void {
      initial_volume = state.volume;
      fade           = {};
    }

    auto release() -> std::unique_ptr<Decoder> {
      ++generation;
      decoding.reset();
      resident.reset();
      mixing = false;
      pcm.reset();
      return std::move(decoder);
    }

    auto tick(double dt_sec, bool drained = false, bool hardware = false) -> std::unique_ptr<Decoder> {
      if (state.fade_rate != 0) {
        fade.tick(hardware ? dt_sec / state.frequency_ratio : dt_sec);
        state.volume = std::ranges::clamp(initial_volume + state.fade_rate * fade.seconds, 0.0, 100.0);
        if (state.fade_delete && state.volume == 0) { return release(); }
      }
      if (!state.playing) return {};
      playback.tick(dt_sec * state.tempo * (hardware ? 1. : state.frequency_ratio));
      auto&       position = playback.seconds;
      auto const& p        = state.play;
      if (p.loop_enable && position >= p.loop_end) {
        position = p.loop_start + std::fmod(position - p.loop_end, p.loop_end - p.loop_start);
        if (!(position < p.loop_end)) position = p.loop_start;
      } else if (!p.loop_enable && (drained || position >= state.stream.duration())) {
        position      = state.stream.duration();
        state.playing = false;
        if (state.auto_delete) return release();
      }
      return {};
    }
  };

  std::vector<Slot>     slots;
  std::array<double, 3> divisions{100, 100, 100};

  std::mutex                        mutex;
  std::condition_variable           wake;
  bool                              pending{}, suspended{};
  bool                              retry_on_play{};
  OutputStatus                      output{};
  std::uint64_t                     revision{};
  simd::Plan const                  plan;
  bool const                        muted;
  bool const                        offline, realtime;
  std::uint32_t const               requested_rate;
  double const                      tempo;
  std::once_flag                    stopped;
  std::condition_variable           changed;
  std::deque<std::weak_ptr<Decode>> queue;
  bool                              closing{};
  std::array<std::jthread, 2>       decoders;
  std::jthread                      worker;  // Joined before slots or mutex are destroyed.

  struct Device;
  std::unique_ptr<Device> device;
  bool                    background_decode{};
  Mixer(audio_output_mode mode, simd::Plan selected, bool mute, std::uint32_t rate, double speed);
  ~Mixer();
  auto quiesce() -> void;
  auto decode() -> void;
  auto mix(std::stop_token const& stop) -> long;
  auto run(std::stop_token const& stop) -> void;

  auto await_voice(VoiceHandle handle, std::unique_lock<std::mutex>& lock) -> Slot* {
    changed.wait(lock, [&] {
      auto const* slot = find(handle);
      return !slot || !slot->decoding;
    });
    return find(handle);
  }

  auto signal() -> void {
    pending = true;
    wake.notify_one();
  }

  auto wait(std::stop_token const& stop) -> void {
    std::unique_lock lock{mutex};
    wake.wait_for(lock, std::chrono::milliseconds(4), [&] { return pending || stop.stop_requested(); });
    pending = false;
  }

  auto snapshot(Slot const& slot, bool raw_rate = false) const -> VoiceSnapshot {
    auto state            = slot.state;
    state.position        = slot.playback.seconds;
    state.division_volume = divisions[std::to_underlying(state.division)];
    auto const rate       = state.volume / 100.0 * state.division_volume / 100.0;
    state.gain            = raw_rate ? rate : woo_gain(direct_sound_rate(rate));
    return state;
  }

  auto advance(double dt) -> void {
    std::vector<std::unique_ptr<Decoder>> released;
    std::lock_guard                       guard{mutex};
    if (suspended) return;
    for (auto& slot: slots)
      if (slot.decoder) {
        slot.pcm.reset();
        if (auto decoder = slot.tick(dt)) released.push_back(std::move(decoder));
      }
  }

  auto find(VoiceHandle handle) -> Slot* {
    if (handle.index >= slots.size()) return nullptr;
    auto& slot = slots[handle.index];
    return slot.occupied() && slot.generation == handle.generation ? &slot : nullptr;
  }
};

// Slot relocation must not throw. Instantiate the special members in the owning
// module before the device implementation imports them (GCC 16).
static_assert(std::is_nothrow_move_constructible_v<Mixer::Slot>);
static_assert(std::is_nothrow_destructible_v<Mixer::Slot>);
}  // namespace engine::audio
