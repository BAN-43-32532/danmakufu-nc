#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

struct PixelComparison {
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
    if (index >= frames.size() || image.size() != frames[index].size()) std::abort();
    auto const& expected = frames[index++];
    int         peak{};
    std::size_t different{}, beyond{};
    for (std::size_t i = 0; i < image.size(); i += 4) {
      int delta{};
      for (unsigned c = 0; c < 4; ++c) delta = std::max(delta, std::abs(int(image[i + c]) - int(expected[i + c])));
      peak       = std::max(peak, delta);
      different += delta != 0;
      beyond    += delta > 1;
    }
    if (vulkan) {
      // Filtered glyph layers accumulate rounding. FXAA takes data-dependent
      // edge branches. Keep these exceptions local to their own readbacks.
      if (label == "lettering") within_tolerance &= peak <= 2 && beyond * 1000 <= image.size() / 4;
      else if (label == "FXAA") within_tolerance &= peak <= 16 && beyond * 50 <= image.size() / 4;
      else within_tolerance &= peak <= 1;
      std::printf(
        "vulkan vs d3d12 %zu %s max_diff=%d LSB pixels=%zu/%zu beyond_one=%zu\n",
        index,
        label.data(),
        peak,
        different,
        image.size() / 4,
        beyond
      );
      std::fflush(stdout);
    }
    maximum   = std::max(maximum, peak);
    channels += image.size();
  }

  auto exact() const -> bool {
    std::printf("WARP d3d12 vs d3d11 readbacks=%zu channels=%zu max_diff=%d LSB\n", index, channels, maximum);
    return channels && index == frames.size() && maximum == 0;
  }
};
