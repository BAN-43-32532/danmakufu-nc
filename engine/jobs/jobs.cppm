module;
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
export module dnh.engine.jobs;
export import dnh.engine.core.types;

export namespace engine::jobs {
namespace detail {
struct Completion {
  std::mutex              mutex;
  std::condition_variable changed;
  std::size_t             remaining{1};

  auto finish() noexcept -> void {
    std::lock_guard const lock(mutex);
    if (!--remaining) changed.notify_one();
  }

  auto wait() -> void {
    std::unique_lock lock(mutex);
    changed.wait(lock, [this] { return remaining == 0; });
  }
};

template<class T>
struct Result {
  std::optional<T> value;

  auto return_value(T result) -> void { value.emplace(std::move(result)); }

  auto take() -> T { return std::move(*value); }
};

template<>
struct Result<void> {
  auto return_void() const noexcept -> void {}

  auto take() const noexcept -> void {}
};

// GCC can emit ordinary calls for symmetric transfer under instrumentation.
// After a bounded run, return to this activation's loop on the same thread.
// Each worker installs a fresh driver before resuming a migrated chain.
struct Driver {
  std::coroutine_handle<> next{};
  unsigned                hops{};

  [[nodiscard]] auto transfer(std::coroutine_handle<> target) noexcept -> std::coroutine_handle<> {
    if (++hops < 64) return target;
    hops = 0;
    next = target;
    return std::noop_coroutine();
  }
};

struct Resume {
  std::coroutine_handle<> handle;
  Driver**                active{};

  auto run() const -> void {
    Driver driver;
    if (active) *active = &driver;
    driver.next = handle;
    while (driver.next) std::exchange(driver.next, {}).resume();
  }
};

struct Final {
  [[nodiscard]] auto await_ready() const noexcept -> bool { return false; }

  template<class Promise>
  [[nodiscard]] auto await_suspend(std::coroutine_handle<Promise> h) const noexcept -> std::coroutine_handle<> {
    auto const next = h.promise().continuation;
    // Once notified, the waiting owner may destroy this frame.
    if (auto* completion = h.promise().completion) completion->finish();
    else if (auto** slot = h.promise().active) return (*slot)->transfer(next);
    return next;
  }

  auto await_resume() const noexcept -> void {}
};

// One-shot jobs own their captures through the end of resume(). A failed
// enqueue leaves ownership here, so a rejected event cannot leak its source.
struct Dispatch {
  struct promise_type {
    auto get_return_object() noexcept -> Dispatch {
      return Dispatch{std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    auto initial_suspend() const noexcept -> std::suspend_always { return {}; }

    auto final_suspend() const noexcept -> std::suspend_never { return {}; }

    auto return_void() const noexcept -> void {}

    [[noreturn]] auto unhandled_exception() const noexcept -> void { std::abort(); }
  };

  std::coroutine_handle<> handle;

  explicit Dispatch(std::coroutine_handle<> h) noexcept: handle(h) {}

  Dispatch(Dispatch const&)                    = delete;
  auto operator=(Dispatch const&) -> Dispatch& = delete;

  ~Dispatch() {
    if (handle) handle.destroy();
  }
};

template<class F>
auto dispatch(F fn) -> Dispatch {
  fn();
  co_return;
}
}  // namespace detail

template<class T = void>
class [[nodiscard]] AsyncTask {
 public:
  struct promise_type: detail::Result<T> {
    detail::Driver**        active{};
    std::coroutine_handle<> continuation = std::noop_coroutine();
    detail::Completion*     completion{};

    auto get_return_object() noexcept -> AsyncTask { return AsyncTask{Handle::from_promise(*this)}; }

    auto initial_suspend() const noexcept -> std::suspend_always { return {}; }

    auto final_suspend() const noexcept -> detail::Final { return {}; }

    [[noreturn]] auto unhandled_exception() const noexcept -> void { std::abort(); }
  };

  using Handle = std::coroutine_handle<promise_type>;

  AsyncTask(AsyncTask const&)                    = delete;
  auto operator=(AsyncTask const&) -> AsyncTask& = delete;

  AsyncTask(AsyncTask&& other) noexcept: handle_(std::exchange(other.handle_, {})) {}

  auto operator=(AsyncTask&& other) noexcept -> AsyncTask& {
    if (this != &other) {
      if (handle_) handle_.destroy();
      handle_ = std::exchange(other.handle_, {});
    }
    return *this;
  }

  ~AsyncTask() {
    if (handle_) handle_.destroy();
  }

  // Awaiting a temporary extends its lifetime until the await expression completes.
  [[nodiscard]] auto await_ready() const noexcept -> bool { return false; }

  template<class Parent>
  [[nodiscard]] auto await_suspend(std::coroutine_handle<Parent> parent) noexcept -> std::coroutine_handle<> {
    auto& child        = handle_.promise();
    child.continuation = parent;
    if constexpr (requires { parent.promise().active; }) {
      child.active = parent.promise().active;
      if (child.active) return (*child.active)->transfer(handle_);
    }
    return handle_;
  }

  auto await_resume() -> T { return handle_.promise().take(); }

  auto sync_wait() && -> T {
    detail::Completion completion;
    handle_.promise().completion = &completion;
    detail::Driver* active{};
    handle_.promise().active = &active;
    detail::Resume{handle_, &active}.run();
    completion.wait();
    return await_resume();
  }

 private:
  explicit AsyncTask(Handle h) noexcept: handle_(h) {}

  Handle handle_;
};

template<class T>
auto sync_wait(AsyncTask<T> task) -> T {
  return std::move(task).sync_wait();
}

struct JobConfig {
  std::uint32_t compute_workers{};
};

struct JobTelemetry {
  std::uint32_t logical_cores{}, performance_cores{}, efficiency_classes{}, compute_workers{};
  bool          qos_applied{}, pcore_bias_applied{};
  std::uint64_t loading_completed{}, compute_completed{}, loading_pending{};
};

struct ThreadPolicy {
  bool qos_applied{}, pcore_bias_applied{};
};

[[nodiscard]] auto apply_performance_qos() -> ThreadPolicy;

class JobSystem {
  enum class Lane : std::uint8_t { loading, compute };
  struct State;
  std::unique_ptr<State> state_;
  [[nodiscard]] auto     enqueue(Lane lane, detail::Resume h) -> bool;
  [[nodiscard]] auto     helpers() const noexcept -> std::size_t;

  [[nodiscard]] auto post(Lane lane, detail::Dispatch job) -> bool {
    if (!enqueue(lane, {job.handle})) return false;
    job.handle = {};
    return true;
  }

 public:
  JobSystem();
  ~JobSystem();
  JobSystem(JobSystem const&)                                  = delete;
  auto               operator=(JobSystem const&) -> JobSystem& = delete;
  [[nodiscard]] auto start(JobConfig config = {}) -> status;
  auto               stop() noexcept -> void;
  [[nodiscard]] auto telemetry() const -> JobTelemetry;

  // Excludes stopped pools and recursive dispatch from our own workers.
  [[nodiscard]] auto compute_workers() const noexcept -> std::size_t { return helpers(); }

  [[nodiscard]] auto loading_pending() const noexcept -> std::uint64_t;

  [[nodiscard]] auto is_loading_idle() const noexcept -> bool { return !loading_pending(); }

  [[nodiscard]] auto is_loading_thread() const noexcept -> bool;
  auto               wait_loading_idle() const noexcept -> void;

  struct Switch {
    JobSystem& jobs;
    Lane       lane;

    [[nodiscard]] auto await_ready() const noexcept -> bool { return false; }

    template<class Promise>
    [[nodiscard]] auto await_suspend(std::coroutine_handle<Promise> h) const -> bool {
      if constexpr (requires { h.promise().active; }) return jobs.enqueue(lane, {h, h.promise().active});
      else return jobs.enqueue(lane, {h});
    }

    auto await_resume() const noexcept -> void {}
  };

  [[nodiscard]] auto on_compute() noexcept -> Switch { return {*this, Lane::compute}; }

  [[nodiscard]] auto on_loading() noexcept -> Switch { return {*this, Lane::loading}; }

  template<class F>
  [[nodiscard]] auto post_loading(F&& fn) -> bool {
    return post(Lane::loading, detail::dispatch(std::forward<F>(fn)));
  }

  template<class F>
  auto parallel_for(std::size_t count, std::size_t grain, F&& fn) -> void {
    if (!count) return;
    grain             = std::max(grain, std::size_t{1});
    auto const chunks = 1 + (count - 1) / grain;
    auto const n      = chunks == 1 ? 0 : std::min(chunks - 1, helpers());
    if (!n) {
      for (std::size_t i = 0; i < count; ++i) fn(i);
      return;
    }
    // One ticket per range, at most one coroutine per helper, never one per index.
    std::atomic<std::size_t> next{};
    auto const               run = [&] {
      for (;;) {
        auto const ticket = next.fetch_add(1, std::memory_order_relaxed);
        if (ticket >= chunks) break;
        auto const first = ticket * grain;
        auto const end   = first + std::min(grain, count - first);
        for (auto i = first; i < end; ++i) fn(i);
      }
    };
    detail::Completion done;
    done.remaining = n;
    for (std::size_t i = 0; i < n; ++i)
      if (!post(Lane::compute, detail::dispatch([&] {
        run();
        done.finish();
      })))
        done.finish();
    run();
    done.wait();
  }
};
}  // namespace engine::jobs
