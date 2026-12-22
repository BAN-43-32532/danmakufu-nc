#include "StgStageScript.hpp"
import std;
#include "../../GcLib/gstd/Order.hpp"
#include "WooMath.hpp"
#include "StgItem.hpp"
#include "StgPlayer.hpp"
#include "StgShot.hpp"
#include "StgSystem.hpp"
#include "../../GcLib/gstd/BatchContext.hpp"
import dnc.engine.math;

// StgStageScriptManager
StgStageScriptManager::StgStageScriptManager(StgStageController* stageController)
{
	stageController_ = stageController;
	objManager_ = stageController_->GetMainObjectManager();
	idPlayerScript_ = ID_INVALID;
	idItemScript_ = ID_INVALID;
	idShotScript_ = ID_INVALID;
}
StgStageScriptManager::~StgStageScriptManager()
{
}

void StgStageScriptManager::SetError(std::wstring error)
{
	StgControlScriptManager::SetError(error);
	stageController_->GetSystemInformation()->SetError(error);
}
bool StgStageScriptManager::IsError()
{
	return StgControlScriptManager::IsError() || stageController_->GetSystemInformation()->IsError();
}

ref_count_ptr<ManagedScript> StgStageScriptManager::Create(int type)
{
	ref_count_ptr<ManagedScript> res = NULL;
	switch (type) {
	case StgStageScript::TYPE_STAGE:res=new StgStageScript(stageController_);break;
	case StgStageScript::TYPE_SYSTEM:res=new StgStageSystemScript(stageController_);break;
	case StgStageScript::TYPE_ITEM:res=new StgStageItemScript(stageController_);break;
	case StgStageScript::TYPE_SHOT:res=new StgStageShotScript(stageController_);break;
	case StgStageScript::TYPE_PLAYER:res=new StgStagePlayerScript(stageController_);break;
	}

	if (res != NULL) {
		res->SetScriptManager(stageController_->GetScriptManagerP());
	}

	return res;
}
ref_count_ptr<ManagedScript> StgStageScriptManager::GetItemScript()
{
    if(idItemScript_==StgControlScriptManager::ID_INVALID)return {};
    auto res=GetScript(idItemScript_);
    return res!=NULL&&res->IsLoad()?res:ref_count_ptr<ManagedScript>{};
}
ref_count_ptr<ManagedScript> StgStageScriptManager::GetShotScript()
{
    if(idShotScript_==StgControlScriptManager::ID_INVALID)return {};
    auto res=GetScript(idShotScript_);
    return res!=NULL&&res->IsLoad()?res:ref_count_ptr<ManagedScript>{};
}

// StgStageScriptObjectManager
// Stage tables have a single main-thread owner. Escaping shells detach before
// that owner disappears, including deleted objects still held by a script.
template<class T>
struct StgComponent<T>::Store::Data {
  engine::ecs::SparseSet<T>   entries;
  std::vector<StgComponent*>  bound;
};

template<class T>
StgComponent<T>::Store::Store(): data(std::make_unique<Data>()) {}

template<class T>
StgComponent<T>::Store::~Store() {
  for (auto* entry: data->bound)
    if (entry) entry->Detach();
}

template<class T>
StgComponent<T>::~StgComponent() {
  if (!table_) return;
  table_->data->bound[id_] = nullptr;
  table_->data->entries.erase(id_);
}

template<class T>
void StgComponent<T>::Detach() {
  if (!table_) return;
  auto& store      = *table_->data;
  table_           = nullptr;
  store.bound[id_] = nullptr;
  if (auto* old = store.entries.find(id_)) {
    local_ = std::make_unique<T>(std::move(*old));
    store.entries.erase(id_);
  }
}

template<class T>
void StgComponent<T>::Bind(Store& store, unsigned id) {
  if (table_ == &store && id_ == id) return;
  Detach();
  auto& data = *store.data;
  if (id >= data.bound.size()) data.bound.resize(std::size_t{id} + 1);
  if (auto* prior = data.bound[id]) {
    prior->Detach();
  }
  data.bound[id] = this;
  table_         = &store;
  id_            = id;
  if (local_) {
    data.entries.get(id) = std::move(*local_);
    local_.reset();
  }
}

template<class T>
T* StgComponent<T>::Find() const {
  return table_ ? table_->data->entries.find(id_) : local_.get();
}

template<class T>
T& StgComponent<T>::Get() {
  if (table_) return table_->data->entries.get(id_);
  if (!local_) local_ = std::make_unique<T>();
  return *local_;
}
template class StgComponent<StgHitboxes>;

void MotionState::_Move(bool selected){
    using Context=engine::stg::MotionContext;
    auto resolve=[this](int id)->Context::Point{
        auto* obj=stage_->GetMainObjectManager()->Movement(id);
        if(!obj)return {};
        return engine::stg::Position{obj->GetPositionX(),obj->GetPositionY()};
    };
    auto player=[this]()->Context::Point{
        auto p=stage_->GetPlayerObject();
        if(p==NULL)return {};
        return engine::stg::Position{p->GetX(),p->GetY()};
    };
    auto attract=[this](unsigned id){
        auto& objects=stage_->GetItemManager()->Objects();
        return bool(objects.items_.flags[objects.Index(id)].attract);
    };
    Context context{resolve,player,+[]{return true;},attract};
    if(selected)prepare_item(context);
    else step(context);
}

struct StgStageScriptObjectManager::Batch {
    ShotExtras extras;
    MotionDomain plans,items;
    engine::world::PagedRows<MotionState> item_motion;
    std::vector<MotionState> shot_motion;
    bool active{};
};

auto StgStageScriptObjectManager::Extras()->ShotExtras& {return batch_->extras;}
static_assert(StgStageScript::OBJ_LOOSE_LASER==StgStageScript::OBJ_SHOT+int(ShotView::Beam::loose));
static_assert(StgStageScript::OBJ_STRAIGHT_LASER==StgStageScript::OBJ_SHOT+int(ShotView::Beam::straight));
static_assert(StgStageScript::OBJ_CURVE_LASER==StgStageScript::OBJ_SHOT+int(ShotView::Beam::curve));
int StgStageScriptObjectManager::AddNormal(_int64 owner,bool active,ShotView::Beam form){
    auto pri=double(stageController_->GetStageInformation()->GetShotObjectPriority())/(GetRenderBucketCapacity()-1);
    return insert_shot(owner,active,pri,form);
}
int StgStageScriptObjectManager::insert_shot(_int64 owner,bool active,double pri,ShotView::Beam form){
    EnsureSpace();
    auto id=world_.insert(engine::world::Kind::shot);
    if(id<shells_.size() && shells_[id]){shells_[id]->SetObjectManager(nullptr);shells_[id]=nullptr;}
    legacy_[id]=nullptr;
    auto i=shots_.append({id,owner,ShotView::OWNER_ENEMY,DirectGraphics::MODE_BLEND_NONE,pri,false},form);
    world_.relocate(id,i);
    ++totalObjectCreateCount_;
    batch_->shot_motion.emplace_back(stageController_).BindMotion(batch_->plans,id,form==ShotView::Beam::normal);
    if(active)ActivateObject(id,true);
    return int(id);
}
void StgStageScriptObjectManager::ReleaseShot(unsigned id){
    auto i=Index(id);
    auto& extras=batch_->extras;
    if(auto* ref=extras.contacts.find(id))(*ref)->retire();
    batch_->shot_motion[i].DetachMotion(true);
    shots_.erase(i);
    extras.contacts.erase(id);
    extras.records.erase(id);
    extras.curves.erase(id);
    if(auto* children=extras.pending.find(id)){
        auto remaining=std::move(*children);
        extras.pending.erase(id);
        if(!world_.pinned(id,Ticket(id)))remaining.remaining([&](auto const& v){if(id!=v.id&&Same(v.id,v.ticket))DeleteObject(v.id);});
        else extras.retired.owners.push_back({id,Ticket(id),std::move(remaining)});
    }
}
void StgStageScriptObjectManager::TickShot(int id){ShotView(*this,id).Work();}
MotionState* StgStageScriptObjectManager::Movement(int id, Slot slot){
    if(slot.kind()==engine::world::Kind::shot)return &batch_->shot_motion[slot.row];
    if(slot.kind()==engine::world::Kind::item)return &batch_->item_motion[slot.row];
    auto* base=Legacy(id,slot);
    return base?base->MovePart():nullptr;
}
double StgStageScriptObjectManager::BodyAxis(int id,bool y,std::optional<double> set){
    auto const slot=Resolve(id);
    auto& mover=*Movement(id,slot);
    if(set)SetAxis(mover,slot,y,*set);
    return y?mover.GetPositionY():mover.GetPositionX();
}
void StgStageScriptObjectManager::CompactBodies(bool clear){
    if(clear){batch_->shot_motion.clear();batch_->item_motion.clear();batch_->extras={};return;}
    SweepShots(Extras().retired);
    items_.compact(world_,batch_->item_motion);
    shots_.compact(world_,batch_->shot_motion);
}
int StgStageScriptObjectManager::AddItem(int type,_int64 owner){
    EnsureSpace();
    auto id=world_.insert(engine::world::Kind::item);
    if(id<shells_.size() && shells_[id]){shells_[id]->SetObjectManager(nullptr);shells_[id]=nullptr;}
    legacy_[id]=NULL;
    auto& mover=batch_->item_motion.emplace_back(stageController_);
    auto info = stageController_->GetStageInformation();
    double pri = double(info->GetItemObjectPriority()) / (GetRenderBucketCapacity() - 1);
    auto i=items_.append({id,owner,type,DirectGraphics::MODE_BLEND_ALPHA,pri,type==StgItemManager::ITEM_USER});
    world_.relocate(id,i);
    ++totalObjectCreateCount_;
    auto pattern = StgMovePattern(&mover, StgMovePattern::TYPE_OTHER);
    if(type==StgItemManager::ITEM_BONUS){
        pattern.SetItemMoveType(StgMovePattern::MOVE_TOPLAYER);
        items_.score[i] = info->GetGraze() / 40 * 10 + 300;
    }else if(type==StgItemManager::ITEM_SCORE){
        pattern.SetItemMoveType(StgMovePattern::MOVE_SCORE);
        items_.flags[i].permit=false;
    }else if(type!=StgItemManager::ITEM_USER){
        pattern.SetItemMoveType(StgMovePattern::MOVE_TOPOSITION_A);
        if(type==StgItemManager::ITEM_POWER||type==StgItemManager::ITEM_POWER_S)items_.score[i]=10;
    }
    mover.SetPattern(pattern);
    mover.BindMotion(batch_->items, id, true);
    return int(id);
}
void StgStageScriptObjectManager::ReleaseItem(unsigned row){
    batch_->item_motion[row].DetachMotion(true);
    items_.erase(row);
}
void StgStageScriptObjectManager::TickItem(int id){
    stageController_->GetItemManager()->Tick(id);
}

int StgStageScriptObjectManager::AddObject(Entry obj, bool active) {
  int id = DxScriptObjectManager::AddObject(obj, active);
  if (id < 0) return id;
  if(auto* move=obj->MovePart())move->BindMotion(batch_->plans,id,false);
  return id;
}

void StgStageScriptObjectManager::WorkActive() {
  using namespace engine::ecs;
  auto* ctx     = woo::BatchContext::active;
  auto* manager = stageController_->GetShotManager();
  auto* tap=woo::Order::active();
  if (!ctx || !manager || batch_->active || manager->EventsEnabled() || (tap&&tap->scalar)) {
    DxScriptObjectManager::WorkActive();
    return;
  }
  auto& shots = batch_->plans.motion;
  auto& items = batch_->items.motion;

  struct Guard {
    bool&   active;
    Motion& shots;
    Motion& items;

    ~Guard() {
      shots.reset_selection();
      items.reset_selection();
      active = false;
    }
  } guard{batch_->active, shots, items};

  batch_->active  = true;
  auto*   profile = woo::Profile::get();
  Motion* pending = nullptr;
  auto    flush   = [&] {
    if (!pending) return;
    auto                 n = pending->selected();
    auto                 r = manager->GetShotAutoDeleteClipRect();
    engine::simd::Bounds bounds{double(r.left), double(r.top), double(r.right), double(r.bottom)};
    if (pending == &items) {
      auto* graphics = DirectGraphics::GetBase();
      // Items use Woo's own 64-pixel clip margin and can enter from above.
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
      if(pending==&items){
        if(Item(ev.handle.id)&&pending->slot(ev.handle))stageController_->GetItemManager()->Clip(ev.handle.id);
        continue;
      }
      if(Shot(ev.handle.id)&&pending->slot(ev.handle))ShotView(*this,ev.handle.id).check_end(ev.notified);
    }
    pending = nullptr;
  };
  bool const trace=woo::Order::active()!=nullptr;
  if(profile)profile->passive+=world_.size()-world_.count(false);
  auto walk=[&]<bool observe>(){
  for (std::size_t row=0;row<world_.count(observe);++row){
    auto i=world_.work(row,observe);
    if constexpr(observe)if(Sprite(world_.ordered(i))){
      woo::Order::mark(woo::Order::work,world_.ordered(i),DxScript::OBJ_SPRITE_2D);
      flush(); // Only the trace consumes passive work markers and their relative retirement order.
      continue;
    }
    auto id=world_.ordered(i);
    bool item=Item(id), shot=Shot(id);
    auto* obj=item||shot?nullptr:GetObjectPointer(id);
    if(!item && !shot && (!obj||obj->IsDeleted()))continue;
    int type=item?item_code:shot?shot_type(id):obj->GetObjectType();
    if constexpr(observe){woo::Order::mark(woo::Order::work,id,type);
      if(item||shot)tap->body(id,Ticket(id).generation,BodyAxis(id,false),BodyAxis(id,true));}
    auto* pool=item?&items:&shots;
    if (pending && pending != pool) flush();
    if (!manager->EventsEnabled() && (item || type == StgStageScript::OBJ_SHOT)) {
      auto* moving=Movement(id);
      if constexpr(observe)woo::Order::xy(moving->GetPositionX(),moving->GetPositionY());
      auto  h      = moving->address();
      if (moving->batchable()) {
        auto select = [&] { return pool->select({h.id, h.generation}, static_cast<Id>(i)); };
        if (item) {
          auto r=Index(id);
          if(engine::stg::batch_item(items_,r,*moving,select,[&]{moving->_Move(true);})){
            pending=pool;
            continue;
          }
        } else {
          auto r=Index(id);
          if(engine::stg::batch_shot(shots_,r,*moving,batch_->extras.pending.find(id),[&](bool delayed,bool terminal){
            return pool->select({h.id,h.generation},static_cast<Id>(i),{delayed,terminal});
          })){
            pending = pool;
            continue;
          }
        }
      }
    }
    flush();
    auto keep = ActiveAt(i);
    if (profile) {
      ++profile->deferred;
      if(unsigned(type)<profile->slowTypes.size())++profile->slowTypes[type];
      if(item||type==StgStageScript::OBJ_SHOT)++profile->motionFallback;
    }
    if(shot)TickShot(id);else if(item)TickItem(id);else if(keep!=NULL&&!keep->IsDeleted())keep->Work();
  }
  };
  if(trace)walk.operator()<true>();
  else walk.operator()<false>();
  flush();
}
StgStageScriptObjectManager::StgStageScriptObjectManager(StgStageController* stageController)
{
	batch_=std::make_unique<Batch>();
    shot_code=StgStageScript::OBJ_SHOT;
    item_code=StgStageScript::OBJ_ITEM;
	stageController_ = stageController;
	SetMaxObject(256 * 256);

	idObjPleyer_ = DxScript::ID_INVALID;
}
StgStageScriptObjectManager::~StgStageScriptObjectManager()
{
    for(unsigned id=0;id<batch_->plans.movers.size();++id)
        if(auto* ref=Extras().contacts.find(id))(*ref)->retire();
	if (idObjPleyer_ != DxScript::ID_INVALID) {
		ref_count_ptr<StgPlayerObject>::unsync obj = ref_count_ptr<StgPlayerObject>::unsync::DownCast(GetObject(idObjPleyer_));
		if (obj != NULL)
			obj->Clear();
	}
}
int StgStageScriptObjectManager::CreatePlayerObject()
{
	//自機オブジェクト生成
	ref_count_ptr<StgPlayerObject>::unsync objPlayer = new StgPlayerObject(stageController_);
	idObjPleyer_ = AddObject(objPlayer);
	return idObjPleyer_;
}

// StgStageScript
struct StgStagePorts {
 using IntersectionState=::IntersectionState;
 using ColorAccess=::ColorAccess;
 using D3DCOLOR=::D3DCOLOR;
 using DxCircle=::DxCircle;
 using DxMath=::DxMath;
 using DxScriptObjectBase=::DxScriptObjectBase;
 using DxWidthLine=::DxWidthLine;
 using ErrorUtility=::ErrorUtility;
 using POINT=::POINT;
 using PathProperty=::PathProperty;
 using PseudoSlowInformation=::PseudoSlowInformation;
 using RECT=::RECT;
 using ReplayInformation=::ReplayInformation;
 using ScriptCommonData=::ScriptCommonData;
 using ScriptCommonDataManager=::ScriptCommonDataManager;
 using ScriptInformation=::ScriptInformation;
 using ScriptManager=::ScriptManager;
 using StgControlScriptManager=::StgControlScriptManager;
 using StgEnemyBossObject=::StgEnemyBossObject;
 using StgEnemyBossSceneData=::StgEnemyBossSceneData;
 using StgEnemyBossSceneObject=::StgEnemyBossSceneObject;
 using StgEnemyManager=::StgEnemyManager;
 using StgEnemyObject=::StgEnemyObject;
 using StgIntersectionManager=::StgIntersectionManager;
 using StgIntersectionObject=::StgIntersectionObject;
 using StgIntersectionTarget=::StgIntersectionTarget;
 using StgIntersectionTarget_Circle=::StgIntersectionTarget_Circle;
 using StgIntersectionTarget_Player=::StgIntersectionTarget_Player;
 using StgItemManager=::StgItemManager;
 using StgPlayerObject=::StgPlayerObject;
 using StgPlayerSpellManageObject=::StgPlayerSpellManageObject;
 using StgPlayerSpellObject=::StgPlayerSpellObject;
 using StgShapes=::StgShapes;
 using StgShotData=::StgShotData;
 using StgShotDataList=::StgShotDataList;
 using StgShotManager=::StgShotManager;
 using StgStageController=::StgStageController;
 using StgStageInformation=::StgStageInformation;
 using StgStageScriptManager=::StgStageScriptManager;
 using StgStageScriptObjectManager=::StgStageScriptObjectManager;
 using StgSystemController=::StgSystemController;

 template<class T> using Ref=gstd::ref_count_ptr<T>;
 template<class T> using Local=typename gstd::ref_count_ptr<T>::unsync;
 template<class T> using Weak=typename gstd::ref_count_weak_ptr<T>::unsync;
 template<class T> static T* make(auto&&... args){return new T(std::forward<decltype(args)>(args)...);}
};
StgStageScript::StgStageScript(StgStageController* stageController)
	: StgControlScript(stageController ? stageController->GetSystemController() : nullptr)
{
	stageController_ = stageController;

	typeScript_ = TYPE_STAGE;
  static constexpr auto stgFunctions=StgStageScript::stage_functions();
  _AddFunction<stgFunctions>();
  _AddFunction<engine::script::stg_stage_constants>();
	if (!stageController) return;

	ref_count_ptr<StgStageInformation> info = stageController_->GetStageInformation();
	mt_ = info->GetMersenneTwister();

	scriptManager_ = stageController_->GetScriptManagerP();
	StgStageScriptManager* scriptManager = (StgStageScriptManager*)scriptManager_;
	SetObjectManager(scriptManager->GetObjectManager());
}
int& StgStageScript::delay_blend(){return stageController_->GetShotManager()->delay_blend;}
StgStageScript::~StgStageScript()
{
}
ref_count_ptr<StgStageScriptObjectManager> StgStageScript::GetStgObjectManager()
{
 if(!scriptManager_)return {};
	StgStageScriptManager* scriptManager = (StgStageScriptManager*)scriptManager_;
	ref_count_ptr<StgStageScriptObjectManager> objectManager = scriptManager->GetObjectManager();
	return objectManager;
}

//STG制御共通関数：共通データ
StgStageSystemScript::StgStageSystemScript(StgStageController* stageController)
	: StgStageScript(stageController)
{
	typeScript_ = TYPE_SYSTEM;
  _AddFunction<engine::script::stg_stagesystem_constants>();
}
StgStageSystemScript::~StgStageSystemScript()
{
}

StgStageItemScript::StgStageItemScript(StgStageController* stageController)
	: StgStageScript(stageController)
{
	typeScript_ = TYPE_ITEM;
  _AddFunction<engine::script::stg_stageitem_constants>();
}
StgStageItemScript::~StgStageItemScript()
{
}

StgStageShotScript::StgStageShotScript(StgStageController* stageController)
	: StgStageScript(stageController)
{
	typeScript_ = TYPE_SHOT;
  _AddFunction<engine::script::stg_stageshot_constants>();
  static constexpr auto stgShotFunctions=StgStageShotScript::stageshot_functions();
  _AddFunction<stgShotFunctions>();
}
StgStageShotScript::~StgStageShotScript()
{
}
StgStagePlayerScript::StgStagePlayerScript(StgStageController* stageController)
	: StgStageScript(stageController)
{
	typeScript_ = TYPE_PLAYER;
  static constexpr auto stgPlayerFunctions=StgStagePlayerScript::stageplayer_functions();
  _AddFunction<stgPlayerFunctions>();
  _AddFunction<engine::script::stg_stageplayer_constants>();
}
StgStagePlayerScript::~StgStagePlayerScript()
{
}
gstd::ref_count_ptr<StgPlayerObject>::unsync StgStageScript::PlayerForLeaf(){
  return stageController_ ? stageController_->GetPlayerObject() : nullptr;
}
double gstd::object_leaf(NumericBinding binding,void* owner,double const* args,engine::world::SlotGuard* guard,unsigned tag) {
 return engine::script::object_leaf_dispatch<DxScript,StgStageScript,StgStageScriptObjectManager>(binding,owner,args,guard,tag);
}
