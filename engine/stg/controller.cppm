export module dnc.engine.stg.controller;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.stg.replay;
import dnc.engine.stg.metadata;
import dnc.engine.stg.actor;
import dnc.engine.script.vm;
import dnc.engine.stg.shot;
import dnc.engine.sim.ecs;

namespace ranges = std::ranges;

// --- merged from engine/stg/session.cppm ---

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
  std::string path;
  bool        load_common{};
};

struct ScriptPaths {
  ScriptType       type{};
  std::string_view main, resources;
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
  int                frame{}, index{}, end_time{};
  std::int64_t       start_time{};
  Bounds             rect{32, 16, 416, 464}, clip{-64, -64, 64, 64};
  int                lower{20}, upper{80}, shots{50}, items{60}, camera{69};
  std::int64_t       score{}, graze{}, point{};
  Result             result{};
  auto               advance() noexcept -> void;
  auto               inherit(StageState const& previous) noexcept -> void;
  [[nodiscard]] auto restore(StageReplayData const& data) noexcept -> PlayerStats;
  auto               record(StageReplayData& data) const noexcept -> void;
  auto               close(StageReplayData& data, int now) noexcept -> void;
  auto               work(FrameInput input, engine::FunctionRef<void(Phase)> dispatch) -> void;
  auto               render(engine::FunctionRef<void(Phase)> dispatch) const -> void;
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
  std::int64_t       start_time{};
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

  auto finish(engine::FunctionRef<Start(Start const&)> successor) -> void {
    stages.emplace_back(next);
    next = successor(stages.back());
  }

  [[nodiscard]] auto retry_source() const -> Start { return stages.empty() ? next : stages.front(); }
};

auto package_work(engine::FunctionRef<void()> work, engine::FunctionRef<bool()> closed) -> void;

enum class SlowOwner : std::uint8_t { player, enemy };

class PseudoSlowInformation {
  int                               standard_;
  std::array<std::map<int, int>, 2> sources_;
  std::int64_t                      current_{};
  bool                              valid_{true};

 public:
  explicit PseudoSlowInformation(int fps = 60) noexcept: standard_{fps} {}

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
auto render_layers(StageState const& stage, PriorityRange range, engine::FunctionRef<void(Layer, int)> draw) -> void;

class ErrorQueue {
  mutable std::mutex       mutex_;
  std::vector<std::string> messages_;

 public:
  auto               push(std::string message) -> void;
  auto               clear() -> void;
  [[nodiscard]] auto pending() const -> bool;
  [[nodiscard]] auto text() const -> std::string;
};

struct SystemState {
  Scene         scene{};
  bool          ended{}, retry{};
  ErrorQueue    errors;
  std::string   pause_path, end_path, save_path;
  PriorityRange invalid{-1, -1};
  std::set<int> keys;
  explicit SystemState(std::string const& directory = {});
  auto start(bool package_mode, engine::FunctionRef<void(Scene)> launch) -> void;
  auto enter_stage(engine::FunctionRef<void()> initialize) -> void;
  auto enter_save(engine::FunctionRef<void()> initialize) -> void;
  auto reset_retry() -> void;
  auto ranges(int capacity, engine::FunctionRef<void(PriorityRange)> draw) const -> void;
  auto control(
    bool                                  package,
    engine::FunctionRef<void(SystemStep)> dispatch,
    engine::FunctionRef<StageState*()>    current,
    engine::FunctionRef<bool()>           down
  ) -> void;
  auto finish_work(engine::FunctionRef<void(SystemStep)> dispatch) -> void;
  auto render(engine::FunctionRef<void(SystemStep)> dispatch) const -> void;
  auto enter_end(bool replay, engine::FunctionRef<bool()> prepare) -> void;
  auto start_extension(
    Extension                                kind,
    StageState*                              stage,
    engine::FunctionRef<void(ExtensionStep)> dispatch,
    bool                                     extended = false
  ) const -> void;
  auto finish_extension(
    Extension                                kind,
    StageState*                              stage,
    bool                                     running,
    engine::FunctionRef<void(ExtensionStep)> dispatch
  ) const -> void;
  auto resolve_extension(
    Extension                                kind,
    StageState*                              stage,
    bool                                     package,
    double                                   value,
    engine::FunctionRef<void(ExtensionStep)> dispatch
  ) -> void;
};
enum class ScriptGroup : std::uint8_t { package, stage, pause, end, save };
auto terminate_all(engine::FunctionRef<void(ScriptGroup, std::string const&)> stop) -> void;

struct ActiveReplay {
  ReplayHeader       header;
  std::size_t        count{};
  auto               append(StageReplayData const& data) -> void;
  [[nodiscard]] auto finish(std::int64_t score, ReplayDate date) const -> ReplayHeader;
};
}  // namespace engine::stg

// --- merged from engine/stg/controller.cppm ---

export namespace engine::stg {
// The scene owns sparse storage. A component that outlives its scene retains its last value.
template<class T>
class Component {
 public:
  struct Store {
    ecs::SparseSet<T>       entries;
    std::vector<Component*> bound;
    Store()                                = default;
    Store(Store const&)                    = delete;
    Store(Store&&)                         = delete;
    auto operator=(Store const&) -> Store& = delete;
    auto operator=(Store&&) -> Store&      = delete;

    ~Store() {
      for (auto* entry: bound)
        if (entry) entry->unbind_store();
    }
  };

  Component()                                    = default;
  Component(Component const&)                    = delete;
  Component(Component&&)                         = delete;
  auto operator=(Component const&) -> Component& = delete;
  auto operator=(Component&&) -> Component&      = delete;

  ~Component() {
    if (table_) {
      table_->bound[id_] = nullptr;
      table_->entries.erase(id_);
    }
  }

  auto unbind_store() -> void {
    if (!table_) return;
    auto& store      = *std::exchange(table_, nullptr);
    store.bound[id_] = nullptr;
    if (auto* old = store.entries.find(id_)) {
      local_ = std::make_unique<T>(std::move(*old));
      store.entries.erase(id_);
    }
  }

  auto bind_store(Store& store, unsigned id) -> void {
    if ((table_ == &store && id_ == id) || id == std::numeric_limits<unsigned>::max()) return;
    unbind_store();
    if (id >= store.bound.size()) store.bound.resize(static_cast<std::size_t>(id) + 1);
    if (auto* prior = store.bound[id]) prior->unbind_store();
    store.bound[id] = this;
    table_          = &store;
    id_             = id;
    if (local_) {
      store.entries.get(id) = std::move(*local_);
      local_.reset();
    }
  }

  [[nodiscard]] auto find_state() const -> T* { return table_ ? table_->entries.find(id_) : local_.get(); }

  [[nodiscard]] auto require_state() -> T& {
    if (table_) return table_->entries.get(id_);
    if (!local_) local_ = std::make_unique<T>();
    return *local_;
  }

 private:
  Store*             table_{};
  unsigned           id_{};
  std::unique_ptr<T> local_;
};

inline constexpr std::array replay_keys{0, 1, 2, 3, 6, 7, 8, 9, 10, 4, 5};

template<class Keys>
auto configure_keys(Keys& keys, bool replay, auto const& extra) -> void {
  keys.set_manage_state(replay ? Keys::STATE_REPLAY : Keys::STATE_RECORD);
  for (int key: replay_keys) keys.add_target(key);
  for (int key: extra) keys.add_target(key);
}

[[nodiscard]] auto requested_areas(script::ScriptValue const& result) -> std::set<std::string>;

auto synchronize_areas(auto& common, auto& record, bool replay, auto const& areas) -> void {
  for (auto const& area: areas) {
    if (replay) common.set_data(area, record.get_common_data(area));
    else record.set_common_data(area, common.get_data(area).get());
  }
}

[[nodiscard]] auto prepare_replay(auto& stage, auto& record, auto& keys, int seed, auto metadata, auto restore)
  -> bool {
  auto random = stage.get_mersenne_twister();
  if (random == nullptr) return false;
  if (!stage.is_replay()) {
    if (seed != 0) stage.set_mersenne_twister_seed(seed);
    else seed = random->seed_rng();
    record.set_rand_seed(static_cast<std::uint32_t>(seed));
    metadata();
    stage.record(record);
  } else {
    random->initialize_state(record.get_rand_seed());
    auto data = record.get_replay_key_record();
    if (data == nullptr || !keys.read_record(*data)) return false;
    restore(stage.restore(record));
  }
  return true;
}

struct ScriptLaunch {
  std::string const& path;
  int                role{};
};

[[nodiscard]] auto launch(auto manager, ScriptLaunch launch_spec, auto prepare) -> bool {
  if (manager == nullptr) return false;
  auto id = manager->load_script_file(io::wide_path(launch_spec.path), launch_spec.role);
  if (manager->is_error() || !prepare(id)) return false;
  manager->start_loaded_script(id);
  return !manager->is_error();
}

[[nodiscard]] auto launch(auto manager, ScriptLaunch launch_spec) -> bool {
  return launch(manager, launch_spec, [](auto) { return true; });
}

auto finish_package_stage(auto& package, auto create) -> void {
  package.finish([&](auto start) {
    auto fresh = create();
    if (fresh != nullptr && start != nullptr) {
      auto info = start->get_stage_information();
      fresh->set_prev_stage_information(info);
      if (info != nullptr) fresh->set_prev_player_information(info->get_player_object_information());
    }
    return fresh;
  });
}

[[nodiscard]] auto retry_package(auto& package, auto start) -> bool {
  auto source = package.retry_source();
  if (start == nullptr || source == nullptr) return false;
  auto old   = source->get_stage_information();
  auto stage = start->get_stage_information();
  if (old == nullptr || stage == nullptr) return false;
  stage->set_main_script_information(old->get_main_script_information());
  stage->set_player_script_information(old->get_player_script_information());
  stage->set_stage_index(old->get_stage_index());
  package.set_next_stage_data(start);
  return true;
}

// Pin each recipient across script calls, and resolve the next phase from the live scene.
auto control_scene(auto& system, auto& package, auto& stage, auto& end, auto& save, auto go_end, auto player_ended)
  -> void {
  using Op = SystemStep;
  std::remove_cvref_t<decltype(stage->get_stage_information())> info{};
  system.control(system.is_package_mode(), [&](Op op) {
    switch (op) {
    case Op::package:
    case Op::package_again:
      if (auto current = package; current != nullptr) {
        current->run_frame_step();
        if (op == Op::package && package == current) {
          auto data = current->get_package_information();
          if (data != nullptr && data->is_end()) system.set_stg_end();
        }
      }
      break;
    case Op::stage:
      if (auto current = stage; current != nullptr) current->run_frame_step();
      break;
    case Op::close:
      if (auto current = stage; current != nullptr) current->close_scene();
      break;
    case Op::transition:
      if (auto current = stage; current != nullptr) current->render_to_transition_texture();
      break;
    case Op::finish:
      if (package != nullptr) {
        auto data = package->get_package_information();
        if (data != nullptr) data->finish_current_stage();
      }
      break;
    case Op::go_end: go_end(); break;
    case Op::end:
      if (auto current = end; current != nullptr) current->run_frame_step();
      break;
    case Op::save:
      if (auto current = save; current != nullptr) current->run_frame_step();
      break;
    default: break;
    }
  }, [&]() -> StageState* {
    if (stage == nullptr) return nullptr;
    info = stage->get_stage_information();
    return info == nullptr ? nullptr : std::addressof(*info);
  }, [&] {
    if (stage == nullptr) return false;
    auto player = stage->get_player_object();
    return player != nullptr && player_ended(*player);
  });
}

auto finalize_scripts(auto& running, auto report) -> void {
  auto snapshot = running | ranges::to<std::vector>();
  for (auto& entry: snapshot) {
    if (entry == nullptr || ranges::find(running, entry) == running.end()) continue;
    if (entry->is_event_exists("Finalize") && !entry->run_script("Finalize")) {
      report(entry->error_message_text());
      return;
    }
  }
}

[[nodiscard]] auto first_result(auto& running) -> script::ScriptValue {
  for (auto& entry: running) {
    if (entry == nullptr) continue;
    auto result = entry->get_result_value();
    if (result.has_data()) return result;
  }
  return {};
}

auto finish_extension(auto& current) -> void {
  if (auto previous = current; previous != nullptr) {
    previous->call_script_finalize_all();
    if (previous == current) current = nullptr;
  }
}

auto sweep_shots(auto& entries, auto& world) -> void {
  compact_shots(entries, [&](auto e) {
    if (!world.matches_generation(static_cast<unsigned>(e.id), e.ticket)) return false;
    auto row = world.row_index(static_cast<unsigned>(e.id));
    if (world.shots_.flags[row].active) return true;
    world.shots_.rules[row].registered = false;
    return false;
  }, [&](auto e) { world.drop_item(e.id, e.ticket); });
  world.sweep_deleted_shots(world.shot_extras().retired);
}

auto update_items(auto& collection, auto& entries, auto& player, auto& objects, auto normal, auto collect) -> void {
  collection.work(
    entries,
    {
      {player.x_value(), player.y_value()},
      player.get_item_intersection_radius(), player.get_auto_item_collect_y()
  },
    objects.items_,
    [&](auto entry) -> std::optional<unsigned> {
    if (!objects.current_item(entry.id, entry.ticket)) return {};
    return objects.row_index(static_cast<unsigned>(entry.id));
  },
    [&](auto e) { objects.drop_item(e.id, e.ticket); },
    [&](int id) { return objects.movement_at(id); },
    [&] { return player.get_state() == normal; },
    collect
  );
}

[[nodiscard]] auto active_boss(auto& current) -> bool { return current != nullptr && !current->is_deleted(); }

[[nodiscard]] auto assign_boss(auto& current, auto& replacement) -> bool {
  if (active_boss(current)) return false;
  current = replacement;
  return true;
}

[[nodiscard]] auto permit_spell(auto boss, bool forbidden) -> bool {
  if (boss == nullptr) return !forbidden;
  auto data = boss->get_active_data();
  return !forbidden && (data == nullptr || !data->is_final_spell());
}

[[nodiscard]] auto
live_endpoint(collision::OwnerRef owner, auto* world, auto slots, auto attached, auto resolve, auto retired) -> bool {
  using enum collision::OwnerKind;
  if (owner.kind == detached) return true;
  if (owner.kind == world_shot)
    return world && (world->matches_generation(owner.id, {owner.generation}) || retired(owner));
  if (owner.kind != legacy_slot || owner.slot >= slots.size()) return false;
  auto& slot = slots[owner.slot];
  auto  pin  = slot.object.lock();
  if (!pin) return slot.detached;
  if (slot.relative != nullptr && !attached(slot.relative)) return false;
  auto* shell = resolve(pin);
  return !shell || (shell->trace_generation == owner.generation && (!shell->is_deleted() || slot.retained == pin));
}

struct ObjectKinds {
  int passive{}, item{}, shot{};
};

[[nodiscard]] inline auto normalized_layer(int priority, int capacity) noexcept -> double {
  return capacity > 1 ? static_cast<double>(priority) / (capacity - 1) : 0.;
}

// Only consecutive work from the same motion pool can be submitted together.
// At each flush, callbacks may release or recycle the next object's slot.
template<bool Observe>
auto advance_objects(
  auto&       world,
  auto&       objects,
  auto&       batch,
  ObjectKinds kinds,
  auto        events,
  auto        submit,
  auto        fallback,
  auto        mark,
  auto        position
) -> void {
  auto& shots  = batch.plans.motion;
  auto& items  = batch.items.motion;
  batch.active = true;
  ecs::Motion* pending{};
  auto         flush = [&] {
    if (auto* pool = std::exchange(pending, nullptr)) submit(*pool, pool == &items);
  };
  for (std::size_t row = 0; row < world.count(Observe); ++row) {
    auto index = world.work(row, Observe);
    if (index >= world.size()) continue;
    auto id = world.ordered(index);
    if (id > static_cast<unsigned>(std::numeric_limits<int>::max())) continue;
    if constexpr (Observe) {
      if (objects.is_sprite_slot(id)) {
        mark(id, kinds.passive, false);
        flush();
        continue;
      }
    }
    auto  ticket = world.current(id);
    int   key    = static_cast<int>(id);
    bool  item = objects.is_item_slot(id), shot = objects.is_shot_slot(id);
    auto* obj = item || shot ? nullptr : objects.get_object_pointer(static_cast<unsigned>(key));
    if (!item && !shot && (!obj || obj->is_deleted())) continue;
    int type = item ? kinds.item : shot ? objects.shot_type(key) : obj->get_object_type();
    if constexpr (Observe) mark(id, type, item || shot);
    auto* pool = item ? &items : &shots;
    if (pending && pending != pool) {
      flush();
      if (!world.valid(id, ticket)) continue;
    }
    if (!events() && (item || type == kinds.shot)) {
      auto* moving = objects.movement_at(key);
      if (moving) {
        if constexpr (Observe) position(*moving);
        if (moving->batchable()) {
          auto address = moving->address();
          auto i       = objects.row_index(id);
          auto selected =
            item
              ? batch_item(
                  objects.items_,
                  i,
                  *moving,
                  [&] { return pool->select({address.id, address.generation}, index); },
                  [&] { moving->stage_move(true); }
                )
              : batch_shot(objects.shots_, i, *moving, batch.extras.pending.find(id), [&](bool delayed, bool terminal) {
            return pool->select({address.id, address.generation}, index, {delayed, terminal});
          });
          if (selected) {
            pending = pool;
            continue;
          }
        }
      }
    }
    flush();
    if (!world.valid(id, ticket) || index >= world.size() || world.ordered(index) != id) continue;
    fallback(index, type, item || type == kinds.shot, item || shot);
    if (shot) objects.tick_shot(key);
    else if (item) objects.advance_item_slot(key);
  }
  flush();
  shots.reset_selection();
  items.reset_selection();
  batch.active = false;
}
}  // namespace engine::stg
