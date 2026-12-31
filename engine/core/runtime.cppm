export module dnc.engine.core.runtime;
import std;
import dnc.engine.core.callback;
import dnc.engine.platform;

namespace chrono = std::chrono;
namespace ranges = std::ranges;
namespace views  = std::views;

export namespace engine::runtime {
class Random {
  std::mt19937                 generator_;
  int                          seed_{};
  std::array<std::uint64_t, 4> states_{};

 public:
  explicit Random(std::uint32_t initial): generator_(initial), seed_(std::bit_cast<int>(initial)) {}

  using Observe = void (*)(std::uint32_t);
  auto                 initialize(std::uint32_t seed) noexcept -> void;

  auto               initialize_xoshiro(std::uint32_t seed) noexcept -> void;
  [[nodiscard]] auto next_u64() noexcept -> std::uint64_t;
  [[nodiscard]] auto xoshiro_real() noexcept -> double;
  [[nodiscard]] auto xoshiro_real(double low, double high, Observe trace = nullptr) noexcept -> double;

  [[nodiscard]] auto seed() const noexcept -> int { return seed_; }

  [[nodiscard]] auto reseed(Observe trace = nullptr) -> int;
  [[nodiscard]] auto integer(int low = 0, int high = std::numeric_limits<int>::max(), Observe trace = nullptr) -> int;
  [[nodiscard]] auto
  integer64(std::int64_t low = 0, std::int64_t high = std::numeric_limits<std::int64_t>::max(), Observe trace = nullptr)
    -> std::int64_t;
  [[nodiscard]] auto ph3_word(Observe trace) -> int;
  [[nodiscard]] auto ph3_int(int low, int high, Observe trace = nullptr) -> int;
  [[nodiscard]] auto ph3_int64(std::int64_t low, std::int64_t high, Observe trace = nullptr) -> std::int64_t;
  [[nodiscard]] auto ph3_real(double low, double high, Observe trace = nullptr) -> double;
  [[nodiscard]] auto real(double low = 0, double high = 3.402822e+38, Observe trace = nullptr) -> double;
};

struct FrameStats {
  using Time = chrono::time_point<chrono::steady_clock, chrono::nanoseconds>;
  std::optional<Time> epoch;
  Time                last{};
  bool                sampled{};
  std::uint64_t       work{}, renders{}, presents{};
  float               work_fps{}, render_fps{}, present_fps{};
  auto                sample(Time now, bool rendered, bool presented, unsigned steps) noexcept -> void;
};

class FrameControl {
  std::unique_ptr<platform::FramePacer> local_;
  platform::FramePacer*                 clock_{};
  chrono::nanoseconds                   deadline_{};
  std::uint32_t                         skipped_{};
  bool                                  due_{true}, queried_{};
  auto                                  pacer() -> platform::FramePacer&;

 public:
  FrameStats stats;
  unsigned   resume_guard{};
  int        base_fps{60}, target_fps{60}, skip_rate{20};
  bool       high_refresh{true}, sx_skip{}, dynamic_frame_delay{true};

  [[nodiscard]] auto effective_logic_hz() const noexcept -> double {
    return static_cast<double>(base_fps) * target_fps / 60.;
  }

  [[nodiscard]] auto fast_hz() const noexcept -> double { return effective_logic_hz() * ranges::max(1, skip_rate); }

  int  fps{60}, rate{}, automatic{};
  bool critical{true}, fast{}, timer{true};
  auto bind(platform::FramePacer* clock) -> void;

  struct Rate {
    int    limit;
    double display_hz{};
  };

  [[nodiscard]] auto begin(Rate requested) -> bool;
  [[nodiscard]] auto present_due(double hz, bool rendered) -> bool;
  auto               end(
    chrono::nanoseconds         stamp,
    bool                        sync,
    bool                        presented,
    bool                        rendered,
    engine::FunctionRef<void()> advance,
    unsigned                    steps = 1
  ) -> void;
  auto wait(engine::FunctionRef<bool(std::uint64_t)> step) -> void;
  auto reset() -> void;
  auto resume() -> void;

  [[nodiscard]] auto skip_interval() const noexcept -> unsigned {
    return static_cast<unsigned>(fast ? (sx_skip ? ranges::max(1, skip_rate) : 10) : ranges::max(0, rate));
  }

  auto advance_fixed() noexcept -> void;
  auto advance_auto(chrono::nanoseconds work, chrono::nanoseconds period) noexcept -> void;
  auto advance_auto() -> void;

  auto reset_skip() noexcept -> void { skipped_ = 0; }

  [[nodiscard]] auto skip() const noexcept -> bool;
};

template<class Weak>
class SlowObservers {
  std::vector<Weak> observers_;

 public:
  auto add(Weak value) -> void { observers_.emplace_back(value); }

  auto remove(auto matches) -> void {
    auto it = ranges::find_if(observers_, matches);
    if (it != observers_.end()) observers_.erase(it);
  }

  [[nodiscard]] auto limit(int initial, auto query) -> int {
    std::erase_if(observers_, [&](auto& item) {
      auto fps = query(item);
      if (fps) initial = ranges::min(initial, *fps);
      return !fps;
    });
    return initial;
  }
};

// Entries remain addressable by index during dispatch. A callback may append to
// the current priority, invalidate a later entry or replace the whole schedule.
template<class Task, class Function>
class TaskQueue {
  using Group = std::vector<std::vector<Function>>;
  std::map<int, Group> groups_;
  std::vector<Task>    tasks_;
  std::uint64_t        next_{}, epoch_{};
  unsigned             depth_{};

 public:
  [[nodiscard]] auto size() const noexcept { return tasks_.size(); }

  [[nodiscard]] auto add(Task task) -> std::optional<std::int64_t> {
    if (
      task == Task{} || ranges::find(tasks_, task) != tasks_.end() || next_ > std::numeric_limits<std::int64_t>::max()
    )
      return {};
    tasks_.emplace_back(task);
    return static_cast<std::int64_t>(next_++);
  }

  [[nodiscard]] auto find(auto matches) const -> Task {
    for (auto const& task: tasks_)
      if (task != Task{} && matches(task)) return task;
    return {};
  }

  auto remove(auto matches, auto belongs, bool first = false) -> void {
    for (auto& task: tasks_)
      if (task != Task{} && matches(task)) {
        each({}, [&](auto& f) {
          if (belongs(f, task)) f = Function{};
        });
        task = Task{};
        if (first) break;
      }
  }

  auto clear(bool divisions) -> void {
    ++epoch_;
    tasks_.clear();
    if (divisions) groups_.clear();
    else
      for (auto& group: groups_ | views::values) group.clear();
  }

  [[nodiscard]] auto create(int division, int count) -> bool {
    return count >= 0 && groups_.try_emplace(division, static_cast<std::size_t>(count)).second;
  }

  [[nodiscard]] auto contains(int division) const -> bool { return groups_.contains(division); }

  struct Slot {
    int division{}, priority{};
  };

  [[nodiscard]] auto enqueue(Slot slot, Function fn) -> bool {
    auto [division, priority] = slot;
    auto it                   = groups_.find(division);
    if (it == groups_.end() || priority < 0 || std::cmp_greater_equal(priority, it->second.size()) || fn == Function{})
      return false;
    it->second[priority].emplace_back(fn);
    return true;
  }

  auto each(std::optional<int> division, auto action) -> void {
    for (auto& [id, group]: groups_)
      if (!division || *division == id)
        for (auto& level: group)
          for (auto& f: level)
            if (f != Function{}) action(f);
  }

  auto run(int division, auto invoke, auto tick) -> void {
    auto it = groups_.find(division);
    if (it == groups_.end()) return;
    auto epoch = epoch_;
    ++depth_;
    auto& group = it->second;
    for (std::size_t p = 0; epoch == epoch_ && p < group.size(); ++p) {
      for (std::size_t i = 0; epoch == epoch_ && i < group[p].size(); ++i) {
        auto f = group[p][i];
        if (f != Function{}) invoke(f);
      }
    }
    each({}, tick);
    if (--depth_ == 0) {
      std::erase(tasks_, Task{});
      for (auto& levels: groups_ | views::values)
        for (auto& level: levels) std::erase(level, Function{});
    }
  }
};
}  // namespace engine::runtime
