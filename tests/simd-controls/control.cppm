export module dnc.tests.control;
import std;

export inline constexpr std::size_t n = 4096;

export struct alignas(64) Block {
  std::array<double, n>            x, y, vx, vy, ax, ay, r;
  std::array<unsigned char, n / 4> mask;
};

export void move_batch(Block& b);
export void filter_batch(Block& b);
