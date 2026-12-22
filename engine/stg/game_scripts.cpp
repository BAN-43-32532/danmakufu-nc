module dnc.engine.stg.game;
import std;

namespace engine::stg::game {
namespace { thread_local Services* bound{}; }  // namespace

SessionScope::SessionScope(Services& service): previous(std::exchange(bound, &service)) {}

SessionScope::~SessionScope() { bound = previous; }

Services& context() {
  if (bound) return *bound;
  // Offline metadata/registry construction has no window, worker pool or device.
  thread_local Services offline;
  return offline;
}

ScriptManager::ScriptManager(): ScriptManagerCore(context().client) {}

void fail(std::wstring const& message) {
  if (auto& service = context().failure; service) (*service)(message);
  else Logger::WriteError(message);
}

void Logger::WriteTop(std::wstring const& message) {
  if (auto& service = context().info; service) (*service)(message);
}

void Logger::WriteError(std::wstring const& message) {
  if (context().client.error) context().client.error(message);
}

std::vector<std::wstring> File::GetFilePathList(std::wstring const& directory) {
  if (auto& service = context().list; service) return (*service)(directory);
  return {};
}

bool Services::AddArchiveFile(std::wstring const& path, std::uint64_t* epoch) {
  if (mount) return (*mount)(path, epoch);
  if (!client.files) return false;
  std::wstring conflict;
  return client.files->mount(path, conflict, epoch).has_value();
}

std::shared_ptr<FileReader> Services::GetFileReader(std::wstring const& path) {
  if (!client.files) return {};
  auto result = client.files->resolve(path);
  if (!result) return {};
  return std::make_unique<FileReader>(FileReader{std::move(*result)});
}

void watch(dx::Objects& objects) {
  if (!context().trace) return;
  objects.deleted.emplace([](int id) {
    if (auto* tap = context().trace) tap->mark(Trace::erase, id);
  });
  objects.worked.emplace([](int id, int type) {
    if (auto* tap = context().trace) tap->mark(Trace::work, id, type);
  });
}

FileManager* stg_files(StgControlScript&) { return &context(); }

StgControlScript::StgControlScript(StgSystemController* systemController): ManagedScript(context().client) {
  connect(context());
  systemController_ = systemController;
  scriptManager_    = nullptr;
  register_stg_control_bindings(*this);
  bLoad_             = false;
  bEndScript_        = false;
  bAutoDeleteObject_ = false;
  if (!systemController) return;  // Offline compilation only builds the binding registry.
  SetScriptEngineCache(systemController->GetScriptEngineCache());
  commonDataManager_ = systemController->GetCommonDataManager();
}

StgPackageScriptManager::StgPackageScriptManager(StgSystemController* controller) {
  systemController_ = controller;
  make.emplace([this](int type) { return create_script(type); });
  objectManager_ = std::make_unique<DxScriptObjectManager>(&context());
  watch(*objectManager_);
}

StgPackageScriptManager::~StgPackageScriptManager() { group_.stop_loading(); }

void StgPackageScriptManager::Work() {
  if (!IsError()) StgControlScriptManager::run_all();
  if (IsError()) return systemController_->GetSystemInformation()->SetError(LoadError());
  objectManager_->WorkObject();
}

void StgPackageScriptManager::Render() { objectManager_->RenderObject(); }

std::shared_ptr<ManagedScript> StgPackageScriptManager::create_script(int type) {
  std::shared_ptr<ManagedScript> res;
  switch (type) {
  case StgPackageScript::TYPE_PACKAGE_MAIN:
    res = std::make_unique<StgPackageScript>(systemController_->GetPackageController());
    break;
  default: break;
  }
  if (res != nullptr) {
    res->SetObjectManager(objectManager_);
    res->SetScriptManager(this);
  }
  return res;
}

StgPackageScript::StgPackageScript(StgPackageController* packageController):
  StgControlScript(packageController ? packageController->GetSystemController() : nullptr) {
  register_stg_package_bindings(*this);
  typeScript_        = TYPE_PACKAGE_MAIN;
  packageController_ = packageController;
}

StgStageScriptManager::StgStageScriptManager(StgStageController* stageController) {
  stage_error.emplace([stageController] {
    auto info = stageController->GetSystemInformation();
    return info && info->IsError();
  });
  stageController_ = stageController;
  objManager_      = stageController_->GetMainObjectManager();
  make.emplace([this](int type) { return create_script(type); });
  on_error.emplace([this](auto const& error) { stageController_->GetSystemInformation()->SetError(error); });
  idPlayerScript_ = ID_INVALID;
  idItemScript_   = ID_INVALID;
  idShotScript_   = ID_INVALID;
}

StgStageScriptManager::~StgStageScriptManager() { group_.stop_loading(); }

std::shared_ptr<ManagedScript> StgStageScriptManager::create_script(int type) {
  std::shared_ptr<ManagedScript> res = nullptr;
  switch (type) {
  case StgStageScript::TYPE_STAGE : res = std::make_unique<StgStageScript>(stageController_); break;
  case StgStageScript::TYPE_SYSTEM: res = std::make_unique<StgStageSystemScript>(stageController_); break;
  case StgStageScript::TYPE_ITEM  : res = std::make_unique<StgStageItemScript>(stageController_); break;
  case StgStageScript::TYPE_SHOT  : res = std::make_unique<StgStageShotScript>(stageController_); break;
  case StgStageScript::TYPE_PLAYER: res = std::make_unique<StgStagePlayerScript>(stageController_); break;
  default                         : break;
  }
  if (res != nullptr) { res->SetScriptManager(stageController_->GetScriptManagerP()); }
  return res;
}

std::shared_ptr<ManagedScript> StgStageScriptManager::GetItemScript() {
  if (idItemScript_ == StgControlScriptManager::ID_INVALID) return {};
  auto res = GetScript(idItemScript_);
  return res != nullptr && res->IsLoad() ? res : std::shared_ptr<ManagedScript>{};
}

std::shared_ptr<ManagedScript> StgStageScriptManager::GetShotScript() {
  if (idShotScript_ == StgControlScriptManager::ID_INVALID) return {};
  auto res = GetScript(idShotScript_);
  return res != nullptr && res->IsLoad() ? res : std::shared_ptr<ManagedScript>{};
}

void MotionState::stage_Move(bool selected) {
  using Context = engine::stg::MotionContext;
  auto resolve  = [this](int id) -> Context::Point {
    auto* obj = stage_->GetMainObjectManager()->Movement(id);
    if (!obj) return {};
    return engine::stg::Position{obj->GetPositionX(), obj->GetPositionY()};
  };
  auto player = [this]() -> Context::Point {
    auto p = stage_->GetPlayerObject();
    if (p == nullptr) return {};
    return engine::stg::Position{p->GetX(), p->GetY()};
  };
  auto attract = [this](unsigned id) {
    auto& objects = stage_->GetItemManager()->Objects();
    return bool(objects.items_.flags[objects.Index(id)].attract);
  };
  Context context{resolve, player, +[] { return true; }, attract};
  if (selected) prepare_item(context);
  else step(context);
}

struct StgStageScriptObjectManager::Batch {
  ShotExtras                            extras;
  MotionDomain                          plans, items;
  engine::world::PagedRows<MotionState> item_motion;
  std::vector<MotionState>              shot_motion;
  bool                                  active{};
};

auto StgStageScriptObjectManager::Extras() -> ShotExtras& { return batch_->extras; }

static_assert(StgStageScript::OBJ_LOOSE_LASER == StgStageScript::OBJ_SHOT + int(ShotView::Beam::loose));
static_assert(StgStageScript::OBJ_STRAIGHT_LASER == StgStageScript::OBJ_SHOT + int(ShotView::Beam::straight));
static_assert(StgStageScript::OBJ_CURVE_LASER == StgStageScript::OBJ_SHOT + int(ShotView::Beam::curve));

int StgStageScriptObjectManager::AddNormal(std::int64_t owner, bool active, ShotView::Beam form) {
  auto pri = engine::stg::normalized_layer(
    stageController_->GetStageInformation()->GetShotObjectPriority(), GetRenderBucketCapacity()
  );
  return insert_shot(owner, active, pri, form);
}

int StgStageScriptObjectManager::insert_shot(std::int64_t owner, bool active, double pri, ShotView::Beam form) {
  EnsureSpace();
  auto id = world_.insert(engine::world::Kind::shot);
  detach(id);
  legacy_[id] = nullptr;
  auto i      = shots_.append({id, owner, ShotView::OWNER_ENEMY, DirectGraphics::MODE_BLEND_NONE, pri, false}, form);
  world_.relocate(id, i);
  ++totalObjectCreateCount_;
  batch_->shot_motion.emplace_back(stageController_).BindMotion(batch_->plans, id, form == ShotView::Beam::normal);
  if (active) ActivateObject(static_cast<int>(id), true);
  return int(id);
}

void StgStageScriptObjectManager::stageReleaseShot(unsigned id) {
  auto  i      = Index(id);
  auto& extras = batch_->extras;
  if (auto* ref = extras.contacts.find(id)) (*ref)->retire();
  batch_->shot_motion[i].DetachMotion(true);
  shots_.erase(i);
  extras.contacts.erase(id);
  extras.records.erase(id);
  extras.curves.erase(id);
  if (auto* children = extras.pending.find(id)) {
    auto remaining = std::move(*children);
    extras.pending.erase(id);
    if (!world_.pinned(id, Ticket(id)))
      remaining.remaining([&](auto const& v) {
        if (id != v.id && Same(v.id, v.ticket)) DeleteObject(v.id);
      });
    else extras.retired.owners.push_back({id, Ticket(id), std::move(remaining)});
  }
}

void StgStageScriptObjectManager::TickShot(int id) { ShotView(*this, id).Work(); }

MotionState* StgStageScriptObjectManager::Movement(int id, Slot slot) {
  if (slot.kind() == engine::world::Kind::shot) return &batch_->shot_motion[slot.row];
  if (slot.kind() == engine::world::Kind::item) return &batch_->item_motion[slot.row];
  auto* base = Legacy(id, slot);
  return as_stg<MotionState>(base);
}

double StgStageScriptObjectManager::stageBodyAxis(int id, bool y, std::optional<double> set) {
  auto const slot     = Resolve(id);
  auto*      movement = Movement(id, slot);
  if (!movement) return 0.;
  auto& mover = *movement;
  if (set) SetAxis(mover, slot, y, *set);
  return y ? mover.GetPositionY() : mover.GetPositionX();
}

void StgStageScriptObjectManager::stageCompactBodies(bool clear) {
  if (clear) {
    batch_->shot_motion.clear();
    batch_->item_motion.clear();
    batch_->extras = {};
    return;
  }
  SweepShots(Extras().retired);
  items_.compact(world_, batch_->item_motion);
  shots_.compact(world_, batch_->shot_motion);
}

int StgStageScriptObjectManager::AddItem(int type, std::int64_t owner) {
  EnsureSpace();
  auto id = world_.insert(engine::world::Kind::item);
  detach(id);
  legacy_[id]  = nullptr;
  auto&  mover = batch_->item_motion.emplace_back(stageController_);
  auto   info  = stageController_->GetStageInformation();
  double pri   = engine::stg::normalized_layer(info->GetItemObjectPriority(), GetRenderBucketCapacity());
  auto   i = items_.append({id, owner, type, DirectGraphics::MODE_BLEND_ALPHA, pri, type == StgItemManager::ITEM_USER});
  world_.relocate(id, i);
  ++totalObjectCreateCount_;
  auto pattern = StgMovePattern(&mover, StgMovePattern::TYPE_OTHER);
  if (type == StgItemManager::ITEM_BONUS) {
    pattern.SetItemMoveType(StgMovePattern::MOVE_TOPLAYER);
    items_.score[i] = info->GetGraze() / 40 * 10 + 300;
  } else if (type == StgItemManager::ITEM_SCORE) {
    pattern.SetItemMoveType(StgMovePattern::MOVE_SCORE);
    items_.flags[i].permit = false;
  } else if (type != StgItemManager::ITEM_USER) {
    pattern.SetItemMoveType(StgMovePattern::MOVE_TOPOSITION_A);
    if (type == StgItemManager::ITEM_POWER || type == StgItemManager::ITEM_POWER_S) items_.score[i] = 10;
  }
  mover.SetPattern(pattern);
  mover.BindMotion(batch_->items, id, true);
  return int(id);
}

void StgStageScriptObjectManager::stageReleaseItem(unsigned row) {
  batch_->item_motion[row].DetachMotion(true);
  items_.erase(row);
}

void StgStageScriptObjectManager::TickItem(int id) {
  if (auto* items = stageController_ ? stageController_->GetItemManager() : nullptr) items->Tick(id);
}

void StgStageScriptObjectManager::stageWorkActive() {
  using namespace engine::ecs;
  auto* ctx     = context().jobs ? &context() : nullptr;
  auto* manager = stageController_ ? stageController_->GetShotManager() : nullptr;
  auto* tap     = context().trace;
  if (!ctx || !manager || batch_->active || manager->EventsEnabled() || (tap && tap->scalar)) {
    {
      bool const trace = context().trace != nullptr;
      work_active(trace, [&](unsigned id, engine::world::Handle ticket, engine::world::Kind kind, Entry& obj) {
        using K = engine::world::Kind;
        if (trace) {
          if (Body(id))
            context().trace->body(
              id,
              ticket.generation,
              {stageBodyAxis(static_cast<int>(id), false), stageBodyAxis(static_cast<int>(id), true)}
            );
          int code = kind == K::sprite ? DxScript::OBJ_SPRITE_2D
                   : kind == K::shot   ? shot_type(static_cast<int>(id))
                   : kind == K::item   ? item_code
                   : obj               ? obj->GetObjectType()
                                       : -1;
          context().trace->mark(Trace::work, id, code);
        }
        if (kind == K::shot) TickShot(static_cast<int>(id));
        else if (kind == K::item) TickItem(static_cast<int>(id));
        else if (obj != nullptr) obj->Work();
      });
    }

    return;
  }
  auto* profile = context().profile;
  auto  submit  = [&](Motion& pool, bool item) {
    auto*                pending = &pool;
    auto                 n       = pending->selected();
    auto                 r       = manager->GetShotAutoDeleteClipRect();
    engine::simd::Bounds bounds{double(r.left), double(r.top), double(r.right), double(r.bottom)};
    if (item) {
      auto* graphics = &context();
      bounds         = {
        -64.,
        -std::numeric_limits<double>::infinity(),
        graphics->GetScreenWidth() + 64.,
        graphics->GetScreenHeight() + 64.
      };
    }
    auto parallel = pending->run_selected(ctx->plan, bounds, ctx->jobs);
    if (profile) {
      profile->moved    += n;
      profile->parallel += parallel;
    }
    for (auto const& ev: pending->exceptions()) {
      if (item) {
        if (Item(ev.handle.id) && pending->slot(ev.handle))
          stageController_->GetItemManager()->Clip(static_cast<int>(ev.handle.id));
        continue;
      }
      if (Shot(ev.handle.id) && pending->slot(ev.handle))
        ShotView(*this, static_cast<int>(ev.handle.id)).check_end(ev.notified);
    }
  };
  auto fallback = [&](auto index, int type, bool motion, bool body) {
    if (profile) {
      ++profile->deferred;
      if (unsigned(type) < profile->slowTypes.size()) ++profile->slowTypes[type];
      if (motion) ++profile->motionFallback;
    }
    if (!body) {
      auto keep = GetObject(static_cast<int>(world_.ordered(index)));
      if (keep != nullptr && !keep->IsDeleted()) keep->Work();
    }
  };
  auto mark = [&](auto id, int type, bool body) {
    context().trace->mark(Trace::work, id, type);
    if (body) tap->body(id, Ticket(id).generation, {stageBodyAxis(id, false), stageBodyAxis(id, true)});
  };
  auto position = [](auto& moving) {
    context().trace->mark(
      Trace::position,
      std::bit_cast<std::uint64_t>(moving.GetPositionX()),
      std::bit_cast<std::uint64_t>(moving.GetPositionY())
    );
  };
  auto events = [&] { return manager->EventsEnabled(); };
  if (profile) profile->passive += world_.size() - world_.count(false);
  engine::stg::ObjectKinds kinds{DxScript::OBJ_SPRITE_2D, item_code, StgStageScript::OBJ_SHOT};
  auto                     walk = [&]<bool trace>() {
    engine::stg::advance_objects<trace>(world_, *this, *batch_, kinds, events, submit, fallback, mark, position);
  };
  if (tap) walk.operator()<true>();
  else walk.operator()<false>();
}

StgStageScriptObjectManager::StgStageScriptObjectManager(StgStageController* stageController) {
  batch_ = std::make_unique<Batch>();
  device = &context();
  watch(*this);
  retire_shot.emplace([this](unsigned id) { stageReleaseShot(id); });
  retire_item.emplace([this](unsigned row) { stageReleaseItem(row); });
  compact_bodies.emplace([this](bool all) { stageCompactBodies(all); });
  active_step.emplace([this] { stageWorkActive(); });
  body_axis.emplace([this](int id, bool y, std::optional<double> v) { return stageBodyAxis(id, y, v); });
  attached.emplace([this](Entry const& obj) {
    if (auto* move = as_stg<MotionState>(obj.get())) move->BindMotion(batch_->plans, obj->GetObjectID(), false);
  });

  shot_code        = StgStageScript::OBJ_SHOT;
  item_code        = StgStageScript::OBJ_ITEM;
  stageController_ = stageController;
  SetMaxObject(256 * 256);
  idObjPlayer_ = DxScript::ID_INVALID;
}

StgStageScriptObjectManager::~StgStageScriptObjectManager() {
  for (unsigned id = 0; id < batch_->plans.movers.size(); ++id)
    if (auto* ref = Extras().contacts.find(id)) (*ref)->retire();
  if (idObjPlayer_ != DxScript::ID_INVALID) {
    auto obj = as_stg_shared<StgPlayerObject>(GetObject(idObjPlayer_));
    if (obj != nullptr) obj->Clear();
  }
}

int StgStageScriptObjectManager::CreatePlayerObject() {
  std::shared_ptr<StgPlayerObject> objPlayer = std::make_unique<StgPlayerObject>(stageController_);
  idObjPlayer_                               = AddObject(objPlayer);
  return idObjPlayer_;
}

StgStageScript::StgStageScript(StgStageController* stageController):
  StgControlScript(stageController ? stageController->GetSystemController() : nullptr) {
  stageController_ = stageController;
  typeScript_      = TYPE_STAGE;
  register_stg_stage_bindings(*this);
  if (!stageController) return;
  std::shared_ptr<StgStageInformation> info = stageController_->GetStageInformation();
  if (!info) return;
  mt_                                  = info->GetMersenneTwister();
  scriptManager_                       = stageController_->GetScriptManagerP();
  StgStageScriptManager* scriptManager = static_cast<StgStageScriptManager*>(scriptManager_);
  if (scriptManager) SetObjectManager(scriptManager->GetObjectManager());
}

int& StgStageScript::delay_blend() { return stageController_->GetShotManager()->delay_blend; }

std::shared_ptr<StgStageScriptObjectManager> StgStageScript::GetStgObjectManager() {
  if (!scriptManager_) return {};
  StgStageScriptManager*                       scriptManager = static_cast<StgStageScriptManager*>(scriptManager_);
  std::shared_ptr<StgStageScriptObjectManager> objectManager = scriptManager->GetObjectManager();
  return objectManager;
}

StgStageSystemScript::StgStageSystemScript(StgStageController* stageController): StgStageScript(stageController) {
  typeScript_ = TYPE_SYSTEM;
  register_stg_stagesystem_constants(*this);
}

StgStageItemScript::StgStageItemScript(StgStageController* stageController): StgStageScript(stageController) {
  typeScript_ = TYPE_ITEM;
  register_stg_stageitem_constants(*this);
}

StgStageShotScript::StgStageShotScript(StgStageController* stageController): StgStageScript(stageController) {
  typeScript_ = TYPE_SHOT;
  register_stg_stageshot_bindings(*this);
}

StgStagePlayerScript::StgStagePlayerScript(StgStageController* stageController): StgStageScript(stageController) {
  typeScript_ = TYPE_PLAYER;
  register_stg_stageplayer_bindings(*this);
}

std::shared_ptr<StgPlayerObject> StgStageScript::PlayerForLeaf() {
  return stageController_ ? stageController_->GetPlayerObject() : nullptr;
}

MotionState* StgStageScript::cast_motion(dx::Object* obj) noexcept { return as_stg<MotionState>(obj); }

double
object_leaf(NumericBinding binding, void* owner, double const* args, engine::world::SlotGuard* guard, unsigned tag) {
  return object_leaf_dispatch<DxScript, StgStageScript, StgStageScriptObjectManager>(binding, owner, args, guard, tag);
}
}  // namespace engine::stg::game
