#ifndef __TOUHOUDANMAKUFU_DNHSTG_PLAYER__
#define __TOUHOUDANMAKUFU_DNHSTG_PLAYER__

#include "StgCommon.hpp"
#include "StgIntersection.hpp"
#include "StgStageScript.hpp"
import dnc.engine.stg.actors;

struct ShotContact;
class StgPlayerObject;
class StgPlayerInformation;
class StgPlayerSpellManageObject;
class StgPlayerSpellObject;
/**********************************************************
//StgPlayerObject
**********************************************************/
class StgPlayerInformation : public engine::stg::PlayerStats {
	friend StgPlayerObject;

public:
	StgPlayerInformation() {}
	virtual ~StgPlayerInformation() {}

	double GetLife() { return life; }
	void SetLife(double life) { this->life = life; }
	double GetSpell() { return spell; }
	void SetSpell(double spell) { this->spell = spell; }
	double GetPower() { return power; }
	void SetPower(double power) { this->power = power; }

	int GetRebirthFrame() { return rebirth_frame; }
	void SetRebirthFrame(int frame) { rebirth_frame = frame; }


};

class StgPlayerObject : public DxScriptPrimitiveObject2D, public StgMoveObject, public StgIntersectionObject {
public:
	enum {
		STATE_NORMAL,
		STATE_HIT,
		STATE_DOWN,
		STATE_END,
	};

public:
	StgPlayerObject(StgStageController* stageController);
	virtual ~StgPlayerObject();
	void Clear() { ClearIntersectionRelativeTarget(); }
	void SetScript(StgStagePlayerScript* script) { script_ = script; }

	virtual void Work();
	void Move();
	virtual void Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget);
	void CallSpell();

	virtual void SetX(double x)
	{
		posX_ = x;
		DxScriptRenderObject::SetX(x);
	}
	virtual void SetY(double y)
	{
		posY_ = y;
		DxScriptRenderObject::SetY(y);
	}

	ref_count_ptr<StgPlayerInformation> GetPlayerInformation() { return infoPlayer_; }
	void SetPlayerInforamtion(ref_count_ptr<StgPlayerInformation> info) { infoPlayer_ = info; }
	ref_count_ptr<StgPlayerSpellManageObject>::unsync GetSpellManageObject() { return objSpell_; }

	StgStagePlayerScript* GetPlayerScript() { return script_; }
	ref_count_ptr<StgPlayerObject>::unsync GetOwnObject();
	double GetX() { return posX_; }
	double GetY() { return posY_; }
	double GetFastSpeed() { return core_.fast_speed; }
	void SetFastSpeed(double speed) { core_.fast_speed = speed; }
	double GetSlowSpeed() { return core_.slow_speed; }
	void SetSlowSpeed(double speed) { core_.slow_speed = speed; }

    RECT GetClip(){auto c=core_.clip;return {c.left,c.top,c.right,c.bottom};}
    void SetClip(RECT r){core_.clip={int(r.left),int(r.top),int(r.right),int(r.bottom)};}
    int GetState(){return int(core_.state);}
	int GetDownStateFrame() { return core_.down_state_frame; }
	void SetDownStateFrame(int frame) { core_.down_state_frame = frame; }
	int GetRebirthFrame() { return infoPlayer_->GetRebirthFrame(); }
	void SetRebirthFrameMax(int frame) { core_.rebirth_max = frame; }
	void SetRebirthFrame(int frame) { infoPlayer_->SetRebirthFrame(frame); }
	void SetRebirthLossFrame(int frame) { core_.rebirth_loss_frame = frame; }
	double GetItemIntersectionRadius() { return core_.item_radius; }
	void SetItemIntersectionRadius(double r) { core_.item_radius = r; }
	double GetLife() { return infoPlayer_->GetLife(); }
	void SetLife(double life) { infoPlayer_->SetLife(life); }
	double GetSpell() { return infoPlayer_->GetSpell(); }
	void SetSpell(double spell) { infoPlayer_->SetSpell(spell); }
	double GetPower() { return infoPlayer_->GetPower(); }
	void SetPower(double power) { infoPlayer_->SetPower(power); }
	int GetInvincibilityFrame() { return core_.invincibility_frame; }
	void SetInvincibilityFrame(int frame) { core_.invincibility_frame = frame; }
	int GetAutoItemCollectY() { return core_.auto_collect_line; }
	void SetAutoItemCollectY(int y) { core_.auto_collect_line = y; }

	bool IsPermitShot();
	void SetForbidShot(bool bForbid) { core_.forbid_shot = bForbid; }
	bool IsPermitSpell();
	void SetForbidSpell(bool bForbid) { core_.forbid_spell = bForbid; }
	bool IsWaitLastSpell();

protected:
	void _InitializeRebirth();
	void _Move();
	void _AddIntersection();
	bool _IsValidSpell();

	StgStageController* stageController_;
	StgStagePlayerScript* script_;
	ref_count_ptr<StgPlayerInformation> infoPlayer_;
	ref_count_ptr<StgPlayerSpellManageObject>::unsync objSpell_;

    engine::stg::PlayerCore core_;
    std::vector<ref_count_ptr<ShotContact>::unsync> listGrazedShot_;
};

class StgIntersectionTarget_Player : public StgIntersectionTarget_Circle {
public:
	StgIntersectionTarget_Player(bool bGraze)
	{
		typeTarget_ = TYPE_PLAYER;
		bGraze_ = bGraze;
	}
	bool IsGraze() { return bGraze_; }

private:
	bool bGraze_;
};

/**********************************************************
//StgPlayerSpellManageObject
**********************************************************/
class StgPlayerSpellManageObject : public DxScriptObjectBase {
public:
	StgPlayerSpellManageObject() { bVisible_ = false; }
	virtual void Render() {}
	virtual void SetRenderState() {}
};

/**********************************************************
//StgPlayerSpellObject
**********************************************************/
class StgPlayerSpellObject : public DxScriptPrimitiveObject2D, public StgIntersectionObject {
public:
	StgPlayerSpellObject(StgStageController* stageController);
	virtual void Work();
	virtual void Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget);

	double GetDamage() { return damage_; }
	void SetDamage(double damage) { damage_ = damage; }
	bool IsEraseShot() { return bEraseShot_; }
	void SetEraseShot(bool b) { bEraseShot_ = b; }
	double GetLife() { return life_; }
	void SetLife(double life) { life_ = life; }

protected:
	StgStageController* stageController_;
	double damage_;
	bool bEraseShot_;
	double life_; //貫通力
};

#endif
