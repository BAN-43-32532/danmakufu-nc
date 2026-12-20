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

MotionState::MotionState(MotionState&& other) noexcept:MotionState(nullptr){*this=std::move(other);}
MotionState& MotionState::operator=(MotionState&& other) noexcept {
    if(this==&other)return *this;
    DetachMotion(true);
    slot_=std::exchange(other.slot_,Address{});
    posX_=other.posX_;posY_=other.posY_;framePattern_=other.framePattern_;
    current_=other.current_;
    current_.target_=this;
    pattern_=other.pattern_?&current_:nullptr;
    domain_=std::exchange(other.domain_,nullptr);
    motionId_=other.motionId_;
    residentAllowed_=other.residentAllowed_;
    pending_=other.pending_;
    stageController_=other.stageController_;
    if(domain_)domain_->movers[motionId_]=this;
    return *this;
}
void MotionState::BindMotion(MotionDomain& store,unsigned id,bool integrate){
    DetachMotion();
    if(id>=store.movers.size())store.movers.resize(std::size_t{id}+1);
    if(auto* prior=store.movers[id])prior->DetachMotion();
    store.movers[id]=this;
    motionId_=id;
    domain_=&store;
    residentAllowed_=integrate;
    RefreshMotion();
}
bool MotionState::PlanDue() const{
    return pending_ && domain_->plans.due(motionId_,framePattern_);
}
void MotionState::AddPattern(int delay,StgMovePattern pattern){
    if(!delay){_AttachReservedPattern(pattern);return;}
    domain_->plans.schedule(motionId_,static_cast<int>(unsigned(framePattern_)+unsigned(delay)),pattern);
    pending_=true;
}
void MotionState::_Move(){
    if(!pattern_)return;
    if(PlanDue()){
        auto next=domain_->plans.take(motionId_,framePattern_);
        pending_=domain_->plans.pending(motionId_);
        _AttachReservedPattern(*next);
    }
    pattern_->Move();
    ++framePattern_;
}

double& MotionState::FieldRef(Column column, double& fallback,bool write) {
  if (Bound()) {
    auto& pool = domain_->motion;
    if (auto* s = pool.slot({slot_.id, slot_.generation}))
      return write?pool.field(*s,static_cast<engine::ecs::Field>(column)):const_cast<double&>(pool.read(*s,static_cast<engine::ecs::Field>(column)));
  }
  return fallback;
}

void MotionState::ReleaseSlot() {
  if (!Bound()) return;
  auto&               pool = domain_->motion;
  engine::ecs::Handle h{slot_.id, slot_.generation};
  if (auto* s = pool.slot(h)) {
    using engine::ecs::Field;
    posX_   = pool.read(*s, Field::x);
    posY_   = pool.read(*s, Field::y);
    // Preserve exact lane values when changing the resident mode.
    auto* p = pattern_;
    p->speed_=pool.read(*s,Field::speed);
    p->angDirection_=pool.read(*s,Field::angle);
    p->acceleration_=pool.read(*s,Field::accel);
    p->angularVelocity_=pool.read(*s,Field::turn);
    p->maxSpeed_=pool.read(*s,Field::limit);
    p->maxSpeedY_=pool.read(*s,Field::limit_y);
    pool.erase(h);
  }
  pattern_->resident_ = false;
  slot_ = {};
}

void MotionState::DetachMotion(bool dying){
    if(!domain_)return;
    if(pending_)domain_->plans.erase(motionId_);
    pending_=false;
    domain_->movers[motionId_]=nullptr;
    if(dying && Bound())domain_->motion.erase({slot_.id,slot_.generation});
    else ReleaseSlot();
    domain_=nullptr;
}
void MotionState::SetPattern(StgMovePattern pattern){
    ReleaseSlot();
    current_=pattern;
    current_.target_=this;
    current_.resident_=false;
    pattern_=&current_;
    RefreshMotion();
}
void MotionState::RefreshMotion(){
    using namespace engine::ecs;
    ReleaseSlot();
    auto* p=pattern_;
    if(!domain_||!residentAllowed_||!p||p->typeMove_==StgMovePattern::TYPE_LINE)return;
    auto kind=p->typeMove_==StgMovePattern::TYPE_XY?Kind::linear:Kind::polar;
    if(p->typeMove_==StgMovePattern::TYPE_OTHER){
        if(p->itemMode_==StgMovePattern::MOVE_NONE)return;
        kind=Kind::item;
    }
    auto h=domain_->motion.append(motionId_,kind,{posX_,posY_,p->speed_,p->angDirection_,p->acceleration_,p->angularVelocity_,p->maxSpeed_,p->maxSpeedY_});
    slot_={h.id,h.generation};
    p->resident_=true;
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
    extras.boxes.erase(id);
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
    auto& pattern = mover.current_;
    pattern = StgMovePattern(&mover, StgMovePattern::TYPE_OTHER);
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
    mover.pattern_ = &pattern;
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
      auto* p      = moving->pattern_;
      auto  h      = moving->slot_;
      if (moving->Bound() && !moving->PlanDue() && p && p->target_ == moving) {
        auto select = [&] { return pool->select({h.id, h.generation}, static_cast<Id>(i)); };
        if (item) {
          auto r=Index(id);
          auto& flags=items_.flags[r];
          auto kind=items_.type[r];
          bool score=!flags.user && kind==StgItemManager::ITEM_SCORE;
          if(p->typeMove_==StgMovePattern::TYPE_OTHER && (flags.user||kind!=StgItemManager::ITEM_BONUS)
              && (!score||items_.fade[r]<=30) && select()){
            p->MoveItem(false);
            ++p->frame_;
            ++moving->framePattern_;
            if(score)stageController_->GetItemManager()->Fade(id);
            if(flags.user)++items_.age[r];
            pending=pool;
            continue;
          }
        } else {
          auto r=Index(id);
          bool const relative = p->typeMove_ == StgMovePattern::TYPE_ANGLE
                             && !p->frameWork_
                             && p->idRalativeID_ != DxScript::ID_INVALID;
          // Tick counters during the existing active traversal. Hold delayed
          // lanes in place. Only terminal transitions and clips need Phase B.
          bool const delayed=shots_.delay[r]>0;
          bool const terminal=shots_.terminal(r);
          auto* schedule=batch_->extras.pending.find(id);
          if(!relative && shots_.delay[r]>=0 && (delayed || !schedule || schedule->empty())
             && (p->idShotData_==StgMovePattern::NO_CHANGE || p->idShotData_==shots_.image[r])
             && pool->select({h.id,h.generation},static_cast<Id>(i),{delayed,terminal})){
            if(!delayed){if(schedule)schedule->advance_empty();++p->frameWork_;++moving->framePattern_;}
            shots_.advance(r);
            if(!shots_.delay[r]&&!terminal)--shots_.expiry[r];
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
namespace {
constexpr auto stgFunctions = ::engine::script::collect_bindings<StgStageScript, gstd::BindingAdapter>();
static_assert(stgFunctions.size() == 185);
enum class StgFunctionConstants : int {
  SCREEN_WIDTH = 640,
  SCREEN_HEIGHT = 480,
  TYPE_ALL = StgStageScript::TYPE_ALL,
  TYPE_SHOT = StgStageScript::TYPE_SHOT,
  TYPE_CHILD = StgStageScript::TYPE_CHILD,
  TYPE_IMMEDIATE = StgStageScript::TYPE_IMMEDIATE,
  TYPE_FADE = StgStageScript::TYPE_FADE,
  TYPE_ITEM = StgStageScript::TYPE_ITEM,
  STATE_NORMAL = StgPlayerObject::STATE_NORMAL,
  STATE_HIT = StgPlayerObject::STATE_HIT,
  STATE_DOWN = StgPlayerObject::STATE_DOWN,
  STATE_END = StgPlayerObject::STATE_END,
  ITEM_1UP = StgItemManager::ITEM_1UP,
  ITEM_1UP_S = StgItemManager::ITEM_1UP_S,
  ITEM_SPELL = StgItemManager::ITEM_SPELL,
  ITEM_SPELL_S = StgItemManager::ITEM_SPELL_S,
  ITEM_POWER = StgItemManager::ITEM_POWER,
  ITEM_POWER_S = StgItemManager::ITEM_POWER_S,
  ITEM_POINT = StgItemManager::ITEM_POINT,
  ITEM_POINT_S = StgItemManager::ITEM_POINT_S,
  ITEM_USER = StgItemManager::ITEM_USER,
  ITEM_MOVE_DOWN = StgMovePattern::MOVE_DOWN,
  ITEM_MOVE_TOPLAYER = StgMovePattern::MOVE_TOPLAYER,
  OBJ_PLAYER = StgStageScript::OBJ_PLAYER,
  OBJ_SPELL_MANAGE = StgStageScript::OBJ_SPELL_MANAGE,
  OBJ_SPELL = StgStageScript::OBJ_SPELL,
  OBJ_ENEMY = StgStageScript::OBJ_ENEMY,
  OBJ_ENEMY_BOSS = StgStageScript::OBJ_ENEMY_BOSS,
  OBJ_ENEMY_BOSS_SCENE = StgStageScript::OBJ_ENEMY_BOSS_SCENE,
  OBJ_SHOT = StgStageScript::OBJ_SHOT,
  OBJ_LOOSE_LASER = StgStageScript::OBJ_LOOSE_LASER,
  OBJ_STRAIGHT_LASER = StgStageScript::OBJ_STRAIGHT_LASER,
  OBJ_CURVE_LASER = StgStageScript::OBJ_CURVE_LASER,
  OBJ_ITEM = StgStageScript::OBJ_ITEM,
  INFO_LIFE = StgStageScript::INFO_LIFE,
  INFO_DAMAGE_RATE_SHOT = StgStageScript::INFO_DAMAGE_RATE_SHOT,
  INFO_DAMAGE_RATE_SPELL = StgStageScript::INFO_DAMAGE_RATE_SPELL,
  INFO_SHOT_HIT_COUNT = StgStageScript::INFO_SHOT_HIT_COUNT,
  INFO_TIMER = StgStageScript::INFO_TIMER,
  INFO_TIMERF = StgStageScript::INFO_TIMERF,
  INFO_ORGTIMERF = StgStageScript::INFO_ORGTIMERF,
  INFO_IS_SPELL = StgStageScript::INFO_IS_SPELL,
  INFO_IS_LAST_SPELL = StgStageScript::INFO_IS_LAST_SPELL,
  INFO_IS_DURABLE_SPELL = StgStageScript::INFO_IS_DURABLE_SPELL,
  INFO_SPELL_SCORE = StgStageScript::INFO_SPELL_SCORE,
  INFO_REMAIN_STEP_COUNT = StgStageScript::INFO_REMAIN_STEP_COUNT,
  INFO_ACTIVE_STEP_LIFE_COUNT = StgStageScript::INFO_ACTIVE_STEP_LIFE_COUNT,
  INFO_ACTIVE_STEP_TOTAL_MAX_LIFE = StgStageScript::INFO_ACTIVE_STEP_TOTAL_MAX_LIFE,
  INFO_ACTIVE_STEP_TOTAL_LIFE = StgStageScript::INFO_ACTIVE_STEP_TOTAL_LIFE,
  INFO_ACTIVE_STEP_LIFE_RATE_LIST = StgStageScript::INFO_ACTIVE_STEP_LIFE_RATE_LIST,
  INFO_IS_LAST_STEP = StgStageScript::INFO_IS_LAST_STEP,
  INFO_PLAYER_SHOOTDOWN_COUNT = StgStageScript::INFO_PLAYER_SHOOTDOWN_COUNT,
  INFO_PLAYER_SPELL_COUNT = StgStageScript::INFO_PLAYER_SPELL_COUNT,
  INFO_CURRENT_LIFE = StgStageScript::INFO_CURRENT_LIFE,
  INFO_CURRENT_LIFE_MAX = StgStageScript::INFO_CURRENT_LIFE_MAX,
  INFO_ITEM_SCORE = StgStageScript::INFO_ITEM_SCORE,
  INFO_RECT = StgStageScript::INFO_RECT,
  INFO_DELAY_COLOR = StgStageScript::INFO_DELAY_COLOR,
  INFO_BLEND = StgStageScript::INFO_BLEND,
  INFO_COLLISION = StgStageScript::INFO_COLLISION,
  INFO_COLLISION_LIST = StgStageScript::INFO_COLLISION_LIST,
  EV_REQUEST_LIFE = StgStageScript::EV_REQUEST_LIFE,
  EV_REQUEST_TIMER = StgStageScript::EV_REQUEST_TIMER,
  EV_REQUEST_IS_SPELL = StgStageScript::EV_REQUEST_IS_SPELL,
  EV_REQUEST_IS_LAST_SPELL = StgStageScript::EV_REQUEST_IS_LAST_SPELL,
  EV_REQUEST_IS_DURABLE_SPELL = StgStageScript::EV_REQUEST_IS_DURABLE_SPELL,
  EV_REQUEST_SPELL_SCORE = StgStageScript::EV_REQUEST_SPELL_SCORE,
  EV_REQUEST_REPLAY_TARGET_COMMON_AREA = StgStageScript::EV_REQUEST_REPLAY_TARGET_COMMON_AREA,
  EV_TIMEOUT = StgStageScript::EV_TIMEOUT,
  EV_START_BOSS_SPELL = StgStageScript::EV_START_BOSS_SPELL,
  EV_GAIN_SPELL = StgStageScript::EV_GAIN_SPELL,
  EV_START_BOSS_STEP = StgStageScript::EV_START_BOSS_STEP,
  EV_END_BOSS_STEP = StgStageScript::EV_END_BOSS_STEP,
  EV_PLAYER_SHOOTDOWN = StgStageScript::EV_PLAYER_SHOOTDOWN,
  EV_PLAYER_SPELL = StgStageScript::EV_PLAYER_SPELL,
  EV_PLAYER_REBIRTH = StgStageScript::EV_PLAYER_REBIRTH,
  EV_PAUSE_ENTER = StgStageScript::EV_PAUSE_ENTER,
  EV_PAUSE_LEAVE = StgStageScript::EV_PAUSE_LEAVE,
  TARGET_ALL = StgStageScript::TARGET_ALL,
  TARGET_ENEMY = StgStageScript::TARGET_ENEMY,
  TARGET_PLAYER = StgStageScript::TARGET_PLAYER,
  NO_CHANGE = StgMovePattern::NO_CHANGE,
};
constexpr auto stgFunctionConstants = ::engine::script::collect_constants<StgFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgFunctionConstants.size() == 82);
static_assert(stgFunctions.size() + stgFunctionConstants.size() == 267);
}  // namespace
StgStageScript::StgStageScript(StgStageController* stageController)
	: StgControlScript(stageController ? stageController->GetSystemController() : nullptr)
{
	stageController_ = stageController;

	typeScript_ = TYPE_STAGE;
  _AddFunction<stgFunctions>();
  _AddFunction<stgFunctionConstants>();
	if (!stageController) return;

	ref_count_ptr<StgStageInformation> info = stageController_->GetStageInformation();
	mt_ = info->GetMersenneTwister();

	scriptManager_ = stageController_->GetScriptManagerP();
	StgStageScriptManager* scriptManager = (StgStageScriptManager*)scriptManager_;
	SetObjectManager(scriptManager->GetObjectManager());
}
StgStageScript::~StgStageScript()
{
}
ref_count_ptr<StgStageScriptObjectManager> StgStageScript::GetStgObjectManager()
{
	StgStageScriptManager* scriptManager = (StgStageScriptManager*)scriptManager_;
	ref_count_ptr<StgStageScriptObjectManager> objectManager = scriptManager->GetObjectManager();
	return objectManager;
}

//STG制御共通関数：共通データ
bool StgStageScript::Func_SaveCommonDataAreaToReplayFile(std::wstring name) {
  ref_count_ptr<StgStageInformation>          infoStage         = stageController_->GetStageInformation();
  ref_count_ptr<ReplayInformation::StageData> replayStageData   = infoStage->GetReplayData();
  ScriptCommonDataManager*                    commonDataManager = GetCommonDataManager();

  if (infoStage->IsReplay()) { RaiseError(L"call only in normal play (not replay)"); return {}; }

  std::string                     area        = to_mbcs(name);
  ref_count_ptr<ScriptCommonData> commonDataO = commonDataManager->GetData(area);
  if (commonDataO == NULL) return false;

  ref_count_ptr<ScriptCommonData> commonDataS = new ScriptCommonData();
  commonDataS->Copy(commonDataO);
  replayStageData->SetCommonData(area, commonDataS);

  return true;
}

bool StgStageScript::Func_LoadCommonDataAreaFromReplayFile(std::wstring name) {
  ref_count_ptr<StgStageInformation>          infoStage         = stageController_->GetStageInformation();
  ref_count_ptr<ReplayInformation::StageData> replayStageData   = infoStage->GetReplayData();
  ScriptCommonDataManager*                    commonDataManager = GetCommonDataManager();

  if (!infoStage->IsReplay()) { RaiseError(L"call only in replay"); return {}; }

  std::string                     area        = to_mbcs(name);
  ref_count_ptr<ScriptCommonData> commonDataS = replayStageData->GetCommonData(area);
  if (commonDataS == NULL) return false;

  ref_count_ptr<ScriptCommonData> commonDataO = new ScriptCommonData();
  commonDataO->Copy(commonDataS);
  commonDataManager->SetData(area, commonDataO);

  return true;
}

//STG共通関数：システム関連
std::wstring StgStageScript::Func_GetMainStgScriptPath() {
  ref_count_ptr<ScriptInformation> infoMain = stageController_->GetStageInformation()->GetMainScriptInformation();

  std::wstring path = infoMain->GetScriptPath();
  path              = PathProperty::GetUnique(path);

  return path;
}

std::wstring StgStageScript::Func_GetMainStgScriptDirectory() {
  ref_count_ptr<ScriptInformation> infoMain = stageController_->GetStageInformation()->GetMainScriptInformation();

  std::wstring path = infoMain->GetScriptPath();
  path              = PathProperty::GetUnique(path);

  std::wstring dir = PathProperty::GetFileDirectory(path);

  return dir;
}

void StgStageScript::Func_SetStgFrame(double left, double top, double right, double bottom, int min, int max) {
  RECT rect;
  rect.left   = (int) left;
  rect.top    = (int) top;
  rect.right  = (int) right;
  rect.bottom = (int) bottom;

  ref_count_ptr<StgStageInformation> stageInfo = stageController_->GetStageInformation();
  stageInfo->SetStgFrameRect(rect);
  stageInfo->SetStgFrameMinPriority(min);
  stageInfo->SetStgFrameMaxPriority(max);
}

void StgStageScript::Func_SetItemRenderPriorityI(int pri) {
  ref_count_ptr<StgStageInformation> info = stageController_->GetStageInformation();
  // pri = min(pri, info->GetStgFrameMaxPriority());
  // pri = max(pri, info->GetStgFrameMinPriority());
  info->SetItemObjectPriority(pri);
}

void StgStageScript::Func_SetShotRenderPriorityI(int pri) {
  ref_count_ptr<StgStageInformation> info = stageController_->GetStageInformation();
  // pri = min(pri, info->GetStgFrameMaxPriority());
  // pri = max(pri, info->GetStgFrameMinPriority());
  info->SetShotObjectPriority(pri);
}

double StgStageScript::Func_GetStgFrameRenderPriorityMinI() {
  double res = stageController_->GetStageInformation()->GetStgFrameMinPriority();
  return res;
}

double StgStageScript::Func_GetStgFrameRenderPriorityMaxI() {
  double res = stageController_->GetStageInformation()->GetStgFrameMaxPriority();
  return res;
}

double StgStageScript::Func_GetItemRenderPriorityI() {
  double res = stageController_->GetStageInformation()->GetItemObjectPriority();
  return res;
}

double StgStageScript::Func_GetShotRenderPriorityI() {
  double res = stageController_->GetStageInformation()->GetShotObjectPriority();
  return res;
}

double StgStageScript::Func_GetPlayerRenderPriorityI() {
  ref_count_ptr<StgStageScriptObjectManager> objectManager = GetStgObjectManager();
  int                                        idObjPlayer   = objectManager->GetPlayerObjectID();

  double           res = 30;
  StgPlayerObject* obj = dynamic_cast<StgPlayerObject*>(GetObjectPointer(idObjPlayer));
  if (obj != NULL) {
    double pri    = obj->GetRenderPriority();
    int    vacket = objectManager->GetRenderBucketCapacity();
    res           = pri * (vacket - 1);
  }
  return res;
}

double StgStageScript::Func_GetCameraFocusPermitPriorityI() {
  double res = stageController_->GetStageInformation()->GetCameraFocusPermitPriority();
  return res;
}

void StgStageScript::Func_CloseStgScene() {
  StgSystemController* systemController = stageController_->GetSystemController();

  ref_count_ptr<StgStageInformation> info = stageController_->GetStageInformation();
  info->SetEnd();
}

double StgStageScript::Func_GetReplayFps() {
  ref_count_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();

  int fps = 0;
  if (infoStage->IsReplay()) {
    ref_count_ptr<ReplayInformation::StageData> replayStageData = infoStage->GetReplayData();
    int                                         frame           = infoStage->GetCurrentFrame();
    fps                                                         = replayStageData->GetFramePerSecond(frame);
  }

  return (double) fps;
}

//STG共通関数：自機
double StgStageScript::Func_GetPlayerObjectID() {
  ref_count_ptr<StgStageScriptObjectManager> objectManager = GetStgObjectManager();
  double                                     res           = objectManager->GetPlayerObjectID();
  return res;
}

double StgStageScript::Func_GetPlayerScriptID() {
  StgStageScriptManager* scriptManager = stageController_->GetScriptManagerP();

  _int64 res = scriptManager->GetPlayerScriptID();
  return res;
}

void StgStageScript::Func_SetPlayerSpeed(double speedFast, double speedSlow) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetFastSpeed(speedFast);
  obj->SetSlowSpeed(speedSlow);
}

void StgStageScript::Func_SetPlayerClip(double left, double top, double right, double bottom) {
  ref_count_ptr<StgStageScriptObjectManager> objectManager = GetStgObjectManager();
  int                                        idObjPlayer   = objectManager->GetPlayerObjectID();

  StgPlayerObject* obj = dynamic_cast<StgPlayerObject*>(GetObjectPointer(idObjPlayer));
  if (obj == NULL) return;

  RECT rect;
  rect.left   = (int) left;
  rect.top    = (int) top;
  rect.right  = (int) right;
  rect.bottom = (int) bottom;
  obj->SetClip(rect);
}

void StgStageScript::Func_SetPlayerLife(double life) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetLife(life);
}

void StgStageScript::Func_SetPlayerSpell(double spell) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetSpell(spell);
}

void StgStageScript::Func_SetPlayerPower(double power) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetPower(power);
}

void StgStageScript::Func_SetPlayerInvincibilityFrame(int invi) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetInvincibilityFrame(invi);
}

void StgStageScript::Func_SetPlayerDownStateFrame(int frame) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetDownStateFrame(frame);
}

void StgStageScript::Func_SetPlayerRebirthFrame(int frame) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetRebirthFrame(frame);
  obj->SetRebirthFrameMax(frame);
}

void StgStageScript::Func_SetPlayerRebirthLossFrame(int frame) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetRebirthLossFrame(frame);
}

void StgStageScript::Func_SetPlayerAutoItemCollectLine(int posY) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetAutoItemCollectY(posY);
}

void StgStageScript::Func_SetForbidPlayerShot(bool bForbid) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetForbidShot(bForbid);
}

void StgStageScript::Func_SetForbidPlayerSpell(bool bForbid) {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  if (obj == NULL) return;

  obj->SetForbidSpell(bForbid);
}

double StgStageScript::Func_GetPlayerX() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  double                                 res = obj != NULL ? obj->GetX() : 0;
  return res;
}

double StgStageScript::Func_GetPlayerY() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  double                                 res = obj != NULL ? obj->GetY() : 0;
  return res;
}

double StgStageScript::Func_GetPlayerState() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  double                                 res = obj != NULL ? obj->GetState() : StgPlayerObject::STATE_END;
  return res;
}

std::vector<double> StgStageScript::Func_GetPlayerSpeed() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();

  std::vector<double> listValue;
  listValue.push_back(obj->GetFastSpeed());
  listValue.push_back(obj->GetSlowSpeed());

  return listValue;
}

std::vector<double> StgStageScript::Func_GetPlayerClip() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();

  RECT                clip = obj->GetClip();
  std::vector<double> listValue;
  listValue.push_back(clip.left);
  listValue.push_back(clip.top);
  listValue.push_back(clip.right);
  listValue.push_back(clip.bottom);

  return listValue;
}

double StgStageScript::Func_GetPlayerLife() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  double                                 res = obj != NULL ? obj->GetLife() : 0;
  return res;
}

double StgStageScript::Func_GetPlayerSpell() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  double                                 res = obj != NULL ? obj->GetSpell() : 0;
  return res;
}

double StgStageScript::Func_GetPlayerPower() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  double                                 res = obj != NULL ? obj->GetPower() : 0;
  return res;
}

double StgStageScript::Func_GetPlayerInvincibilityFrame() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  double                                 res = obj != NULL ? obj->GetInvincibilityFrame() : 0;
  return res;
}

double StgStageScript::Func_GetPlayerDownStateFrame() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  double                                 res = obj != NULL ? obj->GetDownStateFrame() : 0;
  return res;
}

double StgStageScript::Func_GetPlayerRebirthFrame() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  double                                 res = obj != NULL ? obj->GetRebirthFrame() : 0;
  return res;
}

double StgStageScript::Func_GetAngleToPlayer(int id) {
  ref_count_ptr<StgPlayerObject>::unsync objPlayer = stageController_->GetPlayerObject();
  if (objPlayer == NULL) return (double) -1;
  double px = objPlayer->GetPositionX();
  double py = objPlayer->GetPositionY();

  woo::Vec3 pos;
  if (!Objects().Position(id, pos)) return (double) -1;
  double tx = pos.x;
  double ty = pos.y;

  double angle = ::engine::math::atan2(py - ty, px - tx) * 180 / PAI;
  return (double) angle;
}

bool StgStageScript::Func_IsPermitPlayerShot() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  bool                                   res = obj != NULL ? obj->IsPermitShot() : false;
  return res;
}

bool StgStageScript::Func_IsPermitPlayerSpell() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  bool                                   res = obj != NULL ? obj->IsPermitSpell() : false;
  return res;
}

bool StgStageScript::Func_IsPlayerLastSpellWait() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  bool                                   res = obj != NULL ? obj->IsWaitLastSpell() : false;
  return res;
}

bool StgStageScript::Func_IsPlayerSpellActive() {
  bool                                   res       = false;
  ref_count_ptr<StgPlayerObject>::unsync objPlayer = stageController_->GetPlayerObject();
  if (objPlayer != NULL) {
    ref_count_ptr<StgPlayerSpellManageObject>::unsync objSpell = objPlayer->GetSpellManageObject();
    res                                                        = (objSpell != NULL && !objSpell->IsDeleted());
  }
  return res;
}

//STG共通関数：敵
double StgStageScript::Func_GetEnemyBossSceneObjectID() {
  StgEnemyManager* enemyManager = stageController_->GetEnemyManager();

  int                                            res = ID_INVALID;
  ref_count_ptr<StgEnemyBossSceneObject>::unsync obj = enemyManager->GetBossSceneObject();
  if (obj != NULL && !obj->IsDeleted()) res = obj->GetObjectID();

  return res;
}

std::vector<double> StgStageScript::Func_GetEnemyBossObjectID() {
  StgEnemyManager*                               enemyManager = stageController_->GetEnemyManager();
  ref_count_ptr<StgEnemyBossSceneObject>::unsync scene        = enemyManager->GetBossSceneObject();

  std::vector<double> listLD;
  if (scene != NULL) {
    ref_count_ptr<StgEnemyBossSceneData>::unsync data = scene->GetActiveData();
    if (data != NULL) {
      std::vector<ref_count_ptr<StgEnemyBossObject>::unsync> listEnemy = data->GetEnemyObjectList();
      for (int iEnemy = 0; iEnemy < listEnemy.size(); iEnemy++) {
        ref_count_ptr<StgEnemyBossObject>::unsync obj = listEnemy[iEnemy];
        if (obj->IsDeleted()) continue;
        int id = obj->GetObjectID();
        listLD.push_back(id);
      }
    }
  }

  return listLD;
}

std::vector<double> StgStageScript::Func_GetAllEnemyID() {
  StgEnemyManager* enemyManager = stageController_->GetEnemyManager();

  std::list<ref_count_ptr<StgEnemyObject>::unsync>& listEnemy = enemyManager->GetEnemyList();

  std::vector<double>                                        listLD;
  std::list<ref_count_ptr<StgEnemyObject>::unsync>::iterator itr = listEnemy.begin();
  for (; itr != listEnemy.end(); itr++) {
    ref_count_ptr<StgEnemyObject>::unsync obj = (*itr);
    if (obj->IsDeleted()) continue;
    int id = obj->GetObjectID();
    listLD.push_back(id);
  }

  return listLD;
}

std::vector<double> StgStageScript::Func_GetIntersectionRegistedEnemyID() {
  StgIntersectionManager* interSectionManager = stageController_->GetIntersectionManager();

  std::vector<double>                      listLD;
  std::vector<StgIntersectionTargetPoint>* listPoint = interSectionManager->GetAllEnemyTargetPoint();
  listLD.reserve(listPoint->size());
  for (int iPoint = 0; iPoint < listPoint->size(); iPoint++) {
    StgIntersectionTargetPoint& target = listPoint->at(iPoint);
    int                         id     = target.GetObjectID();
    listLD.push_back(id);
  }

  return listLD;
}

std::vector<gstd::value> StgStageScript::Func_GetAllEnemyIntersectionPosition() {
  StgIntersectionManager* interSectionManager = stageController_->GetIntersectionManager();

  std::vector<gstd::value>                 listV;
  std::vector<StgIntersectionTargetPoint>* listPoint = interSectionManager->GetAllEnemyTargetPoint();
  for (int iPoint = 0; iPoint < listPoint->size(); iPoint++) {
    StgIntersectionTargetPoint& target = listPoint->at(iPoint);
    POINT                       pos    = target.GetPoint();
    std::vector<double>         listLD;
    listLD.push_back(pos.x);
    listLD.push_back(pos.y);
    gstd::value v = CreateRealArrayValue(listLD);
    listV.push_back(v);
  }
  return listV;
}

std::vector<gstd::value> StgStageScript::Func_GetEnemyIntersectionPosition(double x, double y, int countRes) {
  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();

  struct SortDistance {
    static std::vector<POINT> Sort(int posX, int posY, std::vector<_int64>& listDist, std::vector<POINT>& listRes) {
      if (listDist.size() < 2) return listRes;
      std::sort(listDist.begin(), listDist.end());
      std::vector<POINT>  listResCopy  = listRes;
      std::vector<_int64> listDistCopy = listDist;

      for (int iRes = 0; iRes < listResCopy.size(); iRes++) {
        POINT& pos  = listResCopy[iRes];
        _int64 dist = (pos.x - posX) * (pos.x - posX) + (pos.y - posY) * (pos.y - posY);
        for (int iDist = 0; iDist < listDistCopy.size(); iDist++) {
          if (dist == listDistCopy[iDist]) {
            listRes[iDist]      = pos;
            listDistCopy[iDist] = -1;
            break;
          }
        }
      }

      return listRes;
    }
  };

  int posX = (int) x;
  int posY = (int) y;

  std::vector<StgIntersectionTargetPoint>* listPoint = intersectionManager->GetAllEnemyTargetPoint();
  std::vector<POINT>                       listRes;
  std::vector<_int64>                      listDist;
  if (countRes > 0) {
    auto const cap = std::min<std::size_t>(listPoint->size(), countRes);
    listRes.reserve(cap + 1);
    listDist.reserve(cap + 1);
  }
  int iPoint = 0;
  for (iPoint = 0; iPoint < listPoint->size() && countRes > 0; iPoint++) {
    StgIntersectionTargetPoint& target = listPoint->at(iPoint);
    POINT                       pos    = target.GetPoint();
    if (listRes.size() < countRes) {
      listRes.push_back(pos);
      listDist.push_back((pos.x - posX) * (pos.x - posX) + (pos.y - posY) * (pos.y - posY));

      if (listRes.size() == countRes) { listRes = SortDistance::Sort(posX, posY, listDist, listRes); }
    } else {
      _int64 dist   = (pos.x - posX) * (pos.x - posX) + (pos.y - posY) * (pos.y - posY);
      _int64 target = listDist[listDist.size() - 1];
      if (dist >= target) continue;

      for (int iDist = 0; iDist < listDist.size(); iDist++) {
        if (dist < listDist[iDist]) {
          listRes.insert(listRes.begin() + iDist, pos);
          listRes.pop_back();
          listDist.insert(listDist.begin() + iDist, dist);
          listDist.pop_back();
        }
      }
    }
  }

  std::vector<gstd::value> listV;
  if (listRes.size() > 1) listRes = SortDistance::Sort(posX, posY, listDist, listRes);
  listV.reserve(listRes.size());
  for (iPoint = 0; iPoint < listRes.size(); iPoint++) {
    POINT&              pos = listRes[iPoint];
    std::vector<double> listLD;
    listLD.push_back(pos.x);
    listLD.push_back(pos.y);
    gstd::value v = CreateRealArrayValue(listLD);
    listV.push_back(v);
  }
  return listV;
}

std::vector<gstd::value> StgStageScript::Func_GetEnemyIntersectionPositionByIdA1(int id) {
  // 引数1（敵オブジェクトID）自機からもアクセス可能
  // 指定した敵オブジェクトIDが持つ自機ショットへの当たり判定位置を全て取得
  // 二次元配列が返る。([<インデックス>][<0:x座標, 1:y座標>])　配列の0番目が最も敵本体の座標に近い
  StgEnemyObject* obj = dynamic_cast<StgEnemyObject*>(GetObjectPointer(id));

  std::vector<gstd::value> listV;
  if (obj != NULL) {
    std::map<_int64, POINT> mapPos;
    int                     enemyX = obj->GetPositionX();
    int                     enemyY = obj->GetPositionY();

    StgIntersectionManager*                  interSectionManager = stageController_->GetIntersectionManager();
    std::vector<StgIntersectionTargetPoint>* listPoint           = interSectionManager->GetAllEnemyTargetPoint();
    for (int iPoint = 0; iPoint < listPoint->size(); iPoint++) {
      StgIntersectionTargetPoint& target = listPoint->at(iPoint);
      if (target.GetObjectID() != id) continue;

      POINT  pos   = target.GetPoint();
      _int64 dist  = (pos.x - enemyX) * (pos.x - enemyX) + (pos.y - enemyY) * (pos.y - enemyY);
      mapPos[dist] = pos;
    }

    std::map<_int64, POINT>::iterator itr = mapPos.begin();
    for (; itr != mapPos.end(); itr++) {
      POINT               pos = (itr->second);
      std::vector<double> listLD;
      listLD.push_back(pos.x);
      listLD.push_back(pos.y);
      gstd::value v = CreateRealArrayValue(listLD);
      listV.push_back(v);
    }
  }

  return listV;
}

std::vector<gstd::value> StgStageScript::Func_GetEnemyIntersectionPositionByIdA2(int id, int tX, int tY) {
  // 引数3（敵オブジェクトID・x座標・y座標）自機からもアクセス可能
  // 指定した敵オブジェクトIDが持つ、自機ショットへの当たり判定のうち、指定座標に最も近い1つを取得
  // 配列が返る。([<0:x座標, 1:y座標>])

  StgEnemyObject* obj = dynamic_cast<StgEnemyObject*>(GetObjectPointer(id));

  std::vector<gstd::value> listV;
  if (obj != NULL) {
    std::map<_int64, POINT> mapPos;

    StgIntersectionManager*                  interSectionManager = stageController_->GetIntersectionManager();
    std::vector<StgIntersectionTargetPoint>* listPoint           = interSectionManager->GetAllEnemyTargetPoint();
    for (int iPoint = 0; iPoint < listPoint->size(); iPoint++) {
      StgIntersectionTargetPoint& target = listPoint->at(iPoint);
      if (target.GetObjectID() != id) continue;

      POINT  pos   = target.GetPoint();
      _int64 dist  = (pos.x - tX) * (pos.x - tX) + (pos.y - tY) * (pos.y - tY);
      mapPos[dist] = pos;
    }

    std::map<_int64, POINT>::iterator itr = mapPos.begin();
    for (; itr != mapPos.end(); itr++) {
      POINT               pos = (itr->second);
      std::vector<double> listLD;
      listLD.push_back(pos.x);
      listLD.push_back(pos.y);
      gstd::value v = CreateRealArrayValue(listLD);
      listV.push_back(v);
    }
  }

  return listV;
}

bool StgStageScript::Func_LoadEnemyShotData(std::wstring path) {
  StgShotManager* shotManager = stageController_->GetShotManager();

  path = PathProperty::GetUnique(path);

  bool res = shotManager->LoadEnemyShotData(path);

  return res;
}

bool StgStageScript::Func_ReloadEnemyShotData(std::wstring path) {
  StgShotManager* shotManager = stageController_->GetShotManager();

  path = PathProperty::GetUnique(path);

  bool res = shotManager->LoadEnemyShotData(path, true);

  return res;
}

//STG共通関数：弾
void StgStageScript::Func_DeleteShotAll(int typeDel, int typeTo) {
  switch (typeDel) {
  case TYPE_ALL  : typeDel = StgShotManager::DEL_TYPE_ALL; break;
  case TYPE_SHOT : typeDel = StgShotManager::DEL_TYPE_SHOT; break;
  case TYPE_CHILD: typeDel = StgShotManager::DEL_TYPE_CHILD; break;
  }

  switch (typeTo) {
  case TYPE_IMMEDIATE: typeTo = StgShotManager::TO_TYPE_IMMEDIATE; break;
  case TYPE_FADE     : typeTo = StgShotManager::TO_TYPE_FADE; break;
  case TYPE_ITEM     : typeTo = StgShotManager::TO_TYPE_ITEM; break;
  }

  stageController_->GetShotManager()->DeleteInCircle(typeDel, typeTo, ShotView::OWNER_ENEMY, 0, 0, 256 * 256);
}

void StgStageScript::Func_DeleteShotInCircle(int typeDel, int typeTo, int posX, int posY, double radius) {
  switch (typeDel) {
  case TYPE_ALL  : typeDel = StgShotManager::DEL_TYPE_ALL; break;
  case TYPE_SHOT : typeDel = StgShotManager::DEL_TYPE_SHOT; break;
  case TYPE_CHILD: typeDel = StgShotManager::DEL_TYPE_CHILD; break;
  }

  switch (typeTo) {
  case TYPE_IMMEDIATE: typeTo = StgShotManager::TO_TYPE_IMMEDIATE; break;
  case TYPE_FADE     : typeTo = StgShotManager::TO_TYPE_FADE; break;
  case TYPE_ITEM     : typeTo = StgShotManager::TO_TYPE_ITEM; break;
  }

  stageController_->GetShotManager()->DeleteInCircle(typeDel, typeTo, ShotView::OWNER_ENEMY, posX, posY, radius);
}
double StgStageScript::CreateNormalShot(StgStageScript* script,double const* args){
  StgStageController* stageController = script->stageController_;

	auto& world=static_cast<StgStageScriptObjectManager&>(script->Objects());
    int id=world.AddNormal(script->GetScriptID());
    ShotView obj(world,id);
	if (id != ID_INVALID) {
		stageController->GetShotManager()->AddShot(obj);
		double posX = args[0];
		double posY = args[1];
		double speed = args[2];
		double angle = args[3];
		int idShot = (int)args[4];
		int delay = (int)args[5];
		int typeOwner = script->GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

		obj->SetX(posX);
		obj->SetY(posY);
		obj.motion()->SetSpeed(speed);
		obj.motion()->SetDirectionAngle(angle);
		obj->SetOwnerType(typeOwner);
		obj->SetShotDataID(idShot);
		obj->SetDelay(delay);
	}

	return id;
}

double StgStageScript::Func_CreateShotA1(double x, double y, double speed, double angle, double shot, double delay) {
  double const args[]{x, y, speed, angle, shot, delay};
  return CreateNormalShot(this, args);
}

double StgStageScript::Func_CreateShotA2(
  double posX,
  double posY,
  double speed,
  double angle,
  double accele,
  double maxSpeed,
  int    idShot,
  int    delay
) {
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    stageController_->GetShotManager()->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->SetX(posX);
    obj->SetY(posY);
    obj.motion()->SetSpeed(speed);
    obj.motion()->SetDirectionAngle(angle);
    obj->SetOwnerType(typeOwner);
    obj->SetShotDataID(idShot);
    obj->SetDelay(delay);

    auto* objMove = obj.motion();
    auto* pattern = objMove->GetPattern();
    pattern->SetAcceleration(accele);
    pattern->SetMaxSpeed(maxSpeed);
  }

  return id;
}

double StgStageScript::Func_CreateShotOA1(int tId, double speed, double angle, int idShot, int delay) {
  woo::Vec3 target;
  if (!Objects().Position(tId, target)) return (double) ID_INVALID;

  double posX = target.x;
  double posY = target.y;

  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    stageController_->GetShotManager()->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->SetX(posX);
    obj->SetY(posY);
    obj.motion()->SetSpeed(speed);
    obj.motion()->SetDirectionAngle(angle);
    obj->SetOwnerType(typeOwner);
    obj->SetShotDataID(idShot);
    obj->SetDelay(delay);
  }

  return id;
}

double
StgStageScript::Func_CreateShotB1(double posX, double posY, double speedX, double speedY, int idShot, int delay) {
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    stageController_->GetShotManager()->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->SetX(posX);
    obj->SetY(posY);
    obj->SetOwnerType(typeOwner);
    obj->SetShotDataID(idShot);
    obj->SetDelay(delay);

    StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
    pattern.SetSpeedX(speedX);
    pattern.SetSpeedY(speedY);
    obj.motion()->SetPattern(pattern);
  }

  return id;
}

double StgStageScript::Func_CreateShotB2(
  double posX,
  double posY,
  double speedX,
  double speedY,
  double accelX,
  double accelY,
  double maxSpeedX,
  double maxSpeedY,
  int    idShot,
  int    delay
) {
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    stageController_->GetShotManager()->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->SetX(posX);
    obj->SetY(posY);
    obj->SetOwnerType(typeOwner);
    obj->SetShotDataID(idShot);
    obj->SetDelay(delay);

    StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
    pattern.SetSpeedX(speedX);
    pattern.SetSpeedY(speedY);
    pattern.SetAccelerationX(accelX);
    pattern.SetAccelerationY(accelY);
    pattern.SetMaxSpeedX(maxSpeedX);
    pattern.SetMaxSpeedY(maxSpeedY);
    obj.motion()->SetPattern(pattern);
  }

  return id;
}

double StgStageScript::Func_CreateShotOB1(int tId, double speedX, double speedY, int idShot, int delay) {
  woo::Vec3 target;
  if (!Objects().Position(tId, target)) return (double) ID_INVALID;

  double posX = target.x;
  double posY = target.y;

  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    stageController_->GetShotManager()->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->SetX(posX);
    obj->SetY(posY);
    obj->SetOwnerType(typeOwner);
    obj->SetShotDataID(idShot);
    obj->SetDelay(delay);

    StgMovePattern pattern(obj.motion(), StgMovePattern::TYPE_XY);
    pattern.SetSpeedX(speedX);
    pattern.SetSpeedY(speedY);
    obj.motion()->SetPattern(pattern);
  }

  return id;
}

double StgStageScript::Func_CreateLooseLaserA1(
  double posX,
  double posY,
  double speed,
  double angle,
  int    length,
  int    width,
  int    idShot,
  int    delay
) {
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID(), true, ShotView::Beam::loose);
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    stageController_->GetShotManager()->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->SetX(posX);
    obj->SetY(posY);
    obj.motion()->SetSpeed(speed);
    obj.motion()->SetDirectionAngle(angle);
    obj.data.lasers.set_length(obj.slot(), length);
    obj.data.lasers.set_width(obj.slot(), width);
    obj->SetShotDataID(idShot);
    obj->SetDelay(delay);
    obj->SetOwnerType(typeOwner);
  }

  return id;
}

double StgStageScript::Func_CreateStraightLaserA1(
  double posX,
  double posY,
  double angle,
  int    length,
  int    width,
  int    deleteFrame,
  int    idShot,
  int    delay
) {
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID(), true, ShotView::Beam::straight);
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    stageController_->GetShotManager()->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->SetX(posX);
    obj->SetY(posY);
    obj.data.lasers.direction[obj.slot()] = angle;
    obj.data.lasers.set_length(obj.slot(), length);
    obj.data.lasers.set_width(obj.slot(), width);
    obj->SetAutoDeleteFrame(deleteFrame);
    obj->SetShotDataID(idShot);
    obj->SetDelay(delay);
    obj->SetOwnerType(typeOwner);
  }
  return id;
}

double StgStageScript::Func_CreateCurveLaserA1(
  double posX,
  double posY,
  double speed,
  double angle,
  int    length,
  int    width,
  int    idShot,
  int    delay
) {
  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID(), true, ShotView::Beam::curve);
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    stageController_->GetShotManager()->AddShot(obj);
    int typeOwner = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY;

    obj->SetX(posX);
    obj->SetY(posY);
    obj.motion()->SetSpeed(speed);
    obj.motion()->SetDirectionAngle(angle);
    obj.data.lasers.set_length(obj.slot(), length);
    obj.data.lasers.set_width(obj.slot(), width);
    obj->SetShotDataID(idShot);
    obj->SetDelay(delay);
    obj->SetOwnerType(typeOwner);
  }

  return id;
}

void StgStageScript::Func_SetShotIntersectionCircle(int px, int py, int radius) {
  int typeTarget =
    GetScriptType() == TYPE_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT : StgIntersectionTarget::TYPE_ENEMY_SHOT;

  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  DxCircle                circle(px, py, radius);

  // 当たり判定
  ref_count_ptr<StgIntersectionTarget_Circle>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_CIRCLE)
    );
  target->SetTargetType(typeTarget);
  target->SetCircle(circle);

  intersectionManager->AddTarget(target);
}

void StgStageScript::Func_SetShotIntersectionLine(int px1, int py1, int px2, int py2, int width) {
  int typeTarget =
    GetScriptType() == TYPE_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT : StgIntersectionTarget::TYPE_ENEMY_SHOT;

  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  DxWidthLine             line(px1, py1, px2, py2, width);

  // 当たり判定
  ref_count_ptr<StgIntersectionTarget_Line>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Line>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_LINE)
    );
  target->SetTargetType(typeTarget);
  target->SetLine(line);

  intersectionManager->AddTarget(target);
}

std::vector<double> StgStageScript::Func_GetShotIdInCircleA1(int px, int py, int radius) {
  StgShotManager* shotManager = stageController_->GetShotManager();
  int             typeOwner   = GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_ENEMY : ShotView::OWNER_PLAYER;

  std::vector<int>    listID = shotManager->GetShotIdInCircle(typeOwner, px, py, radius);
  std::vector<double> listRes;
  for (int iID = 0; iID < listID.size(); iID++) listRes.push_back(listID[iID]);
  return listRes;
}

std::vector<double> StgStageScript::Func_GetShotIdInCircleA2(int px, int py, int radius, int target) {
  StgShotManager* shotManager = stageController_->GetShotManager();

  int typeOwner = ShotView::OWNER_NULL;
  switch (target) {
  case TARGET_ALL   : typeOwner = ShotView::OWNER_NULL; break;
  case TARGET_PLAYER: typeOwner = ShotView::OWNER_PLAYER; break;
  case TARGET_ENEMY : typeOwner = ShotView::OWNER_ENEMY; break;
  }

  std::vector<int>    listID = shotManager->GetShotIdInCircle(typeOwner, px, py, radius);
  std::vector<double> listRes;
  for (int iID = 0; iID < listID.size(); iID++) listRes.push_back(listID[iID]);
  return listRes;
}
int& StgStageScript::delay_blend() { return stageController_->GetShotManager()->delay_blend; }

void StgStageScript::set_graze_interval(int id, int frames) {
  auto& world = Objects();
  if (world.Shot(id) && world.shots_.form(world.Index(id)) == ShotView::Beam::normal)
    world.shots_.interval[world.Index(id)] = std::max(1, frames);
}

double StgStageScript::Func_GetShotCount(int target) {
  StgShotManager* shotManager = stageController_->GetShotManager();

  int typeOwner = ShotView::OWNER_NULL;
  switch (target) {
  case TARGET_ALL   : typeOwner = ShotView::OWNER_NULL; break;
  case TARGET_PLAYER: typeOwner = ShotView::OWNER_PLAYER; break;
  case TARGET_ENEMY : typeOwner = ShotView::OWNER_ENEMY; break;
  }

  int res = shotManager->GetShotCount(typeOwner);
  return res;
}

void StgStageScript::Func_SetShotAutoDeleteClip(double left, double top, double right, double bottom) {
  ref_count_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();

  RECT rect;
  rect.left   = -(int) left;
  rect.top    = -(int) top;
  rect.right  = (int) right;
  rect.bottom = (int) bottom;
  infoStage->SetShotAutoDeleteClip(rect);
}

gstd::value StgStageScript::Func_GetShotDataInfoA1(gstd::script_machine& vm, int idShot, int target, int type) {
  ref_count_ptr<StgStageInformation> infoStage = stageController_->GetStageInformation();

  StgShotManager*  shotManager = stageController_->GetShotManager();
  StgShotDataList* dataList =
    (target == TARGET_PLAYER) ? shotManager->GetPlayerShotDataList() : shotManager->GetEnemyShotDataList();

  ref_count_ptr<StgShotData>::unsync shotData = NULL;
  if (dataList != NULL) shotData = dataList->GetData(idShot);

  if (shotData == NULL) { RaiseError(ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_OUTOFRANGE_INDEX)); return {}; }

  gstd::value res;
  switch (type) {
  case INFO_RECT: {
    RECT                rect = shotData->GetRect(0);
    std::vector<double> list;
    list.push_back(rect.left);
    list.push_back(rect.top);
    list.push_back(rect.right);
    list.push_back(rect.bottom);
    res = CreateRealArrayValue(list);
    break;
  }

  case INFO_DELAY_COLOR: {
    D3DCOLOR color  = shotData->GetDelayColor();
    int      colorR = ColorAccess::GetColorR(color);
    int      colorG = ColorAccess::GetColorG(color);
    int      colorB = ColorAccess::GetColorB(color);

    std::vector<double> list;
    list.push_back(colorR);
    list.push_back(colorG);
    list.push_back(colorB);
    res = CreateRealArrayValue(list);
    break;
  }

  case INFO_BLEND: {
    int blendType = shotData->GetRenderType();
    res           = value(vm.get_engine()->get_real_type(), (double) blendType);
    break;
  }

  case INFO_COLLISION: {
    double                 radius     = 0;
    std::vector<DxCircle>* listCircle = shotData->GetIntersectionCircleList();
    if (listCircle->size() > 0) {
      DxCircle circle = listCircle->at(0);
      radius          = circle.GetR();
    }
    res = value(vm.get_engine()->get_real_type(), (double) radius);
    break;
  }

  case INFO_COLLISION_LIST: {
    std::vector<DxCircle>*   listCircle = shotData->GetIntersectionCircleList();
    std::vector<gstd::value> listValue;
    for (int iCircle = 0; iCircle < listCircle->size(); iCircle++) {
      DxCircle            circle = listCircle->at(iCircle);
      std::vector<double> list;
      list.push_back(circle.GetR());
      list.push_back(circle.GetX());
      list.push_back(circle.GetY());
      gstd::value val = CreateRealArrayValue(list);
      listValue.push_back(val);
    }
    res = CreateValueArrayValue(listValue);
    break;
  }
  }

  return res;
}

void StgStageScript::Func_StartShotScript(std::wstring path) {
  StgStageScriptManager* scriptManager = stageController_->GetScriptManagerP();

  if (scriptManager->GetShotScriptID() != StgControlScriptManager::ID_INVALID)
    return RaiseError(L"already started shot script");

  path = PathProperty::GetUnique(path);

  int    type     = GetScriptType();
  _int64 idScript = scriptManager->LoadScript(path, StgStageScript::TYPE_SHOT);
  scriptManager->StartScript(idScript);
  if (scriptManager->IsError()) return RaiseError(scriptManager->LoadError());
  scriptManager->SetShotScriptID(idScript);
}

//STG共通関数：アイテム
namespace {
int create_item(StgStageScript& script, StgStageController* stage, bool custom, int type, int x, int y,
                int score, std::optional<POINT> target = {}) {
  if (!script.CheckRunInMainThread()) return DxScript::ID_INVALID;
  auto* items = stage->GetItemManager();
  auto id = items->CreateItem(custom ? StgItemManager::ITEM_USER : type, script.GetScriptID());
  if (id != DxScript::ID_INVALID) {
    auto objects = stage->GetMainObjectManager();
    auto* mover = objects->Movement(id);
    mover->SetPositionX(x);
    mover->SetPositionY(y);
    objects->items_.score[objects->Index(id)] = score;
    mover->GetPattern()->SetToPosition(target ? *target : POINT{x, y - 128});
    if (custom) {
      items->SetImage(id, type);
      mover->GetPattern()->SetItemMoveType(StgMovePattern::MOVE_TOPOSITION_A);
    }
  }
  return id;
}
}

int StgStageScript::Func_CreateItemA1(int type, int x, int y, int score) {
  return create_item(*this, stageController_, false, type, x, y, score);
}

int StgStageScript::Func_CreateItemA2(int type, int x, int y, int tx, int ty, int score) {
  return create_item(*this, stageController_, false, type, x, y, score, POINT{tx, ty});
}

int StgStageScript::Func_CreateItemU1(int type, int x, int y, int score) {
  return create_item(*this, stageController_, true, type, x, y, score);
}

int StgStageScript::Func_CreateItemU2(int type, int x, int y, int tx, int ty, int score) {
  return create_item(*this, stageController_, true, type, x, y, score, POINT{tx, ty});
}

double StgStageScript::Func_CreateItemScore(double input_score, int x, int y) {
  if (!CheckRunInMainThread()) return {};
  auto* stage   = stageController_;
  auto  objects = stage->GetMainObjectManager();
  int   id      = stage->GetItemManager()->CreateItem(StgItemManager::ITEM_SCORE, GetScriptID());
  auto* move    = objects->Movement(id);
  move->SetPositionX(x);
  move->SetPositionY(y);
  objects->items_.score[objects->Index(id)] = static_cast<_int64>(input_score);
  return double(id);
}

void StgStageScript::Func_CollectAllItems() {
  StgItemManager* itemManager = stageController_->GetItemManager();
  itemManager->CollectItemsAll();
}

void StgStageScript::Func_CollectItemsByType(int type) {
  StgItemManager* itemManager = stageController_->GetItemManager();

  itemManager->CollectItemsByType(type);
}

void StgStageScript::Func_CollectItemsInCircle(int cx, int cy, int cr) {
  StgItemManager* itemManager = stageController_->GetItemManager();

  DxCircle circle(cx, cy, cr);
  itemManager->CollectItemsInCircle(circle);
}

void StgStageScript::Func_CancelCollectItems() {
  StgItemManager* itemManager = stageController_->GetItemManager();

  itemManager->CancelCollectItems();
}

void StgStageScript::Func_StartItemScript(std::wstring path) {
  StgStageScriptManager* scriptManager = stageController_->GetScriptManagerP();

  if (scriptManager->GetItemScriptID() != StgControlScriptManager::ID_INVALID)
    return RaiseError(L"already started item script");

  path = PathProperty::GetUnique(path);

  int    type     = GetScriptType();
  _int64 idScript = scriptManager->LoadScript(path, StgStageScript::TYPE_ITEM);
  scriptManager->StartScript(idScript);
  if (scriptManager->IsError()) return RaiseError(scriptManager->LoadError());
  scriptManager->SetItemScriptID(idScript);
}

void StgStageScript::Func_SetDefaultBonusItemEnable(bool bEnable) {
  StgItemManager* itemManager = stageController_->GetItemManager();

  itemManager->SetDefaultBonusItemEnable(bEnable);
}

bool StgStageScript::Func_LoadItemData(std::wstring path) {
  StgItemManager* itemManager = stageController_->GetItemManager();

  path = PathProperty::GetUnique(path);

  bool res = itemManager->LoadItemData(path);
  return res;
}

bool StgStageScript::Func_ReloadItemData(std::wstring path) {
  StgItemManager* itemManager = stageController_->GetItemManager();

  path = PathProperty::GetUnique(path);

  bool res = itemManager->LoadItemData(path, true);
  return res;
}

//STG共通関数：その他
void StgStageScript::Func_StartSlow(double selector, int fps) {
  int target = (int) selector;

  int slowTarget = PseudoSlowInformation::TARGET_ALL;
  int typeOwner =
    GetScriptType() == TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER : PseudoSlowInformation::OWNER_ENEMY;

  ref_count_ptr<PseudoSlowInformation> infoSlow = stageController_->GetSlowInformation();
  infoSlow->AddSlow(fps, typeOwner, slowTarget);
}

void StgStageScript::Func_StopSlow(double selector) {
  int target = (int) selector;

  int slowTarget = PseudoSlowInformation::TARGET_ALL;
  int typeOwner =
    GetScriptType() == TYPE_PLAYER ? PseudoSlowInformation::OWNER_PLAYER : PseudoSlowInformation::OWNER_ENEMY;

  ref_count_ptr<PseudoSlowInformation> infoSlow = stageController_->GetSlowInformation();
  infoSlow->RemoveSlow(typeOwner, slowTarget);
}

bool StgStageScript::Func_IsIntersected_Line_Circle(
  double x1,
  double y1,
  double x2,
  double y2,
  double width,
  double x,
  double y,
  double radius
) {
  DxWidthLine line(x1, y1, x2, y2, width);

  DxCircle circle(x, y, radius);

  bool res = DxMath::IsIntersected(circle, line);
  return res;
}

bool StgStageScript::Func_IsIntersected_Obj_Obj(int id1, int id2) {
  ShotView obj1(stage_objects(), id1);
  if (!obj1.valid()) return false;

  ShotView obj2(stage_objects(), id2);
  if (!obj2.valid()) return false;

  std::vector<ref_count_ptr<StgIntersectionTarget>::unsync> listTaget1 = obj1->GetIntersectionTargetList();
  std::vector<ref_count_ptr<StgIntersectionTarget>::unsync> listTaget2 = obj2->GetIntersectionTargetList();

  bool res = false;
  for (int iTarget1 = 0; iTarget1 < listTaget1.size() && !res; iTarget1++) {
    for (int iTarget2 = 0; iTarget2 < listTaget2.size() && !res; iTarget2++) {
      ref_count_ptr<StgIntersectionTarget>::unsync target1 = listTaget1[iTarget1];
      ref_count_ptr<StgIntersectionTarget>::unsync target2 = listTaget2[iTarget2];
      res                                                  = StgIntersectionManager::IsIntersected(target1, target2);
    }
  }
  return res;
}

//STD共通関数：移動オブジェクト操作
void StgStageScript::Func_ObjMove_SetSpeed(int id, double speed) {
  auto* obj = stage_objects().Movement(id);
  if (obj) obj->SetSpeed(speed);
}

void StgStageScript::Func_ObjMove_SetAngle(int id, double angle) {
  auto* obj = stage_objects().Movement(id);
  if (obj) obj->SetDirectionAngle(angle);
}

void StgStageScript::Func_ObjMove_SetAcceleration(int id, double param) {
  auto* obj = stage_objects().Movement(id);
  if (obj) obj->AnglePattern()->SetAcceleration(param);
}

void StgStageScript::Func_ObjMove_SetAngularVelocity(int id, double param) {
  auto* obj = stage_objects().Movement(id);
  if (obj) obj->AnglePattern()->SetAngularVelocity(param);
}

void StgStageScript::Func_ObjMove_SetMaxSpeed(int id, double param) {
  auto* obj = stage_objects().Movement(id);
  if (obj) obj->AnglePattern()->SetMaxSpeed(param);
}

void StgStageScript::Func_ObjMove_SetDestAtSpeed(int id, double tx, double ty, double speed) {
  auto* obj = stage_objects().Movement(id);
  if (obj == NULL) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.SetAtSpeed(tx, ty, speed);
  obj->SetPattern(pattern);
}

void StgStageScript::Func_ObjMove_SetDestAtFrame(int id, double tx, double ty, int frame) {
  auto* obj = stage_objects().Movement(id);
  if (obj == NULL) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.SetAtFrame(tx, ty, frame);
  obj->SetPattern(pattern);
}

void StgStageScript::Func_ObjMove_SetDestAtWeight(int id, double tx, double ty, double weight, double maxSpeed) {
  auto* obj = stage_objects().Movement(id);
  if (obj == NULL) return;

  StgMovePattern pattern(obj, StgMovePattern::TYPE_LINE);
  pattern.SetAtWait(tx, ty, weight, maxSpeed);
  obj->SetPattern(pattern);
}

//STG共通関数：敵オブジェクト操作
double StgStageScript::Func_ObjEnemy_Create(int type) {
  StgEnemyManager* enemyManager = stageController_->GetEnemyManager();

  ref_count_ptr<DxScriptObjectBase>::unsync obj;
  if (type == OBJ_ENEMY) {
    obj = new StgEnemyObject(stageController_);
  } else if (type == OBJ_ENEMY_BOSS) {
    ref_count_ptr<StgEnemyBossSceneObject>::unsync objScene = enemyManager->GetBossSceneObject();
    if (objScene == NULL) { RaiseError(L"EnemyBossSceneが作成されていません"); return ID_INVALID; }

    ref_count_ptr<StgEnemyBossSceneData>::unsync data = objScene->GetActiveData();
    int id = data != NULL ? data->GetEnemyBossIdInCreate() : ID_INVALID;
    if (id < 0) RaiseError(L"EnemyBossオブジェクトはこれ以上作成できません");
    return id;
  }

  int id = ID_INVALID;
  if (obj != NULL) {
    obj->SetObjectManager(objManager_.GetPointer());
    id = AddObject(obj, false);
  }
  return id;
}

void StgStageScript::Func_ObjEnemy_Regist(int id) {
  ref_count_ptr<StgEnemyObject>::unsync objEnemy =
    ref_count_ptr<StgEnemyObject>::unsync::DownCast(stageController_->GetMainRenderObject(id));
  if (objEnemy != NULL) {
    StgEnemyManager* enemyManager = stageController_->GetEnemyManager();
    enemyManager->AddEnemy(objEnemy);
    objEnemy->Activate();

    ActivateObject(objEnemy->GetObjectID(), true);
  }
}

gstd::value StgStageScript::Func_ObjEnemy_GetInfo(gstd::script_machine& vm, int id, int type) {
  StgEnemyObject* obj = dynamic_cast<StgEnemyObject*>(GetObjectPointer(id));
  if (obj == NULL) {
    switch (type) {
    case INFO_LIFE             :
    case INFO_DAMAGE_RATE_SHOT :
    case INFO_DAMAGE_RATE_SPELL:
    case INFO_SHOT_HIT_COUNT   : return value(vm.get_engine()->get_real_type(), (double) 0);
    }
    return value();
  }

  switch (type) {
  case INFO_LIFE             : return value(vm.get_engine()->get_real_type(), (double) obj->GetLife());
  case INFO_DAMAGE_RATE_SHOT : return value(vm.get_engine()->get_real_type(), (double) obj->GetShotDamageRate());
  case INFO_DAMAGE_RATE_SPELL: return value(vm.get_engine()->get_real_type(), (double) obj->GetSpellDamageRate());
  case INFO_SHOT_HIT_COUNT:
    return value(vm.get_engine()->get_real_type(), (double) obj->GetIntersectedPlayerShotCount());
  }

  return value();
}

void StgStageScript::Func_ObjEnemy_SetLife(int id, double param) {
  StgEnemyObject* obj = dynamic_cast<StgEnemyObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->SetLife(param);
}

void StgStageScript::Func_ObjEnemy_AddLife(int id, double inc) {
  StgEnemyObject* obj = dynamic_cast<StgEnemyObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->AddLife(inc);
}

void StgStageScript::Func_ObjEnemy_SetDamageRate(int id, double rateShot, double rateSpell) {
  StgEnemyObject* obj = dynamic_cast<StgEnemyObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->SetDamageRate(rateShot, rateSpell);
}

void StgStageScript::Func_ObjEnemy_AddIntersectionCircleA(int id, int px, int py, double radius) {
  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();

  ref_count_ptr<StgEnemyObject>::unsync obj = ref_count_ptr<StgEnemyObject>::unsync::DownCast(GetObject(id));
  if (obj == NULL) return;

  DxCircle circle(px, py, radius);

  // 当たり判定
  ref_count_weak_ptr<StgEnemyObject>::unsync          wObj = obj;
  ref_count_ptr<StgIntersectionTarget_Circle>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_CIRCLE)
    );
  target->SetTargetType(StgIntersectionTarget::TYPE_ENEMY);
  target->SetObject(wObj);
  target->SetCircle(circle);
  obj->AddIntersectionRelativeTarget(target);
}

void StgStageScript::Func_ObjEnemy_SetIntersectionCircleToShot(int id, int px, int py, double radius) {
  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();

  ref_count_ptr<StgEnemyObject>::unsync obj = ref_count_ptr<StgEnemyObject>::unsync::DownCast(GetObject(id));
  if (obj == NULL) return;

  DxCircle circle(px, py, radius);

  // 当たり判定
  ref_count_weak_ptr<StgEnemyObject>::unsync          wObj = obj;
  ref_count_ptr<StgIntersectionTarget_Circle>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_CIRCLE)
    );
  target->SetTargetType(StgIntersectionTarget::TYPE_ENEMY);
  target->SetObject(wObj);
  target->SetCircle(circle);
  intersectionManager->AddEnemyTargetToShot(target);
}

void StgStageScript::Func_ObjEnemy_SetIntersectionCircleToPlayer(int id, int px, int py, double radius) {
  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();

  ref_count_ptr<StgEnemyObject>::unsync obj = ref_count_ptr<StgEnemyObject>::unsync::DownCast(GetObject(id));
  if (obj == NULL) return;

  DxCircle circle(px, py, radius);

  // 当たり判定
  ref_count_weak_ptr<StgEnemyObject>::unsync          wObj = obj;
  ref_count_ptr<StgIntersectionTarget_Circle>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_CIRCLE)
    );
  target->SetTargetType(StgIntersectionTarget::TYPE_ENEMY);
  target->SetObject(wObj);
  target->SetCircle(circle);
  intersectionManager->AddEnemyTargetToPlayer(target);
}

//STG共通関数：敵ボスシーンオブジェクト操作
double StgStageScript::Func_ObjEnemyBossScene_Create() {
  if (!CheckRunInMainThread()) return {};

  StgEnemyManager* enemyManager = stageController_->GetEnemyManager();

  ref_count_ptr<DxScriptObjectBase>::unsync obj = new StgEnemyBossSceneObject(stageController_);

  int id = ID_INVALID;
  if (obj != NULL) {
    obj->SetObjectManager(objManager_.GetPointer());
    id = AddObject(obj, false);
  }
  return id;
}

void StgStageScript::Func_ObjEnemyBossScene_Regist(int id) {
  StgEnemyManager* enemyManager = stageController_->GetEnemyManager();

  ref_count_ptr<StgEnemyBossSceneObject>::unsync objScene =
    ref_count_ptr<StgEnemyBossSceneObject>::unsync::DownCast(stageController_->GetMainRenderObject(id));
  if (objScene != NULL) {
    if (!enemyManager->SetBossSceneObject(objScene)) return RaiseError(L"すでにEnemyBossSceneオブジェクトが存在します");
    objScene->Activate();
    if (stageController_->GetSystemInformation()->IsError()) return RaiseError(stageController_->GetSystemInformation()->GetErrorMessage());
    ActivateObject(objScene->GetObjectID(), true);
  }
}

void StgStageScript::Func_ObjEnemyBossScene_Add(int id, int step, std::wstring path) {
  StgEnemyBossSceneObject* obj = dynamic_cast<StgEnemyBossSceneObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  path = PathProperty::GetUnique(path);

  ref_count_ptr<StgEnemyBossSceneData>::unsync data = new StgEnemyBossSceneData();
  data->SetPath(path);
  obj->AddData(step, data);
}

void StgStageScript::Func_ObjEnemyBossScene_LoadInThread(int id) {
  StgEnemyBossSceneObject* obj = dynamic_cast<StgEnemyBossSceneObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->LoadAllScriptInThread();
}

gstd::value StgStageScript::Func_ObjEnemyBossScene_GetInfo(gstd::script_machine& vm, int id, int type) {
  StgEnemyBossSceneObject* obj = dynamic_cast<StgEnemyBossSceneObject*>(GetObjectPointer(id));
  if (obj == NULL) {
    switch (type) {
    case INFO_IS_SPELL                  :
    case INFO_IS_LAST_SPELL             :
    case INFO_IS_DURABLE_SPELL          :
    case INFO_IS_LAST_STEP              : return value(vm.get_engine()->get_boolean_type(), false);
    case INFO_TIMER                     :
    case INFO_TIMERF                    :
    case INFO_ORGTIMERF                 :
    case INFO_SPELL_SCORE               :
    case INFO_REMAIN_STEP_COUNT         :
    case INFO_ACTIVE_STEP_LIFE_COUNT    :
    case INFO_ACTIVE_STEP_TOTAL_MAX_LIFE:
    case INFO_ACTIVE_STEP_TOTAL_LIFE    :
    case INFO_PLAYER_SHOOTDOWN_COUNT    :
    case INFO_PLAYER_SPELL_COUNT        :
    case INFO_CURRENT_LIFE              :
    case INFO_CURRENT_LIFE_MAX          : return value(vm.get_engine()->get_real_type(), (double) 0);
    case INFO_ACTIVE_STEP_LIFE_RATE_LIST: return CreateRealArrayValue(std::vector<double>());
    }
    return value();
  }

  ref_count_ptr<StgEnemyBossSceneData>::unsync sceneData = obj->GetActiveData();
  switch (type) {
  case INFO_IS_SPELL: {
    bool res = false;
    if (sceneData != NULL) res = sceneData->IsSpellCard();
    return value(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_IS_LAST_SPELL: {
    bool res = false;
    if (sceneData != NULL) res = sceneData->IsLastSpell();
    return value(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_IS_DURABLE_SPELL: {
    bool res = false;
    if (sceneData != NULL) res = sceneData->IsDurable();
    return value(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_TIMER: {
    double res = 0;
    if (sceneData != NULL) {
      int timer = sceneData->GetSpellTimer();
      if (timer < 0) res = 99;
      else res = timer / STANDARD_FPS;
    }
    return CreateRealValue(res);
  }
  case INFO_TIMERF: {
    double res = 0;
    if (sceneData != NULL) { res = sceneData->GetSpellTimer(); }
    return CreateRealValue(res);
  }
  case INFO_ORGTIMERF: {
    double res = 0;
    if (sceneData != NULL) { res = sceneData->GetOriginalSpellTimer(); }
    return CreateRealValue(res);
  }
  case INFO_SPELL_SCORE: {
    double res = 0;
    if (sceneData != NULL) { res = sceneData->GetCurrentSpellScore(); }
    return CreateRealValue(res);
  }
  case INFO_REMAIN_STEP_COUNT         : return CreateRealValue(obj->GetRemainStepCount());
  case INFO_ACTIVE_STEP_LIFE_COUNT    : return CreateRealValue(obj->GetActiveStepLifeCount());
  case INFO_ACTIVE_STEP_TOTAL_MAX_LIFE: return CreateRealValue(obj->GetActiveStepTotalMaxLife());
  case INFO_ACTIVE_STEP_TOTAL_LIFE    : return CreateRealValue(obj->GetActiveStepTotalLife());
  case INFO_ACTIVE_STEP_LIFE_RATE_LIST: {
    std::vector<double> listLD;
    std::vector<double> listD = obj->GetActiveStepLifeRateList();
    for (int iLife = 0; iLife < listD.size(); iLife++) listLD.push_back(listD[iLife]);
    return CreateRealArrayValue(listLD);
  }
  case INFO_IS_LAST_STEP: {
    bool res = obj->GetRemainStepCount() == 0;
    res     &= (obj->GetActiveStepTotalLife() == 0);
    return value(vm.get_engine()->get_boolean_type(), res);
  }
  case INFO_PLAYER_SHOOTDOWN_COUNT: {
    double res = 0;
    if (sceneData != NULL) res = sceneData->GetPlayerShootDownCount();
    return CreateRealValue(res);
  }
  case INFO_PLAYER_SPELL_COUNT: {
    double res = 0;
    if (sceneData != NULL) res = sceneData->GetPlayerSpellCount();
    return CreateRealValue(res);
  }
  case INFO_CURRENT_LIFE: {
    double res = 0;
    if (sceneData != NULL) {
      int dataIndex = obj->GetDataIndex();
      res           = obj->GetActiveStepLife(dataIndex);
    }
    return CreateRealValue(res);
  }
  case INFO_CURRENT_LIFE_MAX: {
    double res = 0;
    if (sceneData != NULL) {
      int                  dataIndex = obj->GetDataIndex();
      std::vector<double>& listLife  = sceneData->GetLifeList();
      for (int iLife = 0; iLife < listLife.size(); iLife++) { res += listLife[iLife]; }
    }
    return CreateRealValue(res);
  }
  }

  return value();
}

void StgStageScript::Func_ObjEnemyBossScene_SetSpellTimer(int id, int timer) {
  StgEnemyBossSceneObject* obj = dynamic_cast<StgEnemyBossSceneObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<StgEnemyBossSceneData>::unsync sceneData = obj->GetActiveData();
  if (sceneData == NULL) return;

  sceneData->SetSpellTimer(timer);
}

void StgStageScript::Func_ObjEnemyBossScene_StartSpell(int id) {
  StgEnemyBossSceneObject* obj = dynamic_cast<StgEnemyBossSceneObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<StgEnemyBossSceneData>::unsync sceneData = obj->GetActiveData();
  if (sceneData == NULL) return;

  sceneData->SetSpellCard(true);
  ScriptManager* scriptManager = scriptManager_;
  scriptManager->RequestEventAll(EV_START_BOSS_SPELL);
}

//STG共通関数：弾オブジェクト操作
double StgStageScript::Func_ObjShot_Create(int type) {
  if (!CheckRunInMainThread()) return {};

  int id = ID_INVALID;
  if (type >= OBJ_SHOT && type <= OBJ_CURVE_LASER) {
    auto& world = stage_objects();
    id          = world.AddNormal(GetScriptID(), false, static_cast<ShotView::Beam>(type - OBJ_SHOT));
    ShotView(world, id).SetOwnerType(GetScriptType() == TYPE_PLAYER ? ShotView::OWNER_PLAYER : ShotView::OWNER_ENEMY);
  }
  return id;
}

void StgStageScript::Func_ObjShot_Regist(int id) {
  ShotView objShot(stage_objects(), id);
  if (objShot.valid()) {
    if (GetScriptType() == TYPE_PLAYER) {
      ref_count_ptr<StgPlayerObject>::unsync objPlayer = stageController_->GetPlayerObject();
      if (objPlayer != NULL && !objPlayer->IsPermitShot()) return;
    }

    StgShotManager* shotManager = stageController_->GetShotManager();
    shotManager->AddShot(objShot);

    ActivateObject(objShot->GetObjectID(), true);
  }
}

void StgStageScript::Func_ObjShot_SetSpellResist(int id, bool bRegist) {
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  double life = obj->GetLife();
  if (bRegist) {
    life = ShotView::LIFE_SPELL_REGIST;
  } else {
    if (life >= static_cast<double>(ShotView::LIFE_SPELL_UNREGIST)) life = ShotView::LIFE_SPELL_UNREGIST;
  }
  obj->SetLife(life);
}

void StgStageScript::Func_ObjShot_AddShotA1(int id, int idShot, int frame) {
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  obj->AddShot(frame, idShot, 0, 0);
}

void StgStageScript::Func_ObjShot_AddShotA2(int id, int idShot, int frame, double radius, double angle) {
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;

  obj->AddShot(frame, idShot, radius, angle);
}

void StgStageScript::Func_ObjShot_SetIntersectionCircleA1(int id, int radius) {
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;
  if (obj->GetDelay() > 0) return;

  obj->SetUserIntersectionMode(true);
  int typeTarget = obj->GetOwnerType() == ShotView::OWNER_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT
                                                                 : StgIntersectionTarget::TYPE_ENEMY_SHOT;

  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  int                     px                  = (int) obj->GetPositionX();
  int                     py                  = (int) obj->GetPositionY();
  DxCircle                circle(px, py, radius);

  // 当たり判定
  ref_count_ptr<StgIntersectionTarget_Circle>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_CIRCLE)
    );
  target->SetTargetType(typeTarget);
  target->SetCircle(circle);
  obj.RegisterTarget(target.GetPointer());

  intersectionManager->AddTarget(target);
}

void StgStageScript::Func_ObjShot_SetIntersectionCircleA2(int id, int px, int py, int radius) {
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;
  if (obj->GetDelay() > 0) return;

  obj->SetUserIntersectionMode(true);
  int typeTarget = obj->GetOwnerType() == ShotView::OWNER_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT
                                                                 : StgIntersectionTarget::TYPE_ENEMY_SHOT;

  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  DxCircle                circle(px, py, radius);

  // 当たり判定
  ref_count_ptr<StgIntersectionTarget_Circle>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_CIRCLE)
    );
  target->SetTargetType(typeTarget);
  target->SetCircle(circle);
  obj.RegisterTarget(target.GetPointer());

  intersectionManager->AddTarget(target);
}

void StgStageScript::Func_ObjShot_SetIntersectionLine(int id, int px1, int py1, int px2, int py2, int width) {
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return;
  if (obj->GetDelay() > 0) return;

  obj->SetUserIntersectionMode(true);
  int typeTarget = obj->GetOwnerType() == ShotView::OWNER_PLAYER ? StgIntersectionTarget::TYPE_PLAYER_SHOT
                                                                 : StgIntersectionTarget::TYPE_ENEMY_SHOT;

  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  DxWidthLine             line(px1, py1, px2, py2, width);

  // 当たり判定

  ref_count_ptr<StgIntersectionTarget_Line>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Line>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_LINE)
    );
  target->SetTargetType(typeTarget);
  obj.RegisterTarget(target.GetPointer());
  target->SetLine(line);

  intersectionManager->AddTarget(target);
}

gstd::value StgStageScript::Func_ObjShot_IsSpellResist(gstd::script_machine& vm, int id) {
  ShotView obj(stage_objects(), id);
  if (!obj.valid()) return value();

  bool res = obj->GetLife() == static_cast<double>(ShotView::LIFE_SPELL_REGIST);
  return value(vm.get_engine()->get_boolean_type(), res);
}

void StgStageScript::Func_ObjLaser_SetLength(int id, int length) {
  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.set_length(obj.slot(), length);
}

void StgStageScript::Func_ObjLaser_SetRenderWidth(int id, int width) {
  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.set_width(obj.slot(), width);
}

void StgStageScript::Func_ObjLaser_SetIntersectionWidth(int id, double diameter) {
  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  int width                             = (int) diameter / 2;
  obj.data.lasers.hit_width[obj.slot()] = width;
}

void StgStageScript::Func_ObjLaser_SetInvalidLength(int id, int start, int end) {
  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.trim_start[obj.slot()] = start;
  obj.data.lasers.trim_end[obj.slot()]   = end;
}

void StgStageScript::Func_ObjLaser_SetGrazeInvalidFrame(int id, int frame) {
  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.interval[obj.row] = frame > 0 ? frame : INT_MAX;
}

void StgStageScript::Func_ObjLaser_SetItemDistance(int id, double dist) {
  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return;

  obj.data.lasers.item_spacing[obj.slot()] = dist;
}

double StgStageScript::Func_ObjLaser_GetLength(int id) {
  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return 0;

  int length = obj.data.lasers.length[obj.slot()];
  return (double) length;
}

double StgStageScript::Func_ObjLaser_GetRenderWidth(int id) {
  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return 0;

  int width = obj.data.lasers.width[obj.slot()];
  return (double) width;
}

double StgStageScript::Func_ObjLaser_GetIntersectionWidth(int id) {
  ShotView obj(stage_objects(), id);
  if (obj.form() == ShotView::Beam::normal) return 0;

  int width = obj.data.lasers.hit_width[obj.slot()];
  return (double) width;
}

void StgStageScript::Func_ObjStLaser_SetAngle(int id, double angle) {
  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return;

  obj.data.lasers.direction[obj.slot()] = angle;
}

double StgStageScript::Func_ObjStLaser_GetAngle(int id) {
  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return 0;

  double angle = obj.data.lasers.direction[obj.slot()];
  return (double) angle;
}

void StgStageScript::Func_ObjStLaser_SetSource(int id, bool bEnable) {
  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::straight) return;

  obj.data.lasers.source[obj.slot()] = bEnable;
}

void StgStageScript::Func_ObjCrLaser_SetTipDecrement(int id, double dec) {
  ShotView obj(stage_objects(), id);
  if (obj.form() != ShotView::Beam::curve) return;

  dec                             = min(dec, 1);
  dec                             = max(dec, 0);
  obj.data.lasers.tip[obj.slot()] = dec;
}

//STG共通関数：アイテムオブジェクト操作
double StgStageScript::Func_ObjItem_Create(int kind) {
  if (!CheckRunInMainThread()) return {};
  auto type = kind;
  int  id   = type == StgItemManager::ITEM_USER
              ? stageController_->GetItemManager()->CreateItem(type, GetScriptID(), false)
              : ID_INVALID;
  return double(id);
}

void StgStageScript::Func_ObjItem_Regist(int id) {
  if (!CheckRunInMainThread()) return;
  stageController_->GetItemManager()->AddItem(id);
}

void StgStageScript::Func_ObjItem_SetItemID(int id, int image) {
  if (Objects().Item(id)) stageController_->GetItemManager()->SetImage(id, image);
}

void StgStageScript::Func_ObjItem_SetRenderScoreEnable(int id, bool enabled) {
  auto& manager = Objects();
  if (manager.Item(id)) manager.items_.flags[manager.Index(id)].show_score = enabled;
}

void StgStageScript::Func_ObjItem_SetAutoCollectEnable(int id, bool enabled) {
  auto& manager = Objects();
  if (manager.Item(id)) manager.items_.flags[manager.Index(id)].permit = enabled;
}

void StgStageScript::Func_ObjItem_SetDefinedMovePatternA1(int id, int pattern) {
  auto& manager = stage_objects();
  if (manager.Item(id)) {
    auto*          mover = manager.Movement(id);
    StgMovePattern move(mover, StgMovePattern::TYPE_OTHER);
    move.SetItemMoveType(pattern);
    mover->SetPattern(move);
  }
}

gstd::value StgStageScript::Func_ObjItem_GetInfo(gstd::script_machine& vm, int id, int selector) {
  auto& manager = Objects();
  if (selector != INFO_ITEM_SCORE) return {};
  return value(
    vm.get_engine()->get_real_type(), manager.Item(id) ? double(manager.items_.score[manager.Index(id)]) : 0.
  );
}

//STG共通関数：自機オブジェクト操作
void StgStageScript::Func_ObjPlayer_AddIntersectionCircleA1(int id, int px, int py, double rHit, double rGraze) {
  ref_count_ptr<StgPlayerObject>::unsync obj = ref_count_ptr<StgPlayerObject>::unsync::DownCast(GetObject(id));
  if (obj == NULL) return;

  DxCircle circle(px, py, rHit);

  // 当たり判定
  ref_count_weak_ptr<StgPlayerObject>::unsync         wObj      = obj;
  ref_count_ptr<StgIntersectionTarget_Player>::unsync targetHit = new StgIntersectionTarget_Player(false);
  targetHit->SetObject(wObj);
  targetHit->SetCircle(circle);
  obj->AddIntersectionRelativeTarget(targetHit);

  // Graze判定
  circle.SetR(rHit + rGraze);
  ref_count_ptr<StgIntersectionTarget_Player>::unsync targetGraze = new StgIntersectionTarget_Player(true);
  targetGraze->SetObject(wObj);
  targetGraze->SetCircle(circle);
  obj->AddIntersectionRelativeTarget(targetGraze);
}

void StgStageScript::Func_ObjPlayer_AddIntersectionCircleA2(int id, int px, int py, double rGraze) {
  ref_count_ptr<StgPlayerObject>::unsync obj = ref_count_ptr<StgPlayerObject>::unsync::DownCast(GetObject(id));
  if (obj == NULL) return;

  DxCircle circle(px, py, 0);

  // Graze判定
  ref_count_weak_ptr<StgPlayerObject>::unsync wObj = obj;
  circle.SetR(rGraze);
  ref_count_ptr<StgIntersectionTarget_Player>::unsync targetGraze = new StgIntersectionTarget_Player(true);
  targetGraze->SetObject(wObj);
  targetGraze->SetCircle(circle);
  obj->AddIntersectionRelativeTarget(targetGraze);
}

void StgStageScript::Func_ObjPlayer_ClearIntersection(int id) {
  ref_count_ptr<StgPlayerObject>::unsync obj = ref_count_ptr<StgPlayerObject>::unsync::DownCast(GetObject(id));
  if (obj == NULL) return;
  obj->ClearIntersectionRelativeTarget();
}

// Collision queries do not require a callback endpoint.
static IntersectionState* collision_state(DxScript& script,int id){
    auto& world=static_cast<StgStageScriptObjectManager&>(script.Objects());
    if(!world.Shot(id))return dynamic_cast<StgIntersectionObject*>(world.GetObjectPointer(id));
    if(auto* hit=world.Hit(id,false).GetPointer())return hit;
    return world.Extras().records.find(id);
}

gstd::value StgStageScript::Func_ObjCol_IsIntersected(gstd::script_machine& vm, int id) {
  auto* state = collision_state(*this, id);
  if (!state && !Objects().Shot(id)) return {};
  return value(vm.get_engine()->get_boolean_type(), state && state->IsIntersected());
}

gstd::value StgStageScript::Func_ObjCol_GetListOfIntersectedEnemyID(int id) {
  auto* state = collision_state(*this, id);
  if (!state && !Objects().Shot(id)) return {};
  std::vector<double> ids;
  if (state)
    for (auto other: state->GetIntersectedIdList())
      if (dynamic_cast<StgEnemyObject*>(Objects().GetObjectPointer(other))) ids.push_back(other);
  return CreateRealArrayValue(ids);
}

double StgStageScript::Func_ObjCol_GetIntersectedCount(int id) {
  auto* state = collision_state(*this, id);
  return state ? double(state->GetIntersectedIdList().size()) : 0.;
}

// StgSystemScript
namespace {
enum class StgSystemFunctionConstants : int {
  marker [[=::engine::script::ScriptConst{"__stgSystemFunction__"}]] = 0,
};
constexpr auto stgSystemFunctionConstants = ::engine::script::collect_constants<StgSystemFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgSystemFunctionConstants.size() == 1);
}  // namespace
StgStageSystemScript::StgStageSystemScript(StgStageController* stageController)
	: StgStageScript(stageController)
{
	typeScript_ = TYPE_SYSTEM;
  _AddFunction<stgSystemFunctionConstants>();
}
StgStageSystemScript::~StgStageSystemScript()
{
}

// StgStageItemScript
namespace {
enum class StgItemFunctionConstants : int {
  EV_GET_ITEM = StgStageItemScript::EV_GET_ITEM,
  EV_DELETE_SHOT_TO_ITEM = StgStageItemScript::EV_DELETE_SHOT_TO_ITEM,
  EV_GRAZE = StgStagePlayerScript::EV_GRAZE,
};
constexpr auto stgItemFunctionConstants = ::engine::script::collect_constants<StgItemFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgItemFunctionConstants.size() == 3);
}  // namespace
StgStageItemScript::StgStageItemScript(StgStageController* stageController)
	: StgStageScript(stageController)
{
	typeScript_ = TYPE_ITEM;
  _AddFunction<stgItemFunctionConstants>();
}
StgStageItemScript::~StgStageItemScript()
{
}

// StgStageShotScript
namespace {
enum class StgShotFunctionConstants : int {
  EV_DELETE_SHOT_IMMEDIATE = StgStageScript::EV_DELETE_SHOT_IMMEDIATE,
  EV_DELETE_SHOT_TO_ITEM = StgStageScript::EV_DELETE_SHOT_TO_ITEM,
  EV_DELETE_SHOT_FADE = StgStageScript::EV_DELETE_SHOT_FADE,
};
constexpr auto stgShotFunctionConstants = ::engine::script::collect_constants<StgShotFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgShotFunctionConstants.size() == 3);
constexpr auto stgShotFunctions = ::engine::script::collect_bindings<StgStageShotScript, gstd::BindingAdapter>();
static_assert(stgShotFunctions.size() == 1);
static_assert(stgShotFunctionConstants.size() + stgShotFunctions.size() == 4);
}  // namespace
StgStageShotScript::StgStageShotScript(StgStageController* stageController)
	: StgStageScript(stageController)
{
	typeScript_ = TYPE_SHOT;
  _AddFunction<stgShotFunctionConstants>();
  _AddFunction<stgShotFunctions>();
}
StgStageShotScript::~StgStageShotScript()
{
}

void StgStageShotScript::Func_SetShotDeleteEventEnable(int type, bool bEnable) {
  StgShotManager* shotManager = stageController_->GetShotManager();
  shotManager->SetDeleteEventEnableByType(type, bEnable);
}

// StgPlayerScript
namespace {
constexpr auto stgPlayerFunctions = ::engine::script::collect_bindings<StgStagePlayerScript, gstd::BindingAdapter>();
static_assert(stgPlayerFunctions.size() == 12);
enum class StgPlayerFunctionConstants : int {
  EV_REQUEST_SPELL = StgStagePlayerScript::EV_REQUEST_SPELL,
  EV_GRAZE = StgStagePlayerScript::EV_GRAZE,
  EV_HIT = StgStagePlayerScript::EV_HIT,
  EV_GET_ITEM = StgStageItemScript::EV_GET_ITEM,
};
constexpr auto stgPlayerFunctionConstants = ::engine::script::collect_constants<StgPlayerFunctionConstants, gstd::function,
  [](std::string_view name, auto n) { return gstd::function{name, gstd::constant<n.value>::func, 0}; }>();
static_assert(stgPlayerFunctionConstants.size() == 4);
static_assert(stgPlayerFunctions.size() + stgPlayerFunctionConstants.size() == 16);
}  // namespace
StgStagePlayerScript::StgStagePlayerScript(StgStageController* stageController)
	: StgStageScript(stageController)
{
	typeScript_ = TYPE_PLAYER;
  _AddFunction<stgPlayerFunctions>();
  _AddFunction<stgPlayerFunctionConstants>();
}
StgStagePlayerScript::~StgStagePlayerScript()
{
}

//自機専用関数
gstd::value StgStagePlayerScript::Func_CreatePlayerShotA1(
  gstd::script_machine& vm,
  double                posX,
  double                posY,
  double                speed,
  double                angle,
  double                damage,
  double                life,
  int                   idShot
) {
  ref_count_ptr<StgPlayerObject>::unsync objPlayer = stageController_->GetPlayerObject();
  if (objPlayer != NULL && !objPlayer->IsPermitShot()) return value();

  auto&    world = stage_objects();
  int      id    = world.AddNormal(GetScriptID());
  ShotView obj(world, id);
  if (id != ID_INVALID) {
    stageController_->GetShotManager()->AddShot(obj);

    obj->SetOwnerType(ShotView::OWNER_PLAYER);
    obj->SetX(posX);
    obj->SetY(posY);
    obj.motion()->SetSpeed(speed);
    obj.motion()->SetDirectionAngle(angle);
    obj->SetLife(life);
    obj->SetDamage(damage);
    obj->SetShotDataID(idShot);
  }

  return value(vm.get_engine()->get_real_type(), (double) id);
}

void StgStagePlayerScript::Func_CallSpell() {
  ref_count_ptr<StgPlayerObject>::unsync objPlayer = stageController_->GetPlayerObject();
  if (objPlayer == NULL) return;

  objPlayer->CallSpell();
}

bool StgStagePlayerScript::Func_LoadPlayerShotData(std::wstring path) {
  StgShotManager* shotManager = stageController_->GetShotManager();

  path = PathProperty::GetUnique(path);

  bool res = shotManager->LoadPlayerShotData(path);
  return res;
}

bool StgStagePlayerScript::Func_ReloadPlayerShotData(std::wstring path) {
  StgShotManager* shotManager = stageController_->GetShotManager();

  path = PathProperty::GetUnique(path);

  bool res = shotManager->LoadPlayerShotData(path, true);
  return res;
}

double StgStagePlayerScript::Func_GetSpellManageObject() {
  ref_count_ptr<StgPlayerObject>::unsync obj = stageController_->GetPlayerObject();
  int                                    id  = ID_INVALID;
  if (obj != NULL) {
    ref_count_ptr<StgPlayerSpellManageObject>::unsync objManage = obj->GetSpellManageObject();
    if (objManage != NULL) { id = objManage->GetObjectID(); }
  }
  return id;
}

//自機専用関数：スペルオブジェクト操作
double StgStagePlayerScript::Func_ObjSpell_Create() {
  if (!CheckRunInMainThread()) return {};

  ref_count_ptr<StgPlayerSpellObject>::unsync obj = new StgPlayerSpellObject(stageController_);

  int id = ID_INVALID;
  if (obj != NULL) {
    obj->SetObjectManager(objManager_.GetPointer());
    id = AddObject(obj, false);
  }
  return id;
}

void StgStagePlayerScript::Func_ObjSpell_Regist(int id) {
  ref_count_ptr<StgPlayerSpellObject>::unsync objSpell =
    ref_count_ptr<StgPlayerSpellObject>::unsync::DownCast(stageController_->GetMainRenderObject(id));
  if (objSpell != NULL) { ActivateObject(objSpell->GetObjectID(), true); }
}

void StgStagePlayerScript::Func_ObjSpell_SetDamage(int id, double damage) {
  ref_count_ptr<StgPlayerSpellObject>::unsync objSpell =
    ref_count_ptr<StgPlayerSpellObject>::unsync::DownCast(stageController_->GetMainRenderObject(id));
  if (objSpell == NULL) return;

  objSpell->SetDamage(damage);
}

void StgStagePlayerScript::Func_ObjSpell_SetPenetration(int id, double life) {
  ref_count_ptr<StgPlayerSpellObject>::unsync objSpell =
    ref_count_ptr<StgPlayerSpellObject>::unsync::DownCast(stageController_->GetMainRenderObject(id));
  if (objSpell == NULL) return;

  objSpell->SetLife(life);
}

void StgStagePlayerScript::Func_ObjSpell_SetEraseShot(int id, bool bEraseShot) {
  ref_count_ptr<StgPlayerSpellObject>::unsync objSpell =
    ref_count_ptr<StgPlayerSpellObject>::unsync::DownCast(stageController_->GetMainRenderObject(id));
  if (objSpell == NULL) return;

  objSpell->SetEraseShot(bEraseShot);
}

void StgStagePlayerScript::Func_ObjSpell_SetIntersectionCircle(int id, int px, int py, int radius) {
  ref_count_ptr<StgPlayerSpellObject>::unsync objSpell =
    ref_count_ptr<StgPlayerSpellObject>::unsync::DownCast(stageController_->GetMainRenderObject(id));
  if (objSpell == NULL) return;

  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  DxCircle                circle(px, py, radius);

  // 当たり判定
  ref_count_weak_ptr<StgPlayerSpellObject>::unsync    wObjSpell = objSpell;
  ref_count_ptr<StgIntersectionTarget_Circle>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_CIRCLE)
    );
  target->SetTargetType(StgIntersectionTarget::TYPE_PLAYER_SPELL);
  target->SetObject(wObjSpell);
  target->SetCircle(circle);

  intersectionManager->AddTarget(target);
}

void StgStagePlayerScript::Func_ObjSpell_SetIntersectionLine(int id, int px1, int py1, int px2, int py2, int width) {
  ref_count_ptr<StgPlayerSpellObject>::unsync objSpell =
    ref_count_ptr<StgPlayerSpellObject>::unsync::DownCast(stageController_->GetMainRenderObject(id));
  if (objSpell == NULL) return;

  StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
  DxWidthLine             line(px1, py1, px2, py2, width);

  // 当たり判定
  ref_count_weak_ptr<StgPlayerSpellObject>::unsync  wObjSpell = objSpell;
  ref_count_ptr<StgIntersectionTarget_Line>::unsync target =
    ref_count_ptr<StgIntersectionTarget_Line>::unsync::DownCast(
      intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_LINE)
    );
  target->SetTargetType(StgIntersectionTarget::TYPE_PLAYER_SPELL);
  target->SetObject(wObjSpell);
  target->SetLine(line);

  intersectionManager->AddTarget(target);
}

// Only explicit registry entries reach these leaves. Never specialize a user
// function just because its script-visible name resembles an engine call.
gstd::ref_count_ptr<StgPlayerObject>::unsync StgStageScript::PlayerForLeaf(){
  return stageController_->GetPlayerObject();
}
double gstd::object_leaf(NumericBinding binding,void* owner,double const* args,engine::world::SlotLookup& lookup,unsigned tag) {
  using enum NumericBinding;
  auto* script=static_cast<DxScript*>(owner);
  if(binding==shot_a1){lookup.reset();return StgStageScript::CreateNormalShot(static_cast<StgStageScript*>(owner),args);}
  if(binding==player_x||binding==player_y){
    auto player=static_cast<StgStageScript*>(owner)->PlayerForLeaf();
    return player==NULL?0.:(binding==player_x?player->GetX():player->GetY());
  }
  auto id=static_cast<int>(args[0]);
  auto& manager=script->Objects(); auto const slot=manager.Resolve(id,&lookup,(tag>>8)!=0);
  if(lookup.rejected())return 0.;
  if(binding==deleted)return slot.kind()==engine::world::Kind::vacant;
  if(slot.kind()==engine::world::Kind::sprite){
    auto view=manager.Row(slot);
    auto& cols=view.cols;
    auto i=view.row;
    switch(binding){
      case render_x_set:cols.position[i].x=args[1];break;
      case render_y_set:cols.position[i].y=args[1];break;
      case render_z:return cols.position[i].z;
      case alpha:view.SetAlpha(int(args[1]));break;
      case scale:cols.scale[i]=woo::Vec3(args[1],args[2],args[3]);break;
      case position:cols.position[i]=woo::Vec3(args[1],args[2],args[3]);break;
      case priority:cols.priority[i]=std::clamp(double(int(args[1]+.5))/(manager.GetRenderBucketCapacity()-1),0.,1.);break;
      case vertex:view.SetVertexPosition(int(args[1]),args[2],args[3],args[4]);break;
      default:break;
    }
    return 0.;
  }
  if(slot.body()){
    auto& items=manager.DrawData(slot);
    auto i=slot.row;
    auto& world=static_cast<StgStageScriptObjectManager&>(manager);
    auto* move=world.Movement(id,slot);
    switch(binding){
    case get_x:return move->GetPositionX();
    case get_y:return move->GetPositionY();
    case get_speed:return move->GetSpeed();
    case get_angle:return move->GetDirectionAngle();
    case set_speed:move->SetSpeed(args[1]);break;
    case set_angle:move->SetDirectionAngle(args[1]);break;
    case set_x:case render_x_set:world.SetAxis(*move,slot,false,args[1]);break;
    case set_y:case render_y_set:world.SetAxis(*move,slot,true,args[1]);break;
    case render_z:return items.z[i];
    case alpha:manager.BodyAlpha(slot,int(args[1]));break;
    case scale:items.scale[i]=woo::Vec3(args[1],args[2],args[3]);break;
    case position:world.SetAxis(*move,slot,false,args[1]);world.SetAxis(*move,slot,true,args[2]);items.z[i]=args[3];break;
    case priority:items.priority[i]=std::clamp(double(int(args[1]+.5))/(manager.GetRenderBucketCapacity()-1),0.,1.);break;
    default:break;
    }
    return 0.;
  }
  auto* base=manager.Legacy(id,slot);
  if(!base)return 0.;
  auto* render=base->RenderPart();
  switch(binding){
    case render_x_set:if(render)render->SetX(args[1]);break;
    case render_y_set:if(render)render->SetY(args[1]);break;
    case render_z:return render?render->RawZ():0.;
    case alpha:if(render)render->SetAlpha(static_cast<int>(args[1]));break;
    case scale:if(render){render->SetScaleX(args[1]);render->SetScaleY(args[2]);render->SetScaleZ(args[3]);}break;
    case position:if(render){render->SetX(args[1]);render->SetY(args[2]);render->SetZ(args[3]);}break;
    case priority:{
      int const pos=static_cast<int>(args[1]+.5);
      double const level=static_cast<double>(pos)/(manager.GetRenderBucketCapacity()-1);
      base->SetRenderPriority(std::clamp(level,0.,1.));
      break;
    }
    case vertex:
      if(auto* obj=base->PrimPart())
        obj->SetVertexPosition(static_cast<int>(args[1]),args[2],args[3],args[4]);
      break;
    default:{
      auto* move=base->MovePart();
      if(!move)return 0.;
      switch(binding){
        case get_x:return move->GetPositionX();
        case get_y:return move->GetPositionY();
        case get_speed:return move->GetSpeed();
        case get_angle:return move->GetDirectionAngle();
        case set_speed:move->SetSpeed(args[1]);break;
        case set_angle:move->SetDirectionAngle(args[1]);break;
        case set_x:move->SetPositionX(args[1]);if(render)render->SetX(args[1]);break;
        case set_y:move->SetPositionY(args[1]);if(render)render->SetY(args[1]);break;
        default:break;
      }
    }
  }
  return 0.;
}
