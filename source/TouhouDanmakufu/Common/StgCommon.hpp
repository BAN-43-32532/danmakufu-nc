#pragma once
#include "DnhCommon.hpp"
#include "DnhGcLibImpl.hpp"
import dnc.engine.ecs;
class StgSystemController;
class StgStageController;
class StgStageInformation;
import dnc.engine.stg.information;
using StgStageStartData=engine::stg::StageStartData<StgStageInformation>;
using StgPackageInformation=engine::stg::PackageInformation<StgStageInformation>;
using StgPlayerInformation=engine::stg::PlayerInformation;
using StgControlScriptInformation=engine::stg::ControlScriptInformation;
using StgSystemInformation=engine::stg::SystemInformation;
class StgPackageController;
import dnc.engine.stg.motion;
using StgMovePattern=engine::stg::MovePattern;
using MotionDomain=engine::stg::MotionWorld;
import dnc.engine.stg.controller;
template<class T> using StgComponent = engine::stg::Component<T>;
class MotionState : public engine::stg::MotionBody {
    StgStageController* stage_;
public:
    explicit MotionState(StgStageController* stage):stage_(stage){}
    void _Move(bool selected=false);
};
class StgMoveObject : public MotionState {
public:
    using MotionState::MotionState;
    virtual ~StgMoveObject() = default;
    virtual void _Move(){MotionState::_Move();}
};
static_assert(!std::is_polymorphic_v<MotionState>);
