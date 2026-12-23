#include <cstdint>
#include <cstdio>
#include <cstdlib>
import std;
import dnc.engine.core.jobs;

namespace {
using namespace engine::jobs;

void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::print(stderr, "jobs test failed at {:d}\n", loc.line());
    std::abort();
  }
}

auto chain(int n) -> AsyncTask<int> {
  if (!n) co_return 0;
  auto const k = co_await chain(n - 1);
  co_return k + 1;
}

auto hop(JobSystem& pool) -> AsyncTask<void> {
  check((co_await pool.on_loading()).has_value());
  check(pool.is_loading_thread() && !pool.is_loading_idle());
  auto const id = std::this_thread::get_id();
  check((co_await pool.on_compute()).has_value());
  check(!pool.is_loading_thread() && id != std::this_thread::get_id());
  int n{};
  pool.parallel_for(19, 2, [&](std::size_t) { ++n; });
  check(n == 19);
  check((co_await pool.on_loading()).has_value());
  check(id == std::this_thread::get_id());
}

auto failure() -> AsyncTask<engine::result<int>> { co_return std::unexpected(engine::error::invalid_stream); }

auto nested(JobSystem& pool) -> AsyncTask<engine::result<int>> {
  co_await hop(pool);
  co_return co_await failure();
}

auto migrated_chain(JobSystem& pool, int n) -> AsyncTask<int> {
  if (n == 0) {
    check((co_await pool.on_compute()).has_value());
    check((co_await pool.on_loading()).has_value());
    co_return 0;
  }
  auto const depth = co_await migrated_chain(pool, n - 1);
  co_return depth + 1;
}

void fifo(JobSystem& jobs) {
  std::atomic<bool> entered{}, release{}, waiter{}, returned{};
  std::size_t       next{};
  check(jobs.post_loading([&] {
    entered = true;
    entered.notify_one();
    release.wait(false);
    ++next;
  }));
  entered.wait(false);
  check(jobs.loading_pending() == 1 && !jobs.is_loading_idle());
  std::jthread waiting([&] {
    waiter = true;
    waiter.notify_one();
    jobs.wait_loading_idle();
    check(next == 1001);
    returned = true;
  });
  waiter.wait(false);
  for (std::size_t i = 1; i <= 1000; ++i)
    check(jobs.post_loading([&, i] {
      check(i == next);
      ++next;
    }));
  check(jobs.loading_pending() == 1001 && !returned);
  release = true;
  release.notify_one();
  waiting.join();
  check(jobs.is_loading_idle() && returned && jobs.telemetry().loading_completed == 1001);
}

void ranges(JobSystem& jobs) {
  for (std::size_t count: {0u, 1u, 13u, 100003u}) {
    std::vector<std::atomic<int>> seen(count);
    jobs.parallel_for(count, 37, [&](std::size_t i) {
      check(i < count);
      ++seen[i];
    });
    for (auto& value: seen) check(value == 1);
  }
  std::barrier     gate(2);
  auto const       owner = std::this_thread::get_id();
  std::atomic<int> foreign{};
  jobs.parallel_for(2, 0, [&](std::size_t) {
    if (owner != std::this_thread::get_id()) ++foreign;
    gate.arrive_and_wait();
  });
  check(foreign == 1);
}

auto switch_compute(JobSystem& pool) -> AsyncTask<engine::status> { co_return co_await pool.on_compute(); }

auto switch_loading(JobSystem& pool) -> AsyncTask<engine::status> { co_return co_await pool.on_loading(); }

void worker_safety() {
  JobSystem jobs;
  check(jobs.start({2}).has_value());
  std::atomic<bool> load_done{};
  check(jobs.post_loading([&] {
    check(jobs.is_loading_thread());
    check(jobs.compute_workers() == 0);
    auto const self = std::this_thread::get_id();
    int        sum{};
    jobs.parallel_for(64, 4, [&](std::size_t i) {
      check(std::this_thread::get_id() == self);
      sum += static_cast<int>(i);
    });
    check(sum == 64 * 63 / 2);
    // Calling wait_loading_idle from the loading worker must not self-deadlock.
    jobs.wait_loading_idle();
    load_done.store(true, std::memory_order_release);
    load_done.notify_one();
  }));
  load_done.wait(false, std::memory_order_acquire);

  std::atomic<bool> entered{}, release{}, compute_done{};
  check(jobs.post_loading([&] {
    entered.store(true, std::memory_order_release);
    entered.notify_one();
    release.wait(false, std::memory_order_acquire);
  }));
  entered.wait(false, std::memory_order_acquire);

  check(jobs.post_compute([&] {
    check(!jobs.is_loading_thread());
    check(jobs.compute_workers() == 0);
    auto const self = std::this_thread::get_id();
    int        sum{};
    jobs.parallel_for(64, 4, [&](std::size_t i) {
      check(std::this_thread::get_id() == self);
      sum += static_cast<int>(i);
    });
    check(sum == 64 * 63 / 2);
    // Compute worker can wait for loading idle once loading is released.
    release.store(true, std::memory_order_release);
    release.notify_one();
    jobs.wait_loading_idle();
    check(jobs.is_loading_idle());
    compute_done.store(true, std::memory_order_release);
    compute_done.notify_one();
  }));
  compute_done.wait(false, std::memory_order_acquire);

  {
    JobSystem local;
    check(local.start({2}).has_value());
    std::atomic<bool> stopped{};
    check(local.post_compute([&] {
      local.stop();
      check(local.compute_workers() == 0);
      stopped.store(true, std::memory_order_release);
      stopped.notify_one();
    }));
    stopped.wait(false, std::memory_order_acquire);
    local.stop();
    check(sync_wait(switch_compute(local)) == std::unexpected(engine::error::platform_unavailable));
    check(sync_wait(switch_loading(local)) == std::unexpected(engine::error::platform_unavailable));
  }
}
}  // namespace

void check_file_loading();

int main() {
  check_file_loading();
  std::setbuf(stdout, nullptr);
  JobSystem pool;
  check(!pool.post_loading([] {}) && pool.is_loading_idle());
  check(pool.start().has_value() && !pool.start());
  auto const t = pool.telemetry();
  std::print(
    "logical_cores={:d} performance_cores={:d} efficiency_classes={:d} compute_workers={:d} qos_applied={:d} "
    "pcore_bias_applied={:d}\n",
    t.logical_cores,
    t.performance_cores,
    t.efficiency_classes,
    t.compute_workers,
    t.qos_applied,
    t.pcore_bias_applied
  );
  check(t.logical_cores >= t.performance_cores && t.performance_cores && t.efficiency_classes && t.compute_workers);
  check(t.efficiency_classes > 1 || !t.pcore_bias_applied);
  fifo(pool);
  ranges(pool);
  for (int i = 0; i < 100; ++i) {
    auto r = sync_wait(nested(pool));
    check(!r && r.error() == engine::error::invalid_stream);
  }
  pool.wait_loading_idle();
  auto const stats = pool.telemetry();
  std::print(
    "loading_completed={:d} compute_completed={:d} loading_pending={:d}\n",
    stats.loading_completed,
    stats.compute_completed,
    stats.loading_pending
  );
  check(stats.loading_completed == 1201 && stats.compute_completed >= 100 && !stats.loading_pending);
  check(sync_wait(migrated_chain(pool, 50000)) == 50000);
  pool.stop();
  for (int i = 0; i < 8; ++i) {
    check(pool.start({2}).has_value());
    int n{};
    for (int j = 0; j < 100; ++j) check(pool.post_loading([&] { ++n; }));
    pool.stop();
    check(n == 100 && pool.is_loading_idle() && !pool.telemetry().compute_workers);
  }
  std::atomic<int> drained{};
  {
    JobSystem other;
    check(other.start({1}).has_value());
    check(other.post_loading([p = std::make_unique<int>(42), &drained] { drained = *p; }));
  }
  check(drained == 42);
  std::puts("FIFO, parallel ranges, channel hops, shutdown passed");
  worker_safety();
  std::puts("worker safety and stopped Switch passed");
  check(sync_wait(chain(50000)) == 50000);
  std::puts("symmetric transfer depth=50000 passed");
}
