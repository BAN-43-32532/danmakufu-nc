#pragma once
#include <array>
#include <cstddef>
constexpr std::size_t n = 4096;

struct alignas(64) Block {
  std::array<double, n>            x, y, vx, vy, ax, ay, r;
  std::array<unsigned char, n / 4> mask;
};

void move_batch(Block& b);
void filter_batch(Block& b);
