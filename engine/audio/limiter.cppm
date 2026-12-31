export module dnc.engine.audio.limiter;
import std;

namespace ranges = std::ranges;

export namespace engine::audio {
class PeakLimiterDsp {
  static constexpr float ceiling = 1.0f;
  float                  coefficient, gain{1};

  auto relax(float decay) noexcept -> void {
    if (decay >= 1) return;
    auto const next = 1.0f - (1.0f - gain) * decay;
    gain            = (1.0f - next < 1e-6f || next == gain) ? 1.0f : next;
  }

 public:
  explicit PeakLimiterDsp(std::uint32_t sample_rate = 48000) noexcept:
    coefficient(std::exp(-1.0f / (static_cast<float>(ranges::max(1u, sample_rate)) * 0.060f))) {}

  auto reset() noexcept -> void { gain = 1; }

  auto silence(std::size_t frames) noexcept -> void { relax(std::pow(coefficient, static_cast<float>(frames))); }

  auto process(std::span<float> interleaved, std::size_t channels = 2) noexcept -> void {
    if (!channels || interleaved.size() % channels) return;
    auto const count   = interleaved.size() / channels;
    auto*      samples = interleaved.data();
    for (std::size_t i = 0; i < count; ++i, samples += channels) {
      float      peak{};
      auto const frame = std::span(samples, channels);
      for (auto& sample: frame) {
        if (!std::isfinite(sample)) sample = 0;
        peak = ranges::max(peak, std::abs(sample));
      }
      if (peak > ceiling) gain = ranges::min(gain, ceiling / peak);
      else if (gain < 1) relax(coefficient);
      if (gain < 1)
        for (auto& sample: frame) sample = ranges::clamp(sample * gain, -ceiling, ceiling);
    }
  }
};
}  // namespace engine::audio
