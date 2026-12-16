#ifndef __TOUHOUDANMAKUFU_DNHSTG_COMMON__
#define __TOUHOUDANMAKUFU_DNHSTG_COMMON__

#include "DnhCommon.hpp"
#include "DnhGcLibImpl.hpp"
#include "DnhReplay.hpp"
#include "DnhScript.hpp"

class StgSystemController;
class StgSystemInformation;
class StgStageController;
class StgPackageController;
class StgStageInformation;
class StgSystemInformation;
class StgMovePattern;

/**********************************************************
//StgMoveObject
**********************************************************/
// A scene owns the table. Only objects which escape it need detached storage.
template<class T>
class StgComponent {
  friend class StgMoveObject;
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
using StgMovePlans=std::map<int,ref_count_ptr<StgMovePattern>::unsync>;

class StgMoveObject {
 friend class StgStageScriptObjectManager;
	friend StgMovePattern;

public:
	StgMoveObject(StgStageController* stageController);
	virtual ~StgMoveObject();

	double GetPositionX() { return Bound() ? FieldRef(Column::x,posX_) : posX_; }
	void SetPositionX(double pos) { FieldRef(Column::x,posX_) = pos; }
	double GetPositionY() { return Bound() ? FieldRef(Column::y,posY_) : posY_; }
	void SetPositionY(double pos) { FieldRef(Column::y,posY_) = pos; }
	double cssn(double s, double ang);

	double GetSpeed();
	void SetSpeed(double speed);
	double GetDirectionAngle();
	void SetDirectionAngle(double angle);

	void SetSpeedX(double speedX);
	void SetSpeedY(double sppedY);

	ref_count_ptr<StgMovePattern>::unsync GetPattern() { return pattern_; }
	void SetPattern(ref_count_ptr<StgMovePattern>::unsync pattern);
  void BindMotion(StgComponent<StgMovePlans>::Store& store,unsigned id);
  void RefreshMotion();
  void DetachMotion(bool dying = false);
  void ReleaseSlot();
  bool Bound() const {return slot_.id!=~0u;}
  enum class Column : unsigned char { x,y,speed,angle,accel,turn,limit,limit_y };
  double& FieldRef(Column column,double& fallback);
  struct Address {unsigned id=~0u, generation{};};
  static_assert(sizeof(Address)==8);
	void AddPattern(int frameDelay, ref_count_ptr<StgMovePattern>::unsync pattern);

protected:
	Address slot_;
	double posX_;
	double posY_;
	ref_count_ptr<StgMovePattern>::unsync pattern_;

	bool PlanDue() const {auto* p=plans_.Find();return p&&!p->empty()&&p->begin()->first==framePattern_;}
	int framePattern_;
	StgComponent<StgMovePlans> plans_;
	virtual void _Move();
	void _AttachReservedPattern(ref_count_ptr<StgMovePattern>::unsync pattern);

private:
	StgStageController* stageController_;
};

/**********************************************************
//StgMovePattern
**********************************************************/
class StgMovePattern {
 friend class StgMoveObject;
 friend class StgStageScriptObjectManager;
public:
	enum {
		TYPE_OTHER,
		TYPE_ANGLE,
		TYPE_XY,
		TYPE_LINE,

		NO_CHANGE = -256 * 256 * 256,
	};

public:
	StgMovePattern(StgMoveObject* target);
	virtual ~StgMovePattern() {}
	virtual void Move() = 0;
	double cssn(double c, double ang);

	int GetType() { return typeMove_; }

	virtual double GetSpeed() = 0;
	virtual double GetDirectionAngle() = 0;
	int GetShotDataID() { return idShotData_; }
	void SetShotDataID(int id) { idShotData_ = id; }

protected:
	using Column=StgMoveObject::Column;
  // Old or queued patterns can outlive the mover. Never follow their raw target.
  bool resident_{};
  double& Parameter(Column column, double& fallback) {
    return resident_ ? target_->FieldRef(column, fallback) : fallback;
  }
  int typeMove_;
  StgMoveObject* target_;

	int frameWork_; //アクティブになるフレーム。
	int idShotData_; //弾画像ID(弾オブジェクト専用)

	StgStageController* _GetStageController() { return target_->stageController_; }
	ref_count_ptr<StgMoveObject>::unsync _GetMoveObject(int id);
	virtual void _Activate() {}
};

class StgMovePattern_Angle : public StgMovePattern {
 friend class StgMoveObject;
 friend class StgStageScriptObjectManager;
public:
	StgMovePattern_Angle(StgMoveObject* target);
	virtual void Move();

	virtual double GetSpeed() { return Parameter(Column::speed,speed_); }
	virtual double GetDirectionAngle() { return Parameter(Column::angle,angDirection_); }

	void SetSpeed(double speed) { Parameter(Column::speed,speed_) = speed; }
	void SetDirectionAngle(double angle) { Parameter(Column::angle,angDirection_) = angle; }
	void SetAcceleration(double accel) { Parameter(Column::accel,acceleration_) = accel; }
	void SetMaxSpeed(double max) { Parameter(Column::limit,maxSpeed_) = max; }
	void SetAngularVelocity(double av) { Parameter(Column::turn,angularVelocity_) = av; }
	void SetRelativeObjectID(int id) { idRalativeID_ = id; }

protected:
	double speed_;
	double angDirection_;
	double acceleration_;
	double maxSpeed_;
	double angularVelocity_;
	int idRalativeID_;

	virtual void _Activate();
};

class StgMovePattern_XY : public StgMovePattern {
 friend class StgMoveObject;
 friend class StgStageScriptObjectManager;
public:
	StgMovePattern_XY(StgMoveObject* target);
	virtual void Move();

	virtual double GetSpeed();
	virtual double GetDirectionAngle();

	double GetSpeedX() { return Parameter(Column::speed,speedX_); }
	double GetSpeedY() { return Parameter(Column::angle,speedY_); }
	void SetSpeedX(double value) { Parameter(Column::speed,speedX_) = value; }
	void SetSpeedY(double value) { Parameter(Column::angle,speedY_) = value; }
	void SetAccelerationX(double value) { Parameter(Column::accel,accelerationX_) = value; }
	void SetAccelerationY(double value) { Parameter(Column::turn,accelerationY_) = value; }
	void SetMaxSpeedX(double value) { Parameter(Column::limit,maxSpeedX_) = value; }
	void SetMaxSpeedY(double value) { Parameter(Column::limit_y,maxSpeedY_) = value; }

protected:
	double speedX_;
	double speedY_;
	double accelerationX_;
	double accelerationY_;
	double maxSpeedX_;
	double maxSpeedY_;
};

class StgMovePattern_Line : public StgMovePattern {
protected:
	enum {
		TYPE_SPEED,
		TYPE_FRAME,
		TYPE_WEIGHT,
		TYPE_NONE,
	};

public:
	StgMovePattern_Line(StgMoveObject* target);
	virtual void Move();
	virtual double GetSpeed() { return speed_; }
	virtual double GetDirectionAngle() { return angDirection_; }

	void SetAtSpeed(double tx, double ty, double speed);
	void SetAtFrame(double tx, double ty, double frame);
	void SetAtWait(double tx, double ty, double weight, double maxSpeed);

protected:
	int typeLine_;
	double speed_;
	double angDirection_;
	double weight_;
	double maxSpeed_;
	int frameStop_;
	double toX_;
	double toY_;
};

#endif
