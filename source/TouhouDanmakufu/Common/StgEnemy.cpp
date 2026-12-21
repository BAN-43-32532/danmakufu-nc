#include "StgEnemy.hpp"
import std;
#include "StgSystem.hpp"

/**********************************************************
//StgEnemyManager
**********************************************************/
StgEnemyManager::StgEnemyManager(StgStageController* stageController)
{
	stageController_ = stageController;
}
StgEnemyManager::~StgEnemyManager()
{
    for(auto& obj:roster_.entries)if(obj!=NULL)obj->ClearEnemyObject();
}
void StgEnemyManager::Work(){
    roster_.sweep([](auto& obj){return obj->IsDeleted();},[](auto& obj){obj->ClearEnemyObject();});
}
void StgEnemyManager::RegistIntersectionTarget(){
    roster_.each([](auto& obj){return obj->IsDeleted();},[](auto& obj){
        obj->ClearIntersectedIdList();
        obj->RegistIntersectionTarget();
    });
}
bool StgEnemyManager::SetBossSceneObject(ref_count_ptr<StgEnemyBossSceneObject>::unsync obj)
{
	if (objBossScene_ != NULL && !objBossScene_->IsDeleted())
		return false;

	objBossScene_ = obj;
	return true;
}
ref_count_ptr<StgEnemyBossSceneObject>::unsync StgEnemyManager::GetBossSceneObject()
{
	ref_count_ptr<StgEnemyBossSceneObject>::unsync res = NULL;
	if (objBossScene_ != NULL && !objBossScene_->IsDeleted())
		res = objBossScene_;
	return res;
}

/**********************************************************
//StgEnemyObject
**********************************************************/
StgEnemyObject::StgEnemyObject(StgStageController* stageController)
	: DxScriptPrimitiveObject2D(Shape::sprite), StgMoveObject(stageController)
{
	move_part_=this;
	stageController_ = stageController;
	typeObject_ = StgStageScript::OBJ_ENEMY;

	SetRenderPriority(0.40);

}
StgEnemyObject::~StgEnemyObject()
{
}
void StgEnemyObject::Work()
{
	ClearIntersected();
	core_.intersected_player_shot_count = 0;

	_Move();
}
void StgEnemyObject::_Move()
{
	StgMoveObject::_Move();
	SetX(posX_);
	SetY(posY_);
}
void StgEnemyObject::_AddRelativeIntersection()
{
	StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();

	UpdateIntersectionRelativeTarget(posX_, posY_, 0);
	RegistIntersectionRelativeTarget(intersectionManager);
}
void StgEnemyObject::Activate()
{
}
void StgEnemyObject::Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget)
{
	double damage = 0;
	if (otherTarget->GetTargetType() == StgIntersectionTarget::TYPE_PLAYER_SHOT) {
        auto* w=otherTarget->world;
        int id=otherTarget->normal;
        bool spell;
        if(w){
            if(!w->Same(id,otherTarget->generation)||!w->Shot(id))return;
            auto row=w->Index(id);
            damage=w->shots_.damage[row];
            spell=w->shots_.rules[row].spell;
        }else{
            auto* shot=dynamic_cast<ShotContact*>(otherTarget->GetObject().GetPointer());
            if(!shot)return;
            damage=shot->GetDamage();spell=shot->IsSpellFactor();
        }
            using Hit=engine::stg::EnemyCore::Hit;
    core_.apply_hit(spell?Hit::spell_shot:Hit::shot,damage);
    }else if(otherTarget->GetTargetType()==StgIntersectionTarget::TYPE_PLAYER_SPELL){
        auto* spell=static_cast<StgPlayerSpellObject*>(otherTarget->GetObject().GetPointer());
        core_.apply_hit(engine::stg::EnemyCore::Hit::spell,spell?spell->GetDamage():0);
    }else core_.apply_hit(engine::stg::EnemyCore::Hit::other,0);
}
void StgEnemyObject::RegistIntersectionTarget()
{
	_AddRelativeIntersection();
}
ref_count_ptr<StgEnemyObject>::unsync StgEnemyObject::GetOwnObject()
{
	return ref_count_ptr<StgEnemyObject>::unsync::DownCast(stageController_->GetMainRenderObject(idObject_));
}

/**********************************************************
//StgEnemyBossObject
**********************************************************/
StgEnemyBossObject::StgEnemyBossObject(StgStageController* stageController)
	: StgEnemyObject(stageController)
{
	typeObject_ = StgStageScript::OBJ_ENEMY_BOSS;
}

/**********************************************************
//StgEnemyBossSceneObject
**********************************************************/
StgEnemyBossSceneObject::StgEnemyBossSceneObject(StgStageController* stageController)
{
	stageController_ = stageController;
	typeObject_ = StgStageScript::OBJ_ENEMY_BOSS_SCENE;

	bVisible_ = false;
}
bool StgEnemyBossSceneObject::_NextStep(){
    auto* scripts=stageController_->GetScriptManagerP();
    using Event=engine::stg::BossEvent;
    return scene_.next([&](Event e){
        scripts->RequestEventAll(e==Event::end?StgStageScript::EV_END_BOSS_STEP:StgStageScript::EV_START_BOSS_STEP);
    },[&](auto old,std::size_t i,double life){
        auto obj=scene_.active->GetEnemyObjectList()[i];
        obj->SetLife(life);
        if(old!=NULL&&i<old->GetEnemyObjectList().size()){
            auto prev=old->GetEnemyObjectList()[i];
            obj->SetPositionX(prev->GetPositionX());
            obj->SetPositionY(prev->GetPositionY());
        }
        stageController_->GetMainObjectManager()->ActivateObject(obj->GetObjectID(),true);
    },[&](auto id){scripts->StartScript(id);});
}
void StgEnemyBossSceneObject::Work(){
    using Event=engine::stg::BossEvent;
    auto enemies=[&]() ->auto& {return scene_.active->GetEnemyObjectList();};
    scene_.work({
        [&](Event e){stageController_->GetScriptManagerP()->RequestEventAll(
            e==Event::timeout?StgStageScript::EV_TIMEOUT:StgStageScript::EV_GAIN_SPELL);},
        [&]{for(auto& obj:enemies())obj->SetLife(0);},
        [&]{return std::ranges::any_of(enemies(),[](auto& obj){return obj->GetLife()>0;});},
        [&]{return std::ranges::any_of(enemies(),[](auto& obj){return !obj->IsDeleted();});}
    },[&]{return _NextStep();},[&]{
        auto* manager=stageController_->GetEnemyManager();
        stageController_->GetMainObjectManager()->DeleteObject(idObject_);
        manager->SetBossSceneObject(NULL);
    });
}
void StgEnemyBossSceneObject::Activate()
{
	//スクリプトを読み込んでいなかったら読み込む。
	if (!scene_.loaded)
		LoadAllScriptInThread();

	StgStageScriptManager* scriptManager = stageController_->GetScriptManagerP();
	ref_count_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
	for (int iStep = 0; iStep < scene_.steps.size(); iStep++) {
		for (int iData = 0; iData < scene_.steps[iStep].size(); iData++) {
			ref_count_ptr<StgEnemyBossSceneData>::unsync data = scene_.steps[iStep][iData];
			_int64 idScript = data->GetScriptID();
			ref_count_ptr<ManagedScript> script = scriptManager->GetScript(idScript);
			if (script == NULL)
				return scriptManager->SetError(StringUtility::Format(L"Script not loaded: %s", data->GetPath().c_str()));
			if (!script->IsLoad()) {
				int count = 0;
				while (!script->IsLoad()) {
					if (count % 1000 == 999) {
						std::wstring log = StringUtility::Format(L"StgEnemyBossSceneObject: Waiting for load. [%d, %d] %s", iStep, iData, PathProperty::ReduceModuleDirectory(data->GetPath()).c_str());
						Logger::WriteTop(log);
					}
					Sleep(1);
					count++;
				}
			}

			if (stageController_->GetSystemInformation()->IsError())
				continue;

			//ライフ読み込み
			std::vector<double> listLife;
			gstd::value vLife = script->RequestEvent(StgStageScript::EV_REQUEST_LIFE);
			if (script->IsRealValue(vLife)) {
				double life = vLife.as_real();
				listLife.push_back(life);
			} else if (script->IsRealArrayValue(vLife)) {
				int count = vLife.length_as_array();
				for (int iLife = 0; iLife < count; iLife++) {
					double life = vLife.index_as_array(iLife).as_real();
					listLife.push_back(life);
				}
			}

			if (listLife.size() == 0)
				return scriptManager->SetError(StringUtility::Format(L"EV_REQUEST_LIFE must return a value. (%s)", data->GetPath().c_str()));
			data->SetLifeList(listLife);

			//タイマー読み込み
			gstd::value vTimer = script->RequestEvent(StgStageScript::EV_REQUEST_TIMER);
			if (script->IsRealValue(vTimer)) {
				data->SetOriginalSpellTimer(vTimer.as_real() * STANDARD_FPS);
			}

			//スペル
			gstd::value vSpell = script->RequestEvent(StgStageScript::EV_REQUEST_IS_SPELL);
			if (script->IsBooleanValue(vSpell)) {
				data->SetSpellCard(vSpell.as_boolean());
			}

			{
				//スコア、ラストスペル、耐久スペルを読み込む
				gstd::value vScore = script->RequestEvent(StgStageScript::EV_REQUEST_SPELL_SCORE);
				if (script->IsRealValue(vScore))
					data->SetSpellScore(vScore.as_real());

				gstd::value vLast = script->RequestEvent(StgStageScript::EV_REQUEST_IS_LAST_SPELL);
				if (script->IsBooleanValue(vLast))
					data->SetLastSpell(vLast.as_boolean());

				gstd::value vDurable = script->RequestEvent(StgStageScript::EV_REQUEST_IS_DURABLE_SPELL);
				if (script->IsBooleanValue(vDurable))
					data->SetDurable(vDurable.as_boolean());
			}

			//敵オブジェクト作成
			std::vector<ref_count_ptr<StgEnemyBossObject>::unsync> listEnemyObject;
			for (int iEnemy = 0; iEnemy < listLife.size(); iEnemy++) {
				ref_count_ptr<StgEnemyBossObject>::unsync obj = new StgEnemyBossObject(stageController_);
				int idEnemy = objectManager->AddObject(obj, false);
				listEnemyObject.push_back(obj);
			}
			data->SetEnemyObjectList(listEnemyObject);
		}
	}

	//登録
	_NextStep();
}
void StgEnemyBossSceneObject::AddData(int step, ref_count_ptr<StgEnemyBossSceneData>::unsync data)
{
    scene_.add(step,data);
}
void StgEnemyBossSceneObject::LoadAllScriptInThread(){
    auto* scripts=stageController_->GetScriptManagerP();
    scene_.load([&](auto const& path){return scripts->LoadScriptInThread(path,StgStageScript::TYPE_SYSTEM);});
}
int StgEnemyBossSceneData::GetEnemyBossIdInCreate()
{
	if (countCreate_ >= listEnemyObject_.size()) {
		return -1;
	}

	ref_count_ptr<StgEnemyBossObject>::unsync obj = listEnemyObject_[countCreate_];
	countCreate_++;

	return obj->GetObjectID();
}
