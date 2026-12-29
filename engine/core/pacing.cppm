export module dnc.engine.core.pacing;
import std;
import dnc.engine.core.type;

export namespace engine::pacing {
// ceil(.99 n) = n - floor(n / 100). A 120-frame window only needs the largest
// two observations, retaining their multiplicity when the maximum is repeated.
using FrameIntervals = std::array<std::int64_t, 120>;

[[nodiscard]] constexpr auto p99(FrameIntervals const& samples, std::size_t count) noexcept -> std::int64_t {
  static_assert(FrameIntervals{}.size() < 200);
  auto const n      = std::ranges::min(count, samples.size());
  auto const window = std::span{samples}.first(n);
  if (n < 100) return n ? std::ranges::max(window) : 0;
  auto high   = std::numeric_limits<std::int64_t>::lowest();
  auto second = high;
  for (auto const value: window) {
    second = std::ranges::max(second, std::ranges::min(high, value));
    high   = std::ranges::max(high, value);
  }
  return second;
}

struct PacingPolicy {
  double      ema_alpha{0.125}, catchup_gain{0.125};
  std::size_t soft_backlog{32}, hard_backlog{4096}, max_age_frames{60};

  [[nodiscard]] constexpr auto valid() const noexcept -> bool {
    return ema_alpha > 0
        && ema_alpha <= 1
        && catchup_gain > 0
        && catchup_gain <= 1
        && soft_backlog < hard_backlog
        && max_age_frames > 0
        && max_age_frames <= 256;
  }
};

struct Plan {
  std::size_t min_steps{}, target_steps{};
  bool        hard_drain{};
};

struct PacingTelemetry {
  std::size_t produced{}, pending{}, waiting_fence{}, cooling{}, debt{}, oldest_age_frames{}, hard_drains{},
    completed{};
  double ewma_step_ns{}, production{};
};

struct RetirementLoad {
  std::size_t produced{}, ready_pending{}, waiting_fence{}, cooling{};
};

class BacklogPacer {
  PacingPolicy    policy_;
  PacingTelemetry stats_;

  // One FIFO cohort per admission frame. Merge expired cohorts into the overdue bucket.
  struct Cohort {
    std::size_t count{}, frame{};
  };

  std::array<Cohort, 257> queue_{};
  std::size_t             head_{}, tail_{}, frame_{}, minimum_{};

  auto discard(std::size_t count) noexcept -> void {
    while (count && head_ != tail_) {
      auto&      cohort = queue_[head_ % queue_.size()];
      auto const n      = std::ranges::min(count, cohort.count);
      count            -= n;
      cohort.count     -= n;
      if (!cohort.count) ++head_;
    }
    stats_.oldest_age_frames = head_ == tail_ ? 0 : frame_ - queue_[head_ % queue_.size()].frame;
  }

  [[nodiscard]] auto quota(double n) const noexcept -> std::size_t {
    return n >= static_cast<double>(stats_.pending) ? stats_.pending : static_cast<std::size_t>(std::ceil(n));
  }

 public:
  auto configure(PacingPolicy policy) noexcept -> status {
    if (!policy.valid()) return std::unexpected(error::invalid_argument);
    policy_ = policy;
    return {};
  }

  auto on_frame_begin(RetirementLoad load) noexcept -> void {
    auto const [produced, ready_pending, waiting_fence, cooling] = load;
    ++frame_;
    auto& s = stats_;
    if (ready_pending < s.pending) discard(s.pending - ready_pending);
    if (ready_pending > s.pending) {
      if (tail_ - head_ == queue_.size()) {
        auto& oldest = queue_[head_++ % queue_.size()];
        auto& next   = queue_[head_ % queue_.size()];
        next.count  += oldest.count;
        next.frame   = oldest.frame;
      }
      queue_[tail_++ % queue_.size()] = {ready_pending - s.pending, frame_};
    }
    discard(0);
    s.produced         = produced;
    s.completed        = 0;
    s.pending          = ready_pending;
    s.waiting_fence    = waiting_fence;
    s.cooling          = cooling;
    s.production       = std::lerp(s.production, static_cast<double>(produced), policy_.ema_alpha);
    // Correct carry-over even below the soft watermark, otherwise a constant stream
    // can preserve the deficit from the first few EWMA samples indefinitely.
    auto const backlog = ready_pending - std::ranges::min(ready_pending, produced);
    auto const excess  = ready_pending - std::ranges::min(ready_pending, policy_.soft_backlog);
    auto const due     = quota(
      std::ranges::max(
        1.0, s.production + policy_.catchup_gain * (static_cast<double>(backlog) + static_cast<double>(excess))
      )
    );
    // Accrue once, even if no slack callback runs. A replan cannot charge the same frame twice.
    s.debt   = due + std::ranges::min(s.debt, ready_pending - due);
    minimum_ = 0;
    if (ready_pending >= policy_.hard_backlog || s.oldest_age_frames >= policy_.max_age_frames) {
      minimum_ = due;
      ++s.hard_drains;
    }
  }

  [[nodiscard]] auto plan_budget(std::uint64_t slack_budget_ns) const noexcept -> Plan {
    auto const& s      = stats_;
    auto const  floor  = minimum_ - std::ranges::min(minimum_, s.completed);
    auto const  fit    = static_cast<double>(slack_budget_ns) / std::ranges::max(1.0, s.ewma_step_ns);
    auto const  target = fit >= static_cast<double>(s.debt) ? s.debt : static_cast<std::size_t>(fit);
    return {floor, std::ranges::max(floor, target), minimum_ != 0};
  }

  auto on_step_done(std::uint64_t step_ns) noexcept -> void {
    auto&      s    = stats_;
    auto const cost = static_cast<double>(std::ranges::max(std::uint64_t{1}, step_ns));
    s.ewma_step_ns  = s.ewma_step_ns > 0 ? std::lerp(s.ewma_step_ns, cost, policy_.ema_alpha) : cost;
    ++s.completed;
    if (s.debt) --s.debt;
    if (s.pending) {
      --s.pending;
      discard(1);
    }
  }

  [[nodiscard]] auto telemetry() const noexcept -> PacingTelemetry { return stats_; }
};
}  // namespace engine::pacing
