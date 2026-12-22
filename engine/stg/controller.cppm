export module dnc.engine.stg.controller;
import std;
import dnc.engine.script.vm;
import dnc.engine.stg.session;
import dnc.engine.stg.shots;
import dnc.engine.ecs;
import dnc.engine.stg.items;
import dnc.engine.collision;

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
        if (entry) entry->Detach();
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

  void Detach() {
    if (!table_) return;
    auto& store      = *std::exchange(table_, nullptr);
    store.bound[id_] = nullptr;
    if (auto* old = store.entries.find(id_)) {
      local_ = std::make_unique<T>(std::move(*old));
      store.entries.erase(id_);
    }
  }

  void Bind(Store& store, unsigned id) {
    if ((table_ == &store && id_ == id) || id == std::numeric_limits<unsigned>::max()) return;
    Detach();
    if (id >= store.bound.size()) store.bound.resize(static_cast<std::size_t>(id) + 1);
    if (auto* prior = store.bound[id]) prior->Detach();
    store.bound[id] = this;
    table_          = &store;
    id_             = id;
    if (local_) {
      store.entries.get(id) = std::move(*local_);
      local_.reset();
    }
  }

  [[nodiscard]] auto Find() const -> T* { return table_ ? table_->entries.find(id_) : local_.get(); }

  [[nodiscard]] auto Get() -> T& {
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
void configure_keys(Keys& keys, bool replay, auto const& extra) {
  keys.SetManageState(replay ? Keys::STATE_REPLAY : Keys::STATE_RECORD);
  for (int key: replay_keys) keys.AddTarget(key);
  for (int key: extra) keys.AddTarget(key);
}

[[nodiscard]] auto requested_areas(script::ScriptValue const& result) -> std::set<std::string>;

void synchronize_areas(auto& common, auto& record, bool replay, auto const& areas) {
  for (auto const& area: areas) {
    if (replay) common.SetData(area, record.GetCommonData(area));
    else record.SetCommonData(area, common.GetData(area));
  }
}

[[nodiscard]] bool prepare_replay(auto& stage, auto& record, auto& keys, int seed, auto metadata, auto restore) {
  auto random = stage.GetMersenneTwister();
  if (random == nullptr) return false;
  if (!stage.IsReplay()) {
    if (seed != 0) stage.SetMersenneTwisterSeed(seed);
    else seed = random->SeedRNG();
    record.SetRandSeed(seed);
    metadata();
    stage.record(record);
  } else {
    random->Initialize(record.GetRandSeed());
    auto data = record.GetReplayKeyRecord();
    if (data == nullptr || !keys.ReadRecord(*data)) return false;
    restore(stage.restore(record));
  }
  return true;
}

struct ScriptLaunch {
  std::wstring const& path;
  int                 role{};
};

[[nodiscard]] bool launch(auto manager, ScriptLaunch launch_spec, auto prepare) {
  if (manager == nullptr) return false;
  auto id = manager->LoadScript(launch_spec.path, launch_spec.role);
  if (manager->IsError() || !prepare(id)) return false;
  manager->StartScript(id);
  return !manager->IsError();
}

[[nodiscard]] bool launch(auto manager, ScriptLaunch launch_spec) {
  return launch(manager, launch_spec, [](auto) { return true; });
}

void finish_package_stage(auto& package, auto create) {
  package.finish([&](auto start) {
    auto fresh = create();
    if (fresh != nullptr && start != nullptr) {
      auto info = start->GetStageInformation();
      fresh->SetPrevStageInformation(info);
      if (info != nullptr) fresh->SetPrevPlayerInformation(info->GetPlayerObjectInformation());
    }
    return fresh;
  });
}

[[nodiscard]] bool retry_package(auto& package, auto start) {
  auto source = package.retry_source();
  if (start == nullptr || source == nullptr) return false;
  auto old   = source->GetStageInformation();
  auto stage = start->GetStageInformation();
  if (old == nullptr || stage == nullptr) return false;
  stage->SetMainScriptInformation(old->GetMainScriptInformation());
  stage->SetPlayerScriptInformation(old->GetPlayerScriptInformation());
  stage->SetStageIndex(old->GetStageIndex());
  package.SetNextStageData(start);
  return true;
}

// Pin each recipient across script calls, and resolve the next phase from the live scene.
void control_scene(auto& system, auto& package, auto& stage, auto& end, auto& save, auto go_end, auto player_ended) {
  using Op = SystemStep;
  decltype(stage->GetStageInformation()) info{};
  system.control(system.IsPackageMode(), [&](Op op) {
    switch (op) {
    case Op::package:
    case Op::package_again:
      if (auto current = package; current != nullptr) {
        current->Work();
        if (op == Op::package && package == current) {
          auto data = current->GetPackageInformation();
          if (data != nullptr && data->IsEnd()) system.SetStgEnd();
        }
      }
      break;
    case Op::stage:
      if (auto current = stage; current != nullptr) current->Work();
      break;
    case Op::close:
      if (auto current = stage; current != nullptr) current->CloseScene();
      break;
    case Op::transition:
      if (auto current = stage; current != nullptr) current->RenderToTransitionTexture();
      break;
    case Op::finish:
      if (package != nullptr) {
        auto data = package->GetPackageInformation();
        if (data != nullptr) data->FinishCurrentStage();
      }
      break;
    case Op::go_end: go_end(); break;
    case Op::end:
      if (auto current = end; current != nullptr) current->Work();
      break;
    case Op::save:
      if (auto current = save; current != nullptr) current->Work();
      break;
    default: break;
    }
  }, [&]() -> StageState* {
    if (stage == nullptr) return nullptr;
    info = stage->GetStageInformation();
    return info == nullptr ? nullptr : std::addressof(*info);
  }, [&] {
    if (stage == nullptr) return false;
    auto player = stage->GetPlayerObject();
    return player != nullptr && player_ended(*player);
  });
}

void finalize_scripts(auto& running, auto report) {
  auto snapshot = running | std::ranges::to<std::vector>();
  for (auto& entry: snapshot) {
    if (entry == nullptr || std::ranges::find(running, entry) == running.end()) continue;
    if (entry->IsEventExists("Finalize") && !entry->Run("Finalize")) {
      report(entry->GetErrorMessage());
      return;
    }
  }
}

[[nodiscard]] auto first_result(auto& running) -> script::ScriptValue {
  for (auto& entry: running) {
    if (entry == nullptr) continue;
    auto result = entry->GetResultValue();
    if (result.has_data()) return result;
  }
  return {};
}

void finish_extension(auto& current) {
  if (auto previous = current; previous != nullptr) {
    previous->CallScriptFinalizeAll();
    if (previous == current) current = nullptr;
  }
}

void sweep_shots(auto& entries, auto& world) {
  compact_shots(entries, [&](auto e) {
    if (!world.Same(e.id, e.ticket)) return false;
    auto row = world.Index(e.id);
    if (world.shots_.flags[row].active) return true;
    world.shots_.rules[row].registered = false;
    return false;
  }, [&](auto e) { world.DropItem(e.id, e.ticket); });
  world.SweepShots(world.Extras().retired);
}

void update_items(auto& collection, auto& entries, auto& player, auto& objects, auto normal, auto collect) {
  collection.work(
    entries,
    {
      {player.GetX(), player.GetY()},
      player.GetItemIntersectionRadius(), player.GetAutoItemCollectY()
  },
    objects.items_,
    [&](auto entry) -> std::optional<unsigned> {
    if (!objects.CurrentItem(entry.id, entry.ticket)) return {};
    return objects.Index(entry.id);
  },
    [&](auto e) { objects.DropItem(e.id, e.ticket); },
    [&](int id) { return objects.Movement(id); },
    [&] { return player.GetState() == normal; },
    collect
  );
}

[[nodiscard]] bool active_boss(auto& current) { return current != nullptr && !current->IsDeleted(); }

[[nodiscard]] bool assign_boss(auto& current, auto& replacement) {
  if (active_boss(current)) return false;
  current = replacement;
  return true;
}

[[nodiscard]] bool permit_spell(auto boss, bool forbidden) {
  if (boss == nullptr) return !forbidden;
  auto data = boss->GetActiveData();
  return !forbidden && (data == nullptr || !data->IsLastSpell());
}

[[nodiscard]] bool live_endpoint(collision::OwnerRef owner, auto* world, auto slots, auto attached, auto resolve) {
  using enum collision::OwnerKind;
  if (owner.kind == detached) return true;
  if (owner.kind == world_shot) return world != nullptr && world->Same(owner.id, {owner.generation});
  if (owner.kind != legacy_slot || owner.slot >= slots.size()) return false;
  auto& slot = slots[owner.slot];
  auto  pin  = slot.object.lock();
  if (!pin) return slot.detached;
  if (slot.relative != nullptr && !attached(slot.relative)) return false;
  auto* shell = resolve(pin);
  return !shell || (!shell->IsDeleted() && shell->trace_generation == owner.generation);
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
void advance_objects(
  auto&       world,
  auto&       objects,
  auto&       batch,
  ObjectKinds kinds,
  auto        events,
  auto        submit,
  auto        fallback,
  auto        mark,
  auto        position
) {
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
      if (objects.Sprite(id)) {
        mark(id, kinds.passive, false);
        flush();
        continue;
      }
    }
    auto  ticket = world.current(id);
    int   key    = static_cast<int>(id);
    bool  item = objects.Item(id), shot = objects.Shot(id);
    auto* obj = item || shot ? nullptr : objects.GetObjectPointer(key);
    if (!item && !shot && (!obj || obj->IsDeleted())) continue;
    int type = item ? kinds.item : shot ? objects.shot_type(key) : obj->GetObjectType();
    if constexpr (Observe) mark(id, type, item || shot);
    auto* pool = item ? &items : &shots;
    if (pending && pending != pool) {
      flush();
      if (!world.valid(id, ticket)) continue;
    }
    if (!events() && (item || type == kinds.shot)) {
      auto* moving = objects.Movement(key);
      if (moving) {
        if constexpr (Observe) position(*moving);
        if (moving->batchable()) {
          auto address = moving->address();
          auto i       = objects.Index(id);
          auto selected =
            item
              ? batch_item(
                  objects.items_,
                  i,
                  *moving,
                  [&] { return pool->select({address.id, address.generation}, index); },
                  [&] { moving->stage_Move(true); }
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
    if (shot) objects.TickShot(key);
    else if (item) objects.TickItem(key);
  }
  flush();
  shots.reset_selection();
  items.reset_selection();
  batch.active = false;
}
}  // namespace engine::stg
