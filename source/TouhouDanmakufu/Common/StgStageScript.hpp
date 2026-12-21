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
	virtual ref_count_ptr<ManagedScript> Create(int type);

	_int64 GetPlayerScriptID() { return idPlayerScript_; }
	void SetPlayerScriptID(_int64 id) { idPlayerScript_ = id; }
	_int64 GetItemScriptID() { return idItemScript_; }
	void SetItemScriptID(_int64 id) { idItemScript_ = id; }
	ref_count_ptr<ManagedScript> GetItemScript();
	_int64 GetShotScriptID() { return idShotScript_; }
	void SetShotScriptID(_int64 id) { idShotScript_ = id; }
	ref_count_ptr<ManagedScript> GetShotScript();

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
class StgStageScript : public StgControlScript {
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
  static double CreateNormalShot(StgStageScript*, double const*);

 protected:
  int& delay_blend();
  auto stage_objects() -> StgStageScriptObjectManager& {
    return static_cast<StgStageScriptObjectManager&>(Objects());
  }
  template<bool X, bool Y>
  void move_write(int id, double x, double y) {
    auto& world = stage_objects();
    auto const slot = world.Resolve(id);
    auto* motion = world.Movement(id,slot);
    if (!motion) return;
    auto* render = slot.body() ? nullptr : world.RenderAt(id);
    if constexpr (X) {
      world.SetAxis(*motion, slot, false, x);
      if (render) render->SetX(x);
    }
    if constexpr (Y) {
      world.SetAxis(*motion, slot, true, y);
      if (render) render->SetY(y);
    }
  }
  template<auto getter>
  double move_read(int id) {
    auto* motion = stage_objects().Movement(id);
    return motion ? (motion->*getter)() : 0.;
  }
  template<bool xy, int form>
  void plan_motion(int id, int delay, double first, double second, double a = 0, double b = 0,
                   double limit = 0, double extra = 0, int shot = 0) {
    auto* motion = stage_objects().Movement(id);
    if (!motion) return;
    StgMovePattern pattern(motion, xy ? StgMovePattern::TYPE_XY : StgMovePattern::TYPE_ANGLE);
    if constexpr (xy) {
      pattern.SetSpeedX(first);
      pattern.SetSpeedY(second);
      if constexpr (form >= 2) {
        pattern.SetAccelerationX(a);
        pattern.SetAccelerationY(b);
        pattern.SetMaxSpeedX(limit);
        pattern.SetMaxSpeedY(extra);
      }
    } else {
      pattern.SetSpeed(first);
      pattern.SetDirectionAngle(second);
      if constexpr (form >= 2) {
        pattern.SetAcceleration(a);
        pattern.SetAngularVelocity(b);
        pattern.SetMaxSpeed(limit);
      }
      if constexpr (form == 4) pattern.SetRelativeObjectID(int(extra));
    }
    if constexpr (form >= 3) pattern.SetShotDataID(shot);
    motion->AddPattern(delay, pattern);
  }
  template<class View = ShotView, class Action>
  void shot_call(int id, Action action) {
    View shot(stage_objects(), id);
    if (shot.valid()) action(shot);
  }
  template<class View = ShotView, class Getter>
  auto shot_read(gstd::script_machine& vm, int id, Getter get) -> gstd::value {
    View shot(stage_objects(), id);
    if (!shot.valid()) return {};
    return gstd::value(vm.get_engine()->get_real_type(), double(int(get(shot))));
  }

 public:
  using ScriptFn = ::engine::script::ScriptFn;
  [[=ScriptFn{"SaveCommonDataAreaToReplayFile"}]] bool Func_SaveCommonDataAreaToReplayFile(std::wstring name);
  [[=ScriptFn{"LoadCommonDataAreaFromReplayFile"}]] bool Func_LoadCommonDataAreaFromReplayFile(std::wstring name);
  [[=ScriptFn{"GetMainStgScriptPath"}]] std::wstring Func_GetMainStgScriptPath();
  [[=ScriptFn{"GetMainStgScriptDirectory"}]] std::wstring Func_GetMainStgScriptDirectory();
  [[=ScriptFn{"SetStgFrame"}]] void Func_SetStgFrame(double left, double top, double right, double bottom, int min, int max);
  [[=ScriptFn{"SetItemRenderPriorityI"}]] void Func_SetItemRenderPriorityI(int pri);
  [[=ScriptFn{"SetShotRenderPriorityI"}]] void Func_SetShotRenderPriorityI(int pri);
  [[=ScriptFn{"GetStgFrameRenderPriorityMinI", true}]] double Func_GetStgFrameRenderPriorityMinI();
  [[=ScriptFn{"GetStgFrameRenderPriorityMaxI", true}]] double Func_GetStgFrameRenderPriorityMaxI();
  [[=ScriptFn{"GetItemRenderPriorityI", true}]] double Func_GetItemRenderPriorityI();
  [[=ScriptFn{"GetShotRenderPriorityI", true}]] double Func_GetShotRenderPriorityI();
  [[=ScriptFn{"GetPlayerRenderPriorityI", true}]] double Func_GetPlayerRenderPriorityI();
  [[=ScriptFn{"GetCameraFocusPermitPriorityI", true}]] double Func_GetCameraFocusPermitPriorityI();
  [[=ScriptFn{"CloseStgScene"}]] void Func_CloseStgScene();
  [[=ScriptFn{"GetReplayFps", true}]] double Func_GetReplayFps();
  [[=ScriptFn{"GetPlayerObjectID", true}]] double Func_GetPlayerObjectID();
  [[=ScriptFn{"SetPlayerSpeed", true}]] void Func_SetPlayerSpeed(double speedFast, double speedSlow);
  [[=ScriptFn{"SetPlayerClip", true}]] void Func_SetPlayerClip(double left, double top, double right, double bottom);
  [[=ScriptFn{"SetPlayerLife", true}]] void Func_SetPlayerLife(double life);
  [[=ScriptFn{"SetPlayerSpell", true}]] void Func_SetPlayerSpell(double spell);
  [[=ScriptFn{"SetPlayerPower", true}]] void Func_SetPlayerPower(double power);
  [[=ScriptFn{"SetPlayerInvincibilityFrame", true}]] void Func_SetPlayerInvincibilityFrame(int invi);
  [[=ScriptFn{"SetPlayerDownStateFrame", true}]] void Func_SetPlayerDownStateFrame(int frame);
  [[=ScriptFn{"SetPlayerRebirthFrame", true}]] void Func_SetPlayerRebirthFrame(int frame);
  [[=ScriptFn{"SetPlayerRebirthLossFrame", true}]] void Func_SetPlayerRebirthLossFrame(int frame);
  [[=ScriptFn{"SetPlayerAutoItemCollectLine", true}]] void Func_SetPlayerAutoItemCollectLine(int posY);
  [[=ScriptFn{"SetForbidPlayerShot", true}]] void Func_SetForbidPlayerShot(bool bForbid);
  [[=ScriptFn{"SetForbidPlayerSpell", true}]] void Func_SetForbidPlayerSpell(bool bForbid);
  [[=ScriptFn{"GetPlayerX", true, gstd::NumericBinding::player_x}]] double Func_GetPlayerX();
  [[=ScriptFn{"GetPlayerY", true, gstd::NumericBinding::player_y}]] double Func_GetPlayerY();
  [[=ScriptFn{"GetPlayerState", true}]] double Func_GetPlayerState();
  [[=ScriptFn{"GetPlayerSpeed", true}]] std::vector<double> Func_GetPlayerSpeed();
  [[=ScriptFn{"GetPlayerClip", true}]] std::vector<double> Func_GetPlayerClip();
  [[=ScriptFn{"GetPlayerLife", true}]] double Func_GetPlayerLife();
  [[=ScriptFn{"GetPlayerSpell", true}]] double Func_GetPlayerSpell();
  [[=ScriptFn{"GetPlayerPower", true}]] double Func_GetPlayerPower();
  [[=ScriptFn{"GetPlayerInvincibilityFrame", true}]] double Func_GetPlayerInvincibilityFrame();
  [[=ScriptFn{"GetPlayerDownStateFrame", true}]] double Func_GetPlayerDownStateFrame();
  [[=ScriptFn{"GetPlayerRebirthFrame", true}]] double Func_GetPlayerRebirthFrame();
  [[=ScriptFn{"GetAngleToPlayer", true}]] double Func_GetAngleToPlayer(int id);
  [[=ScriptFn{"IsPermitPlayerShot", true}]] bool Func_IsPermitPlayerShot();
  [[=ScriptFn{"IsPermitPlayerSpell", true}]] bool Func_IsPermitPlayerSpell();
  [[=ScriptFn{"IsPlayerLastSpellWait", true}]] bool Func_IsPlayerLastSpellWait();
  [[=ScriptFn{"IsPlayerSpellActive", true}]] bool Func_IsPlayerSpellActive();
  [[=ScriptFn{"GetPlayerScriptID", true}]] double Func_GetPlayerScriptID();
  [[=ScriptFn{"GetEnemyBossSceneObjectID", true}]] double Func_GetEnemyBossSceneObjectID();
  [[=ScriptFn{"GetEnemyBossObjectID"}]] std::vector<double> Func_GetEnemyBossObjectID();
  [[=ScriptFn{"GetAllEnemyID"}]] std::vector<double> Func_GetAllEnemyID();
  [[=ScriptFn{"GetIntersectionRegistedEnemyID"}]] std::vector<double> Func_GetIntersectionRegistedEnemyID();
  [[=ScriptFn{"GetAllEnemyIntersectionPosition"}]] std::vector<gstd::value> Func_GetAllEnemyIntersectionPosition();
  [[=ScriptFn{"GetEnemyIntersectionPosition"}]] std::vector<gstd::value> Func_GetEnemyIntersectionPosition(double x, double y, int countRes);
  [[=ScriptFn{"GetEnemyIntersectionPositionByIdA1"}]] std::vector<gstd::value> Func_GetEnemyIntersectionPositionByIdA1(int id);
  [[=ScriptFn{"GetEnemyIntersectionPositionByIdA2"}]] std::vector<gstd::value> Func_GetEnemyIntersectionPositionByIdA2(int id, int tX, int tY);
  [[=ScriptFn{"LoadEnemyShotData"}]] bool Func_LoadEnemyShotData(std::wstring path);
  [[=ScriptFn{"ReloadEnemyShotData"}]] bool Func_ReloadEnemyShotData(std::wstring path);
  [[=ScriptFn{"DeleteShotAll"}]] void Func_DeleteShotAll(int typeDel, int typeTo);
  [[=ScriptFn{"DeleteShotInCircle"}]] void Func_DeleteShotInCircle(int typeDel, int typeTo, int posX, int posY, double radius);
  [[=ScriptFn{"CreateShotA1", true, gstd::NumericBinding::shot_a1}]] double Func_CreateShotA1(double x, double y, double speed, double angle, double shot, double delay);
  [[=ScriptFn{"CreateShotA2"}]] double Func_CreateShotA2(double posX, double posY, double speed, double angle, double accele, double maxSpeed, int idShot, int delay);
  [[=ScriptFn{"CreateShotOA1"}]] double Func_CreateShotOA1(int tId, double speed, double angle, int idShot, int delay);
  [[=ScriptFn{"CreateShotB1"}]] double Func_CreateShotB1(double posX, double posY, double speedX, double speedY, int idShot, int delay);
  [[=ScriptFn{"CreateShotB2"}]] double Func_CreateShotB2(double posX, double posY, double speedX, double speedY, double accelX, double accelY, double maxSpeedX, double maxSpeedY, int idShot, int delay);
  [[=ScriptFn{"CreateShotOB1"}]] double Func_CreateShotOB1(int tId, double speedX, double speedY, int idShot, int delay);
  [[=ScriptFn{"CreateLooseLaserA1"}]] double Func_CreateLooseLaserA1(double posX, double posY, double speed, double angle, int length, int width, int idShot, int delay);
  [[=ScriptFn{"CreateStraightLaserA1"}]] double Func_CreateStraightLaserA1(double posX, double posY, double angle, int length, int width, int deleteFrame, int idShot, int delay);
  [[=ScriptFn{"CreateCurveLaserA1"}]] double Func_CreateCurveLaserA1(double posX, double posY, double speed, double angle, int length, int width, int idShot, int delay);
  [[=ScriptFn{"StgStraightLaserA1"}]] double Func_StgStraightLaserA1(double posX, double posY, double angle, int length, int width, int deleteFrame, int idShot, int delay) { return Func_CreateStraightLaserA1(posX, posY, angle, length, width, deleteFrame, idShot, delay); }
  [[=ScriptFn{"SetShotIntersectionCircle"}]] void Func_SetShotIntersectionCircle(int px, int py, int radius);
  [[=ScriptFn{"SetShotIntersectionLine"}]] void Func_SetShotIntersectionLine(int px1, int py1, int px2, int py2, int width);
  [[=ScriptFn{"GetShotIdInCircleA1"}]] std::vector<double> Func_GetShotIdInCircleA1(int px, int py, int radius);
  [[=ScriptFn{"GetShotIdInCircleA2"}]] std::vector<double> Func_GetShotIdInCircleA2(int px, int py, int radius, int target);
  [[=ScriptFn{"GetShotDelayRenderBlendType", true}]] int Func_GetShotDelayRenderBlendType() { return delay_blend(); }
  [[=ScriptFn{"SetShotDelayRenderBlendType", true}]] void Func_SetShotDelayRenderBlendType(int blend) { delay_blend() = blend; }
  [[=ScriptFn{"ObjShot_SetGrazeInvalidFrame", true}]] void set_graze_interval(int id, int frames);
  [[=ScriptFn{"GetShotCount", true}]] double Func_GetShotCount(int target);
  [[=ScriptFn{"SetShotAutoDeleteClip", true}]] void Func_SetShotAutoDeleteClip(double left, double top, double right, double bottom);
  [[=ScriptFn{"GetShotDataInfoA1", true}]] gstd::value Func_GetShotDataInfoA1(gstd::script_machine& vm, int idShot, int target, int type);
  [[=ScriptFn{"StartShotScript"}]] void Func_StartShotScript(std::wstring path);
  [[=ScriptFn{"CreateItemA1", true}]] int Func_CreateItemA1(int type, int x, int y, int score);
  [[=ScriptFn{"CreateItemA2", true}]] int Func_CreateItemA2(int type, int x, int y, int tx, int ty, int score);
  [[=ScriptFn{"CreateItemU1", true}]] int Func_CreateItemU1(int type, int x, int y, int score);
  [[=ScriptFn{"CreateItemU2", true}]] int Func_CreateItemU2(int type, int x, int y, int tx, int ty, int score);
  [[=ScriptFn{"CreateItemScore", true}]] double Func_CreateItemScore(double input_score, int x, int y);
  [[=ScriptFn{"CollectAllItems"}]] void Func_CollectAllItems();
  [[=ScriptFn{"CollectItemsByType"}]] void Func_CollectItemsByType(int type);
  [[=ScriptFn{"CollectItemsInCircle"}]] void Func_CollectItemsInCircle(int cx, int cy, int cr);
  [[=ScriptFn{"CancelCollectItems"}]] void Func_CancelCollectItems();
  [[=ScriptFn{"StartItemScript"}]] void Func_StartItemScript(std::wstring path);
  [[=ScriptFn{"SetDefaultBonusItemEnable"}]] void Func_SetDefaultBonusItemEnable(bool bEnable);
  [[=ScriptFn{"LoadItemData"}]] bool Func_LoadItemData(std::wstring path);
  [[=ScriptFn{"ReloadItemData"}]] bool Func_ReloadItemData(std::wstring path);
  [[=ScriptFn{"StartSlow"}]] void Func_StartSlow(double selector, int fps);
  [[=ScriptFn{"StopSlow"}]] void Func_StopSlow(double selector);
  [[=ScriptFn{"IsIntersected_Line_Circle", true}]] bool Func_IsIntersected_Line_Circle(double x1, double y1, double x2, double y2, double width, double x, double y, double radius);
  [[=ScriptFn{"IsIntersected_Obj_Obj", true}]] bool Func_IsIntersected_Obj_Obj(int id1, int id2);
  [[=ScriptFn{"ObjMove_SetX", true, gstd::NumericBinding::set_x}]] void Func_ObjMove_SetX(int id, double x) { move_write<true,false>(id, x, 0); }
  [[=ScriptFn{"ObjMove_SetY", true, gstd::NumericBinding::set_y}]] void Func_ObjMove_SetY(int id, double y) { move_write<false,true>(id, 0, y); }
  [[=ScriptFn{"ObjMove_SetPosition", true}]] void Func_ObjMove_SetPosition(int id, double x, double y) { move_write<true,true>(id, x, y); }
  [[=ScriptFn{"ObjMove_SetSpeed", true, gstd::NumericBinding::set_speed}]] void Func_ObjMove_SetSpeed(int id, double speed);
  [[=ScriptFn{"ObjMove_SetAngle", true, gstd::NumericBinding::set_angle}]] void Func_ObjMove_SetAngle(int id, double angle);
  [[=ScriptFn{"ObjMove_SetAcceleration", true}]] void Func_ObjMove_SetAcceleration(int id, double param);
  [[=ScriptFn{"ObjMove_SetMaxSpeed", true}]] void Func_ObjMove_SetMaxSpeed(int id, double param);
  [[=ScriptFn{"ObjMove_SetAngularVelocity", true}]] void Func_ObjMove_SetAngularVelocity(int id, double param);
  [[=ScriptFn{"ObjMove_SetDestAtSpeed", true}]] void Func_ObjMove_SetDestAtSpeed(int id, double tx, double ty, double speed);
  [[=ScriptFn{"ObjMove_SetDestAtFrame", true}]] void Func_ObjMove_SetDestAtFrame(int id, double tx, double ty, int frame);
  [[=ScriptFn{"ObjMove_SetDestAtWeight", true}]] void Func_ObjMove_SetDestAtWeight(int id, double tx, double ty, double weight, double maxSpeed);
  [[=ScriptFn{"ObjMove_AddPatternA1", true}]] void Func_ObjMove_AddPatternA1(int id, int delay, double speed, double angle) { plan_motion<false,1>(id, delay, speed, angle); }
  [[=ScriptFn{"ObjMove_AddPatternA2", true}]] void Func_ObjMove_AddPatternA2(int id, int delay, double speed, double angle, double acceleration, double angular, double limit) { plan_motion<false,2>(id, delay, speed, angle, acceleration, angular, limit); }
  [[=ScriptFn{"ObjMove_AddPatternA3", true}]] void Func_ObjMove_AddPatternA3(int id, int delay, double speed, double angle, double acceleration, double angular, double limit, int shot) { plan_motion<false,3>(id, delay, speed, angle, acceleration, angular, limit, 0, shot); }
  [[=ScriptFn{"ObjMove_AddPatternA4", true}]] void Func_ObjMove_AddPatternA4(int id, int delay, double speed, double angle, double acceleration, double angular, double limit, int relative, int shot) { plan_motion<false,4>(id, delay, speed, angle, acceleration, angular, limit, relative, shot); }
  [[=ScriptFn{"ObjMove_AddPatternB1", true}]] void Func_ObjMove_AddPatternB1(int id, int delay, double vx, double vy) { plan_motion<true,1>(id, delay, vx, vy); }
  [[=ScriptFn{"ObjMove_AddPatternB2", true}]] void Func_ObjMove_AddPatternB2(int id, int delay, double vx, double vy, double ax, double ay, double max_x, double max_y) { plan_motion<true,2>(id, delay, vx, vy, ax, ay, max_x, max_y); }
  [[=ScriptFn{"ObjMove_AddPatternB3", true}]] void Func_ObjMove_AddPatternB3(int id, int delay, double vx, double vy, double ax, double ay, double max_x, double max_y, int shot) { plan_motion<true,3>(id, delay, vx, vy, ax, ay, max_x, max_y, shot); }
  [[=ScriptFn{"ObjMove_GetX", true, gstd::NumericBinding::get_x}]] double Func_ObjMove_GetX(int id) { return move_read<&MotionState::GetPositionX>(id); }
  [[=ScriptFn{"ObjMove_GetY", true, gstd::NumericBinding::get_y}]] double Func_ObjMove_GetY(int id) { return move_read<&MotionState::GetPositionY>(id); }
  [[=ScriptFn{"ObjMove_GetSpeed", true, gstd::NumericBinding::get_speed}]] double Func_ObjMove_GetSpeed(int id) { return move_read<&MotionState::GetSpeed>(id); }
  [[=ScriptFn{"ObjMove_GetAngle", true, gstd::NumericBinding::get_angle}]] double Func_ObjMove_GetAngle(int id) { return move_read<&MotionState::GetDirectionAngle>(id); }
  [[=ScriptFn{"ObjEnemy_Create"}]] double Func_ObjEnemy_Create(int type);
  [[=ScriptFn{"ObjEnemy_Regist"}]] void Func_ObjEnemy_Regist(int id);
  [[=ScriptFn{"ObjEnemy_GetInfo", true}]] gstd::value Func_ObjEnemy_GetInfo(gstd::script_machine& vm, int id, int type);
  [[=ScriptFn{"ObjEnemy_SetLife", true}]] void Func_ObjEnemy_SetLife(int id, double param);
  [[=ScriptFn{"ObjEnemy_AddLife", true}]] void Func_ObjEnemy_AddLife(int id, double inc);
  [[=ScriptFn{"ObjEnemy_SetDamageRate", true}]] void Func_ObjEnemy_SetDamageRate(int id, double rateShot, double rateSpell);
  [[=ScriptFn{"ObjEnemy_AddIntersectionCircleA", true}]] void Func_ObjEnemy_AddIntersectionCircleA(int id, int px, int py, double radius);
  [[=ScriptFn{"ObjEnemy_SetIntersectionCircleToShot", true}]] void Func_ObjEnemy_SetIntersectionCircleToShot(int id, int px, int py, double radius);
  [[=ScriptFn{"ObjEnemy_SetIntersectionCircleToPlayer", true}]] void Func_ObjEnemy_SetIntersectionCircleToPlayer(int id, int px, int py, double radius);
  [[=ScriptFn{"ObjEnemyBossScene_Create"}]] double Func_ObjEnemyBossScene_Create();
  [[=ScriptFn{"ObjEnemyBossScene_Regist"}]] void Func_ObjEnemyBossScene_Regist(int id);
  [[=ScriptFn{"ObjEnemyBossScene_Add"}]] void Func_ObjEnemyBossScene_Add(int id, int step, std::wstring path);
  [[=ScriptFn{"ObjEnemyBossScene_LoadInThread"}]] void Func_ObjEnemyBossScene_LoadInThread(int id);
  [[=ScriptFn{"ObjEnemyBossScene_GetInfo", true}]] gstd::value Func_ObjEnemyBossScene_GetInfo(gstd::script_machine& vm, int id, int type);
  [[=ScriptFn{"ObjEnemyBossScene_SetSpellTimer", true}]] void Func_ObjEnemyBossScene_SetSpellTimer(int id, int timer);
  [[=ScriptFn{"ObjEnemyBossScene_StartSpell"}]] void Func_ObjEnemyBossScene_StartSpell(int id);
  [[=ScriptFn{"ObjShot_Create"}]] double Func_ObjShot_Create(int type);
  [[=ScriptFn{"ObjShot_Regist"}]] void Func_ObjShot_Regist(int id);
  [[=ScriptFn{"ObjShot_SetAutoDelete", true}]] void Func_ObjShot_SetAutoDelete(int id, bool setting) { shot_call(id, [setting](auto& shot) { shot.SetAutoDelete(setting); }); }
  [[=ScriptFn{"ObjShot_FadeDelete", true}]] void Func_ObjShot_FadeDelete(int id) { shot_call(id, [](auto& shot) { shot.SetFadeDelete(); }); }
  [[=ScriptFn{"ObjShot_SetDeleteFrame", true}]] void Func_ObjShot_SetDeleteFrame(int id, int setting) { shot_call(id, [setting](auto& shot) { shot.SetAutoDeleteFrame(setting); }); }
  [[=ScriptFn{"ObjShot_SetDelay", true}]] void Func_ObjShot_SetDelay(int id, int setting) { shot_call(id, [setting](auto& shot) { shot.SetDelay(setting); }); }
  [[=ScriptFn{"ObjShot_SetSpellResist", true}]] void Func_ObjShot_SetSpellResist(int id, bool bRegist);
  [[=ScriptFn{"ObjShot_SetGraphic", true}]] void Func_ObjShot_SetGraphic(int id, int setting) { shot_call(id, [setting](auto& shot) { shot.SetShotDataID(setting); }); }
  [[=ScriptFn{"ObjShot_SetSourceBlendType", true}]] void Func_ObjShot_SetSourceBlendType(int id, int setting) { shot_call(id, [setting](auto& shot) { shot.SetSourceBlendType(setting); }); }
  [[=ScriptFn{"ObjShot_SetDamage", true}]] void Func_ObjShot_SetDamage(int id, double setting) { shot_call(id, [setting](auto& shot) { shot.SetDamage(setting); }); }
  [[=ScriptFn{"ObjShot_SetPenetration", true}]] void Func_ObjShot_SetPenetration(int id, double setting) { shot_call(id, [setting](auto& shot) { shot.SetLife(setting); }); }
  [[=ScriptFn{"ObjShot_SetEraseShot", true}]] void Func_ObjShot_SetEraseShot(int id, bool setting) { shot_call(id, [setting](auto& shot) { shot.SetEraseShot(setting); }); }
  [[=ScriptFn{"ObjShot_SetSpellFactor", true}]] void Func_ObjShot_SetSpellFactor(int id, bool setting) { shot_call(id, [setting](auto& shot) { shot.SetSpellFactor(setting); }); }
  [[=ScriptFn{"ObjShot_ToItem"}]] void Func_ObjShot_ToItem(int id) { shot_call(id, [](auto& shot) { shot.ConvertToItem(); }); }
  [[=ScriptFn{"ObjShot_AddShotA1", true}]] void Func_ObjShot_AddShotA1(int id, int idShot, int frame);
  [[=ScriptFn{"ObjShot_AddShotA2", true}]] void Func_ObjShot_AddShotA2(int id, int idShot, int frame, double radius, double angle);
  [[=ScriptFn{"ObjShot_SetIntersectionCircleA1", true}]] void Func_ObjShot_SetIntersectionCircleA1(int id, int radius);
  [[=ScriptFn{"ObjShot_SetIntersectionCircleA2", true}]] void Func_ObjShot_SetIntersectionCircleA2(int id, int px, int py, int radius);
  [[=ScriptFn{"ObjShot_SetIntersectionLine", true}]] void Func_ObjShot_SetIntersectionLine(int id, int px1, int py1, int px2, int py2, int width);
  [[=ScriptFn{"ObjShot_SetIntersectionEnable", true}]] void Func_ObjShot_SetIntersectionEnable(int id, bool setting) { shot_call(id, [setting](auto& shot) { shot.SetIntersectionEnable(setting); }); }
  [[=ScriptFn{"ObjShot_SetItemChange", true}]] void Func_ObjShot_SetItemChange(int id, bool setting) { shot_call(id, [setting](auto& shot) { shot.SetItemChangeEnable(setting); }); }
  [[=ScriptFn{"ObjShot_GetDelay", true}]] gstd::value Func_ObjShot_GetDelay(gstd::script_machine& vm, int id) { return shot_read(vm, id, [](auto& shot) { return shot.GetDelay(); }); }
  [[=ScriptFn{"ObjShot_GetDamage", true}]] gstd::value Func_ObjShot_GetDamage(gstd::script_machine& vm, int id) { return shot_read(vm, id, [](auto& shot) { return shot.GetDamage(); }); }
  [[=ScriptFn{"ObjShot_GetPenetration", true}]] gstd::value Func_ObjShot_GetPenetration(gstd::script_machine& vm, int id) { return shot_read(vm, id, [](auto& shot) { return shot.GetLife(); }); }
  [[=ScriptFn{"ObjShot_IsSpellResist", true}]] gstd::value Func_ObjShot_IsSpellResist(gstd::script_machine& vm, int id);
  [[=ScriptFn{"ObjShot_GetImageID", true}]] gstd::value Func_ObjShot_GetImageID(gstd::script_machine& vm, int id) { return shot_read(vm, id, [](auto& shot) { return shot.GetShotDataID(); }); }
  [[=ScriptFn{"ObjLaser_SetLength", true}]] void Func_ObjLaser_SetLength(int id, int length);
  [[=ScriptFn{"ObjLaser_SetRenderWidth", true}]] void Func_ObjLaser_SetRenderWidth(int id, int width);
  [[=ScriptFn{"ObjLaser_SetIntersectionWidth", true}]] void Func_ObjLaser_SetIntersectionWidth(int id, double diameter);
  [[=ScriptFn{"ObjLaser_SetInvalidLength", true}]] void Func_ObjLaser_SetInvalidLength(int id, int start, int end);
  [[=ScriptFn{"ObjLaser_SetGrazeInvalidFrame", true}]] void Func_ObjLaser_SetGrazeInvalidFrame(int id, int frame);
  [[=ScriptFn{"ObjLaser_SetItemDistance", true}]] void Func_ObjLaser_SetItemDistance(int id, double dist);
  [[=ScriptFn{"ObjLaser_GetLength", true}]] double Func_ObjLaser_GetLength(int id);
  [[=ScriptFn{"ObjLaser_GetRenderWidth", true}]] double Func_ObjLaser_GetRenderWidth(int id);
  [[=ScriptFn{"ObjLaser_GetIntersectionWidth", true}]] double Func_ObjLaser_GetIntersectionWidth(int id);
  [[=ScriptFn{"ObjStLaser_SetAngle", true}]] void Func_ObjStLaser_SetAngle(int id, double angle);
  [[=ScriptFn{"ObjStLaser_GetAngle", true}]] double Func_ObjStLaser_GetAngle(int id);
  [[=ScriptFn{"ObjStLaser_SetSource", true}]] void Func_ObjStLaser_SetSource(int id, bool bEnable);
  [[=ScriptFn{"ObjCrLaser_SetTipDecrement", true}]] void Func_ObjCrLaser_SetTipDecrement(int id, double dec);
  [[=ScriptFn{"ObjItem_Create", true}]] double Func_ObjItem_Create(int kind);
  [[=ScriptFn{"ObjItem_Regist", true}]] void Func_ObjItem_Regist(int id);
  [[=ScriptFn{"ObjItem_SetItemID", true}]] void Func_ObjItem_SetItemID(int id, int image);
  [[=ScriptFn{"ObjItem_SetRenderScoreEnable", true}]] void Func_ObjItem_SetRenderScoreEnable(int id, bool enabled);
  [[=ScriptFn{"ObjItem_SetAutoCollectEnable", true}]] void Func_ObjItem_SetAutoCollectEnable(int id, bool enabled);
  [[=ScriptFn{"ObjItem_SetDefinedMovePatternA1", true}]] void Func_ObjItem_SetDefinedMovePatternA1(int id, int pattern);
  [[=ScriptFn{"ObjItem_GetInfo", true}]] gstd::value Func_ObjItem_GetInfo(gstd::script_machine& vm, int id, int selector);
  [[=ScriptFn{"ObjPlayer_AddIntersectionCircleA1", true}]] void Func_ObjPlayer_AddIntersectionCircleA1(int id, int px, int py, double rHit, double rGraze);
  [[=ScriptFn{"ObjPlayer_AddIntersectionCircleA2", true}]] void Func_ObjPlayer_AddIntersectionCircleA2(int id, int px, int py, double rGraze);
  [[=ScriptFn{"ObjPlayer_ClearIntersection", true}]] void Func_ObjPlayer_ClearIntersection(int id);
  [[=ScriptFn{"ObjCol_IsIntersected", true}]] gstd::value Func_ObjCol_IsIntersected(gstd::script_machine& vm, int id);
  [[=ScriptFn{"ObjCol_GetListOfIntersectedEnemyID", true}]] gstd::value Func_ObjCol_GetListOfIntersectedEnemyID(int id);
  [[=ScriptFn{"ObjCol_GetIntersectedCount", true}]] double Func_ObjCol_GetIntersectedCount(int id);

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
class StgStageShotScript : public StgStageScript {
public:
	enum {

	};

public:
	StgStageShotScript(StgStageController* stageController);
	virtual ~StgStageShotScript();

  using ScriptFn = ::engine::script::ScriptFn;
  [[=ScriptFn{"SetShotDeleteEventEnable"}]] void Func_SetShotDeleteEventEnable(int type, bool bEnable);
};

/**********************************************************
//StgStagePlayerScript
**********************************************************/
class StgStagePlayerScript : public StgStageScript {
public:
	enum {
		EV_REQUEST_SPELL = 1000,
		EV_GRAZE,
		EV_HIT,
	};

public:
	StgStagePlayerScript(StgStageController* stageController);
	virtual ~StgStagePlayerScript();

  using ScriptFn = ::engine::script::ScriptFn;
  [[=ScriptFn{"CreatePlayerShotA1"}]] gstd::value Func_CreatePlayerShotA1(gstd::script_machine& vm, double posX, double posY, double speed, double angle, double damage, double life, int idShot);
  [[=ScriptFn{"CallSpell"}]] void Func_CallSpell();
  [[=ScriptFn{"LoadPlayerShotData"}]] bool Func_LoadPlayerShotData(std::wstring path);
  [[=ScriptFn{"ReloadPlayerShotData"}]] bool Func_ReloadPlayerShotData(std::wstring path);
  [[=ScriptFn{"GetSpellManageObject"}]] double Func_GetSpellManageObject();
  [[=ScriptFn{"ObjSpell_Create"}]] double Func_ObjSpell_Create();
  [[=ScriptFn{"ObjSpell_Regist"}]] void Func_ObjSpell_Regist(int id);
  [[=ScriptFn{"ObjSpell_SetDamage", true}]] void Func_ObjSpell_SetDamage(int id, double damage);
  [[=ScriptFn{"ObjSpell_SetPenetration", true}]] void Func_ObjSpell_SetPenetration(int id, double life);
  [[=ScriptFn{"ObjSpell_SetEraseShot", true}]] void Func_ObjSpell_SetEraseShot(int id, bool bEraseShot);
  [[=ScriptFn{"ObjSpell_SetIntersectionCircle", true}]] void Func_ObjSpell_SetIntersectionCircle(int id, int px, int py, int radius);
  [[=ScriptFn{"ObjSpell_SetIntersectionLine", true}]] void Func_ObjSpell_SetIntersectionLine(int id, int px1, int py1, int px2, int py2, int width);
};

#endif
