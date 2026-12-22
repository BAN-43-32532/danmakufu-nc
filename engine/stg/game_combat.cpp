module dnc.engine.stg.game;
import std;

namespace engine::stg::game {
auto StgIntersectionTarget::as_player_target() noexcept -> StgIntersectionTarget_Player* {
  return player_target_ ? static_cast<StgIntersectionTarget_Player*>(this) : nullptr;
}

auto StgIntersectionObject::as_dx_object() noexcept -> DxScriptObjectBase* {
  switch (kind_) {
  case Kind::enemy : return as_enemy();
  case Kind::player: return static_cast<StgPlayerObject*>(this);
  case Kind::spell : return as_player_spell();
  default          : return nullptr;
  }
}

auto StgIntersectionObject::as_enemy() noexcept -> StgEnemyObject* {
  return kind_ == Kind::enemy ? static_cast<StgEnemyObject*>(this) : nullptr;
}

auto StgIntersectionObject::as_shot_contact() noexcept -> ShotContact* {
  return kind_ == Kind::shot ? static_cast<ShotContact*>(this) : nullptr;
}

auto StgIntersectionObject::as_player_spell() noexcept -> StgPlayerSpellObject* {
  return kind_ == Kind::spell ? static_cast<StgPlayerSpellObject*>(this) : nullptr;
}

void StgIntersectionObject::dispatch_hit(
  std::shared_ptr<StgIntersectionTarget> const& own,
  std::shared_ptr<StgIntersectionTarget> const& other
) {
  switch (kind_) {
  case Kind::silent  : return;
  case Kind::observer: return static_cast<ContactObserver*>(this)->on_contact(own, other);
  case Kind::enemy   : return static_cast<StgEnemyObject*>(this)->Intersect(own, other);
  case Kind::shot    : return static_cast<ShotContact*>(this)->Intersect(own, other);
  case Kind::spell   : return static_cast<StgPlayerSpellObject*>(this)->Intersect(own, other);
  case Kind::player  : return static_cast<StgPlayerObject*>(this)->Intersect(own, other);
  }
}

StgIntersectionManager::StgIntersectionManager(int width, int height):
  space_([&] {
    auto* graphics = &context();
    return collision::Extent{
      double(width ? width : graphics->GetScreenWidth()), double(height ? height : graphics->GetScreenHeight())
    };
  }()) {}

namespace {
using Target = std::shared_ptr<StgIntersectionTarget>;

auto geometry(Target const& t) -> collision::Circle {
  auto& c = static_cast<StgIntersectionTarget_Circle*>(t.get())->GetCircle();
  return {c.GetX(), c.GetY(), c.GetR()};
}

auto segment(Target const& t) -> collision::Segment {
  auto& l = static_cast<StgIntersectionTarget_Line*>(t.get())->GetLine();
  return {
    {l.GetX1(), l.GetY1()},
    {l.GetX2(), l.GetY2()},
    l.GetWidth()
  };
}

auto identity(Target const& t) -> std::uint64_t {
  if (t->world) return (std::uint64_t(t->generation.generation) << 32U) | unsigned(t->normal);
  auto obj = t->GetObject();
  if (auto* shell = obj ? obj->as_dx_object() : nullptr)
    return (std::uint64_t(shell->trace_generation) << 32U) | unsigned(shell->GetObjectID());
  return ~std::uint64_t{};
}

void deliver(Target const& targetA, Target const& targetB) {
  auto* tap = context().trace;
  auto  a = tap ? identity(targetA) : 0, b = tap ? identity(targetB) : 0;
  auto* world = targetA->world;
  auto  id    = targetA->normal;
  if (
    world
    && targetA->GetTargetType() == StgIntersectionTarget::TYPE_PLAYER_SHOT
    && targetB->GetTargetType() == StgIntersectionTarget::TYPE_ENEMY
    && world->Same(id, targetA->generation)
    && world->Shot(id)
    && !world->Extras().contacts.find(id)
  ) {
    auto enemy = targetB->GetObject();
    int  other = enemy != nullptr ? enemy->GetDxScriptObjectID() : -1;
    if (tap) {
      tap->observe(Trace::hit, a, b);
      context().trace->mark(Trace::hit, -1, other);
    }
    ShotView(*world, id).Intersect(targetA, targetB);
    auto& state = world->Extras().records.get(id);
    state.SetIntersected();
    if (enemy != nullptr) {
      state.AddIntersectedId(other);
      if (tap) {
        tap->observe(Trace::hit, b, a);
        context().trace->mark(Trace::hit, other, -1);
      }
      enemy->dispatch_hit(targetB, targetA);
      if (enemy != nullptr) {
        enemy->SetIntersected();
        if (world->Same(id, targetA->generation)) enemy->AddIntersectedId(-1);
      }
    }
    return;
  }
  std::shared_ptr<StgIntersectionObject> objA = targetA->GetObject();
  std::shared_ptr<StgIntersectionObject> objB = targetB->GetObject();
  if (objA != nullptr) {
    if (tap) {
      tap->observe(Trace::hit, a, b);
      context().trace->mark(
        Trace::hit, objA->GetDxScriptObjectID(), objB != nullptr ? objB->GetDxScriptObjectID() : -1
      );
    }
    objA->dispatch_hit(targetA, targetB);
    if (objA != nullptr) objA->SetIntersected();
    if (objA != nullptr && objB != nullptr) {
      int idObject = objB->GetDxScriptObjectID();
      objA->AddIntersectedId(idObject);
    }
  }
  if (objB != nullptr) {
    if (tap) {
      tap->observe(Trace::hit, b, a);
      context().trace->mark(
        Trace::hit, objB->GetDxScriptObjectID(), objA != nullptr ? objA->GetDxScriptObjectID() : -1
      );
    }
    objB->dispatch_hit(targetB, targetA);
    if (objB != nullptr) objB->SetIntersected();
    if (objB != nullptr && objA != nullptr) {
      int idObject = objA->GetDxScriptObjectID();
      objB->AddIntersectedId(idObject);
    }
  }
}
}  // namespace

void StgIntersectionManager::Work() {
  // A script can register an absolute enemy circle, then close its boss
  // before collision work. The circle still consumes player shots this
  // frame. Detach the retired receiver, never resolve a recycled object ID.
  for (auto& entry: slots_ | std::views::take(used_)) {
    if (!entry.relative) {
      auto const pin = entry.object.lock();
      if (auto* enemy = pin ? pin->as_enemy() : nullptr; enemy && enemy->IsDeleted()) entry.object.reset();
    }
    entry.detached = entry.object.expired();
  }
  using enum collision::OwnerKind;
  auto valid = [&](Owner owner) {
    auto attached = [](auto& target) { return target->GetObject() != nullptr; };
    auto resolve  = [](auto& object) { return object ? object->as_dx_object() : nullptr; };
    return engine::stg::live_endpoint(owner, world, std::span(slots_).first(used_), attached, resolve);
  };
  auto view = [&](Owner owner, unsigned side) -> Target {
    if (owner.kind == legacy_slot && slots_[owner.slot].relative != nullptr) return slots_[owner.slot].relative;
    auto& t = views_[side];
    if (t == nullptr) t = std::make_unique<StgIntersectionTarget_Circle>();
    t->SetTargetType(int(owner.target_type));
    t->obj_ = Weak{};
    if (owner.kind == legacy_slot) t->obj_ = slots_[owner.slot].object;
    t->world      = owner.kind == world_shot ? world : nullptr;
    t->normal     = owner.kind == world_shot ? int(owner.id) : -1;
    t->generation = {owner.generation};
    return t;
  };
  auto revision = [&] { return StgIntersectionTarget::revision + (world ? world->collision_revision() : 0); };
  auto hit      = [&](Owner a, Owner b, engine::stg::TargetKind) {
    auto before = StgIntersectionTarget::revision;
    deliver(view(a, 0), view(b, 1));
    if (before == StgIntersectionTarget::revision) return;
    for (unsigned i = 0; i < used_; ++i) {
      auto& slot = slots_[i];
      auto& t    = slot.relative;
      if (t == nullptr) continue;
      for (auto index: slot.indices) {
        auto changed = t->GetShape() == StgIntersectionTarget::SHAPE_CIRCLE ? space_.update(index, geometry(t))
                                                                            : space_.update(index, segment(t));
        if (!changed) continue;
      }
    }
  };
  auto* ctx   = context().jobs ? &context() : nullptr;
  auto  stats = space_.check_target_list(ctx ? ctx->plan : fallback_, hit, valid, revision);
  if (auto* profile = context().profile) {
    profile->candidates += stats.candidates;
    profile->batches    += stats.batches;
  }
  if (observing) registrations = stats.registrations;
  for (unsigned i = 0; i < used_; ++i) {
    slots_[i].relative = nullptr;
    slots_[i].object   = Weak{};
    slots_[i].indices.clear();
  }
  used_ = 0;
}

void StgIntersectionManager::AddTarget(Target const& target) {
  if (!target) return;
  auto     type  = target->GetTargetType();
  unsigned flags = collision::enemy_to_player | collision::enemy_to_shot;
  if (auto* player = target ? target->as_player_target() : nullptr)
    flags = player->IsGraze() ? collision::player_graze : 0;
  auto owner = slot(target->GetObject(), type, flags, target);
  if (target->GetShape() == StgIntersectionTarget::SHAPE_CIRCLE) AddTarget(geometry(target), owner);
  else AddTarget(segment(target), owner);
}

void StgIntersectionManager::AddEnemyTargetToShot(collision::Circle c, Weak const& obj) {
  AddTarget(c, obj, StgIntersectionTarget::TYPE_ENEMY, collision::enemy_to_shot);
}

void StgIntersectionManager::AddEnemyTargetToPlayer(collision::Circle c, Weak const& obj) {
  AddTarget(c, obj, StgIntersectionTarget::TYPE_ENEMY, collision::enemy_to_player);
}

bool StgIntersectionManager::IsIntersected(StgShapes const& a, StgShapes const& b) {
  return engine::stg::IntersectionSpace::is_intersected(a, b);
}

void StgIntersectionObject::ClearIntersectionRelativeTarget() {
  auto* data = boxes_.Find();
  if (!data) return;
  for (auto& target: data->targets) target->SetObject({});
  data->targets.clear();
}

void StgIntersectionObject::AddIntersectionRelativeTarget(std::shared_ptr<StgIntersectionTarget> const& target) {
  if (!target) return;
  auto* data = &boxes_.Get();
  data->targets.push_back(target);
  int shape = target->GetShape();
  if (shape == StgIntersectionTarget::SHAPE_CIRCLE) {
    data->circles.push_back(geometry(target));
  } else if (shape == StgIntersectionTarget::SHAPE_LINE) {
    data->lines.push_back(segment(target));
  }
}

void StgIntersectionObject::UpdateIntersectionRelativeTarget(int posX, int posY, double) {
  int   iCircle = 0;
  auto* data    = boxes_.Find();
  if (!data) return;
  for (auto& target: data->targets) {
    if (target->GetShape() != StgIntersectionTarget::SHAPE_CIRCLE) continue;
    auto* shape  = static_cast<StgIntersectionTarget_Circle*>(target.get());
    auto  org    = data->relative(iCircle++, {posX, posY});
    auto  circle = shape->GetCircle();
    circle.SetX(number<float>(org.x));
    circle.SetY(number<float>(org.y));
    shape->SetCircle(circle);
  }
}

void StgIntersectionObject::RegistIntersectionRelativeTarget(StgIntersectionManager* manager) {
  if (auto* data = boxes_.Find())
    for (auto& target: data->targets) manager->AddTarget(target);
}

int StgIntersectionObject::GetDxScriptObjectID() {
  if (auto* objEnemy = as_enemy()) return objEnemy->GetObjectID();
  return DxScript::ID_INVALID;
}

std::shared_ptr<StgIntersectionObject> StgIntersectionTarget::GetObject() {
  if (!world) return obj_.lock();
  if (!world->Same(normal, generation)) return {};
  return world->Hit(normal, true);
}

StgEnemyManager::StgEnemyManager(StgStageController* stageController) { stageController_ = stageController; }

StgEnemyManager::~StgEnemyManager() {
  for (auto& obj: roster_.entries)
    if (obj != nullptr) obj->ClearEnemyObject();
}

void StgEnemyManager::Work() {
  roster_.sweep([](auto& obj) { return obj->IsDeleted(); }, [](auto& obj) { obj->ClearEnemyObject(); });
}

void StgEnemyManager::RegistIntersectionTarget() {
  roster_.each([](auto& obj) { return obj->IsDeleted(); }, [](auto& obj) {
    obj->ClearIntersectedIdList();
    obj->RegistIntersectionTarget();
  });
}

bool StgEnemyManager::SetBossSceneObject(std::shared_ptr<StgEnemyBossSceneObject> obj) {
  return engine::stg::assign_boss(objBossScene_, obj);
}

std::shared_ptr<StgEnemyBossSceneObject> StgEnemyManager::GetBossSceneObject() {
  if (engine::stg::active_boss(objBossScene_)) return objBossScene_;
  return nullptr;
}

StgEnemyObject::~StgEnemyObject() = default;

StgEnemyObject::StgEnemyObject(StgStageController* stageController):
  DxScriptPrimitiveObject2D(Shape::sprite), StgMoveObject(stageController), StgIntersectionObject(Kind::enemy) {
  actor = true;
  axis.emplace([this](bool y, double v) { (y ? posY_ : posX_) = v; });
  tick.emplace([this] { simulate(); });
  stg_tag          = StgTag::enemy;
  typeObject_      = StgStageScript::OBJ_ENEMY;
  stageController_ = stageController;
  SetRenderPriority(0.40);
}

void StgEnemyObject::simulate() {
  ClearIntersected();
  core_.intersected_player_shot_count = 0;
  stage_Move();
}

void StgEnemyObject::stage_Move() {
  StgMoveObject::stage_Move();
  SetX(posX_);
  SetY(posY_);
}

void StgEnemyObject::stage_AddRelativeIntersection() {
  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  UpdateIntersectionRelativeTarget(number<int>(posX_), number<int>(posY_), 0);
  RegistIntersectionRelativeTarget(intersectionManager);
}

void StgEnemyObject::Activate() {}

void StgEnemyObject::Intersect(
  std::shared_ptr<StgIntersectionTarget> const&,
  std::shared_ptr<StgIntersectionTarget> const& otherTarget
) {
  double damage = 0;
  if (otherTarget->GetTargetType() == StgIntersectionTarget::TYPE_PLAYER_SHOT) {
    auto* w  = otherTarget->world;
    int   id = otherTarget->normal;
    bool  spell{};
    if (w) {
      if (!w->Same(id, otherTarget->generation) || !w->Shot(id)) return;
      auto row = w->Index(id);
      damage   = w->shots_.damage[row];
      spell    = w->shots_.rules[row].spell;
    } else {
      auto  target = otherTarget->GetObject();
      auto* shot   = target ? target->as_shot_contact() : nullptr;
      if (!shot) return;
      damage = shot->GetDamage();
      spell  = shot->IsSpellFactor();
    }
    using Hit = engine::stg::EnemyCore::Hit;
    core_.apply_hit(spell ? Hit::spell_shot : Hit::shot, damage);
  } else if (otherTarget->GetTargetType() == StgIntersectionTarget::TYPE_PLAYER_SPELL) {
    auto  target = otherTarget->GetObject();
    auto* spell  = target ? target->as_player_spell() : nullptr;
    core_.apply_hit(engine::stg::EnemyCore::Hit::spell, spell ? spell->GetDamage() : 0);
  } else core_.apply_hit(engine::stg::EnemyCore::Hit::other, 0);
}

void StgEnemyObject::RegistIntersectionTarget() { stage_AddRelativeIntersection(); }

std::shared_ptr<StgEnemyObject> StgEnemyObject::GetOwnObject() {
  return as_stg_shared<StgEnemyObject>(stageController_->GetMainRenderObject(idObject_));
}

StgEnemyBossObject::~StgEnemyBossObject() = default;

StgEnemyBossObject::StgEnemyBossObject(StgStageController* stageController): StgEnemyObject(stageController) {
  typeObject_ = StgStageScript::OBJ_ENEMY_BOSS;
}

StgEnemyBossSceneObject::StgEnemyBossSceneObject(StgStageController* stageController) {
  stg_tag          = StgTag::boss_scene;
  stageController_ = stageController;
  tick.emplace([this] { simulate(); });
  typeObject_ = StgStageScript::OBJ_ENEMY_BOSS_SCENE;
  bVisible_   = false;
}

bool StgEnemyBossSceneObject::stage_NextStep() {
  auto* scripts = stageController_->GetScriptManagerP();
  using Event   = engine::stg::BossEvent;
  return scene_.next([&](Event e) {
    scripts->RequestEventAll(e == Event::end ? StgStageScript::EV_END_BOSS_STEP : StgStageScript::EV_START_BOSS_STEP);
  }, [&](auto const& old, auto i, auto life) {
    auto obj = scene_.active->GetEnemyObjectList()[i];
    obj->SetLife(life);
    if (old != nullptr && i < old->GetEnemyObjectList().size()) {
      auto prev = old->GetEnemyObjectList()[i];
      obj->SetPositionX(prev->GetPositionX());
      obj->SetPositionY(prev->GetPositionY());
    }
    stageController_->GetMainObjectManager()->ActivateObject(obj->GetObjectID(), true);
  }, [&](auto id) { scripts->StartScript(id); });
}

void StgEnemyBossSceneObject::simulate() {
  using Event  = engine::stg::BossEvent;
  auto enemies = [&]() -> auto& { return scene_.active->GetEnemyObjectList(); };
  scene_.work(
    {[&](Event e) {
    stageController_->GetScriptManagerP()->RequestEventAll(
      e == Event::timeout ? StgStageScript::EV_TIMEOUT : StgStageScript::EV_GAIN_SPELL
    );
  },
     [&] {
    for (auto& obj: enemies()) obj->SetLife(0);
  },
     [&] { return std::ranges::any_of(enemies(), [](auto& obj) { return obj->GetLife() > 0; }); },
     [&] { return std::ranges::any_of(enemies(), [](auto& obj) { return !obj->IsDeleted(); }); }},
    [&] { return stage_NextStep(); },
    [&] {
    auto* manager = stageController_->GetEnemyManager();
    stageController_->GetMainObjectManager()->DeleteObject(idObject_);
    manager->SetBossSceneObject(nullptr);
  }
  );
}

void StgEnemyBossSceneObject::Activate() {
  if (!scene_.loaded) LoadAllScriptInThread();
  StgStageScriptManager*                       scriptManager = stageController_->GetScriptManagerP();
  std::shared_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
  for (int iStep = 0; std::cmp_less(iStep, scene_.steps.size()); iStep++) {
    for (int iData = 0; std::cmp_less(iData, scene_.steps[iStep].size()); iData++) {
      std::shared_ptr<StgEnemyBossSceneData> data     = scene_.steps[iStep][iData];
      std::int64_t                           idScript = data->GetScriptID();
      std::shared_ptr<ManagedScript>         script   = scriptManager->GetScript(idScript);
      if (script == nullptr)
        return scriptManager->SetError(std::format(L"Script not loaded: {}", data->GetPath().c_str()));
      if (!script->IsLoad()) {
        int count = 0;
        while (!script->IsLoad()) {
          if (count % 1000 == 999) {
            std::wstring log = std::format(
              L"StgEnemyBossSceneObject: Waiting for load. [{}, {}] {}",
              iStep,
              iData,
              PathProperty::ReduceModuleDirectory(data->GetPath()).c_str()
            );
            Logger::WriteTop(log);
          }
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
          count++;
        }
      }
      if (stageController_->GetSystemInformation()->IsError()) continue;
      std::vector<double> listLife;
      value               vLife = script->RequestEvent(StgStageScript::EV_REQUEST_LIFE);
      if (script->IsRealValue(vLife)) {
        double life = vLife.as_real();
        listLife.push_back(life);
      } else if (script->IsRealArrayValue(vLife)) {
        if (!std::in_range<int>(vLife.length_as_array())) return;
        int count = static_cast<int>(vLife.length_as_array());
        for (int iLife = 0; iLife < count; iLife++) {
          double life = vLife.index_as_array(iLife).as_real();
          listLife.push_back(life);
        }
      }
      if (listLife.size() == 0)
        return scriptManager->SetError(
          std::format(L"EV_REQUEST_LIFE must return a value. ({})", data->GetPath().c_str())
        );
      data->SetLifeList(listLife);
      value vTimer = script->RequestEvent(StgStageScript::EV_REQUEST_TIMER);
      if (script->IsRealValue(vTimer)) { data->SetOriginalSpellTimer(number<int>(vTimer.as_real() * STANDARD_FPS)); }
      value vSpell = script->RequestEvent(StgStageScript::EV_REQUEST_IS_SPELL);
      if (script->IsBooleanValue(vSpell)) { data->SetSpellCard(vSpell.as_boolean()); }
      {
        value vScore = script->RequestEvent(StgStageScript::EV_REQUEST_SPELL_SCORE);
        if (script->IsRealValue(vScore)) data->SetSpellScore(number<std::int64_t>(vScore.as_real()));
        value vLast = script->RequestEvent(StgStageScript::EV_REQUEST_IS_LAST_SPELL);
        if (script->IsBooleanValue(vLast)) data->SetLastSpell(vLast.as_boolean());
        value vDurable = script->RequestEvent(StgStageScript::EV_REQUEST_IS_DURABLE_SPELL);
        if (script->IsBooleanValue(vDurable)) data->SetDurable(vDurable.as_boolean());
      }
      std::vector<std::shared_ptr<StgEnemyBossObject>> listEnemyObject;
      for (int iEnemy = 0; std::cmp_less(iEnemy, listLife.size()); iEnemy++) {
        std::shared_ptr<StgEnemyBossObject> obj = std::make_unique<StgEnemyBossObject>(stageController_);
        if (objectManager->AddObject(obj, false) < 0) return scriptManager->SetError(L"Object pool exhausted");
        listEnemyObject.push_back(obj);
      }
      data->SetEnemyObjectList(listEnemyObject);
    }
  }
  stage_NextStep();
}

void StgEnemyBossSceneObject::AddData(int step, std::shared_ptr<StgEnemyBossSceneData> data) {
  scene_.add(step, std::move(data));
}

void StgEnemyBossSceneObject::LoadAllScriptInThread() {
  auto* scripts = stageController_->GetScriptManagerP();
  scene_.load([&](auto const& path) { return scripts->LoadScriptInThread(path, StgStageScript::TYPE_SYSTEM); });
}

int StgEnemyBossSceneData::GetEnemyBossIdInCreate() {
  if (countCreate_ >= listEnemyObject_.size()) { return -1; }
  std::shared_ptr<StgEnemyBossObject> obj = listEnemyObject_[countCreate_];
  countCreate_++;
  return obj->GetObjectID();
}

StgPlayerObject::~StgPlayerObject() = default;

StgPlayerObject::StgPlayerObject(StgStageController* stageController):
  DxScriptPrimitiveObject2D(Shape::sprite), StgMoveObject(stageController), StgIntersectionObject(Kind::player) {
  actor = true;
  axis.emplace([this](bool y, double v) { (y ? posY_ : posX_) = v; });
  tick.emplace([this] { simulate(); });
  stg_tag          = StgTag::player;
  stageController_ = stageController;
  typeObject_      = StgStageScript::OBJ_PLAYER;
  infoPlayer_      = std::make_unique<StgPlayerInformation>();
  RECT rcStgFrame  = stageController_->GetStageInformation()->GetStgFrameRect();
  int  stgWidth    = rcStgFrame.right - rcStgFrame.left;
  int  stgHeight   = rcStgFrame.bottom - rcStgFrame.top;
  SetRenderPriority(0.30);
  core_.clip = {0, 0, stgWidth, stgHeight};
  stage_InitializeRebirth();
}

void StgPlayerObject::stage_InitializeRebirth() {
  RECT rcStgFrame = stageController_->GetStageInformation()->GetStgFrameRect();
  int  stgWidth   = rcStgFrame.right - rcStgFrame.left;

  auto const center = stgWidth / 2;
  SetX(center);
  SetY(rcStgFrame.bottom - 48);
}

void StgPlayerObject::simulate() {
  auto* input   = &context();
  auto* scripts = stageController_->GetScriptManagerP();
  ClearIntersected();
  core_.tick(*infoPlayer_, {[&](int id) {
    value const args[]{script_->CreateRealValue(id)};
    script_->RequestEvent(StgStagePlayerScript::EV_HIT, args);
  }, [&] {
    if (listGrazedShot_.empty()) return;
    auto payload = ShotContact::GrazePayload(*script_, listGrazedShot_);
    script_->RequestEvent(StgStagePlayerScript::EV_GRAZE, payload);
    auto item = stageController_->GetScriptManagerR()->GetItemScript();
    if (item != nullptr) item->RequestEvent(StgStagePlayerScript::EV_GRAZE, payload);
  }, [&] { return input->GetVirtualKeyState(EDirectInput::KEY_BOMB) == KEY_PUSH; }, [&] { CallSpell(); }, [&] {
    stage_AddIntersection();
  }, [&] {
    auto boss = stageController_->GetEnemyManager()->GetBossSceneObject();
    if (boss == nullptr) return false;
    boss->AddPlayerShootDownCount();
    auto active = boss->GetActiveData();
    return active && active->IsLastSpell();
  }, [&] { scripts->RequestEventAll(StgStagePlayerScript::EV_PLAYER_SHOOTDOWN); }, [&](bool visible) {
    bVisible_ = visible;
  }, [&] { stage_InitializeRebirth(); }, [&] { scripts->RequestEventAll(StgStageScript::EV_PLAYER_REBIRTH); }});
  listGrazedShot_.clear();
}

void StgPlayerObject::Move() {
  if (core_.movable()) stage_Move();
}

void StgPlayerObject::stage_Move() {
  auto* input = &context();
  auto  key   = [&](int id) {
    auto state = input->GetVirtualKeyState(id);
    return state == KEY_PUSH || state == KEY_HOLD;
  };
  auto pos = core_.move(
    {posX_, posY_},
    {key(EDirectInput::KEY_LEFT),
     key(EDirectInput::KEY_RIGHT),
     key(EDirectInput::KEY_UP),
     key(EDirectInput::KEY_DOWN),
     key(EDirectInput::KEY_SLOWMOVE)}
  );
  SetX(pos.x);
  SetY(pos.y);
}

void StgPlayerObject::stage_AddIntersection() {
  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  UpdateIntersectionRelativeTarget(number<int>(posX_), number<int>(posY_), 0);
  RegistIntersectionRelativeTarget(intersectionManager);
}

bool StgPlayerObject::stage_IsValidSpell() {
  return core_.can_cast() && (objSpell_ == nullptr || objSpell_->IsDeleted());
}

void StgPlayerObject::CallSpell() {
  if (!stage_IsValidSpell()) return;
  if (!IsPermitSpell()) return;
  std::shared_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
  objSpell_                                                  = std::make_unique<StgPlayerSpellManageObject>();
  int   idSpell                                              = objectManager->AddObject(objSpell_);
  value vUse = script_->RequestEvent(StgStagePlayerScript::EV_REQUEST_SPELL);
  if (!script_->IsBooleanValue(vUse))
    return stageController_->GetSystemInformation()->SetError(L"@Event(EV_REQUEST_SPELL) must return a boolean value.");
  bool bUse = vUse.as_boolean();
  if (!bUse) {
    objSpell_ = nullptr;
    objectManager->DeleteObject(idSpell);
    return;
  }
  core_.accept_spell(*infoPlayer_);
  StgEnemyManager*                         enemyManager = stageController_->GetEnemyManager();
  std::shared_ptr<StgEnemyBossSceneObject> objBossScene = enemyManager->GetBossSceneObject();
  if (objBossScene != nullptr) { objBossScene->AddPlayerSpellCount(); }
  StgStageScriptManager* scriptManager = stageController_->GetScriptManagerP();
  scriptManager->RequestEventAll(StgStageScript::EV_PLAYER_SPELL);
}

void StgPlayerObject::Intersect(
  std::shared_ptr<StgIntersectionTarget> const& ownTarget,
  std::shared_ptr<StgIntersectionTarget> const& otherTarget
) {
  auto* own = ownTarget ? ownTarget->as_player_target() : nullptr;
  if (!own || !otherTarget) return;
  auto other = otherTarget->GetObject();
  core_.contact(
    static_cast<collision::TargetType>(otherTarget->GetTargetType()), own->IsGraze(), [&]() -> std::optional<int> {
    if (auto* shot = other ? other->as_shot_contact() : nullptr) return shot->GetObjectID();
    return {};
  }, [&]() -> std::optional<int> {
    if (auto* enemy = other ? other->as_enemy() : nullptr) return enemy->GetObjectID();
    return {};
  }, [&] {
    auto* shot  = other ? other->as_shot_contact() : nullptr;
    auto* world = otherTarget->world;
    if (!shot || !shot->IsValidGraze() || !world || !world->Same(otherTarget->normal, otherTarget->generation)) return;
    auto contact = world->Extras().contacts.find(otherTarget->normal);
    auto info    = stageController_ ? stageController_->GetStageInformation() : nullptr;
    if (!contact || !info) return;
    listGrazedShot_.push_back(*contact);
    info->AddGraze(1);
  }
  );
}

std::shared_ptr<StgPlayerObject> StgPlayerObject::GetOwnObject() {
  return as_stg_shared<StgPlayerObject>(stageController_->GetMainRenderObject(idObject_));
}

bool StgPlayerObject::IsPermitShot() { return !core_.forbid_shot; }

bool StgPlayerObject::IsPermitSpell() {
  return engine::stg::permit_spell(stageController_->GetEnemyManager()->GetBossSceneObject(), core_.forbid_spell);
}

bool StgPlayerObject::IsWaitLastSpell() {
  bool res = IsPermitSpell() && GetState() == STATE_HIT;
  return res;
}

StgPlayerSpellObject::StgPlayerSpellObject(StgStageController* stageController): StgIntersectionObject(Kind::spell) {
  stg_tag          = StgTag::player_spell;
  stageController_ = stageController;
  tick.emplace([this] { simulate(); });
  damage_     = 0;
  bEraseShot_ = true;
  life_       = 256 * 256 * 256;
}

void StgPlayerSpellObject::simulate() {
  if (IsDeleted()) return;
  if (life_ <= 0) {
    std::shared_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
    objectManager->DeleteObject(idObject_);
  }
}

void StgPlayerSpellObject::Intersect(
  std::shared_ptr<StgIntersectionTarget> const&,
  std::shared_ptr<StgIntersectionTarget> const& otherTarget
) {
  double damage    = 0;
  int    otherType = otherTarget->GetTargetType();
  switch (otherType) {
  case StgIntersectionTarget::TYPE_ENEMY     :
  case StgIntersectionTarget::TYPE_ENEMY_SHOT: damage = 1; break;
  default                                    : break;
  }
  life_ -= damage;
  life_  = std::max(life_, 0.);
}
}  // namespace engine::stg::game
