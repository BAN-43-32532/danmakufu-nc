#ifndef __TOUHOUDANMAKUFU_DNHSTG_INTERSECTION__
#define __TOUHOUDANMAKUFU_DNHSTG_INTERSECTION__

#include "StgCommon.hpp"

import std;
import dnc.engine.stg.collision;

class StgStageScriptObjectManager;
class StgIntersectionTarget;
class StgIntersectionObject;
namespace collision = engine::collision;
using StgShapes = engine::stg::HitShapes;
using StgIntersectionTargetPoint = engine::stg::IntersectionPoint;
using IntersectionState = engine::stg::IntersectionState;
class StgIntersectionManager;
struct StgHitboxes : engine::stg::Hitboxes {
  std::vector<ref_count_ptr<StgIntersectionTarget>::unsync> targets;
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
//StgIntersectionManager
**********************************************************/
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
    engine::simd::Plan fallback_;
    engine::stg::IntersectionSpace space_;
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
        auto* indices = owner.kind==collision::OwnerKind::legacy_slot && slots_[owner.slot].relative!=NULL
            ? &slots_[owner.slot].indices : nullptr;
        space_.add(engine::stg::TargetEntry{shape,owner},indices);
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
    auto GetAllEnemyTargetPoint(){return &space_.points();}
    auto visible(collision::Circle c) const { return space_.visible(c); }
    static bool IsIntersected(StgShapes const& a,StgShapes const& b);
};

#endif
