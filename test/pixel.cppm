export module dnc.test.pixel;
import std;

namespace ranges = std::ranges;

export struct PixelComparison {
  std::vector<std::vector<std::uint8_t>> frames;
  std::size_t                            index{}, channels{};
  int                                    maximum{};
  bool                                   comparing{}, vulkan{};
  std::string_view                       label = "targets";
  bool                                   within_tolerance{true};

  auto start_vulkan() -> void {
    index = channels = 0;
    maximum          = 0;
    comparing = vulkan = true;
  }

  auto record(std::vector<std::uint8_t> const& image) -> void {
    if (!comparing) {
      frames.push_back(image);
      return;
    }
    if (index >= frames.size() || image.size() != frames[index].size()) std::terminate();
    auto const& expected = frames[index++];
    int         peak{};
    std::size_t different{}, beyond{};
    for (std::size_t i = 0; i < image.size(); i += 4) {
      int delta{};
      for (unsigned c = 0; c < 4; ++c)
        delta = ranges::max(delta, std::abs(static_cast<int>(image[i + c]) - static_cast<int>(expected[i + c])));
      peak       = ranges::max(peak, delta);
      different += delta != 0;
      beyond    += delta > 1;
    }
    if (vulkan) {
      // Filtered glyph layers accumulate rounding. FXAA takes data-dependent
      // edge branches. Keep these exceptions local to their own readbacks.
      if (label == "lettering") within_tolerance &= peak <= 2 && beyond * 1000 <= image.size() / 4;
      else if (label == "FXAA") within_tolerance &= peak <= 16 && beyond * 50 <= image.size() / 4;
      else within_tolerance &= peak <= 1;
      std::println("vulkan vs d3d12 {} {} max_diff={} LSB pixels={}/{} beyond_one={}",
                   index, label, peak, different, image.size() / 4, beyond);
    }
    maximum   = ranges::max(maximum, peak);
    channels += image.size();
  }

  auto exact() const -> bool {
    std::println("d3d12 vs d3d11 readbacks={} channels={} max_diff={} LSB", index, channels, maximum);
    return channels && index == frames.size() && maximum == 0;
  }
};
