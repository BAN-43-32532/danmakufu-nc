module dnc.engine.core.runtime;
import std;
import dnc.engine.platform;

namespace engine::runtime {
namespace {
struct Observed {
  using result_type = std::mt19937::result_type;
  std::mt19937&   source;
  Random::Observe trace{};

  static constexpr auto min() { return std::mt19937::min(); }

  static constexpr auto max() { return std::mt19937::max(); }

  result_type operator()() {
    auto x = source();
    trace(static_cast<std::uint32_t>(x));
    return x;
  }
};

auto sample(auto distribution, std::mt19937& generator, Random::Observe trace) {
  if (!trace) return distribution(generator);
  Observed observed{generator, trace};
  return distribution(observed);
}
}  // namespace

void Random::initialize(std::uint32_t seed) noexcept {
  generator_.seed(seed);
  seed_ = std::bit_cast<int>(seed);
}

void Random::initialize_xoshiro(std::uint32_t seed) noexcept {
  constexpr std::array<std::uint64_t, 4> jump{
    0x180ec6d33cfd0abaULL, 0xd5a61266f0c9392cULL, 0xa9582618e03fc9aaULL, 0x39abdc4529b1661cULL
  };
  seed_ = std::bit_cast<int>(seed);
  states_[0] = seed ^ jump[0];
  for (std::size_t i{1}; i < states_.size(); ++i) {
    auto const previous = states_[i - 1];
    // RandProvider::Initialize adds i to the shift before XOR.
    states_[i] = (0x76e15d3efefdcbbfULL * previous) ^ ((previous >> 37) + i) ^ jump[i];
  }
}

auto Random::next_u64() noexcept -> std::uint64_t {
  auto& [a, b, c, d] = states_;
  auto const result = std::rotl(b * 5ULL, 7) * 9ULL;
  auto const shift = b << 17;
  c ^= a;
  d ^= b;
  b ^= c;
  a ^= d;
  c ^= shift;
  d = std::rotl(d, 45);
  return result;
}

double Random::xoshiro_real() noexcept {
  return static_cast<double>(next_u64()) * (1. / static_cast<double>(std::numeric_limits<std::uint64_t>::max()));
}

double Random::xoshiro_real(double low, double high, Observe trace) noexcept {
  if (low == high) return low;
  auto const word = next_u64();
  if (trace) {
    trace(static_cast<std::uint32_t>(word));
    trace(static_cast<std::uint32_t>(word >> 32));
  }
  double const unit = static_cast<double>(word) * (1. / static_cast<double>(std::numeric_limits<std::uint64_t>::max()));
  return low + unit * (high - low);
}

int Random::reseed(Observe trace) {
  auto value = integer(0, std::numeric_limits<int>::max(), trace);
  initialize(value);
  return value;
}

int Random::integer(int low, int high, Observe trace) {
  if (high < low) std::swap(low, high);
  return sample(std::uniform_int_distribution<int>(low, high), generator_, trace);
}

std::int64_t Random::integer64(std::int64_t low, std::int64_t high, Observe trace) {
  if (high < low) std::swap(low, high);
  return sample(std::uniform_int_distribution<std::int64_t>(low, high), generator_, trace);
}

auto Random::ph3_int(int low, int high, Observe trace) -> int {
  return static_cast<int>(ph3_real(low, high, trace));
}

auto Random::ph3_int64(std::int64_t low, std::int64_t high, Observe trace) -> std::int64_t {
  if (low == high) return low;
  auto const draw = ph3_real(static_cast<double>(low), static_cast<double>(high), trace);
  if (draw >= 0x1p63) return std::numeric_limits<std::int64_t>::max();
  return std::clamp(static_cast<std::int64_t>(draw), std::min(low, high), std::max(low, high));
}

auto Random::ph3_real(double low, double high, Observe trace) -> double {
  if (!std::isfinite(low) || !std::isfinite(high)) return 0;
  if (low == high) return low;
  if (high < low) std::swap(low, high);
  // ph3 takes one MT word per nonconstant range and includes both endpoints.
  auto const word{generator_()};
  if (trace) trace(word);
  constexpr double scale{1.0 / 4294967295.0};
  auto const unit{word * scale};
  if (!std::isfinite(high - low)) return std::lerp(low, high, unit);
  return unit * (high - low) + low;
}

double Random::real(double low, double high, Observe trace) {
  if (low == high) return low;
  if (!std::isfinite(low) || !std::isfinite(high)) return 0;
  if (!std::isfinite(high - low))
    return std::lerp(low, high, sample(std::uniform_real_distribution<double>(0, 1), generator_, trace));
  if (high < low) return sample(std::uniform_real_distribution<double>(0, 1), generator_, trace) * (high - low) + low;
  return sample(std::uniform_real_distribution<double>(low, high), generator_, trace);
}

void FrameStats::sample(std::int64_t now, bool presented, unsigned steps) noexcept {
  work += steps;
  if (presented) ++renders;
  if (now < epoch) {
    epoch = now;
    return;
  }
  auto elapsed = static_cast<std::uint64_t>(now) - static_cast<std::uint64_t>(epoch);
  if (elapsed < 1'000'000'000) return;
  double seconds = static_cast<double>(elapsed) / 1e9;
  work_fps       = static_cast<float>(static_cast<double>(work) / seconds);
  render_fps     = static_cast<float>(static_cast<double>(renders) / seconds);
  epoch          = now;
  work = renders = 0;
}

auto FrameControl::pacer() -> platform::FramePacer& {
  if (!clock_) {
    local_      = std::make_unique<platform::FramePacer>();
    clock_      = local_.get();
    stats.epoch = clock_->now_ns();
  }
  return *clock_;
}

void FrameControl::bind(platform::FramePacer* clock) {
  clock_      = clock;
  stats.epoch = pacer().now_ns();
}

bool FrameControl::begin(int limit, double display_hz) {
  queried_ = false;
  due_     = true;
  platform::Pacing config;
  config.tick_hz     = effective_logic_hz();
  config.pseudo_slow = static_cast<double>(std::max(1, limit)) / std::max(1, fps);
  config.fast_hz     = fast_hz();
  config.high_refresh = high_refresh;
  config.display_hz   = display_hz;
  config.fast_mode   = fast;
  config.uncapped    = !timer && rate == 0;
  if (!pacer().configure(config)) {
    platform::Pacing fallback;
    fallback.fast_mode = fast;
    fallback.uncapped  = config.uncapped;
    if (!pacer().configure(fallback)) return false;
  }
  pacer().begin_frame();
  return true;
}

bool FrameControl::present_due(double hz, bool rendered) {
  queried_ = true;
  due_     = pacer().present_due(hz, rendered);
  return due_;
}

void FrameControl::reset() {
  deadline_ = 0;
  pacer().reset_deadline();
}

void FrameControl::resume() {
  reset();
  reset_skip();
  automatic = 0;
  critical = true;
  resume_guard = 4;
  stats = {.epoch = pacer().now_ns()};
}

void FrameControl::wait(std::function_ref<bool(std::uint64_t)> step) {
  constexpr std::int64_t reserve = 2'000'000;
  if (automatic > 0 || deadline_ <= reserve) return;
  auto& clock = pacer();
  clock.run_slack_maintenance(deadline_, reserve, [&] {
    auto now = std::max<std::int64_t>(0, clock.now_ns());
    return step(static_cast<std::uint64_t>(std::max<std::int64_t>(0, deadline_ - reserve - now)));
  });
}

void
FrameControl::end(std::int64_t stamp, bool sync, bool presented, bool skip_frame, std::function_ref<void()> advance, unsigned steps) {
  bool shown = presented && (queried_ ? due_ : !skip_frame);
  deadline_  = pacer().end_frame(stamp, sync, steps && shown);
  if (steps) {
    advance();
    critical = false;
  }
  stats.sample(pacer().now_ns(), shown, steps);
}

bool FrameControl::skip() const noexcept {
  auto interval = fast ? 10u : static_cast<unsigned>(std::max(0, rate));
  return !critical && interval != 0 && skipped_ % (interval + 1) != 0;
}

void FrameControl::advance_fixed() noexcept {
  if (resume_guard) --resume_guard;
  auto interval = fast ? 10u : static_cast<unsigned>(std::max(0, rate));
  skipped_      = (skipped_ + 1) % (interval + 1);
}

void FrameControl::advance_auto(std::int64_t work, std::int64_t period) noexcept {
  if (resume_guard || critical) {
    if (resume_guard) --resume_guard;
    automatic = 0;
  }
  else if (automatic > 0) --automatic;
  else automatic = period > 0 ? static_cast<int>(std::clamp<std::int64_t>(work / period, 0, 20)) : 0;
}

void FrameControl::advance_auto() {
  auto const logic_period = std::llround(1e9 / (fast ? fast_hz() : effective_logic_hz()));
  advance_auto(pacer().last_work_ns(), std::max<std::int64_t>(logic_period, pacer().period_ns()));
}
}  // namespace engine::runtime
