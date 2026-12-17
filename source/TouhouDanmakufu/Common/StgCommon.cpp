#include "StgCommon.hpp"
#include "StgSystem.hpp"
import dnh.engine.math;
import dnh.engine.simd;

/**********************************************************
//MotionState
**********************************************************/
MotionState::~MotionState(){DetachMotion(true);}
StgMoveObject::~StgMoveObject()=default;

void MotionState::_AttachReservedPattern(StgMovePattern pattern){
    if(!pattern_)AnglePattern();
    if(pattern.typeMove_==StgMovePattern::TYPE_ANGLE){
        if(pattern.speed_==double(StgMovePattern::NO_CHANGE))pattern.speed_=GetSpeed();
        if(pattern.angDirection_==double(StgMovePattern::NO_CHANGE))pattern.angDirection_=GetDirectionAngle();
    }else if(pattern.typeMove_==StgMovePattern::TYPE_XY){
        auto speed=GetSpeed();
        auto [s,c]=engine::simd::sincos(Math::DegreeToRadian(GetDirectionAngle()));
        if(pattern.speed_==double(StgMovePattern::NO_CHANGE))pattern.speed_=speed*c;
        if(pattern.angDirection_==double(StgMovePattern::NO_CHANGE))pattern.angDirection_=speed*s;
    }
    SetPattern(pattern);
}

double& StgMovePattern::Parameter(Column col,double& fallback){
    return resident_?target_->FieldRef(col,fallback):fallback;
}
void StgMovePattern::Move(){
    switch(typeMove_){
    case TYPE_XY:MoveXY();break;
    case TYPE_ANGLE:MoveAngle();break;
    case TYPE_LINE:MoveLine();break;
    default:MoveItem(true);break;
    }
}
void StgMovePattern::_Activate(){
    if(idRalativeID_==DxScript::ID_INVALID)return;
    auto* obj=target_->stageController_->GetMainObjectManager()->Movement(idRalativeID_);
    if(obj)Parameter(Column::angle,angDirection_)+=Math::RadianToDegree(::engine::math::atan2(
        obj->GetPositionY()-target_->GetPositionY(),obj->GetPositionX()-target_->GetPositionX()));
}
void StgMovePattern::MoveAngle()
{
  auto& local_speed = Parameter(Column::speed, speed_);
  auto& local_angDirection = Parameter(Column::angle, angDirection_);
  auto& local_acceleration = Parameter(Column::accel, acceleration_);
  auto& local_angularVelocity = Parameter(Column::turn, angularVelocity_);
  auto& local_maxSpeed = Parameter(Column::limit, maxSpeed_);
	if (frameWork_ == 0)
		_Activate();

	if (local_acceleration != 0) {
		local_speed += local_acceleration;
		if (local_acceleration > 0)
			local_speed = min(local_speed, local_maxSpeed);
		if (local_acceleration < 0)
			local_speed = max(local_speed, local_maxSpeed);
	}
	if (local_angularVelocity != 0) {
		local_angDirection += local_angularVelocity;
	}

	double ang = Math::DegreeToRadian(local_angDirection);
	auto const [s, c] = engine::simd::sincos(ang);
	double sx = local_speed * c;
	double sy = local_speed * s;
	double px = target_->GetPositionX() + sx;
	double py = target_->GetPositionY() + sy;

	target_->SetPositionX(px);
	target_->SetPositionY(py);

	frameWork_++;
}

void StgMovePattern::MoveXY()
{
  auto& local_speedX = Parameter(Column::speed, speed_);
  auto& local_speedY = Parameter(Column::angle, angDirection_);
  auto& local_accelerationX = Parameter(Column::accel, acceleration_);
  auto& local_accelerationY = Parameter(Column::turn, angularVelocity_);
  auto& local_maxSpeedX = Parameter(Column::limit, maxSpeed_);
  auto& local_maxSpeedY = Parameter(Column::limit_y, maxSpeedY_);


	if (local_accelerationX != 0) {
		local_speedX += local_accelerationX;
		if (local_accelerationX > 0)
			local_speedX = min(local_speedX, local_maxSpeedX);
		if (local_accelerationX < 0)
			local_speedX = max(local_speedX, local_maxSpeedX);
	}
	if (local_accelerationY != 0) {
		local_speedY += local_accelerationY;
		if (local_accelerationY > 0)
			local_speedY = min(local_speedY, local_maxSpeedY);
		if (local_accelerationY < 0)
			local_speedY = max(local_speedY, local_maxSpeedY);
	}

	double px = target_->GetPositionX() + local_speedX;
	double py = target_->GetPositionY() + local_speedY;

	target_->SetPositionX(px);
	target_->SetPositionY(py);

	frameWork_++;
}
double StgMovePattern::GetSpeed()
{
  auto& local_speedX = Parameter(Column::speed, speed_);
  auto& local_speedY = Parameter(Column::angle, angDirection_);
  if(typeMove_==TYPE_OTHER)return 0.;
  if(typeMove_!=TYPE_XY)return local_speedX;
	double res = std::sqrt(local_speedX * local_speedX + local_speedY * local_speedY);
	return res;
}
double StgMovePattern::GetDirectionAngle()
{
  auto& local_speedX = Parameter(Column::speed, speed_);
  auto& local_speedY = Parameter(Column::angle, angDirection_);
  if(typeMove_==TYPE_OTHER)return 0.;
  if(typeMove_!=TYPE_XY)return local_speedY;
	double res = Math::RadianToDegree(::engine::math::atan2(local_speedY, local_speedX));
	return res;
}

void StgMovePattern::MoveLine()
{
	if (typeLine_ == TYPE_SPEED || typeLine_ == TYPE_FRAME) {
		double ang = Math::DegreeToRadian(angDirection_);
		auto const [s, c] = engine::simd::sincos(ang);
		double sx = speed_ * c;
		double sy = speed_ * s;
		double px = target_->GetPositionX() + sx;
		double py = target_->GetPositionY() + sy;

		target_->SetPositionX(px);
		target_->SetPositionY(py);
		frameStop_--;
		if (frameStop_ <= 0) {
			typeLine_ = TYPE_NONE;
			speed_ = 0;
		}
	} else if (typeLine_ == TYPE_WEIGHT) {
		double nx = target_->GetPositionX();
		double ny = target_->GetPositionY();
		double dist = std::sqrt(gstd::Math::Square(toX_ - nx) + gstd::Math::Square(toY_ - ny));
		if (dist < 1) {
			typeLine_ = TYPE_NONE;
			speed_ = 0;
		} else {
			speed_ = dist / weight_;
			if (speed_ > maxSpeed_)
				speed_ = maxSpeed_;
			double ang = Math::DegreeToRadian(angDirection_);
			auto const [s, c] = engine::simd::sincos(ang);
			double sx = speed_ * c;
			double sy = speed_ * s;
			double px = target_->GetPositionX() + sx;
			double py = target_->GetPositionY() + sy;
			target_->SetPositionX(px);
			target_->SetPositionY(py);
		}
	}
}
void StgMovePattern::SetAtSpeed(double tx, double ty, double speed)
{
	typeLine_ = TYPE_SPEED;
	toX_ = tx;
	toY_ = ty;
	double nx = target_->GetPositionX();
	double ny = target_->GetPositionY();
	double dist = std::sqrt(gstd::Math::Square(tx - nx) + gstd::Math::Square(ty - ny));
	speed_ = speed;
	angDirection_ = Math::RadianToDegree(::engine::math::atan2(ty - ny, tx - nx));
	frameStop_ = dist / speed;
}
void StgMovePattern::SetAtFrame(double tx, double ty, double frame)
{
	typeLine_ = TYPE_FRAME;
	toX_ = tx;
	toY_ = ty;
	double nx = target_->GetPositionX();
	double ny = target_->GetPositionY();
	double dist = std::sqrt(gstd::Math::Square(tx - nx) + gstd::Math::Square(ty - ny));
	speed_ = dist / frame;
	angDirection_ = Math::RadianToDegree(::engine::math::atan2(ty - ny, tx - nx));
	frameStop_ = frame;
}
void StgMovePattern::SetAtWait(double tx, double ty, double weight, double maxSpeed)
{
	typeLine_ = TYPE_WEIGHT;
	toX_ = tx;
	toY_ = ty;
	weight_ = weight;
	maxSpeed_ = maxSpeed;
	double nx = target_->GetPositionX();
	double ny = target_->GetPositionY();
	double dist = std::sqrt(gstd::Math::Square(tx - nx) + gstd::Math::Square(ty - ny));
	speed_ = maxSpeed_;
	angDirection_ = Math::RadianToDegree(::engine::math::atan2(ty - ny, tx - nx));
}
