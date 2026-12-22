#ifndef __TOUHOUDANMAKUFU_DNHSTG_COMMON__
#define __TOUHOUDANMAKUFU_DNHSTG_COMMON__

#include "DnhCommon.hpp"
#include "DnhGcLibImpl.hpp"
#include "DnhReplay.hpp"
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
// A scene owns the table. Only objects which escape it need detached storage.
template<class T>
class StgComponent {
  friend class MotionState;
  friend class StgStageScriptObjectManager;

 public:
  struct Store {
    struct Data;
    std::unique_ptr<Data> data;
    Store();
    ~Store();
  };

  StgComponent()                                       = default;
  StgComponent(StgComponent const&)                    = delete;
  auto operator=(StgComponent const&) -> StgComponent& = delete;
  ~StgComponent();
  void Bind(Store& store, unsigned id);
  void Detach();
  T*   Find() const;
  T&   Get();

 private:
  Store*             table_{};
  unsigned           id_{};
  std::unique_ptr<T> local_;
};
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
