module;
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <mutex>
#include <set>
#include <utility>
#include <vector>
#include <windows.h>
module dnh.engine.jobs;

namespace engine::jobs {
namespace {
struct Topology {
  std::uint32_t      logical{}, performance{}, classes{};
  std::vector<ULONG> preferred;
};

[[nodiscard]] auto topology() -> Topology {
  Topology result;
  ULONG    bytes{};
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
      ++result.logical;
      if (classes.empty() || cpu.EfficiencyClass > *classes.rbegin()) {
        cores.clear();
        result.preferred.clear();
      }
      classes.insert(cpu.EfficiencyClass);
      if (cpu.EfficiencyClass == *classes.rbegin()) {
        cores.insert(static_cast<DWORD>(cpu.Group) * 256u + cpu.CoreIndex);
        result.preferred.push_back(cpu.Id);
      }
    }
    result.performance = static_cast<std::uint32_t>(cores.size());
    result.classes     = static_cast<std::uint32_t>(classes.size());
    if (result.classes < 2) result.preferred.clear();
  }
  if (!result.logical) {
    result.logical     = std::max(1UL, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    result.performance = result.logical;
    result.classes     = 1;
  }
  return result;
}

[[nodiscard]] auto apply(Topology const& cpu) noexcept -> ThreadPolicy {
  THREAD_POWER_THROTTLING_STATE policy{
    THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED, 0
  };
  auto const current = GetCurrentThread();
  return {
    SetThreadInformation(current, ThreadPowerThrottling, &policy, sizeof(policy)) != 0,
    !cpu.preferred.empty()
      && SetThreadSelectedCpuSets(current, cpu.preferred.data(), static_cast<ULONG>(cpu.preferred.size())) != 0
  };
}
}  // namespace

auto apply_performance_qos() -> ThreadPolicy { return apply(topology()); }

struct JobSystem::State {
  struct Worker {
    State* owner{};
    Lane   lane{};
    HANDLE handle{};
    DWORD  id{};
  };

  struct Queue {
    std::deque<detail::Resume> tasks;
    std::condition_variable    ready;
  };

  std::mutex                 lifecycle, mutex;
  std::condition_variable    initialized;
  std::vector<Worker>        workers;
  Queue                      loading, compute;
  std::atomic<std::uint64_t> pending{};
  std::uint64_t              outstanding{};
  std::uint32_t              started{};
  bool                       accepting{};
  Topology                   cpu;
  JobTelemetry               stats;

  [[nodiscard]] auto queue(Lane lane) noexcept -> Queue& { return lane == Lane::loading ? loading : compute; }

  [[nodiscard]] auto worker() const -> bool {
    auto const id = GetCurrentThreadId();
    return std::ranges::any_of(workers, [id](Worker const& w) { return w.id == id; });
  }

  auto wake_all() noexcept -> void {
    loading.ready.notify_all();
    compute.ready.notify_all();
  }

  static auto WINAPI entry(void* arg) noexcept -> DWORD {
    auto const& w = *static_cast<Worker*>(arg);
    w.owner->consume(w.lane);
    return 0;
  }

  auto consume(Lane lane) -> void {
    auto const       policy = apply(cpu);
    std::unique_lock lock(mutex);
    stats.qos_applied        &= policy.qos_applied;
    stats.pcore_bias_applied &= policy.pcore_bias_applied;
    ++started;
    initialized.notify_one();
    auto& q = queue(lane);
    for (;;) {
      q.ready.wait(lock, [&] { return !q.tasks.empty() || (!accepting && outstanding == 0); });
      if (q.tasks.empty()) break;
      auto h = q.tasks.front();
      q.tasks.pop_front();
      lock.unlock();
      h.run();
      lock.lock();
      if (lane == Lane::loading) {
        ++stats.loading_completed;
        if (pending.fetch_sub(1) == 1) pending.notify_all();
      } else ++stats.compute_completed;
      --outstanding;
      if (!accepting && !outstanding) wake_all();
    }
  }

  // No queue lock is held across callbacks or joins. A running job can
  // still enqueue its next continuation while the owner drains the pool.
  auto join() noexcept -> void {
    for (auto const& w: workers) {
      if (!w.handle) continue;
      WaitForSingleObject(w.handle, INFINITE);
      CloseHandle(w.handle);
    }
    std::lock_guard const lock(mutex);
    workers.clear();
    stats.compute_workers = 0;
  }
};

JobSystem::JobSystem(): state_(std::make_unique<State>()) {}

JobSystem::~JobSystem() { stop(); }

auto JobSystem::start(JobConfig config) -> status {
  auto&                 s = *state_;
  std::lock_guard const lifecycle(s.lifecycle);
  std::unique_lock      lock(s.mutex);
  if (!s.workers.empty()) return std::unexpected(error::invalid_argument);
  s.cpu            = topology();
  auto const count = config.compute_workers ? config.compute_workers : std::clamp(s.cpu.performance - 1u, 1u, 8u);
  if (count > 256) return std::unexpected(error::invalid_argument);
  s.stats     = {s.cpu.logical, s.cpu.performance, s.cpu.classes, count, true, !s.cpu.preferred.empty()};
  s.started   = 0;
  s.accepting = true;
  s.workers.resize(count + 1);
  for (auto& w: s.workers) {
    w.owner  = &s;
    w.lane   = &w == s.workers.data() ? Lane::loading : Lane::compute;
    w.handle = CreateThread(nullptr, 0, &State::entry, &w, 0, &w.id);
    if (!w.handle) {
      s.accepting = false;
      s.wake_all();
      lock.unlock();
      s.join();
      return std::unexpected(error::platform_unavailable);
    }
  }
  s.initialized.wait(lock, [&] { return s.started == s.workers.size(); });
  return {};
}

auto JobSystem::stop() noexcept -> void {
  auto& s = *state_;
  {
    std::lock_guard const lock(s.mutex);
    if (s.worker()) {
      s.accepting = false;
      s.wake_all();
      return;
    }
  }
  std::lock_guard const lifecycle(s.lifecycle);
  {
    std::lock_guard const lock(s.mutex);
    s.accepting = false;
    s.wake_all();
  }
  s.join();
}

auto JobSystem::enqueue(Lane lane, detail::Resume h) -> bool {
  auto&                 s = *state_;
  std::lock_guard const lock(s.mutex);
  if (!s.accepting && !s.worker()) return false;
  auto& queue = s.queue(lane);
  queue.tasks.push_back(h);
  ++s.outstanding;
  if (lane == Lane::loading) ++s.pending;
  queue.ready.notify_one();
  return true;
}

auto JobSystem::helpers() const noexcept -> std::size_t {
  std::lock_guard const lock(state_->mutex);
  return state_->accepting && !state_->worker() ? state_->stats.compute_workers : 0;
}

auto JobSystem::is_loading_thread() const noexcept -> bool {
  std::lock_guard const lock(state_->mutex);
  return !state_->workers.empty() && state_->workers.front().id == GetCurrentThreadId();
}

auto JobSystem::loading_pending() const noexcept -> std::uint64_t { return state_->pending.load(); }

auto JobSystem::wait_loading_idle() const noexcept -> void {
  for (auto n = loading_pending(); n; n = loading_pending()) state_->pending.wait(n);
}

auto JobSystem::telemetry() const -> JobTelemetry {
  std::lock_guard const lock(state_->mutex);
  auto                  stats = state_->stats;
  stats.loading_pending       = loading_pending();
  return stats;
}
}  // namespace engine::jobs
