export module dnc.engine.session;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.record;
import dnc.engine.core.type;
export import dnc.engine.core;
export import dnc.engine.session.content;
export import dnc.engine.script.native;
export import dnc.engine.platform;
export import dnc.engine.session.presentation;
export import dnc.engine.graphics.overlay;
export import dnc.engine.sim.world;

export namespace engine::session {
static_assert(
  std::numeric_limits<double>::is_iec559 && sizeof(double) == 8 && std::numeric_limits<double>::digits == 53
);

struct Config {
  bool                         headless{}, mute{};
  simd::Plan                   plan;
  script::Jit                  jit{};
  std::string                  scripts, shaders;
  platform::WindowConfig       window;
  presentation::BackendRequest backend;
  graphics::PresentConfig      present{};
  graphics::sprite_filter      sprite_filter{graphics::sprite_filter::linear};
  int                          logic_fps{}, game_fps{60};
  std::uint32_t                output_sample_rate{};
  bool                         follow_speed{};
};

enum class Step : std::uint8_t {
  empty,
  window,
  logger,
  application,
  files,
  timing,
  graphics,
  textures,
  shaders,
  meshes,
  text,
  sound,
  input,
  tasks,
  system
};

// The draw phase includes the decision to skip. A skipped swap still consumes
// exactly one logical tick. Failed frames may only be followed by teardown.
enum class Phase : std::uint8_t { idle, input, work, draw, audio };

class EngineCore {
  Phase         phase_{};
  Step          step_{};
  std::uint64_t frame_{};
  bool          stopped_{};

 public:
  Config const            config;
  EngineContext           context;
  platform::Window        window;
  platform::WindowMetrics metrics;
  platform::FramePacer    pacer;
  platform::InputState    input;
  platform::GamepadHub    pads;
  presentation::Output    output;
  overlay::Overlay        overlay;
  content::Catalog        content;
  record::WriteQueue      saves;
  script::ReadAhead       prefetch;
  script::Runtime         runtime;

  explicit EngineCore(Config snapshot, script::Options initial, std::atomic<unsigned>* compiled = nullptr):
    config(std::move(snapshot)),
    context(
      config.headless ? audio::audio_output_mode::silent_virtual_clock : audio::audio_output_mode::auto_xaudio2,
      config.plan,
      config.mute,
      config.output_sample_rate,
      config.follow_speed ? static_cast<double>(config.game_fps) / 60. : 1.
    ),
    runtime{std::move(initial), io::native_path(config.scripts)} {
    auto& options  = runtime.options;
    options.mode   = config.jit;
    options.target = config.plan.level() >= simd::tier::avx2 ? script::Isa::avx2 : script::Isa::sse2;
    options.jobs   = &context.jobs;
    options.builds = compiled;
    if (!config.scripts.empty()) options.queue = &prefetch;
  }

  ~EngineCore() { quiesce(); }

  // Mark ownership immediately after acquisition, before fallible initialization.
  [[nodiscard]] auto acquired(Step step) noexcept -> bool {
    if (stopped_ || std::to_underlying(step) != std::to_underlying(step_) + 1) return false;
    step_ = step;
    return true;
  }

  auto step() const noexcept -> Step { return step_; }

  auto pop() noexcept -> Step {
    auto last = step_;
    if (last != Step::empty) step_ = static_cast<Step>(std::to_underlying(last) - 1);
    return last;
  }

  [[nodiscard]] auto open_window(bool strict) -> result<bool> {
    if (config.headless || window.open(config.window)) return false;
    if (strict || !config.window.flags) return std::unexpected(error::platform_unavailable);
    auto fallback  = config.window;
    fallback.flags = 0;
    auto opened    = window.open(fallback);
    if (!opened) return std::unexpected(opened.error());
    return true;
  }

  auto frame() const noexcept -> std::uint64_t { return frame_; }

  auto begin_frame() noexcept -> bool {
    if (stopped_ || step_ != Step::system || phase_ != Phase::idle) return false;
    phase_ = Phase::input;
    ++frame_;
    return true;
  }

  [[nodiscard]] auto advance(Phase next) noexcept -> bool {
    if (stopped_ || phase_ == Phase::idle) return false;
    if (phase_ == Phase::audio ? next != Phase::idle : std::to_underlying(next) != std::to_underlying(phase_) + 1)
      return false;
    phase_ = next;
    return true;
  }

  auto quiesce() -> void {
    if (stopped_) return;
    stopped_ = true;
    context.jobs.stop();
    saves.drain();
    content.close();
    prefetch.invalidate();
    context.audio.quiesce();
  }
};
}  // namespace engine::session
