export module dnc.engine.stg.session;
import std;
import dnc.engine.stg.replay;
import dnc.engine.stg.metadata;
import dnc.engine.stg.actors;

export namespace engine::stg {
enum class Scene : std::uint8_t { idle, package, stage, save, end };
enum class Result : std::uint8_t { unknown, aborted, down, cleared };
enum class Extension : std::uint8_t { pause, end, save };
enum class Choice : std::uint8_t { cancel = 23, finish, retry, save };
enum class ExtensionStep : std::uint8_t {
  enter,
  manager,
  transition,
  script,
  reset_input,
  finalize,
  leave,
  go_end,
  go_save
};
enum class Phase : std::uint8_t {
  retry,
  observe,
  pause,
  resume,
  pause_work,
  keys,
  system,
  stage,
  shot,
  item,
  move_player,
  player,
  objects,
  enemies,
  shots,
  items,
  enemy_hits,
  shot_hits,
  collisions,
  finish_hits,
  sample,
  render,
  pause_render
};
enum class SystemStep : std::uint8_t {
  package,
  package_again,
  stage,
  close,
  transition,
  finish,
  go_end,
  end,
  save,
  objects,
  render_end,
  render_save,
  retry,
  reset,
  show_error,
  clear_sound,
  stop
};

struct StageScript {
  std::wstring path;
  bool         load_common{};
};

struct ScriptPaths {
  ScriptType        type{};
  std::wstring_view main, resources;
};

[[nodiscard]] auto stage_script(ScriptPaths source) -> StageScript;

struct FrameInput {
  bool package{}, retry{}, pause{};
};

struct Bounds {
  int                left{}, top{}, right{}, bottom{};
  [[nodiscard]] auto half_width() const noexcept -> int;
  [[nodiscard]] auto half_height() const noexcept -> int;
};

struct StageState {
  bool               ended{}, paused{}, replay{};
  int                frame{}, index{}, start_time{}, end_time{};
  Bounds             rect{32, 16, 416, 464}, clip{-64, -64, 64, 64};
  int                lower{20}, upper{80}, shots{50}, items{60}, camera{69};
  std::int64_t       score{}, graze{}, point{};
  Result             result{};
  auto               advance() noexcept -> void;
  auto               inherit(StageState const& previous) noexcept -> void;
  [[nodiscard]] auto restore(StageReplayData const& data) noexcept -> PlayerStats;
  auto               record(StageReplayData& data) const noexcept -> void;
  auto               close(StageReplayData& data, int now) noexcept -> void;
  auto               work(FrameInput input, std::function_ref<void(Phase)> dispatch) -> void;
  auto               render(std::function_ref<void(Phase)> dispatch) const -> void;
};

template<class Stage, class Replay, class Player>
struct StageStart {
  Stage  stage{}, previous{};
  Replay replay{};
  Player player{};
};

template<class Start, class Replay, class Script>
struct PackageState {
  bool               ended{};
  int                start_time{};
  Start              next{};
  Replay             replay{};
  std::vector<Start> stages;
  Script             script{};

  auto initialize(Start fresh) -> void {
    replay = Replay{};
    stages.clear();
    if constexpr (std::is_trivially_copyable_v<Start>) next = fresh;
    else next = std::move(fresh);
  }

  auto finish(std::function_ref<Start(Start const&)> successor) -> void {
    stages.emplace_back(next);
    next = successor(stages.back());
  }

  [[nodiscard]] auto retry_source() const -> Start { return stages.empty() ? next : stages.front(); }
};

auto package_work(std::function_ref<void()> work, std::function_ref<bool()> closed) -> void;

enum class SlowOwner : std::uint8_t { player, enemy };

class PseudoSlowInformation {
  static constexpr int              standard = 60;
  std::array<std::map<int, int>, 2> sources_;
  int                               current_{};
  bool                              valid_{true};

 public:
  static constexpr int all = 2;
  auto                 add(int fps, SlowOwner owner, int target) -> void;
  auto                 remove(SlowOwner owner, int target) -> void;
  auto                 next() noexcept -> void;

  [[nodiscard]] auto valid(int target) const noexcept -> bool { return target != all || valid_; }

  [[nodiscard]] auto fps() const noexcept -> int;
};

struct PriorityRange {
  int first{}, last{};
};
enum class Layer : std::uint8_t { enter, stage, package, center, exit };
auto render_layers(StageState const& stage, PriorityRange range, std::function_ref<void(Layer, int)> draw) -> void;

class ErrorQueue {
  mutable std::mutex        mutex_;
  std::vector<std::wstring> messages_;

 public:
  auto               push(std::wstring message) -> void;
  auto               clear() -> void;
  [[nodiscard]] auto pending() const -> bool;
  [[nodiscard]] auto text() const -> std::wstring;
};

struct SystemState {
  Scene         scene{};
  bool          ended{}, retry{};
  ErrorQueue    errors;
  std::wstring  pause_path, end_path, save_path;
  PriorityRange invalid{-1, -1};
  std::set<int> keys;
  explicit SystemState(std::wstring const& directory = {});
  auto start(bool package_mode, std::function_ref<void(Scene)> launch) -> void;
  auto enter_stage(std::function_ref<void()> initialize) -> void;
  auto enter_save(std::function_ref<void()> initialize) -> void;
  auto reset_retry() -> void;
  auto ranges(int capacity, std::function_ref<void(PriorityRange)> draw) const -> void;
  auto control(
    bool                                package,
    std::function_ref<void(SystemStep)> dispatch,
    std::function_ref<StageState*()>    current,
    std::function_ref<bool()>           down
  ) -> void;
  auto finish_work(std::function_ref<void(SystemStep)> dispatch) -> void;
  auto render(std::function_ref<void(SystemStep)> dispatch) const -> void;
  auto enter_end(bool replay, std::function_ref<bool()> prepare) -> void;
  auto start_extension(Extension kind, StageState* stage, std::function_ref<void(ExtensionStep)> dispatch) const
    -> void;
  auto finish_extension(
    Extension                              kind,
    StageState*                            stage,
    bool                                   running,
    std::function_ref<void(ExtensionStep)> dispatch
  ) const -> void;
  auto resolve_extension(
    Extension                              kind,
    StageState*                            stage,
    bool                                   package,
    double                                 value,
    std::function_ref<void(ExtensionStep)> dispatch
  ) -> void;
};
enum class ScriptGroup : std::uint8_t { package, stage, pause, end, save };
auto terminate_all(std::function_ref<void(ScriptGroup, std::wstring const&)> stop) -> void;

struct ActiveReplay {
  ReplayHeader       header;
  std::size_t        count{};
  auto               append(StageReplayData const& data) -> void;
  [[nodiscard]] auto finish(std::int64_t score, ReplayDate date) const -> ReplayHeader;

  template<class Stages, class Read, class Add>
  [[nodiscard]] auto collect(Stages const& stages, Read read, Add add) -> bool {
    for (auto const& item: stages) {
      auto state = read(item);
      if (!state || state->second == nullptr) return false;
      add(state->first, state->second);
      append(*state->second);
    }
    return true;
  }
};
}  // namespace engine::stg
