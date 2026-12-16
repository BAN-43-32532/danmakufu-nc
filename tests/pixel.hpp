#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

struct PixelComparison {
  std::vector<std::vector<std::uint8_t>> frames;
  std::size_t                            index{}, channels{};
  int                                    maximum{};
  bool                                   comparing{};

  auto record(std::vector<std::uint8_t> const& image) -> void {
    if (!comparing) {
      frames.push_back(image);
      return;
    }
    if (index >= frames.size() || image.size() != frames[index].size()) std::abort();
    auto const& expected = frames[index++];
    for (std::size_t i = 0; i < image.size(); ++i)
      maximum = std::max(maximum, std::abs(int(image[i]) - int(expected[i])));
    channels += image.size();
  }

  auto exact() const -> bool {
    std::printf("WARP d3d12 vs d3d11 readbacks=%zu channels=%zu max_diff=%d LSB\n", index, channels, maximum);
    return channels && index == frames.size() && maximum == 0;
  }
};
