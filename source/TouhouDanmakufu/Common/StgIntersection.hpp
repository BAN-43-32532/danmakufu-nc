#ifndef __TOUHOUDANMAKUFU_DNHSTG_INTERSECTION__
#define __TOUHOUDANMAKUFU_DNHSTG_INTERSECTION__

#include "StgCommon.hpp"

import std;
import dnc.engine.collision;

class StgStageScriptObjectManager;
class StgIntersectionTarget;
class StgIntersectionObject;
class StgIntersectionTargetPoint;
namespace collision = engine::collision;

struct StgShapes {
    std::vector<collision::Circle> circles;
    std::vector<collision::Segment> lines;
    void clear(){circles.clear();lines.clear();}
};

class StgIntersectionManager;

struct StgHitboxes {
  std::vector<ref_count_ptr<StgIntersectionTarget>::unsync> targets;
  std::vector<DxCircle>                                     circles;
  std::vector<DxWidthLine>                                  lines;
};
struct IntersectionState {
    int intersectedCount_{};
    std::vector<int> listIntersectedID_;
    void ClearIntersected(){intersectedCount_=0;}
    bool IsIntersected() const{return intersectedCount_!=0;}
    void SetIntersected(){++intersectedCount_;}
    int GetIntersectedCount() const{return intersectedCount_;}
    void ClearIntersectedIdList(){listIntersectedID_.clear();}
    void AddIntersectedId(int id){listIntersectedID_.push_back(id);}
    auto& GetIntersectedIdList(){return listIntersectedID_;}
};
class StgIntersectionObject : public IntersectionState {
 friend class StgStageScriptObjectManager;
public:
	virtual ~StgIntersectionObject() {}
	virtual void Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget) = 0;
	void ClearIntersectionRelativeTarget();
	void AddIntersectionRelativeTarget(ref_count_ptr<StgIntersectionTarget>::unsync target);
	ref_count_ptr<StgIntersectionTarget>::unsync GetIntersectionRelativeTarget(int index) { return boxes_.Find()->targets[index]; }

	void UpdateIntersectionRelativeTarget(int posX, int posY, double angle);
	void RegistIntersectionRelativeTarget(StgIntersectionManager* manager);
	int GetIntersectionRelativeTargetCount() { auto* data=boxes_.Find();return data?int(data->targets.size()):0; }
	int GetDxScriptObjectID();

protected:
	StgComponent<StgHitboxes> boxes_;
};

/**********************************************************
//StgIntersectionTarget
**********************************************************/
class StgIntersectionTarget {
	friend StgIntersectionManager;

public:
	enum {
		SHAPE_CIRCLE = 0,
		SHAPE_LINE = 1,

		TYPE_PLAYER,
		TYPE_PLAYER_SHOT,
		TYPE_PLAYER_SPELL,
		TYPE_ENEMY,
		TYPE_ENEMY_SHOT,
	};

public:
	static inline thread_local std::uint64_t revision{};
	StgIntersectionTarget() = default;
	virtual ~StgIntersectionTarget() {}


	int GetTargetType() { return typeTarget_; }
	void SetTargetType(int type) { typeTarget_ = type; }
	int GetShape() { return shape_; }
	ref_count_weak_ptr<StgIntersectionObject>::unsync GetObject();
    StgStageScriptObjectManager* world{};
    int normal{-1};
    engine::world::Handle generation{};
	void SetObject(ref_count_weak_ptr<StgIntersectionObject>::unsync obj) { world=nullptr;normal=-1;generation={};obj_=obj; ++revision; }

protected:

	int typeTarget_{};
	int shape_;
	ref_count_weak_ptr<StgIntersectionObject>::unsync obj_;
};

class StgIntersectionTarget_Circle : public StgIntersectionTarget {
	friend StgIntersectionManager;

public:
	StgIntersectionTarget_Circle() { shape_ = SHAPE_CIRCLE; }
	virtual ~StgIntersectionTarget_Circle() {}
	DxCircle& GetCircle() { return circle_; }
	void SetCircle(DxCircle& circle) { circle_ = circle; ++revision; }

private:
	DxCircle circle_;
};

class StgIntersectionTarget_Line : public StgIntersectionTarget {
	friend StgIntersectionManager;

public:
	StgIntersectionTarget_Line() { shape_ = SHAPE_LINE; }

public:
	virtual ~StgIntersectionTarget_Line() {}
	DxWidthLine& GetLine() { return line_; }
	void SetLine(DxWidthLine& line) { line_ = line; ++revision; }

private:
	DxWidthLine line_;
};

/**********************************************************
//StgIntersectionTargetPoint
**********************************************************/
class StgIntersectionTargetPoint {
public:
	POINT& GetPoint() { return pos_; }
	void SetPoint(POINT& pos) { pos_ = pos; }
	int GetObjectID() { return idObject_; }
	void SetObjectID(int id) { idObject_ = id; }

private:
	POINT pos_;
	int idObject_;
};

class StgIntersectionManager {
    using Target = ref_count_ptr<StgIntersectionTarget>::unsync;
    using Weak = ref_count_weak_ptr<StgIntersectionObject>::unsync;
    using Owner = collision::OwnerRef;
    struct Slot {
        Weak object;
        bool detached{};
        Target relative;
        std::vector<collision::TargetIndex> indices;
    };
    std::vector<Slot> slots_;
    unsigned used_{};
    double width_;
    engine::simd::Plan fallback_;
    collision::Frame frame_;
    std::vector<StgIntersectionTargetPoint> listEnemyTargetPoint_;
    Target views_[2];

    Owner slot(Weak obj,int type,unsigned flags,Target relative={}) {
        if(used_==slots_.size())slots_.emplace_back();
        auto& entry=slots_[used_];
        entry.object=obj;
        entry.relative=relative;
        auto* shell=dynamic_cast<DxScriptObjectBase*>(obj.GetPointer());
        return {shell?unsigned(shell->GetObjectID()):~0u,shell?shell->trace_generation:0,
            collision::OwnerKind::legacy_slot,static_cast<collision::TargetType>(type),static_cast<unsigned char>(flags),used_++};
    }
    void submit(auto const& shape, Owner owner) {
        using enum collision::Channel;
        using enum collision::Side;
        auto push=[&](auto channel,auto side){
            auto index=[&]{
                if constexpr(std::is_same_v<std::remove_cvref_t<decltype(shape)>,collision::Circle>)
                    return frame_.push_circle(channel,side,shape,owner);
                else return frame_.push_line(channel,side,shape,owner);
            }();
            if(index.valid() && owner.kind==collision::OwnerKind::legacy_slot && slots_[owner.slot].relative!=NULL)
                slots_[owner.slot].indices.push_back(index);
        };
        using enum collision::TargetType;
        switch(owner.target_type){
        case player: push(player_enemy,a);break;
        case player_shot: case player_spell:
            push(player_shot_enemy,a);
            if(owner.flags&collision::erase_shot)push(player_shot_enemy_shot,a);
            break;
        case enemy:
            if(owner.flags&collision::enemy_to_player)push(player_enemy,b);
            if(owner.flags&collision::enemy_to_shot)push(player_shot_enemy,b);
            break;
        case enemy_shot:push(player_enemy,b);push(player_shot_enemy_shot,b);break;
        }
    }
public:
    StgStageScriptObjectManager* world{};
    StgShapes scratch;
    bool observing{};
    std::size_t registrations{};
    explicit StgIntersectionManager(int width=0,int height=0);
    ~StgIntersectionManager();
    void Work();
    void AddTarget(Target target);
    void AddTarget(collision::Circle c,Owner owner){submit(c,owner);}
    void AddTarget(collision::Segment const& l,Owner owner){submit(l,owner);}
    void AddTarget(auto const& shape,Weak obj,int type,unsigned flags){AddTarget(shape,slot(obj,type,flags));}
    void AddEnemyTargetToShot(collision::Circle c,Weak obj);
    void AddEnemyTargetToPlayer(collision::Circle c,Weak obj);
    auto GetAllEnemyTargetPoint(){return &listEnemyTargetPoint_;}
    auto visible(collision::Circle c) const {
        auto box=collision::clipped(collision::bounds(c),width_);
        return box.left!=box.right && box.top!=box.bottom;
    }
    static bool IsIntersected(StgShapes const& a,StgShapes const& b);
};

#endif
