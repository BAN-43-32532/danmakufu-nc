#include "StgIntersection.hpp"
import std;
#include "../../GcLib/gstd/Order.hpp"
#include "StgEnemy.hpp"
#include "StgPlayer.hpp"
#include "StgShot.hpp"
#include "../../GcLib/gstd/BatchContext.hpp"

/**********************************************************
//StgIntersectionManager
**********************************************************/
StgIntersectionManager::StgIntersectionManager(int width,int height)
    :width_(width),frame_([&]{
        auto* graphics=DirectGraphics::GetBase();
        if(!width)width_=graphics->GetScreenWidth();
        return collision::Frame({width_,double(height?height:graphics->GetScreenHeight())});
    }()) {}
StgIntersectionManager::~StgIntersectionManager()=default;
namespace {
using Target=ref_count_ptr<StgIntersectionTarget>::unsync;
auto geometry(Target const& t) -> collision::Circle {
    auto& c=static_cast<StgIntersectionTarget_Circle*>(t.GetPointer())->GetCircle();
    return {c.GetX(),c.GetY(),c.GetR()};
}
auto segment(Target const& t) -> collision::Segment {
    auto& l=static_cast<StgIntersectionTarget_Line*>(t.GetPointer())->GetLine();
    return {{l.GetX1(),l.GetY1()},{l.GetX2(),l.GetY2()},l.GetWidth()};
}
auto identity(Target const& t)->std::uint64_t{
    if(t->world)return (std::uint64_t(t->generation.generation)<<32)|unsigned(t->normal);
    auto obj=t->GetObject();
    if(auto* shell=dynamic_cast<DxScriptObjectBase*>(obj.GetPointer()))
        return (std::uint64_t(shell->trace_generation)<<32)|unsigned(shell->GetObjectID());
    return ~std::uint64_t{};
}
void deliver(Target targetA, Target targetB) {
  auto* tap=woo::Order::active();
  auto a=tap?identity(targetA):0,b=tap?identity(targetB):0;

  // Grazeの関係で、先に自機の当たり判定をする必要がある。
  auto* world=targetA->world;
  auto id=targetA->normal;
  if(world && targetA->GetTargetType()==StgIntersectionTarget::TYPE_PLAYER_SHOT &&
     targetB->GetTargetType()==StgIntersectionTarget::TYPE_ENEMY &&
     world->Same(id,targetA->generation) && world->Shot(id) && !world->Extras().contacts.find(id)){
    auto enemy=targetB->GetObject();
    int other=enemy!=NULL?enemy->GetDxScriptObjectID():-1;
    if(tap){tap->observe(woo::Order::hit,a,b);woo::Order::mark(woo::Order::hit,-1,other);}
    ShotView(*world,id).Intersect(targetA,targetB);
    auto& state=world->Extras().records.get(id);
    state.SetIntersected();
    if(enemy!=NULL){
      state.AddIntersectedId(other);
      if(tap){tap->observe(woo::Order::hit,b,a);woo::Order::mark(woo::Order::hit,other,-1);}
      enemy->Intersect(targetB,targetA);
      if(enemy!=NULL){enemy->SetIntersected();if(world->Same(id,targetA->generation))enemy->AddIntersectedId(-1);}
    }
    return;
  }
  ref_count_weak_ptr<StgIntersectionObject>::unsync objA = targetA->GetObject();
  ref_count_weak_ptr<StgIntersectionObject>::unsync objB = targetB->GetObject();
  if (objA != NULL) {
    if(tap){tap->observe(woo::Order::hit,a,b);woo::Order::mark(woo::Order::hit,objA->GetDxScriptObjectID(),objB!=NULL?objB->GetDxScriptObjectID():-1);}
    objA->Intersect(targetA, targetB);
    if(objA!=NULL)objA->SetIntersected();

    if (objA!=NULL && objB != NULL) {
      int idObject = objB->GetDxScriptObjectID();
      objA->AddIntersectedId(idObject);
    }
  }

  if (objB != NULL) {
    if(tap){tap->observe(woo::Order::hit,b,a);woo::Order::mark(woo::Order::hit,objB->GetDxScriptObjectID(),objA!=NULL?objA->GetDxScriptObjectID():-1);}
    objB->Intersect(targetB, targetA);
    if(objB!=NULL)objB->SetIntersected();
    if (objB!=NULL && objA != NULL) {
      int idObject = objA->GetDxScriptObjectID();
      objB->AddIntersectedId(idObject);
    }
  }
}
}  // namespace

void StgIntersectionManager::Work(){
    frame_.flip_points();
    listEnemyTargetPoint_.clear();
    for(auto p:frame_.enemy_points()){
        if(p.id==~0u)continue;
        POINT pos{LONG(p.x),LONG(p.y)};
        auto& point=listEnemyTargetPoint_.emplace_back();
        point.SetPoint(pos);
        point.SetObjectID(int(p.id));
    }
    // Single-frame script geometry survives an expired weak endpoint at Work
    // entry. Woo still notifies the other side, with no ID for this endpoint.
    for(unsigned i=0;i<used_;++i)slots_[i].detached=slots_[i].object==NULL;
    using enum collision::OwnerKind;
    auto valid=[&](Owner owner){
        if(owner.kind==detached)return true;
        if(owner.kind==world_shot)return world && world->Same(owner.id,{owner.generation});
        auto& slot=slots_[owner.slot];
        if(slot.object==NULL)return slot.detached;
        if(slot.relative!=NULL && slot.relative->GetObject()==NULL)return false;
        auto* shell=dynamic_cast<DxScriptObjectBase*>(slot.object.GetPointer());
        return !shell||(!shell->IsDeleted() && shell->trace_generation==owner.generation);
    };
    auto view=[&](Owner owner,unsigned side)->Target{
        if(owner.kind==legacy_slot && slots_[owner.slot].relative!=NULL)return slots_[owner.slot].relative;
        // The legacy callbacks read only the tag and owner of transient shapes.
        auto& t=views_[side];
        if(t==NULL)t=new StgIntersectionTarget_Circle();
        t->SetTargetType(int(owner.target_type));
        // The weak assignment operator compares raw addresses. Release the last
        // control block first, including when an allocator reused its address.
        t->obj_=Weak{};
        if(owner.kind==legacy_slot)t->obj_=slots_[owner.slot].object;
        t->world=owner.kind==world_shot?world:nullptr;
        t->normal=owner.kind==world_shot?int(owner.id):-1;
        t->generation={owner.generation};
        return t;
    };
    auto revision=[&]{return StgIntersectionTarget::revision+(world?world->collision_revision():0);};
    auto hit=[&](Owner a,Owner b){
        auto before=StgIntersectionTarget::revision;
        deliver(view(a,0),view(b,1));
        if(before==StgIntersectionTarget::revision)return;
        for(unsigned i=0;i<used_;++i){
            auto& slot=slots_[i];
            auto& t=slot.relative;
            if(t==NULL)continue;
            for(auto index:slot.indices){
                auto changed=t->GetShape()==StgIntersectionTarget::SHAPE_CIRCLE?
                    frame_.update(index,geometry(t)):frame_.update(index,segment(t));
                if(!changed)continue;
            }
        }
    };
    auto* ctx=woo::BatchContext::active;
    using enum collision::Channel;
    for(auto channel:{player_enemy,player_shot_enemy,player_shot_enemy_shot}){
        frame_.run(channel,ctx?ctx->plan:fallback_,hit,valid,revision);
        if(auto* profile=woo::Profile::get()){
            profile->candidates+=frame_.stats().candidates;
            profile->batches+=frame_.stats().batches;
        }
    }
    if(observing)registrations=frame_.registrations();
    frame_.clear();
    for(unsigned i=0;i<used_;++i){
        slots_[i].relative=NULL;
        slots_[i].object=Weak{};
        slots_[i].indices.clear();
    }
    used_=0;
}

void StgIntersectionManager::AddTarget(Target target){
    auto type=target->GetTargetType();
    unsigned flags=collision::enemy_to_player|collision::enemy_to_shot;
    if(auto* player=dynamic_cast<StgIntersectionTarget_Player*>(target.GetPointer()))
        flags=player->IsGraze()?collision::player_graze:0;
    auto owner=slot(target->GetObject(),type,flags,target);
    if(target->GetShape()==StgIntersectionTarget::SHAPE_CIRCLE)AddTarget(geometry(target),owner);
    else AddTarget(segment(target),owner);
}
void StgIntersectionManager::AddEnemyTargetToShot(collision::Circle c,Weak obj){
    AddTarget(c,obj,StgIntersectionTarget::TYPE_ENEMY,collision::enemy_to_shot);
}
void StgIntersectionManager::AddEnemyTargetToPlayer(collision::Circle c,Weak obj){
    AddTarget(c,obj,StgIntersectionTarget::TYPE_ENEMY,collision::enemy_to_player);
}

bool StgIntersectionManager::IsIntersected(StgShapes const& a,StgShapes const& b){
    for(auto c:a.circles){
        for(auto d:b.circles)if(collision::intersect(c,d))return true;
        for(auto const& l:b.lines)if(collision::intersect(c,l))return true;
    }
    for(auto const& l:a.lines)
        for(auto c:b.circles)if(collision::intersect(c,l))return true;
    return false;
}

//StgIntersectionObject
void StgIntersectionObject::ClearIntersectionRelativeTarget()
{
	auto* data=boxes_.Find();
	if(!data)return;
	for (auto& target : data->targets) target->SetObject({});
	data->targets.clear();
}
void StgIntersectionObject::AddIntersectionRelativeTarget(ref_count_ptr<StgIntersectionTarget>::unsync target)
{
	auto* data=&boxes_.Get();
	data->targets.push_back(target);
	int shape = target->GetShape();
	if (shape == StgIntersectionTarget::SHAPE_CIRCLE) {
		StgIntersectionTarget_Circle* tTarget = (StgIntersectionTarget_Circle*)target.GetPointer();
		data->circles.push_back(tTarget->GetCircle());
	} else if (shape == StgIntersectionTarget::SHAPE_LINE) {
		StgIntersectionTarget_Line* tTarget = (StgIntersectionTarget_Line*)target.GetPointer();
		data->lines.push_back(tTarget->GetLine());
	}
}
void StgIntersectionObject::UpdateIntersectionRelativeTarget(int posX, int posY, double angle)
{
	int iCircle = 0;
    auto* data=boxes_.Find();
    if(!data)return;
    for (auto& target : data->targets) {
        if (target->GetShape() != StgIntersectionTarget::SHAPE_CIRCLE) continue;
        auto* shape=static_cast<StgIntersectionTarget_Circle*>(target.GetPointer());
        auto org=data->circles[iCircle++];
        auto circle=shape->GetCircle();
        circle.SetX(int(org.GetX()+posX));
        circle.SetY(int(org.GetY()+posY));
        shape->SetCircle(circle);
    }
}
void StgIntersectionObject::RegistIntersectionRelativeTarget(StgIntersectionManager* manager)
{
    if(auto* data=boxes_.Find())
        for(auto& target:data->targets) manager->AddTarget(target);
}
int StgIntersectionObject::GetDxScriptObjectID()
{
	int res = DxScript::ID_INVALID;
	StgEnemyObject* objEnemy = dynamic_cast<StgEnemyObject*>(this);
	if (objEnemy != NULL) {
		res = objEnemy->GetObjectID();
	}

	return res;
}

/**********************************************************
//StgIntersectionTarget
**********************************************************/
ref_count_weak_ptr<StgIntersectionObject>::unsync StgIntersectionTarget::GetObject(){
    if(!world)return obj_;
    if(!world->Same(normal,generation))return {};
    return world->Hit(normal,true);
}
