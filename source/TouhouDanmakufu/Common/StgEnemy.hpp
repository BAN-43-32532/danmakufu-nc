#ifndef __TOUHOUDANMAKUFU_DNHSTG_ENEMY__
#define __TOUHOUDANMAKUFU_DNHSTG_ENEMY__

#include "StgCommon.hpp"
#include "StgIntersection.hpp"
import dnc.engine.stg.actors;

class StgEnemyObject;
class StgEnemyBossSceneObject;
/**********************************************************
//StgEnemyManager
**********************************************************/
class StgEnemyManager {
public:
	StgEnemyManager(StgStageController* stageController);
	virtual ~StgEnemyManager();
	void Work();
	void RegistIntersectionTarget();

	void AddEnemy(ref_count_ptr<StgEnemyObject>::unsync obj) { roster_.entries.push_back(obj); }
	int GetEnemyCount() { return roster_.entries.size(); }

	bool SetBossSceneObject(ref_count_ptr<StgEnemyBossSceneObject>::unsync obj);
	ref_count_ptr<StgEnemyBossSceneObject>::unsync GetBossSceneObject();
	auto& GetEnemyList() { return roster_.entries; }

private:
	StgStageController* stageController_;
	engine::stg::EnemyRoster<ref_count_ptr<StgEnemyObject>::unsync> roster_;
	ref_count_ptr<StgEnemyBossSceneObject>::unsync objBossScene_;
};

/**********************************************************
//StgEnemyObject
**********************************************************/
class StgEnemyObject : public DxScriptPrimitiveObject2D, public StgMoveObject, public StgIntersectionObject {
public:
	StgEnemyObject(StgStageController* stageController);
	virtual ~StgEnemyObject();

	virtual void Work();
	virtual void Activate();
	virtual void Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget);
	virtual void ClearEnemyObject() { ClearIntersectionRelativeTarget(); }
	virtual void RegistIntersectionTarget();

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

	ref_count_ptr<StgEnemyObject>::unsync GetOwnObject();
	double GetLife() { return core_.life; }
	void SetLife(double life) { core_.life = life; }
    void AddLife(double inc){core_.add_life(inc);}
	void SetDamageRate(double rateShot, double rateSpell)
	{
		core_.rate_damage_shot = rateShot;
		core_.rate_damage_spell = rateSpell;
	}
	double GetShotDamageRate() { return core_.rate_damage_shot; }
	double GetSpellDamageRate() { return core_.rate_damage_spell; }
	int GetIntersectedPlayerShotCount() { return core_.intersected_player_shot_count; }

protected:
	virtual void _Move();
	virtual void _AddRelativeIntersection();

	StgStageController* stageController_;

    engine::stg::EnemyCore core_;
};

/**********************************************************
//StgEnemyBossObject
**********************************************************/
class StgEnemyBossObject : public StgEnemyObject {
public:
	StgEnemyBossObject(StgStageController* stageController);

private:
	int timeSpellCard_;
};

/**********************************************************
//StgEnemyBossSceneObject
**********************************************************/
class StgEnemyBossSceneData : public engine::stg::BossStepData {
public:
	StgEnemyBossSceneData()=default;
	virtual ~StgEnemyBossSceneData() {}
	std::wstring GetPath() { return path; }
	void SetPath(std::wstring path) { this->path = path; }
	_int64 GetScriptID() { return script_id; }
	void SetScriptID(_int64 id) { script_id = id; }
	std::vector<double>& GetLifeList() { return max_life; }
	void SetLifeList(std::vector<double>& list) { max_life = list; }
	std::vector<ref_count_ptr<StgEnemyBossObject>::unsync>& GetEnemyObjectList() { return listEnemyObject_; }
	void SetEnemyObjectList(std::vector<ref_count_ptr<StgEnemyBossObject>::unsync>& list) { listEnemyObject_ = list; }
	int GetEnemyBossIdInCreate();
	bool IsReadyNext() { return ready; }
	void SetReadyNext() { ready = true; }

	_int64 GetCurrentSpellScore(){return current_score();}
	_int64 GetSpellScore() { return score; }
	void SetSpellScore(_int64 score) { this->score = score; }
	int GetSpellTimer() { return timer; }
	void SetSpellTimer(int timer) { this->timer = timer; }
	int GetOriginalSpellTimer() { return original_timer; }
    void SetOriginalSpellTimer(int frames){set_timer(frames);}
	bool IsSpellCard() { return is_spell; }
	void SetSpellCard(bool b) { is_spell = b; }
	bool IsLastSpell() { return is_last_spell; }
	void SetLastSpell(bool b) { is_last_spell = b; }
	bool IsDurable() { return is_durable_spell; }
	void SetDurable(bool b) { is_durable_spell = b; }

	void AddPlayerShootDownCount() { misses++; }
	int GetPlayerShootDownCount() { return misses; }
	void AddPlayerSpellCount() { spells++; }
	int GetPlayerSpellCount() { return spells; }

private:
	std::vector<ref_count_ptr<StgEnemyBossObject>::unsync> listEnemyObject_;
    std::size_t countCreate_{};
};


class StgEnemyBossSceneObject : public DxScriptObjectBase {
public:
	StgEnemyBossSceneObject(StgStageController* stageController);
	virtual void Work();
	virtual void Activate();
	virtual void Render() {} //何もしない
	virtual void SetRenderState() {} //何もしない

	void AddData(int step, ref_count_ptr<StgEnemyBossSceneData>::unsync data);
	ref_count_ptr<StgEnemyBossSceneData>::unsync GetActiveData() { return scene_.active; }
	void LoadAllScriptInThread();

	int GetRemainStepCount(){return scene_.remaining();}
	int GetActiveStepLifeCount(){return scene_.count();}
	double GetActiveStepTotalMaxLife(){return scene_.maximum();}
	double GetActiveStepTotalLife(){return scene_.total([&]{return active_life();});}
	double GetActiveStepLife(int index){return scene_.life(index,[&]{return active_life();});}
	std::vector<double> GetActiveStepLifeRateList(){return scene_.rates();}
	int GetDataStep() { return scene_.step; }
	int GetDataIndex() { return scene_.index; }

	void AddPlayerShootDownCount(){if(scene_.active!=NULL)scene_.active->AddPlayerShootDownCount();}
	void AddPlayerSpellCount(){if(scene_.active!=NULL)scene_.active->AddPlayerSpellCount();}

private:
	bool _NextStep();

	StgStageController* stageController_;
    engine::stg::BossSceneState<ref_count_ptr<StgEnemyBossSceneData>::unsync> scene_;
    double active_life(){
        double sum=0;
        auto active=GetActiveData();
        if(active!=NULL)for(auto& enemy:active->GetEnemyObjectList())sum+=enemy->GetLife();
        return sum;
    }
};

#endif
