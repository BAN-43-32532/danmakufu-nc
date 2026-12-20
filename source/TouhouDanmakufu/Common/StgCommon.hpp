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
class StgMovePattern;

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
struct MotionDomain;
class MotionState;
class StgMovePattern {
    friend class MotionState;
    friend class StgStageScriptObjectManager;
public:
    enum { TYPE_OTHER, TYPE_ANGLE, TYPE_XY, TYPE_LINE, NO_CHANGE=-256*256*256 };
    enum { MOVE_NONE,MOVE_TOPOSITION_A,MOVE_DOWN,MOVE_TOPLAYER,MOVE_SCORE };
    enum class Column:unsigned char {x,y,speed,angle,accel,turn,limit,limit_y};
    StgMovePattern()=default;
    StgMovePattern(MotionState* target,int kind):typeMove_(kind),target_(target){
        if(kind==TYPE_XY)maxSpeed_=maxSpeedY_=INT_MAX;
        if(kind==TYPE_OTHER){speed_=3;angDirection_=270;}
    }
    void Move();
    int GetType() const {return typeMove_;}
    double GetSpeed();
    double GetDirectionAngle();
    int GetShotDataID() const {return idShotData_;}
    void SetShotDataID(int id){idShotData_=id;}
    void SetSpeed(double n){Parameter(Column::speed,speed_)=n;}
    void SetDirectionAngle(double n){Parameter(Column::angle,angDirection_)=n;}
    void SetAcceleration(double n){Parameter(Column::accel,acceleration_)=n;}
    void SetAngularVelocity(double n){Parameter(Column::turn,angularVelocity_)=n;}
    void SetMaxSpeed(double n){Parameter(Column::limit,maxSpeed_)=n;}
    void SetRelativeObjectID(int id){idRalativeID_=id;}
    void SetSpeedX(double n){SetSpeed(n);}
    void SetSpeedY(double n){SetDirectionAngle(n);}
    void SetAccelerationX(double n){SetAcceleration(n);}
    void SetAccelerationY(double n){SetAngularVelocity(n);}
    void SetMaxSpeedX(double n){SetMaxSpeed(n);}
    void SetMaxSpeedY(double n){Parameter(Column::limit_y,maxSpeedY_)=n;}
    void SetAtSpeed(double tx,double ty,double speed);
    void SetAtFrame(double tx,double ty,double frame);
    void SetAtWait(double tx,double ty,double weight,double maxSpeed);
    void SetToPosition(POINT pos){posTo_=pos;}
    void SetItemMoveType(int mode);
    void MoveItem(bool integrate);
private:
    enum { TYPE_SPEED,TYPE_FRAME,TYPE_WEIGHT,TYPE_NONE };
    int typeMove_{},frameWork_{},idShotData_{NO_CHANGE},idRalativeID_{DxScript::ID_INVALID};
    int typeLine_{TYPE_NONE},frameStop_{},itemMode_{MOVE_DOWN},frame_{};
    MotionState* target_{};
    bool resident_{};
    // XY reuses the speed/angle and acceleration/turn pair as X/Y.
    double speed_{},angDirection_{},acceleration_{},angularVelocity_{},maxSpeed_{},maxSpeedY_{};
    double weight_{},toX_{},toY_{};
    POINT posTo_{};
    double& Parameter(Column column,double& fallback);
    void MoveAngle();
    void MoveXY();
    void MoveLine();
    void _Activate();
};

class MotionState {
    friend class StgStageScriptObjectManager;
    friend class StgMovePattern;
public:
    explicit MotionState(StgStageController* stageController):stageController_(stageController){}
    MotionState(const MotionState&)=delete;
    MotionState& operator=(const MotionState&)=delete;
    ~MotionState();
    MotionState(MotionState&& other) noexcept;
    MotionState& operator=(MotionState&& other) noexcept;
    using Column=StgMovePattern::Column;
    double GetPositionX(){return Bound()?FieldRef(Column::x,posX_,false):posX_;}
    double GetPositionY(){return Bound()?FieldRef(Column::y,posY_,false):posY_;}
    void SetPositionX(double x){FieldRef(Column::x,posX_)=x;}
    void SetPositionY(double y){FieldRef(Column::y,posY_)=y;}
    double GetSpeed(){return pattern_?pattern_->GetSpeed():0.;}
    double GetDirectionAngle(){return pattern_?pattern_->GetDirectionAngle():0.;}
    StgMovePattern* AnglePattern(){
        if(!pattern_||pattern_->GetType()!=StgMovePattern::TYPE_ANGLE)SetPattern({this,StgMovePattern::TYPE_ANGLE});
        return pattern_;
    }
    void SetSpeed(double speed){AnglePattern()->SetSpeed(speed);}
    void SetDirectionAngle(double angle){AnglePattern()->SetDirectionAngle(angle);}
    StgMovePattern* GetPattern(){return pattern_;}
    void SetPattern(StgMovePattern pattern);
    void BindMotion(MotionDomain& store,unsigned id,bool integrate);
    void RefreshMotion();
    void DetachMotion(bool dying=false);
    void ReleaseSlot();
    bool Bound() const{return slot_.id!=~0u;}
    double& FieldRef(Column column,double& fallback,bool write=true);
    struct Address{unsigned id=~0u,generation{};};
    static_assert(sizeof(Address)==8);
    void AddPattern(int frameDelay,StgMovePattern pattern);
    void _Move();
protected:
    Address slot_;
    double posX_{},posY_{};
    StgMovePattern* pattern_{};
    int framePattern_{};
private:
    StgMovePattern current_;
    MotionDomain* domain_{};
    unsigned motionId_{};
    bool residentAllowed_{},pending_{};
    bool PlanDue() const;
    void _AttachReservedPattern(StgMovePattern pattern);
    StgStageController* stageController_;
};

// Only the still-polymorphic player and enemy paths need virtual movement.
class StgMoveObject : public MotionState {
public:
    using MotionState::MotionState;
    virtual ~StgMoveObject();
    virtual void _Move(){MotionState::_Move();}
};
static_assert(!std::is_polymorphic_v<MotionState>);
struct MotionDomain {
    engine::world::MovePatternStore<StgMovePattern> plans;
    engine::ecs::Motion motion;
    std::vector<MotionState*> movers;
    ~MotionDomain(){for(auto* mover:movers)if(mover)mover->DetachMotion();}
};

#endif
