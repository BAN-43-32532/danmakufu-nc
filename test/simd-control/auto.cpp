module dnc.test.control;
import std;

void move_batch(Block& b) {
  for (std::size_t i = 0; i < n; ++i) {
    b.vx[i] += b.ax[i];
    b.vy[i] += b.ay[i];
    b.x[i]  += b.vx[i];
    b.y[i]  += b.vy[i];
  }
}

void filter_batch(Block& b) {
  for (std::size_t i = 0; i < n; i += 4) {
    unsigned mask = 0;
    for (unsigned j = 0; j < 4; ++j) {
      auto x = b.x[i + j] - 192., y = b.y[i + j] - 224., r = b.r[i + j] + 4.;
      mask |= static_cast<unsigned>(x * x + y * y <= r * r) << j;
    }
    b.mask[i / 4] = static_cast<unsigned char>(mask);
  }
}
