#include <cstdint>
#include <cstdlib>
#include <immintrin.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
import std;
import dnc.engine.platform;
import dnc.engine.graphics;
import dnc.engine.core.math;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
using namespace engine::platform;
using namespace engine::graphics;
constexpr int pulses = 12;
using Device         = Renderer<D3d12Backend>;

auto check(bool ok, std::source_location here = std::source_location::current()) -> void {
  if (!ok) {
    std::print(std::cerr, "latency test failed at {:d}\n", here.line());
    std::terminate();
  }
}

auto inject(
  chrono::nanoseconds         origin,
  chrono::nanoseconds         period,
  std::atomic<bool>&          done,
  std::array<double, pulses>& duration
) -> void {
  FrameClock clock;
  for (int i = 0; i < pulses; ++i) {
    auto const phase = (2 * i + 1) * period / (2 * pulses);
    // Distinct keys only need a push frame and a release frame between pulses.
    clock.sleep_until(origin + (2 + 2 * i) * period + phase);
    SDL_Event e{};
    e.key.scancode  = static_cast<SDL_Scancode>(SDL_SCANCODE_A + i);
    e.type          = SDL_EVENT_KEY_DOWN;
    e.key.down      = true;
    auto const down = clock.now();
    e.key.timestamp = static_cast<Uint64>(down.count());
    check(SDL_PushEvent(&e));
    while (clock.now() - down < chrono::milliseconds{2}) _mm_pause();
    e.type          = SDL_EVENT_KEY_UP;
    e.key.down      = false;
    auto const up   = clock.now();
    e.key.timestamp = static_cast<Uint64>(up.count());
    check(SDL_PushEvent(&e));
    duration[static_cast<std::size_t>(i)] = chrono::duration<double, std::milli>{up - down}.count();
  }
  done = true;
}

struct Sample {
  double median, mean;
};

auto measure(Device& renderer, RenderFrame& frame, bool delayed, bool fixed) -> Sample {
  auto const retired_before = renderer.telemetry().retired_resources;
  FramePacer pacer;
  check(
    static_cast<bool>(
      pacer.configure(
        {.tick_hz = 60, .frame_delay = delayed, .safety_margin = fixed ? chrono::microseconds{1500} : chrono::microseconds{500}}
      )
    )
  );
  if (fixed) {
    // This benchmark measures steady-state latency. The pulse train is shorter
    // than the recovery ramp, which is independently exercised by pacing.cpp.
    for (int i = 0; i < 60; ++i) pacer.record_work(chrono::milliseconds{1});
    check(pacer.dynamic_delay() == (delayed ? pacer.period() - chrono::microseconds{2500} : chrono::nanoseconds::zero()));
  }
  InputState                              state;
  GamepadHub                              hub;
  std::atomic<bool>                       done{};
  std::array<double, pulses>              widths{};
  std::array<chrono::nanoseconds, pulses> down{};
  std::vector<double>                     latencies;
  std::vector<unsigned>                   steps;
  unsigned                                releases = 0;
  auto const                              origin   = pacer.now();
  std::jthread                            producer(inject, origin, pacer.period(), std::ref(done), std::ref(widths));
  auto const                              period = pacer.period();
  FrameClock                              clock;
  if (fixed) clock.sleep_until(origin + pacer.dynamic_delay());
  SDL_Event  event{};
  auto const consume = [&] {
    if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP) return;
    auto const i = event.key.scancode - SDL_SCANCODE_A;
    if (i < 0 || i >= pulses) return;
    if (event.type == SDL_EVENT_KEY_DOWN)
      down[static_cast<std::size_t>(i)] = chrono::nanoseconds{static_cast<std::int64_t>(event.key.timestamp)};
    state.consume(event, hub);
  };
  for (int tick = 0; tick < 180; ++tick) {
    while (SDL_PollEvent(&event)) consume();
    state.commit_frame();
    pacer.begin_frame();
    bool pushed = false;
    for (int i = 0; i < pulses; ++i) {
      auto const key = state.key(static_cast<std::size_t>(SDL_SCANCODE_A + i));
      if (key == key_state::pull) ++releases;
      if (key == key_state::push) pushed = true;
    }
    frame.passes.front().clear.color = pushed ? engine::math::Color{1, 0, 0, 1} : engine::math::Color{0, 0, 0, 1};
    check(
      static_cast<bool>(renderer.submit(frame))
      && static_cast<bool>(renderer.present())
      && static_cast<bool>(renderer.wait_for_frame())
    );
    auto const completed = pacer.now();
    // Quantize measured GPU completion to the next display edge, including missed deadlines.
    auto const end       = fixed ? origin + ((completed - origin) / period + 1) * period : completed;
    auto const deadline  = fixed ? pacer.finish_at(completed, {}, {end - period, period}) : pacer.end_frame();
    // Timestamp the completed offscreen PresentPass. Readback verifies the
    // captured key actually changed GPU output, outside the measured interval.
    if (pushed) {
      for (std::size_t i = 0; i < down.size(); ++i)
        if (state.key(SDL_SCANCODE_A + i) == key_state::push) {
          check(down[i] > chrono::nanoseconds::zero() && down[i] <= end);
          latencies.push_back(chrono::duration<double, std::milli>{end - down[i]}.count());
          down[i] = {};
        }
      std::uint32_t             w{}, h{};
      std::vector<std::uint8_t> pixels;
      check(static_cast<bool>(renderer.readback_rgba(frame.presents.front().destination, w, h, pixels)));
      check(w == 64 && h == 64 && pixels[0] == 255 && pixels[1] == 0 && pixels[2] == 0);
    }

    unsigned n = 0;
    // Match the executor's 1 ms event waits and 2 ms final reserve.
    pacer.run_slack_maintenance(deadline, chrono::milliseconds{2}, [&] {
      ++n;
      if (renderer.drain_retired_step()) return true;
      if (SDL_WaitEventTimeout(&event, 1)) consume();
      return true;
    });
    steps.push_back(n);
    if (done && releases == pulses) break;
  }
  producer.join();
  auto const retired = static_cast<unsigned>(renderer.telemetry().retired_resources - retired_before);
  check(latencies.size() == pulses && releases == pulses);
  ranges::sort(latencies);
  auto const mean  = ranges::fold_left(latencies, 0., std::plus{}) / pulses;
  auto const width = ranges::minmax(widths);
  std::print(
    "frame_delay={:d} 60Hz {} ms min={:.3f} median={:.3f} mean={:.3f} p90={:.3f} max={:.3f} pulses={:d}/12 "
    "releases={:d} "
    "pulse_ms={:.3f}..{:.3f} retired={:d} slack_steps=",
    delayed,
    fixed ? "VBlank model" : "GPU completion",
    latencies.front(),
    (latencies[5] + latencies[6]) * .5,
    mean,
    latencies[10],
    latencies.back(),
    latencies.size(),
    releases,
    width.min,
    width.max,
    retired
  );
  for (auto n: steps) std::print("{:d},", n);
  std::println();
  return {(latencies[5] + latencies[6]) * .5, mean};
}
}  // namespace

auto main() -> int {
  check(SDL_Init(SDL_INIT_EVENTS));
  Device       renderer;
  DeviceConfig config{.width = 64, .height = 64, .prewarm = false};
  if (!renderer.initialize(config)) {
    config.prefer_warp = true;
    check(static_cast<bool>(renderer.initialize(config)));
  }
  std::print("offscreen D3D12 {}\n", renderer.telemetry().adapter_name.c_str());
  auto const target = renderer.create_render_target(64, 64), out = renderer.create_render_target(64, 64);
  check(target && out);
  RenderFrame frame;
  frame.passes.push_back({*target});
  frame.presents.push_back({*target, *out, {}});
  for (bool fixed: {false, true}) {
    Sample early{};
    for (bool delayed: {false, true}) {
      check(
        static_cast<bool>(renderer.submit(frame))
        && static_cast<bool>(renderer.present())
        && static_cast<bool>(renderer.wait_for_frame())
      );
      for (int i = 0; i < 16; ++i) {
        auto const scratch = renderer.create_render_target(8, 8);
        check(scratch && renderer.destroy_render_target(*scratch));
      }
      auto const sample = measure(renderer, frame, delayed, fixed);
      if (!delayed) early = sample;
      else if (fixed) {
        std::print(
          "VBlank model improvement median={:.3f} mean={:.3f} ms\n",
          early.median - sample.median,
          early.mean - sample.mean
        );
        check(sample.median < early.median && sample.mean < early.mean);
      }
    }
  }
  check(
    static_cast<bool>(renderer.destroy_render_target(*out))
    && static_cast<bool>(renderer.destroy_render_target(*target))
  );
  check(static_cast<bool>(renderer.wait_for_frame()));
  while (renderer.drain_retired_step()) {}
  check(!renderer.telemetry().pending_retirements);
  SDL_Quit();
}
