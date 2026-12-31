export module dnc.engine.audio.spectrum;
import std;
import dnc.engine.audio;

namespace ranges = std::ranges;

export namespace engine::audio {
// Input is interleaved decoded PCM. Short reads are zero-filled after the last
// complete frame. The transform length is determined by the requested interval.
struct Spectrum {
  std::size_t frames{};
  unsigned    channels{}, bits{};
  bool        zlabel{}, logarithmic{};

  auto analyze(std::span<float const> samples, std::span<double> result) const -> void;
};
}  // namespace engine::audio

namespace engine::audio {
namespace {
using Complex        = std::complex<double>;
constexpr double tau = 2. * std::numbers::pi;

auto radix_two(std::span<Complex> bins, bool inverse) -> void {
  auto const size = bins.size();
  for (std::size_t i{1}, j{}; i < size; ++i) {
    auto bit{size / 2};
    for (; j & bit; bit >>= 1u) j ^= bit;
    j ^= bit;
    if (i < j) ranges::swap(bins[i], bins[j]);
  }
  for (std::size_t width{2}; width <= size; width *= 2) {
    auto const step{std::polar(1., (inverse ? tau : -tau) / static_cast<double>(width))};
    for (std::size_t start{}; start < size; start += width) {
      Complex phase{1.};
      for (auto i{start}; i < start + width / 2; ++i) {
        auto const offset{i + width / 2};
        auto const odd{phase * bins[offset]};
        bins[offset] = bins[i] - odd;
        bins[i]     += odd;
        phase       *= step;
      }
    }
  }
}

// Bluestein's algorithm preserves the original bin spacing when the nearest
// power of two is larger than the requested length (including prime lengths).
auto transform(std::span<Complex> bins) -> void {
  auto const count = bins.size();
  if (std::has_single_bit(count)) return radix_two(bins, false);
  auto const           extent = std::bit_ceil(count * 2 - 1);
  std::vector<Complex> signal(extent), kernel(extent);
  kernel[0] = 1.;
  signal[0] = bins[0];
  for (std::size_t i{1}; i < count; ++i) {
    double const angle = std::numbers::pi * static_cast<double>(i * i % (count * 2)) / static_cast<double>(count);
    auto const   chirp = std::polar(1., angle);
    kernel[i] = kernel[extent - i] = chirp;
    signal[i]                      = bins[i] * std::conj(chirp);
    bins[i]                        = std::conj(chirp);
  }
  radix_two(signal, false);
  radix_two(kernel, false);
  for (std::size_t i{}; i < extent; ++i) signal[i] *= kernel[i];
  radix_two(signal, true);
  double const scale = 1. / static_cast<double>(extent);
  bins[0]            = signal[0] * scale;
  for (std::size_t i{1}; i < count; ++i) bins[i] *= signal[i] * scale;
}

auto sample_value(std::span<float const> frame, unsigned bits) -> double {
  // The original stereo loader reads the first two bytes of each frame.
  // For 16-bit audio both bytes belong to the left channel.
  if (bits == 8) {
    auto const byte = [](float x) { return static_cast<int>(ranges::clamp(x * 128.F + 128.F, 0.F, 255.F)); };
    auto       v    = byte(frame[0]);
    if (frame.size() == 2) v += byte(frame[1]) * 256;
    return static_cast<double>(v > 127 ? v - 256 : v) / 128.;
  }
  if (frame.size() == 1 || bits == 16) return frame[0];
  auto const scale = bits == 24 ? 8388608. : 2147483648.;
  auto const word  = static_cast<std::int64_t>(ranges::clamp(frame[0], -1.F, 1.F) * scale);
  return static_cast<double>(static_cast<std::uint16_t>(word)) / scale;
}
}  // namespace

auto Spectrum::analyze(std::span<float const> samples, std::span<double> result) const -> void {
  if (frames < 4 || frames > max_decoder_sample_rate / 4 || !channels || channels > 2 || samples.size() < channels) {
    ranges::fill(result, 0.);
    return;
  }
  auto const high{std::bit_ceil(frames)}, low{high / 2};
  auto const count = high - frames < frames - low ? frames : low;
  // ph3sx bounds the read by the byte length of the locked buffer. zlabel
  // passes the sample count. Always honor the bounds of the decoded source.
  auto const valid = ranges::min({count, zlabel ? frames : frames / channels, samples.size() / channels});
  std::vector<Complex> bins(count);
  for (std::size_t i{}; i < valid; ++i) {
    auto const phase  = tau * static_cast<double>(i) / static_cast<double>(count - 1);
    auto const sample = sample_value(samples.subspan(i * channels, channels), bits);
    bins[i]           = sample * (.54 * (1. - std::cos(phase)));
  }
  transform(bins);
  auto const last = count / 2 - 1;
  // Shift past DC. The last interpolation endpoint retains its unscaled real part.
  for (std::size_t i{}; i < last; ++i) bins[i] = std::log(std::norm(bins[i + 1]) + 1.);
  for (std::size_t i{}; i < result.size(); ++i) {
    auto pos = static_cast<double>(i) / static_cast<double>(result.size());
    if (logarithmic) pos = 2. * (std::pow(10., 1.69460519893 * pos) - 1.) / 99.;
    pos            *= static_cast<double>(last);
    auto const from = static_cast<std::size_t>(pos);
    auto const to   = ranges::min(from + 1, last);
    auto const f    = pos - static_cast<double>(from);
    auto const a    = bins[from].real();
    result[i]       = a + f * f * (3. - 2. * f) * (bins[to].real() - a);
  }
}
}  // namespace engine::audio
