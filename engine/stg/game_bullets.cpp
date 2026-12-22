module dnc.engine.stg.game;
import std;

namespace engine::stg::game {
StgShotManager::StgShotManager(StgStageController* stageController) {
  stageController_    = stageController;
  listPlayerShotData_ = std::make_unique<StgShotDataList>();
  listEnemyShotData_  = std::make_unique<StgShotDataList>();
}

void StgShotManager::AddShot(ShotView obj) {
  if (std::exchange(obj.data.rules[obj.row].registered, true)) return;
  listObj_.push_back({obj.idObject_, obj.objects->RetainItem(obj.idObject_)});
}

void StgShotManager::Work() {
  auto& world = *stageController_->GetMainObjectManager();
  engine::stg::sweep_shots(listObj_, world);
}

void StgShotManager::Render(int targetPriority) {
  DirectGraphics* graphics = &context();
  graphics->SetZBufferEnable(false);
  graphics->SetZWriteEnable(false);
  graphics->SetCullingMode(D3DCULL_NONE);
  graphics->SetLightingEnable(false);
  bool bEnableFog{};
  bEnableFog = graphics->IsFogEnable();
  if (bEnableFog) graphics->SetFogEnable(false);
  auto*              camera    = &graphics->plane();
  engine::math::Mat4 matCamera = camera->matrix();
  auto&              world     = *stageController_->GetMainObjectManager();
  for (std::size_t i = 0; i < listObj_.size(); ++i) {
    auto& entry = listObj_[i];
    if (!world.Same(entry.id, entry.ticket)) continue;
    ShotView obj(world, entry.id);
    if (obj->IsDeleted()) continue;
    if (!obj->IsActive()) continue;
    if (obj->GetRenderPriorityI() != targetPriority) continue;
    obj->RenderOnShotManager(matCamera);
  }
  int                  countBlendType = StgShotDataList::RENDER_TYPE_COUNT;
  constexpr std::array blendMode{
    DirectGraphics::MODE_BLEND_ADD_ARGB,
    DirectGraphics::MODE_BLEND_ADD_RGB,
    DirectGraphics::MODE_BLEND_MULTIPLY,
    DirectGraphics::MODE_BLEND_SUBTRACT,
    DirectGraphics::MODE_BLEND_INV_DESTRGB,
    DirectGraphics::MODE_BLEND_ALPHA
  };
  constexpr std::array typeRender{
    StgShotDataList::RENDER_ADD_ARGB,
    StgShotDataList::RENDER_ADD_RGB,
    StgShotDataList::RENDER_MULTIPLY,
    StgShotDataList::RENDER_SUBTRACT,
    StgShotDataList::RENDER_INV_DESTRGB,
    StgShotDataList::RENDER_ALPHA
  };
  static_assert(blendMode.size() == StgShotDataList::RENDER_TYPE_COUNT);
  static_assert(typeRender.size() == StgShotDataList::RENDER_TYPE_COUNT);
  for (int iBlend = 0; iBlend < countBlendType; iBlend++) {
    graphics->SetBlendMode(blendMode[iBlend]);
    std::vector<std::shared_ptr<StgShotRenderer>>* listPlayer =
      listPlayerShotData_->GetRendererList(typeRender[iBlend]);
    int iRender = 0;
    for (iRender = 0; std::cmp_less(iRender, listPlayer->size()); iRender++) (listPlayer->at(iRender))->Render();
    std::vector<std::shared_ptr<StgShotRenderer>>* listEnemy = listEnemyShotData_->GetRendererList(typeRender[iBlend]);
    for (iRender = 0; std::cmp_less(iRender, listEnemy->size()); iRender++) (listEnemy->at(iRender))->Render();
  }
  if (bEnableFog) graphics->SetFogEnable(true);
}

void StgShotManager::RegistIntersectionTarget() {
  auto& world = *stageController_->GetMainObjectManager();
  for (std::size_t i = 0; i < listObj_.size(); ++i) {
    auto& entry = listObj_[i];
    if (!world.Same(entry.id, entry.ticket)) continue;
    ShotView obj(world, entry.id);
    if (!obj->IsDeleted() && obj->IsActive()) {
      if (auto hit = world.Hit(entry.id, false); hit != nullptr) hit->ClearIntersectedIdList();
      else if (auto* record = world.Extras().records.find(entry.id)) record->ClearIntersectedIdList();
      obj->RegistIntersectionTarget();
    }
  }
}

bool StgShotManager::LoadPlayerShotData(std::wstring const& path, bool bReload) {
  return listPlayerShotData_->AddShotDataList(path, bReload);
}

bool StgShotManager::LoadEnemyShotData(std::wstring const& path, bool bReload) {
  return listEnemyShotData_->AddShotDataList(path, bReload);
}

RECT StgShotManager::GetShotAutoDeleteClipRect() {
  std::shared_ptr<StgStageInformation> stageInfo  = stageController_->GetStageInformation();
  RECT                                 rcStgFrame = stageInfo->GetStgFrameRect();
  RECT                                 rcClip     = stageInfo->GetShotAutoDeleteClip();
  int                                  width      = rcStgFrame.right - rcStgFrame.left;
  int                                  height     = rcStgFrame.bottom - rcStgFrame.top;
  rcClip.right                                   += width;
  rcClip.bottom                                  += height;
  return rcClip;
}

namespace {
auto locations(StgStageScriptObjectManager& world) {
  return [&world](auto e) -> std::optional<engine::stg::ShotLocation> {
    if (!world.Same(e.id, e.ticket)) return {};
    ShotView shot(world, e.id);
    if (shot.IsDeleted()) return {};
    return engine::stg::ShotLocation{
      {shot.GetPositionX(), shot.GetPositionY()},
      shot.GetLife(), shot.GetOwnerType()
    };
  };
}
}  // namespace

void StgShotManager::DeleteInCircle(AreaRequest request) {
  auto [type, action, owner, cx, cy, radius] = request;
  auto  manager                              = stageController_->GetMainObjectManager();
  auto& world                                = *manager;
  engine::stg::ShotArea{
    owner, {double(cx), double(cy)},
     radius, type == DEL_TYPE_SHOT
  }
    .visit(listObj_, locations(world), [&](int id) {
    ShotView shot(world, id);
    using enum engine::stg::Removal;
    switch (engine::stg::removal_mode(action)) {
    case immediate: shot.DeleteImmediate(); break;
    case fade     : shot.SetFadeDelete(); break;
    case to_item  : shot.ConvertToItem(); break;
    default       : break;
    }
  });
}

std::vector<int> StgShotManager::GetShotIdInCircle(int owner, int cx, int cy, int radius) {
  std::vector<int> ids;
  engine::stg::ShotArea{
    owner, {double(cx), double(cy)},
     double(radius), false
  }
    .visit(listObj_, locations(*stageController_->GetMainObjectManager()), [&](int id) { ids.push_back(id); });
  return ids;
}

int StgShotManager::GetShotCount(int typeOnwer) {
  int   res   = 0;
  auto& world = *stageController_->GetMainObjectManager();
  for (std::size_t i = 0; i < listObj_.size(); ++i) {
    auto& entry = listObj_[i];
    if (!world.Same(entry.id, entry.ticket)) continue;
    ShotView obj(world, entry.id);
    if (obj->IsDeleted()) continue;
    if (typeOnwer != ShotView::OWNER_NULL && obj->GetOwnerType() != typeOnwer) continue;
    res++;
  }
  return res;
}

std::vector<bool> StgShotManager::GetValidRenderPriorityList() {
  std::vector<bool> res(stageController_->GetMainObjectManager()->GetRenderBucketCapacity());
  auto&             world = *stageController_->GetMainObjectManager();
  for (std::size_t i = 0; i < listObj_.size(); ++i) {
    auto& entry = listObj_[i];
    if (!world.Same(entry.id, entry.ticket)) continue;
    ShotView obj(world, entry.id);
    if (obj->IsDeleted()) continue;
    int pri = obj->GetRenderPriorityI();
    if (unsigned(pri) < res.size()) res[pri] = true;
  }
  return res;
}

void StgShotManager::SetDeleteEventEnableByType(int type, bool bEnable) {
  int bit = 0;
  switch (type) {
  case StgStageShotScript::EV_DELETE_SHOT_IMMEDIATE: bit = StgShotManager::BIT_EV_DELETE_IMMEDIATE; break;
  case StgStageShotScript::EV_DELETE_SHOT_TO_ITEM  : bit = StgShotManager::BIT_EV_DELETE_TO_ITEM; break;
  case StgStageShotScript::EV_DELETE_SHOT_FADE     : bit = StgShotManager::BIT_EV_DELETE_FADE; break;
  default                                          : return;
  }
  if (bEnable) {
    listDeleteEventEnable_.set(bit);
  } else {
    listDeleteEventEnable_.reset(bit);
  }
}

bool StgShotManager::IsDeleteEventEnable(int bit) {
  return bit >= 0 && bit < BIT_EV_DELETE_COUNT && listDeleteEventEnable_[static_cast<std::size_t>(bit)];
}

StgShotDataList::StgShotDataList() { listRenderer_.resize(RENDER_TYPE_COUNT); }

bool StgShotDataList::AddShotDataList(std::wstring const& path, bool bReload) {
  if (!bReload && listReadPath_.find(path) != listReadPath_.end()) return true;
  std::shared_ptr<FileReader> reader = context().GetFileReader(path);
  if (reader == nullptr || !reader->Open()) {
    fail(ErrorUtility::GetFileNotFoundErrorMessage(path));
    return false;
  }
  std::string source = reader->ReadAllString();
  auto        loaded = engine::stg::parse_shot_data(source, path, table_, [&](std::wstring const& pathImage) {
    std::shared_ptr<Texture> texture = std::make_unique<Texture>();
    texture->device                  = &context();
    bool bTexture                    = texture->CreateFromFile(pathImage);
    if (!bTexture) return -1;
    int textureIndex = -1;
    for (int iTexture = 0; std::cmp_less(iTexture, listTexture_.size()); iTexture++) {
      std::shared_ptr<Texture> tSearch = listTexture_[iTexture];
      if (tSearch->data && texture->data && tSearch->data->name == texture->data->name) {
        textureIndex = iTexture;
        break;
      }
    }
    if (textureIndex < 0) {
      textureIndex = static_cast<int>(listTexture_.size());
      listTexture_.push_back(texture);
      for (int iRender = 0; std::cmp_less(iRender, listRenderer_.size()); iRender++) {
        std::shared_ptr<StgShotRenderer> render = std::make_unique<StgShotRenderer>();
        render->SetTexture(texture);
        listRenderer_[iRender].push_back(render);
      }
    }
    return textureIndex;
  });
  if (!loaded) {
    Logger::WriteError(
      std::format(
        L"Failed to load shot data: {}\r\n\t[Line={}] ({})",
        PathProperty::ReduceModuleDirectory(path).c_str(),
        table_.error_line,
        loaded.error().c_str()
      )
    );
    return false;
  }
  listData_.resize(table_.entries.size());
  for (auto id: table_.updated) listData_[id] = std::make_unique<StgShotData>(this, table_.entries[id]);
  listReadPath_.insert(path);
  Logger::WriteTop(std::format(L"Loaded shot data: {}", PathProperty::ReduceModuleDirectory(path).c_str()));
  return true;
}

std::shared_ptr<Texture> const& StgShotData::GetTexture() { return listShotData_->GetTexture(entry_->texture_index); }

StgShotRenderer* StgShotData::GetRenderer() {
  StgShotRenderer* res = GetRendererFromGraphicsBlendType(entry_->render_blend);
  return res;
}

StgShotRenderer* StgShotData::GetRenderer(int type) {
  return listShotData_->GetRenderer({.texture = entry_->texture_index, .blend = type}).get();
}

StgShotRenderer* StgShotData::GetRendererFromGraphicsBlendType(int blendType) {
  StgShotRenderer* res = nullptr;
  if (blendType == DirectGraphics::MODE_BLEND_ALPHA)
    res = listShotData_->GetRenderer({.texture = entry_->texture_index, .blend = StgShotDataList::RENDER_ALPHA}).get();
  else if (blendType == DirectGraphics::MODE_BLEND_ADD_RGB)
    res =
      listShotData_->GetRenderer({.texture = entry_->texture_index, .blend = StgShotDataList::RENDER_ADD_RGB}).get();
  else if (blendType == DirectGraphics::MODE_BLEND_ADD_ARGB)
    res =
      listShotData_->GetRenderer({.texture = entry_->texture_index, .blend = StgShotDataList::RENDER_ADD_ARGB}).get();
  else if (blendType == DirectGraphics::MODE_BLEND_MULTIPLY)
    res =
      listShotData_->GetRenderer({.texture = entry_->texture_index, .blend = StgShotDataList::RENDER_MULTIPLY}).get();
  else if (blendType == DirectGraphics::MODE_BLEND_SUBTRACT)
    res =
      listShotData_->GetRenderer({.texture = entry_->texture_index, .blend = StgShotDataList::RENDER_SUBTRACT}).get();
  else if (blendType == DirectGraphics::MODE_BLEND_INV_DESTRGB)
    res = listShotData_->GetRenderer({.texture = entry_->texture_index, .blend = StgShotDataList::RENDER_INV_DESTRGB})
            .get();
  return res;
}

void StgShotRenderer::Render() {
  if (batch.vertices.empty()) return;
  context().draw(
    {session::Primitive::triangles,
     static_cast<int>(batch.vertices.size() / 3),
     batch.vertices.data(),
     {},
     0,
     false,
     false},
    texture_[0] ? texture_[0]->data.get() : nullptr,
    {}
  );
  batch.clear();
}

ShotView::ShotView(StgStageScriptObjectManager& manager, int id):
  objects(&manager),
  stageController_(manager.Stage()),
  idObject_(id),
  row(manager.Shot(id) ? manager.Index(id) : ~0u),
  data(manager.shots_) {}

bool ShotView::valid() const { return row != ~0u; }

bool ShotView::IsDeleted() const { return !objects->Shot(idObject_) || objects->Index(idObject_) != row; }

bool ShotView::IsActive() const { return data.flags[row].active; }

MotionState* ShotView::motion() { return objects->Movement(idObject_); }

int ShotView::GetRenderPriorityI() {
  return number<int>(data.priority[row] * (objects->GetRenderBucketCapacity() - 1) + .5);
}

auto ShotView::RegisterTarget() -> collision::OwnerRef {
  using enum collision::TargetType;
  stageController_->GetIntersectionManager()->world = objects;
  return {
    unsigned(idObject_),
    objects->Ticket(idObject_).generation,
    collision::OwnerKind::world_shot,
    data.side[row] == OWNER_PLAYER ? player_shot : enemy_shot,
    static_cast<unsigned char>(data.rules[row].erase ? collision::erase_shot : 0)
  };
}

struct ColumnHit final: ShotContact {
  StgStageScriptObjectManager* world;
  int                          id;
  engine::world::Handle        ticket;
  double                       x{}, y{}, damage{};
  bool                         spell{}, erase{};

  ColumnHit(StgStageScriptObjectManager& owner, int key): world(&owner), id(key), ticket(owner.Ticket(key)) {}

  bool live() const { return world && world->Same(id, ticket); }

  void retire() override {
    if (live()) {
      x      = GetPositionX();
      y      = GetPositionY();
      damage = GetDamage();
      spell  = IsSpellFactor();
      erase  = IsEraseShot();
    }
    world = nullptr;
  }

  int GetObjectID() override { return id; }

  bool IsValidGraze() override { return live() && world->shots_.graze[world->Index(id)] <= 0; }

  double GetPositionX() override { return live() ? world->Movement(id)->GetPositionX() : x; }

  double GetPositionY() override { return live() ? world->Movement(id)->GetPositionY() : y; }

  double GetDamage() override { return live() ? world->shots_.damage[world->Index(id)] : damage; }

  bool IsSpellFactor() override { return live() ? world->shots_.rules[world->Index(id)].spell : spell; }

  bool IsEraseShot() override { return live() ? world->shots_.rules[world->Index(id)].erase : erase; }

  void Intersect(std::shared_ptr<StgIntersectionTarget> own, std::shared_ptr<StgIntersectionTarget> other) override {
    if (live()) ShotView(*world, id).Intersect(own, other);
  }
};

auto StgStageScriptObjectManager::Hit(int id, bool create) -> std::shared_ptr<StgIntersectionObject> {
  if (!Shot(id)) return {};
  auto& hits    = Extras().contacts;
  auto* contact = hits.find(id);
  if (!contact) {
    if (!create) return {};
    contact  = &hits.get(id);
    *contact = std::make_unique<ColumnHit>(*this, id);
    if (auto* record = Extras().records.find(id)) {
      static_cast<IntersectionState&>(**contact) = std::move(*record);
      Extras().records.erase(id);
    }
  }
  return *contact;
}

void ShotView::AddShot(int frame, int id, int radius, int angle) {
  if (!objects->Shot(id)) return;
  objects->ActivateObject(id, false);
  auto& queue = objects->Extras().pending.get(idObject_);
  queue.add({unsigned(frame), unsigned(id), double(radius), double(angle), objects->Ticket(id)});
}

void ShotView::stage_AddReservedShotWork() {
  auto* q = objects->Extras().pending.find(idObject_);
  if (!q) return;
  q->step([&](auto const& entry) {
    if (!objects->Same(entry.id, entry.ticket)) return;
    ShotView child(*objects, entry.id);
    if (!child.valid() || child.IsDeleted()) return;
    bool straight  = form() == Beam::straight;
    auto angle     = (straight ? data.lasers.direction[slot()] : GetDirectionAngle()) + entry.angle;
    auto direction = engine::simd::sincos(angle * std::numbers::pi / 180);
    auto x         = GetPositionX() + child.GetPositionX() + entry.radius * direction.cosine;
    auto y         = GetPositionY() + child.GetPositionY() + entry.radius * direction.sine;
    if (straight) {
      auto* moving   = child.motion();
      auto  original = child.GetDirectionAngle();
      moving->SetPositionX(x);
      moving->SetPositionY(y);
      moving->SetDirectionAngle(angle + original);
    } else {
      child.SetX(x);
      child.SetY(y);
    }
    stageController_->GetShotManager()->AddShot(child);
    objects->ActivateObject(entry.id, true);
  });
}

void ShotView::check_end(bool clock) {
  auto core   = engine::stg::ShotCore{data, row};
  auto result = core.finish(clock, [&] {
    auto r = stageController_->GetShotManager()->GetShotAutoDeleteClipRect();
    return core.geometry(*motion(), form() == Beam::curve ? &history() : nullptr)
      .outside({int(r.left), int(r.top), int(r.right), int(r.bottom)});
  });
  using enum engine::stg::Removal;
  switch (result) {
  case immediate: DeleteImmediate(); break;
  case fade     : SetFadeDelete(); break;
  case faded    : stage_SendDeleteEvent(StgShotManager::BIT_EV_DELETE_FADE); [[fallthrough]];
  case clip     : objects->DeleteObject(idObject_); break;
  default       : break;
  }
}

void ShotView::Work() {
  engine::stg::ShotCore{data, row}.advance(*motion(), form() == Beam::curve ? &history() : nullptr, {[&] {
    motion()->stage_Move();
  }, [&](int id) { SetShotDataID(id); }, [&] { stage_AddReservedShotWork(); }, [&] { check_end(true); }, [&] {
    return IsDeleted();
  }});
}

void ShotView::stage_SendDeleteEvent(int bit, std::optional<POINT> snapshot) {
  if (!snapshot && data.side[row] != OWNER_ENEMY) return;
  auto scriptShot = stageController_->GetScriptManagerP()->GetShotScript();
  if (scriptShot == nullptr || !stageController_->GetShotManager()->IsDeleteEventEnable(bit)) return;
  POINT        point = snapshot ? *snapshot : POINT{number<int>(GetPositionX()), number<int>(GetPositionY())};
  double const listPos[]{double(point.x), double(point.y)};
  int          typeEvent = bit == StgShotManager::BIT_EV_DELETE_IMMEDIATE ? StgStageShotScript::EV_DELETE_SHOT_IMMEDIATE
                         : bit == StgShotManager::BIT_EV_DELETE_TO_ITEM   ? StgStageShotScript::EV_DELETE_SHOT_TO_ITEM
                                                                          : StgStageShotScript::EV_DELETE_SHOT_FADE;
  value const  listScriptValue[]{scriptShot->CreateRealValue(idObject_), scriptShot->CreateRealArrayValue(listPos)};
  scriptShot->RequestEvent(typeEvent, listScriptValue);
}

StgShotData* ShotView::stage_GetShotData() {
  auto* manager = stageController_->GetShotManager();
  auto* list    = data.side[row] == OWNER_PLAYER ? manager->GetPlayerShotDataList() : manager->GetEnemyShotDataList();
  return list ? list->GetData(data.image[row]).get() : nullptr;
}

void ShotView::ConvertToItem() {
  if (IsDeleted()) return;
  auto ticket = objects->Ticket(idObject_);
  if (data.rules[row].convert) {
    bool enemy = data.side[row] == OWNER_ENEMY;
    int  x = number<int>(GetPositionX()), y = number<int>(GetPositionY());
    convert_beam();
    if (enemy) stage_SendDeleteEvent(StgShotManager::BIT_EV_DELETE_TO_ITEM, POINT{x, y});
  }
  if (objects->Same(idObject_, ticket)) objects->DeleteObject(idObject_);
}

void ShotView::DeleteImmediate() {
  if (IsDeleted()) return;
  stage_SendDeleteEvent(StgShotManager::BIT_EV_DELETE_IMMEDIATE);
  std::shared_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
  objectManager->DeleteObject(idObject_);
}

void ShotView::stage_AddIntersectionRelativeTarget() {
  auto* manager = stageController_->GetIntersectionManager();
  auto& shapes  = manager->scratch;
  GetIntersectionTargetList(shapes);
  if (shapes.circles.empty() && shapes.lines.empty()) return;
  if (form() == Beam::normal && data.side[row] != OWNER_PLAYER) {
    bool invalid = true;
    for (auto c: shapes.circles)
      if (manager->visible(c)) {
        invalid = false;
        break;
      }
    if (invalid) {
      auto player = stageController_->GetPlayerObject();
      if (player == nullptr) return;
      auto clip = player->GetClip();
      if (clip.left >= 0 && clip.top >= 0) return;
    }
  }
  auto owner = RegisterTarget();
  for (auto c: shapes.circles) manager->AddTarget(c, owner);
  for (auto const& l: shapes.lines) manager->AddTarget(l, owner);
}

void ShotView::GetIntersectionTargetList(StgShapes& out) {
  out.clear();
  if (data.delay[row] > 0 || data.fade[row] >= 0 || IsDeleted() || data.rules[row].custom || !data.rules[row].collision)
    return;
  auto* shotData = stage_GetShotData();
  if (!shotData) return;
  engine::stg::ShotCore{data, row}
    .geometry(*motion(), form() == Beam::curve ? &history() : nullptr)
    .targets(out, shotData->entry(), data.angle[row].z, GetOwnerType() == OWNER_PLAYER);
}

void ShotView::RenderOnShotManager(engine::math::Mat4& camera) {
  if (!data.flags[row].visible) return;
  auto* shot = stage_GetShotData();
  if (!shot) return;
  auto const& texture = shot->GetTexture();
  if (!texture) return;
  engine::stg::ShotDraw draw{
    {GetPositionX(), GetPositionY()},
    GetDirectionAngle(),
    data.z[row],
    data.angle[row],
    data.scale[row],
    data.color[row],
    data.age[row],
    data.delay[row],
    data.fade[row],
    data.blend[row],
    data.source_blend[row],
    stageController_->GetShotManager()->delay_blend,
    form(),
    data.lasers,
    slot(),
    form() == Beam::curve ? &history() : nullptr
  };
  draw.render(shot->entry(), {float(texture->GetWidth()), float(texture->GetHeight())}, camera, [&](int mode) {
    auto* renderer = shot->GetRendererFromGraphicsBlendType(mode);
    return renderer ? &renderer->batch : nullptr;
  });
}

void ShotView::Intersect(
  std::shared_ptr<StgIntersectionTarget> const&,
  std::shared_ptr<StgIntersectionTarget> const& other
) {
  auto type  = static_cast<collision::TargetType>(other->GetTargetType());
  bool erase = false;
  if (type == collision::TargetType::player_shot) {
    auto target = other->GetObject();
    if (auto* shot = target ? target->as_shot_contact() : nullptr) erase = shot->IsEraseShot();
  } else if (type == collision::TargetType::player_spell) {
    auto target = other->GetObject();
    if (auto* spell = target ? target->as_player_spell() : nullptr) erase = spell->IsEraseShot();
  }
  engine::stg::ShotCore{data, row}.hit(type, erase, [&] { ConvertToItem(); }, [&] { return IsDeleted(); });
}

void ShotView::RegistIntersectionTarget() {
  if (data.rules[row].custom || data.delay[row] > 0 || data.fade[row] >= 0) return;
  if (auto hit = objects->Hit(idObject_, false); hit != nullptr) hit->ClearIntersected();
  else if (auto* record = objects->Extras().records.find(idObject_)) record->ClearIntersected();
  stage_AddIntersectionRelativeTarget();
}

void ShotView::SetShotDataID(int id) {
  engine::stg::ShotCore{data, row}.set_image(id, [&] {
    auto* shot = stage_GetShotData();
    return shot ? &shot->entry() : nullptr;
  }, [&](double low, double high) {
    return stageController_->GetStageInformation()->GetMersenneTwister()->GetReal(low, high);
  });
}

engine::world::CurveHistory& ShotView::history() { return objects->Extras().curves.get(idObject_); }

void ShotView::convert_beam() {
  auto* items  = stageController_->GetItemManager();
  auto  script = stageController_->GetScriptManagerP()->GetItemScript();
  bool  ready  = !data.delay[row];
  auto  emit   = [&](double x, double y) {
    if (script == nullptr) return;
    double const pos[]{x, y};
    value const  args[]{script->CreateRealValue(idObject_), script->CreateRealArrayValue(pos)};
    script->RequestEvent(StgStageScript::EV_DELETE_SHOT_TO_ITEM, args);
  };
  auto reward = [&](double x, double y) {
    if (items->IsDefaultBonusItemEnable()) items->Bonus({x, y});
  };
  engine::stg::ShotCore{data, row}
    .geometry(*motion(), form() == Beam::curve ? &history() : nullptr)
    .convert(ready, emit, reward);
}

StgItemManager::StgItemManager(StgStageController* stageController) {
  stageController_                     = stageController;
  objects_                             = stageController->GetMainObjectManager().get();
  listItemData_                        = std::make_unique<StgItemDataList>();
  std::wstring dir                     = EPathProperty::GetSystemImageDirectory();
  listSpriteItem_                      = std::make_unique<SpriteList2D>();
  listSpriteItem_->device              = &context();
  std::wstring             pathItem    = dir + L"System_Stg_Item.png";
  std::shared_ptr<Texture> textureItem = std::make_unique<Texture>();
  textureItem->device                  = &context();
  textureItem->CreateFromFile(pathItem);
  listSpriteItem_->SetTexture(textureItem);
  listSpriteDigit_             = std::make_unique<SpriteList2D>();
  listSpriteDigit_->device     = &context();
  // A native list reapplies its own blend when drawn, including the score pass.
  listSpriteDigit_->typeBlend_ = DirectGraphics::MODE_BLEND_ADD_ARGB;
  listSpriteItem_->typeBlend_  = DirectGraphics::MODE_BLEND_ALPHA;
  listSpriteItem_->item_quads = listSpriteDigit_->item_quads = true;
  std::wstring             pathDigit                         = dir + L"System_Stg_Digit.png";
  std::shared_ptr<Texture> textureDigit                      = std::make_unique<Texture>();
  textureDigit->device                                       = &context();
  textureDigit->CreateFromFile(pathDigit);
  listSpriteDigit_->SetTexture(textureDigit);
  bDefaultBonusItemEnable_ = true;
  collection_.all          = false;
}

int StgItemManager::CreateItem(int type, std::int64_t owner, bool active) {
  if ((type < ITEM_1UP || type > ITEM_BONUS) && type != ITEM_USER) return DxScript::ID_INVALID;
  int id = Objects().AddItem(type, owner);
  if (active) AddItem(id);
  return id;
}

void StgItemManager::AddItem(int id) {
  auto& objects = Objects();
  if (!objects.Item(id)) return;
  listObj_.push_back({id, objects.RetainItem(id)});
  objects.ActivateObject(id, true);
}

void StgItemManager::Bonus(Position point) {
  auto [x, y] = point;
  auto* move  = Objects().Movement(CreateItem(ITEM_BONUS));
  if (!move) return;
  move->SetPositionX(x);
  move->SetPositionY(y);
}

void StgItemManager::Work() {
  auto player = stageController_->GetPlayerObject();
  if (player != nullptr)
    engine::stg::update_items(collection_, listObj_, *player, Objects(), StgPlayerObject::STATE_NORMAL, [&](int id) {
      Collect(id);
    });
}

void StgItemManager::Render(int targetPriority) {
  DirectGraphics* graphics = &context();
  graphics->SetZBufferEnable(false);
  graphics->SetZWriteEnable(false);
  graphics->SetCullingMode(D3DCULL_NONE);
  graphics->SetLightingEnable(false);
  bool bEnableFog{};
  bEnableFog = graphics->IsFogEnable();
  if (bEnableFog) graphics->SetFogEnable(false);
  auto*              camera    = &graphics->plane();
  engine::math::Mat4 matCamera = camera->matrix();
  auto&              objects   = Objects();
  for (auto [id, ticket]: listObj_) {
    if (!objects.CurrentItem(id, ticket)) continue;
    auto row      = objects.Index(id);
    int  priority = number<int>(objects.items_.priority[row] * (objects.GetRenderBucketCapacity() - 1) + .5);
    if (priority == targetPriority) Draw(id, matCamera);
  }
  int countBlendType = StgItemDataList::RENDER_TYPE_COUNT;
  int blendMode[]    = {
    DirectGraphics::MODE_BLEND_ADD_ARGB, DirectGraphics::MODE_BLEND_ADD_RGB, DirectGraphics::MODE_BLEND_ALPHA
  };
  int typeRender[] = {StgShotDataList::RENDER_ADD_ARGB, StgShotDataList::RENDER_ADD_RGB, StgShotDataList::RENDER_ALPHA};

  for (int iBlend = 0; iBlend < countBlendType; iBlend++) {
    graphics->SetBlendMode(blendMode[iBlend]);
    if (blendMode[iBlend] == DirectGraphics::MODE_BLEND_ADD_ARGB) {
      listSpriteDigit_->Render();
      listSpriteDigit_->ClearVertexCount();
    } else if (blendMode[iBlend] == DirectGraphics::MODE_BLEND_ALPHA) {
      listSpriteItem_->Render();
      listSpriteItem_->ClearVertexCount();
    }
    std::vector<std::shared_ptr<StgItemRenderer>>* listRenderer = listItemData_->GetRendererList(typeRender[iBlend]);
    int                                            iRender      = 0;
    for (iRender = 0; std::cmp_less(iRender, listRenderer->size()); iRender++) (listRenderer->at(iRender))->Render();
  }
  if (bEnableFog) graphics->SetFogEnable(true);
}

std::vector<bool> StgItemManager::GetValidRenderPriorityList() {
  std::vector<bool>                            res;
  std::shared_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
  res.resize(objectManager->GetRenderBucketCapacity());
  for (auto [id, ticket]: listObj_) {
    if (!objectManager->CurrentItem(id, ticket)) continue;
    int priority =
      number<int>(objectManager->items_.priority[objectManager->Index(id)] * static_cast<double>(res.size() - 1) + .5);
    if (unsigned(priority) < res.size()) res[priority] = true;
  }
  return res;
}

bool StgItemManager::LoadItemData(std::wstring const& path, bool bReload) {
  return listItemData_->AddItemDataList(path, bReload);
}

void StgItemManager::CollectItemsAll() { collection_.all = true; }

void StgItemManager::CollectItemsByType(int type) { collection_.types.insert(type); }

void StgItemManager::CollectItemsInCircle(DxCircle circle) {
  collection_.circles.push_back({
    {circle.GetX(), circle.GetY()},
    circle.GetR()
  });
}

void StgItemManager::CancelCollectItems() { collection_.cancel = true; }

StgItemDataList::StgItemDataList() { listRenderer_.resize(RENDER_TYPE_COUNT); }

bool StgItemDataList::AddItemDataList(std::wstring const& path, bool bReload) {
  if (!bReload && listReadPath_.find(path) != listReadPath_.end()) return true;
  std::shared_ptr<FileReader> reader = context().GetFileReader(path);
  if (reader == nullptr || !reader->Open()) {
    fail(ErrorUtility::GetFileNotFoundErrorMessage(path));
    return false;
  }
  std::string source = reader->ReadAllString();
  auto        loaded = engine::stg::parse_item_data(source, path, table_, [&](std::wstring const& pathImage) {
    std::shared_ptr<Texture> texture = std::make_unique<Texture>();
    texture->device                  = &context();
    bool bTexture                    = texture->CreateFromFile(pathImage);
    if (!bTexture) return -1;
    int textureIndex = -1;
    for (int iTexture = 0; std::cmp_less(iTexture, listTexture_.size()); iTexture++) {
      std::shared_ptr<Texture> tSearch = listTexture_[iTexture];
      if (tSearch->data && texture->data && tSearch->data->name == texture->data->name) {
        textureIndex = iTexture;
        break;
      }
    }
    if (textureIndex < 0) {
      textureIndex = static_cast<int>(listTexture_.size());
      listTexture_.push_back(texture);
      for (int iRender = 0; std::cmp_less(iRender, listRenderer_.size()); iRender++) {
        std::shared_ptr<StgItemRenderer> render = std::make_unique<StgItemRenderer>();
        render->SetTexture(texture);
        listRenderer_[iRender].push_back(render);
      }
    }
    return textureIndex;
  });
  if (!loaded) {
    Logger::WriteError(
      std::format(
        L"Failed to load item data: {}\r\n\t[Line={}] ({})",
        PathProperty::ReduceModuleDirectory(path).c_str(),
        table_.error_line,
        loaded.error().c_str()
      )
    );
    return false;
  }
  listData_.resize(table_.entries.size());
  for (auto id: table_.updated) listData_[id] = std::make_unique<StgItemData>(this, table_.entries[id]);
  listReadPath_.insert(path);
  Logger::WriteTop(std::format(L"Loaded item data: {}", PathProperty::ReduceModuleDirectory(path).c_str()));
  return true;
}

std::shared_ptr<Texture> const& StgItemData::GetTexture() { return listItemData_->GetTexture(entry_->texture_index); }

StgItemRenderer* StgItemData::GetRenderer() {
  StgItemRenderer* res = nullptr;
  if (entry_->render_blend == DirectGraphics::MODE_BLEND_ALPHA)
    res = listItemData_->GetRenderer({.texture = entry_->texture_index, .blend = StgItemDataList::RENDER_ALPHA}).get();
  else if (entry_->render_blend == DirectGraphics::MODE_BLEND_ADD_RGB)
    res =
      listItemData_->GetRenderer({.texture = entry_->texture_index, .blend = StgItemDataList::RENDER_ADD_RGB}).get();
  else if (entry_->render_blend == DirectGraphics::MODE_BLEND_ADD_ARGB)
    res =
      listItemData_->GetRenderer({.texture = entry_->texture_index, .blend = StgItemDataList::RENDER_ADD_ARGB}).get();
  return res;
}

StgItemRenderer* StgItemData::GetRenderer(int type) {
  return listItemData_->GetRenderer({.texture = entry_->texture_index, .blend = type}).get();
}

void StgItemRenderer::Render() {
  if (batch.vertices.empty()) return;
  context().draw(
    {session::Primitive::triangles,
     static_cast<int>(batch.vertices.size() / 3),
     batch.vertices.data(),
     {},
     0,
     true,
     false},
    texture_[0] ? texture_[0]->data.get() : nullptr,
    {}
  );
  batch.clear();
}

void StgItemManager::Clip(int id) {
  auto* m = Objects().Movement(id);
  if (!m) return;
  auto* g = &context();
  if (
    engine::stg::ItemFrame{
      {m->GetPositionX(), m->GetPositionY()}
  }.outside({float(g->GetScreenWidth()), float(g->GetScreenHeight())})
  )
    Objects().DeleteObject(id);
}

void StgItemManager::Tick(int id) {
  auto& objects = Objects();
  auto* m       = objects.Movement(id);
  if (!m || !stageController_) return;
  engine::stg::tick_item(objects.items_, objects.Index(id), *m, [&] {
    auto p = stageController_->GetPlayerObject();
    if (!p) return engine::stg::Position{};
    return engine::stg::Position{p->GetX(), p->GetY()};
  }, [&] { m->stage_Move(); }, [&] {
    auto player = stageController_->GetPlayerObject();
    return player && player->GetState() == StgPlayerObject::STATE_NORMAL;
  }, [&] { Collect(id); }, [&] { objects.DeleteObject(id); }, [&] { Clip(id); });
}

void StgItemManager::SetImage(ImageSelection selection) {
  auto [id, image] = selection;
  auto& objects    = Objects();
  auto  row        = objects.Index(id);
  if (!objects.items_.flags[row].user) return;
  objects.items_.image[row] = image;
  auto data                 = listItemData_->GetData(image);
  if (data != nullptr) objects.items_.type[row] = data->GetItemType();
}

void StgItemManager::Collect(int id) {
  auto& objects = Objects();
  auto& items   = objects.items_;
  auto  row     = objects.Index(id);
  auto  flags   = items.flags[row];
  engine::stg::Pickup{items.type[row], flags.user, flags.show_score, items.score[row]}.collect({[&](auto value) {
    auto* source = objects.Movement(id);
    if (!source) return;
    auto x = source->GetPositionX(), y = source->GetPositionY();
    auto popup = CreateItem(ITEM_SCORE);
    if (popup < 0) return;
    auto* m = objects.Movement(popup);
    if (!m) return;
    m->SetPositionX(x);
    m->SetPositionY(y);
    items.score[objects.Index(popup)] = value;
  }, [&](auto value) { stageController_->GetStageInformation()->AddScore(value); }, [&](int type, bool user) {
    value const args[]{value(&real_descriptor, double(type)), value(&real_descriptor, double(id))};
    if (!user) stage_NotifyEventToPlayerScript(args);
    stage_NotifyEventToItemScript(args);
  }, [&] { objects.DeleteObject(id); }});
}

void StgItemManager::stage_NotifyEventToPlayerScript(std::span<value const> args) {
  std::shared_ptr<StgPlayerObject> player = stageController_->GetPlayerObject();
  if (!player) return;
  auto* scriptPlayer = player->GetPlayerScript();
  if (!scriptPlayer) return;
  scriptPlayer->RequestEvent(StgStageItemScript::EV_GET_ITEM, args);
}

void StgItemManager::stage_NotifyEventToItemScript(std::span<value const> args) {
  StgStageScriptManager* stageScriptManager = stageController_->GetScriptManagerP();
  if (!stageScriptManager) return;
  std::int64_t idItemScript = stageScriptManager->GetItemScriptID();
  if (idItemScript != StgControlScriptManager::ID_INVALID) {
    std::shared_ptr<ManagedScript> scriptItem = stageScriptManager->GetScript(idItemScript);
    if (scriptItem != nullptr) { scriptItem->RequestEvent(StgStageItemScript::EV_GET_ITEM, args); }
  }
}

void StgItemManager::Draw(int id, engine::math::Mat4 mat) {
  auto& objects = Objects();
  auto& items   = objects.items_;
  auto  row     = objects.Index(id);
  if (items.flags[row].user) {
    DrawUser(id, mat);
    return;
  }
  auto*                 m = objects.Movement(id);
  engine::stg::Position pos{m->GetPositionX(), m->GetPositionY()};
  if (items.type[row] != ITEM_SCORE) {
    auto   icon     = engine::stg::item_icon(items.type[row], pos);
    auto*  renderer = GetItemRenderer();
    auto   r        = icon.src;
    RECT_D src{double(r.left), double(r.top), double(r.right), double(r.bottom)};
    renderer->buffer.color = icon.color;
    renderer->SetPosition({number<float>(pos.x), number<float>(icon.y), 0});
    renderer->scale_ = {number<float>(icon.scale), number<float>(icon.scale), number<float>(icon.scale)};
    renderer->SetSourceRect(src);
    renderer->SetDestinationCenter();
    renderer->AddVertex();
    return;
  }
  auto* renderer         = GetDigitRenderer();
  renderer->scale_       = {1, 1, 1};
  renderer->buffer.color = items.color[row];
  renderer->SetPosition({});
  auto emit = [&](auto digit) {
    RECT_D src{double(digit.src.left), 0., double(digit.src.right), 31.};
    RECT_D dest{digit.left, digit.top, digit.right, digit.bottom};
    renderer->SetSourceRect(src);
    renderer->SetDestinationRect(dest);
    renderer->AddVertex();
  };
  engine::stg::digits(items.score[row], pos, emit);
}

void StgItemManager::DrawUser(int id, engine::math::Mat4 mat) {
  auto& items = Objects().items_;
  auto  r     = Objects().Index(id);
  if (!items.flags[r].visible) return;
  auto def = listItemData_->GetData(items.image[r]);
  if (def == nullptr) return;
  auto* renderer = def->GetRenderer();
  if (!renderer) return;
  auto*       m       = Objects().Movement(id);
  auto const& texture = def->GetTexture();
  if (!texture || !m) return;
  engine::stg::ItemDraw{
    {m->GetPositionX(), m->GetPositionY()},
    items.angle[r],
    items.scale[r],
    items.z[r],
    items.color[r],
    items.age[r],
    items.blend[r]
  }
    .render(def->entry(), {float(texture->GetWidth()), float(texture->GetHeight())}, mat, renderer->batch);
}
}  // namespace engine::stg::game
