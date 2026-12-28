export module dnc.engine.core.runtime;
import std;
import dnc.engine.platform;

export namespace engine::runtime {
class Random {
  std::mt19937 generator_;
  int          seed_{};
  std::array<std::uint64_t, 4> states_{};

 public:
  explicit Random(std::uint32_t initial): generator_(initial), seed_(std::bit_cast<int>(initial)) {}

  using Observe = void (*)(std::uint32_t);
  void                 initialize(std::uint32_t seed) noexcept;

  void initialize_xoshiro(std::uint32_t seed) noexcept;
  [[nodiscard]] auto next_u64() noexcept -> std::uint64_t;
  [[nodiscard]] double xoshiro_real() noexcept;
  [[nodiscard]] double xoshiro_real(double low, double high, Observe trace = nullptr) noexcept;

  [[nodiscard]] int seed() const noexcept { return seed_; }

  [[nodiscard]] int          reseed(Observe trace = nullptr);
  [[nodiscard]] int          integer(int low = 0, int high = std::numeric_limits<int>::max(), Observe trace = nullptr);
  [[nodiscard]] std::int64_t integer64(
    std::int64_t low   = 0,
    std::int64_t high  = std::numeric_limits<std::int64_t>::max(),
    Observe      trace = nullptr
  );
  [[nodiscard]] auto ph3_int(int low, int high, Observe trace = nullptr) -> int;
  [[nodiscard]] auto ph3_int64(std::int64_t low, std::int64_t high, Observe trace = nullptr) -> std::int64_t;
  [[nodiscard]] auto ph3_real(double low, double high, Observe trace = nullptr) -> double;
  [[nodiscard]] double real(double low = 0, double high = 3.402822e+38, Observe trace = nullptr);
};

struct FrameStats {
  std::int64_t  epoch{};
  std::uint64_t work{}, renders{};
  float         work_fps{60}, render_fps{60};
  void          sample(std::int64_t now, bool presented, unsigned steps = 1) noexcept;
};

class FrameControl {
  std::unique_ptr<platform::FramePacer> local_;
  platform::FramePacer*                 clock_{};
  std::int64_t                          deadline_{};
  std::uint32_t                         skipped_{};
  bool                                  due_{true}, queried_{};
  auto                                  pacer() -> platform::FramePacer&;

 public:
  FrameStats         stats;
  unsigned           resume_guard{};
  int                base_fps{60}, speed_percent{100}, skip_rate{20};
  bool               high_refresh{true}, sx_skip{};
  [[nodiscard]] auto effective_logic_hz() const noexcept -> double {
    return static_cast<double>(base_fps) * speed_percent / 100.;
  }

  [[nodiscard]] auto fast_hz() const noexcept -> double { return effective_logic_hz() * std::max(1, skip_rate); }
  int                fps{60}, rate{}, automatic{};
  bool               critical{true}, fast{}, timer{true};
  void               bind(platform::FramePacer* clock);
  [[nodiscard]] bool begin(int limit, double display_hz = 0);
  [[nodiscard]] bool present_due(double hz, bool rendered);
  void               end(std::int64_t stamp, bool sync, bool presented, bool skip, std::function_ref<void()> advance, unsigned steps = 1);
  void               wait(std::function_ref<bool(std::uint64_t)> step);
  void               reset();
  void               resume();

  [[nodiscard]] auto skip_interval() const noexcept -> unsigned {
    return static_cast<unsigned>(fast ? (sx_skip ? std::max(1, skip_rate) : 10) : std::max(0, rate));
  }
  void               advance_fixed() noexcept;
  void               advance_auto(std::int64_t work, std::int64_t period) noexcept;
  void               advance_auto();

  void reset_skip() noexcept { skipped_ = 0; }

  [[nodiscard]] bool skip() const noexcept;
};

template<class Weak>
class SlowObservers {
  std::vector<Weak> observers_;

 public:
  void add(Weak value) { observers_.emplace_back(value); }

  void remove(auto matches) {
    auto it = std::ranges::find_if(observers_, matches);
    if (it != observers_.end()) observers_.erase(it);
  }

  [[nodiscard]] int limit(int initial, auto query) {
    std::erase_if(observers_, [&](auto& item) {
      auto fps = query(item);
      if (fps) initial = std::min(initial, *fps);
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
      task == Task{}
      || std::ranges::find(tasks_, task) != tasks_.end()
      || next_ > std::numeric_limits<std::int64_t>::max()
    )
      return {};
    tasks_.emplace_back(task);
    return static_cast<std::int64_t>(next_++);
  }

  [[nodiscard]] Task find(auto matches) const {
    for (auto const& task: tasks_)
      if (task != Task{} && matches(task)) return task;
    return {};
  }

  void remove(auto matches, auto belongs, bool first = false) {
    for (auto& task: tasks_)
      if (task != Task{} && matches(task)) {
        each({}, [&](auto& f) {
          if (belongs(f, task)) f = Function{};
        });
        task = Task{};
        if (first) break;
      }
  }

  void clear(bool divisions) {
    ++epoch_;
    tasks_.clear();
    if (divisions) groups_.clear();
    else
      for (auto& group: groups_ | std::views::values) group.clear();
  }

  [[nodiscard]] bool create(int division, int count) {
    return count >= 0 && groups_.try_emplace(division, static_cast<std::size_t>(count)).second;
  }

  [[nodiscard]] bool contains(int division) const { return groups_.contains(division); }

  struct Slot {
    int division{}, priority{};
  };

  [[nodiscard]] bool enqueue(Slot slot, Function fn) {
    auto [division, priority] = slot;
    auto it                   = groups_.find(division);
    if (it == groups_.end() || priority < 0 || std::cmp_greater_equal(priority, it->second.size()) || fn == Function{})
      return false;
    it->second[priority].emplace_back(fn);
    return true;
  }

  void each(std::optional<int> division, auto action) {
    for (auto& [id, group]: groups_)
      if (!division || *division == id)
        for (auto& level: group)
          for (auto& f: level)
            if (f != Function{}) action(f);
  }

  void run(int division, auto invoke, auto tick) {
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
      for (auto& levels: groups_ | std::views::values)
        for (auto& level: levels) std::erase(level, Function{});
    }
  }
};
}  // namespace engine::runtime
