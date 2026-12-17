#include "StgCommon.hpp"
#include "StgSystem.hpp"
import dnh.engine.math;
import dnh.engine.simd;

/**********************************************************
//StgMoveObject
**********************************************************/
StgMoveObject::StgMoveObject(StgStageController* stageController)
{
	posX_ = 0;
	posY_ = 0;
	framePattern_ = 0;
	stageController_ = stageController;
}
StgMoveObject::~StgMoveObject()
{
  DetachMotion(true);
}
void StgMoveObject::_Move()
{
	if (pattern_ == NULL)
		return;

	if (auto* plans=plans_.Find();plans&&!plans->empty()) {
		std::map<int, ref_count_ptr<StgMovePattern>::unsync>::iterator itr = plans->begin();
		int frame = itr->first;
		if (frame == framePattern_) {
			ref_count_ptr<StgMovePattern>::unsync pattern = itr->second;
			_AttachReservedPattern(pattern);
			plans->erase(frame);
		}
	}

	pattern_->Move();
	framePattern_++;
}
void StgMoveObject::_AttachReservedPattern(ref_count_ptr<StgMovePattern>::unsync pattern)
{
	//速度継続など
	if (pattern_ == NULL)
		SetPattern(new StgMovePattern_Angle(this));

	int newMoveType = pattern->GetType();
	if (newMoveType == StgMovePattern::TYPE_ANGLE) {
		StgMovePattern_Angle* angPattern = (StgMovePattern_Angle*)pattern.GetPointer();
		if (angPattern->GetSpeed() == static_cast<double>(StgMovePattern::NO_CHANGE))
			angPattern->SetSpeed(pattern_->GetSpeed());
		if (angPattern->GetDirectionAngle() == static_cast<double>(StgMovePattern::NO_CHANGE))
			angPattern->SetDirectionAngle(pattern_->GetDirectionAngle());
	} else if (newMoveType == StgMovePattern::TYPE_XY) {
		StgMovePattern_XY* xyPattern = (StgMovePattern_XY*)pattern.GetPointer();

		double speed = pattern_->GetSpeed();
		double angle = pattern_->GetDirectionAngle();
		double ang = Math::DegreeToRadian(angle);
		auto const [s, c] = engine::simd::sincos(ang);
		double speedX = speed * c;
		double speedY = speed * s;

		if (xyPattern->GetSpeedX() == static_cast<double>(StgMovePattern::NO_CHANGE))
			xyPattern->SetSpeedX(speedX);
		if (xyPattern->GetSpeedY() == static_cast<double>(StgMovePattern::NO_CHANGE))
			xyPattern->SetSpeedY(speedY);
	}

	//置き換え
	SetPattern(pattern);
}
double StgMoveObject::GetSpeed()
{
	if (pattern_ == NULL)
		return 0;
	double res = pattern_->GetSpeed();
	return res;
}
void StgMoveObject::SetSpeed(double speed)
{
	if (pattern_ == NULL || pattern_->GetType() != StgMovePattern::TYPE_ANGLE) {
		SetPattern(new StgMovePattern_Angle(this));
	}
	StgMovePattern_Angle* pattern = (StgMovePattern_Angle*)pattern_.GetPointer();
	pattern->SetSpeed(speed);
}
double StgMoveObject::GetDirectionAngle()
{
	if (pattern_ == NULL)
		return 0;
	double res = pattern_->GetDirectionAngle();
	return res;
}
void StgMoveObject::SetDirectionAngle(double angle)
{
	if (pattern_ == NULL || pattern_->GetType() != StgMovePattern::TYPE_ANGLE) {
		SetPattern(new StgMovePattern_Angle(this));
	}
	StgMovePattern_Angle* pattern = (StgMovePattern_Angle*)pattern_.GetPointer();
	pattern->SetDirectionAngle(angle);
}
void StgMoveObject::AddPattern(int frameDelay, ref_count_ptr<StgMovePattern>::unsync pattern)
{
	if (frameDelay == 0)
		_AttachReservedPattern(pattern);
	else {
		int frame = frameDelay + framePattern_;
		plans_.Get()[frame] = pattern;
	}
}
double StgMoveObject::cssn(double s, double ang)
{
	const double PAI = 3.14159265358979323846;
	const double TWOPAI = PAI * 2;
	double c = sqrt(1 - s * s);
	double angMod = fmod(ang, TWOPAI);
	double fullRad = (angMod * TWOPAI < 0) ? (angMod + TWOPAI) : angMod;
	double normRad = (fullRad > PAI) ? (fullRad - TWOPAI) : fullRad;
	if (abs(normRad) > (PAI / 2)) {
		c *= -1;
	}
	return c;
}

/**********************************************************
//StgMovePattern
**********************************************************/
//StgMovePattern
StgMovePattern::StgMovePattern(StgMoveObject* target)
{
	target_ = target;
	idShotData_ = NO_CHANGE;
	frameWork_ = 0;
	typeMove_ = TYPE_OTHER;
}
ref_count_ptr<StgMoveObject>::unsync StgMovePattern::_GetMoveObject(int id)
{
	StgStageController* controller = _GetStageController();
	ref_count_ptr<DxScriptObjectBase>::unsync base = controller->GetMainRenderObject(id);
	if (base == NULL || base->IsDeleted())
		return NULL;

	return ref_count_ptr<StgMoveObject>::unsync::DownCast(base);
}

//StgMovePattern_Angle
StgMovePattern_Angle::StgMovePattern_Angle(StgMoveObject* target)
	: StgMovePattern(target)
{
	typeMove_ = TYPE_ANGLE;
	speed_ = 0;
	angDirection_ = 0;
	acceleration_ = 0;
	maxSpeed_ = 0;
	angularVelocity_ = 0;
	idRalativeID_ = DxScript::ID_INVALID;
}
void StgMovePattern_Angle::Move()
{
  auto& local_speed = Parameter(Column::speed, speed_);
  auto& local_angDirection = Parameter(Column::angle, angDirection_);
  auto& local_acceleration = Parameter(Column::accel, acceleration_);
  auto& local_angularVelocity = Parameter(Column::turn, angularVelocity_);
  auto& local_maxSpeed = Parameter(Column::limit, maxSpeed_);
	if (frameWork_ == 0)
		_Activate();
	double angle = local_angDirection;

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

double StgMovePattern::cssn(double s, double ang)
{
	const double PAI = 3.14159265358979323846;
	const double TWOPAI = PAI * 2;
	double c = sqrt(1 - s * s);
	double angMod = fmod(ang, TWOPAI);
	double fullRad = (angMod * TWOPAI < 0) ? (angMod + TWOPAI) : angMod;
	double normRad = (fullRad > PAI) ? (fullRad - TWOPAI) : fullRad;
	if (abs(normRad) > (PAI / 2))
		c *= -1;
	return c;
}

void StgMovePattern_Angle::_Activate()
{
  auto& local_angDirection = Parameter(Column::angle, angDirection_);
	if (idRalativeID_ != DxScript::ID_INVALID) {
		ref_count_ptr<StgMoveObject>::unsync obj = _GetMoveObject(idRalativeID_);
		if (obj != NULL) {
			double px = target_->GetPositionX();
			double py = target_->GetPositionY();
			double tx = obj->GetPositionX();
			double ty = obj->GetPositionY();
			double angle = Math::RadianToDegree(::engine::math::atan2(ty - py, tx - px));
			local_angDirection += angle;
		}
	}
}

//StgMovePattern_XY
StgMovePattern_XY::StgMovePattern_XY(StgMoveObject* target)
	: StgMovePattern(target)
{
	typeMove_ = TYPE_XY;
	speedX_ = 0;
	speedY_ = 0;
	accelerationX_ = 0;
	accelerationY_ = 0;
	maxSpeedX_ = INT_MAX;
	maxSpeedY_ = INT_MAX;
}
void StgMovePattern_XY::Move()
{
  auto& local_speedX = Parameter(Column::speed, speedX_);
  auto& local_speedY = Parameter(Column::angle, speedY_);
  auto& local_accelerationX = Parameter(Column::accel, accelerationX_);
  auto& local_accelerationY = Parameter(Column::turn, accelerationY_);
  auto& local_maxSpeedX = Parameter(Column::limit, maxSpeedX_);
  auto& local_maxSpeedY = Parameter(Column::limit_y, maxSpeedY_);
	if (frameWork_ == 0)
		_Activate();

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
double StgMovePattern_XY::GetSpeed()
{
  auto& local_speedX = Parameter(Column::speed, speedX_);
  auto& local_speedY = Parameter(Column::angle, speedY_);
	double res = std::sqrt(local_speedX * local_speedX + local_speedY * local_speedY);
	return res;
}
double StgMovePattern_XY::GetDirectionAngle()
{
  auto& local_speedX = Parameter(Column::speed, speedX_);
  auto& local_speedY = Parameter(Column::angle, speedY_);
	double res = Math::RadianToDegree(::engine::math::atan2(local_speedY, local_speedX));
	return res;
}

//StgMovePattern_Line
StgMovePattern_Line::StgMovePattern_Line(StgMoveObject* target)
	: StgMovePattern(target)
{
	typeMove_ = TYPE_NONE;
	speed_ = 0;
	angDirection_ = 0;
	weight_ = 0;
	maxSpeed_ = 0;
	frameStop_ = 0;
}
void StgMovePattern_Line::Move()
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
void StgMovePattern_Line::SetAtSpeed(double tx, double ty, double speed)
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
void StgMovePattern_Line::SetAtFrame(double tx, double ty, double frame)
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
void StgMovePattern_Line::SetAtWait(double tx, double ty, double weight, double maxSpeed)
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
