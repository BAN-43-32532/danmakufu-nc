#ifndef __TOUHOUDANMAKUFU_DNHSTG_STAGESCRIPT__
#define __TOUHOUDANMAKUFU_DNHSTG_STAGESCRIPT__

#include "StgCommon.hpp"
#include "StgControlScript.hpp"

class StgIntersectionObject;
struct ShotExtras;
struct ShotView;
class StgStageScriptObjectManager;
class StgStageScript;

/**********************************************************
//StgStageScriptManager
**********************************************************/
class StgStageScriptManager : public StgControlScriptManager {
public:
	StgStageScriptManager(StgStageController* stageController);
	virtual ~StgStageScriptManager();

	virtual void SetError(std::wstring error);
	virtual bool IsError();

	gstd::ref_count_ptr<StgStageScriptObjectManager> GetObjectManager() { return objManager_; }
	virtual std::shared_ptr<ManagedScript> Create(int type);

	_int64 GetPlayerScriptID() { return idPlayerScript_; }
	void SetPlayerScriptID(_int64 id) { idPlayerScript_ = id; }
	_int64 GetItemScriptID() { return idItemScript_; }
	void SetItemScriptID(_int64 id) { idItemScript_ = id; }
	std::shared_ptr<ManagedScript> GetItemScript();
	_int64 GetShotScriptID() { return idShotScript_; }
	void SetShotScriptID(_int64 id) { idShotScript_ = id; }
	std::shared_ptr<ManagedScript> GetShotScript();

protected:
	StgStageController* stageController_;
	ref_count_ptr<StgStageScriptObjectManager> objManager_;

	_int64 idPlayerScript_;
	_int64 idItemScript_;
	_int64 idShotScript_;
};

/**********************************************************
//StgStageScriptObjectManager
**********************************************************/
class StgStageScriptObjectManager : public DxScriptObjectManager {
public:
	StgStageScriptObjectManager(StgStageController* stageController);
	~StgStageScriptObjectManager();
	void RenderObject() {} // Stage rendering is submitted by the controller.
 using DxScriptObjectManager::AddObject;
 int AddObject(Entry obj,bool active=true) override;
 void WorkActive() override;
 MotionState* Movement(int id, Slot slot);
 MotionState* Movement(int id){return Movement(id,Resolve(id));}
 void SetAxis(MotionState& motion, Slot slot, bool y, double v) {
   if (y) motion.SetPositionY(v);
   else motion.SetPositionX(v);
   if (slot.kind()!=engine::world::Kind::shot) return;
   auto const row = slot.row;
   if (shots_.form(row) == engine::world::Beam::loose)
     (y ? shots_.lasers.tail_y : shots_.lasers.tail_x)[shots_.laser_row[row]] = v;
 }
 int AddItem(int type, _int64 owner);
 int AddNormal(_int64 owner,bool active=true,engine::world::Beam form=engine::world::Beam::normal);
 int insert_shot(_int64 owner,bool active,double priority,engine::world::Beam form=engine::world::Beam::normal);
 auto Stage() const{return stageController_;}
 void ReleaseShot(unsigned id) override;

 void TickShot(int id) override;
 ShotExtras& Extras();
 auto Hit(int id,bool create)->gstd::ref_count_weak_ptr<StgIntersectionObject>::unsync;
 auto collision_revision()const{return world_.revision();}
 auto Ticket(unsigned id)const{return world_.current(id);}
 bool Same(unsigned id,engine::world::Handle ticket)const{return Shot(id)&&world_.valid(id,ticket);}
 void ReleaseItem(unsigned row) override;
 void CompactBodies(bool clear=false) override;
 double BodyAxis(int id,bool y,std::optional<double> set={}) override;
 void TickItem(int id) override;
 auto RetainItem(int id){return world_.retain(id);}
 void DropItem(int id,engine::world::Handle h){world_.drop(id,h);}
 void SweepShots(engine::world::RetiredShots& retired){retired.collect(world_,[&](auto id){DeleteObject(id);});}
 bool CurrentItem(int id,engine::world::Handle h){return Item(id)&&world_.valid(id,h);}
 struct Batch;
 std::unique_ptr<Batch> batch_;

	int GetPlayerObjectID() { return idObjPleyer_; }
	int CreatePlayerObject();

private:
	StgStageController* stageController_;

	int idObjPleyer_;
};

/**********************************************************
//StgStageScript
**********************************************************/
class StgPlayerObject;
struct StgStagePorts;
import dnc.engine.script.stg_stage_bindings;
class StgStageScript : public StgControlScript, public engine::script::StgStageBindings<StgStageScript,StgStagePorts> {
 friend engine::script::StgStageBindings<StgStageScript,StgStagePorts>;
	friend StgStageScriptManager;

public:
	enum {
		TYPE_SYSTEM,
		TYPE_STAGE,
		TYPE_PLAYER,
		TYPE_ITEM,

		TYPE_ALL,
		TYPE_SHOT,
		TYPE_CHILD,
		TYPE_IMMEDIATE,
		TYPE_FADE,

		OBJ_PLAYER = 100,
		OBJ_SPELL_MANAGE,
		OBJ_SPELL,
		OBJ_ENEMY,
		OBJ_ENEMY_BOSS,
		OBJ_ENEMY_BOSS_SCENE,
		OBJ_SHOT,
		OBJ_LOOSE_LASER, //射出型レーザー
		OBJ_STRAIGHT_LASER, //設置型レーザー
		OBJ_CURVE_LASER, //曲がるレーザー
		OBJ_ITEM,

		INFO_LIFE,
		INFO_DAMAGE_RATE_SHOT,
		INFO_DAMAGE_RATE_SPELL,
		INFO_SHOT_HIT_COUNT,

		INFO_TIMER,
		INFO_TIMERF,
		INFO_ORGTIMERF,
		INFO_IS_SPELL,
		INFO_IS_LAST_SPELL,
		INFO_IS_DURABLE_SPELL,
		INFO_SPELL_SCORE,
		INFO_REMAIN_STEP_COUNT,
		INFO_ACTIVE_STEP_LIFE_COUNT,
		INFO_ACTIVE_STEP_TOTAL_MAX_LIFE,
		INFO_ACTIVE_STEP_TOTAL_LIFE,
		INFO_ACTIVE_STEP_LIFE_RATE_LIST,
		INFO_IS_LAST_STEP,
		INFO_PLAYER_SHOOTDOWN_COUNT,
		INFO_PLAYER_SPELL_COUNT,
		INFO_CURRENT_LIFE,
		INFO_CURRENT_LIFE_MAX,

		INFO_ITEM_SCORE,

		INFO_RECT,
		INFO_DELAY_COLOR,
		INFO_BLEND,
		INFO_COLLISION,
		INFO_COLLISION_LIST,

		//イベント
		EV_REQUEST_LIFE = 1, //敵ライフ要求
		EV_REQUEST_TIMER, //敵スペルタイマ要求
		EV_REQUEST_IS_SPELL, //スペルカード宣言
		EV_REQUEST_IS_LAST_SPELL, //ラストスペル
		EV_REQUEST_IS_DURABLE_SPELL, //耐久スペル
		EV_REQUEST_SPELL_SCORE, //スペルカードスコア
		EV_REQUEST_REPLAY_TARGET_COMMON_AREA, //リプレイ対象

		EV_TIMEOUT, //スペルタイムアウト
		EV_START_BOSS_SPELL, //ボススペルカード開始
		EV_GAIN_SPELL, //スペルカード取得
		EV_START_BOSS_STEP, //スペルカード開始
		EV_END_BOSS_STEP, //スペルカード終了

		EV_PLAYER_SHOOTDOWN, //自機ダウン
		EV_PLAYER_SPELL, //自機スペル
		EV_PLAYER_REBIRTH, //自機復帰

		EV_PAUSE_ENTER, //停止開始
		EV_PAUSE_LEAVE, //停止解除

		EV_DELETE_SHOT_IMMEDIATE,
		EV_DELETE_SHOT_TO_ITEM,
		EV_DELETE_SHOT_FADE,

		TARGET_ALL,
		TARGET_ENEMY,
		TARGET_PLAYER,
	};

public:
	StgStageScript(StgStageController* stageController);
	virtual ~StgStageScript();

	ref_count_ptr<StgStageScriptObjectManager> GetStgObjectManager();

  gstd::ref_count_ptr<StgPlayerObject>::unsync PlayerForLeaf();


 protected:
  int& delay_blend();
  auto stage_objects() -> StgStageScriptObjectManager& {
    return static_cast<StgStageScriptObjectManager&>(Objects());
  }

 public:
 using ShotViewType=ShotView;
 using MotionStateType=MotionState;

protected:
	StgStageController* stageController_;
};

/**********************************************************
//StgSystemScript
**********************************************************/
class StgStageSystemScript : public StgStageScript {
public:
	StgStageSystemScript(StgStageController* stageController);
	virtual ~StgStageSystemScript();

	//システム専用関数：システム操作
};

/**********************************************************
//StgStageItemScript
**********************************************************/
class StgStageItemScript : public StgStageScript {
public:
	enum {
		EV_GET_ITEM = 1100,
	};

public:
	StgStageItemScript(StgStageController* stageController);
	virtual ~StgStageItemScript();

	//システム専用関数：アイテム操作
};

/**********************************************************
//StgStageShotScript
**********************************************************/
class StgStageShotScript : public StgStageScript, public engine::script::StgStageShotBindings<StgStageShotScript,StgStagePorts> {
 friend engine::script::StgStageShotBindings<StgStageShotScript,StgStagePorts>;
public:
	enum {

	};

public:
	StgStageShotScript(StgStageController* stageController);
	virtual ~StgStageShotScript();


};

/**********************************************************
//StgStagePlayerScript
**********************************************************/
class StgStagePlayerScript : public StgStageScript, public engine::script::StgStagePlayerBindings<StgStagePlayerScript,StgStagePorts> {
 friend engine::script::StgStagePlayerBindings<StgStagePlayerScript,StgStagePorts>;
public:
	enum {
		EV_REQUEST_SPELL = 1000,
		EV_GRAZE,
		EV_HIT,
	};

public:
	StgStagePlayerScript(StgStageController* stageController);
	virtual ~StgStagePlayerScript();


};

#endif
