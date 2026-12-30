module;
#ifdef _WIN32
#  include <version>
#  include <windows.h>
#endif
module dnc.engine.core.job;
import std;
#ifdef __linux__
import dnc.vendor.clock;
#endif

namespace engine::jobs {
namespace {
struct Topology {
  std::uint32_t              logical{}, performance{}, classes{};
  std::vector<std::uint32_t> preferred;
};

[[nodiscard]] auto topology() -> Topology {
  Topology result;
#ifdef _WIN32
  DWORD_PTR  proc_mask{}, sys_mask{};
  bool const has_affinity = GetProcessAffinityMask(GetCurrentProcess(), &proc_mask, &sys_mask) != 0 && proc_mask != 0;
  std::vector<USHORT> groups;
  if (has_affinity) {
    USHORT group_count{};
    GetProcessGroupAffinity(GetCurrentProcess(), &group_count, nullptr);
    if (group_count > 0) {
      groups.resize(group_count);
      if (!GetProcessGroupAffinity(GetCurrentProcess(), &group_count, groups.data())) groups.clear();
    }
  }
  ULONG bytes{};
  GetSystemCpuSetInformation(nullptr, 0, &bytes, GetCurrentProcess(), 0);
  std::vector<std::byte> storage(bytes);
  if (
    bytes
    && GetSystemCpuSetInformation(
      reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(storage.data()), bytes, &bytes, GetCurrentProcess(), 0
    )
  ) {
    std::set<BYTE>  classes;
    std::set<DWORD> cores;
    for (std::size_t pos = 0; pos + sizeof(SYSTEM_CPU_SET_INFORMATION) <= bytes;) {
      auto const* info = reinterpret_cast<SYSTEM_CPU_SET_INFORMATION const*>(storage.data() + pos);
      if (!info->Size || info->Size > bytes - pos) break;
      pos += info->Size;
      if (info->Type != CpuSetInformation) continue;
      auto const& cpu = info->CpuSet;
      if (cpu.Allocated && !cpu.AllocatedToTargetProcess) continue;
      if (has_affinity) {
        bool const in_group = groups.empty() ? (cpu.Group == 0) : std::ranges::contains(groups, cpu.Group);
        if (!in_group || cpu.LogicalProcessorIndex >= sizeof(DWORD_PTR) * 8) continue;
        if ((proc_mask & (DWORD_PTR{1} << cpu.LogicalProcessorIndex)) == 0) continue;
      }
      ++result.logical;
      if (classes.empty() || cpu.EfficiencyClass > *classes.rbegin()) {
        cores.clear();
        result.preferred.clear();
      }
      classes.insert(cpu.EfficiencyClass);
      if (cpu.EfficiencyClass == *classes.rbegin()) {
        cores.insert(static_cast<DWORD>(cpu.Group) * 256u + cpu.CoreIndex);
        result.preferred.push_back(static_cast<std::uint32_t>(cpu.Id));
      }
    }
    if (result.logical) {
      result.performance = std::ranges::max(1u, static_cast<std::uint32_t>(cores.size()));
      result.classes     = std::ranges::max(1u, static_cast<std::uint32_t>(classes.size()));
      if (result.classes < 2) result.preferred.clear();
    }
  }
  if (!result.logical) {
    auto const active =
      has_affinity ? static_cast<DWORD>(std::popcount(proc_mask)) : GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    result.logical     = std::ranges::max(1u, static_cast<std::uint32_t>(active));
    result.performance = result.logical;
    result.classes     = 1;
  }
#else
  result.logical     = std::ranges::max(1u, std::thread::hardware_concurrency());
  result.performance = result.logical;
  result.classes     = 1;
#endif
  return result;
}

[[nodiscard]] auto apply([[maybe_unused]] Topology const& cpu) noexcept -> ThreadPolicy {
#ifdef _WIN32
  THREAD_POWER_THROTTLING_STATE policy{
    THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED, 0
  };
  auto const current = GetCurrentThread();
  static_assert(sizeof(ULONG) == sizeof(std::uint32_t));
  return {
    SetThreadInformation(current, ThreadPowerThrottling, &policy, sizeof(policy)) != 0,
    !cpu.preferred.empty()
      && SetThreadSelectedCpuSets(
           current, reinterpret_cast<ULONG const*>(cpu.preferred.data()), static_cast<ULONG>(cpu.preferred.size())
         ) != 0
  };
#else
  return {false, false};
#endif
}

thread_local void const* tls_owner{};
thread_local bool        tls_loading{};
}  // namespace

auto apply_performance_qos() -> ThreadPolicy { return apply(topology()); }

struct JobSystem::State {
  struct Ring {
    std::vector<detail::Resume> buf;
    std::size_t                 head{}, len{};

    [[nodiscard]] auto empty() const noexcept -> bool { return len == 0; }

    [[nodiscard]] auto front() const noexcept -> detail::Resume { return buf[head]; }

    auto pop_front() noexcept -> void {
      head = (head + 1) % buf.size();
      --len;
    }

    auto push_back(detail::Resume item) -> void {
      if (len == buf.size()) {
        std::size_t const           cap = buf.empty() ? 64 : buf.size() * 2;
        std::vector<detail::Resume> next(cap);
        for (std::size_t i = 0; i < len; ++i) next[i] = buf[(head + i) % buf.size()];
        buf  = std::move(next);
        head = 0;
      }
      buf[(head + len) % buf.size()] = item;
      ++len;
    }
  };

  struct Queue {
    std::mutex              mutex;
    std::condition_variable ready;
    Ring                    tasks;
  };

  std::mutex                 lifecycle, stats_mutex;
  std::condition_variable    initialized;
  std::vector<std::thread>   workers;
  Queue                      loading, compute;
  std::atomic<std::uint64_t> pending{}, active_jobs{}, loading_completed{}, compute_completed{};
  std::atomic<std::uint32_t> helper_count{};
  std::atomic<bool>          accepting{};
  std::uint32_t              started{};
  Topology                   cpu;
  JobTelemetry               stats;

  [[nodiscard]] auto queue(Lane lane) noexcept -> Queue& { return lane == Lane::loading ? loading : compute; }

  auto wake_all() noexcept -> void {
    { std::lock_guard const lock{loading.mutex}; }
    loading.ready.notify_all();
    { std::lock_guard const lock{compute.mutex}; }
    compute.ready.notify_all();
  }

  auto close() noexcept -> void {
    {
      // Admission and the active count are one transaction on each lane.
      std::scoped_lock const lock{loading.mutex, compute.mutex};
      accepting.store(false, std::memory_order_release);
      helper_count.store(0, std::memory_order_release);
    }
    loading.ready.notify_all();
    compute.ready.notify_all();
  }

  auto consume(Lane lane) -> void {
    tls_owner   = this;
    tls_loading = lane == Lane::loading;
#ifdef __linux__
    system_clock::name_worker(tls_loading);
#endif

    struct Reset {
      ~Reset() {
        tls_owner   = nullptr;
        tls_loading = false;
      }
    } reset_tls;

    auto const policy = apply(cpu);
    {
      std::lock_guard const lock{stats_mutex};
      stats.qos_applied        &= policy.qos_applied;
      stats.pcore_bias_applied &= policy.pcore_bias_applied;
      ++started;
    }
    initialized.notify_one();
    auto& q = queue(lane);
    for (;;) {
      detail::Resume h{};
      {
        std::unique_lock lock{q.mutex};
        q.ready.wait(lock, [&] {
          return !q.tasks.empty()
              || (!accepting.load(std::memory_order_acquire) && active_jobs.load(std::memory_order_acquire) == 0);
        });
        if (q.tasks.empty()) break;
        h = q.tasks.front();
        q.tasks.pop_front();
      }
      h.run();
      if (lane == Lane::loading) {
        loading_completed.fetch_add(1, std::memory_order_relaxed);
        if (pending.fetch_sub(1, std::memory_order_acq_rel) == 1) pending.notify_all();
      } else compute_completed.fetch_add(1, std::memory_order_relaxed);
      if (active_jobs.fetch_sub(1, std::memory_order_acq_rel) == 1 && !accepting.load(std::memory_order_acquire))
        wake_all();
    }
  }

  // No queue lock is held across callbacks or joins. A running job can
  // still enqueue its next continuation while the owner drains the pool.
  auto join() noexcept -> void {
    for (auto& w: workers)
      if (w.joinable()) w.join();
    std::lock_guard const lock{stats_mutex};
    workers.clear();
    stats.compute_workers = 0;
  }
};

JobSystem::JobSystem(): state_(std::make_unique<State>()) {}

JobSystem::~JobSystem() { stop(); }

auto JobSystem::start(JobConfig config) -> status {
  auto&                 s = *state_;
  std::lock_guard const lifecycle{s.lifecycle};
  {
    std::lock_guard const lock{s.stats_mutex};
    if (!s.workers.empty()) return std::unexpected(error::invalid_argument);
  }
  s.cpu            = topology();
  auto const count = config.compute_workers ? config.compute_workers
                   : s.cpu.performance > 1  ? std::ranges::clamp(s.cpu.performance - 1u, 1u, 8u)
                                            : 1u;
  if (count > 256) return std::unexpected(error::invalid_argument);
  {
    std::lock_guard const lock{s.loading.mutex};
    if (s.loading.tasks.buf.size() < 64) s.loading.tasks.buf.resize(64);
  }
  {
    std::lock_guard const lock{s.compute.mutex};
    auto const            slots = std::ranges::max(64uz, static_cast<std::size_t>(count) * 4);
    if (s.compute.tasks.buf.size() < slots) s.compute.tasks.buf.resize(slots);
  }
  s.loading_completed.store(0, std::memory_order_relaxed);
  s.compute_completed.store(0, std::memory_order_relaxed);
  {
    std::lock_guard const lock{s.stats_mutex};
    s.stats   = {s.cpu.logical, s.cpu.performance, s.cpu.classes, count, true, !s.cpu.preferred.empty()};
    s.started = 0;
  }
  s.accepting.store(true, std::memory_order_release);
#ifdef __EMSCRIPTEN__
  // Browser builds run a continuation to completion before yielding to the host.
  s.stats.compute_workers = 0;
  return {};
#endif
  s.helper_count.store(count, std::memory_order_release);
  std::size_t const total = static_cast<std::size_t>(count) + 1;
  s.workers.reserve(total);
  for (std::size_t i = 0; i < total; ++i) {
    Lane const lane = i == 0 ? Lane::loading : Lane::compute;
    s.workers.emplace_back([&s, lane] { s.consume(lane); });
  }
  std::unique_lock lock{s.stats_mutex};
  s.initialized.wait(lock, [&] { return s.started == s.workers.size(); });
  return {};
}

auto JobSystem::stop() noexcept -> void {
  auto& s = *state_;
  if (tls_owner == &s) return s.close();
  std::lock_guard const lifecycle{s.lifecycle};
  s.close();
  s.join();
}

auto JobSystem::enqueue(Lane lane, detail::Resume h) -> bool {
  auto& s = *state_;
#ifdef __EMSCRIPTEN__
  if (!s.accepting.load(std::memory_order_acquire)) return false;
  auto*      previous    = std::exchange(tls_owner, &s);
  auto const was_loading = std::exchange(tls_loading, lane == Lane::loading);
  h.run();
  tls_owner   = previous;
  tls_loading = was_loading;
  if (lane == Lane::loading) ++s.loading_completed;
  else ++s.compute_completed;
  return true;
#endif
  auto& q = s.queue(lane);
  {
    std::lock_guard const lock{q.mutex};
    if (!s.accepting.load(std::memory_order_acquire) && tls_owner != &s) return false;
    s.active_jobs.fetch_add(1, std::memory_order_acq_rel);
    if (lane == Lane::loading) s.pending.fetch_add(1, std::memory_order_relaxed);
    q.tasks.push_back(h);
  }
  q.ready.notify_one();
  return true;
}

auto JobSystem::enqueue_compute(void (*fn)(void*), void* ctx, std::size_t count) -> std::size_t {
  if (!count) return 0;
  auto& s = *state_;
  auto& q = s.compute;
  {
    std::lock_guard const lock{q.mutex};
    if (!s.accepting.load(std::memory_order_acquire)) return 0;
    s.active_jobs.fetch_add(count, std::memory_order_acq_rel);
    detail::Resume const item{{}, nullptr, fn, ctx};
    for (std::size_t i = 0; i < count; ++i) q.tasks.push_back(item);
  }
  if (count == 1) q.ready.notify_one();
  else q.ready.notify_all();
  return count;
}

auto JobSystem::helpers() const noexcept -> std::size_t {
  if (tls_owner == state_.get()) return 0;
  return state_->helper_count.load(std::memory_order_acquire);
}

auto JobSystem::is_loading_thread() const noexcept -> bool { return tls_owner == state_.get() && tls_loading; }

auto JobSystem::loading_pending() const noexcept -> std::uint64_t {
  return state_->pending.load(std::memory_order_acquire);
}

auto JobSystem::wait_loading_idle() const noexcept -> void {
  if (is_loading_thread()) return;
  for (auto n = loading_pending(); n; n = loading_pending()) state_->pending.wait(n);
}

auto JobSystem::telemetry() const -> JobTelemetry {
  std::lock_guard const lock{state_->stats_mutex};
  auto                  stats = state_->stats;
  stats.loading_completed     = state_->loading_completed.load(std::memory_order_relaxed);
  stats.compute_completed     = state_->compute_completed.load(std::memory_order_relaxed);
  stats.loading_pending       = loading_pending();
  return stats;
}
}  // namespace engine::jobs
