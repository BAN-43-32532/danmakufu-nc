export module dnc.engine.platform;
import std;
import dnc.engine.platform.target;
import dnc.vendor.sdl;
import dnc.engine.core.callback;
import dnc.engine.core.pacing;
export import dnc.engine.core.type;

export namespace engine::platform {
auto               install_crash_guard() noexcept -> void;
[[nodiscard]] auto normalize_arguments(int argc, char const* const* argv) -> std::vector<std::string_view>;
[[nodiscard]] auto default_ui_language() noexcept -> std::string_view;
[[nodiscard]] auto high_contrast() noexcept -> bool;
enum class WindowIcon : std::uint8_t { game, config, archiver };
[[nodiscard]] auto native_window_handle(SDL_Window* window) noexcept -> void*;
auto               set_window_icon(SDL_Window* window, WindowIcon kind) noexcept -> void;
auto               title_bar(SDL_Window* owner, bool dark) noexcept -> void;

struct StartupArguments {
  std::vector<std::string_view> options;
  bool                          allow_multiple{};
};

[[nodiscard]] inline auto startup_arguments(std::span<std::string_view const> args) -> StartupArguments {
  StartupArguments result{};
  if (!args.empty()) {
    for (auto arg: args.subspan(1)) {
      if (arg == "--allow-multiple") result.allow_multiple = true;
      else result.options.push_back(arg);
    }
  }
  return result;
}

class SingleInstance {
 public:
  SingleInstance() noexcept;
  SingleInstance(SingleInstance&&) noexcept;
  auto operator=(SingleInstance&&) noexcept -> SingleInstance&;
  ~SingleInstance() noexcept;
  SingleInstance(SingleInstance const&)                    = delete;
  auto operator=(SingleInstance const&) -> SingleInstance& = delete;

  [[nodiscard]] auto acquire(std::string_view app_id, std::string_view directory_utf8) -> bool;
  using ReceivePaths = Callback<bool(std::vector<std::string>)>;
  [[nodiscard]] auto listen(SDL_Window* window, ReceivePaths receive) -> bool;

  template<std::invocable<std::vector<std::string>> F>
  requires(!std::same_as<F, ReceivePaths>) [[nodiscard]] auto listen(SDL_Window* window, F receive) -> bool {
    return listen(window, ReceivePaths{std::move(receive)});
  }

  [[nodiscard]] auto forward(std::span<std::string const> paths) const -> bool;
  auto               publish_window(SDL_Window* window) noexcept -> void;
  [[nodiscard]] auto activate_existing() const noexcept -> bool;
  auto               release() noexcept -> void;
  [[nodiscard]] auto locked() const noexcept -> bool;

 private:
  auto contact(std::span<char> payload) const noexcept -> bool;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

struct ScriptDialog {
  std::string_view title{}, body{};
  std::uint32_t    flags{};
};

[[nodiscard]] auto show_script_dialog(ScriptDialog request) -> int;

enum class DialogAction : std::uint8_t { closed, suppressed };

struct ErrorDialogSpec {
  std::string_view title{}, heading{}, summary{}, details{}, log_path{};
  SDL_Window*      owner{};
  bool             headless{};
  std::string_view copy_label{}, close_label{};
};

[[nodiscard]] auto default_error_title() noexcept -> std::string_view;
[[nodiscard]] auto format_error_clipboard(ErrorDialogSpec const& spec) -> std::string;
auto               show_error_dialog(ErrorDialogSpec const& spec) -> DialogAction;

namespace chrono = std::chrono;
namespace ranges = std::ranges;
struct VBlankSample {
  chrono::nanoseconds time{}, refresh{};
  bool                variable{};
};

class FrameClock {
 public:
  FrameClock();
  ~FrameClock();
  FrameClock(FrameClock const&)                    = delete;
  auto operator=(FrameClock const&) -> FrameClock& = delete;
  auto now() const -> chrono::nanoseconds;
  auto vblank() -> VBlankSample;
  auto sleep_until(chrono::nanoseconds deadline) const -> void;

 private:
  std::int64_t frequency_{};
  void*        timer_{};
  void*        dwm_{};
  void         (*dwm_query_)(){};
  bool         queried_{};
  bool         high_resolution_{};
};

struct DelayPolicy {
  double delay_cap_ratio{1.0};
  double rise_ratio{0.02};
  double fall_ratio{1.0};
};

enum class SlotKind : std::uint8_t { base, extra };
enum class PhaseTier : std::uint8_t { direct, fixed, continuous };

struct DisplaySlot {
  SlotKind                 kind{SlotKind::base};
  PhaseTier                tier{PhaseTier::direct};
  std::uint64_t            tick{}, epoch{};
  chrono::nanoseconds time{}, remaining{};
  double                   residual{};
  unsigned                 logic_steps{1};
  double                   alpha{1};
};

struct Pacing {
  double       tick_hz{60};
  double       pseudo_slow{1};
  double       fast_hz{1200};
  bool         fast_mode{};
  bool         uncapped{};
  bool         frame_delay{true};
  chrono::nanoseconds safety_margin{chrono::microseconds{500}};
  DelayPolicy  policy{};
  bool         high_refresh{true};
  double       display_hz{};
  bool         external_clock{target::browser};
};

class FramePacer {
 public:
  auto configure(Pacing config) -> status;

  [[nodiscard]] auto schedule() noexcept -> DisplaySlot;

  [[nodiscard]] auto split() const noexcept -> bool { return split_; }

  auto period() const -> chrono::nanoseconds { return period_; }

  auto now() const -> chrono::nanoseconds { return clock_.now(); }

  auto record_work(chrono::nanoseconds work_and_render) -> void;

  auto work_p99() const -> chrono::nanoseconds { return p99_; }

  [[nodiscard]] auto epoch() const noexcept -> std::uint64_t { return generation_; }

  [[nodiscard]] auto gpu_p99() const noexcept -> chrono::nanoseconds { return gpu_p99_; }

  auto record_base_gpu(chrono::nanoseconds cost) noexcept -> void;
  auto dynamic_delay() const -> chrono::nanoseconds;

  auto reset_deadline() -> void {
    reset_phase();
    warmup_ = warmup_frames;
    count_ = cursor_ = gpu_count_ = gpu_cursor_ = 0;
    gpu_p99_                                    = {};
    start_ = work_ = p99_ = delay_ = {};
    // record_work only examines the populated prefix, so old samples are unreachable.
  }

 private:
  auto reset_phase() -> void {
    last_slot_.reset();
    phase_     = 0;
    phase_num_ = 0;
    carry_     = 0;
    variable_  = false;
    last_jitter_.reset();
    extra_    = false;
    origin_   = {};
    anchored_ = false;
    previous_ = {};
    credit_   = {};
    due_      = false;
    ++generation_;
  }

 public:
  [[nodiscard]] auto recover_heavy_step(chrono::nanoseconds elapsed) noexcept -> bool;
  auto               begin_frame() -> void;
  auto               end_frame(chrono::nanoseconds present = {}, bool sync = false, bool rendered = true)
    -> chrono::nanoseconds;
  auto
  finish_at(chrono::nanoseconds end, chrono::nanoseconds present, VBlankSample sample, bool rendered = true)
    -> chrono::nanoseconds;
  auto begin_at(chrono::nanoseconds now) -> void;
  [[nodiscard]] auto
  correction(chrono::nanoseconds target, VBlankSample sample, chrono::nanoseconds now) -> chrono::nanoseconds;

  struct PresentQuery {
    double display_hz{}, tick_hz{};
    bool   fast_mode{};
  };

  [[nodiscard]] auto present_throttled(PresentQuery query) const noexcept -> bool;
  [[nodiscard]] auto present_due(double display_hz, bool rendered) noexcept -> bool;

  auto last_work() const -> chrono::nanoseconds { return work_; }

  // Each step must fit the reserve. Leave one extra microsecond for dispatch.
  template<class step_fn>
  auto run_slack_maintenance(chrono::nanoseconds deadline, chrono::nanoseconds reserve, step_fn&& step) const -> void {
    constexpr auto dispatch_guard = chrono::microseconds{1};
    if (config_.uncapped || deadline <= chrono::nanoseconds::zero()) return;
    auto const gen = generation_;
    bool       aborted{};
    if (reserve >= chrono::nanoseconds::zero()) {
      while (now() + dispatch_guard < deadline - reserve) {
        if (!step() || generation_ != gen) {
          aborted = true;
          break;
        }
      }
    }
    if (aborted || generation_ != gen) return;
    clock_.sleep_until(deadline);
  }

 private:
  auto target_delay() const -> chrono::nanoseconds;

  static constexpr unsigned          warmup_frames{4};
  unsigned                           warmup_{warmup_frames};
  FrameClock                         clock_;
  VBlankSample                       previous_{};
  bool                               anchored_{};
  bool                               due_{};
  chrono::nanoseconds                credit_{};
  std::uint64_t                      generation_{};
  Pacing                             config_;
  std::optional<chrono::nanoseconds> last_slot_;
  std::optional<chrono::nanoseconds> last_jitter_;
  double                             phase_{};
  std::uint64_t                      tick_{};
  unsigned                           numerator_{}, denominator_{}, phase_num_{};
  chrono::nanoseconds                logic_period_{};
  std::int64_t                       slot_divisor_{1}, slot_remainder_{}, carry_{};
  bool                               variable_{}, extra_{};
  pacing::FrameIntervals             gpu_samples_{};
  std::size_t                        gpu_count_{}, gpu_cursor_{};
  chrono::nanoseconds                gpu_p99_{};
  bool                               split_{};
  chrono::nanoseconds                period_{16'666'667};
  chrono::nanoseconds                origin_{};
  chrono::nanoseconds                start_{};
  chrono::nanoseconds                work_{};
  chrono::nanoseconds                p99_{};
  chrono::nanoseconds                delay_{};
  pacing::FrameIntervals             samples_{};
  std::size_t                        cursor_{};
  std::size_t                        count_{};
};

struct DisplayRate {
  double hz;
  double ticks_ratio;
};

struct DisplayQuery {
  double        tick_hz{60};
  std::uint32_t display_id{};
};

auto display_rate(DisplayQuery query = {}) -> DisplayRate;

// Legacy set-1 codes to SDL3 USB usages. Zero is unmapped.
// The reserved SDL range 400+ keeps legacy-only keys distinct.
inline constexpr std::array<std::uint16_t, 256> scan_table{
  0,   41,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  45,  46,  42,  43,  20,  26,  8,   21,  23,  28,  24,  12,
  18,  19,  47,  48,  40,  224, 4,   22,  7,   9,   10,  11,  13,  14,  15,  51,  52,  53,  225, 49,  29,  27,  6,   25,
  5,   17,  16,  54,  55,  56,  229, 85,  226, 44,  57,  58,  59,  60,  61,  62,  63,  64,  65,  66,  67,  83,  71,  95,
  96,  97,  86,  92,  93,  94,  87,  89,  90,  91,  98,  99,  0,   0,   100, 68,  69,  0,   0,   0,   0,   0,   0,   0,
  0,   0,   0,   0,   104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 0,   136, 0,   0,   135, 0,   0,   115, 0,
  0,   138, 0,   139, 0,   137, 140, 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   103, 0,   0,
  268, 400, 401, 402, 145, 120, 403, 404, 0,   267, 0,   0,   88,  228, 0,   0,   127, 405, 271, 0,   269, 0,   0,   0,
  0,   0,   0,   0,   0,   0,   129, 0,   128, 0,   281, 133, 0,   84,  0,   70,  230, 0,   0,   0,   0,   0,   0,   0,
  0,   0,   0,   0,   0,   72,  0,   74,  82,  75,  0,   80,  0,   79,  0,   77,  81,  78,  73,  76,  0,   0,   0,   0,
  0,   0,   0,   227, 231, 101, 102, 258, 0,   0,   0,   259, 0,   280, 286, 285, 284, 283, 282, 406, 407, 272, 0,   0
};

constexpr auto dik_to_scancode(std::uint8_t dik) -> std::uint16_t { return scan_table[dik]; }

constexpr auto scancode_to_dik(std::uint16_t scan) -> std::uint8_t {
  static constexpr auto inverse = [] {
    std::array<std::uint8_t, 512> table{};
    for (std::size_t i = 1; i < scan_table.size(); ++i) {
      if (scan_table[i]) table[scan_table[i]] = static_cast<std::uint8_t>(i);
    }
    return table;
  }();
  return scan < inverse.size() ? inverse[scan] : 0;
}

enum class key_state : std::uint8_t { free, push, pull, hold };

struct MouseMotion {
  std::int64_t x{}, y{}, wheel{}, horizontal{};
};

struct ClientBounds {
  int width{}, height{};
};

[[nodiscard]] auto client_bounds(std::uint32_t display) noexcept -> ClientBounds;

struct WindowConfig {
  std::string               title;
  int                       width{}, height{};
  bool                      fullscreen{};
  std::uint64_t             flags{};
  bool                      disable_ime{};
  int                       logical_width{}, logical_height{};
  std::vector<ClientBounds> custom_sizes{};
};

struct WindowMetrics {
  int         width{}, height{};
  int         pixel_width{}, pixel_height{};
  float       display_scale{1};
  DisplayRate rate{60, 1};
};

struct ImePolicy {
  bool disabled{}, focused{}, text_input{};

  [[nodiscard]] constexpr auto suppress() const noexcept -> bool { return focused && disabled && !text_input; }

  [[nodiscard]] constexpr auto start_text() const noexcept -> bool { return focused && text_input; }
};

class Window {
 public:
  Window();
  Window(Window&&) noexcept;
  auto operator=(Window&&) noexcept -> Window&;
  ~Window();
  auto               open(WindowConfig const& config) -> status;
  auto               set_ime_policy(bool disable_ime) noexcept -> void;
  auto               set_ime_focus(bool focused) noexcept -> void;
  auto               set_ime_text_input(bool active) noexcept -> void;
  auto               set_ime_enabled(bool enabled) noexcept -> void;
  [[nodiscard]] auto ime_enabled() const noexcept -> bool;
  auto               show() -> status;
  auto               set_title(std::string const& title) -> void;
  auto               toggle_fullscreen() -> status;
  [[nodiscard]] auto sdl_window() const noexcept -> SDL_Window*;
  auto               native_handle() const -> void*;
  auto               display_id() const -> std::uint32_t;
  auto               metrics() const -> WindowMetrics;
  auto               refresh_metrics(SDL_Event const& event, WindowMetrics& current) const -> bool;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

class GamepadHub;

class InputState {
 public:
  auto consume(SDL_Event const& event, GamepadHub& hub) -> void;
  auto on_key_down(std::size_t scan) -> void;
  auto on_key_up(std::size_t scan) -> void;
  auto on_mouse_button(std::size_t button, bool down) -> void;
  auto on_mouse_motion(MouseMotion delta) -> void;
  auto on_pad_button(std::size_t slot, std::size_t button, bool down) -> void;
  auto clear_key(std::size_t scan) -> void;
  auto inject_virtual(std::size_t id, bool down) -> void;
  auto commit_frame() -> void;
  auto reset_live_state() -> void;
  auto reset_keyboard() -> void;
  auto reset_mouse() -> void;
  auto reset_pads() -> void;
  auto key(std::size_t scan) const -> key_state;

  [[nodiscard]] auto peek_key(std::size_t scan) const noexcept -> bool { return keys_.peek(scan); }

  [[nodiscard]] auto peek_pad(std::size_t slot, std::size_t button) const noexcept -> bool {
    return slot < pads_.size() && pads_[slot].peek(button);
  }

  auto held_frames(std::size_t scan) const -> std::uint32_t;
  auto released_frames(std::size_t scan) const -> std::uint32_t;
  auto mouse_button(std::size_t button) const -> key_state;

  auto mouse_motion() const -> MouseMotion { return motion_; }

  auto pad_button(std::size_t slot, std::size_t button) const -> key_state;
  auto virtual_key(std::size_t id) const -> key_state;

 private:
  template<std::size_t capacity>
  struct Buttons {
    std::bitset<capacity> previous, current, live, tapped;

    auto set(std::size_t index, bool down) -> void {
      if (index >= capacity) return;
      if (down && !live[index]) tapped.set(index);
      live.set(index, down);
    }

    auto clear(std::size_t index) -> void {
      if (index >= capacity) return;
      live.reset(index);
      tapped.reset(index);
    }

    [[nodiscard]] auto peek(std::size_t index) const noexcept -> bool {
      return index < capacity && (live[index] || tapped[index]);
    }

    auto commit() -> void {
      previous = current;
      current  = live | tapped;
      tapped.reset();
    }

    // Scene resets clear edges but keep physically held keys until their break event.
    auto reset_frame() -> void {
      previous.reset();
      current.reset();
      tapped.reset();
    }

    auto release() -> void {
      live.reset();
      tapped.reset();
    }

    auto get(std::size_t index) const -> key_state {
      if (index >= capacity) return key_state::free;
      if (current[index]) return previous[index] ? key_state::hold : key_state::push;
      return previous[index] ? key_state::pull : key_state::free;
    }
  };

  Buttons<512>                   keys_;
  std::array<std::uint32_t, 512> durations_{};
  Buttons<5>                     mouse_;
  MouseMotion                    pending_{}, motion_{};
  std::array<Buttons<36>, 4>     pads_{};
  Buttons<256>                   injected_;
};

class GamepadHub {
 public:
  struct Slot {
    std::bitset<4> stick;
    std::bitset<4> dpad;

    auto reset() noexcept -> void {
      stick.reset();
      dpad.reset();
    }

    struct PollDirections {
      int  x{}, y{};
      bool left{}, right{}, up{}, down{};
    };

    auto publish(std::size_t slot, InputState& input) const -> void;
    auto apply(std::size_t slot, SDL_Event const& event, InputState& input) -> void;
    auto poll_dirs(std::size_t slot, PollDirections state, InputState& input) -> void;
  };

  GamepadHub();
  ~GamepadHub();
  GamepadHub(GamepadHub const&)                    = delete;
  auto operator=(GamepadHub const&) -> GamepadHub& = delete;
  auto initialize() -> status;
  auto consume(SDL_Event const& event, InputState& input) -> void;
  auto poll(InputState& input) -> void;
  auto count() const -> std::size_t;
  auto name(std::size_t slot) const -> std::string_view;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace engine::platform

namespace engine::platform {
struct Window::Impl {
  SDL_Window* window{};
  bool        video{};
  ImePolicy   ime;
  bool        text_started{};
  struct Native;
  std::unique_ptr<Native> native;
  Impl();
  ~Impl();
  auto sync_ime() noexcept -> void;
};
}  // namespace engine::platform
