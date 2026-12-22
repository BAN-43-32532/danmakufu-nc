#ifndef __TOUHOUDANMAKUFU_DNHSTG_COMMON__
#define __TOUHOUDANMAKUFU_DNHSTG_COMMON__

#include "DnhCommon.hpp"
#include "DnhGcLibImpl.hpp"
import dnc.engine.ecs;

class StgSystemController;
class StgSystemInformation;
class StgStageController;
class StgPackageController;
class StgStageInformation;
import dnc.engine.stg.motion;
using StgMovePattern=engine::stg::MovePattern;
using MotionDomain=engine::stg::MotionWorld;

/**********************************************************
//MotionState
**********************************************************/
import dnc.engine.stg.controller;
template<class T> using StgComponent = engine::stg::Component<T>;
class MotionState : public engine::stg::MotionBody {
    StgStageController* stage_;
public:
    explicit MotionState(StgStageController* stage):stage_(stage){}
    void _Move(bool selected=false);
};

// Only the still-polymorphic player and enemy paths need virtual movement.
class StgMoveObject : public MotionState {
public:
    using MotionState::MotionState;
    virtual ~StgMoveObject() = default;
    virtual void _Move(){MotionState::_Move();}
};
static_assert(!std::is_polymorphic_v<MotionState>);
#endif
