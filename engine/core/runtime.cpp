module dnc.engine.core.runtime;
import std;
import dnc.engine.platform.target;
import dnc.engine.core.callback;
import dnc.engine.platform;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace engine::runtime {
namespace {
// Woo replays count every MT word, including rejected samples. Freeze the
// WinLibs 16 mapping rather than inheriting the target standard library's policy.
struct Draw {
  std::mt19937&   source;
  Random::Observe trace{};

  [[nodiscard]] auto word() const -> std::uint32_t {
    auto const value = static_cast<std::uint32_t>(source());
    if (trace) trace(value);
    return value;
  }

  [[nodiscard]] auto bounded(std::uint32_t maximum) const -> std::uint32_t {
    auto const size = maximum + 1u;
    if (!size) return word();
    for (;;) {
      auto const product = std::uint64_t{word()} * size;
      auto const lower   = static_cast<std::uint32_t>(product);
      if (lower >= size || lower >= (0u - size) % size) return static_cast<std::uint32_t>(product >> 32u);
    }
  }

  [[nodiscard]] auto wide(std::uint64_t maximum) const -> std::uint64_t {
    auto const upper = static_cast<std::uint32_t>(maximum >> 32u);
    if (!upper) return bounded(static_cast<std::uint32_t>(maximum));
    for (;;) {
      auto const high  = std::uint64_t{bounded(upper)} << 32u;
      auto const value = high | word();
      if (value <= maximum) return value;
    }
  }

  [[nodiscard]] auto unit() const -> double {
    for (;;) {
      auto const low   = word();
      auto const bits  = (std::uint64_t{word()} << 32u) | low;
      auto const value = static_cast<double>(bits) * 0x1p-64;
      if (value < 1.) return value;
    }
  }
};
}  // namespace

auto Random::initialize(std::uint32_t seed) noexcept -> void {
  generator_.seed(seed);
  seed_ = std::bit_cast<int>(seed);
}

auto Random::initialize_xoshiro(std::uint32_t seed) noexcept -> void {
  constexpr std::array<std::uint64_t, 4> jump{
    0x180ec6d33cfd0abaULL, 0xd5a61266f0c9392cULL, 0xa9582618e03fc9aaULL, 0x39abdc4529b1661cULL
  };
  seed_      = std::bit_cast<int>(seed);
  states_[0] = seed ^ jump[0];
  for (std::size_t i{1}; i < states_.size(); ++i) {
    auto const previous = states_[i - 1];
    // RandProvider::Initialize adds i to the shift before XOR.
    states_[i]          = (0x76e15d3efefdcbbfULL * previous) ^ ((previous >> 37u) + i) ^ jump[i];
  }
}

auto Random::next_u64() noexcept -> std::uint64_t {
  auto& [a, b, c, d] = states_;
  auto const result  = std::rotl(b * 5ULL, 7) * 9ULL;
  auto const shift   = b << 17u;
  c                 ^= a;
  d                 ^= b;
  b                 ^= c;
  a                 ^= d;
  c                 ^= shift;
  d                  = std::rotl(d, 45);
  return result;
}

auto Random::xoshiro_real() noexcept -> double {
  return static_cast<double>(next_u64()) * (1. / static_cast<double>(std::numeric_limits<std::uint64_t>::max()));
}

auto Random::xoshiro_real(double low, double high, Observe trace) noexcept -> double {
  if (low == high) return low;
  auto const word = next_u64();
  if (trace) {
    trace(static_cast<std::uint32_t>(word));
    trace(static_cast<std::uint32_t>(word >> 32u));
  }
  double const unit = static_cast<double>(word) * (1. / static_cast<double>(std::numeric_limits<std::uint64_t>::max()));
  return low + unit * (high - low);
}

auto Random::reseed(Observe trace) -> int {
  auto value = integer(0, std::numeric_limits<int>::max(), trace);
  initialize(static_cast<std::uint32_t>(value));
  return value;
}

auto Random::integer(int low, int high, Observe trace) -> int {
  if (high < low) std::swap(low, high);
  auto const first = static_cast<std::uint32_t>(low);
  auto const range = static_cast<std::uint32_t>(high) - first;
  return std::bit_cast<int>(first + Draw{generator_, trace}.bounded(range));
}

auto Random::integer64(std::int64_t low, std::int64_t high, Observe trace) -> std::int64_t {
  if (high < low) std::swap(low, high);
  auto const first = static_cast<std::uint64_t>(low);
  auto const range = static_cast<std::uint64_t>(high) - first;
  return std::bit_cast<std::int64_t>(first + Draw{generator_, trace}.wide(range));
}

auto Random::ph3_word(Observe trace) -> int {
  auto const word = generator_();
  if (trace) trace(static_cast<std::uint32_t>(word));
  return static_cast<int>(word >> 1u);
}

auto Random::ph3_int(int low, int high, Observe trace) -> int { return static_cast<int>(ph3_real(low, high, trace)); }

auto Random::ph3_int64(std::int64_t low, std::int64_t high, Observe trace) -> std::int64_t {
  if (low == high) return low;
  auto const draw = ph3_real(static_cast<double>(low), static_cast<double>(high), trace);
  if (draw >= 0x1p63) return std::numeric_limits<std::int64_t>::max();
  return ranges::clamp(static_cast<std::int64_t>(draw), ranges::min(low, high), ranges::max(low, high));
}

auto Random::ph3_real(double low, double high, Observe trace) -> double {
  if (!std::isfinite(low) || !std::isfinite(high)) return 0;
  if (low == high) return low;
  if (high < low) std::swap(low, high);
  // ph3 takes one MT word per nonconstant range and includes both endpoints.
  auto const word{generator_()};
  if (trace) trace(static_cast<std::uint32_t>(word));
  constexpr double scale{1.0 / 4294967295.0};
  auto const       unit{static_cast<double>(word) * scale};
  if (!std::isfinite(high - low)) return std::lerp(low, high, unit);
  return unit * (high - low) + low;
}

auto Random::real(double low, double high, Observe trace) -> double {
  if (!std::isfinite(low) || !std::isfinite(high)) return 0;
  auto const unit = Draw{generator_, trace}.unit();
  if (!std::isfinite(high - low)) return std::lerp(low, high, unit);
  return unit * (high - low) + low;
}

auto FrameStats::sample(Time now, bool rendered, bool presented, unsigned steps) noexcept -> void {
  // Sample (epoch, now]. The first callback establishes the origin and contributes no interval.
  if (!epoch || now < last) {
    *this = {};
    epoch = last = now;
    return;
  }
  work                 += steps;
  renders              += rendered;
  presents             += presented;
  auto const elapsed    = now - *epoch;
  auto const gap        = now - last;
  last                  = now;
  // Select the nearest slot to one second, tolerating clock quantization without adding an entire rAF.
  constexpr auto window = chrono::seconds{1};
  auto const     rate   = [elapsed](std::uint64_t count) {
    return static_cast<float>(static_cast<double>(count) / chrono::duration<double>{elapsed}.count());
  };
  if (elapsed <= Time::duration::zero()) return;
  auto const complete = elapsed + gap / 2 >= window;
  if (!complete && sampled) return;
  work_fps    = rate(work);
  render_fps  = rate(renders);
  present_fps = rate(presents);
  if (complete) {
    sampled = true;
    epoch   = now;
    work = renders = presents = 0;
  }
}

auto FrameControl::pacer() -> platform::FramePacer& {
  if (!clock_) {
    local_ = std::make_unique<platform::FramePacer>();
    clock_ = local_.get();
  }
  return *clock_;
}

auto FrameControl::bind(platform::FramePacer* clock) -> void {
  clock_ = clock;
  stats  = {};
}

auto FrameControl::begin(Rate requested) -> bool {
  auto const [limit, display_hz] = requested;
  queried_                       = false;
  due_                           = true;
  platform::Pacing config;
  config.tick_hz      = effective_logic_hz();
  config.pseudo_slow  = static_cast<double>(ranges::max(1, limit)) / ranges::max(1, fps);
  config.fast_hz      = fast_hz();
  config.high_refresh = high_refresh;
  config.frame_delay  = dynamic_frame_delay;
  config.display_hz   = display_hz;
  config.fast_mode    = fast;
  config.uncapped     = !timer && rate == 0;
  if (!pacer().configure(config)) {
    platform::Pacing fallback;
    fallback.fast_mode = fast;
    fallback.uncapped  = config.uncapped;
    if (!pacer().configure(fallback)) return false;
  }
  pacer().begin_frame();
  return true;
}

auto FrameControl::present_due(double hz, bool rendered) -> bool {
  queried_ = true;
  due_     = pacer().present_due(hz, rendered);
  return due_;
}

auto FrameControl::reset() -> void {
  deadline_ = {};
  pacer().reset_deadline();
}

auto FrameControl::resume() -> void {
  reset();
  reset_skip();
  automatic    = 0;
  critical     = true;
  resume_guard = 4;
  stats        = {};
}

auto FrameControl::wait(engine::FunctionRef<bool(std::uint64_t)> step) -> void {
  // The browser schedules the next frame through requestAnimationFrame.
  if constexpr (target::browser) return;
  // Leave the last two milliseconds to the pacer's final wait and wake-up correction.
  constexpr auto reserve = chrono::milliseconds{2};
  if (automatic > 0 || deadline_ <= reserve) return;
  auto& clock = pacer();
  clock.run_slack_maintenance(deadline_.count(), chrono::nanoseconds{reserve}.count(), [&] {
    auto const now = ranges::max(chrono::nanoseconds::zero(), chrono::nanoseconds{clock.now_ns()});
    return step(
      static_cast<std::uint64_t>(ranges::max(chrono::nanoseconds::zero(), deadline_ - reserve - now).count())
    );
  });
}

auto FrameControl::end(
  chrono::nanoseconds         stamp,
  bool                        sync,
  bool                        presented,
  bool                        rendered,
  engine::FunctionRef<void()> advance,
  unsigned                    steps
) -> void {
  bool shown = presented && (!queried_ || due_);
  deadline_  = chrono::nanoseconds{pacer().end_frame(stamp.count(), sync, steps && shown)};
  if (steps) {
    advance();
    critical = false;
  }
  if (!steps && !shown) return;
  stats.sample(FrameStats::Time{chrono::nanoseconds{pacer().now_ns()}}, rendered, shown, steps);
}

auto FrameControl::skip() const noexcept -> bool {
  auto interval = skip_interval();
  return !critical && interval != 0 && skipped_ % (interval + 1) != 0;
}

auto FrameControl::advance_fixed() noexcept -> void {
  if (resume_guard) --resume_guard;
  auto interval = skip_interval();
  skipped_      = (skipped_ + 1) % (interval + 1);
}

auto FrameControl::advance_auto(chrono::nanoseconds work, chrono::nanoseconds period) noexcept -> void {
  if (resume_guard || critical) {
    if (resume_guard) --resume_guard;
    automatic = 0;
  } else if (automatic > 0) --automatic;
  else {
    // Bound skip debt to the pacer's 20-step catch-up window.
    constexpr chrono::nanoseconds::rep max_skip = 20;
    automatic = period > chrono::nanoseconds::zero()
                ? static_cast<int>(ranges::clamp(work / period, decltype(work / period){0}, max_skip))
                : 0;
  }
}

auto FrameControl::advance_auto() -> void {
  auto const hz           = fast ? fast_hz() : effective_logic_hz();
  auto const logic_period = chrono::round<chrono::nanoseconds>(chrono::duration<double>{1. / hz});
  advance_auto(
    chrono::nanoseconds{pacer().last_work_ns()}, ranges::max(logic_period, chrono::nanoseconds{pacer().period_ns()})
  );
}
}  // namespace engine::runtime
